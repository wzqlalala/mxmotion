#pragma once
#pragma execution_character_set("utf-8")

#include <functional>

class QMainWindow;
namespace MechMainWindow
{
    class IRibbonHost;
}

namespace MxMotionExt
{
    // 当 MxMotion.exe 启动参数包含 "--motion-self-test [输出目录]" 时，
    // 在真实主程序进程内自动执行八大核心模块端到端验证、保存界面与 OpenGL 截图并输出报告后退出。
    void scheduleMotionExeSelfTestIfRequested(
        QMainWindow* mainWindow,
        MechMainWindow::IRibbonHost* ribbonHost,
        std::function<void(bool)> setHideDisabledCallback);
}
