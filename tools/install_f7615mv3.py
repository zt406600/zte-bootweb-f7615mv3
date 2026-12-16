#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Install / uninstall ZTE-BootWeb on a ZX279133 F7615MV3.

The board is expected to be running ZWRT/OpenWrt with SSH (192.168.1.1 by
default; override with --host), a writable "u-boot" MTD partition, and
mtd-utils (flash_erase / nandwrite).  For the stock OEM system see
README-F7615MV3.md for the manual telnet/mtd_debug path.
Unlike the F7610U installer (OEM telnet), this one works over SSH + the
device's own mtd-utils and never touches the host PC network configuration.

Nothing here is tied to a fixed host PC address: the bootcmd ping target is
configurable via --ping-target (default 192.168.1.1).  The ping only triggers
U-Boot's 2.5G outerphy init and does not require that host to exist.

What it writes, inside the 3 MiB "u-boot" partition:

  0x200000  bootweb.uImage        (blocks 16..18, 384 KiB)
  0x260000  zxbw_state page       (block 19, 2 KiB)
  0x280000  U-Boot env block      (block 20, 128 KiB, CRC32 protected)

U-Boot code (0..0x1e0000) and the preserved OEM partitions "others",
"parameter tags", "wlan", "usercfg", "middle" plus the trailing 1 MiB
"bbt_reserved" are NEVER written.  A full copy of the u-boot partition is
saved locally before any write.

Usage:
  python3 tools/install_f7615mv3.py --image dist/bootweb-f7615mv3.uImage          # dry run
  python3 tools/install_f7615mv3.py --image dist/bootweb-f7615mv3.uImage --apply
  python3 tools/install_f7615mv3.py --restore backups/mtd0_u-boot.bin --apply
