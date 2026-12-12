"""Lifecycle of an IPv4 personal hotspot and its uplink restriction."""

import ipaddress
import json
import os
import re
import secrets
import socket
import uuid
from pathlib import Path

from common import (
    IWD,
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
    iwd_devices,
    need,
    networkd_ready,
    nm_actives,
    nm_devices,
    owner,
    props,
    put,
    root,
    sessions,
    start_session,
    stop_and_clean,
    valid_if,
    wait_for,
    write_json,
)

NETWORK = Path("/run/systemd/network")
FW = "org.fedoraproject.FirewallD1"
FWPATH = "/org/fedoraproject/FirewallD1"
FZONE = FW + ".zone"
ZONE = "hs-hotspot"


def upstreams():
    rows = json.loads(command("/usr/bin/ip", "-4", "-j", "route", "show", "default"))
    return list(
        dict.fromkeys(
            r["dev"]
            for r in sorted(rows, key=lambda a: a.get("metric", 0))
            if r.get("dev") and "linkdown" not in r.get("flags", [])
        )
    )


def adapters():
    nm = nm_devices()
    result = []
    for name, (svc, path, d) in nm.items():
        if d.get("DeviceType") != 2:
            continue
        wifi = props(svc, path, NM + ".Device.Wireless")
        if int(wifi.get("WirelessCapabilities", 0)) & 0x40:
            result.append({"name": name, "provider": "nm", "index": socket.if_nametoindex(name)})
    for name, (_, _, _, adapter) in iwd_devices().items():
        if name not in nm and "ap" in adapter.get("SupportedModes", []) and networkd_ready():
            result.append({"name": name, "provider": "native", "index": socket.if_nametoindex(name)})
    return result


def pick_network():
    existing = [
        ipaddress.ip_network(r["dst"], strict=False)
        for r in json.loads(command("/usr/bin/ip", "-j", "-4", "route", "show", "table", "all"))
        if r.get("dst") and r["dst"] != "default"
    ]
    for i in range(64, 224):
        candidate = ipaddress.ip_network(f"10.83.{i}.0/24")
        if not any(candidate.overlaps(n) for n in existing):
            return candidate
    raise Unavailable("There is no free subnet available for the hotspot.")


def fw_zone(fw, iface):
    return call(fw, FWPATH, FZONE, "getZoneOfInterface", "(s)", (iface,))[0]


def start(req):
    uid = root()
    iface = valid_if(req.get("interface"))
    uplink = valid_if(req.get("uplink"))
    ssid = req.get("ssid")
    password = req.get("password")
    need(
        isinstance(ssid, str) and ssid and len(ssid.encode()) <= 32 and all(c.isprintable() for c in ssid),
        "Enter a Wi-Fi name of 1–32 bytes.",
    )
    need(
        isinstance(password, str) and 8 <= len(password) <= 63 and all(32 <= ord(c) <= 126 for c in password),
        "Enter a Wi-Fi password of 8–63 printable ASCII characters.",
    )
    candidates = adapters()
    candidate = next(
        (
            a
            for a in candidates
            if a["name"] == iface and a["provider"] == req.get("provider") and a["index"] == req.get("index")
        ),
        None,
    )
    need(candidate, "The Wi-Fi adapter or its network service has changed.")
    need(
        not any(s.get("interface") == iface for s in sessions().values()),
        "This adapter already hosts a hotspot.",
    )
    need(
        uplink != iface and uplink in upstreams(),
        "Choose another connected uplink before sharing this radio.",
    )
    # A full-tunnel VPN can be enforced by policy routes outside the main table.
    # Refuse to share an underlying interface when the effective route disagrees.
    active_route = json.loads(command("/usr/bin/ip", "-4", "-j", "route", "get", "192.0.2.1"))[0].get("dev")
    need(
        active_route == uplink,
        "The selected uplink is not the effective route. Review any VPN or routing policy first.",
    )
    fw = owner(FW)
    if fw:
        need(
            ZONE in call(fw, FWPATH, FZONE, "getZones")[0],
            "Install or reload the HyprShelld hotspot firewalld zone first.",
        )
        if candidate["provider"] == "native":
            need(
                fw_zone(fw, iface) in ("", ZONE),
                "This adapter is already assigned to an administrator firewall zone.",
            )
    if candidate["provider"] == "native":
        need(owner(NET), "Native hotspots require systemd-networkd.")
        # A running networkd with selective reload avoids disturbing unrelated links.
        version = re.match(r"systemd (\d+)", command("/usr/bin/networkctl", "--version"))
        need(version and int(version[1]) >= 262, "Native hotspots require systemd-networkd 262 or later.")
        devices = iwd_devices()
        need(
            devices[iface][2].get("Mode") == "station", "Switch the radio to station mode before sharing it."
        )
    k = "ap-" + secrets.token_hex(6)
    cfg = {
        "uid": uid,
        "name": ssid,
        "interface": iface,
        "index": candidate["index"],
        "uplink": uplink,
        "upIndex": socket.if_nametoindex(uplink),
        "provider": candidate["provider"],
        "subnet": str(pick_network()),
        "uuid": str(uuid.uuid4()),
    }
    write_json(RUNTIME / (k + ".secret"), {"password": password})
    write_json(RUNTIME / (k + ".info"), cfg, 0o644)
    start_session(k, cleanup)


