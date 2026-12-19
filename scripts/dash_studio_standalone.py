#!/usr/bin/env python3
import http.server
import json
import os
import re
import socketserver
import urllib.parse

WEB_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "web")
if not os.path.isdir(WEB_DIR):
    WEB_DIR = os.path.expanduser("~/.local/share/OpenSimWheel/web")

def safe_name(raw: str) -> str:
    clean = re.sub(r"[^a-zA-Z0-9_.-]", "", raw or "custom_dash.html")
    if not clean or ".." in clean:
        clean = "custom_dash.html"
    if not clean.endswith(".html"):
        clean += ".html"
    if not (clean.startswith("custom_") or clean.startswith("studio_")):
        clean = "custom_" + clean
    return clean

class StudioHandler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=WEB_DIR, **kwargs)

    def log_message(self, format, *args):
        pass

    def _send_json(self, obj, code=200):
        data = json.dumps(obj).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        p = parsed.path
        if p == "/studio":
            self.path = "/dash_studio.html"
            return super().do_GET()
        if p == "/api/telemetry":
            return self._send_json({
                "rpm": 0, "max_rpm": 8500, "speed_kmh": 0, "gear": 0,
                "throttle": 0, "brake": 0, "clutch": 0, "drs": 0,
                "sim": "Dash Studio Standalone"
            })
        if p == "/api/list_dashes":
            files = sorted([
                f for f in os.listdir(WEB_DIR)
                if f.endswith(".html") and (f.startswith("custom_") or f.startswith("studio_"))
            ]) if os.path.isdir(WEB_DIR) else []
            return self._send_json(files)
        return super().do_GET()

    def do_POST(self):
        parsed = urllib.parse.urlparse(self.path)
        p = parsed.path
        qs = urllib.parse.parse_qs(parsed.query)
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length) if length > 0 else b""

        if p in ("/api/save_dash", "/api/save_custom_dash"):
            fn = safe_name(qs.get("name", ["custom_dash.html"])[0])
            os.makedirs(WEB_DIR, exist_ok=True)
            with open(os.path.join(WEB_DIR, fn), "wb") as f:
                f.write(body)
            return self._send_json({"ok": True, "file": fn})

        if p == "/api/delete_dash":
            fn = safe_name(qs.get("name", [""])[0])
            target = os.path.join(WEB_DIR, fn)
            if os.path.isfile(target):
                os.remove(target)
            return self._send_json({"ok": True})

        self.send_error(404)

class ReusableTCPServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True

if __name__ == "__main__":
    with ReusableTCPServer(("0.0.0.0", 8080), StudioHandler) as httpd:
        httpd.serve_forever()
