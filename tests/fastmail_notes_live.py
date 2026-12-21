"""Observe only an explicitly marked Fastmail Notes trial. Never write to the server."""

import argparse
import hashlib
import json
import os
import re
import resource
import subprocess
import sys
import unicodedata
from dataclasses import dataclass, field
from email import policy
from email.parser import BytesParser
from html.parser import HTMLParser
from urllib.parse import unquote

from fastmail_notes_imap import SAMPLES, CaptureError, capture, sample_kind


class Markup(HTMLParser):
    """Recognize formatting without rendering HTML or following any URLs."""

    def __init__(self):
        super().__init__()
        self.bold = self.italic = False
        self.text = []
        self.refs = set()
        self.images = 0
        self.skip = None
        self.styles = []

    def handle_starttag(self, tag, attrs):
        if self.skip:
            return
        if tag in ("head", "style", "script", "template", "title"):
            self.skip = tag
            return
        values = dict(attrs)
        style = (values.get("style") or "").lower()
        bold = tag in ("b", "strong") or bool(re.search(
            r"font-weight\s*:\s*(bold(er)?|[6-9]00)\b", style))
        italic = tag in ("i", "em") or bool(re.search(
            r"font-style\s*:\s*(italic|oblique)\b", style))
        if tag in ("b", "i", "em", "strong", "span", "div", "p", "font", "body"):
            self.styles.append((tag, bold, italic))
        if tag in ("img", "object"):
            self.images += 1
            url = (values.get("src") if tag == "img" else values.get("data")) or ""
            if url[:4].lower() == "cid:":
                self.refs.add(unquote(url[4:]).strip("<>"))

    def handle_endtag(self, tag):
        if self.skip:
            if self.skip == tag:
                self.skip = None
        elif self.styles and self.styles[-1][0] == tag:
            self.styles.pop()

    def handle_data(self, data):
        if not self.skip:
            self.bold |= "bold" in data and any(style[1] for style in self.styles)
            self.italic |= "italic" in data and any(style[2] for style in self.styles)
            self.text.append(data)


@dataclass(repr=False)
class Observation:
    kind: str
    wire: bytes
    parts: tuple
    images: tuple
    identity: str
    uid: int
    flags: frozenset
    evidence: dict = field(default_factory=dict)


def digest(data):
    return hashlib.sha256(data).digest()


def inspect_record(record, marker):
    message = BytesParser(policy=policy.default).parsebytes(record.raw)
    kind = sample_kind(message, marker)
    if kind is None:
        return None
    # Do not combine edits from separate alternatives or text attachments.
    body = message.get_body(preferencelist=("html", "plain"))
    text = ""
    parts, images, identifiers = [], [], set()
    bold = italic = html = False
    refs = set()
    links = 0
    malformed = body is None
    for part in message.walk():
        malformed |= bool(part.defects)
        if part.is_multipart():
            continue
        data = part.get_payload(decode=True) or b""
        mime = part.get_content_type()
        parts.append((mime, digest(data)))
        if mime.startswith("image/") and data:
            images.append(digest(data))
            cid = str(part.get("Content-ID", "")).strip("<> ")
            if cid:
                identifiers.add(cid)
        if part is body:
            try:
                text = data.decode(part.get_content_charset() or "utf-8")
            except (UnicodeError, LookupError):
                malformed = True
                continue
            if mime == "text/html":
                html = True
                parser = Markup()
                parser.feed(text)
                parser.close()
                bold |= parser.bold
                italic |= parser.italic
                refs.update(parser.refs)
                links += parser.images
                text = " ".join(parser.text)
        malformed |= bool(part.defects)
    text = unicodedata.normalize("NFC", text)
    flags = frozenset(flag.casefold() for flag in record.flags if flag.casefold() != "\\recent")
    identity = str(message.get("X-Universally-Unique-Identifier", "")).strip()
    evidence = {
        "kind": kind, "html": html, "bold": bold, "italic": italic,
        "image_parts": len(images), "image_tags": links,
        "linked_images": len(refs & identifiers), "unresolved_cids": len(refs - identifiers),
        "flagged": "\\flagged" in flags, "seen": "\\seen" in flags,
        "note_header": str(message.get("X-Uniform-Type-Identifier", "")).lower() == "com.apple.mail-note",
        "has_identity": bool(identity), "parse_issue": malformed or bool(message.defects),
        "samples": [s for s in ("Café", "Picture", "Original", "Phone edit", "Web edit") if s in text],
    }
    return Observation(kind, digest(record.raw), tuple(parts), tuple(images), identity,
                       record.uid, flags, evidence)


