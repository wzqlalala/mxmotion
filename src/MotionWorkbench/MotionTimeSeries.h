#pragma once

#include <QVector>
#include <QString>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MotionTimeSeries {
using Samples=QVector<double>;
enum class Status {
    Ok, TooShort, SizeMismatch, Missing, TimeReversal, Simultaneous,
    Unrepresentable, NonUniform, InvalidCutoff, FilterSpan
};
struct Grid {
    Status status=Status::TooShort;
    double dt=0., shortest=0., longest=0.;
    bool uniform=false;
};

// 时间单位为秒。不排序、不填零、不对极短物理量强行增加时长。
inline Grid inspect(const Samples& t,const Samples& y,bool allowSameTime=false) {
    Grid g;
    if(t.size()!=y.size()) {g.status=Status::SizeMismatch;return g;}
    if(t.size()<2)return g;
    g.shortest=std::numeric_limits<double>::infinity();
    for(int i=0;i<t.size();++i) {
        if(!std::isfinite(t[i]) || !std::isfinite(y[i])) {g.status=Status::Missing;return g;}
        if(i==0)continue;
        const double h=t[i]-t[i-1];
        if(h<0.) {g.status=Status::TimeReversal;return g;}
        if(!allowSameTime && h==0.) {g.status=Status::Simultaneous;return g;}
        g.shortest=std::min(g.shortest,h);
        g.longest=std::max(g.longest,h);
    }
    g.dt=(t.back()-t.front())/(t.size()-1);
    if(!(g.dt>0.) || !std::isfinite(g.dt)) {g.status=Status::Unrepresentable;return g;}
    const double roundoff=8.*std::numeric_limits<double>::epsilon()*
                          std::max(std::abs(t.front()),std::abs(t.back()));
    // 区分测时浮点舍入和真实加密。容差最多放宽到平均间隔的千分之一。
    const double tolerance=std::min(.001*g.dt,1.e-8*g.dt+roundoff);
    g.uniform=g.dt-g.shortest<=tolerance && g.longest-g.dt<=tolerance;
    g.status=Status::Ok;
    return g;
}

// 本入口为严格模式。不等距输入应先明确重采样方式及带宽，避免自动抹去窄脉冲。
inline Status spectralGrid(const Samples& t,const Samples& y,int minCount=8) {
    const auto g=inspect(t,y);
    if(g.status!=Status::Ok)return g.status;
    if(t.size()<minCount)return Status::TooShort;
    if(!std::isfinite(1./g.dt))return Status::Unrepresentable;
    return g.uniform?Status::Ok:Status::NonUniform;
}
inline Status lowPassGrid(const Samples& t,const Samples& y,double hz,int minCount=8) {
    const auto state=spectralGrid(t,y,minCount);
    if(state!=Status::Ok)return state;
    const double fs=(t.size()-1)/(t.back()-t.front());
    return std::isfinite(hz) && hz>0. && hz<fs*.5 ? Status::Ok:Status::InvalidCutoff;
}

// 一、二阶导数来自同一局部二次多项式。首尾三点单边，两点时只定义一阶斜率。
inline Status derivative(const Samples& t,const Samples& y,Samples& output,bool second=false) {
    const auto g=inspect(t,y);
    if(g.status!=Status::Ok) {output.clear();return g.status;}
    Samples result(t.size());
    if(t.size()==2) {
        if(second) {output.clear();return Status::TooShort;}
        const double slope=(y[1]-y[0])/g.dt;
        if(!std::isfinite(slope)) {output.clear();return Status::Unrepresentable;}
        result.fill(slope);
    } else {
        for(int i=0;i<t.size();++i) {
            const int j=std::clamp(i,1,t.size()-2);
            const double a=t[j]-t[j-1],b=t[j+1]-t[j];
            const double left=(y[j]-y[j-1])/a, right=(y[j+1]-y[j])/b;
            const double diff=right-left;
            result[i]=second?2.*(diff/(a+b)):
                     i==0?left-(a/(a+b))*diff:
                     i==t.size()-1?right+(b/(a+b))*diff:
                     left+(a/(a+b))*diff;
            if(!std::isfinite(result[i])) {output.clear();return Status::Unrepresentable;}
        }
    }
    output.swap(result);return Status::Ok;
}

// 有限同刻事件左右值的间隔为零，下一段从事件后值出发。离散状态按前值保持。
inline Status integral(const Samples& t,const Samples& y,Samples& output,bool hold=false) {
    const auto g=inspect(t,y,true);
    if(g.status!=Status::Ok) {output.clear();return g.status;}
    Samples result(t.size(),0.);
    double sum=0.,correction=0.;
    for(int i=1;i<t.size();++i) {
        const double value=hold?y[i-1]:(.5*y[i-1]+.5*y[i]);
        const double delta=(t[i]-t[i-1])*value;
        const double next=sum+delta;
        correction+=std::abs(sum)>=std::abs(delta)?(sum-next)+delta:(delta-next)+sum;
        sum=next;
        result[i]=sum+correction;
        if(!std::isfinite(result[i])) {output.clear();return Status::Unrepresentable;}
    }
    output.swap(result);return Status::Ok;
}

inline QString diagnostic(Status status) {
    switch(status) {
    case Status::Missing: return QStringLiteral("存在缺测，不能跨过缺口计算。");
    case Status::TimeReversal: return QStringLiteral("时刻发生回退，请按采样顺序检查数据。");
    case Status::Simultaneous: return QStringLiteral("同一时刻有多条记录，请分段计算。");
    case Status::TooShort: return QStringLiteral("当前时段的有效采样点不足。");
    case Status::NonUniform: return QStringLiteral("低通滤波要求等间隔采样。");
    case Status::FilterSpan: return QStringLiteral("当前时段过短，滤波端部会影响整段结果。请扩大时段或调整截止频率。");
    case Status::InvalidCutoff: return QStringLiteral("截止频率必须为正，且小于采样率的一半。");
    case Status::Unrepresentable: return QStringLiteral("时标或幅值超出可计算范围。");
    case Status::SizeMismatch: return QStringLiteral("时刻和读数数量不一致。");
    case Status::Ok:return {};
    }
    return {};
}

