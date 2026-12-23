#pragma execution_character_set("utf-8")

#include "NativeMotionCables.h"
#include "motion/fea/CableFlexibleContact.h"
#include "NativeMotionStatics.h"
#include "NativeCableDefaults.h"
#include "motion/fea/CableLine.h"
#include "motion/fea/CableDynamicStart.h"
#include "NativeCableEquilibrium.h"
#include "NativeCableFitExport.h"
#include "NativeCableFitEnvelope.h"
#include "NativeCableField.h"
#include "NativeCableMaterial.h"
#include "NativeCableBend.h"
#include "NativeCableRouteShape.h"
#include "NativeCableContact.h"
#include "NativeCableTargets.h"
#include "NativePulleyPath.h"
#include "NativeWinchCurve.h"
#include "RigidMotion.h"
#include "NativeMotionRuntime.h"
#include "NativeCableHarnessRuntime.h"

#include "motion/fea/BeamSectionCable.h"
#include "motion/fea/BeamSectionEuler.h"
#include "motion/fea/ElementBeamEuler.h"
#include "motion/fea/ElementCableANCF.h"
#include "motion/fea/LinkDirFrame.h"
#include "motion/fea/LinkPointFrame.h"
#include "motion/fea/Mesh.h"
#include "motion/fea/NodeFEAxyzD.h"
#include "motion/fea/NodeFEAxyzrot.h"
#include "motion/physics/Body.h"
#include "motion/physics/LinkMate.h"
#include "motion/physics/LoadContainer.h"

#include <QJsonArray>
#include <QSet>

#include <Eigen/Dense>
#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace MotionOcc {
namespace {

constexpr double kPi = 3.14159265358979323846;

[[noreturn]] void failCable(const QString& message)
{
    throw std::runtime_error(message.toStdString());
}

motion::MotionVector<> jsonVec(const QJsonValue& value, const motion::MotionVector<>& fallback = motion::MotionVector<>(0, 0, 0))
{
    if (value.isUndefined() || value.isNull())
        return fallback;
    if (value.isArray()) {
        const auto a = value.toArray();
        if (a.size() >= 3)
            return {a.at(0).toDouble(fallback.x()), a.at(1).toDouble(fallback.y()), a.at(2).toDouble(fallback.z())};
        return fallback;
    }
    const auto o = value.toObject();
    return {o.value("x").toDouble(fallback.x()), o.value("y").toDouble(fallback.y()), o.value("z").toDouble(fallback.z())};
}

using motion::fea::CableBendDetail::normalizedOr;

motion::fea::CableArch installedProfile(const QJsonObject& route) {
    return {route["archOffsetI"].toDouble(),route["archOffsetMid"].toDouble(),route["archOffsetJ"].toDouble()};
}

motion::fea::CableFrameOptions cableFrameOptions(const QJsonObject* route)
{
    motion::fea::CableFrameOptions frame;
    frame.arcDerivative=route!=nullptr;
    if (!route) return frame;
    frame.arch=route->value("routeMode").toString()==QLatin1String("Arch");
    frame.archDirection=jsonVec(route->value("archDirection"),{0,0,1});
    frame.archHeightMm=route->value("archHeight").toDouble(25.);
    frame.profile=installedProfile(*route);
    frame.useSectionY=route->contains("sectionYDirection") &&
        route->value("sectionMode").toString("Circular")!=QLatin1String("Circular") &&
        route->value("formulation").toString()!=QLatin1String("ANCFCable");
    if (frame.useSectionY) frame.sectionY=jsonVec(route->value("sectionYDirection"));
    return frame;
}

std::vector<motion::MotionQuaternion<>> buildBishopFrames(const std::vector<motion::MotionVector<>>& pts,
                                                          std::vector<motion::MotionVector<>>* outTangents = nullptr,
                                                          const QJsonObject* route = nullptr)
{
    if (pts.size()<2) return std::vector<motion::MotionQuaternion<>>(pts.size(),motion::QUNIT);
    return motion::fea::cableSectionFrames(pts,outTangents,cableFrameOptions(route));
}

using motion::fea::CablePathDetail::polylineLength;

std::shared_ptr<motion::MotionBody> resolveCableBody(NativeMotionSystem& system,
                                                     int bodyId,
                                                     const std::map<QString, std::string>& bodyOverrides,
                                                     const QString& overrideKey)
{
    if (!overrideKey.isEmpty()) {
        const auto ov = bodyOverrides.find(overrideKey);
        if (ov != bodyOverrides.end()) {
            if (auto b = system.SearchBody(ov->second.c_str()))
                return b;
        }
    }
    if (bodyId < 0)
        return system.SearchBody("ground");
    const std::string bKey = std::to_string(bodyId);
    if (auto b = system.SearchBody(bKey.c_str()))
        return b;
    if (const auto nbIt = system.nativeBodies.find(bodyId); nbIt != system.nativeBodies.end() && nbIt->second)
        return nbIt->second;
    return nullptr;
}

using TangentWrapGeometry = PulleyPath::Path;

// 预览与每一帧保留每个滑轮的进、出切点。跨越角度分段边界时不跨轮插值。
template<class Append>
void samplePulleyPath(const TangentWrapGeometry& g,
                      const motion::MotionVector<>& pI, const motion::MotionVector<>& pJ,
                      const std::vector<motion::MotionVector<>>& centers,
                      const std::vector<motion::MotionVector<>>& axes,
                      const std::vector<int>& sides, Append append)
{
    // 每轮固定环数，脱离时以直跨上的点填充该轮原本占用的环。
    constexpr int subdivisions = 16;
    const int count = static_cast<int>(centers.size());
    append(pI, 0, 0.0);
    for (int i = 0; i < count; ++i) {
        const auto& in = g.tangentInWorld[i];
        const auto& out = g.tangentOutWorld[i];
        const double angle = g.wrapAngleRad[i];
        if (angle <= 1e-10) {
            const auto& before = i == 0 ? pI : g.tangentOutWorld[i - 1];
            const auto& after = i + 1 == count ? pJ : g.tangentInWorld[i + 1];
            for (int k = 0; k <= subdivisions; ++k) {
                const double fraction = static_cast<double>(k) / subdivisions;
                const double offset = fraction - 0.5;
                const auto pt = offset < 0.0 ? in + (in - before) * (0.8 * offset)
                                             : out + (after - out) * (0.8 * offset);
                append(pt, i, fraction);
            }
            continue;
        }
        append(in, i, 0.0);
        const auto axis = axes[i] * (sides[i] >= 0 ? 1.0 : -1.0);
        const auto radius = in - centers[i];
        for (int k = 1; k < subdivisions; ++k) {
            const double fraction = static_cast<double>(k) / subdivisions;
            motion::MotionQuaternion<> turn;
            turn.Q_from_AngAxis(angle * fraction, axis);
            append(centers[i] + turn.Rotate(radius), i, fraction);
        }
        append(out, i, 1.0);
    }
    append(pJ, count, 0.0);
}



} // namespace

NativeCableSectionProps computeCableSectionProps(const QJsonObject& o)
{
    NativeCableSectionProps p;
    using Kind=motion::fea::CableSectionKind;
    motion::fea::CableSectionInput d;
    p.sectionMode=o.value("sectionMode").toString("Circular");
    d.poisson=o.value("poissonRatio").toDouble(.32);
    auto value=[&](const char* key,double fallback) {
        return std::max(1.e-12,o.value(key).toDouble(fallback));
    };
    if (p.sectionMode==QLatin1String("Rectangular")) {
        d.kind=Kind::Rectangular;
        d.widthYMm=value("widthY",10.);
        d.thicknessZMm=value("thicknessZ",3.);
        d.youngModulusMPa=value("youngModulus",1500.);
        d.densityKgM3=value("density",1800.);
    } else if (p.sectionMode==QLatin1String("DirectRigidity")) {
        d.kind=Kind::DirectRigidity;
        d.visualDiameterMm=value("visualDiameter",6.);
        d.EA_N=value("axialRigidityEA",50000.);
        d.EIy_Nmm2=std::max(0.,o.value("bendingRigidityEIy").toDouble(180000.));
        d.EIz_Nmm2=std::max(0.,o.value("bendingRigidityEIz").toDouble(180000.));
        d.GJ_Nmm2=std::max(0.,o.value("torsionRigidityGJ").toDouble(120000.));
        d.massPerLengthKgM=value("massPerLength",.08);
    } else {
        p.sectionMode=QStringLiteral("Circular");
        d.outerDiameterMm=value("outerDiameter",6.);
        d.innerDiameterMm=std::clamp(o.value("innerDiameter").toDouble(0.),0.,d.outerDiameterMm);
        d.youngModulusMPa=value("youngModulus",2500.);
        d.densityKgM3=value("density",1800.);
    }
    static_cast<motion::fea::CableSection&>(p)=motion::fea::makeCableSection(d);
    return p;
}

QString cableRouteIssue(const QJsonObject& definition)
{
    if (definition.value("routeMode").toString() != QLatin1String("Waypoints"))
        return {};
    const auto rows = definition.value("waypoints").toArray();
    auto prev = jsonVec(definition.value("localI"));
    int anchors = 0;
    int previousAnchor = -1;
    for (int i = 0; i <= rows.size(); ++i) {
        const bool end = i == rows.size();
        const auto row = end ? QJsonObject{} : rows.at(i).toObject();
        const auto pt = end ? jsonVec(definition.value("localJ"),{100.,0.,0.})
                            : jsonVec(row.value("point"),jsonVec(definition.value("localI")));
        const bool attached = !end && row.value("clampMode").toString("Free") != QLatin1String("Free");
        const auto gap=(pt-prev).Length();
        if (!std::isfinite(gap)) return QStringLiteral("请检查路径点和端点坐标。");
        // 与采样器统一按最后一次保留的点去重。近重合的自由点不能掩盖紧随其后的夹具。
        if (gap<=1.e-6 && (attached || previousAnchor>=0)) {
            const int issue = attached ? i : previousAnchor;
            return QStringLiteral("路径点 %1 的夹具与相邻点重合，请调整位置或移除重复点。").arg(issue+1);
        }
        if (gap<=1.e-6) continue;
        if (attached) ++anchors;
        previousAnchor = attached ? i : -1;
        prev = pt;
    }
    const int elements = std::clamp(definition.value("elementCount").toInt(10), 2, 64);
    if (anchors >= elements)
        return anchors >= 64
            ? QStringLiteral("路径上有 %1 个中间夹具，最多支持 63 个。").arg(anchors)
            : QStringLiteral("%1 个中间夹具至少需要 %2 个单元。").arg(anchors).arg(anchors+1);
    return {};
}

motion::fea::CablePath cablePathDefinition(const QJsonObject& definition)
{
    motion::fea::CablePath path;
    path.startMm=jsonVec(definition.value("localI"));
    path.endMm=jsonVec(definition.value("localJ"), {100.,0.,0.});
    path.frame=cableFrameOptions(&definition);
    path.adaptive=definition.value("discretizationMode").toString()==QLatin1String("CurvatureAdaptive");
    if (definition.value("routeMode").toString()==QLatin1String("Waypoints")) {
        const auto points=definition.value("waypoints").toArray();
        for (int i=0;i<points.size();++i) {
            if (!points.at(i).isObject()) continue;
            const auto wp=points.at(i).toObject();
            const bool fixed=wp.value("clampMode").toString("Free")!=QLatin1String("Free");
            path.waypoints.push_back({jsonVec(wp.value("point"),path.startMm),fixed,i});
        }
    }
    return path;
}

static std::vector<motion::MotionVector<>> sampleCableRoute(const QJsonObject& definition,
                                                              int sampleCount,
                                                              double* outArcLengthMm,
                                                              std::vector<std::pair<int, int>>* clamps)
{
    return motion::fea::sampleCablePath(cablePathDefinition(definition),sampleCount,outArcLengthMm,clamps);
}

std::vector<motion::MotionVector<>> buildCableInitialPolyline(const QJsonObject& definition,
                                                              int sampleCount,
                                                              double* outArcLengthMm)
{
    return sampleCableRoute(definition, sampleCount, outArcLengthMm, nullptr);
}

using motion::fea::cableReferenceScale;


static QString resolveFlexibleLengths(const QJsonObject& row,double ea,double chordSum,double routeMm,
                                      FlexibleCableLengths& out)
{
    const auto mode=row.value("stretchMode");
    if (!mode.isUndefined() && mode!="Force" && mode!="Scale" && mode!="Length")
        return QStringLiteral("请选择原长、原长比或预张力。");
    const bool absolute=mode=="Length";
    if (absolute!=row.contains("referenceLength"))
        return QStringLiteral("请在按原长定义时填写无应力原长，其他方式请移除原长值。");
    for (const auto* key:{"referenceLength","restLengthScale","preloadForce"}) {
        if (!row.contains(key)) continue;
        const auto v=row.value(key);
        if (!v.isDouble() || !std::isfinite(v.toDouble()))
            return QStringLiteral("原长、原长比及预张力须为有限数值。");
    }
    const bool ancf=row.value("formulation")=="ANCFCable";
    const double tension=row.value("preloadForce").toDouble();
    const double scale=row.value("restLengthScale").toDouble(1.);
    if ((absolute && (tension!=0. || scale!=1.)) ||
        (tension>0. && std::abs(scale-1.)>1.e-12))
        return QStringLiteral("原长、预张力和原长比不能同时指定。按原长时请将预张力置零、原长比设为 1。");
    if (!(ea>0.) || !std::isfinite(ea) || tension<0.)
        return QStringLiteral("请检查轴向刚度和预张力。");
    const double base=row.value("stressFreeState")=="Straight" ? routeMm : chordSum;
    if (!(routeMm>1.e-3) || !std::isfinite(routeMm))
        return QStringLiteral("布线路径总长须大于 0.001 mm。");
    if (!(base>1.e-6) || !(chordSum>1.e-6) || !std::isfinite(base) || !std::isfinite(chordSum))
        return QStringLiteral("无法换算原长，请检查安装路径和单元数。");
    const double s=absolute ? row.value("referenceLength").toDouble()/base :
        (tension>0. ? cableReferenceScale(ea,tension,ancf) : scale);
    const double rest=absolute ? row.value("referenceLength").toDouble() : base*s;
    if (!(s>.05) || !(rest>.05*base) || !std::isfinite(s) || !std::isfinite(rest))
        return QStringLiteral("无应力原长须大于换算基准的 5%（%1 mm），请检查原长、原长比或预张力。")
            .arg(.05*base,0,'g',8);
    out={base,rest,s};
    return {};
}

