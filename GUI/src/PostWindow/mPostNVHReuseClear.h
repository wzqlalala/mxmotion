#pragma once
//NVH 贡献量外壳复用布局清空：副轴清理（模态/面板两壳共享）
#pragma execution_character_set("utf-8")

// =============================================================================
// NVH 贡献量外壳复用布局清空：副轴清理（模态/面板两壳共享）
//
// 背景（2026-11-26 用户裁定修复）：研究页部分和图每生成一次就经 addYAxis2 新建
// 一枚右轴；布局 1「在当前激活的窗口打开」复用窗口时 clearChartContent 只删
// 曲线/基准线/注释不清副轴——同一窗口反复生成，右轴逐枚累积（Y2/Y3/Y4…），
// 且新差值曲线恒绑"第一枚副轴"（旧量程旧标题），差值画错轴。
//
// 用法：两壳 clearChartContent 删完子树后调用；副轴经 removeSecondaryAxis 走
// 命令栈删除，随产出宏整体可撤销（调用方须处于 beginMacro 内）。
// 例外=复数图的 Phase 副轴：固定骨架成员（chartTypeProfile(2).fixedChildren
// removable=false），归 kChartType 切换的骨架协调管理——复用落点是"当前激活
// 窗口"（resolveResearchPlacement 取 currentChartId），复用前该窗可能是用户
// 自建的复数图，其 Phase 副轴留给随后的类型切换去协调，不在此删。
// =============================================================================

#include <QList>

#include "CurveCore/mCurveDocController.h"   //document/removeSecondaryAxis
#include "CurveCore/CurveDocument.h"         //CurveDocument 完整类型（childNodeIds/nodeType/nodeName）
#include "CurveCore/CurveDefine.h"           //CurveNodeType/CurveProp
#include "CurveCore/ChartTypeProfile.h"      //chartTypeProfile（固定骨架表）

namespace PostWindow {

//删除 chartId 下全部副轴（XAxis2/YAxis2）；固定骨架副轴（复数图 Phase）除外
inline void removeSecondaryAxesOnReuse(PostCurve::mCurveDocController* controller,
                                       int chartId)
{
    using PostCurve::CurveNodeType;
    PostCurve::CurveDocument* doc = controller->document();
    //固定骨架副轴：按当前类型的骨架表认（类型+名），不删
    QList<int> keep;
    const int chartType = doc->nodeProperty(chartId,
        PostCurve::CurveProp::kChartType).toInt();
    for (const auto& fc : PostCurve::chartTypeProfile(chartType).fixedChildren) {
        if (fc.removable)
            continue;
        if (fc.type != CurveNodeType::YAxis2 && fc.type != CurveNodeType::XAxis2)
            continue;
        for (int childId : doc->childNodeIds(chartId)) {
            if (doc->nodeType(childId) == fc.type && doc->nodeName(childId) == fc.name)
                keep.append(childId);
        }
    }
    for (int childId : doc->childNodeIds(chartId)) {
        const auto type = doc->nodeType(childId);
        if ((type == CurveNodeType::YAxis2 || type == CurveNodeType::XAxis2)
            && !keep.contains(childId)) {
            controller->removeSecondaryAxis(childId);
        }
    }
}

} // namespace PostWindow
