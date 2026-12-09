#pragma once
#pragma execution_character_set("utf-8")

#include <QString>
#include <functional>

class QMainWindow;
namespace MechMainWindow
{
    class IRibbonHost;
}

namespace MxMotionExt
{
    // 招标论证报告全量能力闭环实机自检套件 (21a ~ 21e)
    void runMotionTenderClosureSelfTest(
        QMainWindow* mainWindow,
        MechMainWindow::IRibbonHost* ribbonHost,
        const QString& outDir,
        const std::function<void(bool, const QString&, const QString&)>& recordCheck);
} // namespace MxMotionExt