// 输给约束的必须是原路径行对应的专属内部节点。不能用最近节点或丢掉夹具的折线继续计算。
static QString cableAnchorIssue(const QJsonObject& row,const std::vector<motion::MotionVector<>>& nodes,
                                const std::vector<std::pair<int,int>>& clamps,int expectedNodes)
{
    if (int(nodes.size())!=expectedNodes) return QStringLiteral("请检查端点、路径点及单元数。");
    if (row.value("routeMode")!="Waypoints") return {};
    const auto items=row.value("waypoints").toArray();
    std::size_t idx=0;
    int previous=0;
    for (int i=0;i<items.size();++i) {
        const auto waypoint=items.at(i).toObject();
        if (waypoint.value("clampMode").toString("Free")=="Free") continue;
        const auto node=idx<clamps.size() && clamps[idx].first==i ? clamps[idx].second : -1;
        if (node<=previous || node>=expectedNodes-1 ||
            !((nodes[node]-jsonVec(waypoint.value("point"))).Length2()<=1.e-12))
            return QStringLiteral("路径点 %1 未保留独立的夹具节点，请检查相邻点及单元数。").arg(i+1);
        previous=node;
        ++idx;
    }
    return idx==clamps.size()?QString{}:QStringLiteral("中间夹具与路径点不匹配，请检查路径。");
}

// 对每两个已知材料位置之间的单元按弦长分配参考长度。两个端点的材料位置为 0 和总原长。
// 自动模式保留旧的计算次序。已指定位置的区段各自守恒，未指定的夹具按本段内的弦长插值。
static QString cableMaterialLayout(const QJsonObject& row,const std::vector<motion::MotionVector<>>& pts,
                                   const std::vector<std::pair<int,int>>& clamps,FlexibleCableLengths& info,
                                   std::vector<double>* elementScale=nullptr)
{
    info.materialStationMm.clear();
    if (elementScale) elementScale->clear();
    const auto issue=stationDefinitionIssue(row);
    if (!issue.isEmpty()) return issue;
    if (clamps.empty()) return {};
    std::vector<motion::fea::CableMaterialClamp> positions;
    const auto items=row.value("waypoints").toArray();
    for (const auto& binding:clamps) {
        const auto wp=items.at(binding.first).toObject();
        positions.push_back({binding.second,wp.contains("materialStation"),wp.value("materialStation").toDouble()});
    }
    auto layout=motion::fea::cableMaterialLayout(pts,positions,info.restMm);
    using Issue=motion::fea::CableMaterialLayout::Issue;
    if (layout.issue==Issue::BadSpan) return QStringLiteral("请检查中夹两侧的安装点。");
    if (layout.issue==Issue::ShortSpan) {
        const auto j=layout.lastClamp;
        const auto until=j==int(clamps.size())?QStringLiteral("末端"):QStringLiteral("路径点 %1").arg(clamps[j].first+1);
        const auto from=layout.firstClamp==0?QStringLiteral("首端"):QStringLiteral("路径点 %1").arg(clamps[layout.firstClamp-1].first+1);
        return QStringLiteral("%1 至 %2 的原长须大于该段安装弦长的 5%（%3 mm）。")
            .arg(from,until,QString::number(.05*layout.chordMm,'g',9));
    }
    if (layout.issue==Issue::BadElement)
        return QStringLiteral("第 %1 个单元的原长无效，请调整夹持位置或单元数。").arg(layout.element);
    if (layout.issue==Issue::BadStation)
        return QStringLiteral("路径点 %1 的材料位置超出区段。").arg(clamps[layout.lastClamp].first+1);
    if (elementScale) *elementScale=std::move(layout.elementScale);
    for (std::size_t j=0;j<clamps.size();++j)
        info.materialStationMm.insert(clamps[j].first,layout.materialStationsMm[j]);
    return {};
}

QString flexibleCableLengths(const QJsonObject& row,FlexibleCableLengths& out)
{
    const auto issue=cableRouteIssue(row);
    if (!issue.isEmpty()) return issue;
    const int count=std::clamp(row.value("elementCount").toInt(10),2,64);
    double routeMm=0.;
    std::vector<std::pair<int,int>> clamps;
    const auto pts=sampleCableRoute(row,count+1,&routeMm,&clamps);
    const auto check=cableAnchorIssue(row,pts,clamps,count+1);
    if (!check.isEmpty()) return check;
    for (int i=1;i<=count;++i)
        if (!((pts[i]-pts[i-1]).Length2()>1.e-12))
            return QStringLiteral("第 %1 段长度过小，请调整路径或增加单元数。").arg(i);
    const auto error=resolveFlexibleLengths(row,computeCableSectionProps(row).EA_N,polylineLength(pts),routeMm,out);
    if (!error.isEmpty()) return error;
    return cableMaterialLayout(row,pts,clamps,out);
}

QString switchFlexibleCableDefinition(QJsonObject& row,const QString& mode)
{
    if (mode!="Length" && hasCableMaterialStations(row))
        return QStringLiteral("请先将材料位置改为按比例分配，再更改原长定义。");
    if (mode!="Length" && mode!="Scale" && mode!="Force")
        return QStringLiteral("请选择原长、原长比或预张力。");
    FlexibleCableLengths values;
    const auto issue=flexibleCableLengths(row,values);
    if (!issue.isEmpty()) return issue;
    const double ea=computeCableSectionProps(row).EA_N;
    const bool ancf=row.value("formulation")=="ANCFCable";
    double t=row.value("preloadForce").toDouble();
    const double s=values.ratio;
    if (t>0. && s>=1.)
        return QStringLiteral("当前预张力无法精确换成有效倍率，已保留原值。");
    if (mode=="Force" && s>1.)
        return QStringLiteral("原长大于换算基准，无法用非负预张力表示。已保留原值。");
    if (mode=="Force" && t==0.) {
        t=motion::fea::cableTensionN(ea,s,ancf);
        if (!std::isfinite(t) || (s<1. && t<=0.) || cableReferenceScale(ea,t,ancf)<=.05)
            return QStringLiteral("无法换算为有效预张力，已保留原值。");
    }
    auto next=row;
    next.insert("stretchMode",mode);
    next.insert("restLengthScale",mode=="Scale" ? s : 1.);
    next.insert("preloadForce",mode=="Force" ? t : 0.);
    if (mode=="Length") next.insert("referenceLength",values.restMm);
    else next.remove("referenceLength");
    FlexibleCableLengths check;
    const auto error=flexibleCableLengths(next,check);
    if (!error.isEmpty()) return error;
    if (std::abs(check.restMm-values.restMm)>1.e-12*values.restMm)
        return QStringLiteral("无法保持无应力原长，已保留原值。");
    row=next;
    return {};
}

QJsonObject initialCableSectionY(const QJsonObject& definition)
{
    // 与求解及截面预览复用同一条首端切线，尤其是拱线和不等长夹具分段。
    if (!cableRouteIssue(definition).isEmpty()) return {};
    const int count=std::clamp(definition.value("elementCount").toInt(10),2,64);
    const auto nodes=buildCableInitialPolyline(definition,count+1);
    if (int(nodes.size())!=count+1 || (nodes[1]-nodes[0]).Length2()<=1.e-12) return {};
    const auto frames=buildBishopFrames(nodes,nullptr,&definition);
    const auto y=frames.front().Rotate(motion::MotionVector<>(0.,1.,0.));
    if (!std::isfinite(y.Length2()) || y.Length2()<.99) return {};
    const auto clean=[](double v){return std::abs(v)<1.e-14?0.:v;};
    return {{"x",clean(y.x())},{"y",clean(y.y())},{"z",clean(y.z())}};
}

QString cableAnalysisIssue(const QJsonObject& def)
{
    const auto problem = cableRouteIssue(def);
    if (!problem.isEmpty()) return problem;
    const auto kind = def.value("sectionMode").toString("Circular");
    if (def.contains("inspectionDiameter")) {
        const auto d=def.value("inspectionDiameter");
        if (!d.isDouble() || !std::isfinite(d.toDouble()) || d.toDouble()<0.)
            return QStringLiteral("检查外径须为非负数，填 0 表示未指定。");
    }
    const bool ancf = def.value("formulation").toString() == QLatin1String("ANCFCable");
    if (ancf && kind == QLatin1String("Rectangular"))
        return QStringLiteral("矩形截面需要截面转角，请选择共旋梁。");
    const auto props = computeCableSectionProps(def);
    if (ancf && std::abs(props.EIy_Nmm2 - props.EIz_Nmm2) > 1.e-10 * std::max(props.EIy_Nmm2,props.EIz_Nmm2))
        return QStringLiteral("索单元的两个抗弯刚度须相等。需要区分方向时请选择共旋梁。");
    if (!ancf && (props.EIy_Nmm2<=0. || props.EIz_Nmm2<=0. || props.GJ_Nmm2<=0.))
        return QStringLiteral("共旋梁的两个抗弯刚度和抗扭刚度须大于零。");
    if (!(props.EA_N > 0.) || !std::isfinite(props.EA_N) || props.massPerLengthKgM <= 0.)
        return QStringLiteral("请检查截面尺寸、轴向刚度和单位长度质量。");
    const auto span = jsonVec(def.value("localJ"), {100.,0.,0.}) - jsonVec(def.value("localI"));
    const auto route = def.value("routeMode").toString();
    if (route != QLatin1String("Waypoints") && span.Length2() <= 1.e-12)
        return QStringLiteral("首尾两点重合，请重新指定端点。");
    if (route == QLatin1String("Arch") && std::abs(def.value("archHeight").toDouble(25.)) > 1.e-8) {
        const auto up = jsonVec(def.value("archDirection"), {0.,0.,1.});
        if (up.Length2() < 1.e-20 || Vcross(up,span).Length2() < 1.e-14*up.Length2()*span.Length2())
            return QStringLiteral("拱起方向不能与首尾连线平行，请重新拾取方向。");
    }
    const int n = std::clamp(def.value("elementCount").toInt(10),2,64);
    double routeMm=0.;
    std::vector<std::pair<int,int>> clamps;
    const auto pts=sampleCableRoute(def,n+1,&routeMm,&clamps);
    const auto check=cableAnchorIssue(def,pts,clamps,n+1);
    if (!check.isEmpty()) return check;
    for (int i=1; i<=n; ++i)
        if ((pts[i]-pts[i-1]).Length2() <= 1.e-12)
            return QStringLiteral("第 %1 段长度过小，请调整路径或增加单元数。").arg(i);
    FlexibleCableLengths lengths;
    const auto lengthIssue=resolveFlexibleLengths(def,props.EA_N,polylineLength(pts),routeMm,lengths);
    if (!lengthIssue.isEmpty()) return lengthIssue;
    const auto layoutIssue=cableMaterialLayout(def,pts,clamps,lengths);
    if (!layoutIssue.isEmpty()) return layoutIssue;
    if (!ancf && def.contains("sectionYDirection") && kind!=QLatin1String("Circular")) {
        const auto width = jsonVec(def.value("sectionYDirection"));
        std::vector<motion::MotionVector<>> tangents;
        buildBishopFrames(pts, &tangents, &def);
        if (width.Length2()<1.e-20 || Vcross(width,tangents.front()).Length2()<1.e-14*width.Length2())
            return QStringLiteral("截面 Y 方向不能与首端切线平行，请重新拾取方向。");
    }
    return {};
}

NativeCableBend installationCurve(const QJsonObject& definition,
    std::vector<motion::MotionVector<>>& nodes,std::vector<motion::MotionVector<>>& tangents)
{
    nodes.clear();
    tangents.clear();
    if (!cableRouteIssue(definition).isEmpty())
        return {};
    const int count=std::clamp(definition.value("elementCount").toInt(10),2,64);
    nodes=buildCableInitialPolyline(definition,count+1);
    if (nodes.size()<2) return {};
    buildBishopFrames(nodes, &tangents, &definition);
    return measureCableBend(nodes,tangents);
}

NativeCableBend initialCableBend(const QJsonObject& definition)
{
    std::vector<motion::MotionVector<>> nodes,tangents;
    return installationCurve(definition,nodes,tangents);
}

static void buildCableSurfaceMesh(const std::vector<motion::MotionVector<>>& points,
                                  double radiusMm,
                                  const std::vector<double>& pointScalars,
                                  NativeCablePolylineSample& outMesh,
                                  bool buildTopology,
                                  const NativeCableSectionProps* props,
                                  const std::vector<motion::MotionQuaternion<>>* sections)
{
    const bool rectangular = props && props->sectionMode == QLatin1String("Rectangular");
    const int kSides = rectangular ? 4 : kCableTubeSides;
    const int nPts = static_cast<int>(points.size());
    outMesh.vertexPositions.clear();
    outMesh.vertexStressMPa.clear();
    if (nPts < 2) {
        if (buildTopology) {
            outMesh.referenceNodes.clear();
            outMesh.surfaceTriangles.clear();
        }
        return;
    }

    const double rUse = std::max(1.e-12, radiusMm);
    const int nVerts = kSides * nPts + 2;
    outMesh.vertexPositions.resize(static_cast<std::size_t>(nVerts) * 3, 0.0);
    outMesh.vertexStressMPa.resize(static_cast<std::size_t>(nVerts), 0.0);

    std::vector<motion::MotionQuaternion<>> frames;
    if (!sections || sections->size() != points.size()) {
        frames = buildBishopFrames(points);
        sections = &frames;
    }
    const auto& rots = *sections;

    for (int i = 0; i < nPts; ++i) {
        const double scalar = (i < static_cast<int>(pointScalars.size())) ? pointScalars[i] : 0.0;
        const motion::MotionVector<> radialY = rots[i].Rotate(motion::MotionVector<>(0, 1, 0));
        const motion::MotionVector<> radialZ = rots[i].Rotate(motion::MotionVector<>(0, 0, 1));
        for (int s = 0; s < kSides; ++s) {
            const double ang = (2.0 * kPi * static_cast<double>(s)) / static_cast<double>(kSides);
            const double y = rectangular ? (s==0 || s==3 ? .5 : -.5)*props->widthYMm : rUse*std::cos(ang);
            const double z = rectangular ? (s<2 ? .5 : -.5)*props->thicknessZMm : rUse*std::sin(ang);
            const motion::MotionVector<> pt = points[i] + radialY*y + radialZ*z;
            const std::size_t idx = static_cast<std::size_t>(i * kSides + s) * 3;
            outMesh.vertexPositions[idx] = pt.x();
            outMesh.vertexPositions[idx + 1] = pt.y();
            outMesh.vertexPositions[idx + 2] = pt.z();
            outMesh.vertexStressMPa[static_cast<std::size_t>(i * kSides + s)] = scalar;
        }
    }

    const int capStart = kSides * nPts;
    const int capEnd = capStart + 1;
    outMesh.vertexPositions[capStart * 3 + 0] = points.front().x();
    outMesh.vertexPositions[capStart * 3 + 1] = points.front().y();
    outMesh.vertexPositions[capStart * 3 + 2] = points.front().z();
    outMesh.vertexStressMPa[capStart] = pointScalars.empty() ? 0.0 : pointScalars.front();

    outMesh.vertexPositions[capEnd * 3 + 0] = points.back().x();
    outMesh.vertexPositions[capEnd * 3 + 1] = points.back().y();
    outMesh.vertexPositions[capEnd * 3 + 2] = points.back().z();
    outMesh.vertexStressMPa[capEnd] = pointScalars.empty() ? 0.0 : pointScalars.back();

    if (buildTopology) {
        outMesh.referenceNodes = outMesh.vertexPositions;
        outMesh.surfaceTriangles.clear();
        outMesh.surfaceTriangles.reserve(static_cast<std::size_t>((nPts - 1) * kSides * 2 + 2 * kSides) * 3);
        for (int i = 0; i + 1 < nPts; ++i) {
            const int r0 = i * kSides;
            const int r1 = (i + 1) * kSides;
            for (int s = 0; s < kSides; ++s) {
                const int sn = (s + 1) % kSides;
                outMesh.surfaceTriangles.push_back(r0 + s);
                outMesh.surfaceTriangles.push_back(r0 + sn);
                outMesh.surfaceTriangles.push_back(r1 + sn);

                outMesh.surfaceTriangles.push_back(r0 + s);
                outMesh.surfaceTriangles.push_back(r1 + sn);
                outMesh.surfaceTriangles.push_back(r1 + s);
            }
        }
        for (int s = 0; s < kSides; ++s) {
            const int sn = (s + 1) % kSides;
            outMesh.surfaceTriangles.push_back(capStart);
            outMesh.surfaceTriangles.push_back(sn);
            outMesh.surfaceTriangles.push_back(s);

            const int lastRing = (nPts - 1) * kSides;
            outMesh.surfaceTriangles.push_back(capEnd);
            outMesh.surfaceTriangles.push_back(lastRing + s);
            outMesh.surfaceTriangles.push_back(lastRing + sn);
        }
    }
}

