#!/usr/bin/env python3
"""Loopback-only SMTP submission fixture. Audit command classes, never arguments."""

import argparse
import base64
import signal
import socket
import ssl
import sys
import time
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
from imap_server import EXPECTED_LOGIN, EXPECTED_PASSWORD, generate_certificate


def audit(event):
    print("AUDIT smtp", event, file=sys.stderr, flush=True)


def line(stream):
    raw = stream.readline(16385)
    if not raw.endswith(b"\r\n") or len(raw) > 16384:
        raise EOFError
    return raw[:-2]


def upgrade(conn, mode):
    with conn.makefile("rb") as stream:
        conn.sendall(b"220 test SMTP\r\n")
        if not line(stream).startswith(b"EHLO "):
            return False
        # A pre-TLS AUTH capability must never authorize plaintext login,
        # or be remembered if it disappears after STARTTLS.
        conn.sendall(b"250-test\r\n250-AUTH PLAIN\r\n")
        conn.sendall(b"250 OK\r\n" if mode == "no-tls" else b"250 STARTTLS\r\n")
        if line(stream) != b"STARTTLS":
            audit("CLEARTEXT")
            return False
        audit("STARTTLS")
        if mode == "no-tls":
            return False
        conn.sendall(b"220 Begin TLS\r\n")
        return True


def authenticate(conn, stream, mode):
    if not line(stream).startswith(b"EHLO "):
        return False
    audit("EHLO")
    if mode == "malformed":
        conn.sendall(b"250-test\r\n220 AUTH PLAIN\r\n")
        return False
    conn.sendall(b"250-test\r\n")
    if mode != "no-utf8":
        conn.sendall(b"250-SMTPUTF8\r\n")
    if mode != "no-8bit":
        conn.sendall(b"250-8BITMIME\r\n")
    conn.sendall(b"250-SIZE 10\r\n" if mode == "small" else b"250-SIZE 52428800\r\n")
    if mode == "login":
        conn.sendall(b"250 AUTH LOGIN\r\n")
    elif mode == "no-auth-after":
        conn.sendall(b"250 OK\r\n")
    else:
        conn.sendall(b"250 auth plain login\r\n")

    auth = line(stream)
    audit("AUTH")
    login = EXPECTED_LOGIN.encode()
    password = EXPECTED_PASSWORD.encode()
    if mode == "login":
        if auth != b"AUTH LOGIN":
            return False
        conn.sendall(b"334 VXNlcm5hbWU6\r\n")
        if line(stream) != base64.b64encode(login):
            return False
        conn.sendall(b"334 UGFzc3dvcmQ6\r\n")
        valid = line(stream) == base64.b64encode(password)
    else:
        valid = auth == b"AUTH PLAIN " + base64.b64encode(b"\0" + login + b"\0" + password)
    if not valid or mode == "auth-reject":
        conn.sendall(b"535 Authentication rejected\r\n")
        return False
    conn.sendall(b"235 Authenticated\r\n")
    return True


def accept_quit(conn, command):
    if command == b"QUIT":
        audit("QUIT")
        conn.sendall(b"221 Bye\r\n")


