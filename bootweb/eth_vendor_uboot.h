/* SPDX-License-Identifier: GPL-2.0-only
 * ZX279133 vendor-U-Boot resident Ethernet attach for F7615MV3 BootWeb.
 *
 * U-Boot 2021.01 on this SoC already contains the only working NPPT/IDM/PPU
 * Ethernet driver.  BootWeb discovers the live legacy eth_device in DRAM,
 * calls its init/send/recv callbacks through an x18-preserving trampoline,
 * and temporarily hooks the driver's RAM-resident RX callback slot.
 * Network attach approach ported from traceless/zte133-flash (F7005MV3).
 */
#ifndef BOOTWEB_ETH_VENDOR_UBOOT_H
#define BOOTWEB_ETH_VENDOR_UBOOT_H

#define BW_UB_LINK_BASE		0x82000000ULL
#define BW_GD_RELOCADDR		0x70u
#define BW_GD_RELOC_OFF		0x98u
#define BW_ETH_DEV_STATE	0x28u
#define BW_ETH_DEV_INIT		0x30u
#define BW_ETH_DEV_SEND		0x38u
#define BW_ETH_DEV_RECV		0x40u
#define BW_ETH_DEV_HALT		0x48u
#define BW_ETH_DEV_MAC		0x14u
#define BW_MAX_FRAME		1600u
#define BW_SCAN_START		0x9E000000ULL
#define BW_SCAN_END		0xA0000000ULL

struct bw_ub_eth_dev {
	char name[16];
	uint32_t reserved_10;
	uint8_t mac[6];
	uint8_t reserved_1a[0x28 - 0x1a];
	int32_t state;
	int32_t reserved_2c;
	int (*init)(void *dev, void *bd);
	int (*send)(void *dev, void *packet, int length);
	int (*recv)(void *dev);
	void (*halt)(void *dev);
};

static uintptr_t bw_ub_delta;
static uintptr_t bw_gd_ptr;
static struct bw_ub_eth_dev *bw_eth;
static uintptr_t bw_rx_hook_slot_addr;
static uint8_t bw_rx_bounce[BW_MAX_FRAME];
static uint32_t g_tx_inflight;
static int g_phy_state[4] = { -1, -1, -1, -1 };

extern unsigned char _uboot_ctx[];

/* Call an U-Boot resident function with x18 = gd (the U-Boot ABI requires
 * x18 to point at gd; our C code is built with -ffixed-x18 but the trampoline
 * makes this explicit).  Args: x7 = pointer to gd storage. */
__asm__(
".text\n"
".balign 4\n"
".global bw_ub_call\n"
".type bw_ub_call, %function\n"
"bw_ub_call:\n"
"    stp x29, x30, [sp, #-0x30]!\n"
"    mov x29, sp\n"
"    stp x19, x20, [sp, #0x10]\n"
"    stp x21, x22, [sp, #0x20]\n"
"    mov x19, x7\n"
"    mov x20, x0\n"
"    mov x0, x1\n"
"    mov x1, x2\n"
"    mov x2, x3\n"
"    mov x3, x4\n"
"    mov x4, x5\n"
"    mov x5, x6\n"
"    ldr x18, [x19]\n"
"    blr x20\n"
"    ldp x19, x20, [sp, #0x10]\n"
"    ldp x21, x22, [sp, #0x20]\n"
"    ldp x29, x30, [sp], #0x30\n"
"    ret\n"
".size bw_ub_call, . - bw_ub_call\n");
int bw_ub_call(uintptr_t fn, uintptr_t a0, uintptr_t a1, uintptr_t a2,
	       uintptr_t a3, uintptr_t a4, uintptr_t a5, uintptr_t *gd);

__asm__(
".text\n"
".balign 4\n"
".global bw_rx_hook_entry\n"
".type bw_rx_hook_entry, %function\n"
"bw_rx_hook_entry:\n"
"    stp x29, x30, [sp, #-0x20]!\n"
"    mov x29, sp\n"
"    str x18, [sp, #0x10]\n"
"    bl bw_rx_hook_c\n"
"    ldr x18, [sp, #0x10]\n"
"    ldp x29, x30, [sp], #0x20\n"
"    ret\n"
".size bw_rx_hook_entry, . - bw_rx_hook_entry\n");
void bw_rx_hook_entry(void *address, int length);
void bw_rx_hook_c(void *address, int length);

void bw_rx_hook_c(void *address, int length)
{
	if (length < 14 || (unsigned)length > BW_MAX_FRAME)
		return;
	bw_memcpy(bw_rx_bounce, address, (size_t)length);
	process_eth_frame(-1, bw_rx_bounce, (uint32_t)length);
}

static int bw_ptr_in_uboot(uintptr_t p)
{
	uintptr_t start = 0x82000000ULL + bw_ub_delta;
	return p >= start && p < start + 0x400000u;
}

static int bw_vendor_uboot_init(void)
{
	uintptr_t gd, off, addr;
	uint32_t magic;
	/* start.S saved the original U-Boot x18 at _uboot_ctx + 96 */
	gd = *(uintptr_t *)(_uboot_ctx + 96);
	if (gd < 0x9e000000ULL || gd >= 0xa0000000ULL)
		return -1;
	off = *(volatile uintptr_t *)(gd + BW_GD_RELOC_OFF);
	addr = *(volatile uintptr_t *)(gd + BW_GD_RELOCADDR);
	if (off == 0 || (off & 0xfffU))
		return -1;
	if (addr != BW_UB_LINK_BASE + off) {
	}
	if (addr < 0x9d000000ULL || addr >= 0xa0000000ULL)
		return -1;
	magic = *(volatile uint32_t *)(uintptr_t)addr;
	if (magic == 0 || magic == 0xffffffffU)
		return -1;
	bw_ub_delta = (uintptr_t)off;
	bw_gd_ptr = gd;
	return 0;
}

