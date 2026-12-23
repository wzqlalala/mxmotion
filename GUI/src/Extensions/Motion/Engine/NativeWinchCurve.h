#pragma once
#pragma execution_character_set("utf-8")

#include <QJsonArray>
#include <QJsonValue>
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <cmath>
#include <vector>

namespace MotionOcc {

// 单端无应力放绳量，正值放出。输入为全局时刻和相对初始自由长度的累计增量。
// 端点零速接常值。默认保形，平滑曲线可改用二阶导数连续的三次样条。
class NativeWinchCurve {
public:
    struct Sample {
        double payoutMm=0.;
        double speedMmS=0.;
    };

    bool empty() const { return points.empty(); }
    double minimumPayout() const { return minimum; }
    double maximumPayout() const { return maximum; }

    QString configure(const QJsonObject& row,bool end=false) {
        const auto prefix=end?QStringLiteral("endWinch"):QStringLiteral("winch");
        return read(row.value(prefix+"Payout"),row.value(prefix+"Interpolation").toString("ShapePreserving"));
    }
    QString read(const QJsonValue& table,bool smooth=false) {
        return read(table,smooth?QStringLiteral("CubicSpline"):QStringLiteral("ShapePreserving"));
    }
    QString read(const QJsonValue& table,const QString& law) {
        const bool smooth=law=="CubicSpline";
        const bool rest=law=="CubicRest" || law=="QuinticRest";
        if (!smooth && !rest && law!="ShapePreserving")
            return QStringLiteral("请选择有效的卷筒收放插值方式。");
        if (table.isUndefined()) { points.clear(); minimum=maximum=0.; return {}; }
        if (!table.isArray()) return QStringLiteral("收放曲线应为时间与放绳量的两列表格。");
        const auto rows=table.toArray();
        if (rows.size()>32768) return QStringLiteral("收放曲线最多支持 32768 个时刻。");
        if (rows.size()==1) return QStringLiteral("收放曲线至少需要两行数据。");
        std::vector<Point> next;
        next.reserve(rows.size());
        for (const auto& v:rows) {
            const auto row=v.toArray();
            const int i=static_cast<int>(next.size());
            if (row.size()!=2 || !row[0].isDouble() || !row[1].isDouble() ||
                !std::isfinite(row[0].toDouble()) || !std::isfinite(row[1].toDouble()))
                return QStringLiteral("第 %1 行需要时间和放绳量两个有效数值。").arg(i+1);
            const double t=row[0].toDouble(), y=row[1].toDouble();
            if (!i && (t!=0. || y!=0.))
                return QStringLiteral("收放曲线应从 0 s、0 mm 开始。请在原长定义中设置初始状态。");
            if (i && !(t>next.back().t))
                return QStringLiteral("第 %1 行的时间应大于上一行。").arg(i+1);
            if (i) {
                const double h=t-next.back().t;
                if (!std::isfinite(1./h) || !std::isfinite(4.*((y-next.back().y)/h)))
                    return QStringLiteral("第 %1 行的收放速度超出范围。请检查时间间隔和放绳量。").arg(i+1);
            }
            next.push_back({t,y,0.});
        }
        double low=0.,high=0.;
        for (const auto& p:next) {
            low=std::min(low,p.y);
            high=std::max(high,p.y);
        }
        // 三次样条的三对角系统采用两端给定零斜率。逐行按左右间隔之和缩放。
        std::vector<double> upper(smooth?next.size():0,0.);
        for (size_t i=1;i+1<next.size();++i) {
            Point& p=next[i];
            const double a=p.t-next[i-1].t, b=next[i+1].t-p.t;
            const double left=(p.y-next[i-1].y)/a, right=(next[i+1].y-p.y)/b;
            if (rest) continue;
            if (smooth) {
                const double l=b/(a+b),r=a/(a+b);
                const double pivot=2.-l*upper[i-1];
                upper[i]=r/pivot;
                p.slope=(3.*(l*left+r*right)-l*next[i-1].slope)/pivot;
                continue;
            }
            if (left==0. || right==0. || std::signbit(left)!=std::signbit(right)) continue;
            const double fraction=a/(a+b);
            const double w=(2.-fraction)/3.;
            p.slope=std::abs(left)<=std::abs(right) ?
                left/(w+(1.-w)*(left/right)) : right/((1.-w)+w*(right/left));
        }
        if (smooth && !next.empty()) {
            for (size_t i=next.size()-1;i>1;--i)
                next[i-1].slope-=upper[i-1]*next[i].slope;
        }
        for (size_t i=1;i<next.size();++i) {
            if (!range(next[i-1],next[i],low,high))
                return QStringLiteral("收放曲线第 %1 段超出计算范围。请检查时间与长度。").arg(i);
        }
        quintic=law=="QuinticRest";
        minimum=low;
        maximum=high;
        points.swap(next);
        return {};
    }

    Sample at(double seconds) const {
        if (points.empty() || seconds<=0.) return {};
        if (seconds>=points.back().t) return {points.back().y,0.};
        const auto p=std::upper_bound(points.begin(),points.end(),seconds,
            [](double t,const Point& point){return t<point.t;});
        if (p==points.begin() || p==points.end()) return {};
        const auto& a=*(p-1);
        const double h=p->t-a.t,u=(seconds-a.t)/h;
        if (quintic) {
            const double v=1.-u,d=p->y-a.y;
            // 两端位移、速度和加速度连续。反向求值避免末端多项式相消。
            const auto fraction=[](double x){return x*x*x*(10.+x*(-15.+6.*x));};
            return {u<=.5?a.y+d*fraction(u):p->y-d*fraction(v),30.*u*u*v*v*(d/h)};
        }
        return interpolate(a,*p,u);
    }
private:
    struct Point { double t,y,slope; };
    bool quintic=false;
    double minimum=0.,maximum=0.;
    std::vector<Point> points;

    static Sample interpolate(const Point& a,const Point& b,double u) {
        const double h=b.t-a.t, v=1.-u;
        const double delta=b.y-a.y;
        const double value=a.y+u*u*(1.+2.*v)*delta+u*v*h*(v*a.slope-u*b.slope);
        const double speed=6.*u*v*(delta/h)+v*(1.-3.*u)*a.slope+u*(3.*u-2.)*b.slope;
        return {value,speed};
    }
    // 曲线在采样点间也可能回转。求一阶导数在段内的实根，再校验全程自由长度。
    static bool range(const Point& a,const Point& b,double& low,double& high) {
        const double h=b.t-a.t, d=(b.y-a.y)/h;
        const double s=std::max({std::abs(a.slope),std::abs(b.slope),std::abs(d)});
        if (s==0.) return true;
        if (!std::isfinite(s) || !std::isfinite(h*s) || !std::isfinite(4.*s)) return false;
        const double l=a.slope/s,r=b.slope/s,k=d/s;
        const double A=3.*(l+r-2.*k),B=6.*k-4.*l-2.*r,C=l;
        const auto probe=[&](double u) {
            if (!(u>0. && u<1.)) return true;
            const double y=interpolate(a,b,u).payoutMm;
            if (!std::isfinite(y)) return false;
            low=std::min(low,y);high=std::max(high,y);
            return true;
        };
        if (A==0.) return B==0. || probe(-C/B);
        const double disc=B*B-4.*A*C;
        if (disc<0.) return true;
        const double q=-.5*(B+std::copysign(std::sqrt(disc),B));
        return probe(q/A) && (q==0. || probe(C/q));
    }
};
} // namespace MotionOcc
