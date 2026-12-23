#include "NativeSignalTable.h"
#include "NativeMotionDocument.h"
#include "motion/functions/Function_Expr.h"
#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace MotionOcc {
namespace {
using Series=std::vector<double>;

Series numbers(const QJsonArray& array)
{
    Series result;
    result.reserve(array.size());
    for (const auto& x:array) result.push_back(x.toDouble());
    return result;
}

// 两端各添加两段斜率。虚拟节点与最近的实区间等长，沿端部二次多项式延伸。
Series localSlopes(const Series& x,const Series& y)
{
    const auto n=x.size();
    Series m(n+3),s(n);
    for (size_t i=0;i+1<n;++i) m[i+2]=(y[i+1]-y[i])/(x[i+1]-x[i]);
    const double l=2.*(x[1]-x[0])/(x[2]-x[0])*(m[3]-m[2]);
    const double r=2.*(x[n-1]-x[n-2])/(x[n-1]-x[n-3])*(m[n]-m[n-1]);
    m[1]=m[2]-l; m[0]=m[2]-2.*l;
    m[n+1]=m[n]+r; m[n+2]=m[n]+2.*r;
    for (size_t i=0;i<n;++i) {
        const auto a=std::abs(m[i+3]-m[i+2]),b=std::abs(m[i+1]-m[i]);
        s[i]=(a+b)>0.?(a*m[i+1]+b*m[i+2])/(a+b):.5*(m[i+1]+m[i+2]);
    }
    return s;
}

// 二阶导数连续。首末区间的三阶导数由最近四点的三阶差商决定。
Series globalSlopes(const Series& x,const Series& y)
{
    const size_t n=x.size();
    Series h(n-1),m(n-1),diag(n),lower(n),upper(n),rhs(n),s(n);
    for (size_t i=0;i+1<n;++i) {
        h[i]=x[i+1]-x[i];
        m[i]=(y[i+1]-y[i])/h[i];
    }
    for (size_t i=1;i+1<n;++i) {
        lower[i]=h[i-1];upper[i]=h[i];diag[i]=2.*(h[i-1]+h[i]);
        rhs[i]=6.*(m[i]-m[i-1]);
    }
    auto third=[&](size_t i){
        const auto left=(m[i+1]-m[i])/(x[i+2]-x[i]);
        const auto right=(m[i+2]-m[i+1])/(x[i+3]-x[i+1]);
        return 6.*(right-left)/(x[i+3]-x[i]);
    };
    diag[0]=-1.;upper[0]=1.;rhs[0]=h[0]*third(0);
    lower[n-1]=-1.;diag[n-1]=1.;rhs[n-1]=h[n-2]*third(n-4);
    for (size_t i=1;i<n;++i) {
        const double factor=lower[i]/diag[i-1];
        diag[i]-=factor*upper[i-1];rhs[i]-=factor*rhs[i-1];
    }
    rhs.back()/=diag.back();
    for (size_t i=n-1;i>0;--i) rhs[i-1]=(rhs[i-1]-upper[i-1]*rhs[i])/diag[i-1];
    for (size_t i=0;i+1<n;++i) s[i]=m[i]-h[i]*(2.*rhs[i]+rhs[i+1])/6.;
    s.back()=m.back()+h.back()*(rhs[n-2]+2.*rhs.back())/6.;
    return s;
}
struct Curve {
    Series y,slope;
    double eval(const Series& x,double t,int order,bool linear) const
    {
        if (linear && (t<x.front() || t>=x.back())) {
            const auto k=t<x.front()?size_t{0}:x.size()-1;
            return order==2?0.:order==1?slope[k]:y[k]+slope[k]*(t-x[k]);
        }
        const auto right=std::upper_bound(x.cbegin(),x.cend(),t);
        auto k=std::clamp<size_t>(size_t(right-x.cbegin()),1,x.size()-1)-1;
        const double h=x[k+1]-x[k],m=(y[k+1]-y[k])/h,u=t-x[k];
        const double a=y[k],b=slope[k],c=(3.*m-2.*b-slope[k+1])/h,d=(b+slope[k+1]-2.*m)/(h*h);
        return order==2?2.*c+6.*u*d:order==1?b+u*(2.*c+3.*u*d):a+u*(b+u*(c+u*d));
    }
};
}

