# DroidLens

轻量、高性能的 macOS 原生多端（**Android / HarmonyOS NEXT / iOS 真机与模拟器**）移动调试桌面伴侣。

## 核心特性

- **60fps 低内存实时投屏与反控**：
  - **Android**：scrcpy 4.x/3.x/2.x + FFmpeg VideoToolbox 硬解 + Accelerate/vImage SIMD + 三槽复用 `QImage::Format_RGB32`（纯 `QWidget` 局部重绘，零 OpenGL / WebView 依赖）。
  - **HarmonyOS NEXT**：uitest 8012 双 TCP RPC + JPEG 实时流、停采排空与截图降级自动恢复。
  - **iOS**：真机 CoreMediaIO 采集 + USB WDA (8100) 80ms 分段/完整手势反控；模拟器运行时 `dlopen` CoreSimulator/SimulatorKit 零拷贝 IOSurface + 320B IndigoHID 毫秒级反控。
- **多引擎 View 树检查与运行时修改**：
  - Android（CodeLocator 广播/文件协议 → UIAutomator → Dumpsys 三级回退）
  - HarmonyOS NEXT（UITest JSON ↔ ArkUI Hidumper）
  - iOS（Peertalk + NSKeyedArchiver 兼容 `LookinServer`）
- **精测工具与三栏页面栈**：dp/vp/pt 标尺、双色全边框、红线测距、3×3 像素放大镜吸管、Margin/Padding 盒模型、8000 条环形缓冲虚拟化多端日志（Logcat / HiLog / Syslog）、拖拽安装与独立 DMG 发布。

## 构建与测试

```bash
# 1. 配置与编译（Release）
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# 2. 运行全部 24 项核心单元测试
ctest --test-dir build --output-on-failure

# 3. 环境检查 CLI
./build/DroidLens.app/Contents/MacOS/DroidLens --check-env

# 4. 打包独立自包含 arm64 DMG
./scripts/package_dmg.sh

# 5. 本机打包验完后一键打 git tag 并发布 GitHub Release（需先 `gh auth login`）
./scripts/release_tag.sh --dry-run   # 预演编译、单测、打包与清单生成
./scripts/release_tag.sh             # 正式打 v<VERSION> tag 并上传 DMG + latest.json
```
