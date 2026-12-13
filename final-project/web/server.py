"""仅在本机提供排课页面。每个请求交给独立的 C++ 进程计算。"""
import argparse
import json
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit

from engine import ROOT, calculate, check_trial

STATIC = Path(__file__).with_name("static")
ASSETS = {"/": ("index.html", "text/html"), "/app.js": ("app.js", "text/javascript"),
          "/app.css": ("app.css", "text/css"), "/icons.svg": ("icons.svg", "image/svg+xml"),
          "/campus-line.webp": ("campus-line.webp", "image/webp")}
SAMPLES = {"week", "normal", "tight", "impossible"}


def payload(raw):
    result = calculate(raw)
    for field in ("raw", "export"):
        if result[field] is not None:
            result[field] = result[field].decode("utf-8")
    return result


class Handler(BaseHTTPRequestHandler):
    def send(self, status, content, mime):
        self.send_response(status)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(content)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(content)

    def compute(self, raw):
        try:
            data = payload(raw)
        except (ValueError, OSError) as error:
            self.send(422, str(error).encode(), "text/plain")
            return
        self.send(200, json.dumps(data, ensure_ascii=False).encode(), "application/json")

    def do_GET(self):
        path = urlsplit(self.path).path
        if path in ASSETS:
            name, mime = ASSETS[path]
            self.send(200, (STATIC / name).read_bytes(), mime)
        elif path.startswith("/api/sample/") and path[12:] in SAMPLES:
            self.compute((ROOT / "data" / (path[12:] + ".tsv")).read_bytes())
        else:
            self.send_error(404)

    def do_POST(self):
        if self.path not in ("/api/schedule", "/api/check"):
            self.send_error(404)
            return
        if self.headers.get("X-Timetable-Request") != "1":
            self.send_error(403)
            return
        try:
            size = int(self.headers.get("Content-Length", "-1"))
        except ValueError:
            size = -1
        if not 0 <= size <= 2 * 1024 * 1024:
            self.send_error(413)
            return
        raw = self.rfile.read(size)
        if self.path == "/api/check":
            try:
                report = check_trial(json.loads(raw))
            except (ValueError, OSError) as error:
                self.send(422, str(error).encode(), "text/plain")
                return
            self.send(200, json.dumps(report, ensure_ascii=False).encode(), "application/json")
        else:
            self.compute(raw)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", default=8501, type=int)
    parser.add_argument("--open", action="store_true")
    args = parser.parse_args()
    with ThreadingHTTPServer(("127.0.0.1", args.port), Handler) as server:
        url = f"http://127.0.0.1:{server.server_port}"
        print("课程排课系统  " + url, flush=True)
        if args.open:
            webbrowser.open(url)
        server.serve_forever()
