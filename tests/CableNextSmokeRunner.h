#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    // 后台自动化执行 mxmotion-next 柔性抗弯线缆、多滑轮绞盘拉索、预张力单向绳索、OCCT 拾取与后处理全链路回归
    int runCableNextSmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
}
