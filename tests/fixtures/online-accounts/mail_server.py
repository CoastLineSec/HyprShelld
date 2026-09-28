#!/usr/bin/env python3
"""Closed loopback-only IMAP/SMTP TLS fixture for the production Camel probe.

The certificate and key are generated for each process and never leave its
temporary directory.  The server implements only bounded authentication and
IMAP namespace/mailbox metadata operations.  Every accepted command is reported by
name (never by argument), and every other command is rejected and reported as
a protocol violation.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import shlex
import signal
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
from pathlib import Path


EXPECTED_LOGIN = "person@example.test"
EXPECTED_PASSWORD = "synthetic-app-password"

COMMAND_LIMITS = {
    "imap": {
        "CONNECT": 3,
        "TLS": 3,
        "CAPABILITY": 4,
        "STARTTLS": 3,
        "AUTH": 1,
        "NAMESPACE": 4,
        "LIST": 4,
        "LSUB": 4,
        "SELECT": 2,
        "NOOP": 2,
        "LOGOUT": 3,
    },
    "smtp": {
        "CONNECT": 3,
        "TLS": 3,
        "EHLO": 6,
        "HELO": 3,
        "STARTTLS": 3,
        "AUTH": 1,
        "QUIT": 3,
    },
}


class ProtocolAudit:
    """Thread-safe, secret-free command recorder and operation bound."""

    def __init__(self, protocol: str) -> None:
        self.protocol = protocol
        self.counts: dict[str, int] = {}
        self.lock = threading.Lock()

    def record(self, event: str) -> bool:
        with self.lock:
            count = self.counts.get(event, 0) + 1
            self.counts[event] = count
            limit = COMMAND_LIMITS[self.protocol].get(event, 0)
            if count > limit:
                print(f"VIOLATION {self.protocol} LIMIT-{event}",
                      file=sys.stderr, flush=True)
                return False
            print(f"AUDIT {self.protocol} {event}", file=sys.stderr, flush=True)
            return True

    def unsupported(self, command: str) -> None:
        safe_command = command if command.replace("-", "").isalnum() else "INVALID"
        with self.lock:
            print(f"VIOLATION {self.protocol} UNSUPPORTED-{safe_command}",
                  file=sys.stderr, flush=True)


def send_line(stream, line: str) -> None:
    stream.write(line.encode("ascii") + b"\r\n")
    stream.flush()


def read_line(stream) -> str | None:
    value = stream.readline(16385)
    if not value or len(value) > 16384:
        return None
    try:
        return value.rstrip(b"\r\n").decode("ascii")
    except UnicodeDecodeError:
        return None


def plain_credential(encoded: str) -> tuple[str, str] | None:
    try:
        decoded = base64.b64decode(encoded, validate=True)
        fields = decoded.split(b"\0")
        if len(fields) != 3:
            return None
        return fields[1].decode("utf-8"), fields[2].decode("utf-8")
    except (ValueError, UnicodeDecodeError):
        return None


def login_credential(argument: str) -> tuple[str, str] | None:
    try:
        fields = shlex.split(argument)
    except ValueError:
        return None
    if len(fields) != 2:
        return None
    return fields[0], fields[1]


def metadata_mailbox(argument: str) -> str | None:
    """Accept only LIST/LSUB namespace-root or INBOX metadata lookups."""
    try:
        fields = shlex.split(argument)
    except ValueError:
        return None
    if len(fields) != 2 or fields[0] != "":
        return None
    mailbox = fields[1].upper()
    return mailbox if mailbox in {"", "INBOX"} else None


def imap_capabilities(tls_active: bool, starttls_available: bool) -> str:
    if tls_active:
        return "IMAP4rev1 AUTH=PLAIN AUTH=LOGIN"
    if starttls_available:
        return "IMAP4rev1 STARTTLS LOGINDISABLED"
    return "IMAP4rev1 LOGINDISABLED"


def handle_imap(raw: socket.socket, context: ssl.SSLContext,
                audit: ProtocolAudit, reject: bool, implicit_tls: bool,
                starttls_available: bool) -> None:
    channel = raw
    tls_active = False
    try:
        if implicit_tls:
            channel = context.wrap_socket(channel, server_side=True)
            tls_active = True
            if not audit.record("TLS"):
                return
        stream = channel.makefile("rwb", buffering=0)
        send_line(stream, f"* OK [CAPABILITY {imap_capabilities(tls_active, starttls_available)}] "
                          "HyprShelld fixture")
        while (line := read_line(stream)) is not None:
            parts = line.split(" ", 2)
            if len(parts) < 2:
                audit.unsupported("MALFORMED")
                return
            tag, command = parts[0], parts[1].upper()
            argument = parts[2] if len(parts) == 3 else ""

            if command == "CAPABILITY" and not argument:
                if not audit.record("CAPABILITY"):
                    send_line(stream, f"{tag} BAD command limit exceeded")
                    return
                capabilities = imap_capabilities(tls_active, starttls_available)
                send_line(stream, f"* CAPABILITY {capabilities}")
                send_line(stream, f"{tag} OK CAPABILITY completed")
            elif command == "STARTTLS" and not argument:
                if tls_active or not starttls_available or not audit.record("STARTTLS"):
                    audit.unsupported("STARTTLS")
                    send_line(stream, f"{tag} BAD STARTTLS unavailable")
                    return
                send_line(stream, f"{tag} OK Begin TLS negotiation")
                stream.close()
                channel = context.wrap_socket(channel, server_side=True)
                stream = channel.makefile("rwb", buffering=0)
                tls_active = True
                if not audit.record("TLS"):
                    return
            elif command == "AUTHENTICATE":
                fields = argument.split(" ", 1)
                if (not tls_active or not fields or fields[0].upper() != "PLAIN"
                        or not audit.record("AUTH")):
                    audit.unsupported("AUTHENTICATE")
                    send_line(stream, f"{tag} BAD AUTHENTICATE unavailable")
                    return
                if len(fields) == 1:
                    send_line(stream, "+")
                    encoded = read_line(stream)
                else:
                    encoded = fields[1]
                accepted = (plain_credential(encoded or "")
                            == (EXPECTED_LOGIN, EXPECTED_PASSWORD) and not reject)
                send_line(stream, f"{tag} {'OK' if accepted else 'NO'} AUTHENTICATE completed")
            elif command == "LOGIN":
                if not tls_active or not audit.record("AUTH"):
                    audit.unsupported("LOGIN")
                    send_line(stream, f"{tag} BAD LOGIN unavailable")
                    return
                accepted = (login_credential(argument)
                            == (EXPECTED_LOGIN, EXPECTED_PASSWORD) and not reject)
                send_line(stream, f"{tag} {'OK' if accepted else 'NO'} LOGIN completed")
            elif command == "NAMESPACE" and not argument:
                if not audit.record("NAMESPACE"):
                    send_line(stream, f"{tag} BAD command limit exceeded")
                    return
                send_line(stream, '* NAMESPACE (("" "/")) NIL NIL')
                send_line(stream, f"{tag} OK NAMESPACE completed")
            elif command in {"LIST", "LSUB"}:
                mailbox = metadata_mailbox(argument)
                if mailbox is None or not audit.record(command):
                    audit.unsupported(command)
                    send_line(stream, f"{tag} BAD restricted metadata request")
                    return
                if mailbox == "INBOX":
                    send_line(stream, f'* {command} () "/" "INBOX"')
                else:
                    send_line(stream, f'* {command} (\\Noselect) "/" ""')
                send_line(stream, f"{tag} OK {command} completed")
            elif command == "SELECT":
                try:
                    fields = shlex.split(argument)
                except ValueError:
                    fields = []
                if (len(fields) != 1 or fields[0].upper() != "INBOX"
                        or not audit.record("SELECT")):
                    audit.unsupported("SELECT")
                    send_line(stream, f"{tag} BAD restricted mailbox metadata request")
                    return
                send_line(stream, "* FLAGS (\\Answered \\Flagged \\Deleted \\Seen \\Draft)")
                send_line(stream, "* 1 EXISTS")
                send_line(stream, "* 1 RECENT")
                send_line(stream, "* OK [UIDVALIDITY 1] UIDs valid")
                send_line(stream, "* OK [UIDNEXT 2] Predicted next UID")
                send_line(stream, f"{tag} OK [READ-WRITE] SELECT completed")
            elif command == "NOOP" and not argument:
                if not audit.record("NOOP"):
                    send_line(stream, f"{tag} BAD command limit exceeded")
                    return
                send_line(stream, f"{tag} OK NOOP completed")
            elif command == "LOGOUT" and not argument:
                if not audit.record("LOGOUT"):
                    send_line(stream, f"{tag} BAD command limit exceeded")
                    return
                send_line(stream, "* BYE fixture closing")
                send_line(stream, f"{tag} OK LOGOUT completed")
                return
            else:
                audit.unsupported(command)
                send_line(stream, f"{tag} BAD unsupported command")
                return
    except (OSError, ssl.SSLError) as error:
        print(f"IMAP fixture error: {error!r}", file=sys.stderr, flush=True)
    finally:
        try:
            channel.close()
        except OSError:
            pass


def smtp_capabilities(stream, tls_active: bool, starttls_available: bool) -> None:
    send_line(stream, "250-fixture.local")
    if not tls_active and starttls_available:
        send_line(stream, "250-STARTTLS")
    if tls_active:
        send_line(stream, "250-AUTH PLAIN LOGIN")
    send_line(stream, "250 SIZE 1048576")


def handle_smtp(raw: socket.socket, context: ssl.SSLContext,
                audit: ProtocolAudit, reject: bool, implicit_tls: bool,
                starttls_available: bool) -> None:
    channel = raw
    tls_active = False
    try:
        if implicit_tls:
            channel = context.wrap_socket(channel, server_side=True)
            tls_active = True
            if not audit.record("TLS"):
                return
        stream = channel.makefile("rwb", buffering=0)
        send_line(stream, "220 fixture.local ESMTP HyprShelld fixture")
        while (line := read_line(stream)) is not None:
            command, _, argument = line.partition(" ")
            command = command.upper()
            if command == "EHLO" and argument:
                if not audit.record("EHLO"):
                    send_line(stream, "421 4.5.3 command limit exceeded")
                    return
                smtp_capabilities(stream, tls_active, starttls_available)
            elif command == "HELO" and argument:
                if not audit.record("HELO"):
                    send_line(stream, "421 4.5.3 command limit exceeded")
                    return
                send_line(stream, "250 fixture.local")
            elif command == "STARTTLS" and not argument:
                if tls_active or not starttls_available or not audit.record("STARTTLS"):
                    audit.unsupported("STARTTLS")
                    send_line(stream, "454 4.7.0 TLS unavailable")
                    return
                send_line(stream, "220 2.0.0 Ready to start TLS")
                stream.close()
                channel = context.wrap_socket(channel, server_side=True)
                stream = channel.makefile("rwb", buffering=0)
                tls_active = True
                if not audit.record("TLS"):
                    return
            elif command == "AUTH":
                mechanism, _, initial = argument.partition(" ")
                if not tls_active or mechanism.upper() not in {"PLAIN", "LOGIN"}:
                    audit.unsupported("AUTH")
                    send_line(stream, "538 5.7.11 Encryption required")
                    return
                if not audit.record("AUTH"):
                    send_line(stream, "454 4.7.0 command limit exceeded")
                    return
                if mechanism.upper() == "PLAIN":
                    if not initial:
                        send_line(stream, "334")
                        initial = read_line(stream) or ""
                    accepted = (plain_credential(initial)
                                == (EXPECTED_LOGIN, EXPECTED_PASSWORD) and not reject)
                else:
                    send_line(stream, "334 VXNlcm5hbWU6")
                    user = read_line(stream) or ""
                    send_line(stream, "334 UGFzc3dvcmQ6")
                    password = read_line(stream) or ""
                    try:
                        accepted = (base64.b64decode(user, validate=True).decode()
                                    == EXPECTED_LOGIN
                                    and base64.b64decode(password, validate=True).decode()
                                    == EXPECTED_PASSWORD and not reject)
                    except (ValueError, UnicodeDecodeError):
                        accepted = False
                send_line(stream, "235 2.7.0 Authentication successful" if accepted
                          else "535 5.7.8 Authentication rejected")
            elif command == "QUIT" and not argument:
                if not audit.record("QUIT"):
                    send_line(stream, "421 4.5.3 command limit exceeded")
                    return
                send_line(stream, "221 2.0.0 Bye")
                return
            else:
                audit.unsupported(command)
                send_line(stream, "500 5.5.1 unsupported command")
                return
    except (OSError, ssl.SSLError) as error:
        print(f"SMTP fixture error: {error!r}", file=sys.stderr, flush=True)
    finally:
        try:
            channel.close()
        except OSError:
            pass


def generate_certificate(openssl: str, directory: Path) -> tuple[Path, Path, str]:
    certificate = directory / "certificate.pem"
    key = directory / "key.pem"
    subprocess.run(
        [openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-sha256",
         "-days", "1", "-subj", "/CN=127.0.0.1",
         "-addext", "subjectAltName=IP:127.0.0.1",
         "-keyout", str(key), "-out", str(certificate)],
        check=True, timeout=15, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
    pem = certificate.read_text(encoding="ascii")
    digest = hashlib.sha256(ssl.PEM_cert_to_DER_cert(pem)).hexdigest()
    return certificate, key, digest


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "mode",
        choices=("imap-implicit", "imap-implicit-reject", "imap-starttls",
                 "smtp-implicit", "smtp-starttls", "smtp-starttls-reject",
                 "smtp-no-starttls"),
    )
    parser.add_argument("openssl")
    arguments = parser.parse_args()

    protocol = "imap" if arguments.mode.startswith("imap") else "smtp"
    audit = ProtocolAudit(protocol)
    reject = arguments.mode.endswith("reject")
    implicit_tls = "implicit" in arguments.mode
    starttls_available = arguments.mode in {
        "imap-starttls", "smtp-starttls", "smtp-starttls-reject"
    }

    with tempfile.TemporaryDirectory(prefix="hyprshelld-mail-fixture-") as temporary:
        certificate, key, digest = generate_certificate(arguments.openssl, Path(temporary))
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = ssl.TLSVersion.TLSv1_2
        context.load_cert_chain(certificate, key)
        listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        listener.bind(("127.0.0.1", 0))
        listener.listen(8)
        listener.settimeout(1)
        running = True

        def stop(_signum: int, _frame: object) -> None:
            nonlocal running
            running = False
            listener.close()

        signal.signal(signal.SIGTERM, stop)
        signal.signal(signal.SIGINT, stop)
        print(f"READY {listener.getsockname()[1]} {digest}", flush=True)
        while running:
            try:
                connection, _ = listener.accept()
            except (OSError, socket.timeout):
                continue
            connection.settimeout(5)
            if not audit.record("CONNECT"):
                connection.close()
                continue
            target = handle_imap if protocol == "imap" else handle_smtp
            values = (connection, context, audit, reject, implicit_tls,
                      starttls_available)
            threading.Thread(target=target, args=values, daemon=True).start()


if __name__ == "__main__":
    main()
