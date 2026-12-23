# MxMotion 试用功能回归

在仓库根目录用 PowerShell 运行。需要已编译的 lite-occ Release 工程以及配套 Windows 运行目录。下面命令中的 Python 也可用 `uv run --no-project python` 调用。为区分多次运行，输出目录须使用新路径。

## 柔性接触

在已编译的 Release 工作区运行。指定构建目录和同版运行目录时，分别使用 `--build`、`--runtime`。使用内网源码目录时，工具会从 `src/Extensions/Motion` 定位相同的源码。请在编译该目录后运行。

```powershell
python -B -X utf8 tools/trial_engine_checks/run.py --flex-contact --out .local/flex-contact-check
python -B -X utf8 tools/trial_engine_checks/check_flex_contact.py docs/examples/measurement
```

第一项复用已编译的求解对象，以练习 40 和 43 核对中止、有效时段、重算和停用，另验练习 40 的分离点。完整求解应有 2801 帧。第二项使用 NumPy 重建练习 39 至 41 的静态柔度，在 12 阶处与 0.17 s 的法向力、压入和位移对照。实际 CAD 拾取、工程归档、时程和界面回放由工作台练习另验。

## 求解与结构交换

```powershell
python -B -X utf8 tools/trial_engine_checks/run.py --out .local/engine-check
uv run --no-project --python 3.12 --with pyNastran==1.4.1 --with "scipy<1.16" python -X utf8 tools/check_flex_deck.py .local/engine-check
uv run --no-project --python 3.12 --with pyNastran==1.4.1 --with "scipy<1.16" python -X utf8 tools/trial_engine_checks/beam_response.py .local/engine-check
```

- `--build` 默认指向 `.local/base-ws-20261127/build-base-gui`，可指定其他 MSVC x64 Ninja Release 构建目录。先按工程构建流程重编 MxExt_Motion，确保头文件和所有对象同步。
- `--runtime` 默认从 `dist/bin` 查找 Qt 等依赖。两个引擎 DLL 使用当前构建的 Release 版本，并与产品内嵌 SDK 校对 SHA-256。
- `--examples` 默认读取 `docs/examples/measurement`。测试只编译入口和所需的 Qt 元对象，链接本端求解器、模型和曲线对象。输出保存在指定目录，含 `results.log`、重新打开的载荷工程、模态坐标及结构交换文件。
- 练习使用给定质量属性和内嵌网格。检查跨对象载荷、反馈时序、单位、正常退锁、超时、额外的机械锁止、用户中止、动力学及运动学事件采样、摩擦、控制、作动器和空间机构。
- 四种阻尼练习与一组默认瑞利阻尼各验证 1,601 帧，频率截断为 1,200 Hz。另在梁副本中取消截断并使用非连续节点 ID，导出 BDF 与 INP，独立检查网格、材料、接口和四阶固有频率。
- `beam_response.py` 以导出的 BDF 重组刚度和质量矩阵，按线性化隐式欧拉与试用版的步中点采样、约束投影规则检查完整响应。可通过 `--step-start` 传入旧的步首采样 CSV 目录做同模型对照。此项验证离散方程，不替代步长收敛检查。
- 旧工程解析单独检查 v1 纯刚体工程与外层曲线请求。真实几何导入和桌面交互另行验证。

## 线缆、滑轮与阻尼

```powershell
python -B -X utf8 tools/trial_engine_checks/run.py --cables --out .local/cable-check
```

- 单轮及串联滑轮按包角、相对滑动速度、各跨张力、输入功率与轮轴反力交叉检查。正反向滑移、整体随动、无摩擦、松弛和预载须分开运行。
- 预弯索对比刚体运动前后内能、内力、差分切线和阻尼耗散。直线试件核对两端预张力、横移剪力与端矩、整段力矩平衡、不等距夹具以及随动夹具。
- 以等截面条带复核强弱轴、扭矩、首尾截面尺寸和回放朝向。直接输入刚度的模型不从显示直径推断强度。
- 对直线、圆弧、拱线和反向弯曲分别检查限制、网格收敛、位置与弯曲检查表。导出测试在新输出目录中修改临时 CSV 并核对失效保护。
- 用独立刚体三角网格检查公共边、薄壁、内外角、静止压入、摩擦反向、阻尼过渡、反力冲量和质量变化。真实几何绑定另在工作台回归中复核。

## 从试用包复核工作台

