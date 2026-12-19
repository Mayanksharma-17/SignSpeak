#!/usr/bin/env python3
"""Lightweight local preview server bridging the SignSpeak web preview to libsignspeak_shared.so."""
import ctypes
import json
import mimetypes
import os
import sys
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PREVIEW_DIR = os.path.join(ROOT, "preview")
UI_REF_DIR = os.path.join(ROOT, "ui_reference")
MODELS_DIR = os.path.join(ROOT, "models")
DIST_APK = os.path.join(ROOT, "dist", "SignSpeak-test.apk")
LIB_PATH = os.path.join(ROOT, "build", "libsignspeak_shared.so")
CONFIG_PATH = os.path.join(ROOT, "config", "app_config.json")
TTS_CACHE: dict[tuple[str, str], bytes] = {}


class SignSpeakBridge:
    def __init__(self, lib_path: str, config_path: str):
        os.chdir(ROOT)  # Resolve relative config/data paths cleanly.
        self.lib = ctypes.CDLL(lib_path)
        self.lib.ss_create.argtypes = [ctypes.c_char_p]
        self.lib.ss_create.restype = ctypes.c_void_p
        self.lib.ss_destroy.argtypes = [ctypes.c_void_p]
        self.lib.ss_call_json.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        self.lib.ss_call_json.restype = ctypes.c_void_p
        self.lib.ss_free_string.argtypes = [ctypes.c_void_p]

        self.handle = self.lib.ss_create(config_path.encode("utf-8"))
        if not self.handle:
            raise RuntimeError(f"Failed to initialize SignSpeak backend from {config_path}")

    def call(self, payload: dict) -> dict:
        raw_req = json.dumps(payload).encode("utf-8")
        ptr = self.lib.ss_call_json(self.handle, raw_req)
        try:
            text = ctypes.cast(ptr, ctypes.c_char_p).value.decode("utf-8")
            return json.loads(text)
        finally:
            self.lib.ss_free_string(ptr)

    def close(self):
        if self.handle:
            self.lib.ss_destroy(self.handle)
            self.handle = None


def safe_join(base: str, rel: str):
    full = os.path.realpath(os.path.join(base, rel.lstrip("/")))
    if not full.startswith(os.path.realpath(base) + os.sep):
        return None
    return full


