#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    // 后台自动化执行 M4 多体动力学 + 机电液多物理场 + 前后处理 20 物理量变形云图动画大一统 + 插件兼容门面桥接专项回归
    int runM4MotionSmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
}
