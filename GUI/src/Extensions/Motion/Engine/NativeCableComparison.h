#pragma once

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// 每次仅比较一根线的一个原生标量。禁止以显示名、列表位置或跨工程的局部编号猜配。
namespace MotionOcc::CableComparison {

struct Run {
    std::string runId;         // 单次运行的唯一标识
    std::string studyKey;      // 已核对的同一任务、时间基准和载荷工况
    std::string cableKey;      // 已核对的跨方案线号，含分支路径
    int sourceId = -1;         // 在该运行快照内的局部编号，允许两边不同
    std::size_t frameCount = 0;
    bool verified = false;     // 输入快照、结果归属、对象映射及通道唯一性已核实
    bool complete = false;
};

struct Sample { double seconds=0., value=0.; };
struct Stage {
    std::string key;           // 同一动作、同一发生次序
    double beginS=0., endS=0.; // 绝对时刻
};
struct Trace {
    Run run;
    std::string sourceType, variable, unit;
    int components = 0;
    std::vector<Sample> frames; // 未筛选的全部原始帧，下标即原始行号（从 0 起）
    std::optional<Stage> stage;
    int globalAxis=-1; // 夹具载荷取全局 X/Y/Z 分量时为 0/1/2，合量及其余标量为 -1。
};

enum class Direction { Above, Below };
struct Limit {
    Direction direction=Direction::Above;
    double value=0.;
    std::string unit;
};
struct Request {
    double fromS=0., toS=0.;    // 闭区间。stageKey 非空时使用各自动作开始后的秒数
    double maxGapS=0.;          // 覆盖所允许的最大原始采样间隔，必须显式指定
    std::string stageKey;
    std::optional<Limit> limit; // 关闭时无超限结果，不返回伪零
};

struct Point {
    std::size_t row;
    double seconds;            // 原始运行时间，可定位原始帧
    double value;
};
struct Crossing {
    double seconds;            // 超限集合的左边界，可介于两帧，不是首个超限帧
    std::size_t leftRow, rightRow;
    bool activeAtStart;        // 窗口起点已经超限，不确定更早的首次发生时刻
};
struct Exposure {
    double durationS = 0.;     // 区间内逐段线性估计
    std::optional<Crossing> first;
    std::optional<Point> firstSample; // 仅区间内实际超限的原始帧
};
struct Summary {
    Run run;
    double beginS = 0., endS = 0.; // 各自绝对时间
    double widestGapS = 0.;
    std::size_t samples = 0;
    Point low{}, high{};        // 只统计闭区间内原始帧，出现并列时取最早
    std::optional<Exposure> exposure;
};
struct Delta {
    double low, high;           // B - A，两边独立取极值
    double lowTimeS, highTimeS; // 比较相对各自窗口起点的发生时刻
    std::optional<double> durationS, firstTimeS;
};
struct Comparison {
    std::string sourceType, variable, unit;
    Request request;
    Summary a, b;
    Delta delta;
    int globalAxis=-1;
};
enum class Status {
    Ok, InvalidRequest, Unverified, Incomplete, MissingIdentity, SameRun,
    DifferentStudy, DifferentCable, DifferentQuantity, UnitMismatch,
    Unsupported, NoData, CountMismatch, InvalidValue, InvalidTime,
    WrongStage, StageBoundary, NotCovered, SamplingGap, NoNativeSample, NumericFailure
};
enum class Side { Pair, A, B };
struct Result {
    Status status;
    Side side;
    std::optional<Comparison> data; // 不可比较时不提供任何差值
};

namespace detail {
inline bool blank(const std::string& s) { return s.find_first_not_of(" \r\n\t")==std::string::npos; }
inline bool finite(double v) { return std::isfinite(v); }

// 仅对明确载荷支持分量。逐轮下标、离散状态及因阈值而变化的百分数不参与。
inline const char* nativeUnit(const Trace& t) {
    if (t.components!=1) return nullptr;
    const bool flex=t.sourceType=="flexibleCables";
    const bool rope=t.sourceType=="pulleyCables";
    const auto& v=t.variable;
    if (t.globalAxis < -1 || t.globalAxis>2) return nullptr;
    if (t.globalAxis>=0 && (!flex || (v!="CableContactForce" && v.compare(0,10,"ClampForce") && v.compare(0,11,"ClampTorque")))) return nullptr;
    if ((flex||rope) && (v=="MaxTension" || v=="MinTension")) return "N";
    if (flex) {
        // 夹具合量或有符号分量，显式核对端号或路径点编号。
        if (v.compare(0,10,"ClampForce")==0 || v.compare(0,11,"ClampTorque")==0) {
            const bool force=v.compare(0,10,"ClampForce")==0;
            const auto suffix=v.substr(force?10:11);
            if (suffix=="I" || suffix=="J" || (suffix.size()>=2 && suffix[0]=='_' && suffix[1]!='0' &&
                suffix.find_first_not_of("0123456789",1)==std::string::npos)) return force?"N":"N·mm";
            return nullptr;
        }
        if (v=="PeakCurvature") return "1/mm";
        if (v=="MinBendRadius" || v=="CenterlineLength" || v=="CableContactDepth" || v=="SpanAllowance") return "mm";
        if (v=="CableContactNormal" || v=="CableContactForce") return "N";
        if (v=="MaxEquivalentStress") return "MPa";
        if (v=="MaxBendingMoment" || v=="MaxTorsionalMoment") return "N·mm";
    }
    if (rope && v=="TotalLength") return "mm";
    return nullptr;
}
inline bool validValue(const Trace& t,double v) {
    if (!finite(v)) return false;
    if (t.globalAxis>=0) return nativeUnit(t)!=nullptr;
    if (t.variable=="MinBendRadius" || t.variable=="CenterlineLength" || t.variable=="TotalLength")
        return v>0.;
    if (t.sourceType=="flexibleCables" && t.variable=="SpanAllowance") return true;
    // 梁的轴力可以有符号。弯矩通道记录幅值。
    if (t.sourceType=="flexibleCables" && (t.variable=="MaxTension" || t.variable=="MinTension"))
        return true;
    return v>=0.;
}
inline bool outside(double x,const Limit& q) {
    return q.direction==Direction::Above ? x>q.value : x<q.value;
}

// 只化解十进制加法的几位舍入差，如 0.2+0.1 与 0.3。
// 不允许用时间容差把同一对相邻帧同时吸附到一个边界。
inline bool coincides(double x,double y,double gap) {
    const double distance=std::abs(x-y);
    return distance<=8.*std::numeric_limits<double>::epsilon()*std::fmax(x,y)
        && distance<=1.e-9*gap;
}

// 在完整原始段上算交点，然后和窗口求交。不能把窗外的实测峰值带入窗口。
inline bool integrate(const Sample& a,const Sample& b,std::size_t i,
                      const Limit& lim,Summary& s,double& correction) {
    const bool left=outside(a.value,lim),right=outside(b.value,lim);
    if (!left && !right) return true;
    double lo=a.seconds,hi=b.seconds;
    if (left!=right) {
        const double change=b.value-a.value;
        if (!finite(change) || change==0.) return false;
        const double u=(lim.value-a.value)/change;
        if (!(u>=0. && u<=1.)) return false;
        const double root=lim.value==b.value ? b.seconds :
            std::fma(u,b.seconds-a.seconds,a.seconds);
        if (!(root>=a.seconds && root<=b.seconds)) return false;
        if (lim.value!=a.value && lim.value!=b.value && (root==a.seconds || root==b.seconds))
            return false; // 时间量级不足以分开根和相邻帧
        if (left) hi=root;
        else lo=root;
    }
    const bool activeAtStart=lo<s.beginS || (lo==s.beginS && left);
    if (lo<s.beginS) lo=s.beginS;
    if (hi>s.endS) hi=s.endS;
    if (hi<=lo) return true;
    auto& e=*s.exposure;
    if (!e.first) e.first=Crossing{lo,i-1,i,activeAtStart};
    const double y=(hi-lo)-correction;
    const double sum=e.durationS+y;
    correction=(sum-e.durationS)-y;
    e.durationS=sum;
    return finite(sum);
}

inline Status summarize(const Trace& t,const Request& q,Summary& s) {
    if (!t.run.verified) return Status::Unverified;
    if (!t.run.complete) return Status::Incomplete;
    if (blank(t.run.runId)||blank(t.run.studyKey)||blank(t.run.cableKey)||t.run.sourceId<0)
        return Status::MissingIdentity;
    if (t.frames.empty()) return Status::NoData;
    if (t.frames.size()!=t.run.frameCount) return Status::CountMismatch;
    const auto unit=nativeUnit(t);
    if (!unit) return Status::Unsupported;
    if (t.unit!=unit || (q.limit && q.limit->unit!=unit)) return Status::UnitMismatch;
    s.run=t.run;
    s.beginS=q.fromS;
    s.endS=q.toS;
    if (!q.stageKey.empty()) {
        if (!t.stage || t.stage->key!=q.stageKey) return Status::WrongStage;
        const auto& stage=*t.stage;
        if (!finite(stage.beginS) || !finite(stage.endS) || stage.beginS<0. || stage.endS<stage.beginS)
            return Status::WrongStage;
        s.beginS+=stage.beginS;
        s.endS+=stage.beginS;
        if (!finite(s.endS) || (q.toS>q.fromS && s.endS<=s.beginS)) return Status::NumericFailure;
        if (std::abs((s.beginS-stage.beginS)-q.fromS)>1.e-9*q.maxGapS ||
            std::abs((s.endS-stage.beginS)-q.toS)>1.e-9*q.maxGapS) return Status::NumericFailure;
        if (s.endS>stage.endS && !coincides(s.endS,stage.endS,q.maxGapS)) return Status::NotCovered;
    }
    const double requestedBegin=s.beginS,requestedEnd=s.endS;
    bool beginMatched=false,endMatched=false;
    for (std::size_t i=0;i<t.frames.size();++i) {
        const auto& f=t.frames[i];
        if (!finite(f.seconds)||f.seconds<0.||(i && f.seconds<=t.frames[i-1].seconds))
            return Status::InvalidTime;
        if (!validValue(t,f.value)) return Status::InvalidValue;
        if (coincides(f.seconds,requestedBegin,q.maxGapS)) {
            if (beginMatched) return Status::NumericFailure;
            beginMatched=true;
            s.beginS=f.seconds;
        }
        if (coincides(f.seconds,requestedEnd,q.maxGapS)) {
            if (endMatched) return Status::NumericFailure;
            endMatched=true;
            s.endS=f.seconds;
        }
    }
    if (q.toS>q.fromS && s.endS<=s.beginS) return Status::NumericFailure;
    if (t.frames.front().seconds>s.beginS || t.frames.back().seconds<s.endS)
        return Status::NotCovered;
    if (q.limit) s.exposure.emplace();
    double correction=0.;
    for (std::size_t i=0;i<t.frames.size();++i) {
        const auto& f=t.frames[i];
        if (i && t.frames[i-1].seconds>s.endS) break;
        if (f.seconds>=s.beginS && f.seconds<=s.endS) {
            const Point point{i,f.seconds,f.value};
            if (!s.samples || point.value<s.low.value) s.low=point;
            if (!s.samples || point.value>s.high.value) s.high=point;
            ++s.samples;
            if (q.limit && !s.exposure->firstSample && outside(f.value,*q.limit))
                s.exposure->firstSample=point;
        }
        if (!i || f.seconds<=s.beginS || s.endS<=s.beginS) continue;
        const auto& prev=t.frames[i-1];
        if (prev.seconds>=s.endS) continue;
        if (!q.stageKey.empty() &&
            ((prev.seconds<t.stage->beginS && !coincides(prev.seconds,t.stage->beginS,q.maxGapS)) ||
             (f.seconds>t.stage->endS && !coincides(f.seconds,t.stage->endS,q.maxGapS))))
            return Status::StageBoundary; // 不跨动作边界插值
        const double gap=f.seconds-prev.seconds;
        if (gap>s.widestGapS) s.widestGapS=gap;
        // .101-.100 等十进制时间差有舍入误差。仅给上限极小的相对余量。
        if (gap>q.maxGapS && gap-q.maxGapS>1.e-10*q.maxGapS) return Status::SamplingGap;
        if (q.limit && !integrate(prev,f,i,*q.limit,s,correction)) return Status::NumericFailure;
    }
    if (!s.samples) return Status::NoNativeSample;
    if (s.exposure && s.exposure->firstSample && !s.exposure->first) {
        if (s.beginS!=s.endS) return Status::NumericFailure;
        const auto row=s.exposure->firstSample->row;
        s.exposure->first=Crossing{s.beginS,row,row,true};
    }
    return Status::Ok;
}
} // namespace detail

inline Result compare(const Trace& a,const Trace& b,const Request& q) {
    const auto reject=[](Status why,Side side=Side::Pair){return Result{why,side,std::nullopt};};
    if (!detail::finite(q.fromS)||!detail::finite(q.toS)||q.fromS<0.||q.toS<q.fromS||
        !detail::finite(q.maxGapS)||q.maxGapS<=0.||(!q.stageKey.empty() && detail::blank(q.stageKey))||
        (q.limit && (!detail::finite(q.limit->value) || detail::blank(q.limit->unit) ||
         (q.limit->direction!=Direction::Above && q.limit->direction!=Direction::Below))))
        return reject(Status::InvalidRequest);
    Comparison pair{};
    const auto sa=detail::summarize(a,q,pair.a);
    if (sa!=Status::Ok) return reject(sa,Side::A);
    const auto sb=detail::summarize(b,q,pair.b);
    if (sb!=Status::Ok) return reject(sb,Side::B);
    if (a.run.runId==b.run.runId) return reject(Status::SameRun);
    if (a.run.studyKey!=b.run.studyKey) return reject(Status::DifferentStudy);
    if (a.run.cableKey!=b.run.cableKey) return reject(Status::DifferentCable);
    if (a.sourceType!=b.sourceType || a.variable!=b.variable || a.globalAxis!=b.globalAxis) return reject(Status::DifferentQuantity);
    pair.sourceType=a.sourceType;
    pair.variable=a.variable;
    pair.unit=a.unit;
    pair.globalAxis=a.globalAxis;
    pair.request=q;

    const auto& x=pair.a;
    const auto& y=pair.b;
    const auto lag=[&](double left,double right){return (right-y.beginS)-(left-x.beginS);};
    auto& d=pair.delta;
    d.low=y.low.value-x.low.value;
    d.high=y.high.value-x.high.value;
    if (!detail::finite(d.low)||!detail::finite(d.high)) return reject(Status::NumericFailure);
    d.lowTimeS=lag(x.low.seconds,y.low.seconds);
    d.highTimeS=lag(x.high.seconds,y.high.seconds);
    if (q.limit) {
        d.durationS=y.exposure->durationS-x.exposure->durationS;
        if (x.exposure->first && y.exposure->first &&
            !x.exposure->first->activeAtStart && !y.exposure->first->activeAtStart)
            d.firstTimeS=lag(x.exposure->first->seconds,y.exposure->first->seconds);
    }
    return {Status::Ok,Side::Pair,std::move(pair)};
}
} // namespace MotionOcc::CableComparison
