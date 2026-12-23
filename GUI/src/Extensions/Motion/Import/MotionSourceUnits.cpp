#include "MotionSourceUnits.h"
#include "MotionMapping_p.h"
#include <cmath>

namespace MxMotionExt::Migration {
namespace {
constexpr double rad=0.017453292519943295769;
constexpr double poundForce=4.4482216152605;
constexpr double lb=0.45359237;
constexpr double slug=poundForce/.3048;
constexpr double slinch=poundForce/.0254;

// 所有模型、表达式和结果都换到 mm、kg、s、N。数据集的角输入固定为弧度。
const QVector<UnitPreset>& presets()
{
    static const QVector<UnitPreset> list{
        {"MMKS","mm · kg · s · N",1,1,1,1},
        {"MKS","m · kg · s · N",1000,1,1,1},
        {"MMTS","mm · t · s · N",1,1000,1,1},
        {"CGS","cm · g · s · dyn",10,.001,.00001,1},
        {"CMKS","cm · kg · s · N",10,1,1,1},
        {"MMGS","mm · g · s · N",1,.001,1,1},
        {"MTKN","m · t · s · kN",1000,1000,1000,1},
        {"MMTK","mm · t · s · kN",1,1000,1000,1},
        {"MMKN","mm · kg · ms · kN",1,1,1000,.001},
        {"MMGN","mm · g · ms · N",1,.001,1,.001},
        {"MMGMN","mm · g · ms · mN",1,.001,.001,.001},
        {"MGMU","μm · mg · μs · μN",.001,1.e-6,1.e-6,1.e-6},
        {"MMKGF","mm · kg · s · kgf",1,1,9.80665,1},
        {"CMKGF","cm · kg · s · kgf",10,1,9.80665,1},
        {"IPS","in · lbm · s · lbf",25.4,lb,poundForce,1},
        {"FPS","ft · lbm · s · lbf",304.8,lb,poundForce,1},
        {"INSL","in · slinch · s · lbf",25.4,slinch,poundForce,1},
        {"FTSL","ft · slug · s · lbf",304.8,slug,poundForce,1}
    };
    return list;
}
double factor(const QString& name,const QMap<QString,double>& table,Entry& row)
{
    const auto it=table.constFind(unquote(name).toUpper());
    if (it!=table.cend()) return it.value();
    row.issue(QStringLiteral("未识别单位 %1，请明确源端单位制").arg(name.left(60)));
    return 0.;
}
}

bool closeScale(double a,double b)
{
    return a>0. && b>0. && std::isfinite(a) && std::isfinite(b) && std::abs(a-b)<=1.e-8*std::max(a,b);
}
QVector<UnitPreset> unitChoices(double consistency)
{
    QVector<UnitPreset> result;
    for (const auto& candidate:presets()) if (closeScale(candidate.consistency(),consistency)) result<<candidate;
    return result;
}

void Units::apply(Entry& row)
{
    checkFields(row,"FORCE MASS LENGTH TIME ANGLE COORDINATE_SYSTEM_TYPE ORIENTATION_TYPE UNITS_CONSISTENCY_FACTOR SYSTEM UCF");
    checkFlags(row,{});
    const auto set=[&](double& quantity,double value) {
        if (quantity && !closeScale(value,quantity))
            row.issue("文件中途切换单位制，请按统一单位导出");
        else quantity=value;
    };
    const auto assign=[&](double& quantity,const QString& key,const QMap<QString,double>& table) {
        if (row.fields.contains(key)) set(quantity,factor(row.fields.value(key),table,row));
    };
    const bool declared=row.fields.contains("LENGTH") || row.fields.contains("MASS") ||
                        row.fields.contains("TIME") || row.fields.contains("FORCE");
    const bool custom=row.fields.contains("UCF") || row.fields.contains("UNITS_CONSISTENCY_FACTOR");
    if (row.fields.contains("SYSTEM")) {
        if (declared || custom) row.issue("单位制与独立单位或一致性系数同时给出，请仅保留一种声明");
        const auto name=field(row,"SYSTEM").toUpper();
        if (name=="NONE") set(consistency,1.);
        else if (QStringList{"MKS","CGS","IPS","FPS"}.contains(name)) {
            for (const auto& system:presets()) if (system.key==name) {
                set(length,system.length);set(mass,system.mass);set(time,system.time);set(force,system.force);
            }
        } else row.issue("未识别预设单位制，请在源端明确长度、质量、时间和力");
    }
    if (custom) {
        if (row.fields.contains("UCF") && row.fields.contains("UNITS_CONSISTENCY_FACTOR"))
            row.issue("单位一致性系数重复");
        const auto value=scalar(row,"UCF UNITS_CONSISTENCY_FACTOR",0,true);
        if (std::isfinite(value) && value>0.) set(consistency,value);
        else row.issue("单位一致性系数必须为正数");
    }
    assign(length,"LENGTH",{{"MM",1},{"MILLIMETER",1},{"CM",10},{"CENTIMETER",10},{"M",1000},
           {"METER",1000},{"INCH",25.4},{"IN",25.4},{"FT",304.8},{"FOOT",304.8},
           {"ANGSTROM",1.e-7},{"KILOMETER",1.e6},{"KM",1.e6},{"MICROINCH",.0000254},{"MICROMETER",.001},
           {"UM",.001},{"MILE",1609344.},{"MILS",.0254},{"NANOMETER",1.e-6},{"NM",1.e-6},{"YARD",914.4}});
    assign(mass,"MASS",{{"KG",1},{"KILOGRAM",1},{"GRAM",.001},{"G",.001},{"TONNE",1000},
           {"POUND_MASS",lb},{"LBM",lb},{"SLUG",slug},{"SLINCH",slinch},{"KPOUND_MASS",1000.*lb},
           {"MILLIGRAM",1.e-6},{"MG",1.e-6},{"MICROGRAM",1.e-9},{"NANOGRAM",1.e-12},
           {"OUNCE_MASS",lb/16.},{"US_TON",2000.*lb}});
    assign(force,"FORCE",{{"N",1},{"NEWTON",1},{"KILONEWTON",1000},{"KNEWTON",1000},{"KN",1000},
           {"MILLI_NEWTON",.001},{"MILLINEWTON",.001},{"POUND_FORCE",poundForce},{"LBF",poundForce},
           {"DYNE",1.e-5},{"CENTINEWTON",.01},{"KILOGRAM_FORCE",9.80665},{"KGF",9.80665},
           {"KPOUND_FORCE",poundForce*1000.},{"MEGANEWTON",1.e6},{"MICRONEWTON",1.e-6},{"NANONEWTON",1.e-9},
           {"OUNCE_FORCE",poundForce/16.},{"POUNDAL",lb*.3048}});
    assign(time,"TIME",{{"SECOND",1},{"SEC",1},{"S",1},{"MS",.001},{"MILLISECOND",.001},{"MILLISECONDS",.001},
           {"MINUTE",60},{"DAY",86400},{"HOUR",3600},{"MICROSECOND",1.e-6},{"US",1.e-6},{"NANOSECOND",1.e-9}});
    assign(angle,"ANGLE",{{"DEGREE",rad},{"DEG",rad},{"RADIAN",1},{"RAD",1}});
    if (field(row,"COORDINATE_SYSTEM_TYPE","cartesian").toLower()!="cartesian" ||
        field(row,"ORIENTATION_TYPE","body313").toLower()!="body313")
        row.issue(QStringLiteral("仅接受直角坐标系和随体 3-1-3 的方向定义"));
    defined=true;
    row.bind("units",0);
}

bool verifyResultUnits(const QJsonObject& meta,const QString& code,double value)
{
    const auto units=meta["units"].toObject();
    const auto length=units["lengthToMm"].toDouble(),mass=units["massToKg"].toDouble();
    const auto force=units["forceToN"].toDouble(),time=units["timeToSeconds"].toDouble();
    if (code=="USUSUSUSRACA")
        return !meta["sourceUnitChoice"].toString().isEmpty() && closeScale(value,1000.*force*time*time/(mass*length));
    if (code.size()!=12 || !code.endsWith("RACA")) return false;
    // 三维文本头的两字符单位区分大小写。末项对命名单位记录时间平方与长度之比。
    static const QMap<QString,double> lengths{{"MM",1},{"CM",10},{"M_",1000},{"IN",25.4},{"FT",304.8},{"uM",.001}};
    static const QMap<QString,double> masses{{"KG",1},{"TN",1000},{"G_",.001},{"LB",lb},{"SC",slinch},{"SL",slug},{"mG",1.e-6}};
    static const QMap<QString,double> times{{"S_",1},{"MS",.001},{"uS",1.e-6},{"M_",60}};
    static const QMap<QString,double> forces{{"N_",1},{"KN",1000},{"mN",.001},{"uN",1.e-6},{"PF",poundForce},{"KF",9.80665},{"D_",1.e-5}};
    return closeScale(length,lengths.value(code.left(2))) && closeScale(mass,masses.value(code.mid(2,2))) &&
           closeScale(time,times.value(code.mid(4,2))) && closeScale(force,forces.value(code.mid(6,2))) &&
           closeScale(value,time*time*1000./length);
}

double resultScale(const QJsonObject& units,const QString& unit)
{
    const double length=units["lengthToMm"].toDouble(),force=units["forceToN"].toDouble();
    const double time=units["timeToSeconds"].toDouble();
    if (unit=="mm") return length;
    if (unit=="mm/s") return length/time;
    if (unit=="mm/s²") return length/(time*time);
    if (unit=="N") return force;
    if (unit=="N·mm") return force*length;
    if (unit=="N/s") return force/time;
    if (unit=="°/s") return 1./(time*rad);
    if (unit=="°/s²") return 1./(time*time*rad);
    if (unit=="rad/s") return 1./time;
    if (unit=="rad/s²") return 1./(time*time);
    return 1.;
}
} // namespace MxMotionExt::Migration
