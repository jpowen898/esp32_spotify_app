#!/usr/bin/env python3
"""Run console commands on the knob over its USB serial port and print what it answers.

Usage: tools/console.py [--port PORT] [--wait SECONDS] [<command> ...]

Each command is sent in turn and the device output is printed for --wait seconds after it. With
no command the device log is printed for --wait seconds. The port is reopened when the device
reboots, so `tools/console.py --wait 12 reboot` shows the boot log. Needs pyserial.
"""
import argparse
import glob
import sys
import time

import serial

BAUD = 115200
KNOB_PORTS = "/dev/serial/by-id/usb-Espressif_*"
FALLBACK_PORT = "/dev/ttyACM0"
REOPEN_TIMEOUT_S = 10.0


def find_port():
    """Return the knob's serial port, preferring the name that survives a reboot."""
    ports = sorted(glob.glob(KNOB_PORTS))
    return ports[0] if ports else FALLBACK_PORT


def open_port(port, timeout_s):
    """Open the port, retrying until it shows up. Returns None if it does not in time."""
    deadline = time.monotonic() + timeout_s
    while True:
        try:
            return serial.Serial(port or find_port(), BAUD, timeout=0.2)
        except (serial.SerialException, OSError):
            if time.monotonic() >= deadline:
                return None
            time.sleep(0.2)


def close_port(link):
    try:
        link.close()
    except (serial.SerialException, OSError):
        pass


def listen(link, port, seconds):
    """Print device output for `seconds`. Returns the link, reopened if the device rebooted."""
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if link is None:
            link = open_port(port, 0)
            if link is None:
                time.sleep(0.2)
            continue
        try:
            data = link.read(4096)
        except (serial.SerialException, OSError):
            # The device re-enumerates on reboot; let go of the port so it can come back.
            close_port(link)
            link = None
            continue
        sys.stdout.write(data.decode("utf-8", "replace"))
        sys.stdout.flush()
    return link


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--port", help="serial port (default: the attached knob)")
    parser.add_argument("--wait", type=float, default=2.0,
                        help="seconds to listen after each command (default: 2)")
    parser.add_argument("commands", nargs="*", help="console commands, one per argument")
    args = parser.parse_args()

    link = open_port(args.port, 0)
    if link is None:
        sys.exit(f"cannot open {args.port or find_port()}")
    time.sleep(0.3)
    link.reset_input_buffer()

    if not args.commands:
        link = listen(link, args.port, args.wait)
    for command in args.commands:
        if link is None:
            link = open_port(args.port, REOPEN_TIMEOUT_S)
            if link is None:
                sys.exit(f"\nthe device did not come back; '{command}' was not sent")
        link.write(command.encode() + b"\r\n")
        link.flush()
        link = listen(link, args.port, args.wait)
    if link is not None:
        close_port(link)
    print()


if __name__ == "__main__":
    main()
