# ZTE-BootWeb — F7615MV3 网页恢复台

这是一个给 **中兴 ZXHN F7615MV3** 光猫用的网页版恢复台（类似 Breed / 网页不死 U-Boot），当前基本可用，仍处于测试阶段。  
它不改原厂 U-Boot 本体，只在闪存空闲位置放一个小程序，开机时由 U-Boot 拉起来；之后用浏览器就能备份分区、刷固件、重启和更新恢复台自己。

> **只支持 ZTE ZXHN F7615MV3**（ZX279133，`vid=29`，256 MiB 闪存，ZWRT 的 9 分区布局）。  
> 不要刷到 F7615MV30、F7005MV3 或其他型号上。

## 项目来源

本仓库是 [rodso/zte-bootweb-f7615mv30](https://github.com/rodso/zte-bootweb-f7615mv30) 的 fork，主要工作是加上 **F7615MV3** 的板级适配和分区布局支持。

- `rodso/zte-bootweb-f7615mv30` 本身基于 [czghzh/ZTE-BootWeb](https://github.com/czghzh/ZTE-BootWeb)
- F7615MV3 的网口部分复用 U-Boot 里已有的 `eth0` 驱动，这个思路参考了 [traceless/zte133-flash](https://github.com/traceless/zte133-flash)

目前的 F7615MV3 版本已经实机验证过：网页能打开、能上传 `sysupgrade.bin` 并写入 kernel/UBI 分区，刷完后能正常进入 ZWRT 7.3.9；网页里的状态显示和“立即重启”按钮也都正常。

## 自己编译

需要：`make`、`python3`，以及下面任意一种 AArch64 编译工具：

- `gcc-aarch64-linux-gnu`（推荐）
- 或者 `clang` + `llvm-objcopy`

```bash
git clone https://github.com/zt406600/zte-bootweb-f7615mv3.git
cd zte-bootweb-f7615mv3
git checkout f7615mv3

# Ubuntu / Debian 安装依赖（已有工具链可跳过）
sudo apt install -y build-essential gcc-aarch64-linux-gnu python3

# 方式一：用交叉 gcc 编译
make -C bootweb clean all BOARD=f7615mv3 CROSS_COMPILE=aarch64-linux-gnu-

# 方式二：没有交叉 gcc 时用 clang 编译（本机实测可用）
make -C bootweb clean all BOARD=f7615mv3 \
    CC="clang --target=aarch64-none-elf" OBJCOPY=llvm-objcopy

# 编译产物（约 42 KB）
cp bootweb/bootweb.uImage dist/bootweb-f7615mv3.uImage
```

编译成功后用的是 `dist/bootweb-f7615mv3.uImage`。详细的板级/分区说明在 [README-F7615MV3.md](README-F7615MV3.md)。

## 刷入 BootWeb

### 方法一：设备已经是 ZWRT / OpenWrt（推荐）

要求：电脑能 SSH 登录设备（默认 `root@192.168.1.1`，无密码），设备上有 `flash_erase` 和 `nandwrite`。

```bash
# 1) 先试运行：只检查布局、备份 u-boot 分区、生成文件，不写 flash
python3 tools/install_f7615mv3.py \
    --host 192.168.1.1 \
    --image dist/bootweb-f7615mv3.uImage

# 2) 确认输出没问题后真正写入
python3 tools/install_f7615mv3.py \
    --host 192.168.1.1 \
    --image dist/bootweb-f7615mv3.uImage --apply

# 需要装完马上重启就加 --reboot
```

安装器会先把设备的整个 `u-boot` 分区备份到 `backups/`，然后只改 u-boot 分区末尾的空闲块；U-Boot 代码、`others`、`parameter tags`、`wlan`、`usercfg`、`middle` 和尾部 `bbt_reserved` 都不会动。

第一次安装完成后重启会自动进入一次恢复台；进去之后恢复正常启动模式，以后开机不按键就会直接进系统。

### 方法二：原厂系统 telnet 刷入（不用 TTL，最常用）

适用：光猫还是原厂系统，已经开了 telnet（F7615MV3 原厂默认 `root` / `Zte521`）。全程不需要拆机接串口。

1）先在设备上备份 3 MiB 的 u-boot 分区，并传回电脑。telnet 进设备执行：

```bash
cd /upgtempfile
mtd_debug read /dev/mtd1 0 0x300000 /upgtempfile/mtd1_u-boot.bin
tftp -p -l /upgtempfile/mtd1_u-boot.bin -r mtd1_u-boot.bin <电脑IP> <TFTP端口>
```

> TFTP 用默认 69 端口时，`<TFTP端口>` 可以省略；用高端口就在 IP 后面加端口号。  
> 备出来的 `mtd1_u-boot.bin` 一定要保存好，既是本机专属 env 的来源，也是回滚备份。

2）在电脑上生成你这台设备专用的 env/state（可选步骤）。  
BootWeb 镜像**直接用 Release 附件里的 `bootweb-f7615mv3.bin` 就行，它已经补齐到 128 KiB**，不用再填充。

```bash
# 进入仓库目录
python3 tools/make_bootweb_env.py --board f7615mv3 \
    --mtd0 mtd1_u-boot.bin --out-dir staged

# 只有自己从源码编译 BootWeb 时，才需要自己补一次 0xFF：
# python3 -c "u=open('bootweb/bootweb.uImage','rb').read(); open('staged/bootweb.bin','wb').write(u+b'\xff'*(131072-len(u)))"
```

3）把下面 4 个文件放进电脑的 TFTP 目录：

- `mtdtool`（Release 里的，或仓库里的 `tools/mtdtool`）
- `bootweb.bin`：直接用 Release 里的 `bootweb-f7615mv3.bin`（如果自己编译，就用上面补好的 `staged/bootweb.bin`）
- `staged/bw-env.bin`
- `staged/bw-state-bootweb.bin`

4）在设备 telnet 里下载这些文件并写入（只操作 u-boot 分区尾部 blocks 16..20，不碰前面的 U-Boot 代码和原厂配置分区）：

```bash
cd /upgtempfile
rm -f mtdtool bootweb.bin env.bin state-web.bin
tftp -g -r mtdtool -l mtdtool <电脑IP> <TFTP端口>
tftp -g -r bootweb.bin -l bootweb.bin <电脑IP> <TFTP端口>
tftp -g -r bw-env.bin -l env.bin <电脑IP> <TFTP端口>
tftp -g -r bw-state-bootweb.bin -l state-web.bin <电脑IP> <TFTP端口>
chmod +x mtdtool

# 先看一下分区信息
/upgtempfile/mtdtool info /dev/mtd1

# 擦除 blocks 16..20（0x200000 起 0xa0000）
/upgtempfile/mtdtool erase /dev/mtd1 0x200000 0xa0000

# 写入 BootWeb / 一次性 state / env
/upgtempfile/mtdtool write /dev/mtd1 0x200000 /upgtempfile/bootweb.bin
/upgtempfile/mtdtool write /dev/mtd1 0x260000 /upgtempfile/state-web.bin
/upgtempfile/mtdtool write /dev/mtd1 0x280000 /upgtempfile/env.bin

sync
```

5）简单回读确认写入内容一致，然后重启：

```bash
mtd_debug read /dev/mtd1 0x200000 0x20000 /upgtempfile/rb_boot.bin
md5sum /upgtempfile/rb_boot.bin /upgtempfile/bootweb.bin
# 两个 md5 应该一样
rm -f /upgtempfile/rb_boot.bin
reboot
```

重启后第一次会自动进入 BootWeb 恢复台；进去一次以后 state 会自动恢复成正常启动。  
如果设备已经在 ZWRT/OpenWrt 上，直接用上面的“方法一”更省事。

### 方法三：设备还在原厂系统 / 没 SSH，用 TTL 串口 + TFTP

需要先备份好本机 3 MiB 的 u-boot 分区（原厂设备上是 `/dev/mtd1`）。然后：

```bash
# 1) 用自己设备的 u-boot 备份生成专属 env 和 state（不要用别人的）
python3 tools/make_bootweb_env.py --board f7615mv3 \
    --mtd0 mtd1_u-boot.bin --out-dir staged

# 2) BootWeb 直接用 Release 里的 bootweb-f7615mv3.bin（已补齐 128 KiB）；
#    自己编译 BootWeb 时才需要补：
# python3 -c "u=open('bootweb/bootweb.uImage','rb').read(); open('staged/bootweb.bin','wb').write(u+b'\xff'*(131072-len(u)))"
```

把 `bootweb.bin`（Release 的 `bootweb-f7615mv3.bin` 改名，或自己编译补好的 `staged/bootweb.bin`）、`staged/bw-state-bootweb.bin`、`staged/bw-env.bin` 放进电脑的 TFTP 目录。串口进 U-Boot 后执行（`serverip` 改成你电脑的 IP，默认是 `192.168.1.100`）：

```text
setenv serverip 192.168.1.100
tftpboot 0x82000000 bootweb.bin
nand erase 0x200000 0x80000
nand write 0x82000000 0x200000 0x20000
tftpboot 0x82000000 bw-state-bootweb.bin
nand write 0x82000000 0x260000 0x800
tftpboot 0x82000000 bw-env.bin
nand erase 0x280000 0x20000
nand write 0x82000000 0x280000 0x20000
reset
```

### 更新已有 BootWeb

设备已经能进恢复台时，直接打开网页，在「更新 BootWeb」里上传新编译的 `bootweb.uImage` 即可。

## 怎么使用恢复台

- **正常开机**：不按键，等约 3 秒后自动进入系统（ZWRT）。
- **进入恢复台**：开机 3 秒内按住 **WPS** 键，或用卡针按住 **Reset** 键，直到进入恢复台。
- **系统内进出**（用上面的安装器安装时会顺带装好 `zte-boot`）：
  ```bash
  zte-boot bootweb && reboot   # 下次进恢复台
  zte-boot owrt && reboot      # 回正常系统
  ```
  如果设备上没有 `zte-boot`，开机按 WPS/Reset 进恢复台即可。
- **网页地址**：`http://192.168.1.1/`
- **网线**：插 **lan2 / lan3 / lan4（1GbE 口）**，不要插 2.5G 的 lan1。
- **电脑 IP**：设成自动获取（DHCP 会分配 `192.168.1.100`），或者手动设 `192.168.1.100/24`。
- **页面功能**：查看设备信息、下载分区备份、上传 F7615MV3 的 `sysupgrade.bin` 刷机、更新 BootWeb、立即重启。
- 上传固件后等待写入校验完成，再点「立即重启」；重启过程约 40~60 秒，期间不要断电。

## 回滚 BootWeb

如果之前是用安装器刷的，`backups/` 里会有原始 `mtd0_u-boot_*.bin`，系统能 SSH 时执行：

```bash
python3 tools/install_f7615mv3.py --host 192.168.1.1 \
    --restore backups/mtd0_u-boot_你的备份.bin --apply
```

如果系统进不去，就用 TTL 串口在 U-Boot 里恢复 u-boot 分区或 env 备份。

## 注意事项

- 只能用于 **F7615MV3**，不要跨机型刷。
- 刷写固件或更新 BootWeb 时不要断电。
- 刷机前先备份全部分区，尤其是 `parameter tags`、`wlan`、`usercfg`。
- 恢复台网页只保证 lan2/lan3/lan4 三个千兆口可用，2.5G 的 lan1 不支持。
- BootWeb 本身不控制面板 LED。

## 目录说明

```text
bootweb/                  BootWeb 源码
tools/install_f7615mv3.py F7615MV3 SSH 安装/回滚脚本
tools/make_bootweb_env.py 从本机 u-boot 备份生成 env/state
tools/mtdtool             原厂 telnet 下擦写 /dev/mtd1 的小工具（含 mtdtool.c）
dist/                     本地编译产物（不提交到 git）
README-F7615MV3.md        F7615MV3 详细技术记录（分区、按键、bootcmd 等）
```

## 致谢与许可

- [czghzh/ZTE-BootWeb](https://github.com/czghzh/ZTE-BootWeb) — 原始 ZTE-BootWeb
- [rodso/zte-bootweb-f7615mv30](https://github.com/rodso/zte-bootweb-f7615mv30) — F7615MV30 移植，本仓库的直接来源
- [traceless/zte133-flash](https://github.com/traceless/zte133-flash) — ZX279133 复用 U-Boot `eth0` 的方案参考
- [sy1989/sg350h-bootweb](https://github.com/sy1989/sg350h-bootweb) — 同类 ZX279133 恢复台参考

本项目按 **GPL-2.0** 开源，见 [LICENSE](LICENSE)。刷机有风险，操作前请确认型号并备份数据。
