//-----------------------------------------------------------------------------
// tst_mViewportContextPolicy —— 视口上下文恢复纯决策单测
//
// 覆盖 mViewportContextPolicy.h 两个纯决策函数的全部分支（计划 §3.1，D5/D6/D10/D11）：
// 页签落点三级判定（在栏直切 / 临时页重插 / 不成立保持）与面板恢复门据
// （空记忆 / 非后处理3D / 不可恢复键 / 已挂同键 / 正常恢复）。
// 表驱动、无 GUI 依赖（QCoreApplication 即可），经 add_postwindow_test 注册 ctest。
//-----------------------------------------------------------------------------
#include <QtTest/QtTest>
#include "mViewportContextPolicy.h"

using namespace MechCommon::ViewportContextPolicy;

class TestViewportContextPolicy : public QObject
{
	Q_OBJECT

private slots:
	//-------------- 页签落点 landingTabForUserSwitch --------------

	//D5-1 目标视口记的页签此刻在页签栏里 → 直接切过去
	void landingSwitchToTabOnBar()
	{
		const QStringList bar = { "主页", "模型", "结果", "显示" };
		QCOMPARE(landingTabForUserSwitch("结果", bar, {}), LandingTabAction::SwitchToTab);
	}

	//D5-2 记的页签是当前模式候选但不在栏（临时页被切换过程移除，如"云图"）→ 重插再切
	void landingReinsertTempTab()
	{
		const QStringList bar = { "主页", "模型", "结果", "显示" };
		const QStringList postCandidates = { "主页", "模型", "结果", "显示", "选择", "云图", "动画" };
		QCOMPARE(landingTabForUserSwitch("云图", bar, postCandidates), LandingTabAction::ReinsertTempTab);
	}

	//D5-3a 没记过（空）→ 保持当前（激活链落的模式默认页不动）
	void landingKeepWhenNoMemory()
	{
		const QStringList bar = { "主页", "模型", "结果" };
		QCOMPARE(landingTabForUserSwitch(QString(), bar, { "结果", "云图" }), LandingTabAction::KeepCurrent);
	}

	//D5-3b 跨模式：记的页签不属于目标模式候选（如曲线页的"曲线"切回后处理）→ 保持当前
	void landingKeepWhenCrossMode()
	{
		const QStringList bar = { "主页", "模型", "结果", "显示" };
		const QStringList postCandidates = { "主页", "模型", "结果", "显示", "选择", "云图" };
		QCOMPARE(landingTabForUserSwitch("曲线", bar, postCandidates), LandingTabAction::KeepCurrent);
		//页签被用户取消勾选（不在候选也不在栏）同口径
		QCOMPARE(landingTabForUserSwitch("选择", bar, { "主页", "模型", "结果" }), LandingTabAction::KeepCurrent);
	}

	//记的页签就是当前页：仍在栏 → SwitchToTab（落点函数幂等，setCurrentIndex 同位无扰动）
	void landingSwitchToSameTabIsIdempotent()
	{
		const QStringList bar = { "主页", "结果" };
		QCOMPARE(landingTabForUserSwitch("结果", bar, { "结果", "云图" }), LandingTabAction::SwitchToTab);
	}

	//-------------- 面板恢复 panelRestoreForUserSwitch --------------

	//D6 记忆为空 → 不动（保持激活链的结果，如云图面板）
	void restoreSkipWhenNoMemory()
	{
		const QStringList restorable = { "cloud", "sectioncut", "deformation" };
		QCOMPARE(panelRestoreForUserSwitch(QString(), true, "cloud", restorable), QString());
	}

	//D6/D11 目标不是后处理3D视口 → 不动（前处理/曲线视口不恢复）
	void restoreSkipWhenNotPost3D()
	{
		const QStringList restorable = { "cloud", "sectioncut" };
		QCOMPARE(panelRestoreForUserSwitch("sectioncut", false, "cloud", restorable), QString());
	}

	//D6 当前挂的就是记的面板 → 跳过（不重挂不刷新）
	void restoreSkipWhenSameMounted()
	{
		const QStringList restorable = { "cloud", "sectioncut" };
		QCOMPARE(panelRestoreForUserSwitch("sectioncut", true, "sectioncut", restorable), QString());
	}

	//D10 记的键不可恢复（工具类/已退役）→ 不动（回落激活链结果，如云图）
	void restoreSkipWhenNotRestorable()
	{
		const QStringList restorable = { "cloud", "sectioncut" };
		QCOMPARE(panelRestoreForUserSwitch("customscreenshot", true, "cloud", restorable), QString());
		QCOMPARE(panelRestoreForUserSwitch("animation", true, "cloud", restorable), QString());
	}

	//正常路径：记的键可恢复、目标为后处理3D、当前挂的不是它 → 返回该键
	void restoreNormalPath()
	{
		const QStringList restorable = { "cloud", "sectioncut", "deformation" };
		QCOMPARE(panelRestoreForUserSwitch("sectioncut", true, "cloud", restorable), QString("sectioncut"));
		//当前无挂载面板（空键）也照常恢复
		QCOMPARE(panelRestoreForUserSwitch("deformation", true, QString(), restorable), QString("deformation"));
	}
};

QTEST_GUILESS_MAIN(TestViewportContextPolicy)
#include "tst_mViewportContextPolicy.moc"
