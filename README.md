# ZTE-BootWeb — ZX279131 原版 + ZX279133 F7615MV30 移植版

[简体中文](#简体中文) | [English](#english)

> 一个**免拆机、裸机运行**的网页恢复台（类 Breed / 网页不死 U-Boot）。
> 本仓库是 [czghzh/ZTE-BootWeb](https://github.com/czghzh/ZTE-BootWeb) 的 fork，
> 在其原有 ZX279131 目标之外，新增 **ZTE ZXHN F7615MV30（ZX279133）** 支持。
> 原版功能与代码完整保留，两个板型通过编译期的 `BOARD` 参数切换。

---

<a id="简体中文"></a>

## 这是什么

原项目给 **ZTE F7610U / F4610U / F7610M0**（主控 `ZX279131`）提供了一个约 50 KiB 的
裸机程序：不替换 `bootrom` 和原厂 U-Boot 主体，只把恢复台写进闪存空闲区，
再由 U-Boot `bootcmd` 拉起。它自带 PP/Switch/MDIO 网卡驱动与
ARP/ICMP/DHCP/TCP/HTTP 协议栈，插上网线就能用浏览器备份分区、刷固件、自升级。

**本 fork 新增的 F7615MV30 移植版**：把同一套裸机程序搬到 `ZX279133`，
适配 5 分区 OpenWrt 布局、新的 U-Boot env 偏移、raw kernel + rootfs-only UBI 刷机逻辑。
恢复台遵循上游惯例 **`192.168.1.1` + DHCP**（开箱即用，任何环境插网线自动获取 IP 即可）；
另提供一个 `BENCH=1` 编译档位（`192.168.0.250` / 无 DHCP），仅供本机开发台调试，不发布。

| 板型 | 主控 | 编译参数 | 恢复台 | 说明文档 |
| --- | --- | --- | --- | --- |
| F7610U / F4610U / F7610M0 | ZX279131 | `BOARD=f7610u`（默认） | `192.168.1.1`，带 DHCP | [docs/UPSTREAM-README.md](docs/UPSTREAM-README.md) |
| **F7615MV30** | **ZX279133** | **`BOARD=f7615mv30`** | **通用版 `192.168.1.1` + DHCP**（bench 版 `192.168.0.250` 无 DHCP，本机专用） | **[README-F7615MV30.md](README-F7615MV30.md)** |
| **F7615MV3** *(vid=29, OEM-preserving 9-partition layout)* | **ZX279133** | **`BOARD=f7615mv3`** | **通用版 `192.168.1.1` + DHCP**（bench 版 `192.168.0.250` 无 DHCP，本机专用） | **[README-F7615MV3.md](README-F7615MV3.md)** |

## ⚠️ 动手之前必读

- **这不是通用固件**，只适用于上表所列板型与对应的分区布局。刷错板型、刷错分区会变砖。
- 本程序**不替换** `bootrom` 与原厂 U-Boot 代码主体，保留原厂 RSA 校验链；
  但会修改 U-Boot **环境变量** `bootcmd`（引导级操作），务必先备份、保留 TTL 串口。
- 裸机驱动内置**物理块写保护白名单**：引导代码、`parameter tags`（Wi-Fi 校准 / MAC / SN）
  等只读区不会被擦写。两个板型的白名单不同，由 `BOARD` 决定。
- 首次操作请在恢复台里把**全部分区备份下载**到本地；安装器也会先整块备份 `u-boot` 分区。
- F7615MV30 的 `u-boot` 分区必须在固件 DTS 中**去掉 `read-only`**，否则
  `flash_erase` / `nandwrite` 会返回 EPERM。详见适配说明。
- 本项目按 **GPL-2.0** 开源，刷机风险自负。

## F7615MV30 快速开始

```bash
# 1) 编译（Ubuntu / Debian；也可用仓库自带 GitHub Actions）
sudo apt install -y build-essential gcc-aarch64-linux-gnu python3
make -C bootweb clean all BOARD=f7615mv30 CROSS_COMPILE=aarch64-linux-gnu-
#   产物：bootweb/bootweb.uImage（通用版，192.168.1.1 + DHCP）
#   本机 bench 调试改用：make ... BOARD=f7615mv30 BENCH=1（192.168.0.250 / 无 DHCP）
#   Legacy uImage，load/entry 0x8f000000
#   F7615MV3：make ... BOARD=f7615mv3（布局/按键/复位脚见 README-F7615MV3.md）

# 2) 先干跑：只备份、只生成文件，不写设备
python3 tools/install_f7615mv30.py --image bootweb/bootweb.uImage
#   F7615MV3：python3 tools/install_f7615mv3.py --image dist/bootweb-f7615mv3.uImage

# 3) 确认无误后再真正安装（会写 mtd0 空闲块并改 bootcmd）
python3 tools/install_f7615mv30.py --image bootweb/bootweb.uImage --apply
#   F7615MV3：python3 tools/install_f7615mv3.py --image dist/bootweb-f7615mv3.uImage --apply

# 4) 系统内随时进出恢复台
ssh root@<device> 'zte-boot bootweb && reboot'   # 进恢复台
ssh root@<device> 'zte-boot owrt && reboot'      # 回 OpenWrt
```

恢复台：通用版 `http://192.168.1.1/`（电脑设 DHCP 自动获取，会得到 `192.168.1.100`；
带 DHCP）或 bench 版 `http://192.168.0.250/`（本机调试，无 DHCP）。
网线请插 **lan2 / lan3 / lan4（1GbE）**。

> 2.5G `lan1` 由原厂 U-Boot 的私有 `outerphy` 通道初始化，裸机驱动够不到它；
> 因此 `bootcmd` 里的 `ping` 前置不能删。它只是触发 U-Boot 网卡初始化，
> **目标主机不需要真实存在**，换网段、交给别人用都不受影响。
> 详见 [README-F7615MV30.md「关于 bootcmd 里的 ping」](README-F7615MV30.md)。

完整移植说明（MMIO 对照、分区与写保护、state 布局、现场实测发现、
建议操作顺序、回滚方式、已知限制）见 **[README-F7615MV30.md](README-F7615MV30.md)**。

## 原 ZX279131 板型

用法、界面预览、Windows 一键刷机工具、Telnet 安装脚本、技术原理与
写保护范围，全部保留在 **[docs/UPSTREAM-README.md](docs/UPSTREAM-README.md)**。

## 目录结构

```text
├── Makefile / bootweb/Makefile          # BOARD=f7610u | f7615mv30 | f7615mv3
├── bootweb/
│   ├── start.S / bootweb.ld             # AArch64 裸机入口，链接于 0x8f000000
│   ├── hw.h / hw.c                     # SPIFC NAND、UART、GPIO、CRC/SHA1、写保护白名单
│   │   ├── board_f7615mv30.h           # F7615MV30 板级常量（分区/IP/state）
│   │   └── board_f7615mv3.h            # F7615MV3 板级常量（OEM-preserving 分区/按键/LED）
│   ├── eth_httpd.c / webui.h           # 裸机网卡 + ARP/ICMP/DHCP/TCP/HTTP + 单页 WebUI
│   ├── ubi_flash.c                     # UBI 扫描/合成/刷机；F7615MV30 走 raw kernel + UBI 分支
│   ├── main.c                          # 启动门控、返回后继续原 bootcmd 链
│   └── mkimage_standalone.py           # 生成 Legacy uImage（双 CRC）
├── tools/
│   ├── install_f7615mv30.py            # F7615MV30 SSH 安装器（dry-run / --apply / --restore）
│   ├── install_f7615mv3.py             # F7615MV3 SSH 安装器（9 分区布局校验 / dry-run / --apply / --restore）
│   ├── make_bootweb_env.py             # 从本机 u-boot/mtd1 备份生成 env + state
│   ├── make_bootfix_env.py             # 生成只修 bootcmd 的 env（--board f7615mv30|f7615mv3）
│   └── zte-boot                        # 设备端进出恢复台命令
├── docs/UPSTREAM-README.md             # 原版 ZX279131 完整说明
├── README-F7615MV30.md                 # F7615MV30 移植说明
├── README-F7615MV3.md                  # F7615MV3 移植说明（OEM FDT/GPIO 表实测）
└── .github/workflows/build-bootweb.yml # 云端编译 + uImage 校验 + artifact
```

## 从源码编译与 CI

```bash
make -C bootweb clean all BOARD=f7615mv30 CROSS_COMPILE=aarch64-linux-gnu-
# 原板型：make dist
```

`.github/workflows/build-bootweb.yml` 在 `push` 时自动用 `gcc-aarch64-linux-gnu` 编译，
并校验 `bootweb.uImage` 的 magic、load/entry、`IH_OS_U_BOOT` / `IH_ARCH_ARM64` /
`IH_TYPE_STANDALONE`、镜像名与头/数据 CRC32，然后上传 artifact。
`BOARD=f7615mv30` 下 `all` 只构建 `bootweb.uImage`——原版 `ctl/zx_bootweb_ctl`
的分区布局是硬编码 ZX279131 的，本板改用 `tools/zte-boot`。

## 致谢与许可

- 上游项目：[czghzh/ZTE-BootWeb](https://github.com/czghzh/ZTE-BootWeb)（GPL-2.0），
  原始裸机恢复台、WebUI、Windows 刷机工具均出自该仓库。
- F7615MV30 移植与相关文档：[rodso](https://github.com/rodso)。
- 配套固件 / 源码：[rodso/f7615mv30-openwrt](https://github.com/rodso/f7615mv30-openwrt)、
  [rodso/ZWRT](https://github.com/rodso/ZWRT)。

本项目基于 **GNU GPL v2.0** 发布，详见 [LICENSE](LICENSE)。
刷机有风险，操作前请备份并确认板型、分区布局与 U-Boot 版本。

---

<a id="english"></a>

## English (brief)

This is a fork of [czghzh/ZTE-BootWeb](https://github.com/czghzh/ZTE-BootWeb),
a bare-metal AArch64 web recovery console (Breed-style "immortal U-Boot") for
ZTE ONT/routers. It does **not** replace the bootrom or the vendor U-Boot body;
it writes a ~50 KiB standalone `uImage` into a free flash area and hooks
`bootcmd`, with a physical-block write-protection whitelist for calibration and
boot partitions.

The original targets (ZX279131: F7610U / F4610U / F7610M0, console at
`192.168.1.1` with DHCP) are preserved. This fork adds a **ZX279133
F7615MV30** board profile (`BOARD=f7615mv30`) and a **ZX279133 F7615MV3**
profile (`BOARD=f7615mv3`, OEM-preserving 9-partition layout with keys/LEDs
and 2.5G PHY reset verified from the live OEM FDT/GPIO table): U-Boot env at
`0x280000`, raw `kernel` partition + rootfs-only UBI flashing.
The console follows the upstream convention: **`192.168.1.1` + DHCP** in the
default (released) build, so anyone can plug in a PC on DHCP and open
`http://192.168.1.1/`. A separate `BENCH=1` build uses `192.168.0.250` with
DHCP off for the local developer bench only (never released).

```bash
sudo apt install -y build-essential gcc-aarch64-linux-gnu python3
make -C bootweb clean all BOARD=f7615mv30 CROSS_COMPILE=aarch64-linux-gnu-
python3 tools/install_f7615mv30.py --image bootweb/bootweb.uImage          # dry run
python3 tools/install_f7615mv30.py --image bootweb/bootweb.uImage --apply  # install
```

Full porting notes: [README-F7615MV30.md](README-F7615MV30.md).
Original board guide: [docs/UPSTREAM-README.md](docs/UPSTREAM-README.md).

**Note on `ping` in bootcmd**: the 2.5G RTL8226 PHY is only reachable through
the vendor U-Boot's private `outerphy` path. A `ping` at boot is used purely to
trigger that vendor `eth bring-up` (SerDes / outerphy init); the target host
does **not** need to exist, and `;` (not `&&`) must be kept so a failed ping
never aborts boot. Removing it breaks 2.5G after a cold boot.

Licensed under **GPL-2.0**. Flashing is at your own risk — back up all
partitions and keep a TTL serial console attached.