QString validateTableFunction(const NativeMotionDocument& doc,const QJsonObject& f)
{
    const auto table=doc.entity("splineTables",f["tableId"].toInt(-1));
    if (table.isEmpty() || !table["enabled"].toBool(true)) return "所选曲线不存在或已停用";
    if (f["method"]!="Cubic" && f["method"]!="Akima") return "曲线插值方法无效";
    const int order=f["order"].toInt(-1);
    if (order<0 || order>2 || (order && !table["levels"].toArray().isEmpty())) return "导数仅适用于单层曲线的一阶或二阶";
    if (!f["scale"].isDouble() || !std::isfinite(f["scale"].toDouble())) return "曲线输出换算系数无效";
    for (auto field:{"abscissa","level"}) {
        const auto expr=f[field].toString().trimmed();
        if (expr.isEmpty() || expr.size()>8192) return "横坐标或层值表达式缺失或过长";
        try {
            if (!motion::MotionFunction_Expr(expr.toStdString()).IsValid()) return "横坐标或层值表达式无效";
        } catch (const std::exception&) {return "横坐标或层值表达式无效";}
    }
    return {};
}

struct NativeSignalTable::Impl {
    Series x,z;
    std::vector<Curve> curves;
    bool linear=false;
    int order=0;
    double scale=1;
    motion::MotionFunction_Expr abscissa,level;
    Impl(const QJsonObject& table,const QJsonObject& f):
        x(numbers(table["x"].toArray())),z(numbers(table["levels"].toArray())),linear(table["linearEnds"].toBool()),
        order(f["order"].toInt()),scale(f["scale"].toDouble()),
        abscissa(f["abscissa"].toString().toStdString()),level(f["level"].toString().toStdString())
    {
        for (const auto& v:table["values"].toArray()) {
            auto y=numbers(v.toArray());
            auto slope=f["method"]=="Cubic"?globalSlopes(x,y):localSlopes(x,y);
            for (auto s:slope) if (!std::isfinite(s)) throw std::runtime_error("曲线节点间距或数据范围导致斜率无效。");
            curves.push_back({std::move(y),std::move(slope)});
        }
    }
    double interpolate(double a,double b) const
    {
        if (!std::isfinite(a) || !std::isfinite(b)) throw std::runtime_error("曲线的横坐标或层值不是有限数值。");
        const auto row=[&](size_t i){return curves[i].eval(x,a,order,linear);};
        if (z.empty()) return row(0);
        const size_t k=std::clamp<size_t>(size_t(std::upper_bound(z.begin(),z.end(),b)-z.begin()),1,z.size()-1)-1;
        const auto v=row(k);
        return v+(b-z[k])/(z[k+1]-z[k])*(row(k+1)-v);
    }
};
NativeSignalTable::NativeSignalTable(const NativeMotionDocument& doc,const QJsonObject& f)
{
    auto error=validateTableFunction(doc,f);
    if (!error.isEmpty()) throw std::runtime_error(error.toUtf8().constData());
    const auto table=doc.entity("splineTables",f["tableId"].toInt(-1));
    error=validateSignalTable(table);
    if (!error.isEmpty()) throw std::runtime_error(error.toUtf8().constData());
    data=std::make_shared<Impl>(table,f);
}
double NativeSignalTable::value(double time,double x,double v) const
{
    const auto a=data->abscissa.Evaluate(time,x,v),b=data->level.Evaluate(time,x,v);
    const auto y=data->scale*data->interpolate(a,b);
    if (!std::isfinite(y)) throw std::runtime_error("曲线求值超出有效范围，请检查横坐标与端部外推设置。");
    return y;
}
} // namespace MotionOcc
