/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Board profile for ZTE ZXHN F7615MV30 (ZX279133, XG-PON AX3000 ONU).
 *
 * Built with -DBOARD_F7615MV30.  The ZX279133 shares the whole low-level
 * register map with the ZX279131 (UART0/SPIFC/GPIO/MDIO/PP/SW bases are
 * identical), so only the board-level policy below differs:
 *
 *   - 256 MiB skyhigh SPI-NAND, 2K page / 128 B OOB / 128 KiB block
 *   - OpenWrt 5-partition layout (no "middleware" / "kernel2" partitions)
 *   - FIT lives in the raw "kernel" partition, booted with #config-1
 *   - U-Boot env sits at 0x280000 (block 20), NOT at mtd1+0xA0000
 *   - BootWeb image + state live in free blocks of the u-boot partition
 *   - Recovery console network is selectable at build time:
 *       default (generic, for anyone) : 192.168.1.1 + DHCP 192.168.1.100
 *       -DBW_CONSOLE_BENCH (local dev): 192.168.0.250, DHCP off
 *     See the "Recovery console network" block below.
 */
#ifndef BOOTWEB_BOARD_F7615MV30_H
#define BOOTWEB_BOARD_F7615MV30_H

/* ---------- RAM layout (512 MiB DDR @ 0x80000000) ---------- */
#define FIT_LOAD_ADDR		0x8c000000UL	/* unused on this board, kept for API */
#define FIT_MAX_SIZE		0x01000000UL	/* kernel partition = 16 MiB */
#define FORCE_WEB_MAGIC_ADDR	0x8df00000UL
#define FORCE_WEB_MAGIC		0x5742585aU	/* "ZXBW" LE */

#define UPLOAD_BUF_ADDR		0x90000000UL
#define UPLOAD_MAX_SIZE		(96UL * 1024 * 1024)
#define SYNTH_UBI_ADDR		0x96000000UL
#define SYNTH_UBI_MAX_SIZE	(108UL * 1024 * 1024)

/* ---------- GPIO / buttons / LEDs ----------
 * MEASURED 2026-12-10 on real F7615MV30 hardware (sysfs gpio, base 512):
 *   Reset (recessed pinhole) : gpio0.0  = global 512, active-low
 *   WPS                      : gpio1.14 = global 542, active-low
 * Encoding is (bank << 4 | pin) to match hw.c gpio_get()/gpio_set_output().
 * Holding either for ~500 ms during the 3 s power-on window enters recovery.
 * NOTE: GPIO_BTN_RESET is 0x00, so recovery_button_pressed() must use a
 * boolean return (not "pin number, 0 = none") or a real Reset press is lost.
 *
 * Front-panel LEDs are a 16-bit serial shift register (gpio1.7/1.10/1.11,
 * unverified); driving them as plain GPIO would corrupt the SR.  Keep all
 * LED output as no-ops until an SR driver is ported. */
#define GPIO_BTN_RESET		0x00U	/* gpio0.0  = global 512, RESET (measured) */
#define GPIO_BTN_WLAN		0x1eU	/* gpio1.14 = global 542, WPS (measured) */
#define GPIO_BTN_LED		0x1eU	/* alias WPS; no separate LED key on this board */
#define BW_NO_LEDS		1
#define GPIO_LED_POWER		0
#define GPIO_LED_PON		0
#define GPIO_LED_FAULT		0
#define GPIO_LED_WAN		0
#define GPIO_LED_WLAN		0

/* ---------- SPI-NAND geometry (skyhigh, ID 01-25-01) ---------- */
#define NAND_PAGE_SIZE		2048U
#define NAND_OOB_SIZE		128U
#define NAND_PAGES_PER_BLK	64U
#define NAND_BLOCK_SIZE		(NAND_PAGE_SIZE * NAND_PAGES_PER_BLK)
#define NAND_TOTAL_BLOCKS	2048U

/* ---------- Flash layout in 128 KiB blocks ----------
 *  0..23   u-boot   (0x0000000..0x0300000)
 *    0..13   U-Boot code (protected)
 *    14..15  free
 *    16..18  BootWeb uImage   (0x200000..0x260000)
 *    19      BootWeb state    (0x260000)
 *    20..21  U-Boot env      (0x280000 + redundant)
 *    22..23  free / spare state
 * 24..39   others   (0x0300000..0x0500000)  protected
 * 40..55   parameter tags (0x0500000..0x0700000) protected
 * 56..183  kernel   (0x0700000..0x1700000)  writable, raw FIT
 * 184..2047 ubi     (0x1700000..0x10000000) writable, rootfs+rootfs_data
 */
