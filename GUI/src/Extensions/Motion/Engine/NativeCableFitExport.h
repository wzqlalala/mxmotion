#pragma once
#pragma execution_character_set("utf-8")

// 仅由后端装配单元使用。枚举、通过条件和推荐均读取独立引擎的报告。
#include "NativeCableFitStudy.h"
#include "motion/fea/CableFitStudy.h"
#include <QStringList>

namespace MotionOcc::CableFit {
inline motion::fea::CableFitOptions options(const Input& in) {
    motion::fea::CableFitOptions out;
    using Target=motion::fea::CableFitGoal;
    out.goal=in.goal==Goal::Bend?Target::Bend:in.goal==Goal::Shortest?Target::Shortest:Target::Force;
    out.limits=in.limits;
    out.gravityMmS2=motion::MotionVector<>(in.gravity[0],in.gravity[1],in.gravity[2]);
    out.axis=in.axis;
    out.lengthRangeMm=in.lengthRangeMm;
    out.positionRangeMm=in.positionRangeMm;
    out.lengthToleranceMm=in.lengthToleranceMm;
    out.positionToleranceMm=in.positionToleranceMm;
    out.forceLimitN=in.forceLimitN;
    return out;
}

inline QJsonObject nominalRow(const Input& in,const CableRoute::Knots& points,double baseLength,
                              const motion::fea::CableFitDesign& d) {
    auto row=in.row;
    if (d.shiftMm!=0.) {
        auto p=points.at(in.control).p;
        p[in.axis]+=d.shiftMm;
        row=CableRoute::moved(row,points,in.control,p);
    }
    if (d.lengthMm!=baseLength || d.shiftMm!=0.) {
        row["stretchMode"]="Length";
        row["referenceLength"]=d.lengthMm;
        row["restLengthScale"]=1.;
        row["preloadForce"]=0.;
    }
    return row;
}

inline QString problems(const Input& in,const CableRoute::Review& installed,const Sample& sample,
                        const motion::fea::CableFitSample& raw) {
    using Stage=motion::fea::CableFitSample::Stage;
    QStringList issues;
    if (!raw.installationOk) {
        const auto reason=installed.reason(in.limits);
        issues<<("安装时"+(reason.isEmpty()?QStringLiteral("路径无效。"):reason));
    }
    switch (raw.stage) {
    case Stage::Shape:if (issues.isEmpty()) issues<<"无法匹配安装路径与夹具。";break;
    case Stage::Material:issues<<"原长过短或超出指定材料位置。";break;
    case Stage::Equilibrium:
        if (raw.equilibrium.status==motion::fea::CableEquilibriumStatus::NotConverged) issues<<"静平衡未收敛。";
        else issues<<"无法求平衡，请检查原长和夹持。";
        break;
    case Stage::Inspection:issues<<"未完成受载形状检查。";break;
    case Stage::Evaluated:
        if (!raw.loadedOk) {
            auto l=in.limits;l.maximumLengthMm=0.;
            issues<<("受载后"+sample.loaded.reason(l));
        }
        if (!raw.forceOk) issues<<"夹具力超出上限。";
        break;
    }
    return issues.join(" ");
}

inline QByteArray header() {
    return "\xEF\xBB\xBF"
        "design,original,recommended,feasible,passed_count,sample,nominal,passed,goal,cable_id,"
        "base_rest_mm,rest_range_mm,position_range_mm,rest_tolerance_mm,position_tolerance_mm,"
        "rest_mm,control,axis,shift_mm,rest_error_mm,position_error_mm,actual_rest_mm,"
        "gravity_source,scenario_id,gx_mm_s2,gy_mm_s2,gz_mm_s2,"
        "gap_limit_mm,bend_limit_mm,installed_limit_mm,force_limit_N,installed_ok,"
        "installed_mm,installed_gap_mm,installed_radius_mm,installed_max_curvature_per_mm,"
        "equilibrium,loaded_ok,force_ok,loaded_mm,gap_mm,radius_mm,max_curvature_per_mm,"
        "max_force_N,critical_node,max_displacement_mm,load_error_N,iterations,"
        "part_id,axis_x_mm,axis_y_mm,axis_z_mm,part_x_mm,part_y_mm,part_z_mm,reason\r\n";
}

inline void appendCase(QByteArray& csv,const Input& in,const motion::fea::CableFitSample& raw,
                       const Design& design,const Sample& sample,double baseLength,int i,int j,bool recommended) {
    const auto number=[](double v) {return std::isfinite(v)?QString::number(v,'g',17):QString();};
    const auto flag=[](bool v) {return v?QStringLiteral("1"):QStringLiteral("0");};
    const bool solved=raw.equilibrium.status==motion::fea::CableEquilibriumStatus::Converged;
    const auto& eq=raw.equilibrium;
    const auto& a=design.installed;
    const auto& b=sample.loaded;
    const auto metric=[&](const CableRoute::Review& r,double v){return r.legalShape()?number(v):QString();};
    QStringList row;
    row<<number(i+1)<<flag(i==0)<<flag(recommended)<<flag(design.feasible)<<number(design.passed)
       <<number(j+1)<<flag(j==0)<<flag(sample.passed)
       <<(in.goal==Goal::Force?"force":in.goal==Goal::Bend?"bend":"shortest")<<number(in.row.value("id").toInt())
       <<number(baseLength)<<number(in.lengthRangeMm)<<number(in.positionRangeMm)
       <<number(in.lengthToleranceMm)<<number(in.positionToleranceMm)
       <<number(design.lengthMm)<<(in.control<0?QString():number(in.control+1))
       <<(in.control<0?QString():QString("XYZ").mid(in.axis,1))
       <<number(design.shiftMm)<<number(sample.lengthErrorMm)<<number(sample.positionErrorMm)
       <<number(design.lengthMm+sample.lengthErrorMm)
       <<(in.scenarioId<0?"standard":"scenario")<<(in.scenarioId<0?QString():number(in.scenarioId));
    for (auto g:in.gravity) row<<number(g);
    row<<number(in.limits.gapMm)<<number(in.limits.minRadiusMm)<<number(in.limits.maximumLengthMm)
       <<number(in.forceLimitN)<<flag(raw.installationOk)<<metric(a,a.bend.lengthMm)<<metric(a,a.lowerGapMm)
       <<metric(a,a.bendRadius())<<metric(a,a.bend.maxCurvature);
    const bool attempted=raw.stage!=motion::fea::CableFitSample::Stage::Shape &&
                         raw.stage!=motion::fea::CableFitSample::Stage::Material;
    row<<(attempted?flag(solved):QString())<<(raw.evaluated()?flag(raw.loadedOk):QString())
       <<(raw.evaluated()?flag(raw.forceOk):QString())
       <<metric(b,b.bend.lengthMm)<<metric(b,b.lowerGapMm)<<metric(b,b.bendRadius())<<metric(b,b.bend.maxCurvature)
       <<(raw.evaluated()?number(sample.forceN):QString())
       <<(sample.criticalNode<0?QString():number(sample.criticalNode+1))
       <<(solved?number(eq.maximumDisplacementMm):QString())<<(solved?number(eq.loadErrorN):QString())
       <<(attempted?number(eq.iterations):QString());
    const bool closest=b.legalShape() && b.closest.part>=0;
    row<<(closest?number(b.closest.part):QString());
    for (const auto& pt:{b.closest.onRoute,b.closest.onPart}) for (auto v:pt) row<<(closest?number(v):QString());
    auto reason=sample.issue;
    reason.replace('"',"\"\"");
    row<<("\""+reason+"\"");
    csv+=row.join(',').toUtf8()+"\r\n";
}
} // namespace MotionOcc::CableFit
