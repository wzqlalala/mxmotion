# MxMotion 协作约定

## 提交与注释

- Git 提交标题和正文使用中文，允许保留 `fix:`、`feat:` 等约定前缀。
- 新增或随代码修改更新的注释优先使用中文。代码标识符和标准技术术语沿用项目惯例。

## 界面与渲染校验

- 默认在后台执行界面、渲染和截图回归。使用 `ctest --test-dir build-desktop -L desktop --output-on-failure` 或对应的 `MxMotion.exe --motion-self-test` / `--*-smoke` 入口。
- 界面截图用 `QWidget::grab()`，三维渲染截图用真实 OpenGL 帧缓冲 `grabFramebuffer()`。在测试进程内投递 Qt 事件，避免操作前台鼠标、键盘或窗口焦点。
- 若某项检查依赖真实前台交互，先说明需要在前台验证的具体行为。

## 手册与架构文档同步更新规范（强制）

- 多体工作台核心文档位于 `docs/MxSim_Motion_操作手册.md` 与 `docs/MxSim_Motion_设计手册.md`（外网发布副本位于 `dist/docs/`，内网交付副本位于 `内网/MxExt_Motion_*/docs/`）。
- 后续开发中凡涉及多体与机电液功能的修改、交互调整、规划功能启用或新功能新增，**必须在同一次变更中同步更新《操作手册》与《设计手册》对应章节及功能对照清单**，并将最新文档同步至 `dist/docs/` 与内网交付包。
- 两份手册均以 Markdown 为源文件。定稿后在仓库根目录运行 `uv run tools/build_manual_pdfs.py`，使用本机 Edge 或 Chrome 生成 `docs/` 下同名 PDF。发布时同时更新内外网目录和压缩包中的 Markdown、PDF、配图及引用的算例。核对目录跳转、中文字体、表格和插图分页。
- 客户文档使用与发布版一致的菜单名称、技术术语及单位。操作手册给出步骤、条件及结果判据，设计手册说明组件职责、数据流、接口及适用边界。界面名称可用粗体标识，双引号仅用于必要引文或语法。开发讨论、调试过程和方案变更记录另行维护。
- **严禁出现竞品与内部开发术语**：面向用户的界面文案、提示信息及两份手册（含配图与算例说明）中**严禁提及任何竞品名称**（如 `Adams`、`RecurDyn`、`SIMPACK` 等），也不要暴露内部架构代号（如“Base 工作台”“底座”）。
- **`dist/docs/` 发布纯净性**：外发目录 `dist/docs/` 仅保留 `MxSim_Motion_操作手册.pdf`、`MxSim_Motion_设计手册.pdf` 及 `examples/` 示例目录，不得混入 `.md` 源文件、过程草稿或内部校验记录。

## 多线并行、进程保护与后台任务纪律

- **多线任务避让**：当用户提示有并行分线任务正在修改或准备提交/推送时，立即暂停对受跟踪源码及 `dist/` 的写入；恢复执行前先只读检查 `git status -sb` 与子模块（如 `motionengine`）状态，默认不暂存子模块改动、不擅自执行 `git push`。
- **严禁强杀交互进程**：部署更新 `dist/bin/` 时，绝不能终止用户正在前台或后台交互运行的 `MxMotion.exe`。若目标 `.exe`/`.dll` 被占用（`WinError 32`），在同一磁盘卷下将旧文件原子重命名移入 `.local/old_locked_bins/` 后再拷入新文件。
- **后台诊断任务清理**：凡被转入后台的 `run_command` 诊断/反汇编脚本，一旦已读取所需日志或本轮排查结束，必须在结束回合前通过 `manage_task(Action="kill")` 显式终止，禁止遗留孤儿任务在界面持续转圈。

## Windows 7 / 10 / 11 发布包（`dist/`）兼容红线

- 维护或重打包 `dist/` 时，必须保持一套包同时兼容 Win7 SP1 x64、Win10 与 Win11（详见全局 `mxsim-win-compat-packaging` 技能）：
  1. 保留静态 `/MT` 编译的 `MotionLauncher.exe`（自动剥离 `:Zone.Identifier` 防 Win11 `0xc0e90002` 拦截，并自建 `LogFiles`/`ConfigFiles`/`Setting`/`WorkingDir`）；
  2. `dist/bin` 随包携带与编译器匹配的 MSVC `14.44+` 运行库（`msvcp140*.dll`、`vcruntime140*.dll`、`concrt140.dll`、`vcomp140.dll`，不带未使用的 `vccorlib140.dll`）；
  3. Win7 App-Local UCRT 必须取自 `Windows Kits\10\Redist\ucrt\DLLs\x64`（`10.0.10240.16384` 共 41 个 DLL，同步放 `dist/bin` 与 `dist/bin/mxlibi`），严禁误用 `10.0.26100.0` 等新版 SDK `bin` 下的 46 个转发器（含 Win8+ API）；
  4. 保留 `tbb12.dll` + `tbb_k32.dll`（`tools/win7_tbb_shim`）与 `opengl32.dll` 软硬路由层 + `opengl32sw.dll`（`tools/win7_gl_router`）。

## Base GUI 分支同步约定

- `base` 分支专门存放内网纯净版 `RebuildGUI` 基座代码（位于仓库根下的 `GUI/` 目录）；当前开发主分支 `lite-occ` 已记录对 `base` 的合并基线，仅保留 21 个通用工作台扩展宿主文件改动与 `GUI/src/Extensions/Motion/` 插件目录（旧版独立 OCC 快照留存于 `lite-occ-archive` 分支）。
- 后续内网更新 GUI 时：切换到 `base` 分支，用新版 `RebuildGUI` 内容覆盖 `GUI/`（若解压目录含残留 `.git` 文本指针文件需先删除 `GUI/.git`，或直接运行 `tools\sync-base-gui.cmd <新版RebuildGUI路径>`），提交后切回 `lite-occ` 执行 `git merge base` 即可三方合并。
