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

## Base GUI 分支同步约定

- `base` 分支专门存放内网纯净版 `RebuildGUI` 基座代码（位于仓库根下的 `GUI/` 目录）；当前开发主分支 `lite-occ` 已记录对 `base` 的合并基线，仅保留 21 个通用工作台扩展宿主文件改动与 `GUI/src/Extensions/Motion/` 插件目录（旧版独立 OCC 快照留存于 `lite-occ-archive` 分支）。
- 后续内网更新 GUI 时：切换到 `base` 分支，用新版 `RebuildGUI` 内容覆盖 `GUI/`（若解压目录含残留 `.git` 文本指针文件需先删除 `GUI/.git`，或直接运行 `tools\sync-base-gui.cmd <新版RebuildGUI路径>`），提交后切回 `lite-occ` 执行 `git merge base` 即可三方合并。