def stop(req):
    uid = root()
    k = ident(req.get("id"), r"ap-[a-f0-9]{12}")
    cfg = sessions().get(k)
    need(cfg and uid in (0, cfg["uid"]), "This hotspot belongs to another user or has already stopped.")
    stop_and_clean(k, cleanup)


def guard(k, cfg):
    table = "hs_ap_" + k[3:]
    # Only administrator-approved names and DHCP-selected /24 values enter these nft rules.
    ap = valid_if(cfg["interface"])
    up = valid_if(cfg["uplink"])
    subnet = ipaddress.ip_network(cfg["subnet"])
    dns = "udp dport 53 accept\n tcp dport 53 accept" if cfg["provider"] == "nm" else ""
    rules = f'''table inet {table} {{
 chain local {{
  type filter hook input priority -15; policy accept;
  iifname "{ap}" jump clients
 }}
 chain clients {{
  meta nfproto ipv4 udp dport 67 accept
  {dns}
  drop
 }}
 chain transit {{
  type filter hook forward priority -15; policy accept;
  iifname "{ap}" oifname "{up}" ip saddr {subnet} accept
  iifname "{ap}" drop
  iifname "{up}" oifname "{ap}" ip daddr {subnet} ct state established,related accept
  oifname "{ap}" drop
 }}
}}
'''
    if cfg["provider"] == "native":
        rules += f'''table ip {table} {{
 chain nat {{
  type nat hook postrouting priority 100; policy accept;
  iifname "{ap}" oifname "{up}" ip saddr {subnet} masquerade
 }}
}}
'''
    command("/usr/bin/nft", "-f", "-", data=rules.encode())


def forwarding_path(iface):
    return Path("/proc/sys/net/ipv4/conf") / valid_if(iface) / "forwarding"


