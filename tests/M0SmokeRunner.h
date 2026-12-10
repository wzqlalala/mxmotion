#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    // 后台自动化执行 M0 + M1 核心架构冒烟回归，不抢占前台鼠标键盘焦点
    int runM0SmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
}
