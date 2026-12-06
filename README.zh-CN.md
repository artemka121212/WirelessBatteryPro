# Wireless Battery Pro

**[English](README.md) · [Русский](README.ru.md) · [中文](README.zh-CN.md)**

在 Windows 任务栏直接显示无线鼠标、耳机、键盘、游戏手柄、蓝牙耳机及连接手机的电量，配有现代化 Windows 11 弹出面板、实时充放电分析，无需任何后台服务，无任何遥测数据上传。

![任务栏上的 Wireless Battery Pro](docs/screenshot.png)

> **想开箱即用？** 前往 [最新发布页](https://github.com/artemka121212/WirelessBatteryPro/releases/latest) 下载 **`WirelessBattery-Setup`** 安装包（或绿色便携版压缩包）直接运行即可。无需管理员权限、无需运行库，也无需安装厂商臃肿软件。

---

## 功能特性

- **极简原生**：纯 C++ / Win32 编写（`WirelessBattery.exe`），不依赖 .NET 或 Electron，无 Windows 后台服务，零网络遥测。
- **摆脱厂商驱动**：直接通过 HID、Bluetooth、BLE、RFCOMM 或 Windows 系统 API 读取电量。G HUB、Synapse、iCUE、GG、NGenuity 均可关闭。
- **任务栏组件 + 微型电量条**：在系统托盘旁显示设备图标与百分比，支持在每个设备下方绘制 2px 彩色电量进度条（绿 / 琥珀 / 红 / 充电蓝色），自动适配系统浅色/深色主题与 DPI 缩放，并提供背景底板以适配透明任务栏美化插件（如 Windhawk Taskbar Styler）。
- **托盘图标模式**：支持自动切换（如竖向任务栏）或手动选择为每个设备生成独立托盘图标，清晰展示数字与电量条。
- **交互式弹出面板（左键点击）**：
  - 设备卡片实时显示数据刷新时间（*刚刚更新 / X 秒前*）、毫伏电压（若设备上报）、电量进度条与带面积填充的历史趋势折线图（Sparkline）；
  - **右键点击任意卡片**即可快速操作：重命名设备、隐藏设备、复制完整遥测信息到剪贴板，或将 `VID:PID` 加入 `IgnoreDevices` 忽略列表；
  - 按 `F5` 立即刷新，按 `Esc` 关闭面板。
- **智能电量分析**：本地记录会话数据（位于程序同级目录 `data/battery_history.tsv`），采用最小二乘线性回归（OLS）、100% 满电平台期裁剪及短时噪声过滤，准确估算耗电速率（`%/小时`）及剩余续航 / 充满时间。
- **自定义设备名称**：支持从托盘菜单或卡片右键菜单为任意设备重命名（保存于 `HKCU\Software\WirelessBattery\DeviceNames`）。
- **智能电量提醒**：可自定义低电量阈值（`10%`、`15%`、`20%`、`25%`）、`10%` 极低电量警报，以及可选的 **100% 充满电提醒**（`FullChargeNotify`）。
- **可调轮询间隔与蓝牙 HID 识别**：支持自定义刷新间隔（`15秒`、`30秒`、`60秒`、`2分钟`、`5分钟`），自动为蓝牙 HID 设备匹配 Windows 蓝牙友好名称，并为休眠设备保留最近电量显示。
- **命令行支持**：提供 `--list`、`--json`（包含 `drainPerHour` 与 `estMinutesLeft`）、`--dump`（HID 集合诊断）及 `--quit` 参数，方便脚本与自动化集成。

---

## 支持的设备

| 品牌 / 类别 | 支持的硬件与协议 |
|---|---|
| **Logitech（罗技）** | Unifying、Bolt、Lightspeed（含 PRO X3 SUPERSTRIKE `046D:C54F`）及 Nano 接收器/蓝牙鼠标键盘（HID++ 1.0/2.0）；G533、G535、G633/G635/G733/G933/G935、G PRO/PRO X、G435（`046D:0ADF`）耳机 |
| **Razer（雷蛇）** | 无线鼠标、键盘及接收器；BlackShark V2 HyperSpeed / V2 Pro (2023) / V3 / V3 Pro / V3 X；Barracuda X (2022)（`1532:0550`） |
| **SteelSeries（赛睿）** | Arctis 1/7/7+/9/Pro/Pro Wireless、Arctis Nova 3P/5/7/7X/7P/Pro Wireless（`1038:225D`）、GameBuds；Aerox 3/5/9 Wireless、Prime Wireless、Rival 3 Wireless Gen 2、Rival 650、Rival Pro |
| **Corsair（海盗船）** | Void / Void Pro / Void Elite / HS70 / HS80；Bragi 协议设备（Virtuoso、Void V2、HS80 MAX、Slipstream 键鼠，含 `1B1C:2B00` 与 `1B1C:1BDC`） |
| **HyperX（极度未知）** | Cloud II Wireless、Cloud II Core、Cloud III Wireless、Cloud III S Wireless、Cloud Alpha / Alpha 2 Wireless、Cloud Flight / Flight S、Cloud Stinger Core Wireless |
| **ASUS ROG（华硕玩家国度）** | Strix Scope II 96 (RX)、Azoth、Falchion 键盘；Keris、Harpe、Gladius、Chakram、Spatha、Pugio、Strix Impact 鼠标；ROG Pelta 耳机；Omni Receiver |
| **Glorious / Hitscan / G-Wolves** | Glorious Model O / O- / D / D- / O 2 / D 2 PRO；Hitscan Hyperlight X / N；G-Wolves Fenrir / HTX / HTS / HSK / HTR / Lycan / WARG / VUK |
| **Kysona / Pulsar / ATK / VXE / MCHOSE / LAMZU** | Kysona、Pulsar（含 X2 V3 / X2 V3 eS）、ATK / VXE（Dragonfly R1、F1、NK NANO `373B:1216`、N9 Pro/Ultra）、LAMZU（Maya/Thorn/Atlantis/Inca/Paro）、MCHOSE（L7/M7/A7/K7/G3 V2 与 M HUB 键盘） |
| **Keychron / Endgame / WLMouse / VAXEE / ZOWIE** | Keychron 鼠标（2.4G / 4K / 8K / Nape Pro）及蓝牙/USB-C 键盘；Endgame Gear OP1w 4k / XM2w 4k；WLMouse Beast X / YING / Sword X；VAXEE 4K / NP-01S V2；ZOWIE EC-CW / DW / U2 |
| **Redragon / Rapoo / Delux / Ajazz / Attack Shark 等** | Redragon（Compx 与 Areson `25A7`）、Rapoo 雷柏 VT 系列（Nordic 54L 与旧版 `BB`）、Motospeed / Delux 达尔优-多彩 / Ajazz 黑爵 / Attack Shark 攻击鲨（Rongyuan 与 Xenta）、Incott、Wraith W1、Ninjutso Sora V2、Sprime PM1、DAREU EM901X、Cooler Master MM712/MM731、Fantech Helios Go XD5、Royal Kludge MG6 Pro、AULA 狼蛛与 SONiX 2.4G 键盘 |
| **音频与真无线耳机** | Apple AirPods / Beats（BLE 广播解析）、Samsung Galaxy Buds 全系（RFCOMM SPP）、Sony INZONE H5 / H9 II / Buds、Jabra Link 380/390、JBL Quantum 520–950、Fractal Design Scape、MOONDROP 水月雨 GM01 Pro，以及内置 [HeadsetControl](https://github.com/Sapd/HeadsetControl) 支持的全部耳机 |
| **游戏手柄与手机** | PlayStation DualShock 4 / DualSense / DualSense Edge、Steam Controller、Xbox 手柄（WinRT WGI 精确百分比 + XInput 回退）、GameSir 盖世小鸡（Nova / G7 Pro / Cyclone 2）、Flydigi 飞智八爪鱼/黑武士 5 Pro、通过 Microsoft Phone Link 连接的 Android 手机 |
| **通用回退支持** | 任何在 Windows 蓝牙设置中显示电量的蓝牙 / BLE 设备，以及符合标准 HID Battery Strength 规范（`0x06/0x20`、`0x85/0x65`）的设备 |

---

## 安装方法

### 方式一 — 下载预编译发布版（推荐）
1. 前往 [最新发布页](https://github.com/artemka121212/WirelessBatteryPro/releases/latest) 下载 **`WirelessBattery-Setup-<version>.exe`** 或便携版 **`WirelessBattery-<version>-portable.zip`**。
2. 运行安装程序（默认当前用户安装，无需管理员权限）或解压便携版后直接运行 `WirelessBattery.exe`。

### 方式二 — PowerShell 安装 / 卸载脚本
如果您自行编译或解压了包含 `WirelessBattery.exe` 的目录：

```powershell
# 初始化 HKCU 默认配置、添加开机自启并启动程序
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install-WirelessBatteryPro.ps1

# 停止进程、移除开机自启并清理注册表设置
powershell -NoProfile -ExecutionPolicy Bypass -File .\Uninstall-WirelessBatteryPro.ps1
```

### 说明
- **SmartScreen 提示**：未进行代码签名的可执行文件可能会触发 Windows SmartScreen（点击 *更多信息 → 仍要运行*），您也可以从源码自行编译。
- **忽略特定设备**：可在 `HKCU\Software\WirelessBattery\IgnoreDevices` 中填入逗号分隔的 `VID:PID`（或右键卡片选择忽略）。数位板设备会被自动跳过。
- **Windows 11 托盘图标模式**：若托盘图标被收纳在 `^` 折叠区域，可在 *系统设置 → 个性化 → 任务栏 → 其他系统托盘图标* 中开启常驻显示。

---

## 命令行选项

```text
WirelessBattery.exe --list   # 打印已检测设备的电量信息并退出
WirelessBattery.exe --json   # 输出包含电量 %、电压 mV 与充放电分析的 JSON 数组
WirelessBattery.exe --dump   # 打印所有 HID 集合信息（用于适配新设备）
WirelessBattery.exe --quit   # 平滑退出正在运行的实例
```

---

## 从源码构建

### 方案 A — MSVC（Visual Studio 2022 / Build Tools + Windows 10/11 SDK）
无需额外第三方依赖：

```bat
build-msvc.bat        & rem 编译 WirelessBattery.exe
build-msvc.bat test   & rem 编译并运行全部 10 项单元测试
```

### 方案 B — MinGW-w64 / MSYS2
安装 `mingw-w64-x86_64-gcc` 与 `make` 后执行：

```bat
make          & rem 或 build.bat
make test
```

> `WirelessBattery.exe` 可独立运行；将 `headsetcontrol.exe` 置于同级目录（或 `PATH` 中）可启用更多耳机支持。

---

## Linux（实验性）

`linux/` 与 `src/linux/` 目录下提供了基于 `hidraw` 与 `GTK4 StatusNotifierItem` 的 Linux 版本：

```sh
./build-linux.sh
./build-linux.sh test
./wireless-battery --list
```

请参考 `linux/99-wireless-battery.rules` 配置 udev 设备访问权限。

---

## 隐私与安全

- **100% 本地运行**：无任何网络请求、无遥测上传、无后台系统服务。
- **只读硬件查询**：各驱动仅发送只读电量查询指令，绝不修改鼠标 DPI、RGB 灯效、宏定义或固件。
- **用户级存储**：配置保存在 `HKCU\Software\WirelessBattery`，历史折线数据仅保存在本地 `data\battery_history.tsv`（已加入 Git 忽略规则）。

---

## 致谢与许可证

基于 [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) 与 [HeadsetControl](https://github.com/Sapd/HeadsetControl) 开发，并参考了 OpenRazer、Solaar、`hid-kysona`、`hid-playstation`、SDL、G-Helper、GalaxyBudsClient 等开源项目的协议研究。

本项目采用 **[GNU General Public License v3.0 or later](LICENSE)** 开源协议。
