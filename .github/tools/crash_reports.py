#!/usr/bin/env python3
"""Print the newest crash reports macOS wrote for the programs of a job.

usage: crash_reports.py [--most N] [DIR]

A program that ended by a signal leaves its reason here and nothing in the log of the test that started it: the
exception, the message of the library that stopped it, and the frames of the thread it happened on. Used by a step that
runs after a failure; it never fails itself.
"""
import argparse
import json
from pathlib import Path


def told(path):
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    head, body = json.loads(lines[0]), json.loads("\n".join(lines[1:]))
    print(f"--- {path.name}: {head.get('app_name')} ({head.get('timestamp')})")
    print("exception:  ", body.get("exception", {}))
    print("termination:", body.get("termination", {}))
    for image, words in body.get("asi", {}).items():
        print("message:    ", image, *words)
    images = body.get("usedImages", [])
    for thread in body.get("threads", []):
        if not thread.get("triggered"):
            continue
        print("thread:     ", thread.get("name") or thread.get("queue") or thread.get("id"))
        for frame in thread.get("frames", [])[:40]:
            index = frame.get("imageIndex", -1)
            image = images[index].get("name", "?") if 0 <= index < len(images) else "?"
            print(f"   {image:32} {frame.get('symbol') or ''} +{frame.get('symbolLocation', frame.get('imageOffset'))}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--most", type=int, default=5)
    parser.add_argument("directory", nargs="?", default=str(Path.home() / "Library/Logs/DiagnosticReports"))
    given = parser.parse_args()
    reports = sorted(Path(given.directory).glob("*.ips"), key=lambda p: p.stat().st_mtime, reverse=True)
    print(f"{len(reports)} crash reports in {given.directory}")
    for path in reports[: given.most]:
        try:
            told(path)
        except (OSError, ValueError, IndexError, AttributeError, TypeError) as why:
            print(f"--- {path.name}: cannot be read: {why}")


main()
