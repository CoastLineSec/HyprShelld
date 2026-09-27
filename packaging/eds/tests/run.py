"""Independent synthetic-loopback transport regression for a private EDS build.

Only ESoupSession/EWebDAVSession public APIs are exercised. No host bus, account,
credential store, proxy, installed package, or default TLS trust is modified.
"""

import argparse
import base64
import contextlib
import hashlib
import http.server
import json
import os
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading


USER = "calendar-test"
PASSWORD = "synthetic-calendar-password"
AUTHORIZATION = "Basic " + base64.b64encode(f"{USER}:{PASSWORD}".encode()).decode()
EVENT = ("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Synthetic//EN\r\n"
         "BEGIN:VEVENT\r\nUID:test\r\nDTSTAMP:20260926T120000Z\r\n"
         "DTSTART:20260926T140000Z\r\nDTEND:20260926T150000Z\r\n"
         "SUMMARY:Synthetic event\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n").encode()


class Peer:
    def __init__(self, directory, tls=True):
        self.requests = []
        self.redirects = {}
        self.lock = threading.Lock()
        self.tls = tls
        self.cert = directory / "certificate.pem"
        key = directory / "key.pem"
        if tls:
            subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                            "-keyout", str(key), "-out", str(self.cert), "-days", "2",
                            "-subj", "/CN=localhost", "-addext",
                            "subjectAltName=DNS:localhost,IP:127.0.0.1"],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            key.chmod(0o600)
        peer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *_args):
                pass

            def handle_request(self):
                authorization = self.headers.get("Authorization")
                proxy_authorization = self.headers.get("Proxy-Authorization")
                body_length = int(self.headers.get("Content-Length", "0"))
                if not 0 <= body_length <= 1048576:
                    raise ValueError("Oversized synthetic request")
                request_body = self.rfile.read(body_length)
                with peer.lock:
                    peer.requests.append({"method": self.command, "path": self.path,
                                          "authPresent": authorization is not None,
                                          "credentialMatches": authorization == AUTHORIZATION,
                                          "proxyAuthPresent": proxy_authorization is not None,
                                          "proxyCredentialMatches": proxy_authorization == AUTHORIZATION,
                                          "bodyLength": body_length,
                                          "bodyMatches": request_body == b"synthetic-calendar-request-body"})
                    redirect = peer.redirects.get(self.path)
                status = redirect[0] if redirect else (200 if authorization == AUTHORIZATION else 401)
                if self.command == "CONNECT":
                    status = 407
                body = EVENT if self.command == "GET" and status == 200 else b""
                self.send_response(status)
                if redirect:
                    self.send_header("Location", redirect[1])
                if status == 401:
                    self.send_header("WWW-Authenticate", 'Basic realm="Synthetic calendar"')
                if status == 407:
                    self.send_header("Proxy-Authenticate", 'Basic realm="Synthetic proxy"')
                self.send_header("DAV", "1, 3, calendar-access")
                self.send_header("Allow", "OPTIONS, GET, PROPFIND, REPORT")
                self.send_header("ETag", '"synthetic"')
                self.send_header("Content-Type", "text/calendar")
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(body)
                self.close_connection = True

            do_OPTIONS = handle_request
            do_GET = handle_request
            do_PUT = handle_request
            do_PROPFIND = handle_request
            do_CONNECT = handle_request

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.server.daemon_threads = True
        if tls:
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(self.cert, key)
            self.server.socket = context.wrap_socket(self.server.socket, server_side=True)
        scheme = "https" if tls else "http"
        self.url = f"{scheme}://127.0.0.1:{self.server.server_port}"
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *_args):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=5)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--library-path", default="")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--baseline", action="store_true",
                        help="Record vulnerable installed behavior without requiring protected denials")
    parser.add_argument("--lifecycle", action="store_true",
                        help="Also require the downstream per-calendar lifecycle transport boundary")
    arguments = parser.parse_args()
    outcomes = []
    with tempfile.TemporaryDirectory(prefix="hsd-eds-confinement-tests-") as root_text:
        root = Path(root_text)
        for name in ("origin", "sink", "untrusted", "http", "config", "data", "cache", "runtime", "camel-providers"):
            (root / name).mkdir(mode=0o700)
        environment = {key: value for key, value in os.environ.items()
                       if not key.lower().endswith("_proxy")}
        environment.update(HOME=str(root), XDG_CONFIG_HOME=str(root / "config"),
                           XDG_DATA_HOME=str(root / "data"), XDG_CACHE_HOME=str(root / "cache"),
                           XDG_RUNTIME_DIR=str(root / "runtime"),
                           EDS_CAMEL_PROVIDER_DIR=str(root / "camel-providers"),
                           DBUS_SESSION_BUS_ADDRESS="unix:path=/nonexistent-hsd-confinement-test",
                           G_DEBUG="fatal-warnings")
        environment.pop("LD_PRELOAD", None)
        environment.pop("SOUP_DEBUG", None)
        if arguments.library_path:
            environment["LD_LIBRARY_PATH"] = arguments.library_path
        else:
            environment.pop("LD_LIBRARY_PATH", None)
        linkage = subprocess.run(["ldd", str(arguments.probe)], env=environment,
                                 check=True, capture_output=True, text=True)
        evidence = {"probeSha256": hashlib.sha256(arguments.probe.read_bytes()).hexdigest(),
                    "probeSourceSha256": hashlib.sha256(Path(__file__).with_name("transport-probe.cpp").read_bytes()).hexdigest(),
                    "driverSha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                    "linkage": linkage.stdout.splitlines(), "libraries": {}}
        for line in linkage.stdout.splitlines():
            if "=> /" in line and any(name in line for name in ("libedataserver-", "libcamel-", "libedbus-private")):
                path = Path(line.split("=>", 1)[1].strip().split(" (", 1)[0])
                evidence["libraries"][str(path)] = hashlib.sha256(path.read_bytes()).hexdigest()
        arguments.output.with_suffix(".provenance.json").write_text(json.dumps(evidence, indent=2) + "\n")
        with contextlib.ExitStack() as stack:
            peers = {name: stack.enter_context(Peer(root / name, tls=name != "http"))
                     for name in ("origin", "sink", "untrusted", "http")}
            origin, sink, untrusted, http = (peers[name] for name in peers)
            trust = root / "trust.pem"
            trust.write_bytes(origin.cert.read_bytes() + sink.cert.read_bytes())

            def run(name, api="options", source=None, target=None, method="HyprShelld",
                    session="webdav", warm=False, mutate_source="-", mutate_method="-",
                    raw=False, retarget="-", expect="success", redirects=None,
                    forbidden_peers=(), forbidden_paths=(), max_requests=None,
                    body_method=None, proxy=False, no_io=False, scenario="-"):
                for peer in peers.values():
                    peer.requests.clear()
                    peer.redirects.clear()
                origin.redirects.update(redirects or {})
                source = origin.url + "/calendar/" if source is None else source
                target = origin.url + "/calendar/" if target is None else target
                argv = [str(arguments.probe), session, api, method, source, target, str(trust),
                        origin.url + "/warm/" if warm else "-", mutate_source, mutate_method,
                        "raw" if raw else "eds", retarget, scenario]
                child_environment = dict(environment)
                child_environment.pop("PROBE_TEST_PROXY", None)
                if proxy:
                    child_environment["PROBE_TEST_PROXY"] = http.url
                try:
                    process = subprocess.run(argv, env=child_environment, capture_output=True, text=True, timeout=12)
                    result = json.loads(process.stdout) if process.stdout else {}
                    returncode = process.returncode
                    stderr = process.stderr.strip()
                except subprocess.TimeoutExpired:
                    result, returncode, stderr = {}, 124, "12-second process deadline expired"
                requests = {key: list(peer.requests) for key, peer in peers.items()}
                checks = {"completed": returncode in (0, 1), "quiet": not stderr,
                          "warmup": result.get("warmSuccess") is True}
                if "async" in api or api == "prepare":
                    checks["sessionCallbacksDisconnected"] = result.get("retainedSessionHandler") is False
                if expect == "success":
                    checks["success"] = result.get("success") is True and returncode == 0
                    if not no_io:
                        checks["authenticated"] = any(row["credentialMatches"]
                                                       for rows in requests.values() for row in rows)
                elif expect == "tls":
                    checks["tlsRejected"] = result.get("tlsError") is True and returncode == 1
                    checks["noHttp"] = not any(requests.values())
                else:
                    checks["refused"] = result.get("success") is False and returncode == 1
                    checks["noForeignIo"] = all(not requests[key] for key in forbidden_peers)
                    checks["noForbiddenPaths"] = all(row["path"] not in forbidden_paths
                                                     for rows in requests.values() for row in rows)
                if expect == "cancelled":
                    checks["cancelled"] = result.get("cancelled") is True
                if expect == "denied":
                    checks["permissionDenied"] = result.get("denied") is True
                if max_requests is not None:
                    checks["boundedRequests"] = sum(map(len, requests.values())) <= max_requests
                if body_method:
                    checks["bodyAndMethodPreserved"] = bool(requests["origin"]) and all(
                        row["method"] == body_method and row["bodyMatches"] for row in requests["origin"])
                if proxy:
                    checks["proxyChallenged"] = bool(requests["http"]) and all(
                        row["method"] == "CONNECT" for row in requests["http"])
                    checks["noProxyCredentials"] = all(not row["proxyAuthPresent"] and not row["authPresent"]
                                                        for row in requests["http"])
                if no_io:
                    checks["noHttp"] = not any(requests.values())
                outcome = dict(name=name, expectation=expect, result=result, returncode=returncode,
                               stderr=stderr, requests=requests, checks=checks,
                               passed=all(checks.values()))
                outcomes.append(outcome)
                arguments.output.write_text(json.dumps(outcomes, indent=2) + "\n")
                print(f"{'PASS' if outcome['passed'] else 'FAIL'} {name}", flush=True)

            variants = [("webdav-options", "webdav", "options"),
                        ("webdav-get", "webdav", "get"),
                        ("soup-sync", "soup", "sync"),
                        ("soup-async", "soup", "async"),
                        ("webdav-async", "webdav", "async")]
            for label, session, api in variants:
                common = dict(session=session, api=api)
                run(label + "-same-origin", **common)
                run(label + "-same-origin-redirect", **common, target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, origin.url + "/calendar/")})
                run(label + "-cross-port-redirect", **common, target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, sink.url + "/calendar/")}, expect="denied",
                    forbidden_peers=("sink",))
                run(label + "-cross-host-redirect", **common, target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, origin.url.replace("127.0.0.1", "localhost") + "/foreign/")},
                    expect="denied", forbidden_paths=("/foreign/",))
                run(label + "-https-downgrade", **common, target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, http.url + "/calendar/")}, expect="denied",
                    forbidden_peers=("http",))
                run(label + "-direct-foreign-uri", **common, target=sink.url + "/calendar/",
                    expect="denied", forbidden_peers=("origin", "sink"))
                run(label + "-warm-direct-foreign", **common, target=sink.url + "/calendar/",
                    warm=True, expect="denied", forbidden_peers=("sink",))
                run(label + "-warm-cross-port-redirect", **common, target=origin.url + "/redirect/",
                    warm=True, redirects={"/redirect/": (307, sink.url + "/calendar/")},
                    expect="denied", forbidden_peers=("sink",))
                run(label + "-untrusted-tls", **common, source=untrusted.url + "/calendar/",
                    target=untrusted.url + "/calendar/", expect="tls")

            for api in ("sync", "async"):
                run(api + "-raw-foreign-message", api=api, target=sink.url + "/calendar/",
                    raw=True, expect="denied", forbidden_peers=("origin", "sink"))
                run(api + "-missing-source-uri", api=api, source="-", raw=True,
                    expect="denied", forbidden_peers=("origin", "sink"))
                run(api + "-http-source-uri", api=api, source=http.url + "/calendar/",
                    target=http.url + "/calendar/", raw=True, expect="denied",
                    forbidden_peers=("origin", "http"))
                run(api + "-missing-source-host", api=api, source="https:/calendar/", raw=True,
                    expect="denied", forbidden_peers=("origin", "sink"))
                run(api + "-source-mutated-foreign", api=api, target=sink.url + "/calendar/",
                    warm=True, mutate_source=sink.url + "/calendar/", expect="denied",
                    forbidden_peers=("sink",))
                run(api + "-authmethod-mutated-optout", api=api, target=sink.url + "/calendar/",
                    warm=True, mutate_method="plain/password", expect="denied", forbidden_peers=("sink",))
                run(api + "-source-mutated-old-origin", api=api, mutate_source=sink.url + "/calendar/")
                run(api + "-embedded-request-userinfo", api=api,
                    target=origin.url.replace("://", "://intruder:synthetic-other@") + "/userinfo/",
                    expect="denied", forbidden_paths=("/userinfo/",))
                run(api + "-hostname-case-equivalence", api=api,
                    source=origin.url.replace("127.0.0.1", "localhost") + "/calendar/",
                    target=origin.url.replace("127.0.0.1", "LOCALHOST") + "/calendar/")
                run(api + "-ordinary-source-crossport", api=api, method="plain/password",
                    target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, sink.url + "/calendar/")})
                run(api + "-ordinary-source-http", api=api, method="plain/password",
                    source=http.url + "/calendar/", target=http.url + "/calendar/")
            run("async-retarget-after-prepare", api="async", retarget=sink.url + "/calendar/",
                expect="denied", forbidden_peers=("origin", "sink"))
            run("async-retarget-after-warm-prepare", api="async", warm=True,
                retarget=sink.url + "/calendar/", expect="denied", forbidden_peers=("sink",))
            for api in ("put-sync", "put-async", "propfind-sync", "propfind-async"):
                method = "PUT" if api.startswith("put-") else "PROPFIND"
                for code in (307, 308):
                    run(f"{api}-{code}-same-origin-body", api=api, target=origin.url + "/redirect/",
                        redirects={"/redirect/": (code, "/calendar/")}, body_method=method)
                    run(f"{api}-{code}-foreign-body", api=api, target=origin.url + "/redirect/",
                        redirects={"/redirect/": (code, sink.url + "/calendar/")}, body_method=method,
                        expect="denied", forbidden_peers=("sink",))
            for api in ("sync", "async"):
                run(api + "-malformed-location", api=api, target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, "https://[")}, expect="denied", max_requests=1)
                run(api + "-userinfo-location", api=api, target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, origin.url.replace("://", "://intruder:synthetic-other@") + "/userinfo/")},
                    expect="denied", forbidden_paths=("/userinfo/",))
                run(api + "-redirect-loop", api=api, target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, "/redirect/")}, expect="failure", max_requests=31)
                run(api + "-safe-then-foreign-chain", api=api, target=origin.url + "/redirect/",
                    redirects={"/redirect/": (302, "/second/"), "/second/": (308, sink.url + "/calendar/")},
                    expect="denied", forbidden_peers=("sink",))
                run(api + "-proxy-auth-not-account-auth", api=api, expect="failure", proxy=True,
                    forbidden_peers=("origin", "sink"))
            run("async-cancel-before-send", api="async-cancel", expect="cancelled",
                forbidden_peers=("origin", "sink", "http", "untrusted"))
            run("webdav-default-source-uri-prepare", api="prepare", source="https://localhost/calendar/",
                target="-", no_io=True)
            run("webdav-default-port-explicit-uri-prepare", api="prepare", source="https://localhost/calendar/",
                target="https://localhost:443/calendar/", no_io=True)
            run("webdav-explicit-port-default-request-prepare", api="prepare", source="https://localhost:443/calendar/",
                target="https://localhost/calendar/", no_io=True)
            run("webdav-explicit-zero-port-refused", api="prepare", source="https://localhost/calendar/",
                target="https://localhost:0/calendar/", expect="denied", no_io=True)

            if arguments.lifecycle:
                for label, session, api in variants:
                    common = dict(session=session, api=api)
                    for scenario in ("missing-state", "malformed-state", "initially-paused",
                                     "binding-bad-uri", "binding-bad-state"):
                        run(label + "-" + scenario, **common, scenario=scenario,
                            expect="denied", no_io=True)
                    run(label + "-binding-valid", **common, scenario="binding-valid")
                    run(label + "-binding-unconfined", **common, method="plain/password",
                        scenario="binding-unconfined", expect="denied", no_io=True)
                    for scenario in ("pause-after-warm", "restore-retired", "change-active"):
                        run(label + "-" + scenario, **common, scenario=scenario, warm=True,
                            expect="denied", forbidden_paths=("/calendar/",))
                    for scenario in ("binding-valid", "binding-restore-uri"):
                        run(label + "-source-drift-" + scenario, **common, scenario=scenario,
                            mutate_source=origin.url + "/changed/", warm=True,
                            expect="denied", forbidden_paths=("/calendar/", "/changed/"))
                    for scenario in ("binding-valid", "binding-restore-method"):
                        run(label + "-method-drift-" + scenario, **common, scenario=scenario,
                            mutate_method="plain/password", warm=True,
                            expect="denied", forbidden_paths=("/calendar/",))
                for session in ("soup", "webdav"):
                    run(session + "-pause-after-prepare", session=session, api="async",
                        scenario="pause-after-prepare", expect="denied", no_io=True)
                    run(session + "-bound-uri-after-prepare", session=session, api="async",
                        scenario="binding-uri-after-prepare", retarget=origin.url + "/changed/",
                        expect="denied", no_io=True)

    failed = [row["name"] for row in outcomes if not row["passed"]]
    print(json.dumps({"total": len(outcomes), "passed": len(outcomes) - len(failed), "failed": failed}))
    if arguments.baseline:
        # Characterization still demands a working fixture, exact same-origin APIs,
        # and genuine certificate rejection. Protected policy failures are expected.
        required = ("completed", "quiet", "warmup", "success", "authenticated", "tlsRejected", "noHttp")
        return int(any(not value for row in outcomes if row["expectation"] in ("success", "tls")
                       for key, value in row["checks"].items() if key in required))
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
