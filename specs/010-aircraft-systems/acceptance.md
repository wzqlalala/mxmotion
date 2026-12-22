# 主版航空系统试验验收

2026-12-22　主版 lite-occ　交付版本 20261222 Aircraft2

[需求](spec.md) · [实施方案](plan.md) · [任务](tasks.md) · [复验](quickstart.md) · [装配实操与回放](../003-advanced-assembly-mates/acceptance.md)

## 运行范围

主版沿用 Cable2 的宿主和运行库。独立求解器工作树为 E:/codex/UG/motionengine-aircraft，基于 1a9a851 的 feat/aircraft。通用引擎子模块和并行开发的线缆功能未随航空代码切换。主版通过静态库引用航空模块，内网源码包带同一版源文件。引擎提交工作由对应工作树管理，本次未切换分支或推送。

本地复验根目录为 D:/MxAircraftSystems。以下相对日志和截图均位于该目录。所有桌面回归均使用隔离桌面、实际启动器、Qt 事件和原生截图。主机为 Windows 10 IoT 企业版 LTSC。Win7 SP1 x64 与 Win11 验收限于依赖清单和 PE 导入检查，尚未经两种系统实机验证。

## 按需求核对

| 需求与判据 | 实现与验证 | 实测或拒绝结果 |
| --- | --- | --- |
| US1 · FR-001/010 · SC-001 | AircraftAssembly、TrialAircraftSystemsData 和装配编辑器。test.log、releaseSystem2/systems.txt 及 gear.png | 三种构型与 1、2、4、6 轮共 12 组，另含四支承。128 项输入往返，七类表格检查。重名、悬空、数据量纲错误、重复参数轴和无效几何拒绝，应用、撤销、重做、另存重开均通过 |
| US2 · FR-002 · SC-002 | TrialAircraftSystemsRig。从外筒伸缩副到轮架、轮轴、几何核对和副本重开。releaseRig2、releaseActual2 | 公共装配 65 个实体，六轮半径 460 mm。真实装配识别 6 个固定轮和 8 个驱动，在副本中另建试验边界。拒绝断接、重复与已存在输出。源工程和 STEP 摘要不变 |
| US4 · FR-003 · SC-003 | AircraftOleo、AircraftExtension 和 NativeAircraftStruts。test.log、hyd-research/gas_oracle.log、完整引擎 utest_MOTION_aircraft | 双气室压力连续、实测表插值、卸压、摩擦和止挡，机构力臂与切线测试通过。独立力律光滑段有限差分最大相对误差 1.7822315×10⁻⁷。气体功解析 15 923.804525 J，积分 15 923.804498 J |
| US4 · FR-005 · SC-003 | AircraftActuator，hyd-research/hyd_meterout.log、hyd_stall.log、releaseSystem2/Hydraulics.png | 伸出放下行程 2.44503385 s，缩回收起行程 3.35437630 s。两次能量余额绝对值均小于 4×10⁻⁹ J。2 MPa 低压示例在约 79.514° 停滞。开门、解锁、行程、锁定与关门分别计时，失压或解锁不足保留有效结果 |
| US3 · FR-004/006 · SC-004 | AircraftDynamics 的轮胎接地、转向架、制动压力和转向自由间隙，tests/SystemsTests.cpp | 默认静配平残差比 7.46×10⁻¹²。核对逐轴时差、无接地、制动卸压与恢复、左右轮差异、摩擦圆、镜像转向、冲量及步长。另用独立脚本验证十四轮的同帧法向力和三根支柱的分力 |
| US5 · FR-007 · SC-005 | 接口振型、安装口挠度和传递力，tests/SystemsTests.cpp | 7 Hz 对照得 6.99999991 Hz，静挠度和刚性极限通过。模态质量、阻尼和各口参与系数随方案重开 |
| US5 · FR-008 · SC-005 | 操纵记录、姿态、升沉和双角运动甲板、释放及动态后倾，test.log、releaseSystem2/Airframe.png | 自由落体、对称操纵、平甲板极限、预载释放和接地先后通过。10 s 起飞工况在 6.3926 s 前支承卸载、7.3238 s 全部离地。后倾工况核对卸载与停止角先后 |
| US6 · FR-009/010 · SC-006 | 批算、曲线、事件、表格、结果失效与事务，releaseSystem2 下的 batch、partial、航空试验结果、grid.png、compare.png | 两轴四工况与单算逐行一致。坏点保留原因，已完成的工况可读，取消有明确状态。整组导出和输入重读通过。15 份系统方案共 23 组输入，12 份起落架模板和 4 份 CSV 通过回读 |
| US6 · FR-012 · SC-008 | VehicleSchematic、车辆扩展、航空试验和装配试验。releaseDiagrams2、releaseDiagramsSmall2、releaseScenes2、vehicle-final.log | 两类轮胎、六种道面、反向、离地、文件空缺、单位错误、滚动和取消通过。自由半径 325 mm、中心高 315 mm、刚度 235 N/mm 时压缩 10 mm、静载 2 350 N。300 mm 时离地 15 mm。18 mm 和 1.8 cm 一致，错误单位撤下旧值。航空正峰和负坑切换可见 |
| US6 · FR-011 · SC-007 | 解压发行物、独立 SDK、主版、手册与内容复核，见下文 | 97 项完整引擎基础测试、独立库 2 项、主版 436 项、面板 211 项及指定场景 16 项通过。兼容性实机范围见本页首节 |

