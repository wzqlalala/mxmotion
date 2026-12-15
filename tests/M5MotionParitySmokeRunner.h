#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    // M5 多体工作台 1:1 全功能对齐逐项回归测试套件（涵盖功能区 16 页签、模型树 23 分组、科学曲线窗、全部专业面板、文件交换与三维符号射线拾取）
    int runM5MotionParitySmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
}
