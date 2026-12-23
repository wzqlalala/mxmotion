# 柔性接触复验 · MxMotion

[判据](spec.md) · [实测记录](acceptance.md) · [实施任务](tasks.md)

## 用交付包复算

1. 从 `F:/MxMotion-柔性接触试用-20261223/01 试用软件/MxSim.Motion_独立试用_20261223_FlexContact.zip` 完整解压到新的可写目录。保持原授权流程，运行 `MotionLauncher.exe`。两版分别解压。
2. 选择 **文件 → 试用练习**。打开 39，编辑 **压头与下片**，核对动作体、基本体、**仅动作体** 采样及 20 N/mm。切换对象、摩擦或采样后按 Esc 取消，重新读取原配置。新建从 **连接与力元 → 接触力** 进入。重命名在模型树处理。
3. 求解 **压合与分离**。在 **运动结果 → 数值监测** 搜索接触对并定位到 0.17 s。对照法向力、压入、最深点位置、两侧模态位移及下片根部基本体反力。分离后力为零，点量无定义。选择全时段并导出 CSV。
4. 对照 40。保持滑台和下片设置，把上片弹性模量从 2060 MPa 调为 4120 MPa 并复算，与 41 比较。另存重开后重新求解，确认运动、柔性绑定和通道恢复。切换工程后检查旧通道已清除。
5. 练习 42 和 43 搜索 **跨中受压线缆**。对比自由节点、沿线分布、停用接触和改变支承刚度的结果。分别检查 N/mm、N/mm² 与步长。详细步骤见《操作手册》10.3.1、16.6.24 和 16.6.25。
6. 额外边界试验在工程副本上进行。将接触侧和采样侧同时交换，比较法向、作用力、压入与位置。改变分析类型、表面拓扑和模态来源，核对实际拒绝原因及没有本次可用归档。界面检查用进程内事件与视口帧缓冲，覆盖 1920×1080、1366×768 和 125% 缩放。

## 独立复核

在本仓根运行。第一个命令用 NumPy 重建相同四面体网格的 4、8、12、16 阶与全阶静态柔度。第二个命令仅用 Python 3.10+ 标准库逐帧检查两个产品的原始导出。也可用主版和 Next 的原生批量回归输出目录作为两个位置参数，替换压缩包参数。

```powershell
python -B -X utf8 tools/trial_engine_checks/check_flex_contact.py docs/examples/measurement
python -B -X utf8 specs/016-flex-contact/verify_exports.py "F:/MxMotion-柔性接触试用-20261223/03 复算数据/完整通道原始导出.zip"
```

第一个命令比较 12 阶和保持段。第二个命令检查各帧、单点力律和储能、力方向、位置空值、作用点高度、保持段支承平衡、线缆点数、法向冲量及双端差异。校验脚本的几何和载荷条件限定于 39 至 43 原始练习。改变工程后，独立计算的条件也要调整。

## 开发与自动回归

只在本工作树的根目录选择规格，不持久化其他会话的选择。

```powershell
$env:SPECIFY_FEATURE_NO_PERSIST = '1'
$env:SPECIFY_FEATURE_DIRECTORY = 'specs/016-flex-contact'
pwsh -NoProfile -File .specify/scripts/powershell/check-prerequisites.ps1 -Json -RequireSpec -RequireTasks -IncludeTasks
```

引擎在独立仓库的 x64 MSVC Release 环境编译。使用开启模态、航空、OpenMP、基础与有限元测试且关闭 SIMD 的现有构建目录。执行前核对源路径和二进制。

```powershell
cmake --build F:/MxMotion-FlexContact-1222/engine --parallel 6
& F:/MxMotion-FlexContact-1222/engine/bin/utest_MOTION_flexible_contact.exe
ctest --test-dir F:/MxMotion-FlexContact-1222/engine -LE integration --output-on-failure -j 4
```

主版的现用宿主来自 20261127 工作区。将工作台源目录、车辆插件和航空模块一起准备，使用当前工作台配套的 SDK。在已有的隔离发布副本执行 `cmake --build F:/MxMotion-FlexContact-1222/classic-release --target MxExt_Motion --parallel 5`。主版沿用原配运行库，独立的接触源随扩展编译。不得将 Next 运行库复制到该目录。

在本工作树完成配套构建后，执行以下回归。使用新输出目录。新旧构建的对象与源码须同版。若采用其他构建目录，在命令中补充 `--build` 和 `--runtime`。

```powershell
python -B -X utf8 tools/trial_engine_checks/run.py --flex-contact --out .local/contact-stop-01
python -B -X utf8 tools/trial_engine_checks/run.py --cables --out .local/contact-cable-01
```

解压试用包后，在隔离桌面设置 `MX_TRIAL_CASE_ROOT` 为解压根的 `docs/examples/measurement`，`MX_TRIAL_CASES` 为 `39,40,41,42,43`，设置以下通用检查变量。在解压根执行 `./MotionLauncher.exe --motion-self-test <输出目录> --measurement-trial --trial-panels`。查看 trial.txt、对象编号 CSV 和 .mxmres。

通用检查变量为 `MX_FLEX_CONTACT_CHECK=1`、`MX_FLEX_CONTACT_EXPORT=1`、`MX_TRIAL_SIZE=1920x1080`、`QT_SCALE_FACTOR=1`。窄窗口设为 `1366x768`，分别复核比例 1 和 1.25。使用独立空输出目录。以求解终止状态、通道、帧数、结果文件及帧时刻作判据。

交付前在两端各自仓库根执行 `uv run tools/build_manual_pdfs.py`。主版功能列表先用 `uv run tools/check_motion_features.py --check` 核对，再运行同一工具的 `--sync` 和 `--check`。对照内外网文档、示例及分发包指纹，保留原启动器和对应的运行库。工作区基线、兼容范围和未验证条件见[验收记录](acceptance.md)。
