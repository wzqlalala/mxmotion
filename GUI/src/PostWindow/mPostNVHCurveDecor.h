#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

// =============================================================================
// NVH 贡献量产出链·曲线装饰共享件（面板壳 mPostPanelContributionPanel 与模态壳
// mPostNVHContributionPanel 共用，design D6「勿两侧复制实现」同精神）
//
// 图例文本钉曲线名（2026-11-23 用户裁定「第一批」修法 A）：
// 引擎默认标签模板 labelText="{y.MXRequest}-{y.MXComponent}"（CurveDefine.h
// CurveSeriesData 缺省，labelVisible=true）会劫持图例文本——图例文本优先级 =
// 解析后的标签文本 > 模型名（mCurveChartView::makeCurveSettings），而
// {y.MXRequest} 解析到来源五元组 object（NVH 各链 setSeriesSource 第 4 参恒
// "Node <ID>"），面板 pch 无分量段 → 裁尾分隔符 → 2D 线图全部曲线图例恒显
// "Node 8002"（曲线名本是面板名 "Mode N : f Hz"，键映射/回退链全对，唯图例
// 文本被默认模板覆盖）。修法=逐曲线显式下发 kLabelText=曲线名：无花括号模板
// 逐字透传（resolveCurveLabelTemplate），图例文本即曲线名。
//
// 适用形态：XY 折线 / 柱状 / 复数（三者均经 makeCurveSettings 取图例文本）。
// 极坐标免疫（引擎无条件 legendText=曲线名，mCurveChartView applySeries 极坐标
// 分支），极坐标链勿调用——调了亦无害，但属死装饰。
//
// 线宽统一 2（同批裁定，对照商软线宽形态）：折线/复数曲线经
// applyNvhLineCurveDecor 一并下发；柱状曲线柱即数据形态（showLine=false）
// 线宽无意义，走 applyNvhCurveLegend 只钉图例。
// =============================================================================

#include <QString>

#include "CurveCore/mCurveDocController.h"   //setNodeProperty（产出链门面）
#include "CurveCore/CurveDefine.h"           //CurveProp::kLabelText/kLineWidth

namespace PostWindow {

//NVH 产出曲线统一线宽（px；对照商软 2026-11-23 第一批裁定）。double 型对齐
//CurveSeriesData::lineWidth 存储型（CurveDocument setNodeProperty toDouble 落槽）
constexpr double kNvhCurveLineWidth = 2.0;

//图例文本钉曲线名（仅标签槽位；柱状曲线用）
inline void applyNvhCurveLegend(PostCurve::mCurveDocController* controller,
                                int curveId, const QString& curveName)
{
    controller->setNodeProperty(curveId, PostCurve::CurveProp::kLabelText, curveName);
}

//图例文本钉曲线名 + 线宽统一（折线/复数曲线用）
inline void applyNvhLineCurveDecor(PostCurve::mCurveDocController* controller,
                                   int curveId, const QString& curveName)
{
    applyNvhCurveLegend(controller, curveId, curveName);
    controller->setNodeProperty(curveId, PostCurve::CurveProp::kLineWidth,
        kNvhCurveLineWidth);
}

} // namespace PostWindow