void buildCablePreviewTubeMesh(const std::vector<motion::MotionVector<>>& points,
                               double radiusMm,
                               const std::vector<double>& pointScalars,
                               NativeCablePolylineSample& outMesh,
                               bool buildTopology)
{
    buildCableSurfaceMesh(points,radiusMm,pointScalars,outMesh,buildTopology,nullptr,nullptr);
}

bool buildCableSectionPreview(const QJsonObject& definition, NativeCablePolylineSample& sample)
{
    sample = {};
    if (!cableAnalysisIssue(definition).isEmpty()) return false;
    const int count = std::clamp(definition.value("elementCount").toInt(10),2,64);
    const auto nodes = buildCableInitialPolyline(definition,count+1);
    const auto rots = buildBishopFrames(nodes,nullptr,&definition);
    const auto props = computeCableSectionProps(definition);
    buildCableSurfaceMesh(nodes,props.visualRadiusMm,{},sample,true,&props,&rots);
    sample.centerlinePoints = nodes;
    return !sample.surfaceTriangles.empty();
}

static PulleyPath::Path initialPulleyPath(const QJsonObject& definition,
                                          std::vector<motion::MotionVector<>>* outPoints)
{
    using V = motion::MotionVector<>;
    const V pI=jsonVec(definition.value("localI")), pJ=jsonVec(definition.value("localJ"),{100.,0.,0.});
    std::vector<V> centers,axes;
    std::vector<double> radii;
    std::vector<int> sides;
    std::vector<bool> keep;
    for (const auto& pv : definition.value("pulleys").toArray()) {
        const auto p=pv.toObject();
        centers.push_back(jsonVec(p.value("center"),pI));
        axes.push_back(jsonVec(p.value("axis"),{0.,0.,1.}));
        radii.push_back(p.value("radius").toDouble(10.));
        sides.push_back(p.value("wrapSide").toInt(1)>=0 ? 1 : -1);
        keep.push_back(p.value("keepWrap").toBool(false));
    }
    auto g=PulleyPath::compute(pI,pJ,centers,axes,radii,sides,keep);
    if (centers.empty()) g.error=QStringLiteral("请添加滑轮或导向孔。");
    if (outPoints && g.error.isEmpty()) {
        for (auto& a : axes) a=a.GetNormalized();
        samplePulleyPath(g,pI,pJ,centers,axes,sides,
                         [&](const auto& pt,int,double) { outPoints->push_back(pt); });
    }
    return g;
}

QString pulleyPathIssue(const QJsonObject& definition)
{
    return initialPulleyPath(definition,nullptr).error;
}

void buildPulleyPreviewPolyline(const QJsonObject& definition,
                                std::vector<motion::MotionVector<>>& outPoints,
                                double* outTotalLengthMm)
{
    outPoints.clear();
    const auto path=initialPulleyPath(definition,&outPoints);
    if (outTotalLengthMm) *outTotalLengthMm=path.error.isEmpty()?path.totalLengthMm:0.;
}

double resolveTensionCableFreeLength(const QJsonObject& o,
                                     const motion::MotionVector<>& worldI,
                                     const motion::MotionVector<>& worldJ,
                                     double stiffnessNmm)
{
    const QString mode = o.value("preloadMode").toString("FreeLength");
    if (mode != QLatin1String("PreloadForce"))
        return std::max(1e-6, o.value("freeLength").toDouble(100.0));
    const double d0 = (worldI - worldJ).Length();
    const double preloadN = std::max(0.0, o.value("preloadForce").toDouble(0.0));
    const double slackMm = std::max(0.0, o.value("initialSlack").toDouble(0.0));
    const double freeLen = d0 + slackMm - (stiffnessNmm > 1e-12 ? (preloadN / stiffnessNmm) : 0.0);
    if (freeLen <= 1e-4)
        failCable(QStringLiteral("只拉绳索 %1 指定的初始预张力过大，导致无应力自由长度非正。").arg(o.value("id").toInt()));
    return freeLen;
}

void resolveCableBodyOverrides(const NativeMotionDocument& doc,
                               const std::function<std::string(int, const motion::MotionVector<>&)>& makeHubFn,
                               std::map<QString, std::string>& outOverrides)
{
    outOverrides.clear();
    if (!makeHubFn)
        return;

    for (const auto& v : doc.collection("flexibleCables")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true)) continue;
        const int cid = o.value("id").toInt(-1);
        const int bI = o.value("bodyIId").toInt(-1);
        const int bJ = o.value("bodyJId").toInt(-1);
        if (bI >= 0 && o.value("endConditionI").toString("Clamped") != QLatin1String("Free")) {
            const std::string hub = makeHubFn(bI, jsonVec(o.value("localI")));
            if (!hub.empty()) outOverrides[QStringLiteral("fc_%1_I").arg(cid)] = hub;
        }
        if (bJ >= 0 && o.value("endConditionJ").toString("Clamped") != QLatin1String("Free")) {
            const std::string hub = makeHubFn(bJ, jsonVec(o.value("localJ")));
            if (!hub.empty()) outOverrides[QStringLiteral("fc_%1_J").arg(cid)] = hub;
        }
        const auto guides=o.value("harnessGuides").toArray();
        if (!guides.isEmpty()) {
            const auto path=Harness::installation(o);
            for (int i=0;i<guides.size();++i) {
                const auto g=guides.at(i).toObject();
                const int wb=g.value("bodyId").toInt(-1),node=g.value("node").toInt(-1);
                if (wb<0 || !path.free(node)) continue;
                const auto hub=makeHubFn(wb,path.nodes[node]);
                if (!hub.empty()) outOverrides[Harness::supportKey(cid,i)]=hub;
            }
        }
        if (o.value("routeMode").toString() == QLatin1String("Waypoints")) {
            const auto wps = o.value("waypoints").toArray();
            for (int wi = 0; wi < wps.size(); ++wi) {
                const auto wp = wps.at(wi).toObject();
                const int wb = wp.value("bodyId").toInt(-1);
                if (wb >= 0 && wp.value("clampMode").toString("Free") != QLatin1String("Free")) {
                    const std::string hub = makeHubFn(wb, jsonVec(wp.value("point")));
                    if (!hub.empty()) outOverrides[QStringLiteral("fc_%1_wp_%2").arg(cid).arg(wi)] = hub;
                }
            }
        }
    }
    for (const auto& v : doc.collection("pulleyCables")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true)) continue;
        const int pid = o.value("id").toInt(-1);
        const int bI = o.value("bodyIId").toInt(-1);
        const int bJ = o.value("bodyJId").toInt(-1);
        if (bI >= 0) {
            const std::string hub = makeHubFn(bI, jsonVec(o.value("localI")));
            if (!hub.empty()) outOverrides[QStringLiteral("pc_%1_I").arg(pid)] = hub;
        }
        if (bJ >= 0) {
            const std::string hub = makeHubFn(bJ, jsonVec(o.value("localJ")));
            if (!hub.empty()) outOverrides[QStringLiteral("pc_%1_J").arg(pid)] = hub;
        }
        const auto pulleys = o.value("pulleys").toArray();
        for (int pi = 0; pi < pulleys.size(); ++pi) {
            const auto po = pulleys.at(pi).toObject();
            const int pb = po.value("bodyId").toInt(-1);
            if (pb >= 0) {
                const std::string hub = makeHubFn(pb, jsonVec(po.value("center")));
                if (!hub.empty()) outOverrides[QStringLiteral("pc_%1_P_%2").arg(pid).arg(pi)] = hub;
            }
        }
    }
}

namespace {

// 为多滑轮穿绕钢索实现的自定义多刚体力元（支持 state_x / state_w 解析/差分切线）
struct PulleyEndpointRef {
    int slot = -1; // -1 表示固定体或地面，无需写入 state_x / load_Q
    std::shared_ptr<motion::MotionBody> body;
    motion::MotionVector<> localPoint;
};

struct PulleyWheelRef {
    int slot = -1;
    std::shared_ptr<motion::MotionBody> body;
    motion::MotionVector<> localCenter;
    motion::MotionVector<> localAxis;
    double radiusMm = 10.0;
    int wrapSide = 1;
    bool keepWrap = false;
    double frictionCoeff = 0.0;
    double slipTransitionMmS = 0.0;
};

} // namespace

struct NativePulleyCableLoad final : public motion::MotionLoadCustomMultiple {
    std::vector<std::shared_ptr<motion::MotionBody>> uniqueBodies;
    std::map<const motion::MotionBody*, int> bodySlot;
    PulleyEndpointRef anchorI;
    PulleyEndpointRef anchorJ;
    std::vector<PulleyWheelRef> pulleys;

    int cableId = -1;
    bool capstanFriction = false;
    double freeLengthMm = 100.0;
    NativeWinchCurve winch,endWinch;
    double evaluationTime=0.;
    double stiffnessMNmm = 10000.0;
    double installedSpanMm = 0., relaxedSpanMm = 0.;
    double dampingMNsMm = 100.0;
    double engagementWidthMm = 0.1;

    // 最近一次全状态评价结果（供结果采样使用）
    mutable double lastMaxTensionN = 0.0;
    mutable double lastMinTensionN = 0.0;
    mutable double lastTotalLengthMm = 0.0;
    mutable double lastExtensionMm = 0.0;
    mutable std::array<double, 3> lastAnchorForceIN{0.0, 0.0, 0.0};
    mutable std::array<double, 3> lastAnchorForceJN{0.0, 0.0, 0.0};
    mutable std::vector<std::array<double,3>> lastMountPointsMm;
    mutable std::vector<std::array<double, 3>> lastPulleyReactionsN;
    mutable std::vector<motion::MotionVector<>> lastCenterlinePoints;
    mutable std::vector<double> lastPointStressMPa;
    mutable std::vector<double> lastSpanTensionN;
    mutable std::vector<double> lastSlipMmS;
    mutable std::vector<double> lastWrapRad;
    mutable std::vector<bool> lastLifted;
    mutable std::vector<double> lastEntryRad, lastExitRad;
    mutable std::vector<std::array<double,3>> lastPulleyMomentsNmm;
    mutable double lastLengthRateMmS=0., lastElasticEnergyJ=0., lastDampingLossW=0.;
    mutable NativeWinchCurve::Sample lastPayout;
    mutable double lastWinchPowerW=0.;

    explicit NativePulleyCableLoad(std::vector<std::shared_ptr<motion::MotionLoadable>>& loadables,
                                   std::vector<std::shared_ptr<motion::MotionBody>> bodies)
        : motion::MotionLoadCustomMultiple(loadables)
        , uniqueBodies(std::move(bodies))
    {
        for (int i = 0; i < static_cast<int>(uniqueBodies.size()); ++i)
            bodySlot[uniqueBodies[i].get()] = i;
    }

    int registerBodySlot(const std::shared_ptr<motion::MotionBody>& b) const
    {
        if (!b || b->GetBodyFixed())
            return -1;
        const auto it = bodySlot.find(b.get());
        return (it != bodySlot.end()) ? it->second : -1;
    }

    motion::MotionObj* Clone() const override { return new NativePulleyCableLoad(*this); }
    void Update(double time) override {
        // 同一迭代内的载荷与切线扰动必须读取同一时刻的收放量。回退时允许时间减小。
        evaluationTime=time;
        motion::MotionLoadCustomMultiple::Update(time);
    }
    bool IsStiff() override { return true; }
    void LoadIntLoadResidual_Mv(motion::MotionVectorDynamic<>&,
                                const motion::MotionVectorDynamic<>&,
                                double) override {}

    void ComputeQ(motion::MotionState* state_x, motion::MotionStateDelta* state_w) override
    {
        evaluateState(state_x, state_w, false, 1.0,evaluationTime);
    }

