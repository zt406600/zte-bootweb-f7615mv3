/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Board profile for ZTE ZXHN F7615MV3 (China Mobile Wi-Fi 6 PON gateway,
 * HW V3.0, vid=29).  Built with -DBOARD_F7615MV3.
 *
 * The ZX279133 shares the whole low-level register map with the ZX279131
 * and F7615MV30 (UART0/SPIFC/GPIO/MDIO/PP/SW bases are identical), so only
 * the board-level policy below differs:
 *
 *   - 256 MiB skyhigh SPI-NAND, 2K page / 128 B OOB / 128 KiB block
 *     (backup of the real device confirms 128 KiB erase blocks, 128 B OOB)
 *   - ZWRT F7615MV3 flash layout (preserves all OEM calibration / config
 *     partitions and the trailing 1 MiB BBT guard):
 *       0x0000000..0x1700000  OEM 23 MiB  (u-boot/others/parameter tags/
 *                              wlan/usercfg/middle) -- protected
 *       0x1700000..0x2700000  raw "kernel" partition, 16 MiB FIT
 *       0x2700000..0x0ff00000 "ubi" partition, 216 MiB rootfs + rootfs_data
 *       0x0ff00000..0x10000000 bbt_reserved 1 MiB -- protected
 *   - U-Boot env sits at 0x280000 (block 20) -- verified from the real
 *     F7615MV3 U-Boot env dump (bootcmd=zxboot, V2.0.0P1N19)
 *   - BootWeb image + state live in free blocks 16..19 of the u-boot
 *     partition (real device backup shows blocks 16..19 are all 0xFF)
 *   - Recovery console network is selectable at build time:
 *       default (generic, for anyone) : 192.168.1.1 + DHCP 192.168.1.100
 *       -DBW_CONSOLE_BENCH (local dev): 192.168.0.250, DHCP off
 */
#ifndef BOOTWEB_BOARD_F7615MV3_H
#define BOOTWEB_BOARD_F7615MV3_H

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
 * Buttons recovered from the live OEM bspdriver.ko GPIO table on F7615MV3
 * (KEY_RESTORE = gpio0.0 / global 0, WLAN_SW = gpio1.14 / global 30, both
 * idle-high active-low; confirmed via OEM GPIO input registers).
 * Encoding is (bank << 4 | pin) to match hw.c gpio_get()/gpio_set_output().
 * Front-panel LEDs are not driven (BW_NO_LEDS=1). */
#define GPIO_BTN_RESET		0x00U	/* gpio0.0  = global 0,  KEY_RESTORE (OEM table) */
#define GPIO_BTN_WLAN		0x1eU	/* gpio1.14 = global 30, WLAN_SW/WPS (OEM table) */
#define GPIO_BTN_LED		0x1eU	/* alias WPS; no separate LED key */
#define BW_NO_LEDS		1
#define GPIO_LED_POWER		0
#define GPIO_LED_PON		0
#define GPIO_LED_FAULT		0
#define GPIO_LED_WAN		0
#define GPIO_LED_WLAN		0

/* ---------- SPI-NAND geometry (skyhigh HYF2GQ4UTACAE, 256 MiB) ---------- */
#define NAND_PAGE_SIZE		2048U
#define NAND_OOB_SIZE		128U
#define NAND_PAGES_PER_BLK	64U
#define NAND_BLOCK_SIZE		(NAND_PAGE_SIZE * NAND_PAGES_PER_BLK)
#define NAND_TOTAL_BLOCKS	2048U

/* ---------- Flash layout in 128 KiB blocks ----------
 *  0..23    u-boot   (0x0000000..0x0300000)
 *    0..15   U-Boot code (protected; code + RSA chain)
 *    16..18  BootWeb uImage   (0x200000..0x260000)
 *    19      BootWeb state    (0x260000)
 *    20..21  U-Boot env      (0x280000 + redundant)
 *    22      free / spare state
 *    23      spare, deliberately left protected
 * 24..39   others   (0x0300000..0x0500000)  protected
 * 40..55   parameter tags (0x0500000..0x0700000) protected
 * 56..71   wlan     (0x0700000..0x0900000)  protected (MT7916 caldata)
 * 72..135  usercfg  (0x0900000..0x1100000)  protected
 * 136..183 middle   (0x1100000..0x1700000)  protected
 * 184..311 kernel   (0x1700000..0x2700000)  writable, raw FIT (16 MiB)
 * 312..2039 ubi     (0x2700000..0x0ff00000) writable, rootfs+rootfs_data (216 MiB)
 * 2040..2047 bbt_reserved (0x0ff00000..0x10000000) protected
 */
#define BW_IMG_START_BLK	16U
#define BW_IMG_NR_BLKS		3U
#define BW_STATE_START_BLK	19U
#define BW_STATE_SPARE_BLK	22U

#define MTD1_UBOOT_START_BLK	0U
#define MTD1_UBOOT_NR_BLKS	24U
#define MTD1_ENV_START_BLK	20U	/* 0x280000 (verified on real device) */
#define MTD1_ENV_NR_BLKS	2U	/* block 20 + redundant block 21 */

#define MTD3_PTAG_START_BLK	40U
#define MTD3_PTAG_NR_BLKS	16U

#define BW_KERNEL_START_BLK	184U	/* 0x1700000 */
#define BW_KERNEL_NR_BLKS	128U	/* 16 MiB */

#define MTD6_MW_START_BLK	BW_IMG_START_BLK	/* legacy alias */
#define MTD6_MW_NR_BLKS		(BW_IMG_NR_BLKS + 1U)
#define MTD8_K2_START_BLK	312U
#define MTD8_K2_NR_BLKS		0U	/* no legacy kernel2 front area */

#define UBI_PART_START_BLK	312U	/* 0x2700000 */
#define UBI_PART_NR_BLKS	1728U	/* 216 MiB, blocks 312..2039 */
#define UBI_PART_FRONT_BLKS	(UBI_PART_NR_BLKS / 2U)
#define UBI_PART_MIN_GOOD	1500U
#define UBI_DEFAULT_SEQ		0x5a584257U

/* ---------- Recovery console network ---------- */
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
#define BOOTWEB_VERSION		"v2.0-f7615mv3"
#define BW_BOARD_NAME		"F7615MV3"
#define BW_DEFAULT_SN		"ZTE-F7615MV3"
#define BW_UIMAGE_NAME		"F7615MV3 BootWeb"
#define BOOTWEB_MAX_UIMAGE_SIZE	0x40000U	/* 256 KiB */

/* ---------- zxbw state ---------- */
#define ZXBW_STATE_MAGIC	0x5742585aU
#define ZXBW_STATE_VERSION	1U
#define ZXBW_MODE_OWRT		0U
#define ZXBW_MODE_BOOTWEB	2U
#define ZXBW_FLAG_UBI_REBUILT	0x01U
#define ZXBW_BOARD_MASK		0x70U
#define ZXBW_BOARD_F7615MV3	0x40U

#endif /* BOOTWEB_BOARD_F7615MV3_H */
