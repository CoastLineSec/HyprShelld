"""WireGuard configuration import and provider-owned tunnel activation."""

import base64
import ipaddress
import json
import os
import re
import secrets
import uuid
from pathlib import Path

from common import (
    NET,
    NM,
    NMP,
    RUNTIME,
    Unavailable,
    V,
    call,
    command,
    directory,
    ident,
    jsonfile,
    need,
    networkd_ready,
    nm_actives,
    owner,
    profile_directory,
    props,
    put,
    root,
    start_session,
    stop_and_clean,
    stored,
    wait_for,
    write_json,
)

UUID = r"[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}"
PREFIX = "hswg"
NETWORK = Path("/run/systemd/network")


def key(value):
    need(len(value) == 44, "Invalid WireGuard key.")
    try:
        decoded = base64.b64decode(value, validate=True)
    except ValueError:
        raise Unavailable("Invalid WireGuard key.") from None
    need(
        len(decoded) == 32 and any(decoded) and base64.b64encode(decoded).decode() == value,
        "Invalid WireGuard key.",
    )
    return value


def number(value, low, high):
    need(
        re.fullmatch(r"[0-9]{1,5}", value) and low <= int(value) <= high,
        "Invalid number in the WireGuard configuration.",
    )
    return int(value)


def endpoint(value):
    m = re.fullmatch(r"(?:\[([0-9a-fA-F:.]+)\]|([a-zA-Z0-9.-]{1,253})):([0-9]{1,5})", value)
    need(m, "Enter a WireGuard endpoint with a hostname or IP address and port.")
    if m[1]:
        host = "[" + str(ipaddress.IPv6Address(m[1])) + "]"
    else:
        host = m[2]
        need(
            all(
                re.fullmatch(r"[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?", p)
                for p in host.rstrip(".").split(".")
            ),
            "Invalid WireGuard endpoint hostname.",
        )
    return host + ":" + str(number(m[3], 1, 65535))


def parse(text):
    need(
        isinstance(text, str) and len(text.encode()) <= 65536,
        "Select a WireGuard configuration up to 64 KiB.",
    )
    result = {"peers": [], "Address": [], "DNS": []}
    target = None
    for raw in text.splitlines():
        line = raw.partition("#")[0].strip()
        if not line:
            continue
        if line == "[Interface]":
            need(target is None, "Only one WireGuard interface can be imported.")
            target = result
            continue
        if line == "[Peer]":
            need(target is not None and len(result["peers"]) < 64, "Invalid WireGuard peer section.")
            target = {"AllowedIPs": []}
            result["peers"].append(target)
            continue
        field, sep, value = line.partition("=")
        field, value = field.strip(), value.strip()
        need(target is not None and sep and value, "Invalid WireGuard configuration line.")
        interface = target is result
        allowed = (
            ("PrivateKey", "Address", "DNS", "ListenPort", "MTU")
            if interface
            else ("PublicKey", "PresharedKey", "AllowedIPs", "Endpoint", "PersistentKeepalive")
        )
        need(
            field in allowed,
            "This profile uses unsupported directives. Import plain WireGuard settings without hooks, custom tables or scripts.",
        )
        if field in ("Address", "DNS", "AllowedIPs"):
            entries = [v.strip() for v in value.split(",")]
            conv = {
                "Address": ipaddress.ip_interface,
                "DNS": ipaddress.ip_address,
                "AllowedIPs": ipaddress.ip_network,
            }[field]
            need(
                len(target[field]) + len(entries) <= 128 and all("%" not in v for v in entries),
                "Invalid address or DNS list.",
            )
            try:
                target[field].extend(str(conv(v)) for v in entries)
            except ValueError:
                raise Unavailable("Invalid network address, allowed prefix or DNS server.") from None
        else:
            need(field not in target, "Duplicate WireGuard setting.")
            if field.endswith("Key"):
                target[field] = key(value)
            elif field == "Endpoint":
                target[field] = endpoint(value)
            elif field == "MTU":
                target[field] = number(value, 576, 65535)
            else:
                target[field] = number(value, 0, 65535)
    need(
        result.get("PrivateKey") and result["Address"] and result["peers"],
        "A tunnel requires a private key, interface address and peer.",
    )
    need(
        all(p.get("PublicKey") and p["AllowedIPs"] for p in result["peers"]),
        "Each peer needs a public key and allowed IP ranges.",
    )
    need(len({p["PublicKey"] for p in result["peers"]}) == len(result["peers"]), "Duplicate WireGuard peer.")
    prefixes = [a for p in result["peers"] for a in p["AllowedIPs"]]
    need(len(set(prefixes)) == len(prefixes), "A prefix may belong to only one peer.")
    return result