    void evaluateState(motion::MotionState* state_x,
                       motion::MotionStateDelta* state_w,
                       bool recordTelemetry,
                       double areaMm2,double seconds)
    {
        load_Q.setZero();
        const int nBodies = static_cast<int>(uniqueBodies.size());
        std::vector<motion::MotionVector<>> comPos(nBodies);
        std::vector<motion::MotionQuaternion<>> rot(nBodies, motion::QUNIT);
        std::vector<motion::MotionVector<>> vel(nBodies);
        std::vector<motion::MotionVector<>> omegaWorld(nBodies);

        for (int bi = 0; bi < nBodies; ++bi) {
            const auto& b = uniqueBodies[bi];
            if (state_x && state_x->size() >= (bi + 1) * 7) {
                comPos[bi] = motion::MotionVector<>(state_x->coeff(bi * 7 + 0),
                                                    state_x->coeff(bi * 7 + 1),
                                                    state_x->coeff(bi * 7 + 2));
                rot[bi] = motion::MotionQuaternion<>(state_x->coeff(bi * 7 + 3),
                                                     state_x->coeff(bi * 7 + 4),
                                                     state_x->coeff(bi * 7 + 5),
                                                     state_x->coeff(bi * 7 + 6));
                rot[bi].Normalize();
            } else {
                comPos[bi] = b->GetPos();
                rot[bi] = b->GetRot();
            }
            if (state_w && state_w->size() >= (bi + 1) * 6) {
                vel[bi] = motion::MotionVector<>(state_w->coeff(bi * 6 + 0),
                                                 state_w->coeff(bi * 6 + 1),
                                                 state_w->coeff(bi * 6 + 2));
                const motion::MotionVector<> wLoc(state_w->coeff(bi * 6 + 3),
                                                  state_w->coeff(bi * 6 + 4),
                                                  state_w->coeff(bi * 6 + 5));
                omegaWorld[bi] = rot[bi].Rotate(wLoc);
            } else {
                vel[bi] = b->GetPos_dt();
                omegaWorld[bi] = rot[bi].Rotate(b->GetWvel_loc());
            }
        }

        auto evalPointAndVel = [&](int slot, const std::shared_ptr<motion::MotionBody>& b, const motion::MotionVector<>& loc)
            -> std::pair<motion::MotionVector<>, motion::MotionVector<>> {
            if (slot >= 0) {
                const motion::MotionVector<> rArm = rot[slot].Rotate(loc);
                return {comPos[slot] + rArm, vel[slot] + Vcross(omegaWorld[slot], rArm)};
            }
            if (b)
                return {b->TransformPointLocalToParent(loc), motion::MotionVector<>(0, 0, 0)};
            return {loc, motion::MotionVector<>(0, 0, 0)};
        };

        auto evalDir = [&](int slot, const std::shared_ptr<motion::MotionBody>& b, const motion::MotionVector<>& locDir)
            -> motion::MotionVector<> {
            if (slot >= 0)
                return normalizedOr(rot[slot].Rotate(locDir), motion::MotionVector<>(0, 0, 1));
            if (b)
                return normalizedOr(b->TransformDirectionLocalToParent(locDir), motion::MotionVector<>(0, 0, 1));
            return normalizedOr(locDir, motion::MotionVector<>(0, 0, 1));
        };

        const auto [pI, vI] = evalPointAndVel(anchorI.slot, anchorI.body, anchorI.localPoint);
        const auto [pJ, vJ] = evalPointAndVel(anchorJ.slot, anchorJ.body, anchorJ.localPoint);

        const int nP = static_cast<int>(pulleys.size());
        std::vector<motion::MotionVector<>> centers(nP), axes(nP), wheelVel(nP), wheelOmega(nP);
        std::vector<double> radii(nP), muList(nP);
        std::vector<int> sides(nP);
        std::vector<bool> keepWrap(nP);
        for (int i = 0; i < nP; ++i) {
            const auto& pl = pulleys[i];
            const auto [cW, vW] = evalPointAndVel(pl.slot, pl.body, pl.localCenter);
            centers[i] = cW;
            wheelVel[i] = vW;
            wheelOmega[i] = (pl.slot >= 0) ? omegaWorld[pl.slot] : motion::MotionVector<>(0, 0, 0);
            axes[i] = evalDir(pl.slot, pl.body, pl.localAxis);
            radii[i] = pl.radiusMm;
            muList[i] = pl.frictionCoeff;
            sides[i] = pl.wrapSide;
            keepWrap[i] = pl.keepWrap;
        }

        const auto geom = PulleyPath::compute(pI,pJ,centers,axes,radii,sides,keepWrap,lastWrapRad,lastLifted);
        if (!geom.error.isEmpty())
            failCable(QStringLiteral("滑轮拉索 %1，%2").arg(cableId).arg(geom.error));
        const auto startPay=winch.at(seconds);
        const auto endPay=endWinch.at(seconds);
        const NativeWinchCurve::Sample payout{startPay.payoutMm+endPay.payoutMm,startPay.speedMmS+endPay.speedMmS};
        const double freeLength=freeLengthMm+payout.payoutMm;
        if (!(freeLength>1.e-3) || !std::isfinite(freeLength) || !std::isfinite(payout.speedMmS))
            failCable(QStringLiteral("滑轮拉索 %1 在 %2 s 的自由长度或放绳速度无效。").arg(cableId).arg(seconds));
        const double extension = geom.totalLengthMm - freeLength;
        // 仅计入仍与绳接触的轮。每跨速率包含两个切点在轮面内的相对运动。
        const bool distribute=installedSpanMm>0. && capstanFriction;
        double totalRate=0.,straightLength=0.,straightRate=0.;
        std::vector<double> spanRates,straightRates;
        if (distribute) straightRates.reserve(geom.spans.size());
        spanRates.reserve(geom.spans.size());
        const motion::MotionVector<> zero(0.,0.,0.);
        for (const auto& s : geom.spans) {
            const int l=s.left, r=s.right;
            const auto v0=l<0 ? vI : wheelVel[l]+Vcross(wheelOmega[l],s.start-centers[l]);
            const auto v1=r>=nP ? vJ : wheelVel[r]+Vcross(wheelOmega[r],s.end-centers[r]);
            const double rate=s.rate(v0,v1,l<0?zero:wheelOmega[l],r>=nP?zero:wheelOmega[r]);
            spanRates.push_back(rate);
            totalRate+=rate;
            if (distribute) {
                straightLength+=s.length;
                straightRates.push_back(s.straightRate(v0,v1,l<0?zero:wheelOmega[l],r>=nP?zero:wheelOmega[r]));
                straightRate+=straightRates.back();
            }
        }

        const double stretchRate=totalRate-payout.speedMmS;
        double baseTensionMN = 0.0, elasticMN = 0.0;
        if (extension > 0.0) {
            double engage = 1.0;
            if (engagementWidthMm > 1e-12 && extension < engagementWidthMm) {
                const double r = std::clamp(extension / engagementWidthMm, 0.0, 1.0);
                engage = r * r * (3.0 - 2.0 * r);
            }
            // 等效直段采用当前长度定义应变。线性输入沿用原来的常刚度。
            elasticMN = stiffnessMNmm * extension;
            if (installedSpanMm>0.)
                elasticMN *= installedSpanMm/(relaxedSpanMm+extension);
            const double dampMN = dampingMNsMm * stretchRate * engage;
            baseTensionMN = std::max(0.0, elasticMN + dampMN);
        }

        // 新建等效绳只把直段计入轴向柔度。第 i 跨的伸长 xᵢ=x·lᵢ/S，
        // S 是正在承载的直段总长。对份额本身也求导，否则换向时轮速会偏大。
        // 既有常刚度绳沿用每跨加相邻半包角的分配方式。
        const double sumLength=distribute?straightLength:geom.totalLengthMm;
        const double strain=distribute?std::max(0.,extension)/sumLength:0.;
        std::vector<double> slip(nP,0.);
        const auto halfArc = [&](int i) {
            return i>=0 && i<nP ? 0.5*radii[i]*geom.wrapAngleRad[i] : 0.;
        };
        const auto shareLength = [&](const PulleyPath::Span& span) {
            return distribute?span.length:span.length+halfArc(span.left)+halfArc(span.right);
        };
        double sumRate=0., station=0., stationRate=0.;
        for (size_t k=0;k+1<geom.spans.size();++k) {
            const auto& span=geom.spans[k];
            station+=shareLength(span);
            sumRate+=spanRates[k];
            // 相对流入速度从首端开始累积，末端放绳沿反向流入。两端等量反向时仍有绳速。
            const double fraction=station/sumLength;
            if (distribute) stationRate+=straightRates[k];
            slip[span.right]=startPay.speedMmS+stretchRate*fraction-sumRate+
                strain*(stationRate-fraction*straightRate);
        }
        std::vector<double> spanTensionMN(nP + 1, baseTensionMN);
        if (capstanFriction && baseTensionMN > 0.0 && nP > 0) {
            // 对数域递推，避免多轮连乘溢出。正滑差对应出口侧张力较大。
            std::vector<double> logWeight(nP + 1, 0.0);
            for (int i = 0; i < nP; ++i) {
                // 导入时给出的是达到全摩擦的滑移速度，在零点和两端之间采用光滑的奇三次函数。
                // 没有规定过渡速度的既有模型沿用原有的双曲正切规律。
                const double limit=pulleys[i].slipTransitionMmS;
                const double ratio=limit>0. ? std::clamp(slip[i]/limit,-1.,1.) : 0.;
                const double blend=limit>0. ? ratio*(1.5-.5*ratio*ratio) : std::tanh(slip[i]/2.);
                const double exponent = std::max(0.0, muList[i]) * geom.wrapAngleRad[i] * blend;
                logWeight[i + 1] = logWeight[i] + exponent;
                if (!std::isfinite(logWeight[i + 1]))
                    failCable(QStringLiteral("滑轮 %1 的摩擦参数超出计算范围。").arg(i+1));
            }
            const double top = *std::max_element(logWeight.begin(), logWeight.end());
            double sum = 0.0;
            for (int s = 0; s <= nP; ++s) {
                spanTensionMN[s] = std::exp(logWeight[s] - top);
            }
            for (const auto& span : geom.spans) sum += shareLength(span)*spanTensionMN[span.left+1];
            const double scale = baseTensionMN * sumLength / sum;
            for (auto& tension : spanTensionMN)
                tension *= scale;
        }

        auto addWorldForceOnSlot = [&](int slot, const motion::MotionVector<>& worldPt, const motion::MotionVector<>& forceMN,
                                      const motion::MotionVector<>& couple) {
            if (slot < 0)
                return;
            load_Q(slot * 6 + 0) += forceMN.x();
            load_Q(slot * 6 + 1) += forceMN.y();
            load_Q(slot * 6 + 2) += forceMN.z();
            const motion::MotionVector<> tauLoc = rot[slot].RotateBack(Vcross(worldPt - comPos[slot], forceMN)+couple);
            load_Q(slot * 6 + 3) += tauLoc.x();
            load_Q(slot * 6 + 4) += tauLoc.y();
            load_Q(slot * 6 + 5) += tauLoc.z();
        };

        motion::MotionVector<> forceOnI(0, 0, 0);
        motion::MotionVector<> forceOnJ(0, 0, 0);
        std::vector<motion::MotionVector<>> forceOnPulley(nP, motion::MotionVector<>(0, 0, 0));

        std::vector<motion::MotionVector<>> momentOnPulley(nP,zero);
        for (const auto& s : geom.spans) {
            const int l=s.left, r=s.right;
            const double tension=spanTensionMN[l+1];
            // 伸长份额变化带来的构形力。其功率为 x/S·Σ(Tᵢ−T均)·l̇ᵢ，
            // 与滑移耗散中的附加项抵消。纯轮轴扭矩仍为半径乘张力差。
            const double transport=strain*(tension-baseTensionMN);
            const auto f=s.gradient*tension-s.straightGradient*transport;
            if (l<0) {
                addWorldForceOnSlot(anchorI.slot,s.start,f,zero);
                forceOnI+=f;
            } else {
                const auto couple=s.coupleL*tension-s.straightCoupleL*transport;
                forceOnPulley[l]+=f;
                momentOnPulley[l]+=Vcross(s.start-centers[l],f)+couple;
            }
            if (r>=nP) {
                addWorldForceOnSlot(anchorJ.slot,s.end,-f,zero);
                forceOnJ-=f;
            } else {
                const auto couple=s.coupleR*tension-s.straightCoupleR*transport;
                forceOnPulley[r]-=f;
                momentOnPulley[r]+=Vcross(s.end-centers[r],-f)+couple;
            }
        }

        // 圆槽绕自身轴旋转不改变总绳长。两切点各自的轴向力矩为 ±RT，
        // 先在轮心合力，再以张力差求轴向力矩，可避免等张力时相减的舍入误差
        // 被静力差分放大。保留偏斜跨的横向力偶以及轮心相对质心的力臂。
        for (int i=0; i<nP; ++i) {
            if (geom.lifted[i]) continue;
            const auto axis=axes[i].GetNormalized()*(sides[i]<0 ? -1. : 1.);
            const double torque=radii[i]*(spanTensionMN[i+1]-spanTensionMN[i]);
            auto& moment=momentOnPulley[i];
            moment+=axis*(torque-axis.Dot(moment));
            addWorldForceOnSlot(pulleys[i].slot,centers[i],forceOnPulley[i],moment);
        }
        if (recordTelemetry) {
            double maxTN = 0.0;
            double minTN = std::numeric_limits<double>::infinity();
            for (double T : spanTensionMN) {
                const double tN = T * 0.001;
                maxTN = std::max(maxTN, tN);
                minTN = std::min(minTN, tN);
            }
            if (!std::isfinite(minTN))
                minTN = 0.0;
            lastMaxTensionN = maxTN;
            lastMinTensionN = minTN;
            lastTotalLengthMm = geom.totalLengthMm;
            lastExtensionMm = extension;
            lastAnchorForceIN = {forceOnI.x() * 0.001, forceOnI.y() * 0.001, forceOnI.z() * 0.001};
            lastAnchorForceJN = {forceOnJ.x() * 0.001, forceOnJ.y() * 0.001, forceOnJ.z() * 0.001};
            lastMountPointsMm.resize(2+nP);
            lastMountPointsMm[0]={pI.x(),pI.y(),pI.z()};
            lastMountPointsMm[1]={pJ.x(),pJ.y(),pJ.z()};
            for (int i=0;i<nP;++i)
                lastMountPointsMm[2+i]={centers[i].x(),centers[i].y(),centers[i].z()};
            lastPulleyReactionsN.resize(nP);
            for (int i = 0; i < nP; ++i)
                lastPulleyReactionsN[i] = {forceOnPulley[i].x() * 0.001, forceOnPulley[i].y() * 0.001, forceOnPulley[i].z() * 0.001};

            lastSpanTensionN.resize(nP + 1);
            for (int s = 0; s <= nP; ++s)
                lastSpanTensionN[s] = 0.001 * spanTensionMN[s];
            lastSlipMmS = slip;
            lastWrapRad = geom.wrapAngleRad;
            lastLifted = geom.lifted;
            lastEntryRad = geom.entryRad;
            lastExitRad = geom.exitRad;
            lastPulleyMomentsNmm.resize(nP);
            for (int i=0;i<nP;++i) {
                const auto m=momentOnPulley[i]*.001;
                lastPulleyMomentsNmm[i]={m.x(),m.y(),m.z()};
            }
            lastLengthRateMmS=totalRate;
            const double stretched=std::max(0.,extension);
            lastElasticEnergyJ=.5e-6*stiffnessMNmm*stretched*stretched;
            if (installedSpanMm>0.) {
                // U 为弹力对伸长的积分。小伸长时用级数避免 x−ln(1+x) 两数相消。
                const double x=stretched/relaxedSpanMm;
                const double work=x<1.e-4?x*x*(.5-x*(1./3.-x*.25)):x-std::log1p(x);
                lastElasticEnergyJ=1.e-6*stiffnessMNmm*installedSpanMm*relaxedSpanMm*work;
            }
            lastDampingLossW=(baseTensionMN-elasticMN)*stretchRate*1.e-6;
            lastPayout=payout;
            // 收绳时卷筒向拉索输入正功率。摩擦使首末跨张力不等，分别计算两端做功。
            lastWinchPowerW=-(lastSpanTensionN.front()*startPay.speedMmS+
                              lastSpanTensionN.back()*endPay.speedMmS)*.001;
            lastCenterlinePoints.clear();
            lastPointStressMPa.clear();
            const double invArea = (areaMm2 > 0.) ? (1.0 / areaMm2) : 0.0;
            samplePulleyPath(geom, pI, pJ, centers, axes, sides,
                [&](const auto& pt, int span, double mix) {
                    const double in = lastSpanTensionN[span];
                    const double out = lastSpanTensionN[std::min(span + 1, nP)];
                    lastCenterlinePoints.push_back(pt);
                    lastPointStressMPa.push_back((in + (out - in) * mix) * invArea);
                });
        }
    }
};