def boot(k, cfg, helper):
    ap, up = cfg["interface"], cfg["uplink"]
    need(
        socket.if_nametoindex(ap) == cfg["index"] and socket.if_nametoindex(up) == cfg["upIndex"],
        "An adapter has changed.",
    )
    need(up in upstreams(), "The uplink disconnected.")
    secret = json.loads((RUNTIME / (k + ".secret")).read_text())["password"]
    guard(k, cfg)
    address = next(ipaddress.ip_network(cfg["subnet"]).hosts())
    if cfg["provider"] == "nm":
        devices = nm_devices()
        need(ap in devices, "The selected adapter is no longer managed by NetworkManager.")
        service, path, _ = devices[ap]
        cfg["oldProfile"] = None
        for d in nm_actives(service).values():
            if path in d.get("Devices", []) and d.get("Type") == "802-11-wireless":
                cfg["oldProfile"] = d.get("Uuid")
        write_json(RUNTIME / (k + ".info"), cfg, 0o644)
        # A volatile profile cannot auto-start a hotspot after reboot/disconnect.
        profile = {
            "connection": {
                "id": V("s", cfg["name"]),
                "uuid": V("s", cfg["uuid"]),
                "type": V("s", "802-11-wireless"),
                "interface-name": V("s", ap),
                "autoconnect": V("b", False),
                "zone": V("s", ZONE),
            },
            "802-11-wireless": {
                "mode": V("s", "ap"),
                "ssid": V("ay", cfg["name"].encode()),
                "ap-isolation": V("i", 1),
            },
            "802-11-wireless-security": {
                "key-mgmt": V("s", "wpa-psk"),
                "proto": V("as", ["rsn"]),
                "psk": V("s", secret),
            },
            "ipv4": {
                "method": V("s", "shared"),
                "address-data": V("aa{sv}", [{"address": V("s", str(address)), "prefix": V("u", 24)}]),
            },
            "ipv6": {"method": V("s", "disabled")},
        }
        _, active, _ = call(
            service,
            NMP,
            NM,
            "AddAndActivateConnection2",
            "(a{sa{sv}}ooa{sv})",
            (profile, path, "/", {"persist": V("s", "volatile")}),
        )

        def ready():
            state = props(service, active, NM + ".Connection.Active").get("State", 0)
            need(state < 3, "NetworkManager could not start a secured hotspot on this adapter.")
            return state == 2

        wait_for(ready, 25, "NetworkManager did not activate the hotspot.")
    else:
        service, path, d, _ = iwd_devices()[ap]
        need(ap not in nm_devices() and d.get("Mode") == "station", "The Wi-Fi provider changed.")
        fw = owner(FW)
        if fw:
            need(fw_zone(fw, ap) in ("", ZONE), "Firewall assignment changed.")
            if not fw_zone(fw, ap):
                cfg["addedZone"] = True
                write_json(RUNTIME / (k + ".info"), cfg, 0o644)
                call(fw, FWPATH, FZONE, "addInterface", "(ss)", (ZONE, ap))
        f = NETWORK / ("00-hyprshelld-" + k + ".network")
        directory(NETWORK, 0o755)
        need(not os.path.lexists(f), "The hotspot network file already exists.")
        cfg["forwardOriginal"] = {n: forwarding_path(n).read_text().strip() for n in (ap, up)}
        write_json(RUNTIME / (k + ".info"), cfg, 0o644)
        text = (
            f"# HyprShelld {k}\n[Match]\nName={ap}\nWLANInterfaceType=ap\n[Network]\n"
            f"Address={address}/24\nDHCP=no\nDHCPServer=yes\nLinkLocalAddressing=no\nIPv6AcceptRA=no\n"
            f"[DHCPServer]\nPersistLeases=no\nServerAddress={address}/24\nUplinkInterface={up}\nEmitDNS=yes\n"
        )
        put(f, text, 0o644)
        cfg["iwdOwner"] = service
        write_json(RUNTIME / (k + ".info"), cfg, 0o644)
        call(
            service,
            path,
            "org.freedesktop.DBus.Properties",
            "Set",
            "(ssv)",
            (IWD + ".Device", "Mode", V("s", "ap")),
        )
        wait_for(
            lambda: iwd_devices().get(ap, ("", "", {}))[2].get("Mode") == "ap",
            8,
            "iwd did not enter access point mode.",
        )
        call(service, path, IWD + ".AccessPoint", "Start", "(ss)", (cfg["name"], secret))
        command(str(helper / "hyprshelld-ap-isolate"), ap)
        command("/usr/bin/networkctl", "--no-reconfigure", "reload")
        command("/usr/bin/networkctl", "reconfigure", ap)

        def ready():
            data = json.loads(command("/usr/bin/networkctl", "--json=short", "status", ap))
            return data.get("NetworkFile") == str(f) and data.get("AdministrativeState") == "configured"

        wait_for(ready, 16, "networkd did not accept the scoped hotspot DHCP configuration.")
        for n in (ap, up):
            forwarding_path(n).write_text("1")
    (RUNTIME / (k + ".secret")).unlink(missing_ok=True)


