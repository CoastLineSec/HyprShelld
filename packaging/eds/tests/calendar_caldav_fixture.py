"""Synthetic CalDAV server for isolated EDS interoperability qualification.

This is a test peer, not a product sync implementation. It binds loopback only,
requires TLS and synthetic credentials, and records methods rather than secrets.
"""

import base64
import hashlib
import http.server
import json
from pathlib import Path
import ssl
import subprocess
import threading
import urllib.parse
import xml.etree.ElementTree as ET


DAV = "DAV:"
CAL = "urn:ietf:params:xml:ns:caldav"
CS = "http://calendarserver.org/ns/"
ET.register_namespace("d", DAV)
ET.register_namespace("c", CAL)
ET.register_namespace("cs", CS)


def event(uid="fixture-event", title="Shared planning"):
    return ("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//HSD Test//EN\r\n"
            f"BEGIN:VEVENT\r\nUID:{uid}\r\nDTSTAMP:20260926T120000Z\r\n"
            "DTSTART:20260926T140000Z\r\nDTEND:20260926T150000Z\r\n"
            f"SUMMARY:{title}\r\nDESCRIPTION:Synthetic calendar data\r\n"
            "END:VEVENT\r\nEND:VCALENDAR\r\n").encode()


class CalDavFixture:
    user = "calendar-test"
    password = "synthetic-calendar-password"
    personal = "/calendars/test/personal/"
    readonly = "/calendars/test/readonly/"
    principal = "/principals/test/"
    calendar_home = "/calendars/test/"

    def __init__(self, directory):
        self.root = Path(directory)
        self.cert = self.root / "fixture-cert.pem"
        key = self.root / "fixture-key.pem"
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-keyout", str(key), "-out", str(self.cert), "-days", "2",
                        "-subj", "/CN=localhost", "-addext",
                        "subjectAltName=DNS:localhost,IP:127.0.0.1"],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=10)
        key.chmod(0o600)
        self.lock = threading.Lock()
        self.requests = []
        # Optional private evidence for connected-calendar tests. Contains only
        # this fixture's synthetic calendar objects, never request credentials.
        self.receipt_path = None
        self.online = True
        self.reject_password = False
        self.redirect = ""
        self.objects = {self.personal + "seed.ics": event(),
                        self.readonly + "readonly.ics": event("read-only-event", "Read-only appointment")}
        self.version = 1
        fixture = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *_args):
                pass

            def reply(self, status, body=b"", kind="text/plain", headers=None):
                self.send_response(status)
                self.send_header("Content-Type", kind)
                self.send_header("Content-Length", str(len(body)))
                for name, value in (headers or {}).items():
                    self.send_header(name, value)
                self.end_headers()
                self.wfile.write(body)

            def request_body(self):
                length = int(self.headers.get("Content-Length", "0"))
                if not 0 <= length <= 1048576:
                    raise ValueError("Invalid test request size")
                return self.rfile.read(length)

            def permitted(self):
                expected = "Basic " + base64.b64encode(
                    f"{fixture.user}:{fixture.password}".encode()).decode()
                authorized = self.headers.get("Authorization") == expected and not fixture.reject_password
                with fixture.lock:
                    fixture.requests.append((self.command, self.path, authorized))
                if not fixture.online:
                    self.reply(503)
                    return False
                if fixture.redirect:
                    self.reply(302, headers={"Location": fixture.redirect})
                    return False
                if not authorized:
                    self.reply(401, headers={"WWW-Authenticate": 'Basic realm="Synthetic calendar"'})
                    return False
                return True

            def do_OPTIONS(self):
                if self.permitted():
                    allowed = "OPTIONS, GET, PROPFIND, REPORT"
                    if not self.path.startswith(fixture.readonly):
                        allowed += ", PUT, DELETE"
                    self.reply(200, headers={"DAV": "1, 3, calendar-access", "Allow": allowed})

            def properties(self, path, with_data=False):
                prop = ET.Element(f"{{{DAV}}}prop")
                resource_type = ET.SubElement(prop, f"{{{DAV}}}resourcetype")
                if path.endswith("/"):
                    ET.SubElement(resource_type, f"{{{DAV}}}collection")
                if path in (fixture.personal, fixture.readonly):
                    ET.SubElement(resource_type, f"{{{CAL}}}calendar")
                    ET.SubElement(prop, f"{{{DAV}}}displayname").text = (
                        "Personal" if path == fixture.personal else "Read-only")
                    components = ET.SubElement(prop, f"{{{CAL}}}supported-calendar-component-set")
                    ET.SubElement(components, f"{{{CAL}}}comp", {"name": "VEVENT"})
                    ET.SubElement(prop, f"{{{CS}}}getctag").text = str(fixture.version)
                principal = ET.SubElement(prop, f"{{{DAV}}}current-user-principal")
                ET.SubElement(principal, f"{{{DAV}}}href").text = fixture.principal
                home = ET.SubElement(prop, f"{{{CAL}}}calendar-home-set")
                ET.SubElement(home, f"{{{DAV}}}href").text = fixture.calendar_home
                privileges = ET.SubElement(prop, f"{{{DAV}}}current-user-privilege-set")
                for name in (["read"] if path.startswith(fixture.readonly) else ["read", "write"]):
                    privilege = ET.SubElement(privileges, f"{{{DAV}}}privilege")
                    ET.SubElement(privilege, f"{{{DAV}}}{name}")
                if path in fixture.objects:
                    body = fixture.objects[path]
                    ET.SubElement(prop, f"{{{DAV}}}getetag").text = self.etag(body)
                    ET.SubElement(prop, f"{{{DAV}}}getcontenttype").text = "text/calendar"
                    if with_data:
                        ET.SubElement(prop, f"{{{CAL}}}calendar-data").text = body.decode()
                return prop

            def multistatus(self, paths, with_data=False):
                root = ET.Element(f"{{{DAV}}}multistatus")
                with fixture.lock:
                    for path in paths:
                        row = ET.SubElement(root, f"{{{DAV}}}response")
                        ET.SubElement(row, f"{{{DAV}}}href").text = path
                        props = ET.SubElement(row, f"{{{DAV}}}propstat")
                        props.append(self.properties(path, with_data))
                        ET.SubElement(props, f"{{{DAV}}}status").text = "HTTP/1.1 200 OK"
                self.reply(207, ET.tostring(root, encoding="utf-8", xml_declaration=True),
                           "application/xml; charset=utf-8")

            def do_PROPFIND(self):
                self.request_body()
                if not self.permitted():
                    return
                path = urllib.parse.urlsplit(self.path).path
                if path == fixture.calendar_home and self.headers.get("Depth") == "1":
                    self.multistatus([path, fixture.personal, fixture.readonly])
                elif path in ("/", fixture.principal, fixture.calendar_home,
                              fixture.personal, fixture.readonly):
                    self.multistatus([path])
                elif path in fixture.objects:
                    self.multistatus([path])
                else:
                    self.reply(404)

            def do_REPORT(self):
                body = self.request_body()
                if not self.permitted():
                    return
                query = ET.fromstring(body)
                if query.tag == f"{{{CAL}}}calendar-multiget":
                    paths = [urllib.parse.urlsplit(node.text).path
                             for node in query.findall(f"{{{DAV}}}href")]
                elif query.tag == f"{{{CAL}}}calendar-query":
                    with fixture.lock:
                        paths = [path for path in fixture.objects if path.startswith(self.path)]
                else:
                    self.reply(403)
                    return
                self.multistatus(paths, with_data=True)

            @staticmethod
            def etag(body):
                return '"' + hashlib.sha256(body).hexdigest() + '"'

            def do_GET(self):
                if not self.permitted():
                    return
                with fixture.lock:
                    body = fixture.objects.get(self.path)
                if body is None:
                    self.reply(404)
                else:
                    self.reply(200, body, "text/calendar", {"ETag": self.etag(body)})

            def do_PUT(self):
                body = self.request_body()
                if not self.permitted():
                    return
                if not self.path.startswith(fixture.personal) or not self.path.endswith(".ics"):
                    self.reply(403)
                    return
                with fixture.lock:
                    old = fixture.objects.get(self.path)
                    conflict = ((self.headers.get("If-None-Match") == "*" and old is not None)
                                or (self.headers.get("If-Match") is not None
                                    and (old is None or self.headers["If-Match"] != self.etag(old))))
                    if not conflict:
                        fixture.objects[self.path] = body
                        fixture.version += 1
                        fixture.publish_receipt()
                self.reply(412 if conflict else (204 if old is not None else 201),
                           headers={} if conflict else {"ETag": self.etag(body)})

            def do_DELETE(self):
                if not self.permitted():
                    return
                if not self.path.startswith(fixture.personal) or self.path.endswith("/"):
                    self.reply(403)
                    return
                with fixture.lock:
                    old = fixture.objects.get(self.path)
                    match = self.headers.get("If-Match")
                    conflict = match is not None and (old is None or match != self.etag(old))
                    if old is not None and not conflict:
                        del fixture.objects[self.path]
                        fixture.version += 1
                        fixture.publish_receipt()
                self.reply(412 if conflict else (204 if old is not None else 404))

            def do_POST(self):
                body = self.request_body()
                # Test control is loopback-only and separate from the DAV protocol.
                if self.path != "/__test__/control":
                    self.reply(405)
                    return
                values = json.loads(body)
                with fixture.lock:
                    if "online" in values:
                        fixture.online = bool(values["online"])
                    if "rejectPassword" in values:
                        fixture.reject_password = bool(values["rejectPassword"])
                    if "redirect" in values:
                        fixture.redirect = str(values["redirect"])
                    result = {"requests": fixture.requests, "objects": list(fixture.objects)}
                self.reply(200, json.dumps(result).encode(), "application/json")

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.server.daemon_threads = True
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(self.cert, key)
        self.server.socket = context.wrap_socket(self.server.socket, server_side=True)
        self.url = f"https://127.0.0.1:{self.server.server_port}"
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)

    def publish_receipt(self):
        """Publish accepted peer state atomically; caller holds the fixture lock."""
        if self.receipt_path is None:
            return
        temporary = self.receipt_path.with_suffix(".pending")
        temporary.write_text(json.dumps({"revision": self.version, "objects": {
            path: body.decode() for path, body in self.objects.items()}}))
        temporary.replace(self.receipt_path)

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *_args):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=5)
