#pragma once
#pragma execution_character_set("utf-8")

#include <algorithm>
#include <cmath>
#include <QJsonArray>
#include <QMap>
#include <QJsonObject>

namespace MotionOcc {

inline bool cableStartsInEquilibrium(const QJsonObject& row)
{
    return row.value("dynamicStart")==QLatin1String("Equilibrium");
}

inline QString cableDynamicStartIssue(const QJsonObject& row)
{
    if (!row.contains("dynamicStart") || row.value("dynamicStart")==QLatin1String("Installed")) return {};
    if (!cableStartsInEquilibrium(row)) return QStringLiteral("动力学初态无效，请选择安装姿态或自重平衡。");
    if (row.value("formulation").toString("CorotationalBeam")!="CorotationalBeam")
        return QStringLiteral("自重平衡仅支持共旋梁。请选择共旋梁或改为安装姿态。");
    if (row.contains("contactEnabled") && !row.value("contactEnabled").isBool())
        return QStringLiteral("请检查接触开关。");
    if (row.value("contactEnabled").toBool())
        return QStringLiteral("自重平衡不含接触。请关闭线缆接触或改为安装姿态。");
    if (row.value("endConditionI").toString("Clamped")=="Clamped" ||
        row.value("endConditionJ").toString("Clamped")=="Clamped") return {};
    if (row.value("routeMode")=="Waypoints") {
        for (const auto& p:row.value("waypoints").toArray())
            if (p.toObject().value("clampMode")=="Clamped") return {};
    }
    return QStringLiteral("自重平衡需要至少一处固夹。请固定端点或中间夹具，或改为安装姿态。");
}

inline QString cableDynamicStartHint()
{
    return QStringLiteral("安装姿态从布线路径直接起算，保留释放过程。自重平衡先按工况重力让本线缆承重，再开始运动。"
                          "\n仅适用于关闭接触、至少一处固夹且夹持体初始静止的共旋梁。自然形状和原长保持不变。整机预载请在工况中设置。");
}

// 旧工程按实际输入判定。只有零预张力、倍率 1 这组重叠值需要记住用户选择。
inline bool flexibleCableByForce(const QJsonObject& row)
{
    if (row.value("stretchMode")=="Length" || row.value("restLengthScale").toDouble(1.)!=1.) return false;
    if (row.value("preloadForce").toDouble()!=0.) return true;
    return row.value("stretchMode").toString()!=QLatin1String("Scale");
}

inline QString flexibleCableDefinition(const QJsonObject& row)
{
    if (row.value("stretchMode")=="Length") return QStringLiteral("Length");
    return flexibleCableByForce(row) ? QStringLiteral("Force") : QStringLiteral("Scale");
}

struct FlexibleCableLengths {
    double baseMm=0.;     // 原长比的分母。随自然形状沿用原有的离散方法。
    double restMm=0.;     // 全部单元的轴向参考长度之和。
    double ratio=0.;
    QMap<int,double> materialStationMm; // 路径点下标 → 距首端的无应力原长
};

QString flexibleCableLengths(const QJsonObject& row,FlexibleCableLengths& lengths);
QString switchFlexibleCableDefinition(QJsonObject& row,const QString& mode);
inline QString switchFlexibleCableStretch(QJsonObject& row,bool byForce) {
    return switchFlexibleCableDefinition(row,byForce ? QStringLiteral("Force") : QStringLiteral("Scale"));
}

// 原长坐标从首端量起，和三维安装点分开保存。自动夹位也在装配后锁定，不是滑动导向。
inline bool hasCableMaterialStations(const QJsonObject& row) {
    for (const auto& v:row.value("waypoints").toArray())
        if (v.toObject().contains("materialStation")) return true;
    return false;
}

inline QString stationDefinitionIssue(const QJsonObject& row) {
    if (!hasCableMaterialStations(row)) return {};
    if (row.value("routeMode")!="Waypoints")
        return QStringLiteral("已指定中夹的材料位置，请先切回按比例分配再更改路径形式。");
    if (row.value("formulation").toString("CorotationalBeam")!="CorotationalBeam")
        return QStringLiteral("指定中夹的材料位置需使用共旋梁。");
    if (row.value("stretchMode")!="Length")
        return QStringLiteral("已指定中夹的材料位置，请按原长定义，或将中夹切回按比例分配。");
    const auto total=row.value("referenceLength").toDouble();
    const auto items=row.value("waypoints").toArray();
    double previous=0.;
    for (int i=0;i<items.size();++i) {
        const auto p=items.at(i).toObject();
        if (!p.contains("materialStation")) continue;
        const auto mode=p.value("clampMode").toString();
        if (mode!="Clamped" && mode!="Pinned")
            return QStringLiteral("路径点 %1 没有中夹，不能指定材料位置。").arg(i+1);
        const double s=p.value("materialStation").toDouble();
        if (!std::isfinite(s) || !(s>previous && s<total))
            return QStringLiteral("路径点 %1 距首端的原长须大于 %2 mm、小于 %3 mm。")
                .arg(i+1).arg(previous,0,'g',10).arg(total,0,'g',10);
        previous=s;
    }
    return {};
}

inline QString cableMaterialHint(const QJsonObject& row) {
    if (row.value("formulation")=="ANCFCable")
        return QStringLiteral("索单元按路径比例分配原长。要指定中夹距首端的原长，请先改用共旋梁。");
    return QStringLiteral("指定位置时保留当前总原长，并改为按原长输入。移动夹具不改变该材料点。"
                          "其余中夹在已知位置之间按安装节点弦长分配。两种方式在求解中都不滑移。");
}

inline QString setCableStationMode(QJsonObject& row,int index,bool fixed) {
    auto list=row.value("waypoints").toArray();
    if (index<0 || index>=list.size()) return QStringLiteral("请选择一个中夹。");
    auto p=list.at(index).toObject();
    if (fixed==p.contains("materialStation")) return {};
    auto next=row;
    if (fixed) {
        if (row.value("formulation")=="ANCFCable") return cableMaterialHint(row);
        if (row.value("stretchMode")!="Length") {
            const auto error=switchFlexibleCableDefinition(next,QStringLiteral("Length"));
            if (!error.isEmpty()) return error;
        }
        FlexibleCableLengths layout;
        const auto error=flexibleCableLengths(next,layout);
        if (!error.isEmpty()) return error;
        if (!layout.materialStationMm.contains(index)) return QStringLiteral("请为当前路径点选择铰接或固接。");
        p.insert("materialStation",layout.materialStationMm.value(index));
    } else p.remove("materialStation");
    list.replace(index,p);
    next["waypoints"]=list;
    if (fixed) {
        FlexibleCableLengths after;
        const auto error=flexibleCableLengths(next,after);
        if (!error.isEmpty()) return error;
    }
    row=next;
    return {};
}

inline QString cableLengthBaseTip(const QJsonObject& row) {
    return row.value("stressFreeState")=="Straight"
        ? QStringLiteral("按布线路径长度换算原长比。安装长度按单元的中心线积分，两者可能不同。")
        : QStringLiteral("按安装节点之间的直线段总长换算原长比。安装长度按单元的中心线积分，两者可能不同。");
}

// 提取当前安装姿态的首端截面 Y 轴。仅在用户选择定向截面或明确指定方向时保存。
QJsonObject initialCableSectionY(const QJsonObject& definition);

inline bool automaticCableSection(const QJsonObject& row)
{
    const auto mode=row.value("sectionMode").toString();
    return (mode=="Rectangular" || mode=="DirectRigidity") &&
           row.value("formulation").toString()!="ANCFCable" && !row.contains("sectionYDirection");
}

// 旧工程允许未指定节点接触球尺寸。保留既有求解方式，改外观前由用户明确固定。
inline bool followsCableDisplay(const QJsonObject& row) {
    return row.value("contactEnabled").toBool() && !row.contains("contactRadius");
}
inline bool editsCableDisplay(const QString& key) {
    return key=="sectionMode" || key=="outerDiameter" || key=="visualDiameter" || key=="widthY" || key=="thicknessZ";
}
inline QString cableContactHint() {
    return QStringLiteral("接触半径随截面变化。改尺寸前请先在接触中固定半径。");
}

inline QString cableOrientationHint()
{
    return QStringLiteral("截面方向随路径自动选取。改线前请指定首端 Y 轴，避免弯曲方向变化。");
}

// 已有工程缺省字段以求解器的取值为准。仅用于显示和显式切换模型，不用新建模板回填旧工程。
inline QJsonObject cableFieldDefaults(const QString& group,const QJsonObject& definition)
{
    if (group=="flexibleCables") {
        const bool flat=definition.value("sectionMode").toString()=="Rectangular";
        return {{"formulation","CorotationalBeam"},{"elementCount",10},{"discretizationMode","Uniform"},
                {"endConditionI","Clamped"},{"endConditionJ","Clamped"},{"routeMode","Straight"},
                {"archHeight",25.},{"archDirection",QJsonObject{{"x",0.},{"y",0.},{"z",1.}}},
                {"sectionMode","Circular"},{"outerDiameter",6.},{"innerDiameter",0.},{"widthY",10.},{"thicknessZ",3.},
                {"youngModulus",flat?1500.:2500.},{"poissonRatio",.32},{"density",1800.},
                {"visualDiameter",6.},{"inspectionDiameter",0.},{"axialRigidityEA",50000.},{"bendingRigidityEIy",180000.},
                {"bendingRigidityEIz",180000.},{"torsionRigidityGJ",120000.},{"massPerLength",.08},
                {"preloadForce",0.},{"restLengthScale",1.},{"stressFreeState","Assembled"},{"dynamicStart","Installed"},
                {"minimumBendRadius",0.},{"rayleighAlpha",0.},{"rayleighBeta",.002},
                {"contactStiffness",500.},{"contactDamping",1.},{"contactDampingDepth",.1},
                {"contactMethod","Node"},{"contactMaxSpacing",.5},{"contactLineStiffness",1.},{"contactLineDamping",0.},
                {"contactFriction",.2},{"contactTransitionSpeed",1.}};
    }
    const bool pulley=group=="pulleyCables";
    return {{"preloadMode",pulley?"PreloadForce":"FreeLength"},{"preloadForce",0.},{"initialSlack",0.},
            {"freeLength",100.},{"winchInterpolation","ShapePreserving"},{"tensionMode","EqualTension"},{"stiffness",pulley?500.:10.},
            {"damping",pulley?1.:0.},{"engagementWidth",pulley?.1:0.},{"visualDiameter",pulley?4.:2.6},
            {"stressArea",0.}};
}

// 切换原长定义时，始终以当前可见的输入为准。若旧的一对初张力和松弛量仍然等价，保留原值。
inline double cableInstalledFreeLength(const QJsonObject& row,double installed,bool pulley)
{
    if (row.value("preloadMode").toString(pulley?"PreloadForce":"FreeLength")=="FreeLength")
        return row.value("freeLength").toDouble(pulley?installed:100.);
    const double stiffness=row.value("stiffness").toDouble(pulley?500.:10.);
    return installed+row.value("initialSlack").toDouble()
        -row.value("preloadForce").toDouble()/std::max(1.e-9,stiffness);
}

inline bool switchCableLengthMode(QJsonObject& row,const QString& target,double installed,bool pulley)
{
    if (!(installed>0.) || !std::isfinite(installed)) return false;
    const double length=cableInstalledFreeLength(row,installed,pulley);
    const double k=row.value("stiffness").toDouble(pulley?500.:10.);
    if (!(length>(pulley?1.e-3:1.e-6)) || !std::isfinite(length) || !(k>0.)) return false;
    row.insert("preloadMode",target);
    if (target=="FreeLength") {
        row.insert("freeLength",length);
    } else if (!row.contains("preloadForce") ||
               std::abs(cableInstalledFreeLength(row,installed,pulley)-length)>1.e-12*std::max(1.,length)) {
        row.insert("preloadForce",std::max(0.,(installed-length)*k));
        row.insert("initialSlack",std::max(0.,length-installed));
    }
    return true;
}

// 新建时只给出当前模型需要的参数。未启用的参数在首次切换时按当前截面、长度换算。
inline QJsonObject newCableGeometry(const QString& group,int bodyId)
{
    QJsonObject row{
        {"enabled",true},{"bodyIId",bodyId},{"bodyJId",-1},
        {"localI",QJsonObject{{"x",0.},{"y",0.},{"z",0.}}},
        {"localJ",QJsonObject{{"x",100.},{"y",0.},{"z",0.}}},
        {"preloadForce",0.}
    };
    if (group=="flexibleCables") {
        const auto defaults=cableFieldDefaults(group,row);
        for (const auto* key:{"formulation","endConditionI","endConditionJ","archHeight","archDirection",
                              "sectionMode","outerDiameter","innerDiameter","youngModulus","poissonRatio",
                              "density","restLengthScale","stressFreeState","dynamicStart","rayleighAlpha","rayleighBeta"})
            row.insert(key,defaults.value(key));
        row["elementCount"]=12;
        row["routeMode"]="Arch";
        row["waypoints"]=QJsonArray{};
        row["contactEnabled"]=false;
    } else {
        const bool pulley=group=="pulleyCables";
        row["preloadMode"]="PreloadForce";
        row["initialSlack"]=0.;
        row["stiffness"]=pulley?500.:10.;
        row["damping"]=pulley?1.:.1;
        row["engagementWidth"]=.1;
        row["visualDiameter"]=pulley?4.:2.6;
        if (pulley) {
            row["tensionMode"]="EqualTension";
            row["pulleys"]=QJsonArray{QJsonObject{
                {"bodyId",-1},{"center",QJsonObject{{"x",50.},{"y",0.},{"z",30.}}},
                {"axis",QJsonObject{{"x",0.},{"y",1.},{"z",0.}}},
                {"radius",12.},{"wrapSide",1},{"frictionCoeff",.15}
            }};
        }
    }
    return row;
}
} // namespace MotionOcc
