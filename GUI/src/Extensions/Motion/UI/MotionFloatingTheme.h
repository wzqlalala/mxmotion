#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QString>

class QMainWindow;

namespace MxMotionExt
{
    /**
     * @brief A 档低侵入悬浮岛工作区美化（Floating Titanium-Glass Dock Islands）
     *
     * 在不修改宿主主窗结构的前提下，挂载于 ThemeManager::addDockThemeExtraApplier：
     * 1. 为 Qt ADS 停靠区注入雾面底板、6px 呼吸分隔槽、9px 圆角悬浮岛卡片、30px 齐平栏头与 2px 品牌底线；
     * 2. 自动清理 QScrollArea 内嵌深灰细框与全局旧版 Windows `?` 帮助按钮；
     * 3. 为多体弹窗（报告生成器、AI 配置窗等）提供统一的现代卡片两栏 QSS。
     */
    class MX_EXT_MOTION_EXPORT MotionFloatingTheme
    {
    public:
        static void install(QMainWindow* mainWindow);
        static void applyToMainWindow(QMainWindow* mainWindow);
        static bool isDarkThemeActive();
        static QString modernDialogQss(bool dark);
    };
} // namespace MxMotionExt
