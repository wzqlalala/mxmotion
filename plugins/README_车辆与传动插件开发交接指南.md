# 车辆与传动专用模块动态扩展插件开发交接指南

本目录存放 **传动系统专用模块**（`MxExt_Drivetrain`）与 **车辆动力学专用模块**（`MxExt_Vehicle`）两套独立动态扩展插件工程。两套插件均通过公共头文件 SDK [MxWorkbenchPluginSdk.h](../include/MxPluginSdk/MxWorkbenchPluginSdk.h) 与宿主 `MxMotion.exe` 进行纯虚接口通信，**不链接任何宿主内部静态库，不依赖 OCCT、bgfx、Eigen 或 oneTBB**，可随主仓库联编，也可直接拆分拷贝至独立仓库交给外部专业团队单独开发编译。

---

## 1. 交付给外部开发团队的最小文件清单

外部团队开发或维护任一专用模块时，仅需以下三部分即可脱机独立编译与联调：

1. **公共插件 SDK 头文件目录** `include/MxPluginSdk/` 中的 MxWorkbenchPluginSdk.h 和 MxBodyLoadSdk.h（仅依赖 Qt 5.15 `Core`、`Gui`、`Widgets`）；
2. **对应插件源码目录**：`plugins/Drivetrain/` 或 `plugins/Vehicle/`；
3. **运行调试宿主包**：一份已组装的 `dist/` 发布包（将编译产出的 `MxExt_Drivetrain.dll` 或 `MxExt_Vehicle.dll` 拷入 `dist/bin/extensions/` 目录，启动 `MotionLauncher.exe` 或 `bin/MxMotion.exe` 即自动加载；移出该 DLL 即自动卸载对应菜单页签与面板）。

---

## 2. 插件工程标准四层目录结构

每个插件均遵循统一的四层职责划分，新增业务子系统时按同构方式横向扩展：

```text
plugins/
├── Drivetrain/                         # 传动系统专用模块 -> MxExt_Drivetrain.dll
│   ├── CMakeLists.txt                  # 同时支持主工程 add_subdirectory 与外部独立 cmake 构建
│   ├── DrivetrainPluginEntry.cpp       # 插件导出入口 MX_DECLARE_WORKBENCH_PLUGIN
│   ├── Data/
│   │   └── DrivetrainModelStore.{h,cpp}# 按 modelId 隔离的数据存储、快照及 JSON/MXEX 双通道持久化
│   ├── Tree/
│   │   └── DrivetrainTreeContributor.{h,cpp} # 模型树节点（号段 31000..31999）、勾选启停、右键菜单与快捷键
│   ├── Menu/
│   │   └── DrivetrainRibbonModule.{h,cpp}    # 顶部“传动”功能区页签、分组按钮及“文件->导入/导出”菜单
│   └── UI/
│       └── DrivetrainPanels.{h,cpp}    # 齿轮/行星轮系、同步带/滚子链、滚动轴承支承及传递误差 V1.3 参数面板
│
└── Vehicle/                            # 车辆动力学专用模块 -> MxExt_Vehicle.dll
    ├── CMakeLists.txt                  # 同时支持主工程 add_subdirectory 与外部独立 cmake 构建
    ├── VehiclePluginEntry.cpp          # 插件导出入口 MX_DECLARE_WORKBENCH_PLUGIN
    ├── Data/
    │   └── VehicleModelStore.{h,cpp}   # 按 modelId 隔离的数据存储、快照及 JSON/MXEX 双通道持久化
    ├── Tree/
    │   └── VehicleTreeContributor.{h,cpp}    # 模型树节点（号段 32000..32999）、勾选启停、右键菜单与快捷键
    ├── Menu/
    │   └── VehicleRibbonModule.{h,cpp}       # 顶部“车辆”功能区页签、分组按钮及 轮胎参数、道面与单轮试验菜单
    └── UI/
        └── VehiclePanels.{h,cpp}       # 悬架与转向、轮胎和道面、单轮试验及工况面板
```

---

## 3. 独立脱离主工程编译与部署命令

在拥有 MSVC 2022（x64）与 Qt 5.15.2 的开发机上，外部团队可直接对单个插件目录执行独立 CMake 构建：

```powershell
# 示例：独立编译车辆动力学插件 MxExt_Vehicle.dll
cmake -S plugins/Vehicle -B build-vehicle -G Ninja `
      -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_PREFIX_PATH="E:/Qt/5.15.2/msvc2019_64" `
      -DMX_PLUGIN_SDK_DIR="E:/codex/UG/mxmotion-next/include"

cmake --build build-vehicle

# 编译产物位于 build-vehicle/extensions/MxExt_Vehicle.dll
# 退出试验实例后，将插件复制到对应试验包的 bin/extensions/，重启验证
```

---

## 4. `IMxPluginHost` 核心能力与接入约定

