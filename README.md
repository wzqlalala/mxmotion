# MxSim.Motion（下一代自主内核集成桌面工作台）

`MxSim.Motion` 基于自研多体动力学求解引擎、OpenCASCADE 7.9.1 三维几何内核、自研参数化草图与四面体网格引擎（`MxGcsSolver` / `MxMeshKernel`）、`bgfx` Direct3D 11（含 Windows 7 / 虚拟机 WARP 软光栅回退）多视口渲染以及全栈 AI 工程助手（小迈），面向航空航天、工程装备与机构传动提供一体化建模、仿真、云图后处理与载荷导出能力。

---

## 一、Windows x64 零安装一键编译（无需安装 Qt 与 OpenCASCADE）

**其他开发者拿到仓库后，电脑上只需要安装 Visual Studio 2022（或 Visual Studio 2022 Build Tools，勾选“使用 C++ 的桌面开发”）**；无需单独安装 Qt 安装器，也无需自行编译 OpenCASCADE。

### 快速编译 3 步走

1. **获取便携三方依赖包** `mxmotion-next-sdk-win64.zip`（约 88 MB，内含精简版 Qt 5.15.2、OpenCASCADE 7.9.1、QtADS 4.4.1、oneTBB 及 Win7 垫片、FreeType、Eigen 3.4、`bx/bimg/bgfx` 编译源码与预编译 `MotionEngine` SDK）。
2. 将 `mxmotion-next-sdk-win64.zip` 放到仓库根目录或 `.local/` 下（或直接提前解压到 `.local/sdk/`）。
3. 在普通命令行或 PowerShell 中直接运行：

```bat
build.cmd
```

脚本会自动完成以下全部工作：
- 通过 `vswhere` 自动探测本机 VS 2022 `vcvars64.bat`、CMake 与 Ninja（无需手动打开 Native Tools 命令行）；
- 自动检查并解压 `mxmotion-next-sdk-win64.zip` 至 `.local/sdk/`；
- 自动配置 CMake 并行编译 `MxMotion.exe`、`MxExt_MotionNext.dll`、`mMainWidgets.rcc` 与 `MotionLauncher.exe` 到 `build-next/`。

### 常用可选参数

| 命令 | 说明 |
| :--- | :--- |
| `build.cmd` | 默认构建：自动探测预编译库或 `motionengine` 子模块，编译到 `build-next/` |
| `build.cmd --test` | 编译完成后自动执行核心无头与线缆冒烟验收（`m0_next_arch_smoke` + `cable_next_smoke`） |
| `build.cmd --dist` | 编译完成后组装兼顾 Windows 7 SP1 / 10 / 11 的独立发布包 `dist/` |
| `build.cmd --build-engine` | 自动执行 `git submodule update --init` 并从 `motionengine/` 源码编译 `motionengine.dll` 与 `MotionEngine_modal.dll` |
| `build.cmd --sdk-zip D:\path\mxmotion-next-sdk-win64.zip` | 指定自定义位置的便携依赖压缩包 |
| `build.cmd --sdk-url https://.../mxmotion-next-sdk-win64.zip` | 从内网镜像或 Release URL 自动下载便携依赖包 |
| `build.cmd --fetch-bgfx` | 在线拉取锁定提交的 `bx` / `bimg` / `bgfx` 源码至 `.local/bgfx_sdk/` |
| `build.cmd --clean` | 清空构建目录并全量重编 |

> 若开发机已提前部署 `setup_sdk.ps1` 解包后的 `.local/sdk/`，也可直接用 Visual Studio 2022 打开仓库根目录，IDE 将自动识别 [CMakePresets.json](CMakePresets.json) 并直接一键生成。

---

## 二、`motionengine` 双模解析规则（预编译 SDK / 子模块源码）

CMake 依据 `MX_MOTIONENGINE_MODE`（默认 `AUTO`）自动切换：

1. **只带库编译（默认优先用于对外协作开发）**：当 `.local/sdk/MotionEngine/`（或 `third_party/MotionEngine/`）下存在 `motionengine.lib` 与头文件时，CMake 直接链接预编译求解引擎动态库，无需拉取或编译底层引擎源码。
2. **源码联调编译（`--build-engine` 或 `MX_MOTIONENGINE_MODE=SUBMODULE`）**：若拥有 `motionengine` 子模块访问权限，运行 `git submodule update --init --recursive`（或 `build.cmd --build-engine`）即可隔离编译 `motionengine.dll` 与 `MotionEngine_modal.dll`。

---

## 三、维护者如何重新生成便携依赖包 `mxmotion-next-sdk-win64.zip`

当升级 Qt、OpenCASCADE、bgfx 或 `MotionEngine` 后，运行下面一条命令即可自动裁剪并导出新版绿色 SDK（也可通过 `--qt-src`、`--thirdlib-src` 指定来源路径）：

```bat
uv run python tools\export_portable_sdk.py
```

产物将输出至 `.local/sdk/` 与 `.local/mxmotion-next-sdk-win64.zip`。
