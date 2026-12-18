#!/usr/bin/env python3
"""Send a command to the latency tester and capture what it prints.

Examples (run with PlatformIO's Python, which ships pyserial):
  serial_cmd.py --send s --duration 2
  serial_cmd.py --send r --duration 10 --stop-key x --out raw.csv --quiet
  serial_cmd.py --send m --until "histogram" --tail 3 --duration 180
"""
import argparse
import re
import sys
import time

import serial


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="/dev/cu.usbmodem3101")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--send", default="", help="characters to send after opening")
    ap.add_argument("--duration", type=float, default=5.0, help="max seconds to capture")
    ap.add_argument("--until", default="", help="stop once a line matches this regex")
    ap.add_argument("--tail", type=float, default=0.5,
                    help="seconds to keep reading after --until matched")
    ap.add_argument("--stop-key", default="", help="character to send when done")
    ap.add_argument("--out", default="", help="also write captured text to this file")
    ap.add_argument("--quiet", action="store_true", help="do not echo lines to stdout")
    args = ap.parse_args()

    ser = serial.Serial()
    ser.port = args.port
    ser.baudrate = args.baud
    ser.timeout = 0.05
    # Leave DTR and RTS asserted (the state macOS puts them in on open). Dropping
    # DTR while RTS is still high is the USB Serial/JTAG reset pattern and would
    # reboot the board every time the port is opened.
    ser.dtr = True
    ser.rts = True
    ser.open()

    out = open(args.out, "w") if args.out else None
    pattern = re.compile(args.until) if args.until else None
    time.sleep(0.2)
    ser.reset_input_buffer()
    if args.send:
        ser.write(args.send.encode())
        ser.flush()

    deadline = time.time() + args.duration
    matched_at = None
    buf = b""
    lines = 0
    while time.time() < deadline:
        if matched_at is not None and time.time() - matched_at >= args.tail:
            break
        chunk = ser.read(4096)
        if not chunk:
            continue
        buf += chunk
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            line = raw.decode("utf-8", "replace").rstrip("\r")
            lines += 1
            if out:
                out.write(line + "\n")
                out.flush()  # keep the file readable while a long capture runs
            if not args.quiet:
                print(line)
            if pattern and matched_at is None and pattern.search(line):
                matched_at = time.time()

    if args.stop_key:
        ser.write(args.stop_key.encode())
        ser.flush()
        time.sleep(0.3)
        rest = ser.read(65536).decode("utf-8", "replace")
        if rest and not args.quiet:
            sys.stdout.write(rest)
    ser.close()
    if out:
        out.close()
    print(f"[serial_cmd] captured {lines} lines", file=sys.stderr)
    if pattern and matched_at is None:
        print("[serial_cmd] --until pattern never matched", file=sys.stderr)
        sys.exit(2)


if __name__ == "__main__":
    main()
