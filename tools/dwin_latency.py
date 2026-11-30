#!/usr/bin/env python3
"""Summarize DWIN transition and render timings from an ESP-IDF monitor log."""

import argparse
import math
import re
import statistics
from pathlib import Path

TRANSITION = re.compile(r"Screen \d+ ready: render_wait=(\d+)ms setup=(\d+)ms")
RENDER = re.compile(r"Rendered screen=\d+ cmd=-?\d+ queue=(\d+)ms render=(\d+)ms")


def collect(lines):
    values = {
        "transition": [],
        "display_mutex_wait": [],
        "screen_setup": [],
        "render_queue": [],
        "render": [],
    }
    for line in lines:
        if match := TRANSITION.search(line):
            wait, setup = map(int, match.groups())
            values["transition"].append(wait + setup)
            values["display_mutex_wait"].append(wait)
            values["screen_setup"].append(setup)
        if match := RENDER.search(line):
            queue, render = map(int, match.groups())
            values["render_queue"].append(queue)
            values["render"].append(render)
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--min-transitions", type=int, default=50)
    parser.add_argument("--min-renders", type=int, default=1)
    args = parser.parse_args()
    if args.min_transitions < 1 or args.min_renders < 1:
        parser.error("minimum sample counts must be positive")

    with args.log.open(encoding="utf-8", errors="replace") as log:
        results = collect(log)
    print(f"{'metric':<22} {'n':>6} {'median_ms':>10} {'p95_ms':>8} {'max_ms':>8}")
    for metric, samples in results.items():
        if samples:
            ordered = sorted(samples)
            p95 = ordered[math.ceil(len(ordered) * 0.95) - 1]
            print(f"{metric:<22} {len(ordered):>6} {statistics.median(ordered):>10g} {p95:>8} {ordered[-1]:>8}")

    if len(results["transition"]) < args.min_transitions or len(results["render"]) < args.min_renders:
        parser.exit(1, "Insufficient samples for the requested benchmark.\n")


if __name__ == "__main__":
    main()
