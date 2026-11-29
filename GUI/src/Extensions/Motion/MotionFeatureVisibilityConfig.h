#pragma once
#pragma execution_character_set("utf-8")

#include <QCoreApplication>
#include <QSettings>
#include <QString>

namespace MxMotionExt
{
    // =========================================================================
    // 多体工作台未启用（禁用态）规划功能显隐控制开关
    //
    // - false（默认）：完整展示多体规划版菜单栏与全部行业/高级规划页签（如航空、车辆、
    //                 传动、机器人、振动耐久、设计分析、自动化等）及灰显规划按钮；
    // - true        ：隐藏所有尚未启用（禁用态）的规划按钮、全禁用分组与纯规划页签，
    //                 仅保留当前已接通可用的多体与机电液功能。
    //
    // 支持以下四种方式控制（优先级从高到低）：
    //   1. 命令行参数：--hide-disabled-features  或  --show-planned-features
    //   2. 环境变量  ：MXMOTION_HIDE_DISABLED=1  或  MXMOTION_HIDE_DISABLED=0
    //   3. 界面/配置 ：左上角“视图”下拉菜单勾选“隐藏禁用规划功能”（持久化至 Settings.ini）
    //   4. 代码默认值：修改下方 kDefaultHideDisabledPlannedFeatures 布尔常量
    // =========================================================================
    inline constexpr bool kDefaultHideDisabledPlannedFeatures = false;

    inline QString motionSettingsFilePath()
    {
        return QCoreApplication::applicationDirPath() + QStringLiteral("/../Setting/Settings.ini");
    }

    inline bool shouldHideDisabledPlannedFeatures()
    {
        const QStringList args = QCoreApplication::arguments();
        if (args.contains(QStringLiteral("--hide-disabled-features")))
            return true;
        if (args.contains(QStringLiteral("--show-planned-features")))
            return false;

        if (qEnvironmentVariableIsSet("MXMOTION_HIDE_DISABLED"))
        {
            const QString env = qEnvironmentVariable("MXMOTION_HIDE_DISABLED").trimmed().toLower();
            if (env == QStringLiteral("1") || env == QStringLiteral("true") || env == QStringLiteral("on"))
                return true;
            if (env == QStringLiteral("0") || env == QStringLiteral("false") || env == QStringLiteral("off"))
                return false;
        }

        QSettings settings(motionSettingsFilePath(), QSettings::IniFormat);
        if (settings.contains(QStringLiteral("motion/hideDisabledPlannedFeatures")))
            return settings.value(QStringLiteral("motion/hideDisabledPlannedFeatures")).toBool();

        return kDefaultHideDisabledPlannedFeatures;
    }

    inline void setHideDisabledPlannedFeatures(bool hide)
    {
        QSettings settings(motionSettingsFilePath(), QSettings::IniFormat);
        settings.setValue(QStringLiteral("motion/hideDisabledPlannedFeatures"), hide);
    }
} // namespace MxMotionExt
