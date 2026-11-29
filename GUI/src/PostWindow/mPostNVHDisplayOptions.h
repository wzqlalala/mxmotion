#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

// =============================================================================
// NVH工具集显示选项状态（模态贡献量分析，openspec D6/D30）
//
// 缩放三元组（档/dB10 参考值/dB20 参考值）按五语境独立存取（NVHContextScale
// × NVHCtx_Count，openspec context-display-options-state：2026-11-17 用户裁定
// 五语境原型），显示/加权/单位/绘图布局等公共行单份共享（NVHDisplayOptions，
// "设为全局"项级同步的载体）。纯值对象，无 GUI 依赖。
//
// 缩放枚举按显示选项对话框口径（Linear/Log/%Plot/dB10/dB20 五档单选）；落轴
// 属性时经 axisScaleMode/axisDbRef 换算模型口径（CurveAxisData.scaleMode
// 0 Linear/1 Log10/2 dB20/3 dB10，dbRef 单项共用——对话框侧 dB10/dB20 各自
// 独立参考值，产出时按当次档取值下发）。
// %Plot 是数据级换算档（贡献/总响应×100，轴保持 Linear，design D6），不是
// 通用轴刻度模式——axisScaleMode 落 0（Linear）。
// =============================================================================

#include <QString>

#include <PostCurveGlobal.h>   //POSTCURVE_EXPORT——与 mCurveEditorWidgets.h 同宏
                               //声明同一函数，前置声明缺宏会 C2375 链接说明冲突

//PostCurve 共用格式器前置声明（dB 参考值工程记法文本，实现见
//CurveWidgets/mCurveEditorWidgets——Ref 文本与显示框共用一条规则，
//2026-11-23 用户裁定字面口径"20e-12"）
namespace PostCurve { POSTCURVE_EXPORT QString curveSciRefText(double value, int displayDecimals); }

namespace PostWindow {

//缩放档（对话框单选顺序，spec 显示选项要求）
enum NVHScaleMode
{
    NVHScale_Linear = 0,
    NVHScale_Log,          //响应曲线 Y 轴默认档（spec 响应曲线先行产出）
    NVHScale_PercentPlot,
    NVHScale_dB10,
    NVHScale_dB20,
};

//显示选项语境（三页签四钮 + 结果显示页按当前图表类型展开三档；2026-11-17
//用户裁定五语境各自独立——加载/研究语境自 D30"未绑定共享"升格独立）
enum NVHDisplayCtx
{
    NVHCtx_Load = 0,       //加载结果-显示选项（应用链/响应曲线，预选 Log）
    NVHCtx_ShowBar,        //结果显示-柱状图（预选 %Plot，档集 {Linear,%Plot}）
    NVHCtx_ShowPolar,      //结果显示-极坐标图（预选且仅 Linear，design 69）
    NVHCtx_Show2D,         //结果显示-2D线图（预选 Log）
    NVHCtx_Research,       //结果研究 §7.3/§7.4（预选 %Plot，五档全可选）
    NVHCtx_Count,
};

//—— 公共行（单份共享；"设为全局"项级同步载体）——
struct NVHDisplayOptions
{
    //显示行（柱状/2D线图=相位形态；极坐标=首尾相接形态，行文案随语境联动，
    //spec 显示选项要求）
    //默认不显示相位：需求大图 01"默认选项如下"权威（2026-11-13 用户裁定对齐
    //原型；2026-11-11"默认双面板"口径作废——彼时系实现自定，需求稿未写死默认
    //档。连带默认形态：响应曲线=单幅值 XY、极坐标=非首尾相接散开，与大图
    //01/06 权威一致）
    bool displayPhase = false;     //false 不显示相位/非首尾相接  true 显示相位/首尾相接

    //加权（默认勾选 + A；weightMode 值域同 CurveAxisData.weightMode
    //0无/1A/2B/3C/4U）
    bool weightingOn = true;
    int weightMode = 1;

    //单位（勾选启用 + 时间/长度/力；一期仅存档，生产换算语义随真机对照
    //复核后补）
    bool unitsOn = false;
    int unitTime = 0;
    int unitLength = 0;
    int unitForce = 0;

    //绘图布局三选（0 在当前视图页上打开新窗口[默认] 1 在当前激活的窗口打开
    //2 在新视图页上打开新窗口，spec 显示选项要求）
    int layout = 0;

