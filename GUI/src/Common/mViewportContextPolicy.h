#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

//Qt
#include <QString>
#include <QStringList>

/*
* 视口上下文恢复纯决策（视口切换按视口恢复菜单页签与参数面板，2026-11-26 计划 §3.1）：
* 菜单栏（MainWindow::mMenuWidget）与面板调度中心（PostWindow::mPostInfoHub）共用的
* 两个落点判据。头内联纯函数、不依赖任何运行时状态，便于无头用例表驱动覆盖全部分支。
* 口径来源：计划 D5（页签落点三级判定）、D6/D10（面板恢复门据）。
*/
namespace MechCommon::ViewportContextPolicy
{
	/*
	* 页签落点（用户经统一入口切到目标视口后，菜单栏切到哪一页）：
	* 1. 目标视口记的页签此刻就在页签栏里        → SwitchToTab（直接切过去）
	* 2. 记的页签是目标模式的候选页但不在页签栏
	*   （临时页，如"云图"被切换过程移除）       → ReinsertTempTab（按候选顺序重新插入再切）
	* 3. 都不成立（没记过/跨模式不属于候选）     → KeepCurrent（沿用切换前的页签，
	*   回退页签不存在时激活链已落的模式默认页即当前页，不动即可）
	*
	* rememberedTab   目标视口记忆的页签文本（空=从未在此视口停留过）
	* tabBarTexts     此刻页签栏全部文本（按顺序）
	* modeCandidates  目标视口所属模式的候选页名单（含临时页；用于判定 2）
	*/
	enum class LandingTabAction { KeepCurrent, SwitchToTab, ReinsertTempTab };

	inline LandingTabAction landingTabForUserSwitch(const QString& rememberedTab,
		const QStringList& tabBarTexts, const QStringList& modeCandidates)
	{
		if (rememberedTab.isEmpty())
			return LandingTabAction::KeepCurrent;
		if (tabBarTexts.contains(rememberedTab))
			return LandingTabAction::SwitchToTab;
		if (modeCandidates.contains(rememberedTab))
			return LandingTabAction::ReinsertTempTab;
		return LandingTabAction::KeepCurrent;
	}

	/*
	* 面板恢复键（包络结束、激活链跑完后，调度中心按此决定重开哪个面板）：
	* 返回要编辑态重开的面板键；返回空=不动（保持激活链的结果）。
	* 门据（依次判）：记忆为空 / 目标不是后处理3D视口 / 记的键不可恢复（不在目录表
	* 可恢复范围，含工具类与已退役）/ 当前挂的就是它——四种都返回空。
	*
	* rememberedKey    目标视口记忆的面板键（空=没记过）
	* targetIsPost3D   目标视口是否后处理3D视口（前处理/曲线视口不恢复）
	* currentMountedKey 当前挂载的面板键（空=无面板；与记忆相同则跳过）
	* restorableKeys   目录表可恢复键全集（mPostPanelCatalog 提供）
	*/
	inline QString panelRestoreForUserSwitch(const QString& rememberedKey, bool targetIsPost3D,
		const QString& currentMountedKey, const QStringList& restorableKeys)
	{
		if (rememberedKey.isEmpty() || !targetIsPost3D)
			return QString();
		if (rememberedKey == currentMountedKey)
			return QString();
		if (!restorableKeys.contains(rememberedKey))
			return QString();
		return rememberedKey;
	}
}
