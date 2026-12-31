#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Read-only pre-link audit of every ARM64e Mach-O object in XNU's link.filelist.

Adapted from the Y700 Gen 3 WSL build preflight; platform and minimum OS
are explicit because an old cache can contain valid objects for a different OS.
Uses only the Python standard library (Linux/WSL and macOS).
"""
import argparse
from pathlib import Path
import struct
import sys

def version_arg(text):
    try:
        fields = [int(x) for x in text.split(".")]
        if not 1 <= len(fields) <= 3:
            raise ValueError
        fields += [0] * (3 - len(fields))
        major, minor, patch = fields
        if not (0 <= major <= 65535 and 0 <= minor <= 255 and 0 <= patch <= 255):
            raise ValueError
        return major << 16 | minor << 8 | patch
    except ValueError:
        raise argparse.ArgumentTypeError("expected major[.minor[.patch]]")

def deployment(path):
    with path.open("rb") as stream:
        header = stream.read(32)
        if len(header) != 32:
            raise ValueError("truncated Mach-O header")
        magic, cpu, subtype, kind, count, size, _, _ = struct.unpack("<8I", header)
        if (magic, cpu, kind) != (0xfeedfacf, 0x0100000c, 1) or subtype & 0xffffff != 2:
            raise ValueError("not a thin ARM64e relocatable Mach-O")
        if size > 1 << 20 or count > size // 8:
            raise ValueError("invalid load-command table")
        data = stream.read(size)
    if len(data) != size:
        raise ValueError("truncated load-command table")
    offset, version = 0, None
    for _ in range(count):
        if offset + 8 > size:
            raise ValueError("truncated load command")
        cmd, length = struct.unpack_from("<II", data, offset)
        if length < 8 or length % 8 or offset + length > size:
            raise ValueError("invalid load-command size")
        if cmd == 0x32:  # LC_BUILD_VERSION
            if length < 24 or version is not None:
                raise ValueError("invalid or repeated LC_BUILD_VERSION")
            platform, minimum, _, tools = struct.unpack_from("<4I", data, offset + 8)
            if 24 + tools * 8 != length:
                raise ValueError("invalid LC_BUILD_VERSION tool count")
            version = platform, minimum
        offset += length
    if offset != size or version is None:
        raise ValueError("missing deployment metadata or malformed table")
    return version

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tree", required=True, type=Path, help="prepared build tree root")
    ap.add_argument("--object-dir", required=True, type=Path, help="directory used by the generated link command")
    ap.add_argument("--filelist", type=Path, help="defaults to object-dir/link.filelist")
    ap.add_argument("--platform", required=True, type=int, help="Mach-O platform number (e.g. 2 for iOS)")
    ap.add_argument("--version", required=True, type=version_arg, help="exact minimum deployment version")
    ap.add_argument("--extra-object", action="append", default=[], help="object outside link.filelist, repeat for each")
    args = ap.parse_args()
    tree = args.tree.resolve()
    objdir = args.object_dir.resolve()
    filelist = (args.filelist or objdir / "link.filelist").resolve()
    if not objdir.is_relative_to(tree) or not filelist.is_relative_to(tree):
        print("FAIL: object directory or filelist outside tree")
        return 1
    try:
        entries = [line.strip() for line in filelist.read_text(encoding="utf-8").splitlines() if line.strip()]
    except (OSError, UnicodeError):
        print("FAIL: unreadable link.filelist")
        return 1
    if not entries:
        print("FAIL: empty link.filelist")
        return 1
    entries += args.extra_object
    good = 0
    for number, entry in enumerate(entries, 1):
        try:
            path = (objdir / entry).resolve()
            if not path.is_relative_to(tree):
                raise ValueError("outside tree")
            expected = args.platform, args.version
            got = deployment(path)
            if got != expected:
                raise ValueError(f"deployment {got[0]}:{got[1]:#x}, expected {expected[0]}:{expected[1]:#x}")
        except (OSError, ValueError, RuntimeError) as error:
            # Number is enough to find the bad line without printing local paths.
            print(f"FAIL: object #{number}: {str(error) if isinstance(error, ValueError) else 'unreadable object'}")
        else:
            good += 1
    print(f"{good}/{len(entries)} ARM64e objects match deployment")
    return 0 if good == len(entries) else 1

if __name__ == "__main__":
    sys.exit(main())
