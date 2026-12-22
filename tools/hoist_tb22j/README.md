# 吊挂、滑轮组及伸缩臂传力验证

在 Windows 工作站使用相邻的 mxmotion 与 mxmotion-next 工作区。两个 dist 目录分别提供已验证的 MotionLauncher.exe 和本端插件。运行脚本通过 Next 的 tools/trial_capture.py 创建隔离桌面，不需要操作前台窗口。应使用独立的本机复算目录，运行副本不可分发。

本次使用 NumPy 2.5.5、SciPy 1.18.1、cadquery-ocp 8.0.1.1.0。请启用 Python 的 UTF-8 模式并保留断言。PowerShell 在当前目录运行以下命令。HOIST_WORK 应为本轮独立的可写路径，已有同名结果时脚本会停止。

## 复算交付模型

将算例包解压至主版 车辆算例/吊挂与伸缩臂钢丝绳传动，确保其下直接包含 01 至 05 目录及 README.md。复算应在副本中进行，verify.py 与 package.py 会更新数值汇总和同名压缩包。

```powershell
$env:PYTHONUTF8 = '1'
$env:HOIST_WORK = Join-Path $env:LOCALAPPDATA ('HoistCheck-' + [guid]::NewGuid().ToString('N'))
python run_cases.py final01 H01 H02 H03 H04 H05 H06 T01 T02 T03 T04
python refine.py H hht03
python refine.py T half01
python run_cases.py finalV3 V01
python run_cases.py finalV2 V02
foreach ($end in 'main','next') {
    python oracle.py final01 $end
    python oracle.py hht03 $end
}
python verify.py
python package.py
```

run_cases.py 保存版本摘要、输入摘要、程序输出及原始归档。oracle.py 独立积分并核对动力学响应。verify.py 检查工程、时域、通道、吊重响应、伸缩缸力及绳力，并列出双端差异。程序正常完成不代表整车每个通道数值相同，详见 [验收记录](../../specs/012-hoist-tb22j/acceptance.md)。

## 重建工程

- 吊挂和滑轮组可单独生成。依次运行 rig_step.py、hoist.py，在两端用相同的 H01 至 H06 复算。
- T、V 工程依赖本机 车辆算例/TB22J高空作业车爬坡与电液刚柔耦合 下的原始工程和 STEP。依次运行 inspect_step.py、sections.py、routing.py、stand.py、fit.py 和 benches.py，复核截面与间隙并生成传动台架。
- 执行 python bridge_mesh.py 加上原车主版柔性结果文件路径，提取飞臂网格。也可从已交付 V01 的 motionData.autoFlexBodies[0].mesh 取得相同网格并保存为 HOIST_WORK 下的 fly-mesh.json。运行 delivery.py 生成整车的两个副本。整车输入数据由项目持有人在本机提供。
- 生成几何后必须同步重建相应 JSON。STEP 文件带导出时间，不能只替换几何文件。几何结果、整车数据、本机许可与二进制均不纳入源码。