def still_running(cfg):
    try:
        ap, up = cfg["interface"], cfg["uplink"]
        if (
            socket.if_nametoindex(ap) != cfg["index"]
            or socket.if_nametoindex(up) != cfg["upIndex"]
            or up not in upstreams()
        ):
            return False
        if json.loads(command("/usr/bin/ip", "-4", "-j", "route", "get", "192.0.2.1"))[0].get("dev") != up:
            return False
        if cfg["provider"] == "nm":
            service = owner(NM)
            return bool(
                service
                and any(
                    d.get("Uuid") == cfg["uuid"] and d.get("State") == 2 for d in nm_actives(service).values()
                )
            )
        dev = iwd_devices().get(ap)
        return bool(
            ap not in nm_devices()
            and dev
            and dev[0] == cfg.get("iwdOwner")
            and dev[2].get("Mode") == "ap"
            and props(dev[0], dev[1], IWD + ".AccessPoint").get("Started")
        )
    except (OSError, Unavailable):
        return False


def cleanup(k, cfg):
    ap = cfg["interface"]
    table = "hs_ap_" + k[3:]
    if cfg["provider"] == "nm":
        service = owner(NM)
        if service:
            actives = nm_actives(service)
            for p, d in actives.items():
                if d.get("Uuid") == cfg["uuid"]:
                    call(service, NMP, NM, "DeactivateConnection", "(o)", (p,))
            devices = nm_devices()
            old = cfg.get("oldProfile")
            if (
                old
                and ap in devices
                and not any(
                    d.get("Uuid") != cfg["uuid"] and devices[ap][1] in d["Devices"] for d in actives.values()
                )
            ):
                try:
                    profile = call(
                        service, NMP + "/Settings", NM + ".Settings", "GetConnectionByUuid", "(s)", (old,)
                    )[0]
                    call(service, NMP, NM, "ActivateConnection", "(ooo)", (profile, devices[ap][1], "/"))
                except Unavailable:
                    pass
    else:
        dev = iwd_devices().get(ap)
        same = Path("/sys/class/net") / ap / "ifindex"
        if (
            same.exists()
            and int(same.read_text()) == cfg["index"]
            and ap not in nm_devices()
            and dev
            and dev[0] == cfg.get("iwdOwner")
            and dev[2].get("Mode") == "ap"
        ):
            state = props(dev[0], dev[1], IWD + ".AccessPoint")
            if not state.get("Started") or state.get("Name") == cfg["name"]:
                if state.get("Started"):
                    call(dev[0], dev[1], IWD + ".AccessPoint", "Stop")
                call(
                    dev[0],
                    dev[1],
                    "org.freedesktop.DBus.Properties",
                    "Set",
                    "(ssv)",
                    (IWD + ".Device", "Mode", V("s", "station")),
                )
        f = NETWORK / ("00-hyprshelld-" + k + ".network")
        if f.exists() and f.read_text().startswith("# HyprShelld " + k + "\n"):
            f.unlink()
            if owner(NET):
                command("/usr/bin/networkctl", "--no-reconfigure", "reload")
                if same.exists() and int(same.read_text()) == cfg["index"] and ap not in nm_devices():
                    command("/usr/bin/networkctl", "reconfigure", ap)
        for n, old in cfg.get("forwardOriginal", {}).items():
            flag = forwarding_path(n)
            index = Path("/sys/class/net") / n / "ifindex"
            if (
                index.exists()
                and int(index.read_text()) == (cfg["index"] if n == ap else cfg["upIndex"])
                and flag.read_text().strip() == "1"
            ):
                flag.write_text(old)
        fw = owner(FW)
        if cfg.get("addedZone") and fw and fw_zone(fw, ap) == ZONE:
            call(fw, FWPATH, FZONE, "removeInterface", "(ss)", (ZONE, ap))
    present = json.loads(command("/usr/bin/nft", "-j", "list", "tables"))
    for row in present.get("nftables", []):
        t = row.get("table", {})
        if t.get("name") == table and t.get("family") in ("ip", "inet"):
            command("/usr/bin/nft", "delete", "table", t["family"], table)
    (RUNTIME / (k + ".secret")).unlink(missing_ok=True)
