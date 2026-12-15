#pragma once

#include <QCoreApplication>
#include <QFontDatabase>
#include <QSize>
#include <QString>
#include <QStringList>

namespace MxFunctions {

// Logical pixels for the shared chrome. ThemeManager owns persistence and re-layout.
class UiMetrics final
{
public:
    static int level() { return s_level; }
    static void setLevel(int level) { s_level = qBound(1, level, 5); }

    static int baseH()
    {
        static constexpr int kH[5] = {22, 24, 26, 30, 34};
        return kH[qBound(1, level(), 5) - 1];
    }
    static int baseG()
    {
        static constexpr int kG[5] = {4, 5, 6, 7, 8};
        return kG[qBound(1, level(), 5) - 1];
    }
    static int controlHeight() { return baseH(); }
    static int controlIconSize() { return qMax(baseH() / 2 + 3, baseG() + 10); }
    static int choiceSize() { return baseH() / 2; }
    static constexpr int zoneRadius() { return 4; }

    // The original CommonWidgets/FoldSection uses these same logical tokens.
    static int labelWidth() { return 7 * bodyFontSize(); }
    static int fieldInset() { return baseG() + 2; }
    static int inputTextPadding() { return baseG(); }
    static int pushbuttonInner() { return baseG() + 2; }
    static int foldSideGap() { return baseG(); }
    static int columnGap() { return baseG() + 2; }
    static int rowGap() { return baseG(); }
    static int choiceGap() { return qMax(2, baseG() - 2); }
    static int foldHeaderHeight() { return baseH(); }
    static int iconSize() { return controlIconSize(); }

    static void resetFontCache()
    {
        s_cachedUiFontFamily.clear();
    }

    static QString uiFontFamily()
    {
        if (!s_cachedUiFontFamily.isEmpty())
            return s_cachedUiFontFamily;

        auto probeAvailableFamily = []() -> QString {
#ifdef Q_OS_WIN
            static const char* const kWinCandidates[] = {
                "Microsoft YaHei",
                "\xE5\xBE\xAE\xE8\xBD\xAF\xE9\x9B\x85\xE9\xBB\x91", // 微软雅黑（简中 Windows GDI/QtFontDatabase 实际注册名）
                "SimHei",
                "\xE9\xBB\x91\xE4\xBD\x93",                         // 黑体
                "Microsoft JhengHei",
                "\xE5\xBE\xAE\xE8\xBD\xAF\xE6\xAD\xA3\xE9\xBB\x91\xE4\xBD\x93", // 微软正黑体
                "DengXian",
                "\xE7\xAD\x89\xE7\xBA\xBF",                         // 等线
                "Source Han Sans SC",
                "\xE6\x80\x9D\xE6\xBA\x90\xE9\xBB\x91\xE4\xBD\x93", // 思源黑体
                "Source Han Sans SC Normal",
                "\xE6\x80\x9D\xE6\xBA\x90\xE9\xBB\x91\xE4\xBD\x93 Normal"
            };
            if (QCoreApplication::instance())
            {
                QFontDatabase db;
                const QStringList fams = db.families();
                for (const char* raw : kWinCandidates)
                {
                    const QString cand = QString::fromUtf8(raw);
                    if (fams.contains(cand, Qt::CaseInsensitive))
                    {
                        for (const QString& exact : fams)
                        {
                            if (exact.compare(cand, Qt::CaseInsensitive) == 0)
                                return exact;
                        }
                        return cand;
                    }
                }
            }
            return QString::fromUtf8("\xE5\xBE\xAE\xE8\xBD\xAF\xE9\x9B\x85\xE9\xBB\x91");
#else
            static const char* const kLinuxDomesticCandidates[] = {
                "Source Han Sans SC",
                "\xE6\x80\x9D\xE6\xBA\x90\xE9\xBB\x91\xE4\xBD\x93",             // 思源黑体
                "Source Han Sans CN",
                "Noto Sans CJK SC",
                "Noto Sans SC",
                "WenQuanYi Micro Hei",
                "\xE6\x96\x87\xE6\xB3\x89\xE9\xA9\xBF\xE5\xBE\xAE\xE7\xB1\xB3\xE9\xBB\x91", // 文泉驿微米黑
                "CESI_HT_GB18030",
                "CESI\xE9\xBB\x91\xE4\xBD\x93",                                 // CESI黑体
                "Droid Sans Fallback",
                "DejaVu Sans"
            };
            if (QCoreApplication::instance())
            {
                QFontDatabase db;
                const QStringList fams = db.families();
                for (const char* raw : kLinuxDomesticCandidates)
                {
                    const QString cand = QString::fromUtf8(raw);
                    if (fams.contains(cand, Qt::CaseInsensitive))
                    {
                        for (const QString& exact : fams)
                        {
                            if (exact.compare(cand, Qt::CaseInsensitive) == 0)
                                return exact;
                        }
                        return cand;
                    }
                }
            }
            return QStringLiteral("Source Han Sans SC");
#endif
        };

        const QString resolved = probeAvailableFamily();
        if (QCoreApplication::instance())
            s_cachedUiFontFamily = resolved;
        return resolved;
    }
    static int bodyFontSize() { return qMax(12, baseH() / 2 - 1); }
    static int helperFontSize() { return bodyFontSize(); }
    static int buttonFontSize() { return bodyFontSize() + 2; }
    static int tabFontSize() { return buttonFontSize(); }
    static int groupTitleFontSize() { return qMax(12, baseH() / 2 - 2); }
    static int windowTitleFontSize() { return bodyFontSize(); }

