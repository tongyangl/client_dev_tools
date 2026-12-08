# DroidLens

<p align="center">
  <strong>轻量、高性能的 macOS 原生多端移动调试桌面伴侣</strong><br/>
  一站式覆盖 <strong>Android</strong> · <strong>HarmonyOS NEXT</strong> · <strong>iOS（真机 &amp; 模拟器）</strong>
</p>

<p align="center">
  <strong>简体中文</strong> · <a href="README_EN.md">English</a>
</p>

<p align="center">
  <img alt="Platform" src="https://img.shields.io/badge/macOS-13.0%2B-000000?logo=apple&logoColor=white" />
  <img alt="Language" src="https://img.shields.io/badge/C%2B%2B20%20%2F%20ObjC%2B%2B-Qt%206-41CD52?logo=qt&logoColor=white" />
  <img alt="Targets" src="https://img.shields.io/badge/Targets-Android%20%7C%20HarmonyOS%20NEXT%20%7C%20iOS-007AFF" />
  <a href="https://github.com/tongyangl/client_dev_tools/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/tongyangl/client_dev_tools?label=Download%20DMG&color=blue" /></a>
  <a href="LICENSE"><img alt="License" src="https://img.shields.io/badge/License-MIT-green" /></a>
</p>

<p align="center">
  <a href="https://github.com/tongyangl/client_dev_tools/releases/latest"><strong>⬇️ 下载最新 macOS (arm64) DMG 安装包</strong></a>
</p>

![DroidLens 界面预览](docs/images/droidlens-preview.jpg)

> **工作台一览**：顶部三模式分段切换（**投屏 / 选控件 / 测距**）与实时前台状态胶囊；中间四栏可折叠布局（**设备侧栏 + View 树 + 中央投屏精测画布 + 属性检查器**）；底部通栏五合一调试抽屉（**Logcat/HiLog/Syslog · 页面栈 · 系统开关 · Schema 跳转 · 运行日志**）。

---

## 快速下载与安装

