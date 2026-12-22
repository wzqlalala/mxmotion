#pragma once
#include "NativePhysicalInput.h"
#include <QJsonObject>
#include <QString>
#include <cmath>
#include <algorithm>

namespace MotionOcc::ParameterExchange {

// 值和限制都按源单位解析。保留数值的小数精度，只有带单位或算式才需要重写。
inline bool number(QString& text, const QString& unit, double& value, QString& why)
{
    text=text.trimmed();
    bool scalar=false;
    value=text.toDouble(&scalar);
    if (!scalar) {
        if (text.isEmpty() || !parsePhysicalValue(text,unit.isEmpty()?QStringLiteral("1"):unit,value,why))
            return false;
        text=QString::number(value,'g',15);
        if(text.toDouble()!=value)text=QString::number(value,'g',17);
    }
    if (!std::isfinite(value)) {
        why=QStringLiteral("请输入有限数值。");
        return false;
    }
    return true;
}

inline QString limitText(const QJsonValue& v)
{
    if (v.isDouble()) return QString::number(v.toDouble(),'g',17);
    if (v.isNull() || v.isUndefined()) return {};
    return v.isString()?v.toString().trimmed():QStringLiteral("无效范围");
}

inline bool checkLimits(double value, const QString& unit, QString& lower, QString& upper, QString& why)
{
    lower=lower.trimmed();
    upper=upper.trimmed();
    const auto label=unit.isEmpty()?QString():QStringLiteral(" ")+unit;
    double lo=0.,hi=0.;
    if (!lower.isEmpty() && !number(lower,unit,lo,why)) {
        why=QStringLiteral("下限 %1 无效。%2").arg(lower,why);
        return false;
    }
    if (!upper.isEmpty() && !number(upper,unit,hi,why)) {
        why=QStringLiteral("上限 %1 无效。%2").arg(upper,why);
        return false;
    }
    if (!lower.isEmpty() && !upper.isEmpty() && lo>hi) {
        why=QStringLiteral("下限 %1 不能大于上限 %2%3。").arg(lower,upper,label);
        return false;
    }
    const auto differs=[value](double v) {
        return std::abs(value-v)>1.e-12*std::max(1.,std::abs(v));
    };
    if ((!lower.isEmpty() && value<lo && differs(lo)) ||
        (!upper.isEmpty() && value>hi && differs(hi))) {
        why=QStringLiteral("超出一维参数范围。");
        if (!lower.isEmpty()) why+=QStringLiteral("下限 %1%2。").arg(lower,label);
        if (!upper.isEmpty()) why+=QStringLiteral("上限 %1%2。").arg(upper,label);
        return false;
    }
    return true;
}

template<class Parameter>
bool editedValue(const Parameter& p, QString& value, QString fallbackUnit, QString& why)
{
    const auto type=p.valueType.toLower();
    if(type=="string")return true;
    value=value.trimmed();
    if(type=="boolean"){
        const auto lower=value.toLower();
        if(lower=="1" || lower=="true"){value="true";return true;}
        if(lower=="0" || lower=="false"){value="false";return true;}
        why="请输入 true、false、1 或 0。";
        return false;
    }
    auto unit=p.unit.trimmed();
    if(unit.isEmpty() || unit=="-" || unit=="—")unit=fallbackUnit;
    unit.replace(".","·");
    QString lo=p.minValue,hi=p.maxValue;
    double x=0.;
    if(!number(value,unit,x,why) || !checkLimits(x,unit,lo,hi,why)){
        if(why.isEmpty())why="请输入有效数值。";
        return false;
    }
    if(type=="integer" || type.startsWith("int") || type.startsWith("uint")){
        const bool positive=type.startsWith("uint");
        int bits=type.mid(positive?4:3).toInt();
        if(bits!=8 && bits!=16 && bits!=32 && bits!=64)bits=32;
        const double bound=std::ldexp(1.,bits-(positive?0:1));
        if(std::trunc(x)!=x || x<(positive?0.:-bound) || x>=bound) {
            why=QString("请输入符合 %1 范围的整数。").arg(p.valueType);
            return false;
        }
        if(bits<=32)value=QString::number(qint64(x));
    }
    return true;
}

} // namespace MotionOcc::ParameterExchange