    static int windowHeaderHeight() { return baseH() + 2; }
    static int windowHeaderControl() { return baseH() - 2; }
    static int windowInset() { return baseG() + 2; }
    static int quickButtonSize() { return windowHeaderControl(); }
    static QSize quickIconSize() { return QSize(controlIconSize(), controlIconSize()); }
    static int quickGap() { return baseG() - 2; }
    static int separatorLineHeight() { return controlIconSize(); }
    static int tabBarHeight() { return windowHeaderHeight(); }
    static int tabPadding() { return windowInset(); }
    static constexpr int statusBarHeight() { return 24; }
    static constexpr int statusButtonHeight() { return 19; }

    static int smallButtonHeight() { return baseH(); }
    static int bigButtonHeight() { return 2 * (baseH() + baseG()); }
    static constexpr int stackGap() { return 2; }
    static int halfButtonHeight() { return (bigButtonHeight() - stackGap()) / 2; }
    static int menuInset() { return baseG() - 2; }
    static int menuGap() { return menuInset(); }
    static int menuContentGap() { return qMax(1, baseG() - 4); }
    static int menuIconSize() { return qMax(baseH() / 2 + 7, baseG() + 10); }
    static int menuLargeIconSize() { return baseH() + 4; }
    static QSize comboIconSize() { return QSize(menuLargeIconSize(), menuLargeIconSize()); }
    static int menuFullMinWidth() { return menuLargeIconSize() + 2 * menuInset(); }
    static int menuLineHeight() { return buttonFontSize() + 4; }
    static int dropArrowTextGap() { return menuContentGap(); }
    static int arrowReserveWidth() { return dropdownSlot() + dropArrowTextGap(); }
    static qreal bigButtonTextBottomPaddingF()
    {
        // Center the text line in the space occupied by the lower half button.
        return (halfButtonHeight() - menuLineHeight()) / 2.0;
    }

    static int groupInset() { return baseG() + 1; }
    static int groupContentHeight() { return bigButtonHeight(); }
    static int groupTitleHeight() { return baseH() - baseG(); }
    static int groupSeparatorHeight() { return groupContentHeight() + groupTitleHeight(); }
    static int ribbonTopInset() { return menuInset(); }
    static int ribbonBottomInset() { return menuInset(); }
    static int menuBarTotalHeight()
    {
        return tabBarHeight() + ribbonTopInset() + groupSeparatorHeight() + ribbonBottomInset();
    }

    static int menuItemHeight() { return controlHeight(); }
    static int menuItemInset() { return baseG() + 1; }
    static int menuSeparatorHeight() { return 2 * menuInset() + 1; }
    static int menuIconTextGap() { return baseG(); }
    static int menuMinWidth() { return 12 * bodyFontSize(); }
    static int dropdownSlot() { return bodyFontSize(); }
    static qreal menuRightSlotPaddingF() { return 2 * baseG() + dropdownSlot() / 2.0; }

private:
    inline static int s_level = 3;
    inline static QString s_cachedUiFontFamily;
};

} // namespace MxFunctions