| 扩展维度 | 宿主 SDK 接口 | 关键工程规范 |
| :--- | :--- | :--- |
| **功能区与文件菜单** | `ensureRibbonPage`、`addRibbonCommand`、`addFileImportAction`、`addFileExportAction` | 规划中尚未开放的按钮将 `RibbonCommandSpec::isPlanned` 设为 `true`，宿主右上角**隐藏禁用规划功能**会自动联动显隐。 |
| **V1.3 参数面板与拾取器** | `createActionPanel`、`createNumberEdit`、`createBodyPicker`、`createPointPicker`、`createDirectionPicker` | 统一使用宿主工厂创建控件，自动获得动作体红/基本体蓝双色三维表面高亮、圆心/轴心捕捉、全局互斥拾取及面板关闭 `teardown` 清理。 |
| **模型树与原位刷新** | `IMxPluginTreeContributor`、`updatePluginTreeItemInPlace`、`selectPluginTreeItem` | 树类型号段步长 `1000` 严格隔离：传动模块固定使用 `31000..31999`，车辆模块固定使用 `32000..32999`；编辑态更新名称/角标优先调用 `updatePluginTreeItemInPlace` 避免整树重建闪烁。 |
| **双通道工程持久化** | `IMxPluginModelPersistence` | 注册后同时打通 `.motion.json`（顶层 `pluginExtensions.<key>`）与 `.mxcae`（`MXEX` 二进制扩展流）；当 `hasModelData(modelId) == false` 时严格输出 `0` 字节，保持空白工程字节级兼容。 |
| **多体求解器文档联动** | `listMotionBodies`、`listMotionJoints`、`upsertMotionEntity`、`removeMotionEntity` | 插件可将高层行业参数（如齿轮耦合比、轴承非线性衬套、悬架弹簧阻尼或轮胎等效六分力）实时映射写入宿主 `NativeMotionDocument` 参与 DAE 动力学求解。 |
| **撤销重做与诊断日志** | `pushUndoCommand`、`appendLog`、`appendDiagnostic` | 所有新建、修改、重命名、勾选启停与删除操作均须通过快照压入 `pushUndoCommand`，保证 `Ctrl+Z` / `Ctrl+Y` 全链路可逆。 |

---

## 5. 界面与跨系统兼容硬性红线

1. **窄停靠栏与字号规范**：左侧参数停靠栏标准宽度为 `250px`，面板最小宽度须控制在 `<= 248px`；所有可见文本字号必须 `>= 12px`，严禁硬编码 `8px~11px` 小字或写死浅色背景十六进制色值（统一通过 `host->uiTokens()` 取当前主题令牌）。
2. **文案与提示纯净性**：面向用户的按钮标题、标签文本与 `ToolTip` 严禁出现括号 `()` / `（）`、引号 `""` / `“”`、Emoji 符号或任何外部商业竞品名称；所有可点击按钮必须设置非空 `ToolTip`。
3. **Windows 7 / 10 / 11 单包兼容**：MSVC 下保留 `CMakeLists.txt` 中的 `/SUBSYSTEM:WINDOWS,6.00` 链接选项，禁止直接引入 Windows 8+ 专属系统 API 或 WinRT 组件（`vccorlib140.dll`）。


## 6. SDK 101 的行业载荷与测量

接口见 [MxBodyLoadSdk.h](../include/MxPluginSdk/MxBodyLoadSdk.h) 和 [MxWorkbenchPluginSdk.h](../include/MxPluginSdk/MxWorkbenchPluginSdk.h)。宿主在已有虚函数表末尾新增 `registerBodyLoadProvider`、`motionReferenceUsers` 和 `createToolDialog`。旧槽位顺序保持不变。使用新能力的插件要求宿主接口版本至少为 101，保留入口版本检查。配套头文件须同时更新。

1. 在插件初始化时按工程分段名注册长期存活的 `IBodyLoadProvider` 实例。重复注册失败。运行期间不得卸载提供者。车辆示例见 [VehiclePluginEntry.cpp](Vehicle/VehiclePluginEntry.cpp)。
2. 保存时将数据写入 `pluginExtensions.<sectionKey>`。有启用并挂接整机的载荷时写入 `requiresBodyLoads = true`，使缺插件时停止计算并保留问题来源。实体编号在分段内稳定，名称可改。使用 `motionReferenceUsers` 检查删除依赖，变更由宿主撤销栈管理。
3. `prepare(section, false, ...)` 只枚举编辑器可引用的字段与挂接关系。`prepare(section, true, ...)` 在计算前校核参数与绑定，构建本次运行独有的只读载荷对象。单位、变量名、顺序须一致。更新 `physicalInputs` 时保留所有影响运动方程的参数、引用及启用状态，剔除名称与台架视图设置。
4. `IBodyLoadLaw::evaluate` 在计算线程内读取本次试算的时间、初始和当前质心、世界系速度与角速度、初始到当前的相对转动四元数。长度为 mm，角速度为 rad/s，四元数顺序为 w、x、y、z。返回世界系作用点 mm、力 N、作用点处力矩 N·mm 和按字段顺序排列的有限数值。宿主负责移轴、单位转换和数值微分。重复试算、差分扰动及步长回退不得推进历史，禁止读取窗口或实时修改模型。超出计算域时返回 false 并写出物理原因。
5. 接受结果帧后，统一测量通道会记录各分量。以一号轮胎为例，数值监视和结果函数可读 `TY1_Fz`，反馈到载荷时用 `prev(TY1_Fz,0[N])` 指明首值。试验台和整机调用[同一计算实现](Vehicle/Physics/TireDynamics.cpp)，对标时须对齐轮心、参考点、初始压缩量、速度和道面。
6. 验证时依次执行 `tire_model_check` 和 `measurement_smoke`。核对独立模型与整机反力、步长减半、道面边界、离地、台架参数采用与撤销、旧记录及工程重开。静态线性夹具压缩 10 mm，刚度取 100 和 200 N/mm，对应 1000 和 2000 N。
