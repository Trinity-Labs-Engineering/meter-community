#!/usr/bin/env python3
"""Small dependency-free terminal monitor for Houston meter instances."""

import argparse
import json
import math
import sys
import time
from urllib.request import urlopen

METER_FLOOR_DB = -60.0
METER_CEILING_DB = 12.0


def read_state(port):
    try:
        with urlopen(f"http://127.0.0.1:{port}/state", timeout=0.25) as response:
            return json.load(response)
    except Exception:
        return None


def amplitude_to_db(value):
    amplitude = float(value or 0.0)
    if amplitude <= 0.001:
        return METER_FLOOR_DB
    return max(METER_FLOOR_DB, min(METER_CEILING_DB, 20 * math.log10(amplitude)))


def bar(value, width=30):
    db = amplitude_to_db(value)
    proportion = (db - METER_FLOOR_DB) / (METER_CEILING_DB - METER_FLOOR_DB)
    filled = int(round(max(0.0, min(1.0, proportion)) * width))
    return "█" * filled + "·" * (width - filled)


def meter_line(label, value):
    db = amplitude_to_db(value)
    display = "−∞" if db <= METER_FLOOR_DB else f"{db:+.1f}"
    return f"{label:<5} {bar(value)} {display:>7} dB"


def main():
    parser = argparse.ArgumentParser(description="Monitor Houston JACK meters")
    parser.add_argument("--pre-port", type=int, default=7712)
    parser.add_argument("--post-port", type=int, default=7713)
    parser.add_argument("--interval", type=float, default=0.05)
    args = parser.parse_args()

    try:
        while True:
            rows = ["Houston meter monitor  (Ctrl-C to stop)", ""]
            for name, port in (("PRE", args.pre_port), ("POST", args.post_port)):
                state = read_state(port)
                rows.append(f"{name}  http://127.0.0.1:{port}")
                if state is None:
                    rows.append("     waiting for meter...")
                    continue
                meter = state.get("meter", {})
                rows.append(meter_line("L", meter.get("peak_l", 0.0)))
                rows.append(meter_line("R", meter.get("peak_r", 0.0)))
                rows.append(f"     RMS L {meter.get('rms_l', 0.0):.3f}   RMS R {meter.get('rms_r', 0.0):.3f}")
                rows.append("")
            sys.stdout.write("\033[H\033[2J" + "\n".join(rows) + "\n")
            sys.stdout.flush()
            time.sleep(max(0.01, args.interval))
    except KeyboardInterrupt:
        sys.stdout.write("\033[0m\n")


if __name__ == "__main__":
    main()
