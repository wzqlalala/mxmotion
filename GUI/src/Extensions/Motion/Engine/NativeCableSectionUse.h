#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCableDefaults.h"
#include "NativeCableSectionFile.h"
#include "NativeMotionCables.h"
#include <QVector>
#include <QStringList>

namespace MotionOcc::CableSectionUse {

// 候选仅供预览。用户确认前不写工程或更新场景。
struct Change {
    QString label,unit,before,after;
};
struct Plan {
    QJsonObject target;
    QVector<Change> changes;
    QStringList notes;
    bool needsBeam=false;
};

inline QString kindTitle(const QString& kind)
{
    if (kind=="Rectangular") return "矩形";
    if (kind=="DirectRigidity") return "直接刚度";
    if (kind=="Circular") return "圆形";
    return {};
}

inline QJsonObject item(const QJsonArray& rows,int id)
{
    QJsonObject current;
    if (id<0) return current;
    for (const auto& v:rows) {
        if (v.toObject().value("id").toInt(-1)!=id) continue;
        if (!current.isEmpty()) return {};
        current=v.toObject();
    }
    return current;
}

inline QString number(double value) {return QString::number(value,'g',16);}

// 工程材料管理器明确给出 kg/mm³。禁止按数值大小猜单位。
inline QJsonObject material(int id,const QString& name,double modulusMPa,double nu,double densityKgMm3)
{
    const double rho=densityKgMm3*1.e9;
    if (id<0 || !(modulusMPa>0.) || !std::isfinite(modulusMPa) ||
        !(nu>=0. && nu<.5) || !(rho>0.) || !std::isfinite(rho)) return {};
    return {{"id",id},{"name",name},{"youngModulus",modulusMPa},{"poissonRatio",nu},{"density",rho}};
}

inline bool unequalBending(const NativeCableSectionProps& p)
{
    return std::abs(p.EIy_Nmm2-p.EIz_Nmm2)>1.e-10*std::max(p.EIy_Nmm2,p.EIz_Nmm2);
}

inline QString prepare(const QJsonObject& current,const QJsonObject& source,bool materialOnly,Plan& plan)
{
    plan={};
    QJsonObject oldData,fields;
    const auto oldError=CableSectionFile::fromRow(current,oldData);
    if (!oldError.isEmpty()) return "请先检查当前线缆。"+oldError;
    if (materialOnly) {
        if (oldData.value("sectionMode")=="DirectRigidity")
            return "直接刚度不能仅由材料换算。请选择另一条线缆或截面文件。";
        fields=oldData;
        for (const auto* key:{"youngModulus","poissonRatio","density"}) {
            if (!source.contains(key)) return "工程材料缺少弹性模量、泊松比或密度。";
            fields.insert(key,source.value(key));
        }
    } else fields=source;
    // 文件和其他线缆都必须完整，不能从目标中补出残留参数。
    QByteArray validated;
    auto issue=CableSectionFile::encode(fields,validated);
    if (!issue.isEmpty()) return issue;
    const auto oldKind=oldData.value("sectionMode").toString();
    const auto kind=fields.value("sectionMode").toString();
    const bool direct=kind=="DirectRigidity";
    if (direct && !fields.contains("inspectionDiameter")) fields["inspectionDiameter"]=0.;
    if (oldData==fields) return "与当前截面参数相同。";
    auto next=current;
    for (auto it=fields.constBegin();it!=fields.constEnd();++it) {
        if (!materialOnly || it.key()=="youngModulus" || it.key()=="poissonRatio" || it.key()=="density")
            next.insert(it.key(),it.value());
    }
    const auto p=computeCableSectionProps(next),a=computeCableSectionProps(current);
    if (followsCableDisplay(current) && p.visualRadiusMm!=a.visualRadiusMm) return cableContactHint();
    for (const double value:{p.EA_N,p.EIy_Nmm2,p.EIz_Nmm2,p.GJ_Nmm2,p.massPerLengthKgM,p.densityKgM3,
                            p.youngModulusMPa,p.areaMm2,p.iyyMm4,p.izzMm4,p.jMm4,p.shearModulusMPa})
        if (!std::isfinite(value) || value<0.) return "截面换算超出数值范围，请检查输入和单位。";
    const bool ancf=current.value("formulation")=="ANCFCable";
    plan.needsBeam=ancf && (kind=="Rectangular" || unequalBending(p));
    if (plan.needsBeam) next["formulation"]="CorotationalBeam";
    if (automaticCableSection(next) &&
        (kind!=oldKind || plan.needsBeam || (!unequalBending(a) && unequalBending(p)))) {
        const auto y=initialCableSectionY(next);
        if (y.isEmpty()) return "无法确定首端截面方向，请检查当前路径。";
        next["sectionYDirection"]=y;
        plan.notes<<QString("按当前路径设置首端 Y 轴 (%1, %2, %3)。")
            .arg(y["x"].toDouble(),0,'g',5).arg(y["y"].toDouble(),0,'g',5).arg(y["z"].toDouble(),0,'g',5);
    }
    issue=cableAnalysisIssue(next);
    if (!issue.isEmpty()) return issue;
    if (oldKind!=kind) plan.changes.append(Change{"截面",{},kindTitle(oldKind),kindTitle(kind)});
    const auto printable=[](const QJsonValue& value,const QString& key)->QString {
        if (!value.isDouble()) return "—";
        if (key=="inspectionDiameter" && value.toDouble()==0.) return "未指定";
        return number(value.toDouble());
    };
    const auto change=[&](const QString& label,const QString& unit,const QString& key) {
        if (!fields.contains(key) || oldData.value(key)==fields.value(key)) return;
        plan.changes.append(Change{label,unit,printable(oldData.value(key),key),printable(fields.value(key),key)});
    };
    change("外径","mm","outerDiameter");
    change("内径","mm","innerDiameter");
    change("宽度 Y","mm","widthY");
    change("厚度 Z","mm","thicknessZ");
    change("显示直径","mm","visualDiameter");
    change("检查外径","mm","inspectionDiameter");
    change("弹性模量","MPa","youngModulus");
    change("泊松比",{},"poissonRatio");
    change("密度","kg/m³","density");
    const auto diff=[&](const QString& label,const QString& unit,double from,double to) {
        if (from!=to) plan.changes.append(Change{label,unit,number(from),number(to)});
    };
    diff("EA","N",a.EA_N,p.EA_N);
    diff("EIy","N·mm²",a.EIy_Nmm2,p.EIy_Nmm2);
    diff("EIz","N·mm²",a.EIz_Nmm2,p.EIz_Nmm2);
    diff("GJ","N·mm²",a.GJ_Nmm2,p.GJ_Nmm2);
    diff("线密度","kg/m",a.massPerLengthKgM,p.massPerLengthKgM);
    const bool force=flexibleCableByForce(current);
    if (hasCableMaterialStations(current)) {
        plan.notes<<"保留总原长和中夹的材料位置，各段拉力请在重新计算后查看。";
    } else if (p.EA_N!=a.EA_N || plan.needsBeam) {
        auto prev=current,after=next;
        FlexibleCableLengths original;
        const bool absolute=current.value("stretchMode")=="Length";
        if (absolute) {
            const auto lengthError=flexibleCableLengths(current,original);
            if (!lengthError.isEmpty()) return lengthError;
        }
        if (!force && (absolute ? original.ratio : current.value("restLengthScale").toDouble(1.))>1.)
            plan.notes<<(absolute ? "保留原长，原长大于换算基准。" : "保留原长比，原长大于换算基准。");
        else {
            const auto error=switchFlexibleCableStretch(after,!force);
            if (!error.isEmpty()) return error;
            if (switchFlexibleCableStretch(prev,!force).isEmpty()) {
                const QString key=force?"restLengthScale":"preloadForce";
                diff(force?"等效原长比":"等效拉力",force?"":"N",prev.value(key).toDouble(),after.value(key).toDouble());
            }
        }
    }
    if (direct && fields.value("inspectionDiameter").toDouble()==0.)
        plan.notes<<"未指定检查外径，不能检查净距和包络。";
    if (direct && ancf && !plan.needsBeam) plan.notes<<"索单元不计扭转。";
    if (next.value("contactEnabled").toBool() && p.visualRadiusMm!=a.visualRadiusMm)
        plan.notes<<QString("保留接触半径 %1 mm。").arg(current.value("contactRadius").toDouble(),0,'g',7);
    plan.target=next;
    return {};
}
} // namespace MotionOcc::CableSectionUse