    //"设为全局"项级标记（加权/绘图布局两行有该勾选；勾选后三页签读同一份，
    //spec：项级同步）
    bool weightingGlobal = false;
    bool layoutGlobal = false;

    //轴侧计权（未勾选=无计权）
    int axisWeightMode() const { return weightingOn ? weightMode : 0; }
};

//—— 语境计权（NVHContextWeighting，add-panel-contribution-analysis design
//D12 裁定①：加权态从公共行单值改为按语境独立存储，仿 NVHContextScale 先例）——
//面板外壳五语境各持一份（_ctxWeighting[NVHCtx_Count]）；模态不接入（对话框
//走带默认参 nullptr=模态原公共行路径字节不变）。缺省=勾选 A，与公共行缺省
//（NVHDisplayOptions weightingOn=true/weightMode=1）一致
struct NVHContextWeighting
{
    bool on = true;    //加权勾选
    int mode = 1;      //A/B/C/U（index+1=weightMode，值域同 CurveAxisData.weightMode）

    //轴侧计权（未勾选=无计权；引擎侧 scaleMode 0/1 Linear/Log 另有强制 0 闸，
    //dB 档放行——闸在渲染契约处，本结构只管存储态换算）
    int axisWeightMode() const { return on ? mode : 0; }
};

//—— 语境缩放（五语境各自独立，openspec context-display-options-state）——
struct NVHContextScale
{
    int scale = NVHScale_Log;      //语境起步档（Load/Show2D=Log；其余语境由面板构造置定）
    double db10Ref = 1.0;          //dB10 参考值（默认 1.0，spec）
    double db20Ref = 1.0;          //dB20 参考值（默认 1.0，spec）

    //CurveAxisData.scaleMode 口径（%Plot 落 Linear——数据级换算，非刻度模式）
    int axisScaleMode() const
    {
        switch (scale) {
        case NVHScale_Log:  return 1;
        case NVHScale_dB20: return 2;
        case NVHScale_dB10: return 3;
        default:            return 0;   //Linear/%Plot
        }
    }

    //当次缩放档的 dB 参考值（模型轴侧 dbRef 单项共用）
    double axisDbRef() const { return scale == NVHScale_dB10 ? db10Ref : db20Ref; }

    //轴标题缩放后缀（spec 响应曲线先行产出，字面对齐商软 2026-11-23 用户裁定
    //「第一批」：Linear "(Scale: linear)"、Log "(Scale: log)"、dB "(Scale: dB20
    //(Ref=20e-12))"/计权 "(Scale: dB20(A) (Ref=20e-12))"——冒号后空格+Ref 段
    //独立括号为商软逐字形态；计权=无省略字母、A/B/C/U 写字母（2026-11-09 用户
    //确认模板）；%Plot 无独立后缀（轴即 Linear）。
    //dB 计权字母取公共行计权态（计权属公共行，不入语境缩放）；按语境计权版
    //见下方重载（design D12 裁定①）
    QString axisScaleSuffix(const NVHDisplayOptions& common) const
    {
        return axisScaleSuffix(NVHContextWeighting{ common.weightingOn,
            common.weightMode });
    }

