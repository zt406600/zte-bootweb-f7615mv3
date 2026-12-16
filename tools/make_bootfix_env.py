#!/usr/bin/env python3
"""Generate a U-Boot env block that ONLY repairs a broken bootcmd.

This is the pre-flight step for a board whose U-Boot env was corrupted by a
manual `setenv bootcmd` over serial (e.g. a leading quote and a truncated
value).  Flashing any firmware reboots the box, which immediately exposes the
broken bootcmd, so fix the env first via TFTP -- see README-F7615MV30.md.

The generated block keeps EVERY original variable from the target board and
only replaces `bootcmd`.  It deliberately does NOT add BootWeb or `.flags`.
Never use an env block generated from somebody else's board.

Usage:
    # read /dev/mtd0 from the device over SSH (recommended)
    python3 tools/make_bootfix_env.py --host 192.168.0.250

    # or from a local mtd0 dump produced by install_f7615mv30.py dry-run
    python3 tools/make_bootfix_env.py --mtd0 backups/mtd0_u-boot_20261209-225751.bin

Then TFTP the resulting file to 0x280000 in U-Boot.
"""

import argparse
import importlib.util
import os
import struct
import subprocess
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))

# Reuse the installer's env codec so the two tools can never disagree about
# the on-flash format (little-endian CRC32 + NUL separated key=value list).
# Both installers share the same format; pick by --board at runtime.
_inst = {}


def _get_installer(board):
    if board not in _inst:
        modname = "install_" + board
        spec = importlib.util.spec_from_file_location(
            modname, os.path.join(HERE, modname + ".py"))
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        _inst[board] = mod
    return _inst[board]


installer = _get_installer("f7615mv30")

ENV_OFF = installer.ENV_OFF       # 0x280000
ENV_SIZE = installer.ENV_SIZE     # 0x20000

# Keep the 2.5G `ping` trigger (it does not need the target to exist), then
# continue with the original boot chain.  No BootWeb, no .flags.
BOOTFIX_BY_BOARD = {
    "f7615mv30": (b"ping 192.168.0.205; "
                  b"mtd read kernel 0x88000000; "
                  b"bootm 0x88000000#config-1"),
    "f7615mv3": (b"ping 192.168.1.1; "
                 b"nand read 0x88000000 0x1700000 0x1000000; "
                 b"bootm 0x88000000#config-1"),
}
BOOTFIX = BOOTFIX_BY_BOARD["f7615mv30"]


def read_mtd0_from_device(host):
    cmd = ["ssh", "-o", "StrictHostKeyChecking=no",
           "-o", "ConnectTimeout=8", "-o", "BatchMode=yes",
           "root@" + host, "dd if=/dev/mtd0 bs=1M count=3 2>/dev/null"]
    data = subprocess.check_output(cmd)
    if len(data) < ENV_OFF + ENV_SIZE:
        raise RuntimeError("short mtd0 read: %d bytes" % len(data))
    return data


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--mtd0", help="local 3 MiB u-boot partition dump")
    src.add_argument("--host", help="read /dev/mtd0 from this device over SSH")
    ap.add_argument("-o", "--output", default="bw-env-bootfix-only.bin")
    ap.add_argument("--board", choices=sorted(BOOTFIX_BY_BOARD),
                    default="f7615mv30",
                    help="board bootcmd profile (F7615MV3 uses raw kernel @ 0x1700000)")
    args = ap.parse_args()
    global installer, BOOTFIX
    installer = _get_installer(args.board)
    BOOTFIX = BOOTFIX_BY_BOARD[args.board]

    if args.mtd0:
        data = open(args.mtd0, "rb").read()
    else:
        print("[*] reading /dev/mtd0 from %s ..." % args.host)
        data = read_mtd0_from_device(args.host)

    blk = data[ENV_OFF:ENV_OFF + ENV_SIZE]
    kvs = installer.parse_env(blk)
    if kvs is None:
        # Try the redundant env block.
        blk = data[ENV_OFF + ENV_SIZE:ENV_OFF + 2 * ENV_SIZE]
        kvs = installer.parse_env(blk)
    if kvs is None:
        raise RuntimeError("no valid U-Boot env found at 0x280000 / 0x2a0000")

    print("[*] parsed %d variables" % len(kvs))
    old = dict(kvs).get(b"bootcmd", b"")
    print("    old bootcmd: %s" % old.decode(errors="replace"))

    patched = [(k, BOOTFIX if k == b"bootcmd" else v) for k, v in kvs]
    env = installer.build_env(patched)
    back = installer.parse_env(env)
    if back is None or installer.build_env(back) != env:
        raise RuntimeError("env round-trip check failed")

    open(args.output, "wb").write(env)
    crc = struct.unpack("<I", env[:4])[0]
    calc = zlib.crc32(env[4:]) & 0xFFFFFFFF
    print("[OK] wrote %s (%d bytes, %d keys, crc=%08x %s)" %
          (args.output, len(env), len(back), crc,
           "valid" if crc == calc else "INVALID"))
    print("    new bootcmd: %s" % BOOTFIX.decode())
    print()
    print("Next (in U-Boot, with this file on your TFTP server):")
    print("  tftp 0x82000000 %s" % os.path.basename(args.output))
    print("  nand erase 0x280000 0x20000")
    print("  nand write 0x82000000 0x280000 0x20000")
    print("  reset")
    return 0


if __name__ == "__main__":
    sys.exit(main())
