"""Verify synthetic outbound messages independently of the Qt writer."""

from datetime import timedelta
from email import policy
from email.parser import BytesParser
import sys


def verify(scenario, wire):
    assert wire.endswith(b"\r\n") and wire.isascii()
    assert b"\r" not in wire.replace(b"\r\n", b"")
    assert b"\n" not in wire.replace(b"\r\n", b"")
    assert all(len(line) <= 998 for line in wire.split(b"\r\n"))
    msg = BytesParser(policy=policy.default.clone(raise_on_defect=True)).parsebytes(wire)
    if scenario.startswith("gmail-"):
        scenario = scenario.removeprefix("gmail-")
        expected = ["blind@example.test"]
        if scenario == "blind":
            expected.append("second@example.test")
        assert len(msg.get_all("Bcc", [])) == 1 and not msg["Bcc"].defects
        assert [a.addr_spec for a in msg["Bcc"].addresses] == expected
        for address in expected:
            assert wire.count(address.encode()) == 1
        del msg["Bcc"]
    else:
        assert b"blind@example.test" not in wire and b"second@example.test" not in wire
    for part in msg.walk():
        for name, header in part.items():
            assert not header.defects
            assert name.lower() not in ("bcc", "resent-bcc", "x-unsent")
            assert "Private, Reader" not in str(header)
            assert "blind@example.test" not in str(header)
        if not part.is_multipart():
            assert part["Content-Transfer-Encoding"].lower() == "base64"
            assert all(len(line) <= 76 for line in part.get_payload().splitlines())
    for name in ("Date", "From", "Subject", "Message-ID", "To", "MIME-Version"):
        assert len(msg.get_all(name, [])) == 1
    assert msg["MIME-Version"] == "1.0"
    assert msg["Date"].datetime.timestamp() == 1700000000
    assert msg["Date"].datetime.utcoffset() == timedelta()
    assert [a.addr_spec for a in msg["From"].addresses] == ["studio@example.test"]
    plain = msg.get_body(("plain",))
    assert plain.get_content_charset() == "utf-8"
    if scenario.startswith("rsvp-"):
        decision = scenario.removeprefix("rsvp-")
        assert msg.get_content_type() == "multipart/alternative"
        assert [a.addr_spec for a in msg["To"].addresses] == ["avery@example.test"]
        assert "Cc" not in msg
        assert plain.get_content() == decision
        parts = list(msg.iter_parts())
        expected_types = ["text/plain", "text/calendar"]
        if decision == "TENTATIVE":
            expected_types.insert(1, "text/html")
        assert [part.get_content_type() for part in parts] == expected_types
        reply = parts[-1]
        assert reply.get_content_disposition() == "inline" and reply.get_filename() is None
        assert reply.get_param("method") == "REPLY" and reply.get_param("component") == "VEVENT"
        assert reply.get_content_charset() == "utf-8"
        data = reply.get_payload(decode=True)
        for line in data.split(b"\r\n"):
            assert len(line) <= 75
            line.decode("utf-8")
        assert data.replace(b"\r\n ", b"").decode("utf-8").split("\r\n") == [
            "BEGIN:VCALENDAR", "VERSION:2.0", "PRODID:-//HyprShelld//Email//EN",
            "METHOD:REPLY", "BEGIN:VEVENT", "UID:meeting-\\;\\,\\\\" + "夏" * 52,
            "DTSTAMP:20231114T221320Z", "SEQUENCE:17", "ORGANIZER:mailto:avery@example.test",
            f"ATTENDEE;PARTSTAT={decision}:mailto:studio@example.test", "END:VEVENT", "END:VCALENDAR", ""
        ]
        return

    if scenario == "blind":
        assert not msg["To"].addresses
        assert [g.display_name.lower() for g in msg["To"].groups] == ["undisclosed-recipients"]
        assert "Cc" not in msg and "References" not in msg and "In-Reply-To" not in msg
        assert msg["Subject"] == "Proof"
        assert plain.get_content() == "First line\r\nSecond line"
        assert not msg.is_multipart()
        return

    if scenario in ("styled", "detached"):
        assert plain.get_content() == "First line\r\nSecond line"
        html = msg.get_body(("html",))
        assert html.get_content_charset() == "utf-8"
        assert html.get_content() == "<b>First</b> line<br><i><u>Second</u></i> line"
        body = msg
        if scenario == "styled":
            assert msg.get_content_type() == "multipart/mixed"
            body, file = list(msg.iter_parts())
            assert file.get_filename() == "sample.bin"
            assert file.get_payload(decode=True) == b"x" * (3 * 1024 * 1024)
        assert body.get_content_type() == "multipart/alternative"
        assert list(body.iter_parts()) == [plain, html]
        return

    assert scenario == "reply"
    assert msg.get_content_type() == "multipart/mixed"
    assert [a.addr_spec for a in msg["To"].addresses] == ["Theo@example.test", "sam@example.test"]
    assert msg["To"].addresses[0].display_name == "Brooks, Théo"
    assert [a.addr_spec for a in msg["Cc"].addresses] == ["lee@example.test"]
    assert msg["Cc"].addresses[0].display_name == "李明"
    assert msg["Subject"] == "Re: " + "夏の写真 📷 " * 40
    assert msg["In-Reply-To"] == "<parent@example.test>"
    assert msg["References"].split() == [
        "<root@example.test>", "<long-intermediate-message@example.test>", "<parent@example.test>"
    ]
    assert msg["Message-ID"] not in msg["References"].split()
    assert plain.get_content() == "One\r\nTwo\r\n\r\n☕\t<plain>\r\n.\r\nBcc: part of the body"
    files = list(msg.iter_attachments())
    assert all(f.get_content_disposition() == "attachment" for f in files)
    filename = "旅の写真 🏔️" * 10 + ".jpg"
    assert [(f.get_filename(), f.get_payload(decode=True)) for f in files] == [
        (filename, b"a\0b\xff"), (filename, b""), ('Proof "final" 50%;.txt', b"x" * 1024)
    ]


if __name__ == "__main__":
    verify(sys.argv[1], sys.stdin.buffer.read())
