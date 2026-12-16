# ZTE-BootWeb — F7615MV3 (ZX279133, vid=29) 适配说明

本文说明本 fork 新增的 **ZTE ZXHN F7615MV3**（中国移动 Wi-Fi 6 光猫，
HW V3.0，`vid=29`）板级配置（`BOARD=f7615mv3`）。裸机恢复台本身与
F7615MV30 共用同一套代码，通过编译期板级头文件切换分区布局、
按钮 GPIO、写保护白名单与 U-Boot bootcmd。

## 1. 已实机核验的板级事实

来自 F7615MV3 真机导出（原厂 `/sys/firmware/fdt`、OEM `bspdriver.ko`
运行期 GPIO 表、`/proc/mtd`、U-Boot env、MTD 全量备份）：

- SoC：ZX279133（双核 Cortex-A53），512 MiB DDR，cmdline `vid=29`
- 闪存：256 MiB SPI-NAND（skyhigh HYF2GQ4UTACAE，2 KiB page / 128 B OOB /
  128 KiB eraseblock，共 2048 blocks）
- U-Boot：`V2.0.0P1N19 20231229110636`，环境变量区在 **u-boot 分区
  `0x280000`（block 20）+ 冗余 block 21**；u-boot 分区块 16..19 当时为全 `0xFF`
- 按键（OEM `bspdriver.ko` GPIO 命令表实锤，低有效）：
  - **Reset / KEY_RESTORE** = `gpio0.0`（全局 0，pad p0-14）
  - **WPS / WLAN_SW** = `gpio1.14`（全局 30，pad p2-1）
- 前面板 12 个 LED（OEM 名称与实际丝印一一对应）：
  `LED_POWER=gpio0.1`、`LED_WLAN=gpio0.2`、`LED_PHONE1=gpio0.4`、
  `LED_LOS=gpio0.5`、`LED_USB=gpio0.6`、`LED_USB2=gpio0.13`、
  `LED_PON=gpio1.7`、`LED_WPS_G=gpio1.13`、`LED_2.5GPHY=gpio4.2`、
  `LED_LAN2..4=gpio4.3..4.5`（全部低有效）
- 2.5G PHY：RTL8226B @ MDIO0 PHY1，**复位脚 `PHY_RST = gpio1.0`**
  （低有效；`gpio0.8` 是 `WIFI_1V` 电源使能，不是 PHY 复位）
- PCIe：pcie0（`15200000`）target-speed=2（Gen2 5 GT/s），
  pcie1（`15202000`）target-speed=1（Gen1 2.5 GT/s）

> 按钮进入恢复台时裸机程序会先把两个按钮 pad 强制 mux 到 GPIO
> （`pinctrl@10e20000`: reg0 bits[30:29]=1, reg8 bits[3:2]=3；
> 值与原厂寄存器 `0x2e06b6db` / `0x00fc17ef` 一致），不依赖 U-Boot
> 遗留的 pinmux 状态。

## 2. 闪存布局与写保护（128 KiB / block）

采用 ZWRT `zte_f7615mv3` 规划的 9 分区布局：

```
blk   0..15   U-Boot 代码                    只读（RSA 校验链，绝不写）
blk  16..18   bootweb.uImage                 可写 0x200000..0x260000（384 KiB）
blk  19       zxbw_state                     可写 0x260000
blk  20..21   U-Boot env（+冗余）             可写 0x280000
blk  22       空闲 / state 备用               可写
blk  23       空闲，保留保护
blk  24..39   others (2 MiB)                 只读
blk  40..55   parameter tags (2 MiB)         只读（Wi-Fi 校准 / MAC / SN）
blk  56..71   wlan (2 MiB)                   只读（MT7916 caldata）
blk  72..135  usercfg (8 MiB)                只读
blk 136..183  middle (6 MiB)                 只读
blk 184..311  kernel 16 MiB @0x1700000       可写（裸 FIT）
blk 312..2039 ubi 216 MiB @0x2700000         可写（rootfs + rootfs_data）
blk 2040..2047 bbt_reserved 1 MiB @0xff00000 只读（SPI-NAND 尾部 BBT 保护）
```

写保护白名单在 `bootweb/hw.c:is_writable_block()`：只有环境变量块、
BootWeb 区/state、kernel、ubi 可写；其余原厂分区与尾部 1 MiB BBT 永远拒绝写入。

恢复台分区备份列表（`hw.c:get_mtd_table()`）共 9 项：
u-boot / others / parameter-tags / wlan / usercfg / middle / kernel / ubi /
bbt_reserved。刷机前请先下载原厂分区备份（尤其是 24..183 的 OEM 校准与配置区）。

