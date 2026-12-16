#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Generate a BootWeb U-Boot env + state pages from a local u-boot (mtd0/mtd1) dump.

The device's own env block at 0x280000 (or its redundant copy at 0x2a0000) is
parsed and every variable is preserved; only `bootcmd`, `bootdelay` and
`.flags` are replaced so the boot chain loads BootWeb and then the raw FIT
kernel from the ZWRT layout.  Never reuse an env block generated from another
board (it carries that board's MAC / parameters).

Usage:
  python3 tools/make_bootweb_env.py --board f7615mv3 \\
      --mtd0 backups/mtd1_u-boot.bin --out-dir staged/
"""
import argparse
import importlib.util
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))


def load_installer(board):
    name = "install_" + board
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, name + ".py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--board", choices=["f7615mv30", "f7615mv3"], default="f7615mv3")
    ap.add_argument("--mtd0", required=True,
                    help="u-boot partition dump (mtd0 on ZWRT, mtd1 on OEM; 3 MiB)")
    ap.add_argument("--ping-target", default="192.168.1.1",
                    help="bootcmd ping target for 2.5G outerphy init (need not be reachable)")
    ap.add_argument("--out-dir", default="staged")
    args = ap.parse_args()

    inst = load_installer(args.board)
    data = open(args.mtd0, "rb").read()
    if len(data) < 0x300000:
        raise RuntimeError(f"{args.mtd0}: expected at least 3 MiB, got {len(data)}")

    blk = data[inst.ENV_OFF:inst.ENV_OFF + inst.ENV_SIZE]
    kvs = inst.parse_env(blk)
    if kvs is None:
        blk = data[inst.ENV_OFF + inst.ENV_SIZE:inst.ENV_OFF + 2 * inst.ENV_SIZE]
        kvs = inst.parse_env(blk)
    if kvs is None:
        raise RuntimeError("no valid U-Boot env block at 0x280000 / 0x2a0000")
    print(f"[OK] parsed {len(kvs)} env variables")
    print("     old bootcmd:", dict(kvs).get(b"bootcmd", b"<none>").decode(errors="replace"))

    env_new = inst.build_env(inst.patched_env(kvs, args.ping_target))
    back = inst.parse_env(env_new)
    if back is None or inst.build_env(back) != env_new:
        raise RuntimeError("env round-trip check failed")
    print("     new bootcmd:", dict(back)[b"bootcmd"].decode())

    os.makedirs(args.out_dir, exist_ok=True)
    files = {
        "bw-env.bin": env_new,
        "bw-state-owrt.bin": inst.build_state(inst.ZXBW_MODE_OWRT),
        "bw-state-bootweb.bin": inst.build_state(inst.ZXBW_MODE_BOOTWEB),
    }
    for name, payload in files.items():
        path = os.path.join(args.out_dir, name)
        with open(path, "wb") as f:
            f.write(payload)
        print(f"[OK] wrote {path} ({len(payload)} B)")
    print("     .flags is placed after bootcmd (U-Boot env_import requirement)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