def name(value):
    need(
        isinstance(value, str) and 0 < len(value.strip()) <= 64 and all(c.isprintable() for c in value),
        "Enter a tunnel name of up to 64 characters.",
    )
    return value.strip()


def nm_settings(config, label, dev):
    import pwd

    user = pwd.getpwuid(os.getuid()).pw_name
    result = {
        "connection": {
            "id": V("s", name(label)),
            "uuid": V("s", str(uuid.uuid4())),
            "type": V("s", "wireguard"),
            "interface-name": V("s", dev),
            "autoconnect": V("b", False),
            "permissions": V("as", ["user:" + user + ":"]),
        }
    }
    rows = []
    for peer in config["peers"]:
        row = {"public-key": V("s", peer["PublicKey"]), "allowed-ips": V("as", peer["AllowedIPs"])}
        if "Endpoint" in peer:
            row["endpoint"] = V("s", peer["Endpoint"])
        if "PresharedKey" in peer:
            row["preshared-key"] = V("s", peer["PresharedKey"])
            row["preshared-key-flags"] = V("u", 0)
        if "PersistentKeepalive" in peer:
            row["persistent-keepalive"] = V("u", peer["PersistentKeepalive"])
        rows.append(row)
    wg = {
        "private-key": V("s", config["PrivateKey"]),
        "private-key-flags": V("u", 0),
        "peers": V("aa{sv}", rows),
    }
    if "MTU" in config:
        wg["mtu"] = V("u", config["MTU"])
    if "ListenPort" in config:
        wg["listen-port"] = V("u", config["ListenPort"])
    result["wireguard"] = wg
    for family in (4, 6):
        address = [
            ipaddress.ip_interface(s)
            for s in config["Address"]
            if ipaddress.ip_interface(s).version == family
        ]
        dns = [s for s in config["DNS"] if ipaddress.ip_address(s).version == family]
        result["ipv" + str(family)] = {"method": V("s", "manual" if address else "disabled")}
        if address:
            result["ipv" + str(family)]["address-data"] = V(
                "aa{sv}",
                [{"address": V("s", str(a.ip)), "prefix": V("u", a.network.prefixlen)} for a in address],
            )
        if dns:
            result["ipv" + str(family)]["dns-data"] = V("as", dns)
    return result


def nm_profiles():
    service = owner(NM)
    if not service:
        return {}
    settings = NMP + "/Settings"
    active = nm_actives(service)
    results = {}
    for path in call(service, settings, NM + ".Settings", "ListConnections")[0]:
        try:
            cfg = call(service, path, NM + ".Settings.Connection", "GetSettings")[0]["connection"]
        except (Unavailable, KeyError):
            continue
        if cfg.get("type") not in ("vpn", "wireguard"):
            continue
        a = next((k for k, v in active.items() if v.get("Connection") == path), "")
        uid = cfg["uuid"]
        results[uid] = {
            "id": "nm:" + uid,
            "name": cfg["id"],
            "active": bool(a),
            "type": cfg["type"],
            "provider": "NetworkManager",
            "path": path,
            "activePath": a,
            "owner": service,
        }
    return results


def inventory():
    rows = [
        {k: v for k, v in r.items() if k not in ("path", "activePath", "owner")}
        for r in nm_profiles().values()
    ]
    for k, row in stored().items():
        if row.get("uid") != os.getuid():
            continue
        rows.append(
            {
                "id": "native:" + k,
                "name": row["name"],
                "type": "wireguard",
                "provider": "systemd-networkd",
                "active": (RUNTIME / (k + ".info")).is_file(),
            }
        )
    return sorted(rows, key=lambda r: (not r["active"], r["name"].casefold(), r["id"]))


