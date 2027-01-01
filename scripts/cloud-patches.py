#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Apply the kernel source changes listed in docs/llm/patches.md to a fresh CI checkout.

--check uses a disposable Git index at each pinned HEAD. It changes no tracked files.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

device = Path(__file__).resolve().parents[1]
patches = device / "patches"
pins = tomllib.loads((device / "upstream.toml").read_text(encoding="utf-8"))
aks = "2051df32d057e101848fee7ed94020df1ddce129"


def git(repo, *args, env=None):
    return subprocess.check_output(["git", "-C", str(repo), *args], env=env, text=True).strip()


def plan(root, flat, group):
    unix = root / "UniXNU"
    if group in ("all", "kernel"):
        yield unix, pins["unixnu"]["commit"], [
            patches / "unixnu" / (name + ".patch") for name in
            ("usb-power-and-user-ports", "memory-9gib", "mesa-upper-bound",
             "rust-pac-rewrite-jump-tables", "kernel-file-names", "nvram-room")]
        for name in ("GopFramebuffer", "ArmCpu", "ArmDTPlatform", "AppleKeyStoreState", "Adreno740"):
            path = "drivers/" + name
            pin = aks if name == "AppleKeyStoreState" else git(unix, "rev-parse", "HEAD:" + path)
            files = (sorted((patches / "adreno740").glob("*.patch")) if name == "Adreno740"
                     else [patches / "submodules" / (name + ".patch")])
            yield root / name if flat else unix / path, pin, files
    if group in ("all", "metal"):
        yield root / "NativeMetal", pins["nativemetal"]["commit"], sorted((patches / "nativemetal").glob("*.patch"))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("workspace", type=Path)
    cli.add_argument("--flat", action="store_true", help="drivers beside UniXNU for local testing")
    cli.add_argument("--group", choices=["kernel", "metal", "all"], default="all")
    mode = cli.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--apply", action="store_true", help="only on disposable GitHub-hosted machines")
    args = cli.parse_args()
    if args.apply and (args.flat or os.getenv("GITHUB_ACTIONS") != "true"):
        cli.error("use --check for local tests")
    sets = list(plan(args.workspace.resolve(), args.flat, args.group))
    total = 0
    for repo, pin, files in sets:
        if not files or git(repo, "rev-parse", "HEAD") != pin:
            raise SystemExit(f"{repo.name}: missing patches or wrong source revision (expected {pin})")
        with tempfile.TemporaryDirectory() as tmp:
            env = dict(os.environ, GIT_INDEX_FILE=str(Path(tmp) / "index"))
            git(repo, "read-tree", "HEAD", env=env)
            for path in files:
                git(repo, "apply", "--cached", str(path), env=env)
            print(f"{repo.name} {pin[:12]}: {len(files)} patches OK")
            total += len(files)
    if args.apply:
        for repo, _, files in sets:
            for path in files:
                if repo.name == "NativeMetal":
                    git(repo, "apply", "--index", str(path))
                else:
                    git(repo, "apply", str(path))
    print(f"{total} patches {'applied' if args.apply else 'checked against pinned sources'}")


if __name__ == "__main__":
    main()
