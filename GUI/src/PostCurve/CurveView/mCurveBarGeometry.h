#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 柱状图引擎参数纯函数（柱宽定标 / 柱顶标注取值 / 柱基锚定）
//
// change fix-modal-contribution-chart-display 任务 3.1/3.2/3.3（design D4/D5/D6）
// 落码时三条规则内联在 mCurveChartView::applySeries / applyBarLabels 的局部
// 算式里；任务 7.3 抽成无头可测的 inline 纯函数（逐式等价，调用点改调此处）：
//   D4 柱宽定标  槽宽 = 画布宽 / 类目数；柱宽 = 槽宽×0.6，上限钳槽宽×0.8
//               （留间隙不粘连）、下限 2px（点多收敛但不得呈针状细线）
//   D5 标注取值  柱顶文字恒取原始 yData（'g' 4 位、无 + 号），xs/ys 是变换后
//               绘图坐标（Log/dB 档不等于原始值）；变换滤点致索引错位时按
//               类目位置（x 原值）回查原始值，映射不中回退变换值兜底
//   D6 柱基锚定  线性/%Plot（刻度档 0）= 零基线（正上负下）；Log/dB = 数据
//               最小值下探一个十倍程（decadeWidthOf 与刻度引擎同源），基线
//               低于轴底由画布裁剪兜底，柱呈现为"自轴底升起"
// 消费点：mCurveChartView（applySeries 柱状分支 / applyBarLabels）。
// 回归：tests/PostWindow/tst_PostCurveBarGeometry.cpp（tests 不入库）
// =============================================================================

#include "mCurveAxisTickEngine.h"   //decadeWidthOf（Log/dB 一个十倍程的宽度）
#include <QVector>
#include <QString>
#include <QtGlobal>
#include <limits>

namespace PostCurve
{
	//D4 类目槽宽：画布宽 / 类目数（类目数至少按 1 计，防除零）
	inline double barSlotWidth(double canvasWidth, int categoryCount)
	{
		return canvasWidth / qMax(1, categoryCount);
	}

	//D4 柱宽：槽宽×0.6，钳 [2px, 槽宽×0.8]。qBound 语义=下限优先——槽宽不足
	//2.5px 时上限已低于下限，柱恒 2px
	inline double barWidthOfSlot(double slotWidth)
	{
		return qBound(2.0, slotWidth * 0.6, slotWidth * 0.8);
	}

	//D5 柱顶标注文字：原始量值 'g' 4 位有效数字（-1245 / 681.8 / 5.098e-06，
	//无 + 号——带 + 号系 Note 行/曲线点标注口径，柱标注不适用）
	inline QString barLabelText(double rawValue)
	{
		return QString::number(rawValue, 'g', 4);
	}

	//D5 第 i 根柱的标注原始值。aligned=变换后点列与原始点列等长（索引一一对应）
	//取 yData[i]；错位（Log/dB 剔除非正值）时按变换后 x（柱状 x 不变换，等于
	//类目原值）在 xData 回查下标取 yData；回查不中取变换后 y 兜底
	inline double barLabelRawValue(const QVector<double>& xData, const QVector<double>& yData,
		const QVector<double>& xs, const QVector<double>& ys, int i, bool aligned)
	{
		if (aligned)
			return yData.at(i);
		const int rawIdx = xData.indexOf(xs.at(i));
		return rawIdx >= 0 ? yData.at(rawIdx) : ys.at(i);
	}

	//D6 柱基值：刻度档 0（线性/%Plot）= 0；其余档（1=Log 2=dB20 3=dB10）= 数据
	//最小有限值 − 一个十倍程宽；无有限数据回退 0
	inline double barBaseAnchorValue(int yScaleMode, const QVector<double>& ys)
	{
		if (yScaleMode == 0)
			return 0.0;
		double yMin = std::numeric_limits<double>::max();
		for (double v : ys)
		{
			if (qIsFinite(v) && v < yMin)
				yMin = v;
		}
		return (yMin < std::numeric_limits<double>::max())
			? yMin - decadeWidthOf(yScaleMode) : 0.0;
	}
}