1. 前往 [**GitHub Releases**](https://github.com/tongyangl/client_dev_tools/releases/latest) 下载最新的 `DroidLens-<version>-arm64.dmg`。
2. 打开镜像并将 `DroidLens.app` 拖入 `/Applications` 目录。
3. **首次打开提示**：由于目前使用开源 ad-hoc 签名，未经过 Apple 公证（Notarization），如果 macOS 提示“无法验证开发者”或“文件已损坏”，请在终端执行一次以下命令解除隔离属性后即可正常打开：

```bash
xattr -cr /Applications/DroidLens.app
```

> 首次启动时会自动运行环境自检向导，引导检查本机 `adb` / `hdc` / Xcode 工具链状态（内置 `scrcpy-server` 与 Qt/FFmpeg 运行时，无需额外安装 Qt 或 FFmpeg）。

---

## 目录

- [快速下载与安装](#快速下载与安装)
- [项目简介与设计理念](#项目简介与设计理念)
- [三端能力支持矩阵](#三端能力支持矩阵)
- [核心功能详解](#核心功能详解)
  - [1. 60fps 低内存实时投屏与反控](#1-60fps-低内存实时投屏与反控)
  - [2. 多引擎 View 树检查与运行时热修改](#2-多引擎-view-树检查与运行时热修改)
  - [3. 视觉精测与空间检查工具](#3-视觉精测与空间检查工具)
  - [4. 底部五合一调试抽屉](#4-底部五合一调试抽屉)
  - [5. 原生 macOS 体验与自动更新](#5-原生-macos-体验与自动更新)
- [快捷键速查](#快捷键速查)
- [项目架构与目录结构](#项目架构与目录结构)
- [环境要求与依赖安装](#环境要求与依赖安装)
- [构建、CLI 诊断与单元测试](#构建cli-诊断与单元测试)
- [打包独立 DMG 与发布流程](#打包独立-dmg-与发布流程)
- [开源协议](#开源协议)

---

## 项目简介与设计理念

日常客户端研发与 QA 测试往往需要在多个碎片化工具之间反复切换：Android 用 scrcpy + Layout Inspector + CodeLocator + adb，鸿蒙用 DevEco + hdc + uitest，iOS 用 QuickTime + Simulator + Lookin + Xcode。

**DroidLens** 将三端高频调试工作流统一进一个轻量级 macOS 原生桌面应用：

- **极致轻量与低内存常驻**：基于 **C++20 / Objective-C++20 + Qt 6 (Widgets)** 与 macOS 原生框架（VideoToolbox、Accelerate/vImage、CoreMediaIO、IOSurface）构建。**刻意排除 OpenGL / WebView / Electron 依赖**，彻底规避 `AppleMetalOpenGLRenderer` 约 430 MB 的显存/内存膨胀，纯 `QWidget` 局部重绘配合三槽复用帧缓冲实现 60fps 流畅渲染。
- **统一设备发现与无缝切换**：通过 ADB、HDC、usbmuxd / `devicectl` / `simctl` 融合发现当前连接的所有 Android、HarmonyOS NEXT 与 iOS 真机/模拟器，点击侧栏卡片即可秒切投屏、日志流与检查引擎。
- **多引擎自动回退**：无需强制侵入业务代码也能开箱抓树；若应用集成了 CodeLocator 或 LookinServer，则自动升级解锁完整属性检查与**运行时属性热修改**。
- **独立自包含分发**：支持打包为自包含 `arm64` DMG（内置 Qt/FFmpeg 依赖闭包与 `scrcpy-server`，零 Homebrew 路径泄露），并内置带 SHA-256 校验的应用内更新能力。

---

## 三端能力支持矩阵

| 能力维度 | Android | HarmonyOS NEXT | iOS 真机 | iOS 模拟器 |
| :--- | :--- | :--- | :--- | :--- |
| **实时投屏** | scrcpy 4.x/3.x/2.x + VideoToolbox 硬解（60fps） | uitest 8012 双 TCP RPC JPEG 实时流（支持截图降级自动恢复） | CoreMediaIO 原生采集 | 运行时 `dlopen` CoreSimulator / SimulatorKit 零拷贝 IOSurface（降级 `simctl`） |
| **鼠标/键盘反控** | scrcpy 控制通道（点击/滑动/滚轮/按键/输入法） | uitest 8012 独立控制通道 + `hdc` 兜底 | USB WDA (`8100`) 80ms 分段拖动 / 完整手势反控 | 320B IndigoHID 毫秒级触控 / 滑动 / 边缘返回 / 硬件按键 / HID 键盘 |
| **View 树引擎** | CodeLocator → UIAutomator → Dumpsys 三级回退 | UITest JSON ↔ ArkUI Hidumper 双引擎 | LookinServer（usbmuxd 端口 `47175..47179`） | LookinServer（本机端口 `47164..47169`） |
| **运行时热修改** | 支持（CodeLocator：文本/字色/字号/背景色/透明度/可见性/Padding） | — | 支持（Lookin：文本/字色/字号/背景色/透明度/可见性） | 支持（Lookin：文本/字色/字号/背景色/透明度/可见性） |
| **定位代码导出** | `UiAutomator` / `Espresso` | `Hypium (ON)` / `Hypium (BY)` | `XCUITest` / `NSPredicate` | `XCUITest` / `NSPredicate` |
| **实时日志流** | Logcat（8000 条环形缓冲 + PID 过滤） | HiLog（8000 条环形缓冲） | Syslog（`idevicesyslog` / 8000 条缓冲） | Syslog（`simctl` / 8000 条缓冲） |
| **页面栈分析** | Tasks / Activity / Fragment / Windows 三栏 | Ability / Window 页面栈 | ViewController / Window 层级 | ViewController / Window 层级 |
| **拖拽/快捷安装** | `.apk` | `.hap` / `.hsp` | `.ipa` | `.app` |
| **剪贴板交互** | 双向剪贴板 + 自动同步 + 推送并粘贴 | — | — | 单向推送至模拟器剪贴板 |
| **系统调试开关** | 布局边界 / GPU 过度绘制 / 动画倍速 / ADB 5037 自愈 | 布局边界 | WDA 80ms 分段拖动开关 | — |
| **标尺与尺寸单位** | `dp` / `px` / `sp` | `vp` / `px` / `sp` | `pt` / `px` | `pt` / `px` |

---

## 核心功能详解

### 1. 60fps 低内存实时投屏与反控

- **Android（scrcpy 协议栈 + Apple 硬解管线）**
  - 完整实现 scrcpy 协议编解码与数据包头解析，兼容 scrcpy `4.x / 3.x / 2.x` 服务端。
  - 使用 FFmpeg **VideoToolbox** 硬件解码 + Apple **Accelerate / vImage SIMD** 色彩空间转换，写入三槽无锁复用 `LatestFrameBuffer`（`QImage::Format_RGB32`），避免高频内存分配。
  - 支持鼠标点击/拖拽、滚轮、返回/主页/多任务物理按键、键盘事件与中文输入法文本提交，并提供**双向剪贴板同步**与一键「推送并粘贴」。
- **HarmonyOS NEXT（HDC + uitest 8012 双通道）**
  - 建立 `uitest` `8012` 双 TCP RPC 通道，实现高帧率 JPEG 实时画面流与独立触控/手势/按键控制队列（24 项有界队列防堆积）。
  - 内置停采排空状态机与异常降级策略：当流通道中断时自动回退截图模式并定时重连恢复实时流。
- **iOS（真机 CoreMediaIO + WDA / 模拟器零拷贝 IOSurface + IndigoHID）**
  - **真机**：基于 Apple `CoreMediaIO` / `AVFoundation` 采集 USB 屏幕视频流；触控经由 `usbmuxd` 转发至设备 `8100` 端口的 WebDriverAgent，支持 **80ms 分段低延迟拖动**与**完整手势**两种模式自由切换，并内置防误触与滚轮累加防积压策略。
  - **模拟器**：运行时动态 `dlopen` 系统私有框架 `CoreSimulator` / `SimulatorKit`，直接映射 **IOSurface 零拷贝画面**，并通过 **320B IndigoHID** 结构发送毫秒级触控、滑动、左边缘侧滑返回、Home 键及 USB HID 键盘事件。
- **快捷设备控制与拖拽装包**
  - 画布底部居中悬浮控制条集成：**返回、主页、最近任务、截屏保存至 Downloads、安装应用、清除前台应用数据、强杀前台应用**。
  - 直接将 `.apk` / `.hap` / `.hsp` / `.ipa` / `.app` 拖入窗口或画布即可自动识别当前设备并触发安装。

### 2. 多引擎 View 树检查与运行时热修改

- **统一 Arena 节点模型 (`ViewTreeArena`)**：将三端异构层级树统一为紧凑连续内存结构，支持高频命中测试、重叠控件遍历、跨平台属性展示与定位代码生成。
- **三端抓树与自动回退**：
  - **Android**：`CodeLocator`（广播/远端文件协议）→ `UIAutomator`（标准/压缩模式）→ `Dumpsys` 三级自动回退，降级时在属性面板顶部给出清晰提示。
  - **HarmonyOS NEXT**：`UITest JSON`（`uitest dumpLayout`）↔ `ArkUI Hidumper`（`hidumper WindowManagerService -element`）双引擎互补。
  - **iOS**：实现 `Peertalk` 帧协议与 `NSKeyedArchiver` 编解码，直接兼容开源 **LookinServer**（真机经 `usbmuxd` 扫描 `47175..47179`，模拟器扫描本机 `47164..47169`）。
- **高效的 View 树浏览与筛选**：
  - 支持**层级树视图**与**按类分组视图**一键切换。
  - 内置 6 类彩色徽章过滤（**按钮 / 文本 / 图片 / 列表 / 容器 / 控件**）、关键字实时搜索（ID / 类名 / 文本）、**仅可见**与**可点击**复选筛选。
  - 在画布上点击重叠区域时可循环切换候选控件并同步高亮 View 树与属性检查器。
- **属性检查、定位代码与右键菜单**：
  - 展示类名、Resource ID、文本、内容描述、物理像素与 `dp/vp/pt` 尺寸、可见性、透明度、字色/背景色色块预览、字号、Drawable/资源标签、Padding/Margin、状态位、内存地址、所属 ViewController、Ivar 变量名等；双击任意属性行即可复制值。
  - 一键复制自动化测试定位代码：`UiAutomator` / `Espresso` / `Hypium (ON/BY)` / `XCUITest` / `NSPredicate`。
  - 控件右键菜单支持：复制 ID/文本/类名/Bounds/定位代码、选中父节点/同级节点、按同类筛选、以此控件为测距基准、模拟点击控件中心、截取控件图像（至剪贴板或 Downloads）、快捷隐藏/半透明切换。
- **运行时热修改 (`RuntimeEditPanel`)**：
  - 针对 Android（CodeLocator）与 iOS（Lookin）支持在不重新编译的情况下，直接修改选中控件的**文本、字体颜色、字号（sp/pt）、背景色、透明度、可见性（VISIBLE/INVISIBLE/GONE）及内边距（Android）**并立即生效。

### 3. 视觉精测与空间检查工具

- **三模式画布切换**：
  - **投屏模式 (`1`)**：正常触控与键鼠操作设备。
  - **选控件模式 (`2`)**：悬停高亮控件并展示悬浮气泡（类名、ID、尺寸、色值），点击选中并同步 View 树与属性检查器。
  - **测距模式 (`3`)**：选定基准控件后移动鼠标至任意目标控件，自动绘制红线标注水平/垂直间距与对齐参考线（同时显示 `px` 与 `dp/vp/pt`）。
- **精测辅助套件**：
  - 动态 `dp / vp / pt` 刻度标尺 + 顶部实时坐标读数。
  - **画面冻结**：定格瞬时动效或弹窗画面进行细粒度取色与测量。
  - **双色全控件线框**：一键透视页面所有节点边界。
  - **3×3 像素放大镜吸管 & 盒模型**：属性检查器内嵌像素级取色放大镜与 **Margin / Padding / Content** 盒模型图示。
- **自适应极简模式**：四栏面板均可独立折叠且持久化宽度，双击分隔线可一键重置默认宽度（`184 / 244 / 288 px`）；当左右侧栏全部收起时自动切换为 **40px 极简悬浮 Dock**，专注投屏演示。

### 4. 底部五合一调试抽屉

底部通栏抽屉默认折叠（仅占 `34px`），点击标签或快捷键可展开：

1. **多端实时日志（Logcat / HiLog / Syslog）**：基于 `QListView` + `8000` 条环形缓冲虚拟化模型，支持按日志级别、关键字、**正则表达式**、**仅当前前台应用 PID** 实时过滤，以及异步导出为文本文件。
2. **三栏页面栈（PageStack）**：同屏展示 **Tasks/Activity（或 Ability/VC）栈**、**Fragment 树**、**Windows 列表**，支持一键刷新与组件启动。
3. **系统调试开关**：支持快速开关布局边界、GPU 过度绘制、系统动画倍速（`0x / 0.5x / 1.0x / 2.0x / 5.0x`）、iOS 真机 WDA 80ms 分段拖动，以及 **ADB 5037 服务一键重启自愈**。
4. **Schema / DeepLink 跳转**：输入自定义 Scheme、DeepLink 或 Universal Link（如 `myapp://detail?id=1`）一键拉起目标页面。
5. **运行日志**：记录 DroidLens 内部操作回执、引擎回退与设备事件（上限 400 行自动滚动）。

### 5. 原生 macOS 体验与自动更新

- **浅色 / 深色 / 跟随系统**三种外观主题一键循环切换，结合 `MacWindowChrome.mm` 原生窗口沉浸式标题栏与矢量自适应图标工厂。
- **启动环境自检向导**：首次启动或检测到必需工具缺失时弹出环境检查面板，展示各平台工具路径与安装建议。
- **应用内更新 (`UpdateService`)**：支持通过 GitHub Releases 的 `latest.json` 清单检查新版本、校验最低 macOS 版本与严格 SemVer，下载安装包时执行流式 **SHA-256 完整性校验**。

---

## 快捷键速查

> 在 macOS 上 Qt 会将 `Ctrl` 序列映射为 `Command (⌘)` 键。文本输入框获焦时，单键模式快捷键会自动避让，避免影响打字。

| 快捷键 | 功能说明 |
| :--- | :--- |
| `1` / `2` / `3` | 切换中央画布模式：**投屏 / 选控件 / 测距** |
| `⌘ R` | 抓取当前页面 View 层级树 |
| `⌘ 1` / `⌘ 2` / `⌘ 3` | 显示 / 隐藏：**设备侧栏 / View 树面板 / 属性检查器** |
| `⌘ I` | 打开应用安装对话框（`.apk` / `.hap` / `.hsp` / `.ipa` / `.app`） |
| `⌘ L` | 展开 / 切换到底部实时日志面板（Logcat / HiLog / Syslog） |
| `⌘ ⇧ S` | 展开页面栈面板并立即刷新 |
| `⌘ ⇧ E` | 打开运行环境检查弹窗 |
| `⌘ C` / `⌘ V` | 投屏模式下同步 Android 设备剪贴板；选控件模式下 `⌘ C` 复制当前节点 ID/类名 |
| `⌘ ⇧ C` / `⌘ ⇧ V` | 强制从 Android 设备拉取剪贴板 / 强制将本机剪贴板推送并粘贴至设备 |

---

## 项目架构与目录结构

工程通过 [CMakeLists.txt](CMakeLists.txt) 组织为 4 个清晰解耦的构建目标：

1. **`droidlens_core`**（无 UI 静态库）：聚合核心工具、ADB/scrcpy、HDC/HarmonyOS、iOS 真机/模拟器与统一 View 树检查引擎，便于单元测试直接链接验证。
2. **`droidlens_update`**（无 UI 静态库）：独立封装基于 HTTPS 清单的更新检查、限流下载与 SHA-256 校验服务。
3. **`DroidLens.app`**（macOS Bundle GUI）：纯 Qt Widgets + Cocoa 窗口沉浸层实现的桌面前端。
4. **`test_droidlens_core`**（Qt Test 套件）：覆盖 24 项核心协议、解析器、坐标映射与交互状态机单元测试。

```text
.
├── CMakeLists.txt                # CMake 构建定义（4 个构建目标，C++20 / ObjC++20）
├── VERSION                       # 单一版本源（严格 SemVer: major.minor.patch）
├── docs/images/                  # 文档配图
├── resources/                    # BuildConfig.h.in 与 macOS Info.plist.in 模板
├── scripts/
│   ├── package_dmg.sh            # 自包含 arm64 DMG 打包脚本（依赖闭包重写 + 签名 + 冒烟）
│   ├── create_update_manifest.py # 生成应用内更新清单 latest.json（含 SHA-256）
│   └── release_tag.sh            # 一键构建、单测、打包、打 Tag 并发布 GitHub Release
├── tests/
│   └── test_core_and_inspector.cpp  # 24 项 Qt Test 核心单测
└── src/
    ├── main.cpp                  # GUI 入口与 --check-env / --smoke-* CLI 工具
    ├── core/                     # 平台能力抽象、设备信息、坐标映射、持久化配置、环境检查
    ├── adb/                      # ADB 客户端/命令执行、设备管理、Logcat 流式解析
    ├── scrcpy/                   # scrcpy 协议栈、VideoToolbox 解码器、vImage 转换、三槽帧缓冲
    ├── inspector/                # 统一 UiNode / ViewTreeArena、CodeLocator/UIAutomator/Dumpsys/页面栈解析
    ├── hdc/                      # HDC 管理器、uitest 8012 双通道投屏、HiLog、ArkUI/UITest 解析
    ├── ios/                      # usbmuxd 客户端、CoreMediaIO & CoreSimulator 桥接、WDA 反控、Lookin 协议、Syslog
    ├── update/                   # HTTPS 更新清单解析、流式下载与 SHA-256 校验
    └── ui/                       # 主窗口、四栏工作台、精测画布、盒模型、运行时编辑、五合一抽屉、主题与图标工厂
```

---

## 环境要求与依赖安装

### 编译环境

- **操作系统**：macOS 13.0 (Ventura) 及以上（推荐 Apple Silicon `arm64`）
- **工具链**：Xcode Command Line Tools（Clang C++20 / Objective-C++20）、CMake ≥ 3.24、Ninja、pkg-config、Python 3
- **核心库**：Qt 6（`Core`、`Gui`、`Widgets`、`Network`、`Test`）、FFmpeg（`libavcodec`、`libavutil`）

```bash
# 使用 Homebrew 安装基础编译与运行依赖
brew install cmake ninja pkg-config qt ffmpeg scrcpy android-platform-tools
```

### 各平台运行时工具（按需安装）

| 目标平台 | 所需工具 / 组件 | 说明 |
| :--- | :--- | :--- |
| **Android** | `adb`、`scrcpy`（提供 `scrcpy-server`） | 自动从 `ANDROID_HOME`、Homebrew 或 `$PATH` 查找；应用内可选集成 CodeLocator 以解锁运行时修改 |
| **HarmonyOS NEXT** | `hdc` | 自动扫描 DevEco Studio 安装目录、`OHOS_SDK_HOME` / `HOS_SDK_HOME` / `DEVECO_SDK_HOME` 与 `$PATH` |
| **iOS 真机 / 模拟器** | Xcode（`xcrun devicectl`、`xcrun simctl`）、`usbmuxd` | 可选：`libimobiledevice`（`idevicesyslog` 采集真机日志）、WDA（真机 `8100` 端口反控）、LookinServer（View 树与运行时编辑） |

---

## 构建、CLI 诊断与单元测试

```bash
# 1. 配置与编译（Release）
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# 2. 运行全部 24 项核心单元测试
ctest --test-dir build --output-on-failure

# 3. 启动桌面应用
open build/DroidLens.app
```

### 内置 CLI 诊断与冒烟命令

可执行文件 `DroidLens` 内置了免 GUI 命令行诊断工具，便于本地排障与 CI / 真机回归验证：

```bash
# 环境依赖与硬件解码器自检（返回 0 表示全部必需项就绪）
./build/DroidLens.app/Contents/MacOS/DroidLens --check-env

# Android 投屏冒烟测试（验证连接并成功解码至少 3 帧）
./build/DroidLens.app/Contents/MacOS/DroidLens --smoke-mirror <ANDROID_SERIAL>

# HarmonyOS NEXT 实时流与控制通道冒烟测试
./build/DroidLens.app/Contents/MacOS/DroidLens --smoke-harmony <HDC_TARGET>

# iOS 模拟器 IOSurface 画面采集 + IndigoHID 滑动反控冒烟测试
./build/DroidLens.app/Contents/MacOS/DroidLens --smoke-ios-sim <SIMULATOR_UDID>
```

> **24 项单元测试覆盖范围**：坐标系旋转映射、UIAutomator XML 与命中测试、CodeLocator JSON 与广播/远端文件脚本、Dumpsys 回退解析、Activity/Fragment/Window 页面栈解析、scrcpy 协议与双向剪贴板编解码、Logcat 解析、ADB 守护进程错误检测、HarmonyOS UITest/Hidumper/HiLog/页面栈与停采排空状态机、iOS `devicectl`/`simctl`/`usbmuxd` 解析、Lookin 协议与 Syslog、iOS 模拟器采集重试与 WDA 分段/完整拖动及防误触逻辑、环境检测与平台能力矩阵。

---

## 打包独立 DMG 与发布流程

### 1. 打包独立自包含 `arm64` DMG

```bash
./scripts/package_dmg.sh
```

脚本会自动完成以下全链路构建与质量校验，产物输出至 `dist/DroidLens-<VERSION>-arm64.dmg`：

1. 校验 `VERSION` 与 `Info.plist` 版本一致性并可选自动编译 Release；
2. 嵌入 `scrcpy-server`（刻意不打包 `adb`，避免与本机版本冲突）；
3. 执行 `macdeployqt` + **Python BFS 依赖闭包重写**，将所有第三方动态库迁入 `Contents/Frameworks` 并重写 `@rpath`；
4. 全量扫描所有 Mach-O 二进制，断言**零 `/opt/homebrew`、`/usr/local`、`/Users/` 外部路径泄露**；
5. 自底向上执行 ad-hoc `codesign` 与 `--verify --deep --strict` 校验；
6. 在隔离的干净 `HOME` 目录下运行 `--check-env` 冒烟测试并验证 FFmpeg VideoToolbox 可用；
7. 使用 `hdiutil` 生成最高压缩率（`UDZO` / `zlib-level=9`）的 `.dmg` 安装镜像并打印大小与 SHA-256。

### 2. 一键打 Tag 并发布 GitHub Release

需先安装并登录 GitHub CLI（`brew install gh && gh auth login`）：

```bash
# 预演全流程：注入更新源编译 -> 跑 24 项单测 -> 打包 DMG -> 生成 latest.json（不推送远端）
./scripts/release_tag.sh --dry-run

# 正式发布：自动生成变更日志、打 v<VERSION> 注释 Tag、推送并上传 DMG 与 latest.json 至 GitHub Release
./scripts/release_tag.sh
```

常用参数：`--notes "<说明>"`、`--notes-file <路径>`、`--skip-build`、`--draft`、`--prerelease`、`--repo <owner/repo>`。

---

## 开源协议

本项目基于 [MIT License](LICENSE) 开源。第三方运行依赖（如 Qt 6、FFmpeg、`scrcpy-server`）分别遵循其各自的开源许可协议。

如果 **DroidLens** 帮到了你的日常开发或测试工作，欢迎点一个 **Star** 支持一下！也欢迎通过 Issues / Pull Requests 提出建议或参与贡献。