## 轮胎和道面

车辆面板保留上方视图和底部操作区。航空试验参数组共用图示，短屏保留三行常用参数。1366×768 下停靠栏宽 280，车辆轮胎、道面图幅分别为 268×182 和 268×156，航空轮胎和道面图高为 143。1920×1200 时航空两图高度分别恢复 182、156。检查滚至末项、恢复轴向与取消不写回工程。轮胎示意的力箭头表示正向。几何纵剖面为特定横向位置的实际采样，竖向可独立缩放。

车辆练习 14 从 100 N/mm 切到 120 N/mm，面板读数为 1 200 N，撤销和重做通过。23 的 601 帧中法向力约从 1 499.883 N 变为 3 899.695 N 再回到 1 499.883 N。正弦剖面幅值 18 mm、波长 1 000 mm，换算、预览和 965 点回读见 releaseScenes2/trial.txt。航空试验上方支持切换机轮、接地系和侧视、正视或单侧道面剖面。

## 六轮落震重算

公共输入在 docs/examples/aircraft/systems，16 号原装配和 17 号落震台分别随附 STEP。三维副本有 10 个运动体、9 个运动副和 6 路独立轮地接触。初始净空 30 mm、向下 1.5 m/s，外筒含配重 5 600 kg、内筒 95 kg、轮架 180 kg、各轮 85 kg。单轮刚度 1 600 N/mm，初充绝压 3 MPa。轴向导向与支柱作用分开。试验时长 0.4 s，步长 0.5 ms。

| 输入 | 压缩峰值 | 绝压峰值 | 外发范围 |
| --- | --- | --- | --- |
| 练习装配 | 291.542183188 mm | 7.316860964 MPa | 安装目录与独立航空算例包 |
| A380 单侧收架几何 | 291.542116709 mm | 7.316845720 MPa | 仅本地 航空算例/A380_六轮落震台_实算 |

两者分别搬移副本、打开重算。各自 801 帧的 loads.csv 与 reopened.csv 逐字节一致。对比发行物复算与留档副本时，去除 STEP 文件头时间及其影响的摘要后，STEP DATA 与工程数值相同。压缩峰时为 0.3375 s。支柱轴力为采样时刻四个分量之和，轮地通道取输出区间峰值。每行六轮峰值之和只作区间合力上界。真实几何只确定几何关系。质量、惯量、轮地形式与支柱数据是教学条件，未用于实机性能判定。

## 解压与命令

