#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
Mock Sonos household for trying the "For Sonos users" feature without real
speakers. Answers the SSDP search and the UPnP calls the firmware makes, and
opens the stream like a speaker would. Python 3 standard library only.

    python3 tools/mock_sonos.py                 # run in the same network as the device
    python3 tools/mock_sonos.py --broken        # speakers that cannot open the stream

All rooms live at the address of this computer:

    Living Room + Kitchen   a group, Living Room is the coordinator
    Bedroom                 a stereo pair (the second speaker is invisible)
    Kids & Co               a single speaker
    BRIDGE                  a bridge (never shown)

While it runs, type a command and press Enter:

    other   somebody plays something else on every speaker
    stop    somebody stops every speaker
    state   show what is loaded
"""
import argparse
import html
import re
import socket
import struct
import sys
import threading
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

SSDP_ADDR, SSDP_PORT, HTTP_PORT = "239.255.255.250", 1900, 1400
ST = "urn:schemas-upnp-org:device:ZonePlayer:1"

# (uuid, room, coordinator, extra attributes)
ROOMS = [
    ("RINCON_AAAAAAAAAAAA01400", "Living Room", "RINCON_AAAAAAAAAAAA01400", ""),
    ("RINCON_BBBBBBBBBBBB01400", "Kitchen", "RINCON_AAAAAAAAAAAA01400", ""),
    ("RINCON_CCCCCCCCCCCC01400", "Bedroom", "RINCON_CCCCCCCCCCCC01400", ""),
    ("RINCON_DDDDDDDDDDDD01400", "Bedroom", "RINCON_CCCCCCCCCCCC01400", 'Invisible="1"'),
    ("RINCON_EEEEEEEEEEEE01400", "Kids & Co", "RINCON_EEEEEEEEEEEE01400", ""),
    ("RINCON_999999999999901400", "BRIDGE", "RINCON_999999999999901400", 'IsZoneBridge="1"'),
]

ENVELOPE = ('<?xml version="1.0"?><s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" '
            's:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body>{}</s:Body></s:Envelope>')
FAULT = ('<s:Fault><faultcode>s:Client</faultcode><faultstring>UPnPError</faultstring><detail>'
         '<UPnPError xmlns="urn:schemas-upnp-org:control-1-0"><errorCode>{}</errorCode></UPnPError>'
         '</detail></s:Fault>')


def log(msg):
    print(f"{time.strftime('%H:%M:%S')}  {msg}", flush=True)


class Player:
    """Transport state. All rooms share it: they sit at the same address."""

    def __init__(self, broken):
        self.broken = broken
        self.lock = threading.Lock()
        self.uri, self.meta, self.state = "", "", "STOPPED"
        self.generation = 0

    def set_uri(self, uri, meta):
        with self.lock:
            self.generation += 1
            self.uri, self.meta, self.state = uri, meta, "STOPPED"

    def stop(self):
        with self.lock:
            self.generation += 1
            self.state = "STOPPED"

    def play(self):
        with self.lock:
            self.generation += 1
            gen, uri = self.generation, self.uri
            self.state = "TRANSITIONING"
        threading.Thread(target=self._listen, args=(gen, uri), daemon=True).start()

    def play_other(self):
        self.set_uri("x-sonosapi-stream:s24939?sid=254", "")
        with self.lock:
            self.state = "PLAYING"

    def _listen(self, gen, uri):
        """Reads the stream like a speaker until something else happens."""
        url = re.sub(r"^x-rincon-mp3radio://", "http://", uri)
        try:
            if self.broken or not url.startswith("http://"):
                raise OSError("cannot play this")
            with urllib.request.urlopen(url, timeout=5) as r:
                total, started = 0, time.time()
                while True:
                    chunk = r.read(4096)
                    if not chunk:
                        raise OSError("stream ended")
                    with self.lock:
                        if self.generation != gen:
                            return
                        if self.state != "PLAYING" and total > 8192:
                            self.state = "PLAYING"
                            log(f"   playing {url} ({r.headers.get('Content-Type')}, "
                                f"icy-name {r.headers.get('icy-name')!r})")
                    total += len(chunk)
                    if time.time() - started > 30:
                        log(f"   ... {total * 8 / (time.time() - started) / 1000:.0f} kbit/s")
                        total, started = 0, time.time()
        except OSError as e:
            with self.lock:
                if self.generation == gen:
                    self.state = "STOPPED"
                    log(f"   cannot play {url}: {e}")


def command(player, cmd):
    if cmd == "other":
        player.play_other()
        log("   now playing something else")
    elif cmd == "stop":
        player.stop()
        log("   stopped")
    elif cmd == "state":
        log(f"   {player.state} {player.uri or '(nothing loaded)'}")
    else:
        return False
    return True


def topology(ip):
    groups = {}
    for uuid, room, coordinator, extra in ROOMS:
        groups.setdefault(coordinator, []).append(
            f'<ZoneGroupMember UUID="{uuid}" Location="http://{ip}:{HTTP_PORT}/xml/device_description.xml" '
            f'ZoneName="{html.escape(room)}" Icon="" Configuration="1" SoftwareVersion="85.0-64200" {extra}/>')
    xml = "".join(f'<ZoneGroup Coordinator="{c}" ID="{c}:1">{"".join(m)}</ZoneGroup>'
                  for c, m in groups.items())
    return f"<ZoneGroupState><ZoneGroups>{xml}</ZoneGroups><VanishedDevices/></ZoneGroupState>"


def make_handler(player, ip):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *args):
            pass

        def reply(self, status, body):
            data = ENVELOPE.format(body).encode()
            self.send_response(status)
            self.send_header("Content-Type", 'text/xml; charset="utf-8"')
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(data)
            self.close_connection = True

        def do_GET(self):
            # The commands of the prompt, for scripts: /mock/other, /mock/stop, /mock/state
            if not command(player, self.path.rpartition("/")[2]):
                self.send_error(404)
                return
            data = f"{player.state} {player.uri}\n".encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_POST(self):
            body = self.rfile.read(int(self.headers.get("Content-Length", 0))).decode("utf-8", "replace")
            action = self.headers.get("SOAPACTION", "").strip('"').rpartition("#")[2]

            def arg(tag):
                m = re.search(rf"<{tag}>(.*?)</{tag}>", body, re.S)
                return html.unescape(m.group(1)) if m else ""

            def ok(inner=""):
                service = "ZoneGroupTopology" if action == "GetZoneGroupState" else "AVTransport"
                self.reply(200, f'<u:{action}Response xmlns:u="urn:schemas-upnp-org:service:{service}:1">'
                                f'{inner}</u:{action}Response>')

            if action == "GetZoneGroupState":
                log(f"{self.client_address[0]}  GetZoneGroupState")
                ok(f"<ZoneGroupState>{html.escape(topology(ip))}</ZoneGroupState>")
            elif action == "SetAVTransportURI":
                title = re.search(r"<dc:title>(.*?)</dc:title>", arg("CurrentURIMetaData"))
                log(f"{self.client_address[0]}  SetAVTransportURI {arg('CurrentURI')}"
                    f" (title {html.unescape(title.group(1)) if title else None!r})")
                player.set_uri(arg("CurrentURI"), arg("CurrentURIMetaData"))
                ok()
            elif action == "Play":
                log(f"{self.client_address[0]}  Play")
                player.play()
                ok()
            elif action == "Stop":
                log(f"{self.client_address[0]}  Stop")
                player.stop()
                ok()
            elif action == "GetMediaInfo":
                ok(f"<NrTracks>1</NrTracks><MediaDuration>NOT_IMPLEMENTED</MediaDuration>"
                   f"<CurrentURI>{html.escape(player.uri)}</CurrentURI>"
                   f"<CurrentURIMetaData>{html.escape(player.meta)}</CurrentURIMetaData>")
            elif action == "GetTransportInfo":
                ok(f"<CurrentTransportState>{player.state}</CurrentTransportState>"
                   f"<CurrentTransportStatus>OK</CurrentTransportStatus><CurrentSpeed>1</CurrentSpeed>")
            else:
                log(f"{self.client_address[0]}  unknown action {action!r}")
                self.reply(500, FAULT.format(401))

    return Handler


def ssdp(ip):
    """Answers searches for Sonos speakers (multicast and broadcast)."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if hasattr(socket, "SO_REUSEPORT"):
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    sock.bind(("", SSDP_PORT))
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                    struct.pack("4s4s", socket.inet_aton(SSDP_ADDR), socket.inet_aton(ip)))
    answer = ("HTTP/1.1 200 OK\r\n"
              "CACHE-CONTROL: max-age = 1800\r\n"
              "EXT:\r\n"
              f"LOCATION: http://{ip}:{HTTP_PORT}/xml/device_description.xml\r\n"
              "SERVER: Linux UPnP/1.0 Sonos/85.0-64200 (ZPS9)\r\n"
              f"ST: {ST}\r\n"
              f"USN: uuid:{ROOMS[0][0]}::{ST}\r\n"
              "X-RINCON-HOUSEHOLD: Sonos_mock\r\n\r\n").encode()
    last = {}
    while True:
        data, addr = sock.recvfrom(2048)
        if not data.startswith(b"M-SEARCH") or ST.encode() not in data:
            continue
        if time.time() - last.get(addr[0], 0) > 5:
            log(f"{addr[0]}  SSDP search")
        last[addr[0]] = time.time()
        sock.sendto(answer, addr)


def own_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("192.0.2.1", 9))     # no packet is sent
        return s.getsockname()[0]
    finally:
        s.close()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ip", default=own_ip(), help="address of this computer (default: %(default)s)")
    ap.add_argument("--broken", action="store_true", help="speakers accept the stream but cannot open it")
    ap.add_argument("--no-ssdp", action="store_true", help="do not answer searches (like another VLAN)")
    args = ap.parse_args()

    player = Player(args.broken)
    if not args.no_ssdp:
        threading.Thread(target=ssdp, args=(args.ip,), daemon=True).start()
    server = ThreadingHTTPServer(("", HTTP_PORT), make_handler(player, args.ip))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    log(f"Mock Sonos household at {args.ip}:{HTTP_PORT}" + (" (cannot open streams)" if args.broken else ""))

    for line in sys.stdin:
        if line.strip() and not command(player, line.strip()):
            print("commands: other, stop, state")
    threading.Event().wait()            # stdin closed: keep serving


if __name__ == "__main__":
    main()
