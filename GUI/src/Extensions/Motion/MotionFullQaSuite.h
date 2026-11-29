#pragma once
#pragma execution_character_set("utf-8")

#include <QString>
#include <functional>

class QMainWindow;
namespace MechMainWindow { class IRibbonHost; }

namespace MxMotionExt
{
    void runMotionFullQaSuite(
        QMainWindow* mainWindow,
        MechMainWindow::IRibbonHost* ribbonHost,
        std::function<void(bool)> setHideDisabledCallback,
        const QString& outDir);
}
