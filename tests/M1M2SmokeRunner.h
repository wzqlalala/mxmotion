#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    // 后台自动化执行 M1（参数化造型/布尔/倒圆倒角抽壳修复/测距干涉/3D Gizmo）
    // 与 M2（自研 MxGcsSolver 2D/3D 约束求解/零空间拖拽/草图拉伸/旋转/三维弯管扫掠）全量回归测试
    int runM1M2SmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
}