namespace {

using CableSurfaceCache = std::map<int, std::shared_ptr<const NativeCableSurface>>;

void collectCableContactTargets(NativeCableContactSet& handler, CableSurfaceCache& surfaces,
                                motion::fea::CableFlexibleContact::Targets& elastic,
                                NativeMotionSystem& system, const NativeMotionInput& input,
                                const QJsonObject& cableDef)
{
    const int id = cableDef.value("id").toInt();
    const auto explicitIds = cableDef.value("contactBodyIds").toArray();
    std::set<int> added;
    auto consider = [&](int bid) {
        if (!added.insert(bid).second || !cableUsesContactBody(cableDef, bid)) return;
        auto deformable=system.flexibleSurfaces.find(bid);
        if (deformable!=system.flexibleSurfaces.end()) {
            elastic.push_back(deformable->second);
            return;
        }
        const auto it = system.nativeBodies.find(bid);
        const auto body = it == system.nativeBodies.end() ? nullptr : it->second;
        if (!body ||
            !input.geometry || !input.geometry->bodyMeshes.count(bid) ||
            input.geometry->bodyMeshes.at(bid).triangles.empty()) {
            if (!explicitIds.isEmpty())
                failCable(QStringLiteral("柔性线缆 %1 的接触体 %2 无可用表面，请选择有几何的运动体。").arg(id).arg(bid));
            return;
        }
        auto& surface = surfaces[bid];
        if (!surface) surface = std::make_shared<NativeCableSurface>(input.geometry->bodyMeshes.at(bid));
        handler.targets.push_back({body, surface});
    };
    if (explicitIds.isEmpty()) {
        for (const auto& item : system.nativeBodies) consider(item.first);
        for (const auto& item : system.flexibleSurfaces) consider(item.first);
    } else {
        for (const auto& v : explicitIds) consider(v.toInt(-1));
    }
    if (handler.targets.empty() && elastic.empty())
        failCable(QStringLiteral("柔性线缆 %1 未找到可接触的实体，请选择有几何的非夹具运动体，或关闭接触。").arg(id));
}

} // namespace

// 静平衡与全程仿真应从同一安装定义出发。只在全程仿真中解析实际刚体和接触面。
static void prepareFlexibleLine(const QJsonObject& o,motion::fea::CableLineDefinition& data,
                                NativeCableSectionProps& props)
{
    const int id=o.value("id").toInt(-1);
    const int elemCount = std::clamp(o.value("elementCount").toInt(10), 2, 64);
    const int nodeCount = elemCount + 1;
    double arcLengthMm = 0.0;
    const auto issue = cableAnalysisIssue(o);
    if (!issue.isEmpty())
        failCable(QStringLiteral("柔性线缆 %1，%2").arg(id).arg(issue));
    std::vector<std::pair<int, int>> clamps;
    const auto pts = sampleCableRoute(o, nodeCount, &arcLengthMm, &clamps);
    const auto bindingIssue=cableAnchorIssue(o,pts,clamps,nodeCount);
    if (!bindingIssue.isEmpty()) failCable(QStringLiteral("柔性线缆 %1，%2").arg(id).arg(bindingIssue));
    for (int k = 1; k < nodeCount; ++k) {
        if ((pts[k]-pts[k-1]).Length() <= 1e-6)
            failCable(QStringLiteral("柔性线缆 %1 的第 %2 段长度过小，请调整路径或增加单元数。").arg(id).arg(k));
    }
    if (arcLengthMm <= 1e-3)
        failCable(QStringLiteral("柔性线缆 %1 的几何路径总长度过短。").arg(id));

    props = computeCableSectionProps(o);
    const double chordSum=polylineLength(pts);
    FlexibleCableLengths lengths;
    const auto lengthIssue=resolveFlexibleLengths(o,props.EA_N,chordSum,arcLengthMm,lengths);
    if (!lengthIssue.isEmpty())
        failCable(QStringLiteral("柔性线缆 %1，%2").arg(id).arg(lengthIssue));

    data.section=props;
    data.nodesMm=pts;
    data.frame=cableFrameOptions(&o);
    data.useAncf=o.value("formulation")==QLatin1String("ANCFCable");
    data.straightReference=o.value("stressFreeState")==QLatin1String("Straight");
    data.restLengthMm=lengths.restMm;
    data.rayleighAlphaPerS=std::max(0.,o.value("rayleighAlpha").toDouble());
    data.rayleighBetaS=std::max(0.,o.value("rayleighBeta").toDouble(.002));
    const auto materialIssue=cableMaterialLayout(o,pts,clamps,lengths,&data.elementScale);
    if (!materialIssue.isEmpty()) failCable(QStringLiteral("柔性线缆 %1，%2").arg(id).arg(materialIssue));
    const QString endCondI = o.value("endConditionI").toString("Clamped");
    const QString endCondJ = o.value("endConditionJ").toString("Clamped");
    std::set<int> constrainedNodeIndices;
    auto bindNode = [&](int node, const QString& mode, int waypoint) {
        if (mode == QLatin1String("Free"))
            return;
        if (!constrainedNodeIndices.insert(node).second)
            failCable(QStringLiteral("柔性线缆 %1 的路径点 %2 与已有夹具重合。").arg(id).arg(waypoint+1));
        motion::fea::CableMount binding;
        binding.nodeIndex = node;
        if (waypoint>=0) {
            binding.materialStationMm=lengths.materialStationMm.value(waypoint);
        } else if (node>0) binding.materialStationMm=data.restLengthMm;
        binding.clamped=mode==QLatin1String("Clamped");
        binding.waypoint = waypoint;
        data.mounts.push_back(std::move(binding));
    };
    bindNode(0, endCondI, -1);
    bindNode(nodeCount-1, endCondJ, -1);
    const auto rows = o.value("waypoints").toArray();
    for (const auto& pair : clamps) {
        const auto wp = rows.at(pair.first).toObject();
        bindNode(pair.second, wp.value("clampMode").toString(), pair.first);
    }
}

// 工况的夹具位置固定，解和校核均只读本次装配快照。
CableWeightPreview previewCableWeight(const QJsonObject& row,const CableRoute::Vec& gravityMmS2,
                                      int scenarioId,const CableRoute::Space* space,const std::atomic_bool* stop)
{
    CableWeightPreview out;
    using Status=motion::fea::CableEquilibriumStatus;
    if (row.value("contactEnabled").toBool()) {
        out.issue="已启用接触。请在全程仿真中计算接触反力。";return out;
    }
    if (row.value("formulation")=="ANCFCable") {
        out.issue="静平衡预览适用于共旋梁。索单元请用全程仿真。";return out;
    }
    NativeCableSectionProps props;
    motion::fea::CableLineDefinition data;
    try {
        prepareFlexibleLine(row,data,props);
    } catch (const std::exception& error) {
        out.issue=QString::fromUtf8(error.what());return out;
    }
    const motion::MotionVector<> g(gravityMmS2[0],gravityMmS2[1],gravityMmS2[2]);
    const auto eq=motion::fea::solveCableEquilibrium(data,g,stop);
    switch (eq.status) {
    case Status::Unrestrained:out.issue="静平衡需要至少一处固夹，请检查端点和夹具。";return out;
    case Status::Cancelled:out.issue="已停止计算。";return out;
    case Status::Unsupported:out.issue="当前单元或接触设置需要全程仿真。";return out;
    case Status::Invalid:out.issue="请检查线缆的材料、原长与夹持设置。";return out;
    case Status::NotConverged:out.issue="静平衡未收敛，请检查原长、夹持和路径。";return out;
    case Status::Converged:break;
    }
    const auto& pts=eq.state.positionsMm;
    const auto& rots=eq.state.rotations;
    out.loaded=CableRoute::Review(motion::fea::CableRoute::inspectState(
        pts,rots,CableRoute::sectionRadius(row),space));
    if (!out.loaded.legalShape()) {
        out.issue=out.loaded.issue.isEmpty()?QStringLiteral("平衡形状无法校核。"):out.loaded.issue;
        return out;
    }
    auto mesh=std::make_shared<NativeCablePolylineSample>();
    buildCableSurfaceMesh(pts,props.visualRadiusMm,{},*mesh,true,&props,&rots);
    if (mesh->surfaceTriangles.empty()) {out.issue="无法生成线缆截面。";return out;}
    mesh->centerlinePoints=pts;
    out.shape=mesh;
    out.iterations=eq.iterations;
    out.displacementMm=eq.maximumDisplacementMm;
    out.weightN=g.Length()*data.section.massPerLengthKgM*data.restLengthMm*1.e-6;
    out.imbalanceN=eq.loadErrorN;
    std::vector<const motion::fea::CableSupportLoad*> clamps(pts.size(),nullptr);
    for (const auto& load:eq.reactions) {
        clamps[load.nodeIndex]=&load;
        out.supportN=std::max(out.supportN,CableRoute::norm(load.forceN));
    }

    auto& csv=out.nodesCsv;
    csv="\xEF\xBB\xBF"
        "node,rest_s_mm,installed_x_mm,installed_y_mm,installed_z_mm,x_mm,y_mm,z_mm,dx_mm,dy_mm,dz_mm,displacement_mm,"
        "mount,fx_N,fy_N,fz_N,mx_Nmm,my_Nmm,mz_Nmm,gravity_source,scenario_id,gx_mm_s2,gy_mm_s2,gz_mm_s2,"
        "line_density_kg_m,weight_N,load_error_N,iterations\r\n";
    const auto append=[&](double value){csv+=',';csv+=QByteArray::number(value,'g',17);};
    double accumulated=0.;
    for (std::size_t i=0;i<pts.size();++i) {
        const auto& p=data.nodesMm[i];
        const auto d=pts[i]-p;
        if (i) accumulated+=(p-data.nodesMm[i-1]).Length()*(data.elementScale.empty()
            ?data.restLengthMm/polylineLength(data.nodesMm):data.elementScale[i-1]);
        csv+=QByteArray::number(int(i)+1);
        append(accumulated);
        for (auto v:{p.x(),p.y(),p.z(),pts[i].x(),pts[i].y(),pts[i].z(),d.x(),d.y(),d.z(),d.Length()}) append(v);
        if (const auto* r=clamps[i]) {
            csv+=r->clamped?",clamped":",position";
            for (double v:r->forceN) append(v);
            for (double v:r->torqueNmm) append(v);
        } else csv+=",free,,,,,,";
        if (scenarioId<0) csv+=",standard,";
        else {csv+=",scenario,";csv+=QByteArray::number(scenarioId);}
        for (double v:gravityMmS2) append(v);
        append(data.section.massPerLengthKgM);
        append(out.weightN);append(out.imbalanceN);append(eq.iterations);
        csv+="\r\n";
    }
    return out;
}

namespace CableFit {
Envelope envelope(const Input& in,const Design& design,int index,const std::atomic_bool* stop) {
    return makeEnvelope(in,design,index,stop);
}

int sampleCount(const Input& input) {return motion::fea::cableFitSampleCount(options(input));}

Report run(const Input& in,const CableRoute::Space* space,const std::atomic_bool* stop,std::atomic<int>* progress) {
    namespace mf=motion::fea;
    using Status=mf::CableFitReport::Status;
    Report out;
    if (Harness::coupled(in.row,{})) {
        out.issue="该线参与分支、导向或接触。请解除相关连接后再做单线夹点计算。";return out;
    }
    if (in.row.value("contactEnabled").toBool() || in.row.value("formulation")=="ANCFCable") {
        out.issue="原长与夹点计算适用于未启用接触的共旋梁。";return out;
    }
    mf::CableFitModel model;
    NativeCableSectionProps props;
    try {
        prepareFlexibleLine(in.row,model.line,props);
    } catch (const std::exception& error) {
        out.issue=QString::fromUtf8(error.what());return out;
    }
    const auto points=CableRoute::controls(in.row);
    const auto knots=in.row.value("waypoints").toArray();
    model.route=CableRoute::definition(in.row);
    auto params=options(in);
    for (int i=0;i<int(model.line.mounts.size());++i) {
        const auto& mount=model.line.mounts[i];
        const int k=mount.waypoint;
        const int key=k>=0?k+1:(mount.nodeIndex==0?0:int(points.size())-1);
        if (k>=0 && knots.at(k).toObject().contains("materialStation")) model.fixedStations.insert(k);
        if (key==in.control) params.supportIndex=i;
    }
    if (in.control < -1 || (in.control>=0 && params.supportIndex<0)) {
        out.issue="请选择已夹持的端点或中间夹具。";return out;
    }
    const auto report=mf::studyCableFit(model,params,space,stop,progress);
    switch (report.status) {
    case Status::Invalid:out.issue="请检查安装路径、工况和材料。";return out;
    case Status::Unsupported:out.issue="静平衡需要至少一处固夹。";return out;
    case Status::InvalidRange:out.issue="请检查调整范围与公差。最短原长必须大于零。";return out;
    case Status::UnknownMount:out.issue="未匹配到夹持位置，请检查夹具和材料位置。";return out;
    case Status::Cancelled:out.cancelled=true;return out;
    case Status::Complete:break;
    }
    out.recommended=report.recommended;
    out.csv=header();
    out.designs.reserve(report.designs.size());
    for (const auto& source:report.designs) {
        const double base=model.line.restLengthMm;
        Design d;
        d.nominal=nominalRow(in,points,base,source);
        d.lengthMm=source.lengthMm;d.shiftMm=source.shiftMm;
        d.worstForceN=source.worstForceN;d.worstCurvature=source.worstCurvature;
        d.smallestGapMm=source.smallestGapMm;
        d.passed=source.passed;d.feasible=source.feasible();
        d.installed=CableRoute::Review(source.installed);
        d.samples.reserve(source.samples.size());
        for (const auto& raw:source.samples) {
            if (stop && stop->load()) {Report r;r.cancelled=true;return r;}
            Sample sample;
            sample.lengthErrorMm=raw.lengthErrorMm;sample.positionErrorMm=raw.positionErrorMm;
            sample.passed=raw.passes();sample.forceN=raw.forceN;sample.criticalNode=raw.criticalNode;
            sample.displacementMm=raw.equilibrium.maximumDisplacementMm;
            sample.loaded=CableRoute::Review(raw.loaded);
            sample.issue=problems(in,d.installed,sample,raw);
            if (raw.evaluated()) {
                const auto& state=raw.equilibrium.state;
                auto mesh=std::make_shared<NativeCablePolylineSample>();
                buildCableSurfaceMesh(state.positionsMm,props.visualRadiusMm,{},*mesh,true,&props,&state.rotations);
                if (mesh->surfaceTriangles.empty()) {
                    Report failure;failure.issue="无法生成线缆截面。";return failure;
                }
                mesh->centerlinePoints=state.positionsMm;
                sample.shape=std::move(mesh);
            }
            const int index=int(out.designs.size());
            appendCase(out.csv,in,raw,d,sample,base,index,int(d.samples.size()),index==out.recommended);
            d.samples.push_back(std::move(sample));
        }
        out.designs.push_back(std::move(d));
    }
    return out;
}
} // namespace CableFit