def import_tunnel(req):
    config = parse(req.get("config", ""))
    label = name(req.get("name", ""))
    k = "wg-" + secrets.token_hex(6)
    dev = PREFIX + k[3:13]
    if req.get("provider") == "nm":
        service = owner(NM)
        need(service, "NetworkManager is unavailable.")
        call(
            service,
            NMP + "/Settings",
            NM + ".Settings",
            "AddConnection2",
            "(a{sa{sv}}ua{sv})",
            (nm_settings(config, label, dev), 1, {}),
            interactive=True,
        )
    else:
        uid = root()
        need(
            req.get("provider") == "native" and networkd_ready(),
            "Native tunnels require systemd-networkd 262 or later.",
        )
        need(not owner(NM), "NetworkManager now manages this system. Refresh before importing.")
        store = profile_directory(uid, create=True)
        write_json(store / (k + ".secret"), config)
        try:
            write_json(store / (k + ".info"), {"name": label, "dev": dev, "uid": uid}, 0o644)
        except BaseException:
            (store / (k + ".secret")).unlink(missing_ok=True)
            raise


def action(req, verb):
    backend, sep, identifier = req.get("id", "").partition(":")
    need(sep, "Select a saved tunnel.")
    if backend == "nm":
        ident(identifier, UUID)
        row = nm_profiles().get(identifier)
        need(row, "The selected VPN is no longer available.")
        if verb == "up" and not row["active"]:
            service = row["owner"]
            active = call(
                service, NMP, NM, "ActivateConnection", "(ooo)", (row["path"], "/", "/"), interactive=True
            )[0]

            def connected():
                state = props(service, active, NM + ".Connection.Active").get("State", 0)
                need(state < 3, "VPN activation failed. Check the provider credentials or plugin.")
                return state == 2

            wait_for(connected, 35, "VPN activation is still pending in NetworkManager.")
        elif verb == "down" and row["active"]:
            call(row["owner"], NMP, NM, "DeactivateConnection", "(o)", (row["activePath"],), interactive=True)
        elif verb == "forget":
            need(not row["active"], "Disconnect the VPN before removing it.")
            call(row["owner"], row["path"], NM + ".Settings.Connection", "Delete", interactive=True)
        return
    need(backend == "native", "Unknown VPN provider.")
    uid = root()
    k = ident(identifier, r"wg-[a-f0-9]{12}")
    store = profile_directory(uid)
    meta = stored(uid).get(k)
    need(meta and meta.get("uid") == uid, "The selected native tunnel does not belong to this user.")
    if verb == "forget":
        need(not (RUNTIME / (k + ".info")).exists(), "Disconnect the tunnel before removing it.")
        (store / (k + ".info")).unlink()
        (store / (k + ".secret")).unlink(missing_ok=True)
    elif verb == "up":
        need(
            networkd_ready() and not owner(NM),
            "Use the NetworkManager import on a system managed by NetworkManager.",
        )
        need(
            not (RUNTIME / (k + ".info")).exists() and not (Path("/sys/class/net") / meta["dev"]).exists(),
            "The tunnel interface is already in use.",
        )
        write_json(RUNTIME / (k + ".info"), {"dev": meta["dev"], "uid": uid}, 0o644)
        start_session(k, stop_native)
    elif verb == "down":
        stop_and_clean(k, stop_native)


def file_paths(k):
    return [NETWORK / ("00-hyprshelld-" + k + suffix) for suffix in (".netdev", ".network")]


