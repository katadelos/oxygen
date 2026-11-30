#!/usr/bin/env python3
"""Control a running Oxygen simulator using Python's standard library."""

import argparse
import json
import sys
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=17373)
    sub = parser.add_subparsers(dest="operation", required=True)
    sub.add_parser("state", help="Print the complete wizard state")
    sub.add_parser("health", help="Check whether the simulator is ready")
    capture = sub.add_parser("capture", help="Save the current window as a PNG")
    capture.add_argument("path", type=Path)
    action = sub.add_parser("action", help="Send a semantic command as a JSON object")
    action.add_argument("json", help='For example: \'{"command":"next"}\'')
    tap = sub.add_parser("tap", help="Click a point in window coordinates")
    tap.add_argument("x", type=int)
    tap.add_argument("y", type=int)
    sub.add_parser("quit", help="Stop the simulator")
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error("--port must be between 1 and 65535")

    base = f"http://127.0.0.1:{args.port}"
    payload = None
    endpoint = args.operation
    if args.operation == "action":
        try:
            payload = json.loads(args.json)
        except json.JSONDecodeError as error:
            parser.error(str(error))
        if not isinstance(payload, dict):
            parser.error("action must be a JSON object")
    elif args.operation == "tap":
        payload = {"command": "tap", "x": args.x, "y": args.y}
    elif args.operation == "quit":
        payload = {"command": "quit"}
    elif args.operation == "capture":
        endpoint = "screenshot"
    if payload is not None:
        endpoint = "action"
    request = Request(
        f"{base}/{endpoint}",
        data=json.dumps(payload).encode() if payload is not None else None,
        headers={"Content-Type": "application/json"} if payload is not None else {},
    )
    try:
        with urlopen(request, timeout=10) as response:
            data = response.read()
        if args.operation == "capture":
            args.path.write_bytes(data)
            print(args.path)
        else:
            print(json.dumps(json.loads(data), indent=2))
        return 0
    except HTTPError as error:
        print(error.read().decode(errors="replace").strip(), file=sys.stderr)
    except (URLError, OSError) as error:
        print(str(error), file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