void checkNativeCableStarts(const NativeMotionSystem& system)
{
    for (const auto& rt:system.cables.flexibleCables) {
        if (!rt.equilibriumStart) continue;
        try {
            motion::fea::checkCableDynamicStart(*rt.line,*rt.equilibriumStart);
        } catch (const std::exception& ex) {
            failCable(QStringLiteral("%1（%2），%3").arg(rt.name).arg(rt.id).arg(QString::fromUtf8(ex.what())));
        }
    }
}

void buildNativeCables(NativeMotionSystem& system,
                       const NativeMotionInput& input,
                       const std::map<QString, std::string>& bodyOverrides,
                       const std::function<bool()>& stopRequested)
{
    system.cables = NativeCableRuntimeSet{};
    bool hasFlexCable = false;
    CableSurfaceCache surfaces;
    const auto harnessLines=input.document.collection("flexibleCables");
    // 每条线缆只有 2 至 64 个单元。小网格的并行原子求和会改变末位舍入，
    // 在分段驱动的换向时刻可引起隐式积分器走不同的迭代分支。固定装配顺序，
    // 保持碰撞、矩阵求解线程与模型参数不变。
    int lineElements=0;
    for (const auto& v:harnessLines) {
        const auto cable=v.toObject();
        if (cable.value("enabled").toBool(true))
            lineElements+=std::clamp(cable.value("elementCount").toInt(10),2,64);
    }
    if (lineElements>0 && lineElements<=256 && system.GetNumThreadsMotion()>1)
        system.SetNumThreads(1,system.GetNumthreadsCollision(),system.GetNumthreadsEigen());
    const auto issue=Harness::issue(harnessLines,input.document.collection("bodies"));
    if (!issue.isEmpty()) failCable(issue);

    for (const auto& val : input.document.collection("flexibleCables")) {
        const QJsonObject o = val.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        hasFlexCable = true;

        const int id = o.value("id").toInt(-1);
        const int bodyIId = o.value("bodyIId").toInt(-1);
        const int bodyJId = o.value("bodyJId").toInt(-1);
        auto bodyI = resolveCableBody(system, bodyIId, bodyOverrides, QStringLiteral("fc_%1_I").arg(id));
        auto bodyJ = resolveCableBody(system, bodyJId, bodyOverrides, QStringLiteral("fc_%1_J").arg(id));
        NativeCableSectionProps props;
        motion::fea::CableLineDefinition data;
        prepareFlexibleLine(o,data,props);
        const auto& pts=data.nodesMm;
        const auto startIssue=cableDynamicStartIssue(o);
        if (!startIssue.isEmpty()) failCable(QStringLiteral("柔性线缆 %1，%2").arg(id).arg(startIssue));
        NativeFlexibleCableRuntime rt;
        rt.id=id;
        rt.name=o.value("name").toString(QStringLiteral("柔性线缆_%1").arg(id));
        rt.bendLimitMm=o.value("minimumBendRadius").toDouble(0.);
        if (props.sectionMode=="DirectRigidity")
            rt.inspectionDiameterMm=o.value("inspectionDiameter").toDouble();
        const auto rows=o.value("waypoints").toArray();
        for (auto& binding:data.mounts) {
            const int waypoint=binding.waypoint,node=binding.nodeIndex;
            auto& body=binding.body;
            if (waypoint<0) body=node==0?bodyI:bodyJ;
            else body=resolveCableBody(system,rows.at(waypoint).toObject().value("bodyId").toInt(-1),
                                       bodyOverrides,QStringLiteral("fc_%1_wp_%2").arg(id).arg(waypoint));
            if (!body)
                failCable(QStringLiteral("柔性线缆 %1 的%2安装体不存在。")
                    .arg(id).arg(waypoint < 0 ? (node == 0 ? QStringLiteral("首端") : QStringLiteral("尾端"))
                                               : QStringLiteral("路径点 %1 ").arg(waypoint + 1)));
        }
        motion::fea::CableFlexibleContact::Targets elastic;
        NativeCableContactParameters material;
        size_t rigidTargets=0;
        // 按目标体的实际表示分流，夹具、节点和初始弦长规则保持一致。
        if (o.value("contactEnabled").toBool(false)) {
            const double cRad = o.value("contactRadius").toDouble(props.visualRadiusMm);
            const auto method=o.value("contactMethod");
            if (!method.isUndefined() && method!="Node" && method!="Distributed")
                failCable(QStringLiteral("柔性线缆 %1 的接触方式无效。").arg(id));
            const bool distributed=method=="Distributed";
            const double spacing=distributed?o.value("contactMaxSpacing").toDouble(-1.):0.;
            if (distributed && !(spacing>0. && std::isfinite(spacing)))
                failCable(QStringLiteral("柔性线缆 %1 的分布接触间距须为正数。").arg(id));
            // 节点法按单点给定，分布法按初始弦长给定。积分权重和双端切线由引擎组装。
            const double cKn=(distributed?o.value("contactLineStiffness").toDouble(-1.):
                              o.value("contactStiffness").toDouble(500.0))*1000.;
            const double depth = o.value("contactDampingDepth").toDouble(.1);
            if (cRad <= 0. || cKn <= 0. || depth <= 0.)
                failCable(QStringLiteral("柔性线缆 %1 的接触半径、刚度和阻尼过渡深度须大于零。").arg(id));
            const double cGn=(distributed?o.value("contactLineDamping").toDouble(-1.):
                              o.value("contactDamping").toDouble(1.0))*1000.;
            if (!std::isfinite(cKn) || !std::isfinite(cGn) || cGn<0.)
                failCable(QStringLiteral("柔性线缆 %1 的接触参数无效，请检查刚度和阻尼。").arg(id));
            const double cMu = std::max(0.0, o.value("contactFriction").toDouble(0.2));

            const double speed=o.value("contactTransitionSpeed").toDouble(1.);
            if (!(speed>0.)) failCable(QStringLiteral("柔性线缆 %1 的摩擦过渡速度须大于零。").arg(id));
            data.contact=std::make_shared<NativeCableContactSet>();
            data.contact->params={cRad,cKn,cGn,depth,cMu,speed,spacing};
            collectCableContactTargets(*data.contact,surfaces,elastic,system,input,o);
            material=data.contact->params;
            rigidTargets=data.contact->targets.size();
            if (!elastic.empty()) {
                if (cableStartsInEquilibrium(o)) failCable(QStringLiteral("线缆 %1 的自重平衡请先关闭接触，或改用安装位置起算。").arg(id));
                if (!rigidTargets) data.contact.reset();
            }
        }
        try {
            if (cableStartsInEquilibrium(o)) {
                auto start=motion::fea::installCableAtEquilibrium(system,data,nullptr,motion::fea::DefaultCableEquilibriumIterations,stopRequested);
                if (!start.line) {
                    const auto& eq=start.equilibrium;
                    using Status=motion::fea::CableEquilibriumStatus;
                    switch (eq.status) {
                    case Status::Unrestrained: failCable("自重平衡至少需要一处固夹。");
                    case Status::Unsupported: failCable("自重平衡仅支持关闭接触的共旋梁。");
                    case Status::Cancelled: throw NativeStaticCancelled{};
                    case Status::NotConverged:
                        failCable(QStringLiteral("自重平衡未收敛，迭代 %1 次。请检查夹持、原长或路径。").arg(eq.iterations));
                    default: failCable("自重平衡输入无效，请检查重力、材料和夹具。");
                    }
                }
                rt.line=std::move(start.line);
                rt.installedLengthMm=start.installedLengthMm;
                rt.equilibriumStart=std::make_shared<motion::fea::CableLineState>(std::move(start.equilibrium.state));
            } else {
                rt.line=motion::fea::MotionCableLine::Install(system,data);
            }
            if (!elastic.empty()) {
                rt.flexibleContact=std::make_shared<motion::fea::CableFlexibleContact>();
                rt.flexibleContact->attach(system,std::to_string(id),*rt.line,data.nodesMm,material,elastic,rigidTargets);
            }
            motion::fea::registerCableOutput(system,rt.line,std::to_string(id));
        } catch (const std::exception& error) {
            failCable(QStringLiteral("柔性线缆 %1，%2").arg(id).arg(QString::fromUtf8(error.what())));
        }
        const auto rots=motion::fea::cableSectionFrames(pts,nullptr,data.frame);
        NativeCablePolylineSample initSample;
        buildCableSurfaceMesh(pts, props.visualRadiusMm, {}, initSample, true, &props, &rots);
        rt.referenceNodes = std::move(initSample.referenceNodes);
        rt.surfaceTriangles = std::move(initSample.surfaceTriangles);
        system.cables.flexibleCables.push_back(std::move(rt));
    }
    try {
        Harness::install(system,system.cables.flexibleCables,harnessLines,[&](int id,const QString& key) {
            return resolveCableBody(system,id,bodyOverrides,key);
        });
    } catch (const std::exception& error) {
        failCable(QString::fromUtf8(error.what()));
    }

    for (const auto& val : input.document.collection("pulleyCables")) {
        const QJsonObject o = val.toObject();
        if (!o.value("enabled").toBool(true))
            continue;

        const int id = o.value("id").toInt(-1);
        const int bI = o.value("bodyIId").toInt(-1);
        const int bJ = o.value("bodyJId").toInt(-1);
        auto bodyI = resolveCableBody(system, bI, bodyOverrides, QStringLiteral("pc_%1_I").arg(id));
        auto bodyJ = resolveCableBody(system, bJ, bodyOverrides, QStringLiteral("pc_%1_J").arg(id));
        if (!bodyI || !bodyJ)
            failCable(QStringLiteral("滑轮拉索 %1 的首尾锚点安装体不存在。").arg(id));

        const motion::MotionVector<> worldI = jsonVec(o.value("localI"));
        const motion::MotionVector<> worldJ = jsonVec(o.value("localJ"));

        std::vector<PulleyWheelRef> wheels;
        std::vector<std::shared_ptr<motion::MotionBody>> uniqueBodyList;
        std::set<const motion::MotionBody*> seenBodies;
        auto trackBody = [&](const std::shared_ptr<motion::MotionBody>& b) {
            if (b && !b->GetBodyFixed() && seenBodies.insert(b.get()).second)
                uniqueBodyList.push_back(b);
        };
        trackBody(bodyI);
        trackBody(bodyJ);

        const auto pulleyArr = o.value("pulleys").toArray();
        for (int pi = 0; pi < pulleyArr.size(); ++pi) {
            const auto po = pulleyArr.at(pi).toObject();
            const int pb = po.value("bodyId").toInt(-1);
            auto pBody = resolveCableBody(system, pb, bodyOverrides, QStringLiteral("pc_%1_P_%2").arg(id).arg(pi));
            if (!pBody)
                failCable(QStringLiteral("滑轮拉索 %1 的第 %2 个滑轮挂载体不存在。").arg(id).arg(pi + 1));
            trackBody(pBody);
            PulleyWheelRef ref;
            ref.body = pBody;
            ref.localCenter = pBody->TransformPointParentToLocal(jsonVec(po.value("center")));
            ref.localAxis = normalizedOr(pBody->TransformDirectionParentToLocal(
                                             normalizedOr(jsonVec(po.value("axis")), motion::MotionVector<>(0, 0, 1))),
                                         motion::MotionVector<>(0, 0, 1));
            ref.radiusMm = std::max(0.0, po.value("radius").toDouble(10.0));
            ref.wrapSide = po.value("wrapSide").toInt(1) >= 0 ? 1 : -1;
            ref.keepWrap = po.value("keepWrap").toBool(false);
            ref.frictionCoeff = std::max(0.0, po.value("frictionCoeff").toDouble(0.0));
            ref.slipTransitionMmS=po.value("slipTransitionMmS").toDouble(0.);
            if (ref.slipTransitionMmS<0. || !std::isfinite(ref.slipTransitionMmS))
                failCable(QStringLiteral("请检查滑轮的摩擦过渡速度。"));
            wheels.push_back(std::move(ref));
        }

        if (uniqueBodyList.empty())
            failCable(QStringLiteral("滑轮拉索 %1 没有挂载任何可动运动体，至少一端或滑轮需位于活动刚体上。").arg(id));

        std::vector<std::shared_ptr<motion::MotionLoadable>> loadables;
        loadables.reserve(uniqueBodyList.size());
        for (const auto& b : uniqueBodyList)
            loadables.push_back(b);

        auto load = std::make_shared<NativePulleyCableLoad>(loadables, uniqueBodyList);
        load->anchorI = {load->registerBodySlot(bodyI), bodyI, bodyI->TransformPointParentToLocal(worldI)};
        load->anchorJ = {load->registerBodySlot(bodyJ), bodyJ, bodyJ->TransformPointParentToLocal(worldJ)};
        for (auto& w : wheels)
            w.slot = load->registerBodySlot(w.body);
        load->pulleys = std::move(wheels);
        load->cableId = id;
        load->capstanFriction = (o.value("tensionMode").toString("EqualTension") == QLatin1String("CapstanFriction"));
        load->stiffnessMNmm = std::max(1e-3, o.value("stiffness").toDouble(500.0)) * 1000.0;
        load->dampingMNsMm = std::max(0.0, o.value("damping").toDouble(1.0)) * 1000.0;
        load->engagementWidthMm = std::max(0.0, o.value("engagementWidth").toDouble(0.1));

        std::vector<motion::MotionVector<>> initPoly;
        double initTotalLen = 0.0;
        const auto initial=initialPulleyPath(o,&initPoly);
        if (!initial.error.isEmpty())
            failCable(QStringLiteral("滑轮拉索 %1，%2").arg(id).arg(initial.error));
        initTotalLen=initial.totalLengthMm;
        load->lastWrapRad=initial.wrapAngleRad;
        load->lastLifted=initial.lifted;

        if (o.value("preloadMode").toString("PreloadForce") == QLatin1String("FreeLength")) {
            load->freeLengthMm = std::max(1e-3, o.value("freeLength").toDouble(initTotalLen));
        } else {
            const double preloadN = std::max(0.0, o.value("preloadForce").toDouble(0.0));
            const double slackMm = std::max(0.0, o.value("initialSlack").toDouble(0.0));
            const double kNmm = std::max(1e-6, o.value("stiffness").toDouble(500.0));
            load->freeLengthMm = initTotalLen + slackMm - preloadN / kNmm;
            if (load->freeLengthMm <= 1e-3)
                failCable(QStringLiteral("滑轮拉索 %1 初始预张力 %2 N 过大，导致无应力自由长非正。").arg(id).arg(preloadN));
        }

        if (o.value("axialLaw").toString()=="CurrentSpan") {
            // 直段串联，初始包角部分只参与几何绳长。滑移及卷筒只移动伸长原点，
            // 保留同一储能函数，保证绳端功率、卷筒功率和耗散收支一致。
            for (const auto& span:initial.spans) load->installedSpanMm+=span.length;
            load->relaxedSpanMm=load->installedSpanMm+load->freeLengthMm-initTotalLen;
            if (!(load->installedSpanMm>1.e-6 && load->relaxedSpanMm>1.e-6))
                failCable(QStringLiteral("滑轮拉索 %1 的无应力直段长度非正，请减小初张力或增大自由长度。").arg(id));
        }
        const auto curveIssue=o.value("winchPayoutEnabled").toBool(true)
            ? load->winch.configure(o) : QString{};
        if (!curveIssue.isEmpty())
            failCable(QStringLiteral("滑轮拉索 %1，%2").arg(id).arg(curveIssue));
        const auto endIssue=o.value("endWinchPayoutEnabled").toBool(true)
            ? load->endWinch.configure(o,true) : QString{};
        if (!endIssue.isEmpty())
            failCable(QStringLiteral("滑轮拉索 %1 末端，%2").arg(id).arg(endIssue));
        if (load->freeLengthMm+load->winch.minimumPayout()+load->endWinch.minimumPayout()<=1.e-3)
            failCable(QStringLiteral("滑轮拉索 %1 的最大收绳量达到初始自由长度 %2 mm。请减少收绳量。")
                        .arg(id).arg(load->freeLengthMm,0,'g',10));

        auto container = std::make_shared<motion::MotionLoadContainer>();
        container->Add(load);
        system.Add(container);

        NativePulleyCableRuntime rt;
        rt.id = id;
        rt.name = o.value("name").toString(QStringLiteral("滑轮拉索_%1").arg(id));
        rt.radiusMm = 0.5 * o.value("visualDiameter").toDouble(4.0);
        // 绳芯和股间空隙不能计入承载面积。外观直径只参与绘图。
        rt.areaMm2 = o.value("stressArea").toDouble();

        NativeCablePolylineSample initTube;
        buildCablePreviewTubeMesh(initPoly, rt.radiusMm, std::vector<double>(initPoly.size(), 0.0), initTube, true);
        rt.referenceNodes = std::move(initTube.referenceNodes);
        rt.surfaceTriangles = std::move(initTube.surfaceTriangles);
        rt.load = load;
        system.cables.pulleyCables.push_back(std::move(rt));
    }

    system.hasNativeFlexibleCables = hasFlexCable;
}