下列命令在已解压并按使用许可完成配置的程序目录上运行。示例使用 dist，可换成独立解压路径。界面测试在独立桌面投递 Qt 事件，不使用当前桌面鼠标。第一个命令打开全部 23 份工程，随后检查修改、重开、撤销与重做、结果归档和导出。专项面板和场景检查包含相同工程，计数有交集。场景检查默认遍历 23 份随包练习，--cases 可限定编号。02 至 07、11 至 13 和 15 在动画面板逐项检查中间帧、实际终时和存档帧数，超时的 03 只回放已保存的部分。

```powershell
python -B -X utf8 tools/run_measurement_trial.py dist .local/trial-all --launcher --timeout 600
python -B -X utf8 tools/run_measurement_trial.py dist .local/trial-ui --launcher --panels --cases 01,02,05,08,09,10,14,16,17,18,19,20,21,22,23 --timeout 600
python -B -X utf8 tools/run_measurement_trial.py dist .local/trial-scenes --launcher --scenes --timeout 600
python -B -X utf8 tools/run_measurement_trial.py dist .local/trial-monitor --launcher --monitor --timeout 600
python -B -X utf8 tools/run_measurement_trial.py dist .local/trial-desktop --launcher --tender --timeout 600
```

检查前四个目录内的 trial.txt 和最后一个目录内的 swarm_smoke_report.txt。数值监测专项默认使用练习 01，需在新进程内先定位再首次创建监测窗。核对方案切换、单位与选中行、区间及单帧导出、试验表回读、极值定位、长时程频谱和带标注的报告截图。可通过 MX_TRIAL_SIZE 指定物理分辨率（如 1366x768），再用 QT_SCALE_FACTOR 指定缩放比例。不要与 --panels、--scenes 或 --tender 同时使用。

建议额外复核 1366×768 窗口、1920×1080 下的 125% 和 150% 缩放以及 2560×1440 下的 200% 缩放。窗口物理像素与指定值相差不得超过 1。练习 08、18、22 的投影测试用窗口的实际缩放反推点击位置，检查装配、旋转中心、平移方向、球心和曲面点。练习 14 对照轮毂外压盖端面圆心 (0, −83.85, 315) mm 和负 Y 法向。16、20 在平面上核对实际命中对象。

练习 01 通过面板输入验证力、力矩的输入隔离与切换，测量分量写入与重开，N 与 kN 往返。练习 05 检验作动指令、回车、失去焦点和切换控制模式。练习 19 对照局部延时、全局最早时刻、事件与动作编号，解锁起始指令 0 mm、目标 65 mm，收回时刻 2.2 s。

独立分发包由 tools/package_measurement_trial.py 读取 dist/bin、两本手册及 docs/examples 生成，不包含许可文件和用户配置。通过 --bin 指定同一套扩展及引擎动态库。打包后检查压缩文件内各 DLL 的 SHA-256，并从新目录运行回归。

## 几何、运动学与结果独立核对

```powershell
python -B -X utf8 tools/trial_engine_checks/run.py --mechanisms --out .local/mechanisms
python -B -X utf8 tools/trial_engine_checks/run.py --geometry --out .local/geometry
uv run --no-project --python 3.12 --with pyNastran==1.4.1 --with "scipy<1.16" python -X utf8 tools/check_flex_deck.py .local/trial-ui sleeves-board
python -B -X utf8 tools/trial_engine_checks/check_sweep.py .local/geometry envelope
python -B -X utf8 tools/trial_engine_checks/check_sweep.py .local/trial-ui fourbar --contacts
python -B -X utf8 tools/trial_engine_checks/check_sweep.py .local/trial-ui sealed --sealed --contacts
python -B -X utf8 tools/trial_engine_checks/test_sweep_topology.py
python -B -X utf8 tools/trial_engine_checks/check_spatial_study.py .local/trial-all
python -B -X utf8 tools/trial_engine_checks/check_annotations.py .local/trial-all
python -B -X utf8 tools/trial_engine_checks/check_rolling.py .local/trial-ui .local/trial-scenes
```

