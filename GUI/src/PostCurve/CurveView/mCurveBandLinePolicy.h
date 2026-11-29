#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 页眉/表头/页脚多级标题逐行策略（纯函数，无头可测）
//
// 消费点：mCurveChartView::bandLinesOf（applyHeader/applyFooter 下发引擎
// setHeaderLines/setFooterLines 前，把"编辑字符"弹窗按行输入的文本拆行、
// 逐行定字体与对齐）。原内联于 mCurveChartView.cpp 匿名空间，change
// fix-modal-contribution-chart-display 任务 6.1 抽出，供无头单测锁定层级
// （tests/PostWindow/tst_PostCurveHeaderHierarchy.cpp，tests 不入库）。
// 规则逐式等价：
//   - 第 1 行（下标 0）=一级标题：一级字体（模型 font）原样；
//   - 第 2 行（下标 1）=二级标题；第 3 行起恒为三级标题（行数不限）；
//   - emphLine（0 起，-1=无）=强调行：加粗 + 一级字号放大 2（显式选过二级
//     字体 font2 用所选值）——需求02表头四行层级：居中 + 第 2 行加粗放大；
//   - 各级字体：属性页显式选择过（≠默认构造 QFont）用所选值，否则按一级
//     字号依级等比缩小（scaledLevelFont，20261123 样式改版口径）；
//   - 层级只看行序、与各行文字内容无关——"编辑字符"只提交表头文字属性，
//     行数不变则四行层级原样保持（行数增减时多出的行按行序归三级、强调行
//     仍在第 2 行，属按行序分级的固有语义）。
// 对齐：模型 align（0居中/1左/2右）-> Qt 水平对齐。
// =============================================================================

#include <QFont>
#include <QFontInfo>
#include <QtGlobal>
#include <Qt>

namespace PostCurve
{
	//模型 align（0居中/1左/2右，同绘图选项 headerAlign/footerAlign 下拉经
	//alignOf 归一后的值）-> Qt 水平对齐
	inline Qt::Alignment bandAlignmentOf(int align)
	{
		if (align == 1)
			return Qt::AlignLeft;
		if (align == 2)
			return Qt::AlignRight;
		return Qt::AlignHCenter;
	}

	//多级标题各级字号折算的步长：按一级字号等比取约 1/7（最小 1px）——20261123
	//样式改版后一级默认 12px，改版前的固定步长 4px 会把三级压到 4px；28px 基准
	//折回 4px，旧档一级 28px 的多级标题逐值不变
	inline qreal levelFontStep(qreal size)
	{
		return qMax<qreal>(1.0, qRound(size / 7.0));
	}

	//多级标题字号折算：levels=1 二级 / 2 三级（各缩小一个步长），0=强调行
	//（一级字号放大 2）。基准可能来自 QFontDialog 的磅值选择，像素/磅两种口径
	//都要覆盖（磅值步长取 0.5pt 粒度）；基准字体未显式设字号（pixel/point 均
	//-1，如老文档的默认 QFont）时按 QFontInfo 解析出的实际渲染字号折算，
	//否则各级原样返回会退化成同字号
	inline QFont scaledLevelFont(const QFont& base, int levels)
	{
		QFont f = base;
		if (f.pixelSize() > 0)
		{
			const int size = levels > 0
				? qMax(1, qRound(f.pixelSize() - levels * levelFontStep(f.pixelSize())))
				: f.pixelSize() + 2;
			f.setPixelSize(size);
		}
		else if (f.pointSizeF() > 0)
		{
			const qreal step = qMax<qreal>(0.5, qRound(f.pointSizeF() / 7.0 * 2.0) / 2.0);
			f.setPointSizeF(levels > 0 ? qMax<qreal>(1.0, f.pointSizeF() - levels * step)
				: f.pointSizeF() + 2.0);
		}
		else
		{
			QFontInfo info(f);
			if (info.pixelSize() > 0)
			{
				const int size = levels > 0
					? qMax(1, qRound(info.pixelSize() - levels * levelFontStep(info.pixelSize())))
					: info.pixelSize() + 2;
				f.setPixelSize(size);
			}
		}
		return f;
	}

	//该级标题字体：属性页显式选择过（≠"未选"的默认字体值）用所选值，否则
	//按一级字号折算（levels 语义见 scaledLevelFont）。判据必须用默认字体值整体
	//比较——family() 对未设族名的字体返回的是解析出的应用默认族名（如 SimSun，
	//非空），不能用作"未选"判据（否则未选的二级/三级都按默认 9pt 渲染，小且
	//同级同字号）
	inline QFont levelFontOf(const QFont& base, const QFont& chosen, int levels)
	{
		static const QFont kUnsetFont;
		if (chosen == kUnsetFont)
			return scaledLevelFont(base, levels);
		return chosen;
	}

	//逐行策略：返回第 lineIndex 行（0 起）的字体——强调行已加粗。行序语义见文件头
	inline QFont bandLineFontOf(int lineIndex, const QFont& baseFont, const QFont& chosenFont2,
		const QFont& chosenFont3, int emphLine)
	{
		QFont font;
		if (lineIndex == emphLine)
		{
			//强调行（需求02表头层级）：加粗+一级字号+2 放大；显式选过二级字体用所选值
			font = levelFontOf(baseFont, chosenFont2, 0);
			font.setBold(true);
		}
		else if (lineIndex == 1)
			font = levelFontOf(baseFont, chosenFont2, 1);
		else if (lineIndex >= 2)
			font = levelFontOf(baseFont, chosenFont3, 2);
		else
			font = baseFont;
		return font;
	}
}
