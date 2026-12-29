#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
Sends audio files to AudioTag the way the firmware does and prints the raw
answers. For finding out what AudioTag accepts, without flashing anything.
Python 3 standard library only.

    curl -m 12 -o clip.aac http://rumble-jungle.local:8000/stream.aac
    AUDIOTAG_KEY=... python3 tools/audiotag_try.py clip.aac

The API key is read from the environment variable AUDIOTAG_KEY or, if that
is not set, from the file ~/.audiotag_key. It is never printed.
"""
import json
import os
import sys
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path

URL = "https://audiotag.info/api"
AGENT = "RumbleJungle/dev ( https://github.com/toothman/rumble-jungle )"


def post(fields, file=None):
    boundary = "----RumbleJungle" + uuid.uuid4().hex
    body = b""
    for name, value in fields.items():
        body += (f"--{boundary}\r\nContent-Disposition: form-data; name=\"{name}\"\r\n\r\n"
                 f"{value}\r\n").encode()
    if file:
        body += (f"--{boundary}\r\nContent-Disposition: form-data; name=\"file\"; "
                 f"filename=\"{file.name}\"\r\nContent-Type: application/octet-stream\r\n\r\n").encode()
        body += file.read_bytes() + b"\r\n"
    body += f"--{boundary}--\r\n".encode()
    req = urllib.request.Request(URL, data=body, headers={
        "Content-Type": f"multipart/form-data; boundary={boundary}", "User-Agent": AGENT})
    try:
        with urllib.request.urlopen(req, timeout=60) as res:
            text = res.read().decode(errors="replace")
    except urllib.error.HTTPError as e:
        text = e.read().decode(errors="replace")
        print(f"  HTTP {e.code}")
    try:
        return json.loads(text)
    except ValueError:
        print(f"  not JSON: {text[:300]!r}")
        return {}


def main():
    key = os.environ.get("AUDIOTAG_KEY", "").strip()
    key_file = Path.home() / ".audiotag_key"
    if not key and key_file.exists():
        key = key_file.read_text().strip()
    if not key or len(sys.argv) < 2:
        sys.exit(__doc__)

    extra = {}
    files = []
    for arg in sys.argv[1:]:
        if "=" in arg and not Path(arg).exists():
            name, value = arg.split("=", 1)     # e.g. time_len=10
            extra[name] = value
        else:
            files.append(Path(arg))

    for file in files:
        print(f"{file.name} ({file.stat().st_size} bytes) {extra or ''}")
        answer = post({"action": "identify", "apikey": key, **extra}, file)
        print(f"  identify:   {json.dumps(answer, ensure_ascii=False)}")
        token = answer.get("token")
        for _ in range(30):
            if not token or answer.get("result", answer.get("job_status")) != "wait":
                break
            time.sleep(1.5)
            answer = post({"action": "get_result", "apikey": key, "token": token})
            print(f"  get_result: {json.dumps(answer, ensure_ascii=False)}")
    print("stat:", json.dumps(post({"action": "stat", "apikey": key}), ensure_ascii=False))


if __name__ == "__main__":
    main()