static NativeCableSectionProps computeSectionForSurface(const motion::fea::CableSection& section)
{
    NativeCableSectionProps props;
    static_cast<motion::fea::CableSection&>(props)=section;
    if (section.kind==motion::fea::CableSectionKind::Rectangular) props.sectionMode=QStringLiteral("Rectangular");
    if (section.kind==motion::fea::CableSectionKind::DirectRigidity) props.sectionMode=QStringLiteral("DirectRigidity");
    return props;
}

void sampleNativeCables(NativeMotionSystem& system, double time)
{
    for (auto& rt : system.cables.flexibleCables) {
        if (!rt.history.empty() && rt.history.back().timeS >= time)
            continue;
        NativeFlexibleCableFrameRecord rec;
        motion::fea::CableLineState state;
        try {
            static_cast<motion::fea::CableLineOutput&>(rec)=rt.line->Sample(time,&state);
            if (rt.flexibleContact) rt.flexibleContact->accumulate(rec.contact);
            if (rt.harness) rec.harness=rt.harness->sample();
        } catch (const std::exception& error) {
            failCable(QStringLiteral("柔性线缆 %1，%2").arg(rt.id).arg(QString::fromUtf8(error.what())));
        }
        const auto props=computeSectionForSurface(rt.line->Section());
        NativeCablePolylineSample tube;
        buildCableSurfaceMesh(state.positionsMm,props.visualRadiusMm,state.nodeStressMPa,tube,false,&props,&state.rotations);
        rec.vertexPositions=std::move(tube.vertexPositions);
        if (rec.hasStress) rec.vertexStressMPa=std::move(tube.vertexStressMPa);
        rt.history.push_back(std::move(rec));
    }

    for (auto& rt : system.cables.pulleyCables) {
        if (!rt.history.empty() && rt.history.back().timeS >= time)
            continue;
        if (!rt.load)
            continue;
        rt.load->evaluateState(nullptr, nullptr, true, rt.areaMm2,time);

        NativePulleyCableFrameRecord rec;
        rec.timeS = time;
        rec.maxTensionN = rt.load->lastMaxTensionN;
        rec.minTensionN = rt.load->lastMinTensionN;
        rec.totalLengthMm = rt.load->lastTotalLengthMm;
        rec.extensionMm = rt.load->lastExtensionMm;
        rec.mountPointsMm = rt.load->lastMountPointsMm;
        rec.anchorForceIN = rt.load->lastAnchorForceIN;
        rec.anchorForceJN = rt.load->lastAnchorForceJN;
        rec.pulleyReactionsN = rt.load->lastPulleyReactionsN;

        NativeCablePolylineSample tube;
        rec.spanTensionN = rt.load->lastSpanTensionN;
        rec.slipMmS = rt.load->lastSlipMmS;
        rec.wrapRad = rt.load->lastWrapRad;
        rec.lifted = rt.load->lastLifted;
        rec.pulleyMomentsNmm = rt.load->lastPulleyMomentsNmm;
        rec.entryRad = rt.load->lastEntryRad;
        rec.exitRad = rt.load->lastExitRad;
        rec.lengthRateMmS=rt.load->lastLengthRateMmS;
        rec.elasticEnergyJ=rt.load->lastElasticEnergyJ;
        rec.dampingLossW=rt.load->lastDampingLossW;
        rec.payoutMm=rt.load->lastPayout.payoutMm;
        rec.payoutRateMmS=rt.load->lastPayout.speedMmS;
        rec.winchPowerW=rt.load->lastWinchPowerW;
        buildCablePreviewTubeMesh(rt.load->lastCenterlinePoints, rt.radiusMm,
                                  rt.load->lastPointStressMPa, tube, false);
        rec.vertexPositions = std::move(tube.vertexPositions);
        if (rt.areaMm2>0.)
            rec.vertexStressMPa = std::move(tube.vertexStressMPa);
        rt.history.push_back(std::move(rec));
    }
}

std::vector<std::size_t> captureNativeCableFrameCounts(const NativeMotionSystem& system)
{
    std::vector<std::size_t> counts;
    counts.reserve(system.cables.flexibleCables.size() + system.cables.pulleyCables.size());
    for (const auto& rt : system.cables.flexibleCables)
        counts.push_back(rt.history.size());
    for (const auto& rt : system.cables.pulleyCables)
        counts.push_back(rt.history.size());
    return counts;
}

void restoreNativeCableFrameCounts(NativeMotionSystem& system, const std::vector<std::size_t>& counts)
{
    std::size_t idx = 0;
    for (auto& rt : system.cables.flexibleCables) {
        if (idx >= counts.size()) return;
        if (rt.history.size() > counts[idx])
            rt.history.resize(counts[idx]);
        ++idx;
    }
    for (auto& rt : system.cables.pulleyCables) {
        if (idx >= counts.size()) return;
        if (rt.history.size() > counts[idx]) {
            rt.history.resize(counts[idx]);
            if (rt.load) {
                rt.load->lastWrapRad=rt.history.empty()?std::vector<double>{}:rt.history.back().wrapRad;
                rt.load->lastLifted=rt.history.empty()?std::vector<bool>{}:rt.history.back().lifted;
            }
        }
        ++idx;
    }
}

