#!/usr/bin/env python3
# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

"""Convert a Kodi XML skin to QML. See README.md."""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from skin2qml.convert import convert  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--skin", required=True, help="skin add-on directory")
    ap.add_argument("--kodi-root", required=True, help="Kodi source tree (system/, addons/)")
    ap.add_argument("--out", required=True, help="output directory")
    ap.add_argument("--window", action="append", help="window XML to convert (default: all)")
    ap.add_argument("--screen-height", type=int, default=1080,
                    help="screen height for conditional include files (default 1080)")
    args = ap.parse_args()
    report = convert(args.skin, args.kodi_root, args.out, args.window, args.screen_height)
    if args.window:
        names = {os.path.splitext(w)[0] for w in args.window}
        report = {k: v for k, v in report.items() if k in names}
    errors = {k: v["error"] for k, v in report.items() if "error" in v}
    for k, e in errors.items():
        print("%s: %s" % (k, e), file=sys.stderr)
    print("%d windows converted, %d failed" % (len(report) - len(errors), len(errors)))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
