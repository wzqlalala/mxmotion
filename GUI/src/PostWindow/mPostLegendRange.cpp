#include "mPostLegendRange.h"

namespace PostWindow
{
	LegendRangeMode legendRangeModeFromText(const QString& text)
	{
		if (text == QString::fromUtf8("全程"))
			return LegendRangeMode::WholeProcess;
		if (text == QString::fromUtf8("手动"))
			return LegendRangeMode::Manual;
		return LegendRangeMode::PerFrame;
	}

	LegendRangeResult resolveLegendRange(const LegendRangeInputs& inputs)
	{
		LegendRangeResult out;
		const LegendRangeValue* pick = nullptr;
		//手动和全程与模式无关，先于逐帧判断
		if (inputs.mode == LegendRangeMode::Manual && inputs.manual.valid)
		{
			pick = &inputs.manual;
			out.source = LegendRangeSource::Manual;
		}
		else if (inputs.mode == LegendRangeMode::WholeProcess && inputs.wholeProcess.valid)
		{
			pick = &inputs.wholeProcess;
			out.source = LegendRangeSource::WholeProcess;
		}
		else if (inputs.visiblePartsOnly && inputs.frameVisibleParts.valid)
		{
			pick = &inputs.frameVisibleParts;
			out.source = LegendRangeSource::FrameVisibleParts;
		}
		else
		{
			//逐帧，或上面取不到时回退。模式为显示部件但没有带值的可见部件也落到这里
			pick = &inputs.frameAllParts;
			out.source = LegendRangeSource::FrameAllParts;
		}
		out.range = pick->range;
		out.valid = pick->valid;
		return out;
	}
}