"""
import argparse
import os
import re
import struct
import subprocess
import sys
import zlib
from datetime import datetime

HOST = "192.168.1.1"            # device default; override with --host
PING_TARGET = "192.168.1.1"     # bootcmd outerphy trigger; need not be reachable
ENV_OFF = 0x280000
ENV_SIZE = 0x20000
IMG_OFF = 0x200000
IMG_MAX = 0x40000
STATE_OFF = 0x260000
BLOCK = 0x20000
ERASE_START = 0x200000
ERASE_BLOCKS = 5                # blocks 16,17,18,19,20

def bootcmd(ping_target):
    """bootcmd is positional: BootWeb links at 0x8f000000.  The leading ping
    only kicks U-Boot's RTL8226 2.5G outerphy init; target need not be alive.
    F7615MV3 uses the ZWRT layout: raw FIT kernel @ 0x1700000 (16 MiB) with
    FIT config-1, addressed by absolute offset (stock U-Boot mtdparts names
    the OEM slots kernel1/kernel2, not "kernel")."""
    return (
        f"ping {ping_target}; "
        "nand read 0x8f000000 0x200000 0x40000; "
        "bootm 0x8f000000; "
        "nand read 0x88000000 0x1700000 0x1000000; "
        "bootm 0x88000000#config-1"
    )

ZXBW_STATE_MAGIC = 0x5742585A
ZXBW_STATE_VERSION = 1
ZXBW_MODE_OWRT = 0
ZXBW_MODE_BOOTWEB = 2
ZXBW_BOARD_F7615MV3 = 0x40

SSH_OPTS = ["-o", "StrictHostKeyChecking=no", "-o", "ConnectTimeout=10",
            "-o", "BatchMode=yes"]


def ssh(host, cmd, binary=False, check=True):
    r = subprocess.run(["ssh"] + SSH_OPTS + [f"root@{host}", cmd],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if check and r.returncode != 0:
        raise RuntimeError(f"ssh failed ({r.returncode}): {cmd}\n"
                           f"{r.stderr.decode(errors='replace')}")
    return r.stdout


def scp(host, local, remote, check=True):
    r = subprocess.run(["scp"] + SSH_OPTS + [local, f"root@{host}:{remote}"],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if check and r.returncode != 0:
        raise RuntimeError(f"scp failed: {r.stderr.decode(errors='replace')}")


def parse_env(blk):
    """Return [(key_bytes, value_bytes), ...] or None on CRC mismatch.

    Keep keys and values as raw bytes: a U-Boot env block is a byte stream,
    and a lossy text codec would corrupt any non-UTF-8 byte in bootargs /
    mtdparts / versioninfo.
    """
    if len(blk) < ENV_SIZE:
        return None
    crc = struct.unpack("<I", blk[:4])[0]
    calc = zlib.crc32(blk[4:ENV_SIZE]) & 0xFFFFFFFF
    if crc != calc:
        return None
    body = blk[4:ENV_SIZE].split(b"\x00\x00")[0]
    kvs = []
    for item in body.split(b"\x00"):
        if b"=" in item:
            k, v = item.split(b"=", 1)
            kvs.append((k, v))
    return kvs


def build_env(kvs):
    """Serialise [(key, value)] bytes into a U-Boot env block.

    Format: CRC32(LE) + "k=v\\0" * N + "\\0" + 0xFF padding.  The NUL
    separator after EVERY variable is mandatory - merely advancing the
    offset over the 0xFF padding concatenates all variables into one
    string and silently bricks the env on the next boot.
    """
    buf = bytearray(b"\xff" * ENV_SIZE)
    off = 4
    for k, v in kvs:
        raw = k + b"=" + v
        if off + len(raw) + 2 >= ENV_SIZE:
            raise RuntimeError("U-Boot env overflow")
        buf[off:off + len(raw)] = raw
        off += len(raw)
        buf[off] = 0            # NUL separator
        off += 1
    buf[off] = 0                # second NUL terminates the list
    struct.pack_into("<I", buf, 0,
                     zlib.crc32(buf[4:ENV_SIZE]) & 0xFFFFFFFF)
    return bytes(buf)


def patched_env(kvs, ping_target=PING_TARGET):
    d = dict(kvs)
    d[b"bootcmd"] = bootcmd(ping_target).encode("utf-8")
    d[b"bootdelay"] = b"1"
    d[b".flags"] = b"bootcmd:sr"
    # Preserve everything else (ethact, ipaddr, serverip, mtdparts, ...).
    # `.flags` MUST come after `bootcmd` for U-Boot env_import().
    out = [(k, v) for k, v in d.items()
           if k not in (b"bootcmd", b".flags")]
    out.append((b"bootcmd", d[b"bootcmd"]))
    out.append((b".flags", d[b".flags"]))
    return out


def build_state(mode):
    body = struct.pack("<III", ZXBW_STATE_MAGIC, ZXBW_STATE_VERSION, mode)
    body += b"\x00" * 6                     # mac
    body += b"\x00"                         # mac_valid
    body += bytes([ZXBW_BOARD_F7615MV3])   # reserved0 = board id
    body += b"\x00" * 32                    # sn
    assert len(body) == 52, len(body)
    crc = zlib.crc32(body) & 0xFFFFFFFF
    return (body + struct.pack("<I", crc)).ljust(2048, b"\xff")


def check_layout(host):
    txt = ssh(host, "cat /proc/mtd").decode(errors="replace")
    want = {
        "u-boot", "others", "parameter tags", "wlan", "usercfg", "middle",
        "kernel", "ubi", "bbt_reserved",
    }
    got = {}
    for line in txt.splitlines():
        m = re.match(r'mtd(\d+):\s+([0-9a-fA-F]+)\s+[0-9a-fA-F]+\s+"([^"]+)"', line.strip())
        if m:
            got[m.group(3)] = int(m.group(2), 16)
    missing = want - set(got)
    if missing:
        raise RuntimeError(f"Unexpected /proc/mtd layout (missing {sorted(missing)}):\n{txt}")
    if got.get("u-boot") != 0x300000:
        raise RuntimeError(f"u-boot partition must be 3 MiB, got {got.get('u-boot'):#x}")
    print("[OK] F7615MV3 9-partition (OEM-preserving) layout detected.")
    return txt


def read_partition(host):
    print("[..] reading /dev/mtd0 (3 MiB) ...")
    return ssh(host, "dd if=/dev/mtd0 bs=1048576 count=3 2>/dev/null")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default=HOST,
                    help="device SSH address (default 192.168.1.1; "
                         "use 192.168.0.250 on the local bench)")
    ap.add_argument("--ping-target", default=PING_TARGET,
                    help="bootcmd ping target for 2.5G outerphy init "
                         "(default 192.168.1.1; need not be reachable)")
    ap.add_argument("--image", default="dist/bootweb-f7615mv3.uImage")
    ap.add_argument("--backup-dir", default="backups")
    ap.add_argument("--apply", action="store_true",
                    help="actually write to the device (default: dry run)")
    ap.add_argument("--restore", metavar="MTD0_IMAGE",
                    help="restore a previously saved u-boot partition")
    ap.add_argument("--reboot", action="store_true",
                    help="reboot the device after a successful install")
    args = ap.parse_args()

    os.makedirs(args.backup_dir, exist_ok=True)
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")

    if args.restore:
        if not args.apply:
            print("Dry run: would restore", args.restore)
            return 0
        print("[!!] Restoring full u-boot partition from", args.restore)
        scp(args.host, args.restore, "/tmp/bw-mtd0-restore.bin")
        ssh(args.host, "mtd write /tmp/bw-mtd0-restore.bin u-boot && sync")
        print("[OK] restored. Reboot manually.")
        return 0

    check_layout(args.host)
    mtd0 = read_partition(args.host)
    if len(mtd0) != 3 * 1048576:
        raise RuntimeError(f"short mtd0 read: {len(mtd0)} bytes")

    backup = os.path.join(args.backup_dir, f"mtd0_u-boot_{stamp}.bin")
    with open(backup, "wb") as f:
        f.write(mtd0)
    print("[OK] backup saved:", backup)

    env_blk = mtd0[ENV_OFF:ENV_OFF + ENV_SIZE]
    kvs = parse_env(env_blk)
    if kvs is None:
        env_blk = mtd0[ENV_OFF + ENV_SIZE:ENV_OFF + 2 * ENV_SIZE]
        kvs = parse_env(env_blk)
    if kvs is None:
        raise RuntimeError("Cannot find a valid U-Boot env block (CRC mismatch)")
    print(f"[OK] env block parsed ({len(kvs)} keys), bootcmd currently:")
    print("     ", dict(kvs).get(b"bootcmd", b"<none>").decode(errors="replace"))

    img = open(args.image, "rb").read()
    if len(img) < 128 or len(img) > IMG_MAX:
        raise RuntimeError(f"bad bootweb.uImage size: {len(img)}")
    if img[:4] != b"\x27\x05\x19\x56":
        raise RuntimeError("not a U-Boot legacy uImage")
    if struct.unpack(">I", img[16:20])[0] != 0x8F000000:
        raise RuntimeError("uImage load address is not 0x8f000000")
    img_name = img[32:64].split(bytes([0]))[0]
    if img_name != b"F7615MV3 BootWeb":
        raise RuntimeError(f"uImage name is {img_name!r}, expected b'F7615MV3 BootWeb'")
    print(f"[OK] bootweb.uImage {len(img)} bytes, name={img_name.decode()!r}")

    env_new = build_env(patched_env(kvs, args.ping_target))
    st_owrt = build_state(ZXBW_MODE_OWRT)
    st_web = build_state(ZXBW_MODE_BOOTWEB)

    work = os.path.join(args.backup_dir, f"stage_{stamp}")
    os.makedirs(work, exist_ok=True)
    files = {
        "bw-env.bin": env_new,
        "bw-state-owrt.bin": st_owrt,
        "bw-state-bootweb.bin": st_web,
        "bw-bootweb.uImage": img,
        "bw-zte-boot": open(os.path.join(os.path.dirname(__file__),
                                         "zte-boot"), "rb").read(),
    }
    for name, data in files.items():
        with open(os.path.join(work, name), "wb") as f:
            f.write(data)
    print("[OK] staged files in", work)

    script = f"""set -e