def start_native(k, session):
    store = profile_directory(session["uid"])
    conf = jsonfile(store / (k + ".secret"))
    dev = session["dev"]
    need(owner(NET) and not owner(NM), "Native tunnel management is unavailable.")
    need(not (Path("/sys/class/net") / dev).exists(), "The tunnel interface name is in use.")
    files = file_paths(k)
    need(not any(os.path.lexists(f) for f in files), "The tunnel configuration name is in use.")
    directory(NETWORK, 0o755)
    table = 30000 + int(k[3:7], 16) % 20000
    default = {
        ipaddress.ip_network(a).version
        for p in conf["peers"]
        for a in p["AllowedIPs"]
        if ipaddress.ip_network(a).prefixlen == 0
    }
    priority = 30000 + int(k[7:11], 16) % 1000 * 2
    for version in sorted(default):
        rules = json.loads(command("/usr/bin/ip", "-j", "-" + str(version), "rule", "show"))
        routes = json.loads(command("/usr/bin/ip", "-j", "-" + str(version), "route", "show", "table", "all"))
        need(
            not any(
                r.get("priority") in (priority, priority + 1) or str(r.get("table")) == str(table)
                for r in rules
            )
            and not any(str(r.get("table")) == str(table) for r in routes),
            "A routing table for this tunnel is already in use.",
        )
    head = "# HyprShelld " + k + "\n"
    netdev = head + "[NetDev]\nName=" + dev + "\nKind=wireguard\n"
    netdev += "Description=HyprShelld " + k + "\n"
    if "MTU" in conf:
        netdev += "MTUBytes=" + str(conf["MTU"]) + "\n"
    netdev += "[WireGuard]\nPrivateKey=" + conf["PrivateKey"] + "\n"
    if "ListenPort" in conf:
        netdev += "ListenPort=" + str(conf["ListenPort"]) + "\n"
    if default:
        netdev += "FirewallMark=" + str(table) + "\n"
    network = (
        head
        + f"[Match]\nName={dev}\nKind=wireguard\n[Network]\nDHCP=no\nIPv6AcceptRA=no\nLinkLocalAddressing=no\n"
    )
    for a in conf["Address"]:
        network += "Address=" + a + "\n"
    for a in conf["DNS"]:
        network += "DNS=" + a + "\n"
    if conf["DNS"] and default:
        network += "Domains=~.\n"
    for p in conf["peers"]:
        netdev += "\n[WireGuardPeer]\nPublicKey=" + p["PublicKey"] + "\n"
        for field in ("Endpoint", "PresharedKey", "PersistentKeepalive"):
            if field in p:
                netdev += field + "=" + str(p[field]) + "\n"
        for a in p["AllowedIPs"]:
            netdev += "AllowedIPs=" + a + "\n"
            family = ipaddress.ip_network(a).version
            network += f"\n[Route]\nDestination={a}\nTable={table if family in default else 254}\n"
    for version in sorted(default):
        common = "\n[RoutingPolicyRule]\nFamily=ipv" + str(version) + "\n"
        network += common + f"Priority={priority}\nTable=main\nSuppressPrefixLength=0\n"
        network += common + f"Priority={priority + 1}\nFirewallMark={table}\nInvertRule=yes\nTable={table}\n"
    import grp

    # networkd runs as systemd-network. Only that group and root may read keys.
    keypath = files[0]
    put(keypath, netdev, 0o600)
    os.chown(keypath, 0, grp.getgrnam("systemd-network").gr_gid)
    os.chmod(keypath, 0o640)
    put(files[1], network, 0o644)
    command("/usr/bin/networkctl", "--no-reconfigure", "reload")

    def configured():
        if not (Path("/sys/class/net") / dev).exists():
            return False
        row = json.loads(command("/usr/bin/networkctl", "--json=short", "status", dev))
        return row.get("AdministrativeState") == "configured" and row.get("NetworkFile") == str(files[1])

    wait_for(configured, 20, "networkd could not configure the imported WireGuard tunnel.")
    session["index"] = int((Path("/sys/class/net") / dev / "ifindex").read_text())
    write_json(RUNTIME / (k + ".info"), session, 0o644)


def stop_native(k, session):
    files = file_paths(k)
    for path in files:
        if path.exists():
            need(
                path.read_text().startswith("# HyprShelld " + k + "\n"),
                "A managed tunnel file changed owner.",
            )
            path.unlink()
    dev = session["dev"]
    idx = Path("/sys/class/net") / dev / "ifindex"
    if idx.exists():
        row = json.loads(command("/usr/bin/ip", "-d", "-j", "link", "show", "dev", dev))[0]
        if row.get("linkinfo", {}).get("info_kind") == "wireguard" and (
            session.get("index") == row["ifindex"]
            if "index" in session
            else row.get("ifalias") == "HyprShelld " + k
        ):
            command("/usr/bin/ip", "link", "delete", "dev", dev)
    if owner(NET):
        command("/usr/bin/networkctl", "--no-reconfigure", "reload")
