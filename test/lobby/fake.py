#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Parrot Cart
"""test/lobby/fake.py: a stand-in for the FujiNet game lobby, for the tests.

  fake.py serve ROOMS.json PORTFILE [--log FILE] [--fail CODE] [--tnfs URL]
                [--gone TEXT@N]
      answers GET /view the way lobby.fujinet.online does (src/lobby.h has
      the format): platform=coleco, bin=1 for the 189-byte records, pagesize
      and offset (or page) for a page, 404 past the last room. ROOMS.json is a
      list of /view's JSON records (t g s u c r o m p). It listens on
      127.0.0.1 on a free port, which it writes to PORTFILE, and logs a line a
      request to FILE ("GET /view?..." or "NOT GET ..."). --fail CODE answers
      every /view with that HTTP status. --tnfs URL puts URL in place of the
      clients' "tnfs://apps.test/" (the TNFS server a test runs). --gone
      TEXT@N: after N answers to /view, the rooms whose server URL has TEXT
      in it have left.

  fake.py clients DIR
      the game clients rooms.json names, for a test's TNFS server
      (test/wifi/tnfsserv.py DIR): FujiNet games (a ColecoVision header and
      FUJI at $7CFC) at tankduel/coleco/tankduel.col (32K) and
      rally/coleco/rally.col (40K); trader/coleco/trader.col, 16K, a plain
      cartridge; wordgrid/coleco/wordgrid.rom, 32K with no FUJI. maze.col
      isn't there.

  fake.py creds FILE SSID PASSWORD
      the Wi-Fi adapter's model's saved network (its --creds FILE), so it
      comes up online without a plugin joining.
"""
import http.server
import json
import struct
import sys
import urllib.parse

REC = 189


def field(s, w):
    b = s.encode("latin-1", "replace")[: w - 1]
    return b + b"\0" * (w - len(b))


def record(r):
    return (bytes([r["t"]]) + field(r["g"], 17) + field(r["s"], 33) + field(r["u"], 65) + field(r["c"], 65) +
            field(r["r"], 3) + bytes([r["o"], r["p"], r["m"]]) + b"\0\0")


def serve(rooms_file, port_file, log_file=None, fail=None, tnfs=None, gone=None):
    rooms = [r for r in json.load(open(rooms_file))]
    if tnfs:
        for r in rooms:
            r["c"] = r["c"].replace("tnfs://apps.test/", tnfs)
    log = open(log_file, "a", buffering=1) if log_file else None
    views = [0]

    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def answer(self, code, body, kind):
            self.send_response(code)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def json(self, code, obj):
            self.answer(code, json.dumps(obj).encode(), "application/json; charset=utf-8")

        def do_GET(self):
            if log:
                log.write("GET %s\n" % self.path)
            u = urllib.parse.urlsplit(self.path)
            q = dict(urllib.parse.parse_qsl(u.query))
            if u.path == "/version":
                return self.json(200, {"success": True, "version": "fake lobby"})
            if u.path != "/view":
                return self.json(404, {"success": False, "message": "no such page"})
            if fail:
                return self.json(fail, {"success": False, "message": "failing on purpose"})
            if "platform" not in q:
                return self.json(400, {"success": False, "message": "you need to submit a platform"})
            views[0] += 1
            mine = rooms if q["platform"] == "coleco" else []
            if gone and views[0] > gone[1]:
                mine = [r for r in mine if gone[0] not in r["u"]]
            size = int(q.get("pagesize", "0") or 0) or len(mine) or 1
            off = int(q["offset"]) if "offset" in q else (int(q.get("page", "1")) - 1) * size
            part = mine[off:off + size]
            if not part:
                return self.json(404, {"success": False, "message": "No servers available for %s" % q["platform"]})
            if q.get("bin") == "1":
                body = bytes([len(part), 0, 0]) + b"".join(record(r) for r in part)
                assert len(body) == 3 + REC * len(part)
                return self.answer(200, body, "application/octet-stream")
            return self.json(200, part)

        def not_get(self):
            if log:
                log.write("NOT GET %s %s\n" % (self.command, self.path))
            self.json(405, {"success": False})

        do_POST = do_PUT = do_DELETE = do_PATCH = not_get

    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
    with open(port_file, "w") as f:
        f.write(str(s.server_port))
    s.serve_forever()


def game(size, fuji, header=b"\xaa\x55"):
    b = bytearray((i * 7 + (i >> 9)) & 255 for i in range(size))
    b[0:2] = header
    if fuji:
        b[0x7CFC:0x7D00] = b"FUJI"
    elif size > 0x7D00:
        b[0x7CFC:0x7D00] = b"NOPE"
    return bytes(b)


def clients(root):
    import os
    for path, data in (("tankduel/coleco/tankduel.col", game(32768, True)),
                       ("rally/coleco/rally.col", game(40960, True, b"\x55\xaa")),
                       ("trader/coleco/trader.col", game(16384, False)),
                       ("wordgrid/coleco/wordgrid.rom", game(32768, False))):
        full = os.path.join(root, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        open(full, "wb").write(data)


def crc16(b):
    c = 0xFFFF
    for x in b:
        c ^= x << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c


def creds(path, ssid, password):
    s, p = ssid.encode(), password.encode()
    rec = bytearray(105)
    rec[0:4] = b"PWCR"
    rec[4] = 1
    rec[5] = len(s)
    rec[6:6 + len(s)] = s
    rec[38] = len(p)
    rec[39:39 + len(p)] = p
    rec[103:105] = struct.pack("<H", crc16(rec[:103]))
    open(path, "wb").write(rec)


def main(a):
    if len(a) >= 3 and a[0] == "serve":
        log = fail = tnfs = gone = None
        rest = a[3:]
        while rest:
            if rest[0] == "--log" and len(rest) > 1:
                log = rest[1]
            elif rest[0] == "--fail" and len(rest) > 1:
                fail = int(rest[1])
            elif rest[0] == "--tnfs" and len(rest) > 1:
                tnfs = rest[1]
            elif rest[0] == "--gone" and len(rest) > 1 and "@" in rest[1]:
                name, n = rest[1].rsplit("@", 1)
                gone = (name, int(n))
            else:
                sys.exit(__doc__)
            rest = rest[2:]
        serve(a[1], a[2], log, fail, tnfs, gone)
    elif len(a) == 2 and a[0] == "clients":
        clients(a[1])
    elif len(a) == 4 and a[0] == "creds":
        creds(a[1], a[2], a[3])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
