#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    // 全量验证原版 mxmotion 全部 78 个算例（.mxmotion / .zip / json_templates / UG算例 / 9 大行业算例库）的导入、几何/网格/MNF/FMU 绑定、真实求解积分与预置曲线恢复
    int runLegacyExamplesSmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
}