// 单程为双线性变换二阶低通，双程在截止频率处的幅值比为 0.5。
// 共轭极点的模为 sqrt(a2)。两端各留出衰减至千分之一所需的点数，再作奇对称延拓。
inline Status lowPass(const Samples& t,const Samples& y,double cutoff,Samples& output,
                      int* minimumSamples=nullptr) {
    const auto fail=[&](Status reason) {output.clear();return reason;};
    if(minimumSamples)*minimumSamples=0;
    const auto status=lowPassGrid(t,y,cutoff);
    if(status!=Status::Ok)return fail(status);
    const double dt=(t.last()-t.first())/(t.size()-1);
    const double a=3.14159265358979323846*(cutoff*dt);
    const double s=std::sin(a),c=std::cos(a),z=std::sqrt(2.)*c*s;
    const double b=s*s/(1.+z),a1=2.*(s*s-c*c)/(1.+z),a2=(1.-z)/(1.+z);
    if (!(1.+a1+a2>0.) || !(1.-a1+a2>0.) || !(a2>0. && a2<1.))return fail(Status::Unrepresentable);
    const int n=y.size();
    const double width=std::max(6.,std::ceil(2.*std::log(.001)/std::log(a2)));
    if(!std::isfinite(width) || width>(std::numeric_limits<int>::max()-1)/2)return fail(Status::FilterSpan);
    const int pad=int(width);
    if(minimumSamples)*minimumSamples=2*pad+1;
    if(pad>(n-1)/2)return fail(Status::FilterSpan);
    if(n>std::numeric_limits<int>::max()-2*pad)return fail(Status::Unrepresentable);
    Samples series(n+2*pad);
    std::copy(y.cbegin(),y.cend(),series.begin()+pad);
    for(int i=1;i<=pad;++i) {
        series[pad-i]=y[0]+(y[0]-y[i]);
        series[pad+n-1+i]=y[n-1]+(y[n-1]-y[n-1-i]);
    }
    for(int pass=0;pass<2;++pass) {
        const double shift=series[0];
        double x1=0.,x2=0.,y1=0.,y2=0.;
        for(double& v:series) {
            const double x=v-shift;
            const double result=b*x+2.*b*x1+b*x2-a1*y1-a2*y2;
            x2=x1;x1=x;y2=y1;y1=result;
            v=shift+result;
            if(!std::isfinite(v))return fail(Status::Unrepresentable);
        }
        std::reverse(series.begin(),series.end());
    }
    output=series.mid(pad,n);
    return Status::Ok;
}

inline Status average(const Samples& t,const Samples& y,int count,Samples& output) {
    const auto status=inspect(t,y).status;
    if(status!=Status::Ok) {output.clear();return status;}
    if(count<2 || count>y.size()) {output.clear();return Status::TooShort;}
    Samples result(y.size());
    for (int i=0;i<y.size();++i) {
        const int lo=std::max(0,i-count/2),hi=std::min(y.size()-1,i+(count-1)/2);
        double sum=0.,correction=0.;
        for (int j=lo;j<=hi;++j) {
            const double value=y[j]/(hi-lo+1);
            const double next=sum+value;
            correction+=std::abs(sum)>=std::abs(value)?(sum-next)+value:(value-next)+sum;
            sum=next;
        }
        result[i]=sum+correction;
        if(!std::isfinite(result[i])) {output.clear();return Status::Unrepresentable;}
    }
    output.swap(result);return Status::Ok;
}

inline QString normalizedUnit(QString unit) {
    unit=unit.trimmed();
    if(unit.endsWith("/s2") || unit.endsWith("/s^2"))
        unit=unit.left(unit.lastIndexOf('/'))+QStringLiteral("/s²");
    return unit;
}
inline QString psdUnit(QString unit) {
    unit=normalizedUnit(unit);
    if (unit.isEmpty() || unit=="1")return QStringLiteral("1/Hz");
    if (unit.contains('/') || unit.contains(' ') || unit.contains('*') || unit.contains(QChar(0x00b7)) ||
        unit.contains(QChar(0x00b2)) || unit.contains(QChar(0x00b3)) || unit.contains('^'))
        unit="("+unit+")";
    return unit+QStringLiteral("²/Hz");
}
inline QString rateUnit(QString unit,int order) {
    unit=normalizedUnit(unit);
    if(unit.isEmpty())unit="1";
    if(unit.endsWith("/s"))return unit.chopped(2)+(order==2?QStringLiteral("/s³"):QStringLiteral("/s²"));
    if(unit.endsWith("/s²") || unit.endsWith("/s^2"))return unit.left(unit.lastIndexOf('/'))+
        (order==2?QStringLiteral("/s⁴"):QStringLiteral("/s³"));
    return unit+(order==2?QStringLiteral("/s²"):QStringLiteral("/s"));
}
inline QString integralUnit(QString unit) {
    unit=normalizedUnit(unit);
    if(unit.isEmpty() || unit=="1")return "s";
    if(unit.endsWith("/s"))return unit.chopped(2);
    if(unit.endsWith("/s²") || unit.endsWith("/s^2"))return unit.left(unit.lastIndexOf('/'))+"/s";
    return unit+QStringLiteral("·s");
}
} // namespace MotionTimeSeries