#define BW_IMG_START_BLK	16U
#define BW_IMG_NR_BLKS		3U
#define BW_STATE_START_BLK	19U
#define BW_STATE_SPARE_BLK	22U

#define MTD1_UBOOT_START_BLK	0U
#define MTD1_UBOOT_NR_BLKS	24U
#define MTD1_ENV_START_BLK	20U	/* 0x280000 */
#define MTD1_ENV_NR_BLKS	2U	/* block 20 + redundant block 21 */

#define MTD3_PTAG_START_BLK	40U
#define MTD3_PTAG_NR_BLKS	16U

#define BW_KERNEL_START_BLK	56U	/* 0x0700000 */
#define BW_KERNEL_NR_BLKS	128U	/* 16 MiB */

#define MTD6_MW_START_BLK	BW_IMG_START_BLK	/* legacy alias */
#define MTD6_MW_NR_BLKS		(BW_IMG_NR_BLKS + 1U)
#define MTD8_K2_START_BLK	184U
#define MTD8_K2_NR_BLKS		0U	/* no legacy kernel2 front area */

#define UBI_PART_START_BLK	184U	/* 0x1700000 */
#define UBI_PART_NR_BLKS	1864U	/* 233 MiB, blocks 184..2047 */
/* There is no legacy "kernel2 front area" on this board.  Pick a value
 * strictly inside the partition range (not 0, not NR_BLKS) so the shared
 * `i < UBI_PART_FRONT_BLKS` test in the (unreachable) legacy status
 * scanner stays an ordinary comparison and cannot trip
 * -Werror=type-limits. */
#define UBI_PART_FRONT_BLKS	(UBI_PART_NR_BLKS / 2U)
#define UBI_PART_MIN_GOOD	1500U
#define UBI_DEFAULT_SEQ		0x5a584257U

/* ---------- Recovery console network ----------
 * Two build-time profiles, same source tree:
 *
 *   GENERIC (default, BOARD=f7615mv30):
 *       console 192.168.1.1, DHCP hands out 192.168.1.100.
 *       This is the upstream ZTE-BootWeb convention: plug a PC into any
 *       LAN port, set it to DHCP, open http://192.168.1.1/ - works for
 *       anyone, any environment, no special host setup.  This is what a
 *       released / standalone image must use.
 *
 *   BENCH (-DBW_CONSOLE_BENCH, i.e. make BOARD=f7615mv30 BENCH=1):
 *       console 192.168.0.250, DHCP disabled.  Only for the local developer
 *       bench where the host PC is pinned to 192.168.0.205 and must not be
 *       moved or have its DNS/gateway rewritten.  Never ship this variant.
 */
#if defined(BW_CONSOLE_BENCH)
#define BW_SERVER_IP		0xc0a800faU	/* 192.168.0.250 */
#define BW_DHCP_CLIENT_IP	0xc0a80064U	/* 192.168.0.100 */
#define BW_DHCP_ENABLE		0
#define BW_CONSOLE_URL		"http://192.168.0.250/"
#else
#define BW_SERVER_IP		0xc0a80101U	/* 192.168.1.1 */
#define BW_DHCP_CLIENT_IP	0xc0a80164U	/* 192.168.1.100 */
#define BW_DHCP_ENABLE		1
#define BW_CONSOLE_URL		"http://192.168.1.1/"
#endif

/* ---------- BootWeb image identity ---------- */
#define BOOTWEB_VERSION		"v2.0-f7615mv30"
#define BW_BOARD_NAME		"F7615MV30"
#define BW_DEFAULT_SN		"ZTE-F7615MV30"
#define BW_UIMAGE_NAME		"F7615MV30 BootWeb"
#define BOOTWEB_MAX_UIMAGE_SIZE	0x40000U	/* 256 KiB */

/* ---------- zxbw state ---------- */
#define ZXBW_STATE_MAGIC	0x5742585aU
#define ZXBW_STATE_VERSION	1U
#define ZXBW_MODE_OWRT		0U
#define ZXBW_MODE_BOOTWEB	2U
#define ZXBW_FLAG_UBI_REBUILT	0x01U
#define ZXBW_BOARD_MASK		0x30U
#define ZXBW_BOARD_F7610U	0x10U
#define ZXBW_BOARD_F7610M0	0x20U
#define ZXBW_BOARD_F7615MV30	0x30U

#endif /* BOOTWEB_BOARD_F7615MV30_H */
