#!/usr/bin/env python3
"""Local mock server implementing the ESP32 splitflap /api/* contract for UI testing."""

import argparse
import copy
import datetime
import json
import os
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
INDEX_HTML = os.path.join(HERE, "index.html")
SANTA_DATA_H = os.path.normpath(os.path.join(HERE, "..", "splitflap", "santa_route_data.h"))

NUM_MODULES = 6
VALID_FLAPS = " abcdefghijklmnopqrstuvwxyz0123456789.,'"


def load_santa_stops():
    stops = []
    if os.path.exists(SANTA_DATA_H):
        with open(SANTA_DATA_H, "r", encoding="utf-8") as f:
            stops = re.findall(r'\{(\d+),\s*(\d+),\s*"([^"]+)"\}', f.read())
    return [(int(o), int(d), m) for o, d, m in stops] or [(0, 240, "GIS NZ"), (240, 240, "NAN FJ")]


class MockState:
    def __init__(self):
        self.lock = threading.Lock()
        self.start_time = time.time()
        self.santa_stops = load_santa_stops()
        self.display = {
            "request_interval_ms": 5000,
            "message_cycle_interval_ms": 15000,
            "stale_time_ms": 20000,
            "force_full_rotation": False,
            "timezone": "AEST-10AEDT,M10.1.0,M4.1.0/3",
        }
        self.providers = [
            {
                "id": "manual",
                "name": "Manual Override",
                "description": "Display custom message(s) immediately from the web UI",
                "enabled": True,
                "tier": "interrupt",
                "poll_interval_ms": 0,
                "default_poll_interval_ms": 500,
                "custom_ui": "manual",
                "schema": [],
                "settings": {},
            },
            {
                "id": "timed",
                "name": "Scheduled Messages",
                "description": "User-configured time-windowed messages editable from the web UI",
                "enabled": True,
                "tier": "interrupt",
                "poll_interval_ms": 0,
                "default_poll_interval_ms": 1000,
                "custom_ui": "timed",
                "schema": [],
                "settings": {},
            },
            {
                "id": "santa",
                "name": "Santa Tracker",
                "description": "Tracks Santa's Christmas Eve route across 360 world airports (Dec 24-25 UTC)",
                "enabled": True,
                "tier": "interrupt",
                "poll_interval_ms": 0,
                "default_poll_interval_ms": 1000,
                "custom_ui": "",
                "schema": [
                    {"key": "preview_mode", "label": "Preview Mode", "type": "boolean", "hint": "Cycle stops now for testing outside Christmas Eve"},
                    {"key": "preview_step_seconds", "label": "Preview Step", "type": "integer", "unit": "s", "min": 5, "max": 300, "hint": "Seconds per stop while preview mode is enabled"},
                ],
                "settings": {"preview_mode": False, "preview_step_seconds": 15},
            },
            {
                "id": "flight",
                "name": "Nearby Flights",
                "description": "Displays nearby aircraft callsign and route from local ADS-B feed",
                "enabled": True,
                "tier": "interrupt",
                "poll_interval_ms": 0,
                "default_poll_interval_ms": 0,
                "custom_ui": "",
                "schema": [
                    {"key": "adsb_url", "label": "ADS-B Feed URL", "type": "string", "hint": "Local dump1090 / tar1090 aircraft.json endpoint"},
                    {"key": "route_api_url", "label": "Route Lookup URL", "type": "string", "hint": "Prefix URL appended with callsign"},
                    {"key": "lat", "label": "Home Latitude", "type": "number", "unit": "deg", "min": -90, "max": 90},
                    {"key": "lng", "label": "Home Longitude", "type": "number", "unit": "deg", "min": -180, "max": 180},
                    {"key": "max_distance_km", "label": "Max Distance", "type": "number", "unit": "km", "min": 0.1, "max": 500},
                    {"key": "max_alt_ft", "label": "Max Altitude", "type": "number", "unit": "ft", "min": 100, "max": 60000},
                    {"key": "low_alt_ft", "label": "Low Altitude Threshold", "type": "number", "unit": "ft", "min": 0, "max": 60000},
                    {"key": "low_max_distance_km", "label": "Low Alt Max Distance", "type": "number", "unit": "km", "min": 0.1, "max": 500},
                    {"key": "prefer_commercial", "label": "Prefer Commercial Flights", "type": "boolean"},
                ],
                "settings": {
                    "adsb_url": "http://raspberrypi:8080/data/aircraft.json",
                    "route_api_url": "https://api.adsbdb.com/v0/callsign/",
                    "lat": -33.9429,
                    "lng": 151.2562,
                    "max_distance_km": 2.5,
                    "max_alt_ft": 7000,
                    "low_alt_ft": 1000,
                    "low_max_distance_km": 1.0,
                    "prefer_commercial": True,
                },
            },
            {
                "id": "clock",
                "name": "Local Clock",
                "description": "Displays current local time (and optional date) using NTP",
                "enabled": False,
                "tier": "rotation",
                "poll_interval_ms": 0,
                "default_poll_interval_ms": 1000,
                "custom_ui": "",
                "schema": [
                    {"key": "format_24h", "label": "24-Hour Format", "type": "boolean", "hint": "Use 24-hour clock (e.g. 14.35) instead of 12-hour (2.35P)"},
                    {"key": "show_date", "label": "Include Date", "type": "boolean", "hint": "Alternate time with date (e.g. DEC 26)"},
                ],
                "settings": {"format_24h": True, "show_date": False},
            },
        ]
        self.default_providers = copy.deepcopy(self.providers)
        self.default_display = copy.deepcopy(self.display)
        self.manual = {"active": False, "messages": [], "duration_seconds": 0, "set_at": 0.0}
        now_s = int(time.time())
        self.timed = [
            {"id": 1, "label": "Upcoming Demo", "start_time": now_s + 3600, "duration_seconds": 300, "messages": ["HI ALL", "READY "], "enabled": True},
        ]
        self.next_timed_id = 2

    def eval_providers(self):
        now = time.time()
        now_s = int(now)
        dt_local = datetime.datetime.now()
        dt_utc = datetime.datetime.now(datetime.timezone.utc)
        out = {}

        # manual
        if self.manual["active"] and self.manual["duration_seconds"] > 0:
            if now - self.manual["set_at"] >= self.manual["duration_seconds"]:
                self.manual["active"] = False
                self.manual["messages"] = []
        if self.manual["active"]:
            rem = 0 if self.manual["duration_seconds"] == 0 else max(0, int(self.manual["duration_seconds"] - (now - self.manual["set_at"])))
            out["manual"] = (self.manual["messages"], f"Override active ({rem}s left)" if self.manual["duration_seconds"] else "Override active (until cleared)", True, "")
        else:
            out["manual"] = ([], "No active override", True, "")

        # timed
        active_t = next((m for m in self.timed if m["enabled"] and m["start_time"] <= now_s < m["start_time"] + m["duration_seconds"]), None)
        if active_t:
            out["timed"] = (active_t["messages"], f"Active: {active_t['label'] or active_t['messages'][0]}", True, "")
        else:
            up = sum(1 for m in self.timed if m["enabled"] and m["start_time"] > now_s)
            out["timed"] = ([], f"{up} upcoming" if up else "No scheduled messages", True, "")

        # santa
        santa_cfg = next(p for p in self.providers if p["id"] == "santa")["settings"]
        if santa_cfg.get("preview_mode"):
            step = max(5, int(santa_cfg.get("preview_step_seconds", 15)))
            idx = int(now // step) % len(self.santa_stops)
            msg = self.santa_stops[idx][2]
            out["santa"] = ([msg], f"Preview: {msg} ({idx+1}/{len(self.santa_stops)})", True, "")
        else:
            sec_day = dt_utc.hour * 3600 + dt_utc.minute * 60 + dt_utc.second
            offset = None
            if dt_utc.month == 12 and dt_utc.day == 24 and sec_day >= 43200:
                offset = sec_day - 43200
            elif dt_utc.month == 12 and dt_utc.day == 25 and sec_day < 43200:
                offset = 43200 + sec_day
            if offset is not None:
                found = next(((i, s[2]) for i, s in enumerate(self.santa_stops) if s[0] <= offset < s[0] + s[1]), None)
                if found:
                    out["santa"] = ([found[1]], f"Tracking: {found[1]} ({found[0]+1}/{len(self.santa_stops)})", True, "")
                else:
                    out["santa"] = ([], "Between stops", True, "")
            else:
                out["santa"] = ([], "Active Dec 24-25 UTC", True, "")

        # flight (simulated plane)
        out["flight"] = (["QF401", "SYDMEL"], "QF401 (1.4km) - 11 tracked", True, "")

        # clock
        clock_cfg = next(p for p in self.providers if p["id"] == "clock")["settings"]
        if clock_cfg.get("format_24h", True):
            tstr = dt_local.strftime("%H.%M ")
        else:
            h12 = dt_local.hour % 12 or 12
            ampm = "P" if dt_local.hour >= 12 else "A"
            tstr = f"{h12:2d}.{dt_local.minute:02d}{ampm}"
        cmsgs = [tstr]
        if clock_cfg.get("show_date"):
            cmsgs.append(dt_local.strftime("%b %d").upper())
        out["clock"] = (cmsgs, " / ".join(cmsgs), True, "")
        return out

    def status_payload(self):
        with self.lock:
            now = time.time()
            cycle_s = max(2, self.display["message_cycle_interval_ms"] / 1000.0)
            pmap = self.eval_providers()

            active_p = None
            active_msgs = []
            for p in self.providers:
                if p["enabled"] and p["tier"] == "interrupt":
                    msgs = pmap[p["id"]][0]
                    if msgs:
                        active_p = p
                        active_msgs = msgs
                        break

            if not active_p:
                rot_items = [(p, pmap[p["id"]][0]) for p in self.providers if p["enabled"] and p["tier"] == "rotation" and pmap[p["id"]][0]]
                if rot_items:
                    flat = [(p, m, i, len(ms)) for p, ms in rot_items for i, m in enumerate(ms)]
                    slot = int(now // cycle_s) % len(flat)
                    active_p, cur_msg, msg_idx, msg_tot = flat[slot]
                    active_msgs = pmap[active_p["id"]][0]
                else:
                    cur_msg, msg_idx, msg_tot = " " * NUM_MODULES, 0, 0
            else:
                msg_idx = int(now // cycle_s) % len(active_msgs)
                msg_tot = len(active_msgs)
                cur_msg = active_msgs[msg_idx]

            padded = (cur_msg[:NUM_MODULES]).ljust(NUM_MODULES, " ")
            man_rem = 0
            if self.manual["active"] and self.manual["duration_seconds"] > 0:
                man_rem = max(0, int(self.manual["duration_seconds"] - (now - self.manual["set_at"])))

            return {
                "hostname": "splitflap",
                "ip": "192.168.1.42",
                "ssid": "MockWiFi",
                "rssi": -54,
                "uptime_seconds": int(now - self.start_time),
                "free_heap": 198656,
                "min_free_heap": 162400,
                "num_modules": NUM_MODULES,
                "spiffs_mounted": True,
                "time_synced": True,
                "timezone": self.display["timezone"],
                "epoch_seconds": int(now),
                "local_time": datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
                "valid_flaps": VALID_FLAPS,
                "current_text": padded.lower(),
                "scheduler": {
                    "active_provider_id": active_p["id"] if active_p else "",
                    "active_provider_name": active_p["name"] if active_p else "",
                    "active_tier": active_p["tier"] if active_p else "interrupt",
                    "current_message": padded,
                    "current_message_index": msg_idx,
                    "total_messages": msg_tot,
                    "is_blank": active_p is None,
                },
                "manual": {
                    "active": self.manual["active"],
                    "messages": self.manual["messages"],
                    "duration_seconds": self.manual["duration_seconds"],
                    "remaining_seconds": man_rem,
                },
                "providers": [
                    {
                        "id": p["id"],
                        "name": p["name"],
                        "enabled": p["enabled"],
                        "tier": p["tier"],
                        "poll_interval_ms": p["poll_interval_ms"],
                        "active": bool(active_p and active_p["id"] == p["id"]),
                        "healthy": pmap[p["id"]][2],
                        "stale": False,
                        "last_error": pmap[p["id"]][3],
                        "summary": pmap[p["id"]][1],
                        "message_count": len(pmap[p["id"]][0]),
                        "has_fetched": True,
                        "last_fetch_ago_ms": 500,
                    }
                    for p in self.providers
                ],
                "modules": [
                    {"i": i, "c": padded[i].lower(), "s": "NORMAL", "m": False, "mh": 0, "uh": 0}
                    for i in range(NUM_MODULES)
                ],
            }


STATE = MockState()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def send_json(self, code, payload):
        raw = json.dumps(payload).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(raw)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.end_headers()
        self.wfile.write(raw)

    def read_json(self):
        n = int(self.headers.get("Content-Length") or "0")
        if n <= 0:
            return {}
        return json.loads(self.rfile.read(n).decode("utf-8"))

    def do_OPTIONS(self):
        self.send_response(204)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.end_headers()

    def do_GET(self):
        parsed = urlparse(self.path)
        if parsed.path in ("/", "/index.html"):
            with open(INDEX_HTML, "rb") as f:
                data = f.read()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        if parsed.path == "/api/status":
            self.send_json(200, STATE.status_payload())
            return
        if parsed.path == "/api/config":
            with STATE.lock:
                self.send_json(200, {
                    "version": 1,
                    "display": STATE.display,
                    "providers": STATE.providers,
                    "manual": {
                        "active": STATE.manual["active"],
                        "messages": STATE.manual["messages"],
                        "duration_seconds": STATE.manual["duration_seconds"],
                    },
                })
            return
        if parsed.path == "/api/timed-messages":
            with STATE.lock:
                self.send_json(200, {"messages": STATE.timed})
            return
        self.send_json(404, {"ok": False, "error": "Not found"})

    def do_POST(self):
        parsed = urlparse(self.path)
        body = self.read_json()
        with STATE.lock:
            if parsed.path == "/api/manual":
                msgs = [str(m) for m in (body.get("messages") or []) if m]
                if not msgs:
                    self.send_json(400, {"ok": False, "error": "At least one message required"})
                    return
                STATE.manual = {
                    "active": True,
                    "messages": msgs,
                    "duration_seconds": int(body.get("duration_seconds") or 0),
                    "set_at": time.time(),
                }
                self.send_json(200, {"ok": True})
                return
            if parsed.path == "/api/timed-messages":
                item = {
                    "id": STATE.next_timed_id,
                    "label": str(body.get("label") or ""),
                    "start_time": int(body["start_time"]),
                    "duration_seconds": int(body.get("duration_seconds") or 60),
                    "messages": [str(m) for m in body.get("messages") or [] if m],
                    "enabled": bool(body.get("enabled", True)),
                }
                STATE.next_timed_id += 1
                STATE.timed.append(item)
                STATE.timed.sort(key=lambda x: (x["start_time"], x["id"]))
                self.send_json(201, {"ok": True, "id": item["id"]})
                return
            if parsed.path == "/api/timed-messages/import":
                if body.get("replace"):
                    STATE.timed = []
                    STATE.next_timed_id = 1
                imported = 0
                for raw in body.get("messages") or []:
                    msgs = [str(m) for m in raw.get("messages") or [] if m]
                    if not msgs:
                        continue
                    STATE.timed.append({
                        "id": STATE.next_timed_id,
                        "label": str(raw.get("label") or ""),
                        "start_time": int(raw["start_time"]),
                        "duration_seconds": int(raw.get("duration_seconds") or 60),
                        "messages": msgs,
                        "enabled": bool(raw.get("enabled", True)),
                    })
                    STATE.next_timed_id += 1
                    imported += 1
                STATE.timed.sort(key=lambda x: (x["start_time"], x["id"]))
                self.send_json(200, {"ok": True, "imported": imported})
                return
            if parsed.path == "/api/config/reset":
                STATE.display = copy.deepcopy(STATE.default_display)
                STATE.providers = copy.deepcopy(STATE.default_providers)
                STATE.manual = {"active": False, "messages": [], "duration_seconds": 0, "set_at": 0.0}
                self.send_json(200, {"ok": True})
                return
            if parsed.path in ("/api/hardware/reset", "/api/hardware/refresh"):
                self.send_json(200, {"ok": True})
                return
        self.send_json(404, {"ok": False, "error": "Not found"})

    def do_PUT(self):
        parsed = urlparse(self.path)
        qs = parse_qs(parsed.query)
        body = self.read_json()
        with STATE.lock:
            if parsed.path == "/api/config/display":
                for k in ("request_interval_ms", "message_cycle_interval_ms", "stale_time_ms", "force_full_rotation", "timezone"):
                    if k in body:
                        STATE.display[k] = body[k]
                self.send_json(200, {"ok": True})
                return
            if parsed.path == "/api/providers":
                order = body.get("providers") or []
                by_id = {p["id"]: p for p in STATE.providers}
                next_list = []
                for entry in order:
                    p = by_id.pop(entry["id"], None)
                    if p:
                        p["enabled"] = bool(entry.get("enabled", True))
                        p["tier"] = entry.get("tier", p["tier"])
                        p["poll_interval_ms"] = int(entry.get("poll_interval_ms") or 0)
                        next_list.append(p)
                next_list.extend(by_id.values())
                STATE.providers = next_list
                self.send_json(200, {"ok": True})
                return
            if parsed.path == "/api/providers/settings":
                pid = (qs.get("id") or [""])[0]
                p = next((x for x in STATE.providers if x["id"] == pid), None)
                if not p:
                    self.send_json(400, {"ok": False, "error": "Unknown provider"})
                    return
                for k, v in body.items():
                    if k in p["settings"]:
                        p["settings"][k] = v
                self.send_json(200, {"ok": True})
                return
            if parsed.path == "/api/timed-messages":
                tid = int(body.get("id") or 0)
                for item in STATE.timed:
                    if item["id"] == tid:
                        item["label"] = str(body.get("label") or "")
                        item["start_time"] = int(body["start_time"])
                        item["duration_seconds"] = int(body.get("duration_seconds") or 60)
                        item["messages"] = [str(m) for m in body.get("messages") or [] if m]
                        item["enabled"] = bool(body.get("enabled", True))
                        STATE.timed.sort(key=lambda x: (x["start_time"], x["id"]))
                        self.send_json(200, {"ok": True})
                        return
                self.send_json(404, {"ok": False, "error": "Not found"})
                return
        self.send_json(404, {"ok": False, "error": "Not found"})

    def do_DELETE(self):
        parsed = urlparse(self.path)
        qs = parse_qs(parsed.query)
        with STATE.lock:
            if parsed.path == "/api/manual":
                STATE.manual = {"active": False, "messages": [], "duration_seconds": 0, "set_at": 0.0}
                self.send_json(200, {"ok": True})
                return
            if parsed.path == "/api/timed-messages":
                if qs.get("all") == ["true"]:
                    STATE.timed = []
                    STATE.next_timed_id = 1
                    self.send_json(200, {"ok": True})
                    return
                if qs.get("expired") == ["true"]:
                    now_s = int(time.time())
                    before = len(STATE.timed)
                    STATE.timed = [m for m in STATE.timed if m["start_time"] + m["duration_seconds"] > now_s]
                    self.send_json(200, {"ok": True, "removed": before - len(STATE.timed)})
                    return
                tid = int((qs.get("id") or ["0"])[0])
                before = len(STATE.timed)
                STATE.timed = [m for m in STATE.timed if m["id"] != tid]
                if len(STATE.timed) == before:
                    self.send_json(404, {"ok": False, "error": "Not found"})
                    return
                self.send_json(200, {"ok": True})
                return
        self.send_json(404, {"ok": False, "error": "Not found"})


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--host", default="127.0.0.1")
    args = parser.parse_args()
    server = ThreadingHTTPServer((args.host, args.port), Handler)
    print(f"Splitflap mock server running at http://{args.host}:{args.port}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