- --mechanisms 使用本地典型工业算例库中的 backhoe-bucket-4bar-opt.motion.json 和机电液算例中的 gear-rack-hydraulic-motor.motion.json。两份行业模型在开发仓库维护。按给定质量和运动学定义计算，不依赖界面装配。C02.csv 共 221 帧，通过三角形余弦定理独立复核传动角及 55° 限值。使用 02 的独立副本关闭时序、移除传感器，设置主铰正负 960° 和滑块 −10 mm。逐帧及仅刷新首、中、末帧两种方式均核对运动副的坐标、速度和单位，详见 joint-*-stride-*.csv。还核对五类规定运动的单位、参数重命名、驱动反力、耦合副、分端读数及重复节点。
- --geometry 验证轨迹圆弧、随体参考、扫掠中间姿态与应力峰值。check_sweep.py 复读体积、三角网格和边界，默认保留边角接触。sealed 检查启用封合后结果。 --contacts 另核对接触记录的坐标、方向和实际结构。几何回归枚举 255 种非空顶点邻域，拒绝重叠、越界和重复实体块，并验证失败后无残留几何。
- check_spatial_study.py 对照闭环几何与 201 个目标点。check_annotations.py 检查标尺端点、载荷与伸缩轴，--reference 可传入另一端导出目录。check_rolling.py 使用工程内的真实高程重建接触载荷，--other 可对照另一组导出。两者均支持 --out 指定输出位置。
- 运动学验证区分质心、驱动点、标记点与副的 I、J 端。22 号在 201 帧逐一校验 35 组向量与锚点。运动学量按当帧提交，求解阶段的临时迭代值不并入结果。

## 与外部模态结果逐阶核对

优先使用专项面板导出目录，包含 beam-modes.bdf、beam-modes.inp、beam-modes.txt、beam-modes.csv、sleeves-board.bdf、sleeves-board.inp、sleeves-board.csv、sleeves-modes.csv。悬臂的界面导出版本用 1 至 28 号节点，截断频率为 1,200 Hz。另有求解回归版本使用从 12345 开始的非连续节点号，不限频率。两组输出分别核对，切勿交叉匹配 BDF 和 OP2。

外部模型采用相同 BDF，分别保存为 beam/beam.bdf、shaft/shaft.bdf。求解后在对应目录保留同名 F06 和 OP2 文件。核对工具仅读取文件，不调用外部求解器。

~~~powershell
uv run --no-project --python 3.12 --with pyNastran==1.4.1 --with "scipy<1.16" python tools/check_flex_deck.py .local/modal-input --external .local/modal-output --csv .local/modal-check.csv
~~~

按 BDF 的 EIGRL 与 INP 的 *FREQUENCY 对照请求阶数和可选截断频率。独立矩阵解按同一频率范围筛选频率和振型列。运行下列测试覆盖不截断、指定上限、实际截断、频段为空及不一致输入。

~~~powershell
uv run --no-project --python 3.12 --with pyNastran==1.4.1 --with "scipy<1.16" python -B -X utf8 tools/trial_engine_checks/test_frequency_cards.py .local/trial-ui
~~~

逐字节核对输入，按节点号对齐三向平移分量，剔除约束自由度后，计算质量加权模态置信准则、归一化分量差和特征方程相对残差。两例均直接读取工作台振型表。模态重根需要比较模态子空间。

## 旧例真实导入与求解

```powershell
python -B -X utf8 tools/trial_engine_checks/legacy.py --list
python -B -X utf8 tools/trial_engine_checks/legacy.py --app dist --only 01,05,ug --out .local/legacy-sample
python -B -X utf8 tools/trial_engine_checks/legacy.py --app dist --out .local/legacy-all
```

`--app` 指向包含 `bin/MxMotion.exe` 的已部署目录。脚本使用程序和模型的独立工作副本，每例启动一个隔离桌面。原始目录只读。每个编号目录中的 `legacy.txt` 记录实际求解时长、步长、帧数或失败原因，汇总逐例追加到 `results.jsonl`。单例默认超时 240 秒，可通过 `--timeout` 调整。命令以非零退出码报告失败、缺文件或超时。

`--only` 接受逗号分隔的两位编号、路径片段或组名。编号按实际文件列表生成，复跑前先核对 `--list`。全部运行会复制配套文件，需预留数 GB 工作空间。

| 分组 | 输入与验证范围 |
| --- | --- |
| examples | 旧版 .mxmotion 直接导入。转子校核质量或终帧转角，独立梁检查柔性体，模态工程检查四阶及一阶频率 |
| zip | 在工作区解包，加载首个运动 JSON 和配套资源，按原时长求解 |
| templates | JSON 模板原样导入，缺失的外部模型或资源按实际情况报告 |
| ug | 悬臂梁和闭链四杆自动柔性体及 MNF，全时长检查柔性体和结果帧 |
| industry | 九类行业工程。保留原步长，静力不截断。包含自动柔性体、MNF、接触或超过 25 个运动体时，终时上限为 8 × max(原步长，10⁻⁵ s)，其余为 16 × max(原步长，10⁻⁵ s)。使用 `--full` 取消终时上限 |

每次调用真实界面导入、实际方案准备与引擎求解，检查完整终止和各帧位姿有限性。行业短时通过只表明指定时段内完成积分。旧例脚本不判定渲染、曲线可见性或面板交互。