1. 完整引擎在 D:/MxAircraftWork/core 运行 `ctest --test-dir D:/MxAircraftWork/core -LE integration -j 4 --output-on-failure`，见 all2.log。独立 SDK 从发行 ZIP 解压后按 aircraft/README.md 的 CMake 命令构建并执行 CTest。另用 MSVC 14.44、/MD、C++14 调用附带的静态库和示例，4 组各 401 行 363 列。该调用未配置机身振型。见 prod/checkSDK.log，最终 SDK 与该次测试 SDK 的 24 个文件内容相同。
2. 主版解压至 standalone2，运行 `python tools/run_measurement_trial.py <解压目录> <独立输出目录> --launcher`。默认检查见 releaseSmoke2，附加 --panels 见 releasePanels2。--scenes --cases 08,14,15,23 见 releaseScenes2。每次都检查 trial.txt 的通过数和失败数。不会以进程返回码代替验收。
3. 另外设置 MX_AIRCRAFT_TEST=1，基础 11 组及改参、反门序、超时、三维支柱、完成与中止报告通过。用 `python tools/trial_engine_checks/check_aircraft_outputs.py <输出目录>` 复核，见 releaseAir2-verify.log。清除该变量后设置 MX_AIRCRAFT_SYSTEMS_TEST=1 及 MX_FLEET_CHECK_EXAMPLES 指向解压包的系统示例目录，见 releaseSystem2。加设 MX_TEST_DIAGRAMS=1、MX_TRIAL_SIZE=1366x768 或 1920x1200 运行图示检查。
4. 单独设置 MX_AIRCRAFT_SYSTEMS_TEST=1、MX_FLEET_RIG_UI=1、MX_AIRCRAFT_RIG_FILE 为原装配绝对路径。两次分别使用 16 和本地六轮工程。用 `python tools/trial_engine_checks/check_aircraft_systems.py <系统目录> --rig <台架检查目录>` 核对交付方案、清单、几何绑定、质量、初态、重力、压力、时间和每帧分力。
5. 在 Cable2 基线和首次航空构建均复现练习 32 的测试分支缺失，旧测试对自由端尝试读取驱动且未改变参数。仅补测试，15 mm 弯曲限值改成 30 mm。逐帧要求弯曲半径保持不变且利用率按新限值更新。case32post 10 项通过。两次包间差异仅外网测试所在的主 DLL，内网另含该测试源码和清单。原有模型与线缆求解未修改。
6. 航空报告用界面点击导出整组。在 12、16 m/s 与 20、35 mm 四个组合下各 401 帧 366 列，模态质量 5 200 kg，频率 7 Hz，阻尼 0.05，机头、左翼、右翼参与系数 0、1、1。对照独立脚本 prod/report.py 逐行回读，十四轮法向力之和及支柱分力最大绝对差分别小于 1.2×10⁻¹⁰ N 和 1.2×10⁻¹¹ N。四组报告和重算目录中 19 个输入及输出文件相同。编号 04 的机头系数原值为 −0.25，两份手册与实操说明均标明差异。
7. 手册在项目根目录执行 `uv run tools/build_manual_pdfs.py`。操作手册 154 个 PDF 页，设计手册 46 个 PDF 页。manual-audit2.log、tmp/pdfs 记录中文、图片、表格、双向跳转与算例链接。操作手册 16.6.6、16.8 及设计手册 10.11.2、10.14 已同步。外网 docs 仅保留两本 PDF 与 examples，内网附源文和插图。

## 发布清单

| 文件 | 项数 | SHA-256 |
| --- | --- | --- |
| dist/MxSim.Motion_独立试用_20261222_Aircraft2.zip | 3 349 | 18e5236da5878f34bfe28aa84edc11b5bec5f43bb1718ec4c6a266fcc8bb46e2 |
| 内网/MxExt_Motion_20261222_Aircraft2.zip | 3 059 | 95f09af1ad5a3424d28f94c7b34113535e6f2b7b12259ab9b8169cdaeeb51823 |
| 内网/MotionEngine_aircraft_20261222_Aircraft2.zip | 24 | a683353a46d666d27f5b0094ac2ec12470dcf58a184141df5f1a42caaac8cbd3 |
| docs/examples/aircraft.zip | 52 | 8b4808f20ca53274a96f0a15c35eaa2853ac2f92e0f80732406c8e85a1992184 |
| 滑行越障_四工况_20261222.zip | 24 | 292e36dd53958b875008576af593cb73a0968738f704a42dd1df6fac19c26c5a |
| 工作区 对外交付/MxMotion_主版试用与实操_20261222.zip | 3 400 | b859b6b91838fd2cb8171346d0095da4712126e1544dd7f88d483a68eba5e2cf |

原始外网基线 SHA-256 为 ea3e2b61182ffb7f9c6d9e13f7e0dbd3dfbd9be9ca6196f9dd0c65708e0235a7，首次对比使用原 ZIP。原包移离 dist 后，以首轮差异、原解压件和文件摘要复原 3 311 个条目用于第二轮内容比较，未重新投放旧包。新增 38 个系统算例文件，更新两个插件、两本手册各两份、航空压缩包及总说明。其余 3 303 个条目内容一致，未移除文件。见 prod/compare1.json、compare-final.json 和 deploy2.log。

保留静态启动器，PE 导入只有 kernel32、shell32 和 user32。两个插件均无新增动态依赖。保留 MSVC 运行库 10 项、双目录 41 个 Win7 UCRT、TBB 转接、OpenGL 路由与匹配的引擎动态库。未打包客户许可、缓存或私人模型。部署时保留被占用的旧手册到 .local/old_locked_bins，未停止用户程序。临时许可联接均已解除。

对外交付合包将独立主版的 3 349 个文件逐个比对，并增加 51 个演练文件。开始试用.html 可离线选择 11 种面板状态和 12 种通道、按时间读数并导出当前四条曲线。检查 8 种视口、15 处录像跳转、输出 401 行四列数据、无网络请求。对实际交付 ZIP 再次解压，kit-four、kit-piston、kit-flight 分别通过 7、7、2 项。

## 边界

本版是给定需求范围内的独立航空试验功能。飞行是气动导数模型，机身弹性为小变形模态叠加，三种机架构型为等效传动与支承，三维落震为球面与台面垂直接触，液压为专用门锁与双腔作动。仍需用户的试验数据进行标定。未验证特定外部软件的全版本、专有格式、全部流程等价或适航用途。
