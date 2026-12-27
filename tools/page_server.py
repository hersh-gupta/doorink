"""Tries the phone page on this computer, without a reader: python tools/page_server.py, then open the address shown.

Run tools/test.sh first. Nothing here is sent to a reader, and the calendars are made up. Stops are really
looked up.
"""
import subprocess
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

root = Path(__file__).resolve().parent.parent
port = int(sys.argv[1]) if len(sys.argv) > 1 else 8123
reader = subprocess.Popen([str(root / "build" / "page.exe")], cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE)


class Handler(BaseHTTPRequestHandler):
    def answer(self, status, kind, body):
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        # The same rule as in src/phone_server.cpp
        self.send_header("Content-Security-Policy", "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                         "connect-src 'self' https://geocoding-api.open-meteo.com; form-action 'none'; frame-ancestors 'none'; base-uri 'none'")
        self.end_headers()
        self.wfile.write(body)

    def log_request(self, code="-", size="-"):
        print(self.command, self.path, code, "header bytes:", len(bytes(self.headers)), flush=True)

    def do_GET(self):
        if self.path == "/":
            self.answer(200, "text/html; charset=utf-8", (root / "web" / "phone.html").read_bytes())
        else:
            self.answer(404, "text/plain", b"Not found")

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        code = "".join(c for c in self.headers.get("X-Code", "") if c.isalnum()) or "-"
        reader.stdin.write(f"{self.path} {code} {len(body)}\n".encode() + body)
        reader.stdin.flush()
        status, length = reader.stdout.readline().split()
        self.answer(int(status), "application/json", reader.stdout.read(int(length)))


print(f"http://localhost:{port}/#4827", flush=True)
HTTPServer(("127.0.0.1", port), Handler).serve_forever()