flash_erase /dev/mtd0 {ERASE_START:#x} {ERASE_BLOCKS}
nandwrite -s {IMG_OFF:#x} -p /dev/mtd0 /tmp/bw-bootweb.uImage
nandwrite -s {STATE_OFF:#x} -p /dev/mtd0 /tmp/bw-state-bootweb.bin
nandwrite -s {ENV_OFF:#x} -p /dev/mtd0 /tmp/bw-env.bin
mkdir -p /usr/share/bootweb /usr/sbin
cp /tmp/bw-state-owrt.bin /usr/share/bootweb/state-owrt.bin
cp /tmp/bw-state-bootweb.bin /usr/share/bootweb/state-bootweb.bin
cp /tmp/bw-zte-boot /usr/sbin/zte-boot
chmod 755 /usr/sbin/zte-boot
sync
echo INSTALL_OK
"""
    print("\n--- device-side script ---")
    print(script)

    if not args.apply:
        print("DRY RUN: nothing written. Re-run with --apply to install.")
        return 0

    for name in files:
        scp(args.host, os.path.join(work, name), f"/tmp/{name}")
    out = ssh(args.host, script).decode(errors="replace")
    print(out.strip())
    if "INSTALL_OK" not in out:
        raise RuntimeError("device-side install did not complete")

    # Verify the three written regions by reading back.
    back = ssh(args.host, f"dd if=/dev/mtd0 bs=1048576 count=3 2>/dev/null")
    ok = (back[IMG_OFF:IMG_OFF + len(img)] == img
          and back[STATE_OFF:STATE_OFF + 2048] == st_web
          and back[ENV_OFF:ENV_OFF + ENV_SIZE] == env_new)
    print("[OK] readback verify:", "PASS" if ok else "FAIL")
    if not ok:
        raise RuntimeError("readback mismatch - restore with --restore")

    print("\n[OK] BootWeb installed. Notes:")
    print("  * Recovery console: http://192.168.1.1/ (generic build: set PC to")
    print("    DHCP and it will get 192.168.1.100; bench build: 192.168.0.250).")
    print("  * Plug the cable into a 1GbE LAN port (lan2/lan3/lan4); the")
    print("    2.5G RTL8226 (reset gpio1.0) is initialised by U-Boot, not by")
    print("    the bare-metal driver.")
    print("  * First boot enters the recovery console (state.mode=bootweb).")
    print("  * Later: `zte-boot bootweb && reboot` to return to it.")
    print("  * Emergency rollback:", backup)
    if args.reboot:
        ssh(args.host, "reboot", check=False)
        print("[..] reboot requested")
    else:
        print("  * Run `reboot` on the device when ready.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as e:
        print("ERROR:", e, file=sys.stderr)
        sys.exit(1)
