/* Minimal freestanding aarch64 Linux helper: MTD erase/write for stock ZTE ONU.
 * Usage:
 *   mtdtool info  <dev>
 *   mtdtool erase <dev> <offset_hex> <len_hex>
 *   mtdtool write <dev> <offset_hex> <file>
 * Data written via write must be sized in writesize multiples (our padded files are 128 KiB).
 */
typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long u64;
typedef long s64;

#define AT_FDCWD (-100)
#define O_RDONLY 0
#define O_RDWR 2
#define SEEK_SET 0

static s64 sc6(s64 n, s64 a, s64 b, s64 c, s64 d, s64 e, s64 f)
{
	register s64 x0 __asm__("x0") = a;
	register s64 x1 __asm__("x1") = b;
	register s64 x2 __asm__("x2") = c;
	register s64 x3 __asm__("x3") = d;
	register s64 x4 __asm__("x4") = e;
	register s64 x5 __asm__("x5") = f;
	register s64 x8 __asm__("x8") = n;
	__asm__ volatile("svc #0"
		: "+r"(x0)
		: "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
		: "memory");
	return x0;
}

static s64 sys_openat(const char *p, s64 flags) { return sc6(56, AT_FDCWD, (s64)p, flags, 0, 0, 0); }
static s64 sys_close(s64 fd) { return sc6(57, fd, 0, 0, 0, 0, 0); }
static s64 sys_lseek(s64 fd, s64 off) { return sc6(62, fd, off, SEEK_SET, 0, 0, 0); }
static s64 sys_read(s64 fd, void *buf, s64 n) { return sc6(63, fd, (s64)buf, n, 0, 0, 0); }
static s64 sys_write(s64 fd, const void *buf, s64 n) { return sc6(64, fd, (s64)buf, n, 0, 0, 0); }
static s64 sys_ioctl(s64 fd, s64 req, void *arg) { return sc6(29, fd, req, (s64)arg, 0, 0, 0); }
static s64 sys_fsync(s64 fd) { return sc6(82, fd, 0, 0, 0, 0, 0); }

static u64 slen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }
static void puts_raw(const char *s) { sys_write(1, s, slen(s)); }
static void put_hex(u64 v)
{
	static const char h[] = "0123456789abcdef";
	char b[19];
	int i;
	b[0] = '0'; b[1] = 'x';
	for (i = 0; i < 16; i++)
		b[2 + i] = h[(v >> (60 - 4 * i)) & 0xf];
	b[18] = 0;
	puts_raw(b);
}
static u64 parse_hex(const char *s)
{
	u64 v = 0;
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
		s += 2;
	while (*s) {
		char c = *s++;
		u64 d;
		if (c >= '0' && c <= '9') d = (u64)(c - '0');
		else if (c >= 'a' && c <= 'f') d = (u64)(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F') d = (u64)(c - 'A' + 10);
		else break;
		v = (v << 4) | d;
	}
	return v;
}

struct mtd_info_user {
	u8 type;
	u32 flags;
	u32 size;
	u32 erasesize;
	u32 writesize;
	u32 oobsize;
	u64 padding;
};
struct erase_info_user64 { u64 start; u64 length; };

#define MEMGETINFO  0x80204d01UL
#define MEMERASE64  0x40104d14UL

static u8 bounce[65536];

static int do_info(const char *dev)
{
	struct mtd_info_user mi;
	s64 fd, r;
	for (u64 i = 0; i < sizeof(mi); i++) ((u8 *)&mi)[i] = 0;
	fd = sys_openat(dev, O_RDONLY);
	if (fd < 0) { puts_raw("open failed\n"); return 1; }
	r = sys_ioctl(fd, MEMGETINFO, &mi);
	sys_close(fd);
	if (r < 0) { puts_raw("MEMGETINFO failed\n"); return 1; }
	puts_raw("size="); put_hex(mi.size);
	puts_raw(" erasesize="); put_hex(mi.erasesize);
	puts_raw(" writesize="); put_hex(mi.writesize);
	puts_raw(" flags="); put_hex(mi.flags); puts_raw("\n");
	return 0;
}

static int do_erase(const char *dev, u64 off, u64 len)
{
	struct erase_info_user64 ei;
	s64 fd, r;
	fd = sys_openat(dev, O_RDWR);
	if (fd < 0) { puts_raw("open failed\n"); return 1; }
	ei.start = off; ei.length = len;
	r = sys_ioctl(fd, MEMERASE64, &ei);
	sys_close(fd);
	if (r < 0) { puts_raw("MEMERASE64 failed\n"); return 1; }
	puts_raw("erase ok\n");
	return 0;
}

static int do_write(const char *dev, u64 off, const char *file)
{
	s64 dfd, sfd, r, done = 0, total = 0;
	dfd = sys_openat(dev, O_RDWR);
	if (dfd < 0) { puts_raw("open dev failed\n"); return 1; }
	sfd = sys_openat(file, O_RDONLY);
	if (sfd < 0) { puts_raw("open file failed\n"); sys_close(dfd); return 1; }
	if (sys_lseek(dfd, (s64)off) < 0) { puts_raw("lseek failed\n"); sys_close(sfd); sys_close(dfd); return 1; }
	for (;;) {
		s64 n = sys_read(sfd, bounce, sizeof(bounce));
		s64 p = 0;
		if (n < 0) { puts_raw("read file failed\n"); sys_close(sfd); sys_close(dfd); return 1; }
		if (n == 0) break;
		total += n;
		while (p < n) {
			r = sys_write(dfd, bounce + p, n - p);
			if (r <= 0) { puts_raw("mtd write failed at "); put_hex(off + (u64)done); puts_raw("\n"); sys_close(sfd); sys_close(dfd); return 1; }
			p += r; done += r;
		}
	}
	sys_fsync(dfd);
	sys_close(sfd);
	sys_close(dfd);
	puts_raw("write ok bytes="); put_hex((u64)done); puts_raw("\n");
	return 0;
}

void c_start(u64 *sp)
{
	u64 argc = sp[0];
	char **argv = (char **)&sp[1];
	if (argc < 3) { puts_raw("usage: mtdtool info|erase|write ...\n"); goto out; }
	if (argv[1][0] == 'i' && argc == 3) do_info(argv[2]);
	else if (argv[1][0] == 'e' && argc == 5) do_erase(argv[2], parse_hex(argv[3]), parse_hex(argv[4]));
	else if (argv[1][0] == 'w' && argc == 5) do_write(argv[2], parse_hex(argv[3]), argv[4]);
	else puts_raw("bad args\n");
out:
	sc6(93, 0, 0, 0, 0, 0, 0);
}

__attribute__((naked)) void _start(void)
{
	__asm__ volatile(
		"mov x0, sp\n"
		"bl c_start\n"
		"mov x0, #0\n"
		"mov x8, #93\n"
		"svc #0\n");
}