def describe(records, marker):
    return [obs for record in records if (obs := inspect_record(record, marker))]


def compare(before, after, same_epoch):
    """Compare every version. A missing version alone never proves deletion."""
    changes = []
    for i, orig in enumerate(before):
        matches = []
        for j, new in enumerate(after):
            if orig.kind == new.kind:
                matches.append({
                    "index": j,
                    "identity_retained": new.identity == orig.identity if orig.identity else None,
                    "uid_retained": new.uid == orig.uid if same_epoch else None,
                    "wire_retained": new.wire == orig.wire,
                    "parts_retained": new.parts == orig.parts,
                    "images_retained": new.images == orig.images if orig.images else None,
                    "flags_changed": new.flags != orig.flags,
                })
        changes.append({"kind": orig.kind, "original_index": i, "matches": matches})
    return changes


def snapshot(username, password, marker):
    epoch, records = capture(username, password, marker)
    return epoch, describe(records, marker)


def dialog(*args, timeout=600, finish=False):
    result = subprocess.run(["/usr/bin/zenity", *args, "--title=HyprShelld · Fastmail Notes test"],
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                            timeout=timeout, check=False)
    if finish and result.returncode == 1:
        raise SystemExit(0)
    if result.returncode:
        raise SystemExit("Local dialog closed or unavailable.")
    return result.stdout.decode("utf-8").rstrip("\n")


def prompt(marker):
    fields = dialog("--forms", "--separator=|", "--width=525",
                    "--text=Disposable Fastmail account only · " + marker +
                    "\nUse a temporary Mail app password, never your normal password."
                    "\nThis test reads only marked samples in the Notes mailbox."
                    "\nMail access is broader than Notes. Revoke this app password afterwards.",
                    "--add-entry=Test account address", "--add-password=Mail app password")
    user, sep, password = fields.partition("|")
    if not sep or "@" not in user or not password.strip():
        raise SystemExit("Missing test credentials.")
    return user.strip(), password.replace(" ", "")


def main():
    if len(sys.argv) == 1:
        return 77
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--marker", required=True)
    opt = parser.parse_args()
    if not re.fullmatch("HSN-[0-9A-F]{8}", opt.marker):
        parser.error("Use a fresh HSN- marker with eight uppercase hexadecimal digits.")
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    if not os.getenv("WAYLAND_DISPLAY") and not os.getenv("DISPLAY"):
        raise SystemExit("A private graphical prompt is required.")
    user, password = prompt(opt.marker)
    baseline = None
    previous = None
    for step in range(12):
        epoch, notes = snapshot(user, password, opt.marker)
        result = {"step": step, "observed": [note.evidence for note in notes]}
        if previous is not None:
            result["since_previous"] = compare(previous[1], notes, previous[0] == epoch)
        if baseline is not None:
            result["since_start"] = compare(baseline[1], notes, baseline[0] == epoch)
        print(json.dumps(result, ensure_ascii=False), flush=True)
        previous = epoch, notes
        if baseline is None and all(any(n.kind == kind for n in notes) for kind in SAMPLES):
            baseline = previous
        summary = ", ".join(note.kind + (" (flagged)" if "\\flagged" in note.flags else "")
                            for note in notes) or "No matching notes"
        if baseline is None:
            missing = [opt.marker + " " + k for k in SAMPLES if not any(n.kind == k for n in notes)]
            summary += ("\n\nWaiting for these titles in the Fastmail folder of Apple Notes"
                        "\n" + "\n".join(missing) + "\nCheck that they appear in Fastmail web.")
        if step == 11:
            break
        dialog("--question", "--width=480", "--ok-label=Check again", "--cancel-label=Finish",
               "--text=" + opt.marker + " · Check " + str(step + 1) + "\n" + summary +
               "\n\nLeave this open between steps. Choose Check again after syncing the next change."
               "\nFinish closes the test and releases the temporary login.", finish=True)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except CaptureError as error:
        sys.exit(str(error))
    except (OSError, subprocess.SubprocessError, ValueError, RecursionError):
        sys.exit("Unable to capture marked notes. No mailbox changes requested.")
    except Exception:
        sys.exit("Unexpected observer error. No mailbox changes requested.")