static int bw_vendor_find_eth(void)
{
	uintptr_t p;
	struct bw_ub_eth_dev *dev = NULL;
	for (p = BW_SCAN_START; p + 0x60u < BW_SCAN_END; p += 8) {
		struct bw_ub_eth_dev *d = (struct bw_ub_eth_dev *)p;
		if (d->name[0] != 'e' || d->name[1] != 't' || d->name[2] != 'h' ||
		    d->name[3] != '0' || d->name[4] != 0)
			continue;
		if (!bw_ptr_in_uboot((uintptr_t)d->init) ||
		    !bw_ptr_in_uboot((uintptr_t)d->send) ||
		    !bw_ptr_in_uboot((uintptr_t)d->recv) ||
		    !bw_ptr_in_uboot((uintptr_t)d->halt))
			continue;
		dev = d;
		break;
	}
	if (!dev) {
		return -1;
	}
	bw_eth = dev;
	return 0;
}

/* Structural scan for the RX callback hook slot inside U-Boot's recv(). */
static uintptr_t bw_vendor_find_hook(void)
{
	const uint32_t *p = (const uint32_t *)(uintptr_t)bw_eth->recv;
	uintptr_t base = (uintptr_t)bw_eth->recv;
	int i, j, k;
	for (i = 0; i + 20 < (int)(0x8000u / 4u); i++) {
		uint32_t ins = p[i];
		unsigned rn, rt;
		int blr = 0;
		if ((ins & 0xFFC00000u) != 0xF9400000u)
			continue;
		rn = (ins >> 5) & 0x1Fu;
		rt = ins & 0x1Fu;
		if ((p[i + 1] & 0xFF000000u) != 0xB5000000u)
			continue;
		if ((p[i + 1] & 0x1Fu) != rt)
			continue;
		for (k = 2; k <= 16; k++)
			if ((p[i + k] & 0xFFFFFC1Fu) == 0xD63F0000u &&
			    ((p[i + k] >> 5) & 0x1Fu) == rt) {
				blr = 1;
				break;
			}
		if (!blr)
			continue;
		for (j = 1; j <= 8 && i - j >= 0; j++) {
			uint32_t a = p[i - j];
			int64_t imm, off;
			uintptr_t apc, page;
			if ((a & 0x9F000000u) != 0x90000000u)
				continue;
			if ((a & 0x1Fu) != rn)
				continue;
			imm = ((int64_t)((a >> 5) & 0x7FFFFu) << 2) |
			      ((a >> 29) & 3u);
			if (imm & (1 << 20))
				imm -= (1 << 21);
			off = imm << 12;
			apc = base + (uintptr_t)(i - j) * 4u;
			page = (apc & ~0xFFFull) + (uintptr_t)off;
			return page + (uintptr_t)(((ins >> 10) & 0xFFFu) * 8u);
		}
	}
	return 0;
}

static int bw_vendor_start(void)
{
	void *bd;
	int rc;
	if (!bw_eth)
		return -1;
	if (bw_eth->state == 2)
		return 0;
	bd = *(void **)(uintptr_t)bw_gd_ptr;
	rc = bw_ub_call((uintptr_t)bw_eth->init, (uintptr_t)bw_eth,
			(uintptr_t)bd, 0, 0, 0, 0, &bw_gd_ptr);
	if (rc < 0)
		return -1;
	bw_eth->state = 2;
	return 0;
}

static void zx_eth_hw_init(const uint8_t mac[6])
{
	(void)mac;
	if (bw_vendor_uboot_init() != 0) {
		return;
	}
	if (bw_vendor_find_eth() != 0)
		return;
	bw_memcpy(g_mac, bw_eth->mac, 6);
	if (bw_vendor_start() != 0)
		return;
	bw_rx_hook_slot_addr = bw_vendor_find_hook();
	if (bw_rx_hook_slot_addr)
		bprintf("[BootWeb] vendor eth attached (reloc=%x)\n", (unsigned)bw_ub_delta);
	else
		bprintf("[BootWeb] vendor eth: RX hook slot not found\n");
}

static void phy_poll_once(void)
{
}

static void tx_reclaim(void)
{
}

static void eth_poll_rx(void)
{
	uintptr_t *hook;
	uintptr_t saved;
	if (!bw_eth || !bw_rx_hook_slot_addr)
		return;
	hook = (uintptr_t *)bw_rx_hook_slot_addr;
	saved = *hook;
	if (saved != 0)
		return;
	*hook = (uintptr_t)bw_rx_hook_entry;
	(void)bw_ub_call((uintptr_t)bw_eth->recv, (uintptr_t)bw_eth,
			 0, 0, 0, 0, 0, &bw_gd_ptr);
	*hook = saved;
}

static void eth_tx_port(int port, const uint8_t *frame, uint32_t len)
{
	int rc;
	(void)port;
	if (!bw_eth || len < 14 || len > BW_MAX_FRAME)
		return;
	rc = bw_ub_call((uintptr_t)bw_eth->send, (uintptr_t)bw_eth,
			(uintptr_t)frame, (uintptr_t)len, 0, 0, 0, &bw_gd_ptr);
	if (rc >= 0)
		g_tx_inflight++;
}

static void eth_tx_send(int port, const uint8_t *frame, uint32_t len)
{
	eth_tx_port(port, frame, len);
}

#endif /* BOOTWEB_ETH_VENDOR_UBOOT_H */
