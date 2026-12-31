#!/usr/bin/env python3
"""Capture a PS5 klogsrv TCP stream to a private local file."""
import argparse
import socket
import time
from datetime import datetime, timezone
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("host")
parser.add_argument("--port", type=int, default=3232)
parser.add_argument("--duration", type=int, default=300)
parser.add_argument("--output", type=Path, required=True)
args = parser.parse_args()
args.output.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
args.output.touch(mode=0o600, exist_ok=True)
args.output.chmod(0o600)
deadline = time.monotonic() + args.duration
total = 0
with args.output.open("ab", buffering=0) as log:
    while time.monotonic() < deadline:
        try:
            with socket.create_connection((args.host, args.port), timeout=3) as stream:
                stream.settimeout(1)
                stamp = datetime.now(timezone.utc).isoformat()
                log.write(f"\n[PS5-DPU capture connected {stamp}]\n".encode())
                print(f"Connected to {args.host}:{args.port}; writing {args.output}", flush=True)
                while time.monotonic() < deadline:
                    try:
                        data = stream.recv(16384)
                    except socket.timeout:
                        continue
                    if not data:
                        break
                    log.write(data)
                    total += len(data)
        except OSError as exc:
            print(f"Logger connection unavailable: {exc}", flush=True)
        if time.monotonic() < deadline:
            time.sleep(1)
print(f"Capture finished: {total} console bytes in {args.output}", flush=True)
