#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 悬浮窗取父工具（仅头文件）
//
// 曲线模块的悬浮窗（属性编辑器/编辑曲线/打开曲线/定义曲线/模板曲线/图层管理/
// 应用样式/曲线统计/三维相关/动刚度·VTF·NTF/绘图选项等）不做全桌面置顶（不带
// Qt::WindowStaysOnTopHint）：用户切到别的程序时，悬浮窗应随本软件一起落到
// 后面，而不是浮在别人上面。
//
// 悬浮窗点击曲线页面后仍盖在主窗口上，靠的是"父窗口=主窗口"带来的所有者关系
// （被拥有的窗口恒在拥有者之上，且随拥有者一起落到别的程序之后）。无父的顶层
// 窗口在点击主窗口时即被主窗口盖住——2026-10-12"点击页面后被原生视口覆盖"
// 即此类取不到父窗口的路径（Ribbon 回调直接 getInstance() /
// showInstance(nullptr)），当时以全桌面置顶掩盖。
//
// 创建悬浮窗的入口统一经 dlgHostWindow() 取父：
//   1. anchor 沿父链走到顶层——调用方传的 window() 在停靠/MDI 环境里可能是
//      小面板（QMdiSubWindow 也带 Window 标志），直接作父会连居中、层级一起
//      卷进面板；
//   2. anchor 为空时取当前激活窗口的顶层（Ribbon 点击时即主窗口）；
//   3. 结果不是 QMainWindow 时兜底取应用主窗口（QApplication::topLevelWidgets
//      里的第一个 QMainWindow）；
//   4. 都取不到返回空，退化为无父顶层窗口。
// =============================================================================

#include <QApplication>
#include <QMainWindow>
#include <QWidget>

namespace PostCurve
{
	inline QWidget* dlgHostWindow(QWidget* anchor)
	{
		QWidget* host = anchor;
		while (host && host->parentWidget())
			host = host->parentWidget();
		if (!host)
		{
			host = QApplication::activeWindow();
			while (host && host->parentWidget())
				host = host->parentWidget();
		}
		if (!qobject_cast<QMainWindow*>(host))
		{
			const QWidgetList tops = QApplication::topLevelWidgets();
			for (QWidget* w : tops)
			{
				if (qobject_cast<QMainWindow*>(w))
					return w;
			}
		}
		return host;
	}
}
