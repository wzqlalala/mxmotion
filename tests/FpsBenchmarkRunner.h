#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    int runFpsBenchmarkSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
}