void appendNativeCableResults(const NativeMotionSystem& system, RigidResult& result)
{
    const std::size_t nFrames = result.frames.size();
    if (nFrames == 0)
        return;

    auto matchFrameIndex = [&](const auto& history, double t) -> std::size_t {
        auto it = std::lower_bound(history.begin(), history.end(), t,
            [](const auto& lhs, double time) { return lhs.timeS < time; });
        if (it!=history.begin() && (it==history.end() || t-(it-1)->timeS<it->timeS-t)) --it;
        if (it==history.end() || !std::isfinite(it->timeS) || std::abs(it->timeS-t)>1.e-9*std::max(1.,std::abs(t)))
            failCable(QStringLiteral("线缆载荷与运动结果在 %1 s 未同步，请核对求解步长。").arg(t,0,'g',12));
        return static_cast<std::size_t>(std::distance(history.begin(), it));
    };
    // 载荷和对应的力矩基准点一同归档。输出只读通道，避免打开旧结果时借用当前几何。
    auto appendMounts=[](std::vector<ResultChannel>& channels,const auto& points) {
        if (channels.size()!=points.size())
            failCable(QStringLiteral("线缆安装点与夹具或轮心的数量不一致。"));
        for (std::size_t i=0;i<channels.size();++i)
            channels[i].values.insert(channels[i].values.end(),points[i].begin(),points[i].end());
    };

    for (const auto& rt : system.cables.flexibleCables) {
        if (rt.history.empty()) continue;
        ResultChannel chMaxT{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("MaxTension"), QStringLiteral("N"), 1, {}};
        ResultChannel chMinT{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("MinTension"), QStringLiteral("N"), 1, {}};
        ResultChannel chMaxM{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("MaxBendingMoment"), QStringLiteral("N·mm"), 1, {}};
        ResultChannel chMaxS{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("MaxEquivalentStress"), QStringLiteral("MPa"), 1, {}};
        ResultChannel chEndTI{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("EndTensionI"), QStringLiteral("N"), 1, {}};
        ResultChannel chEndTJ{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("EndTensionJ"), QStringLiteral("N"), 1, {}};
        ResultChannel chForceI{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampForceI"), QStringLiteral("N"), 3, {}};
        ResultChannel chTorqueI{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampTorqueI"), QStringLiteral("N·mm"), 3, {}};
        ResultChannel chForceJ{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampForceJ"), QStringLiteral("N"), 3, {}};
        ResultChannel chTorqueJ{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampTorqueJ"), QStringLiteral("N·mm"), 3, {}};

        auto scalar=[&](const QString& key,const QString& unit) {
            return ResultChannel{QStringLiteral("flexibleCables"),rt.id,key,unit,1,{}};
        };
        ResultChannel reaction{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("CableContactForce"), QStringLiteral("N"), 3, {}};
        auto torsion = scalar("MaxTorsionalMoment", "N·mm");
        auto normal = scalar("CableContactNormal", "N");
        auto tangent = scalar("CableContactFriction", "N");
        auto depth = scalar("CableContactDepth", "mm");
        auto totalDepth = scalar("CableTotalDepth", "mm");
        auto contactLoss = scalar("CableContactLoss", "W");
        auto contactCount = scalar("CableContactCount", "1");
        auto length = scalar("CenterlineLength","mm");
        // 保留求解时的尺寸。分段按安装点的材料位置识别，改线或调参后仍可复核本次结果。
        const auto sizeChannel=[&](const QString& key,double mm) {
            auto d=scalar(key,QStringLiteral("mm"));
            d.values.assign(nFrames,mm);
            result.channels.push_back(std::move(d));
        };
        sizeChannel("ReferenceLength",rt.line->RestLengthMm());
        if (rt.equilibriumStart) sizeChannel("InstalledLength",rt.installedLengthMm);
        for (const auto& b:rt.line->Mounts()) if (b.waypoint>=0)
            sizeChannel(QString("MaterialStation_%1").arg(b.waypoint+1),b.materialStationMm);
        if (rt.line->Section().kind==motion::fea::CableSectionKind::DirectRigidity) {
            sizeChannel("VisualDiameter",2.*rt.line->Section().visualRadiusMm);
            if (rt.inspectionDiameterMm>0.)
                sizeChannel("InspectionDiameter",rt.inspectionDiameterMm);
        } else if (rt.line->Section().kind==motion::fea::CableSectionKind::Rectangular) {
            sizeChannel("SectionDiagonal",std::hypot(rt.line->Section().widthYMm,rt.line->Section().thicknessZMm));
        } else {
            sizeChannel("OuterDiameter",2.*rt.line->Section().outerRadiusMm);
        }
        auto curvature = scalar("PeakCurvature","1/mm");
        auto radius = scalar("MinBendRadius","mm");
        auto station = scalar("BendStation","mm");
        auto limit = scalar("MinBendLimit","mm");
        auto utilization = scalar("BendUtilization","%");
        ResultChannel point{QStringLiteral("flexibleCables"),rt.id,QStringLiteral("BendPoint"),QStringLiteral("mm"),3,{}};
        std::vector<ResultChannel> middle,mounts;
        std::vector<const Harness::Frame*> harnessFrames;
        if (rt.harness) harnessFrames.reserve(nFrames);
        for (const auto& binding : rt.line->Mounts()) {
            const auto label=binding.waypoint>=0?QStringLiteral("ClampPoint_%1").arg(binding.waypoint+1):
                (binding.nodeIndex==0?QStringLiteral("ClampPointI"):QStringLiteral("ClampPointJ"));
            mounts.push_back({QStringLiteral("flexibleCables"),rt.id,label,QStringLiteral("mm"),3,{}});
            if (binding.waypoint < 0) continue;
            const auto number = binding.waypoint + 1;
            middle.push_back({QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampForce_%1").arg(number), QStringLiteral("N"), 3, {}});
            middle.push_back({QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampTorque_%1").arg(number), QStringLiteral("N·mm"), 3, {}});
        }
        RigidFlexResult meshRes;
        CableField::Writer segments(rt.id,rt.history.front());
        CableField::MaterialWriter material(rt.id,rt.history.front(),rt.line->Section());
        meshRes.flexId = 10000 + rt.id;
        meshRes.bodyId = -10000 - rt.id;
        meshRes.referenceNodes = rt.referenceNodes;
        meshRes.surfaceTriangles = rt.surfaceTriangles;
        meshRes.reducedDynamics = false;

        for (std::size_t fi = 0; fi < nFrames; ++fi) {
            const auto& r = rt.history[matchFrameIndex(rt.history, result.frames[fi].seconds)];
            if (rt.harness) harnessFrames.push_back(r.harness.get());
            chMaxT.values.push_back(r.maxTensionN);
            chMinT.values.push_back(r.minTensionN);
            chMaxM.values.push_back(r.maxBendingMomentNmm);
            segments.append(r);
            material.append(r);
            if (!rt.line->IsAncf()) torsion.values.push_back(r.maxTorsionalMomentNmm);
            if (rt.line->Section().kind!=motion::fea::CableSectionKind::DirectRigidity)
                chMaxS.values.push_back(r.maxEquivalentStressMPa);
            chEndTI.values.push_back(r.endTensionIN);
            chEndTJ.values.push_back(r.endTensionJN);
            if (rt.line->HasContact() || rt.flexibleContact) {
                const auto& c = r.contact;
                reaction.values.insert(reaction.values.end(), c.resultantN.begin(), c.resultantN.end());
                normal.values.push_back(c.normalN);
                tangent.values.push_back(c.tangentialN);
                depth.values.push_back(c.depthMm);
                totalDepth.values.push_back(c.totalDepthMm);
                contactLoss.values.push_back(c.lossW);
                contactCount.values.push_back(c.count);
            }
            length.values.push_back(r.lengthMm);
            curvature.values.push_back(r.maxCurvaturePerMm);
            if (r.maxCurvaturePerMm>1.e-12)
                radius.values.push_back(1.0/r.maxCurvaturePerMm);
            station.values.push_back(r.criticalAbscissaMm);
            point.values.insert(point.values.end(),r.criticalPointMm.begin(),r.criticalPointMm.end());
            if (rt.bendLimitMm>0.0) {
                limit.values.push_back(rt.bendLimitMm);
                utilization.values.push_back(motion::fea::cableBendPercent(r.maxCurvaturePerMm,rt.bendLimitMm));
            }

            appendMounts(mounts,r.mountPointsMm);
            chForceI.values.insert(chForceI.values.end(), r.clampForceIN.begin(), r.clampForceIN.end());
            chTorqueI.values.insert(chTorqueI.values.end(), r.clampTorqueINmm.begin(), r.clampTorqueINmm.end());
            chForceJ.values.insert(chForceJ.values.end(), r.clampForceJN.begin(), r.clampForceJN.end());
            chTorqueJ.values.insert(chTorqueJ.values.end(), r.clampTorqueJNmm.begin(), r.clampTorqueJNmm.end());
            for (std::size_t i=0; i<r.waypointForcesN.size(); ++i) {
                const auto& f = r.waypointForcesN[i];
                const auto& m = r.waypointTorquesNmm[i];
                middle[i*2].values.insert(middle[i*2].values.end(), f.begin(), f.end());
                middle[i*2+1].values.insert(middle[i*2+1].values.end(), m.begin(), m.end());
            }
            meshRes.nodePositions.push_back(r.vertexPositions);
            if (!r.vertexStressMPa.empty()) meshRes.modalCoordinates.push_back(r.vertexStressMPa);
        }
        result.channels.push_back(std::move(chMaxT));
        result.channels.push_back(std::move(chMinT));
        if (rt.harness) rt.harness->append(rt.id,harnessFrames,result.channels);
        result.channels.push_back(std::move(chMaxM));
        if (!rt.line->IsAncf()) result.channels.push_back(std::move(torsion));
        if (!chMaxS.values.empty()) result.channels.push_back(std::move(chMaxS));
        result.channels.push_back(std::move(chEndTI));
        result.channels.push_back(std::move(chEndTJ));
        if (rt.line->HasContact() || rt.flexibleContact) {
            result.channels.push_back(std::move(reaction));
            result.channels.push_back(std::move(normal));
            result.channels.push_back(std::move(tangent));
            result.channels.push_back(std::move(depth));
            result.channels.push_back(std::move(totalDepth));
            result.channels.push_back(std::move(contactLoss));
            result.channels.push_back(std::move(contactCount));
        }
        result.channels.push_back(std::move(length));
        result.channels.push_back(std::move(curvature));
        // 完全拉直时没有有限半径。包含这类帧的工况可用曲率曲线和逐帧检查表。
        if (radius.values.size()==nFrames)
            result.channels.push_back(std::move(radius));
        result.channels.push_back(std::move(station));
        result.channels.push_back(std::move(point));
        if (rt.bendLimitMm>0.0) {
            result.channels.push_back(std::move(limit));
            result.channels.push_back(std::move(utilization));
        }

        result.channels.push_back(std::move(chForceI));
        result.channels.push_back(std::move(chTorqueI));
        result.channels.push_back(std::move(chForceJ));
        result.channels.push_back(std::move(chTorqueJ));
        for (auto& ch : mounts) result.channels.push_back(std::move(ch));
        for (auto& ch : middle)
            result.channels.push_back(std::move(ch));
        segments.commit(result);
        material.commit(result);
        if (!meshRes.surfaceTriangles.empty())
            result.flexBodies.push_back(std::move(meshRes));
    }

    for (const auto& rt : system.cables.pulleyCables) {
        if (rt.history.empty()) continue;
        ResultChannel chMaxT{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("MaxTension"), QStringLiteral("N"), 1, {}};
        ResultChannel chMinT{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("MinTension"), QStringLiteral("N"), 1, {}};
        ResultChannel chLen{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("TotalLength"), QStringLiteral("mm"), 1, {}};
        ResultChannel chExt{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("Extension"), QStringLiteral("mm"), 1, {}};
        ResultChannel chAncI{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("AnchorForceI"), QStringLiteral("N"), 3, {}};
        ResultChannel chAncJ{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("AnchorForceJ"), QStringLiteral("N"), 3, {}};

        ResultChannel nominal{"pulleyCables",rt.id,"MaxNominalStress","MPa",1,{}};
        const int nP = rt.load ? static_cast<int>(rt.load->pulleys.size()) : 0;
        std::vector<ResultChannel> mounts;
        for (int i=0;i<nP+2;++i) {
            const auto label=i>=2?QStringLiteral("PulleyCenter_%1").arg(i-1):
                (i==0?QStringLiteral("AnchorPointI"):QStringLiteral("AnchorPointJ"));
            mounts.push_back({QStringLiteral("pulleyCables"),rt.id,label,QStringLiteral("mm"),3,{}});
        }
        std::vector<ResultChannel> chPulleys;
        chPulleys.reserve(8 * nP + 9);
        for (int pi = 0; pi < nP; ++pi)
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("PulleyReaction_%1").arg(pi + 1), QStringLiteral("N"), 3, {}});
        for (int s = 0; s <= nP; ++s)
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("SpanTension_%1").arg(s + 1), QStringLiteral("N"), 1, {}});
        for (int pi = 0; pi < nP; ++pi) {
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("WrapAngle_%1").arg(pi + 1), QStringLiteral("°"), 1, {}});
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("PulleySlip_%1").arg(pi + 1), QStringLiteral("mm/s"), 1, {}});
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("PulleyLoss_%1").arg(pi + 1), QStringLiteral("W"), 1, {}});
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("PulleyMoment_%1").arg(pi + 1), QStringLiteral("N·mm"), 3, {}});
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("PulleyEntry_%1").arg(pi + 1), QStringLiteral("°"), 1, {}});
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("PulleyExit_%1").arg(pi + 1), QStringLiteral("°"), 1, {}});
        }
        chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,QStringLiteral("CableLengthRate"),QStringLiteral("mm/s"),1,{}});
        chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,QStringLiteral("CableElasticEnergy"),QStringLiteral("J"),1,{}});
        chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,QStringLiteral("CableDampingLoss"),QStringLiteral("W"),1,{}});
        chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,QStringLiteral("CableFreeLength"),QStringLiteral("mm"),1,{}});
        chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,QStringLiteral("CableExtensionRate"),QStringLiteral("mm/s"),1,{}});
        const bool byEnd=!rt.load->endWinch.empty();
        const bool paysOut=!rt.load->winch.empty() || byEnd;
        if (paysOut) {
            chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,QStringLiteral("CablePayout"),QStringLiteral("mm"),1,{}});
            chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,QStringLiteral("CablePayoutRate"),QStringLiteral("mm/s"),1,{}});
            chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,QStringLiteral("WinchPower"),QStringLiteral("W"),1,{}});
            if (byEnd) for (const auto& side:{QStringLiteral("I"),QStringLiteral("J")}) {
                chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,"CablePayout"+side,QStringLiteral("mm"),1,{}});
                chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,"CablePayoutRate"+side,QStringLiteral("mm/s"),1,{}});
                chPulleys.push_back({QStringLiteral("pulleyCables"),rt.id,"WinchPower"+side,QStringLiteral("W"),1,{}});
            }
        }

        RigidFlexResult meshRes;
        meshRes.flexId = 20000 + rt.id;
        meshRes.bodyId = -20000 - rt.id;
        meshRes.referenceNodes = rt.referenceNodes;
        meshRes.surfaceTriangles = rt.surfaceTriangles;
        meshRes.reducedDynamics = false;

        for (std::size_t fi = 0; fi < nFrames; ++fi) {
            const auto& r = rt.history[matchFrameIndex(rt.history, result.frames[fi].seconds)];
            chMaxT.values.push_back(r.maxTensionN);
            chMinT.values.push_back(r.minTensionN);
            if (rt.areaMm2>0.) nominal.values.push_back(r.maxTensionN/rt.areaMm2);
            chLen.values.push_back(r.totalLengthMm);
            chExt.values.push_back(r.extensionMm);
            appendMounts(mounts,r.mountPointsMm);
            chAncI.values.insert(chAncI.values.end(), r.anchorForceIN.begin(), r.anchorForceIN.end());
            chAncJ.values.insert(chAncJ.values.end(), r.anchorForceJN.begin(), r.anchorForceJN.end());
            for (int pi = 0; pi < nP; ++pi) {
                const auto f = (pi < static_cast<int>(r.pulleyReactionsN.size()))
                    ? r.pulleyReactionsN[pi]
                    : std::array<double, 3>{0.0, 0.0, 0.0};
                chPulleys[pi].values.insert(chPulleys[pi].values.end(), f.begin(), f.end());
            }
            int dst = nP;
            for (double tension : r.spanTensionN)
                chPulleys[dst++].values.push_back(tension);
            for (int pi = 0; pi < nP; ++pi) {
                chPulleys[dst++].values.push_back(r.wrapRad[pi] * (180.0 / kPi));
                chPulleys[dst++].values.push_back(r.slipMmS[pi]);
                const double differenceN = r.spanTensionN[pi + 1] - r.spanTensionN[pi];
                chPulleys[dst++].values.push_back(differenceN * r.slipMmS[pi] * 0.001);
                auto& values = chPulleys[dst++].values;
                const auto& m = r.pulleyMomentsNmm[pi];
                values.insert(values.end(),m.begin(),m.end());
                chPulleys[dst++].values.push_back(r.entryRad[pi]*(180.0/kPi));
                chPulleys[dst++].values.push_back(r.exitRad[pi]*(180.0/kPi));
            }
            chPulleys[dst++].values.push_back(r.lengthRateMmS);
            chPulleys[dst++].values.push_back(r.elasticEnergyJ);
            chPulleys[dst++].values.push_back(r.dampingLossW);
            chPulleys[dst++].values.push_back(rt.load->freeLengthMm+r.payoutMm);
            chPulleys[dst++].values.push_back(r.lengthRateMmS-r.payoutRateMmS);
            if (paysOut) {
                chPulleys[dst++].values.push_back(r.payoutMm);
                chPulleys[dst++].values.push_back(r.payoutRateMmS);
                chPulleys[dst++].values.push_back(r.winchPowerW);
                if (byEnd) for (bool end:{false,true}) {
                    const auto pay=(end?rt.load->endWinch:rt.load->winch).at(r.timeS);
                    const double tension=end?r.spanTensionN.back():r.spanTensionN.front();
                    chPulleys[dst++].values.push_back(pay.payoutMm);
                    chPulleys[dst++].values.push_back(pay.speedMmS);
                    chPulleys[dst++].values.push_back(-.001*tension*pay.speedMmS);
                }
            }
            if (!r.vertexPositions.empty())
                meshRes.nodePositions.push_back(r.vertexPositions);
            if (!r.vertexStressMPa.empty())
                meshRes.modalCoordinates.push_back(r.vertexStressMPa);
        }
        result.channels.push_back(std::move(chMaxT));
        result.channels.push_back(std::move(chMinT));
        if (!nominal.values.empty()) result.channels.push_back(std::move(nominal));
        result.channels.push_back(std::move(chLen));
        result.channels.push_back(std::move(chExt));
        result.channels.push_back(std::move(chAncI));
        result.channels.push_back(std::move(chAncJ));
        for (auto& ch : mounts) result.channels.push_back(std::move(ch));
        for (auto& cp : chPulleys)
            result.channels.push_back(std::move(cp));
        if (!meshRes.surfaceTriangles.empty() && meshRes.nodePositions.size() == nFrames)
            result.flexBodies.push_back(std::move(meshRes));
    }

    if (system.sourceInput && nFrames>0) {
        // 与力元共用已接受帧的作用点，包括标记引用、装配变换和柔性接口偏移。
        const auto samplePoint=[](const ResultChannel& c,std::size_t i) {
            return motion::MotionVector<>(c.values[i*3],c.values[i*3+1],c.values[i*3+2]);
        };
        for (const auto& val : system.sourceInput->document.collection(QStringLiteral("tensionCables"))) {
            const auto tc = val.toObject();
            if (!tc.value(QStringLiteral("enabled")).toBool(true))
                continue;
            const int id = tc.value(QStringLiteral("id")).toInt(-1);
            if (id < 0)
                continue;

            const ResultChannel *chMag=nullptr,*chI=nullptr,*chJ=nullptr;
            for (const auto& ch : result.channels) {
                if (ch.sourceType!="tensionCables" || ch.sourceId!=id) continue;
                if (ch.variable=="Magnitude") chMag=&ch;
                if (ch.components!=3 || ch.values.size()!=nFrames*3) continue;
                if (ch.variable=="PointI") chI=&ch;
                if (ch.variable=="PointJ") chJ=&ch;
            }
            if (!chI || !chJ) continue;
            const auto pI0=samplePoint(*chI,0),pJ0=samplePoint(*chJ,0);
            if ((pJ0-pI0).Length()<=1.e-8) continue;
            const double radiusMm = 0.5 * tc.value(QStringLiteral("visualDiameter")).toDouble(2.6);
            const double areaMm2 = tc.value("stressArea").toDouble();
            const bool haveStress = areaMm2>0. && chMag && chMag->values.size()==nFrames;
            ResultChannel nominal{"tensionCables",id,"MaxNominalStress","MPa",1,{}};

            NativeCablePolylineSample initTube;
            buildCablePreviewTubeMesh({pI0, pJ0}, radiusMm, {0.0, 0.0}, initTube, true);
            if (initTube.surfaceTriangles.empty())
                continue;

            RigidFlexResult meshRes;
            meshRes.flexId = 30000 + id;
            meshRes.bodyId = -30000 - id;
            meshRes.referenceNodes = std::move(initTube.referenceNodes);
            meshRes.surfaceTriangles = std::move(initTube.surfaceTriangles);
            meshRes.reducedDynamics = false;
            meshRes.nodePositions.reserve(nFrames);
            meshRes.modalCoordinates.reserve(nFrames);

            for (std::size_t fi = 0; fi < nFrames; ++fi) {
                const motion::MotionVector<> pI = samplePoint(*chI,fi);
                const motion::MotionVector<> pJ = samplePoint(*chJ,fi);
                const double forceN = (chMag && fi < chMag->values.size()) ? std::max(0.0, chMag->values[fi]) : 0.0;
                const double stressMPa = haveStress ? forceN / areaMm2 : 0.;
                NativeCablePolylineSample frameTube;
                buildCablePreviewTubeMesh({pI, pJ}, radiusMm, {stressMPa, stressMPa}, frameTube, false);
                meshRes.nodePositions.push_back(std::move(frameTube.vertexPositions));
                if (haveStress) {
                    meshRes.modalCoordinates.push_back(std::move(frameTube.vertexStressMPa));
                    nominal.values.push_back(stressMPa);
                }
            }
            if (haveStress) result.channels.push_back(std::move(nominal));
            if (meshRes.nodePositions.size() == nFrames)
                result.flexBodies.push_back(std::move(meshRes));
        }
    }
}

} // namespace MotionOcc