## 3. 编译

```bash
# 有 aarch64 交叉工具链时
make -C bootweb clean all BOARD=f7615mv3 CROSS_COMPILE=aarch64-linux-gnu-
# 产物：bootweb/bootweb.uImage（uImage 名 "F7615MV3 BootWeb"，load/entry 0x8f000000）

# 没有 cross gcc（本机实测可用 clang + lld + llvm-objcopy）
make -C bootweb clean all BOARD=f7615mv3 \
    CC="clang --target=aarch64-none-elf" OBJCOPY=llvm-objcopy

# bench 调试档（192.168.0.250，无 DHCP；不要对外发布）
make -C bootweb clean all BOARD=f7615mv3 BENCH=1 CROSS_COMPILE=aarch64-linux-gnu-
```

通用版恢复台：`http://192.168.1.1/` + DHCP（下发 `192.168.1.100`），
网线插 **lan2 / lan3 / lan4（1GbE）**；2.5G lan1 由 U-Boot `ping`
触发 outerphy 初始化，裸机驱动够不到它。

## 4. BootWeb 启动链 bootcmd

由 `tools/make_bootweb_env.py` / `tools/install_f7615mv3.py` 生成：

```
ping 192.168.1.1;
nand read 0x8f000000 0x200000 0x40000; bootm 0x8f000000;
nand read 0x88000000 0x1700000 0x1000000; bootm 0x88000000#config-1
```

- 只替换 `bootcmd` / `bootdelay` / `.flags=bootcmd:sr`，保留原机 env 的全部变量；
- 使用数值偏移 `nand read` 而不是 `mtd read kernel`，因为原厂 U-Boot
  env 的 `mtdparts` 里只有 `kernel1`/`kernel2`，没有 `kernel`；
- `.flags` 必须排在 `bootcmd` 之后（U-Boot env_import 的要求）；
- 首次安装后若需要正常冷启动，请先把备份的 3 MiB u-boot 分区（含 env）
  恢复（或把 bootcmd 改回 `zxboot` 并清 `.flags`）。

### 4.1 网络驱动：复用 U-Boot 常驻 eth0（vendor attach）

ZX279133 的 NPPT/IDM/PPU 网络硬件由常驻 U-Boot 的原厂驱动完整初始化，裸机
BootWeb 不重复实现这套复杂 PPU 微码/转发表，而是在启动时：

1. 从入口保存的 `x18`（`_uboot_ctx+96`）取得 U-Boot `gd`，校验 `gd->relocaddr`
   （本机实测 relocation offset `0x1d6a6000`，U-Boot 运行在 `0x9f6a6000`）；
2. 在 DRAM 中按 `name == "eth0"` 及四个回调指针范围扫描到 legacy `eth_device`；
3. 通过保存/恢复 `x18` 的 trampoline 调用 `eth0->init` / `eth0->send` / `eth0->recv`；
4. 结构化扫描 `recv()` 内的 RX 回调槽，临时挂钩接收帧并交给 BootWeb 自己的
   ARP/ICMP/DHCP/TCP/HTTP 栈处理，处理完立即恢复原槽值。

该方式来自 `traceless/zte133-flash` / `sy1989/sg350h-bootweb` 的 ZX279133
实机方案，避免在裸机里重写 ZX279133 NPPT/IDM/PPU 驱动。重启使用
PSCI `SYSTEM_RESET`（SMC `0x84000009`）。

## 5. 安装

### 5.1 在已有 ZWRT/OpenWrt（SSH）上安装

前置：设备可 SSH 登录、`u-boot` 分区在固件 DTS 中可写（去掉 `read-only`）、
有 `flash_erase` / `nandwrite`。

```bash
# 先干跑：校验 /proc/mtd、备份整个 u-boot 分区、生成 env/state 到 backups/
python3 tools/install_f7615mv3.py \
    --host 192.168.1.1 \
    --image dist/bootweb-f7615mv3.uImage

# 确认无误后写入
python3 tools/install_f7615mv3.py \
    --host 192.168.1.1 \
    --image dist/bootweb-f7615mv3.uImage --apply

# 回滚（写回安装器生成的 backups/mtd0_u-boot_<时间>.bin）
python3 tools/install_f7615mv3.py --host 192.168.1.1 \
    --restore backups/mtd0_u-boot_<时间>.bin --apply
```

安装器会校验 9 分区布局与 uImage 名、备份 mtd0、生成 env/state、
擦除 blocks 16..20、写入 bootweb/state/env 并回读校验，同时安装
`/usr/sbin/zte-boot` 与 `/usr/share/bootweb/state-*.bin`。

