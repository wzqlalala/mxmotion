# 航空专项复验

## 试用入口

1. 解压主版完整包，按现有使用许可启动 `MotionLauncher.exe`。不从其他安装复制旧版插件。新建多体动力学工程。
2. 选 **航空 → 落震 → 载入方案**，初始目录应为 `docs/examples/aircraft`，默认文件筛选为航空方案。载入 **03 主支柱落震**，点 **计算**。记录轮载峰值和时间、最大行程、阻尼摩擦耗能。使用 **示功图**，分别查看压缩与回弹。
3. 关闭结果窗，保持其他条件，把下沉速度从 2 m/s 调为 2.25 m/s，复算并勾选 **对比上次**。比较两处局部峰以及对应的时刻。在曲线与采样表间切换，导出 CSV 和报告。故障例 11 保留到 2.8 s 的记录。
4. 从 **主页 → 导入运动数据** 打开 **12 三维落震与支柱安装.motion.json**。与同名 STEP 放在同一目录。双击 **力元 → 主起落架支柱** 检查上下安装点。保留已有支柱，直接求解。定位到 0.064 s 和 0.211 s，区分最大轮地反力与最大行程。
5. 更多操作、适用范围和复算结果见 [功能清单](functions.md)、[验收](acceptance.md) 以及操作手册第 16.7 节和设计手册第 10.13 节。

## 独立求解复验

从引擎树的 `src/motion/aircraft` 或独立模块包解压出的 `aircraft` 目录运行。下列命令使用已加载 MSVC x64 环境的 PowerShell 与 Ninja。输出写入新目录，独立计算只需 C++14 工具链和 CMake。参考脚本使用独立的数值库。

```powershell
$out = Join-Path $env:TEMP ("air-check-" + [guid]::NewGuid().ToString('N'))
cmake -S . -B $out -G Ninja -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release
cmake --build $out --parallel 3
ctest --test-dir $out -C Release --output-on-failure
New-Item -ItemType Directory -Path "$out/data" | Out-Null
& "$out/aircraft_tests.exe" "$out/data"
uv run --script tests/reference.py "$out/data"
```

完整引擎用 `-DENABLE_MODULE_AIRCRAFT=ON -DBUILD_TESTING=ON` 配置，依赖与其他引擎单测相同。构建后用 `ctest --test-dir <构建目录> -R aircraft --output-on-failure` 做专项检查，再用 `ctest --test-dir <构建目录> -LE integration -j 4 --output-on-failure` 做基础回归。关闭模块后重新配置，不应注册航空构建器或生成航空测试目标。

## 主版后台复验

在主版仓库根运行，下例假定 `$app` 为完整包解压后的根目录，目录下已有可用的运行许可。测试通过单独桌面操作界面，不需要切换当前窗口。

```powershell
$python = uv python find
$out = Join-Path $env:TEMP ("air-ui-" + [guid]::NewGuid().ToString('N'))
$env:MX_TRIAL_SIZE = "1920x1200"
$env:MX_AIRCRAFT_TEST = "1"
try {
    & $python tools/run_measurement_trial.py $app "$out/air" --launcher --timeout 300
    if ($LASTEXITCODE) { throw "航空专项回归失败" }
    & $python tools/trial_engine_checks/check_aircraft_outputs.py "$out/air"
    if ($LASTEXITCODE) { throw "航空数据回读失败" }
} finally {
    Remove-Item Env:MX_AIRCRAFT_TEST -ErrorAction SilentlyContinue
}
$env:MX_TRIAL_SIZE = "2560x1600"
& $python tools/run_measurement_trial.py $app "$out/panels" --panels --timeout 1100
uv run --script specs/005-aircraft-landing-gear/evidence/verify_delivery.py "航空算例/航空试验与三维落震_20261222.zip"
```

未设置 `MX_AIRCRAFT_CASES` 时会核验安装目录与文件选择器。源码开发的非发布目录可以用该变量显式指定输入目录。最后一条命令只读取独立结果包，复核两个速度的落震曲线、169 个摆振扫描点和三维气室压力。
