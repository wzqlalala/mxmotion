#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    // 后台自动化执行 M3 全自研无全局状态网格剖分引擎（1D/2D/3D 并行 Delaunay、Quad4 重组、
    // Tet10 曲边投影与正雅可比解缠、局部面/空间加密、RCM 带宽压缩、孔心 RBE2 蜘蛛网、.inp 导出与三维锯齿体剖切云图）专项回归
    int runM3MeshSmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
}