### 5.2 原厂固件（telnet root）手工安装路径

原厂 F7615MV3 有 telnet root（默认 `root/Zte521`），含 `/sbin/mtd_debug`、
`tftp`、`/upgtempfile`（100 MiB tmpfs），但没有 `flash_erase`/`nandwrite`。
以下是实机可行的手工流程（**有风险，先准备好 u-boot 分区备份与 TTL 串口**）：

```bash
# 1) 本地生成该机专属 env + state（用你自己设备的 mtd1/u-boot 分区备份）
python3 tools/make_bootweb_env.py --board f7615mv3 \
    --mtd0 mtd1_u-boot.bin --out-dir staged/

# 2) 在电脑起 TFTP 服务（支持读写；若用高端口，设备端 tftp 末尾加端口号）
#    把以下文件放到 TFTP 根目录：
#      bootweb-f7615mv3.uImage  bw-env.bin
#      bw-state-owrt.bin        bw-state-bootweb.bin

# 3) 设备 telnet 内执行（<host> 为电脑 IP，<port> 缺省为 69）：
cd /upgtempfile
tftp -g -r bootweb-f7615mv3.uImage -l bootweb.uImage <host> <port>
tftp -g -r bw-env.bin             -l env.bin        <host> <port>
tftp -g -r bw-state-bootweb.bin   -l state-web.bin  <host> <port>
tftp -g -r bw-state-owrt.bin      -l state-owrt.bin <host> <port>

# 4) 备份当前 mtd1（u-boot 分区，3 MiB）并推回电脑保存
mtd_debug read /dev/mtd1 0 0x300000 /upgtempfile/uboot.bak
tftp -p -l /upgtempfile/uboot.bak -r mtd1_u-boot.bin <host> <port>

# 5) 写入 BootWeb / state / env（偏移与 MV30 相同）
mtd_debug erase /dev/mtd1 0x200000 0xa0000
mtd_debug write /dev/mtd1 0x200000 <aligned_size> /upgtempfile/bootweb.uImage
mtd_debug write /dev/mtd1 0x260000 2048         /upgtempfile/state-web.bin
mtd_debug write /dev/mtd1 0x280000 131072       /upgtempfile/env.bin
sync
reboot
```

> `mtd_debug write` 的 `<aligned_size>` 建议把 uImage 尾部用 `0xFF`
> 补齐到 2048（或 0x20000）字节边界；`mtd_debug erase` 的 `0xa0000`
> 为 5 个 128 KiB 擦除块（blocks 16..20）。若设备校验写保护或开
> Secure Boot，请先用 TTL 确认 U-Boot 可进入再操作。

## 6. 进入恢复台与使用

| 动作 | 方法 |
|---|---|
| 开机 3 秒内按住 Reset（孔内）或 WPS | 进入恢复台；松开则正常 bootcmd |
| 一次性进入 | state mode=2（安装后首次启动默认进入一次，进去后自动复位为 owrt） |
| 刷 OpenWrt | 上传 `*-squashfs-sysupgrade.bin`（ustar 内含 `<board>/kernel` FIT + `<board>/root` squashfs）；写入 raw kernel 分区并合成 UBI 写 ubi 分区 |
| 分区备份 | 页面「全部分区备份下载」mtd0..mtd8（9 项） |
| 更新 BootWeb | 上传新的 `F7615MV3 BootWeb` uImage（会自动校验 CRC/名/load 地址） |
| 立即重启 | 页面按钮（state 复位为 owrt 后重启） |
| 返回 OpenWrt | 恢复台里重启，或 `zte-boot owrt && reboot` |

## 7. 已知限制/待办

1. **已实机完成 Stage-2 刷机**：BootWeb 成功写入 16 MiB kernel FIT（7.3.9）
   与 216 MiB UBI（rootfs + rootfs_data），重启进入 ZWRT 7.3.9；2.5G
   RTL8221B、3×1GbE、MT7916 双频 Wi-Fi 与 PON 均正常识别。
2. 网口借用 U-Boot `eth0` 驱动（vendor attach），支持其可用的 1GbE
   lan2..lan4；2.5G lan1 仍依赖 U-Boot bootcmd 的 `ping` 触发 outerphy 初始化。
3. 前面板 LED 在本裸机程序中不点亮（`BW_NO_LEDS=1`），只做按键检测与串口日志。
4. 刷机前请务必保持完整 MTD 备份（本机备份已存于
   `../f7615mv30-mtd-backup-20261216/`），恢复 mtd1 可回到原厂启动。