def make_handler(bridge: SignSpeakBridge):
    class Handler(BaseHTTPRequestHandler):
        def _send_json(self, obj: dict, status: int = 200):
            data = json.dumps(obj, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(data)

        def _send_file(self, path: str):
            if not path or not os.path.isfile(path):
                self._send_json({"ok": False, "error": "Not found"}, 404)
                return
            ctype = mimetypes.guess_type(path)[0] or "application/octet-stream"
            if ctype.startswith("text/"):
                ctype += "; charset=utf-8"
            with open(path, "rb") as f:
                data = f.read()
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_HEAD(self):
            parsed = urlparse(self.path).path
            if parsed == "/download/SignSpeak-test.apk" and os.path.isfile(DIST_APK):
                self.send_response(200)
                self.send_header("Content-Type", "application/vnd.android.package-archive")
                self.send_header("Content-Disposition", 'attachment; filename="SignSpeak-test.apk"')
                self.send_header("Content-Length", str(os.path.getsize(DIST_APK)))
                self.end_headers()
                return
            self.send_response(200 if parsed in ("/", "/apk", "/stitch", "/api/health") else 404)
            self.end_headers()

        def do_GET(self):
            parsed = urlparse(self.path).path
            if parsed in ("/", "/index.html"):
                return self._send_file(os.path.join(PREVIEW_DIR, "index.html"))
            if parsed == "/stitch":
                return self._send_file(os.path.join(PREVIEW_DIR, "stitch.html"))
            if parsed == "/models/hand_landmarker.task":
                return self._send_file(os.path.join(MODELS_DIR, "hand_landmarker.task"))
            if parsed == "/api/tts":
                qs = parse_qs(urlparse(self.path).query)
                lang = "ta" if qs.get("lang", ["en"])[0].lower().startswith("ta") else "en-IN"
                text = (qs.get("text", [""])[0] or "").strip()[:180]
                if not text:
                    self._send_json({"ok": False, "error": "Missing text"}, 400)
                    return
                key = (lang, text)
                audio = TTS_CACHE.get(key)
                if audio is None:
                    try:
                        tts_url = (
                            "https://translate.google.com/translate_tts?ie=UTF-8&client=tw-ob"
                            f"&tl={urllib.parse.quote(lang)}&q={urllib.parse.quote(text)}"
                        )
                        req = urllib.request.Request(tts_url, headers={"User-Agent": "Mozilla/5.0"})
                        with urllib.request.urlopen(req, timeout=6) as resp:
                            audio = resp.read()
                        if len(TTS_CACHE) > 200:
                            TTS_CACHE.clear()
                        TTS_CACHE[key] = audio
                    except Exception as exc:
                        self._send_json({"ok": False, "error": str(exc)}, 503)
                        return
                self.send_response(200)
                self.send_header("Content-Type", "audio/mpeg")
                self.send_header("Content-Length", str(len(audio)))
                self.send_header("Cache-Control", "public, max-age=3600")
                self.end_headers()
                self.wfile.write(audio)
                return
            if parsed == "/download/SignSpeak-test.apk":
                if not os.path.isfile(DIST_APK):
                    self._send_json({"ok": False, "error": "APK not built yet"}, 404)
                    return
                data = open(DIST_APK, "rb").read()
                self.send_response(200)
                self.send_header("Content-Type", "application/vnd.android.package-archive")
                self.send_header("Content-Disposition", 'attachment; filename="SignSpeak-test.apk"')
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)
                return
            if parsed == "/apk":
                size_mb = (os.path.getsize(DIST_APK) / (1024 * 1024)) if os.path.isfile(DIST_APK) else 0.0
                html = f"""<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SignSpeak Android Test APK</title>
<style>body{{margin:0;background:#0A0A0C;color:#F8F7F4;font-family:system-ui,sans-serif;display:flex;min-height:100vh;align-items:center;justify-content:center;padding:24px}}
.card{{max-width:400px;width:100%;background:#141417;border:1px solid #2D2D35;border-radius:20px;padding:24px}}
.tag{{display:inline-block;padding:4px 10px;border-radius:999px;background:#11261E;color:#22C58B;border:1px solid #22C58B;font-size:11px;font-weight:700}}
h1{{margin:14px 0 6px;font-size:24px}}p{{color:#BCBCC6;font-size:14px;line-height:1.5}}
a.btn{{display:block;margin-top:18px;padding:15px 18px;border-radius:12px;background:#F25C2A;color:#0A0A0C;text-align:center;text-decoration:none;font-weight:800;font-size:16px}}
</style></head><body><div class="card"><span class="tag">LOCAL TEST BUILD ONLY · NOT GLOBAL</span>
<h1>SignSpeak APK</h1><p>Offline C++20 Argon2id + SQLite WAL + 35-class BiLSTM+LSTM ISL (1-9, A-Z) + Offline MediaPipe + Direct SOS SMS.</p>
<p>File size: <strong>{size_mb:.1f} MB</strong> (arm64-v8a + armeabi-v7a + x86_64)</p>
<a class="btn" href="/download/SignSpeak-test.apk">Download SignSpeak-test.apk</a></div></body></html>"""
                raw = html.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
            if parsed == "/api/health":
                return self._send_json({"ok": True, "backend": "libsignspeak_shared.so"})
            if parsed.startswith("/ui_reference/"):
                rel = parsed[len("/ui_reference/"):]
                return self._send_file(safe_join(UI_REF_DIR, rel))
            self._send_json({"ok": False, "error": "Not found"}, 404)

        def do_POST(self):
            if urlparse(self.path).path != "/api/rpc":
                return self._send_json({"ok": False, "error": "Not found"}, 404)
            length = int(self.headers.get("Content-Length", "0"))
            if length <= 0 or length > 65536:
                return self._send_json({"ok": False, "error": "Invalid payload size"}, 400)
            try:
                payload = json.loads(self.rfile.read(length).decode("utf-8"))
            except Exception:
                return self._send_json({"ok": False, "error": "Invalid JSON"}, 400)
            res = bridge.call(payload)
            return self._send_json(res, 200 if res.get("ok") else 400)

        def log_message(self, fmt, *args):
            sys.stderr.write(f"[preview] {fmt % args}\n")

    return Handler


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    bind_host = "0.0.0.0" if "--lan" in sys.argv else "127.0.0.1"
    bridge = SignSpeakBridge(LIB_PATH, CONFIG_PATH)
    server = ThreadingHTTPServer((bind_host, port), make_handler(bridge))
    print(f"SignSpeak local preview running at http://{bind_host}:{port}")
    print(f"Local APK test download at         http://{bind_host}:{port}/apk")
    print(f"Stitch UI reference gallery at     http://{bind_host}:{port}/stitch")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        bridge.close()


if __name__ == "__main__":
    main()