def deliver(conn, stream, mode, record):
    mail = line(stream)
    if not mail.startswith(b"MAIL FROM:<" + EXPECTED_LOGIN.encode() + b"> "):
        accept_quit(conn, mail)
        return
    audit("MAIL")
    if mode == "utf8" and (b" SMTPUTF8" not in mail or b" BODY=8BITMIME" not in mail):
        return
    conn.sendall(b"250 OK\r\n")
    recipients = []
    while True:
        command = line(stream)
        if command == b"DATA" and recipients:
            break
        if not command.startswith(b"RCPT TO:<") or not command.endswith(b">"):
            return
        audit("RCPT")
        recipients.append(command[9:-1])
        if mode == "rcpt-fail" or (mode == "partial" and len(recipients) == 2):
            conn.sendall(b"550 No such mailbox\r\n")
            accept_quit(conn, line(stream))
            return
        conn.sendall(b"250 OK\r\n")

    if mode == "mixed" and recipients != [b"visible@example.test", b"blind@example.test"]:
        return
    if mode == "blind" and recipients != [b"blind@example.test"]:
        return
    audit("DATA")
    if mode == "data-temp":
        conn.sendall(b"451 Try later\r\n")
        accept_quit(conn, line(stream))
        return
    conn.sendall(b"354xInvalid\r\n" if mode == "bad-data" else b"354 Send message\r\n")
    message = bytearray()
    threshold = 65536
    while len(message) < 52428800:
        content = line(stream)
        if content == b".":
            audit("MARKER")
            break
        if content == b"QUIT":
            audit("QUIT_IN_DATA")
        if len(message) >= threshold:
            if mode == "slow-queue":
                time.sleep(0.080)
            elif mode == "burst-body":
                time.sleep(1.25)
                mode = "after-burst"
            elif mode == "slow-body":
                time.sleep(0.015)
            elif mode == "drop-body":
                return
            elif mode == "stall-body":
                time.sleep(4)
                return
            elif mode.startswith("early-"):
                code = mode.split("-")[1].encode()
                conn.sendall(code + b" Early response\r\n")
                audit("EARLY")
                # Keep reading so any incorrectly queued marker is observed.
                mode = "after-early"
            threshold += 65536
        if not message:
            audit("CONTENT")
        if content.startswith(b"."):
            if not content.startswith(b".."):
                return
            content = content[1:]
        message.extend(content + b"\r\n")
    else:
        return

    if b" SIZE=" + str(len(message)).encode() not in mail:
        return
    if b"\r\nbcc:" in b"\r\n" + message.partition(b"\r\n\r\n")[0].lower():
        audit("BCC")
        return
    if mode == "final-temp":
        conn.sendall(b"451 Try later\r\n")
    elif mode == "final-reject":
        conn.sendall(b"554 Refused\r\n")
    else:
        if record:
            record.write_bytes(message)
        audit("ACCEPT")
        if mode == "drop-final":
            return
        if mode == "no-final":
            stream.read(1)
            return
        if mode in ("late-final", "slow-queue"):
            time.sleep(0.9)
        conn.sendall(b"250 Queued\r\n")
        if mode == "drop-quit":
            return
    accept_quit(conn, line(stream))


def serve(conn, tls, mode, record):
    if mode in ("drop-body", "stall-body", "slow-body", "burst-body", "slow-queue") or mode.startswith("early-"):
        conn.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 128 * 1024)
    conn.settimeout(10)
    audit("CONNECT")
    starttls = mode in ("starttls", "no-tls", "no-auth-after")
    if starttls and not upgrade(conn, mode):
        return
    with tls.wrap_socket(conn, server_side=True) as channel, channel.makefile("rb") as stream:
        audit("TLS")
        if mode == "stall":
            stream.read(1)
            return
        if not starttls:
            channel.sendall(b"220 test SMTP\r\n")
        if authenticate(channel, stream, mode):
            deliver(channel, stream, mode, record)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=(
        "implicit", "starttls", "trusted-implicit", "login", "auth-reject",
        "no-tls", "no-auth-after", "malformed", "small", "no-utf8", "no-8bit", "utf8",
        "blind", "mixed", "rcpt-fail", "partial", "data-temp", "bad-data", "final-temp",
        "slow-body", "burst-body", "drop-body", "stall-body", "slow-queue", "early-452", "early-552",
        "early-250", "late-final", "no-final",
        "final-reject", "drop-final", "drop-quit", "stall"))
    parser.add_argument("openssl")
    parser.add_argument("record", nargs="?", type=Path)
    args = parser.parse_args()
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    with tempfile.TemporaryDirectory(prefix="hyprshelld-emaild-smtp-") as directory:
        certificate, key, digest = generate_certificate(
            args.openssl, Path(directory), args.mode == "trusted-implicit")
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.minimum_version = ssl.TLSVersion.TLSv1_2
        tls.load_cert_chain(certificate, key)
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen(4)
            print("READY", listener.getsockname()[1], digest, certificate, flush=True)
            while True:
                conn, _ = listener.accept()
                with conn:
                    try:
                        serve(conn, tls, args.mode, args.record)
                    except (EOFError, OSError):
                        pass  # Expected cancellations, certificate errors and disconnects.


if __name__ == "__main__":
    main()
