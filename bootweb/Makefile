CROSS_COMPILE ?= aarch64-linux-gnu-
BOARD ?= f7610u

ifeq ($(BOARD),f7615mv30)
BOARD_CFLAGS := -DBOARD_F7615MV30
# BENCH=1 -> 192.168.0.250 / no DHCP (local dev bench only, never released).
# Default   -> 192.168.1.1   / DHCP on (generic, standalone use).
ifeq ($(BENCH),1)
BOARD_CFLAGS += -DBW_CONSOLE_BENCH
endif
UIMAGE_NAME  := F7615MV30 BootWeb
# zx_bootweb_ctl is hardcoded to the ZX279131 partition layout and needs a
# full cross libc; F7615MV30 uses tools/zte-boot instead, so don't build it.
ALL_TARGETS  := bootweb.uImage
else ifeq ($(BOARD),f7615mv3)
BOARD_CFLAGS := -DBOARD_F7615MV3
ifeq ($(BENCH),1)
BOARD_CFLAGS += -DBW_CONSOLE_BENCH
endif
UIMAGE_NAME  := F7615MV3 BootWeb
ALL_TARGETS  := bootweb.uImage
else
BOARD_CFLAGS :=
UIMAGE_NAME  := F7610U BootWeb
ALL_TARGETS  := bootweb.uImage ctl/zx_bootweb_ctl ctl/zx_bootweb_ctl_ponwrt
endif
ifeq ($(origin CC),default)
CC := $(CROSS_COMPILE)gcc
endif
OBJCOPY := $(CROSS_COMPILE)objcopy
LINUX_CC ?= $(CC)

CFLAGS := -Os -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie \
	-mstrict-align -mgeneral-regs-only -ffixed-x18 -Wall -Wextra -Werror \
	$(BOARD_CFLAGS)
# NOTE: do not pass -Wl,--no-warn-rwx-segments here.  That option needs
# binutils >= 2.39 while ubuntu-22.04 ships 2.38, and ld rejects unknown
# options outright.  The RWX notice is only a warning and -Werror applies
# to the compiler, not to ld.
LDFLAGS := -nostdlib -static -T bootweb.ld

SRCS_C := hw.c ubi_flash.c eth_httpd.c main.c
OBJS := start.o $(SRCS_C:.c=.o)

all: $(ALL_TARGETS)

%.o: %.c hw.h webui.h
	$(CC) $(CFLAGS) -c $< -o $@

start.o: start.S
	$(CC) $(CFLAGS) -c $< -o $@

bootweb.elf: $(OBJS) bootweb.ld
	$(CC) $(CFLAGS) $(OBJS) $(LDFLAGS) -o $@

bootweb.bin: bootweb.elf
	$(OBJCOPY) -O binary $< $@

bootweb.uImage: bootweb.bin mkimage_standalone.py
	python3 mkimage_standalone.py bootweb.bin $@ 0x8f000000 "$(UIMAGE_NAME)" 

ctl/zx_bootweb_ctl: ctl/zx_bootweb_ctl.c
	$(LINUX_CC) -Os -s -static -Wall -Wextra -Werror $< -o $@

ctl/zx_bootweb_ctl_ponwrt: ctl/zx_bootweb_ctl.c
	$(LINUX_CC) -DPONWRT_FIRMWARE -Os -s -static -Wall -Wextra -Werror $< -o $@

clean:
	rm -f *.o *.elf *.bin bootweb.uImage ctl/zx_bootweb_ctl ctl/zx_bootweb_ctl_ponwrt

.PHONY: all clean