    //按语境计权版（design D12 裁定①）：dB 后缀计权字母取当语境计权态——
    //面板五语境各自独立加权后各产出链读当语境副本；输出形态与公共行版逐字
    //一致（仅计权字母来源不同）
    QString axisScaleSuffix(const NVHContextWeighting& weighting) const
    {
        switch (scale) {
        case NVHScale_Linear:      return QStringLiteral("(Scale: linear)");
        case NVHScale_Log:         return QStringLiteral("(Scale: log)");
        case NVHScale_PercentPlot: return QStringLiteral("(Scale: linear)");
        case NVHScale_dB10:        return dBScaleSuffix(QStringLiteral("dB10"), weighting.axisWeightMode());
        case NVHScale_dB20:        return dBScaleSuffix(QStringLiteral("dB20"), weighting.axisWeightMode());
        }
        return QString();
    }

private:
    QString dBScaleSuffix(const QString& tag, int weightMode) const
    {
        QString text = QStringLiteral("(Scale: %1").arg(tag);
        if (weightMode >= 1 && weightMode <= 4)
        {
            //映射表 {1:'A',2:'B',3:'C',4:'U'}——第 4 档 U（不计权）；旧线性
            //'A'+(mode-1) 推算第 4 档错出 'D'（design D13，2026-11-20 用户裁定「修复」）
            QChar letter = 'A';
            switch (weightMode) {
            case 1: letter = 'A'; break;
            case 2: letter = 'B'; break;
            case 3: letter = 'C'; break;
            case 4: letter = 'U'; break;
            }
            text += QStringLiteral("(%1)").arg(letter);   //dB20(A)/B/C/U——计权=无省略字母（spec 3.3 权威形态）
        }
        const double ref = scale == NVHScale_dB10 ? db10Ref : db20Ref;
        //参考值整数形态按一位小数呈现（spec 例 "Ref=1.0"），非整数走工程记法
        //（2026-11-23 用户裁定字面口径"20e-12"）——与显示选项框/曲线属性页
        //共用 PostCurve::curveSciRefText 一条规则，"口径一致"落成同一实现
        const QString refText = ref == static_cast<long double>(static_cast<long long>(ref))
            ? QString::number(ref, 'f', 1)
            : PostCurve::curveSciRefText(ref, 6);
        return text + QStringLiteral(" (Ref=%1))").arg(refText);   //"(Scale: dB20 (Ref=20e-12))"
    }
};

//—— 柱状语境（NVHCtx_ShowBar）缩放档可用集与切复数分量重置规则
//（add-panel-contribution-analysis design D4/D5，模态柱状 R4 改齐）——

//柱状语境档可用集按复数分量两态：投影态 {Linear,%Plot}（%Plot=数据级换算，
//轴 Linear）；幅值态 {Linear,Log,dB10,dB20}（%Plot 不可达——数据级占比换算
//只对投影语义成立）。其余语境各有规格不适用此判定（Load/Show2D/Research
//全档可选、ShowPolar 仅 Linear）。
constexpr bool barScaleAllowed(int scale, bool projected)
{
    return projected
        ? (scale == NVHScale_Linear || scale == NVHScale_PercentPlot)
        : (scale == NVHScale_Linear || scale == NVHScale_Log
           || scale == NVHScale_dB10 || scale == NVHScale_dB20);
}

//切复数分量联动细则（design D4，模态面板同规则）：ShowBar 存量档不在新态
//可用集 → 重置为新态默认（投影→%Plot、幅值→Linear）；在集内则保留。
constexpr int resolveBarScaleOnComplexSwitch(int currentScale, bool projectedNew)
{
    return barScaleAllowed(currentScale, projectedNew)
        ? currentScale
        : (projectedNew ? NVHScale_PercentPlot : NVHScale_Linear);
}

//—— 极坐标语境（NVHCtx_ShowPolar）档可用集与切复数分量重置规则（add-panel-
//contribution-analysis design D12 裁定② + D4 面板分支，spec「显示选项语境
//规格（面板功能）」极坐标行）——

//极坐标档可用集按"首尾相接"形态两态：首尾相接（投影）档仅 Linear；非首尾
//相接（幅值-相位）档 {Linear,Log,dB10,dB20}（%Plot 置灰——数据级占比换算
//对极坐标向量语义不成立）。对话框 polar 分支置灰集与 updatePolarGating 运行
//时重算共用本纯规则（使能集纯逻辑单测锚点）
constexpr bool polarScaleAllowed(int scale, bool chainLinked)
{
    return chainLinked
        ? scale == NVHScale_Linear
        : (scale == NVHScale_Linear || scale == NVHScale_Log
           || scale == NVHScale_dB10 || scale == NVHScale_dB20);
}

//极坐标切档即重置（design D12 裁定②）：首尾相接↔非首尾相接切换（随复数分
//量联动，投影=首尾相接）总是重置为新档默认——首尾相接→Linear、非首尾相接
//→dB20；不套用 D4 的「在集内保留」细则（该细则仍仅约束 ShowBar）——字面
//对齐 spec 场景「切到非首尾相接后打开显示选项=默认 dB20」
constexpr int resolvePolarScaleOnComplexSwitch(bool chainLinkedNew)
{
    return chainLinkedNew ? NVHScale_Linear : NVHScale_dB20;
}

} // namespace PostWindow
