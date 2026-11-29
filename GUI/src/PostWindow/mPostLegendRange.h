#pragma once
#include "mpostwindow_global.h"

#include <QPair>
#include <QString>

#include <cmath>

namespace PostWindow
{
	//图例范围档（云图面板"图例范围"三选一）
	enum class LegendRangeMode
	{
		PerFrame,       //逐帧
		WholeProcess,   //全程
		Manual,         //手动
	};

	//一路候选值域。valid 为假表示这一路取不到：锁值无效、全程不可得、帧数据未就绪、
	//没有带值的可见部件
	struct LegendRangeValue
	{
		bool valid = false;
		QPair<float, float> range{ 0.f, 0.f };   //first=下限，second=上限
	};

	//值域的来源
	enum class LegendRangeSource
	{
		Manual,             //手动上下限
		WholeProcess,       //全程值域
		FrameAllParts,      //当前帧全部件的值域
		FrameVisibleParts,  //当前帧显示部件的值域
	};

	struct LegendRangeInputs
	{
		bool visiblePartsOnly = false;   //模式=显示部件（否则为所有部件）
		LegendRangeMode mode = LegendRangeMode::PerFrame;
		LegendRangeValue manual;
		LegendRangeValue wholeProcess;
		LegendRangeValue frameAllParts;
		LegendRangeValue frameVisibleParts;
	};

	struct LegendRangeResult
	{
		//四路候选都取不到时为假，此时 range 是 {0,0}
		bool valid = false;
		QPair<float, float> range{ 0.f, 0.f };
		LegendRangeSource source = LegendRangeSource::FrameAllParts;
	};

	//由上下限组成一路候选值域：上限不小于下限、两端都是有限数才算有效
	inline LegendRangeValue makeLegendRangeValue(float minval, float maxval)
	{
		LegendRangeValue v;
		v.range = qMakePair(minval, maxval);
		v.valid = (maxval >= minval) && std::isfinite(minval) && std::isfinite(maxval);
		return v;
	}

	//图例文本（"逐帧"/"全程"/"手动"）转范围档；不认识的文本按逐帧
	MPOSTWINDOW_EXPORT LegendRangeMode legendRangeModeFromText(const QString& text);

	//云图图例该显示哪个值域。模式管"统计哪些部件"，图例范围管"跨帧口径或锁定值"，
	//按下面的顺序取第一个有效的：
	//  1. 手动且锁值有效          → 手动上下限（与模式无关）
	//  2. 全程且全程值域可得      → 全程值域（与模式无关；显示部件下的全程值域由
	//                               调用方按显示部件聚合后传入）
	//  3. 其余（逐帧，或上面取不到时回退）→ 模式为显示部件取当前帧显示部件的值域，
	//                               否则取当前帧全部件的值域
	//模式为显示部件但没有带值的可见部件时回退到全部件的值域，不给出 0～0。
	MPOSTWINDOW_EXPORT LegendRangeResult resolveLegendRange(const LegendRangeInputs& inputs);
}
