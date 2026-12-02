# Project_Launcher 统一启动器

所有项目（RebuildMech / RebuildCFD / RebuildDyna / RebuildMotor / MXAI / MxSim.AI）共用的唯一启动器工程。

## 结构

- `main.cpp`：单一启动器源码（CMake 工程，产物 `MechLauncher.exe`）
- `Config/<项目名>/launcher.config`：各项目的启动配置（PATH/exePath 等键值）
  - 打包时由 CI/CD 工具按 `project.name` 选择对应子目录拷入包根 `Config/`
  - 未匹配到项目名时回退 `Config/RebuildMech/`，再回退根 `Config/`

## 运行时行为

1. 读取包根 `Config/launcher.config`
2. 递归扫描 `tools/` 下含 exe/dll(.so) 的子目录 → 写入 PATH（与既有行为一致）
3. **递归扫描 `Application/`（目标 exe 所在目录）下含 exe/dll 的子目录 → 自动写入 PATH**
   （Linux 同时写入 LD_LIBRARY_PATH），替代手工维护的 Application rpath 清单
4. 以配置的 exePath 启动目标程序，继承上述环境变量
