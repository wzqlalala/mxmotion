#include "NativeJointFriction.h"
#include "NativeFlexContact.h"
#include "NativeActionPoint.h"
#include "NativeMeasurementSignals.h"
#pragma execution_character_set("utf-8")

#include "NativeMotionDocument.h"
#include "NativeMnfAssets.h"
#include "NativeMotionFormat.h"
#include "NativeMeasuredExpression.h"
#include "NativeLoadDependencies.h"
#include "NativeOutputSchedule.h"
#include "NativeSignalTable.h"
#include "MotionResultIdentity.h"
#include "NativeAerodynamics.h"
#include "NativeMotionCables.h"
#include "NativeCableDefaults.h"
#include "NativeCableHarness.h"
#include "NativeWinchCurve.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace MotionOcc {
namespace {

constexpr qint64 MaxDocumentBytes = 512LL * 1024 * 1024;
constexpr int MaxEntities = 100000;
constexpr int MaxReportedIssues = 100;

QStringList collectionNames()
{
    return {QStringLiteral("bodies"), QStringLiteral("joints"), QStringLiteral("drives"), QStringLiteral("bodyDrives"),
        QStringLiteral("markers"), QStringLiteral("springs"), QStringLiteral("couplings"),
            QStringLiteral("coordinateCouplings"), QStringLiteral("distanceConstraints"), QStringLiteral("matrixFields"), QStringLiteral("markerLoads"), QStringLiteral("plantOutputs"), QStringLiteral("splineTables"),
        QStringLiteral("vectorForces"), QStringLiteral("scalarForces"), QStringLiteral("scalarTorques"),
        QStringLiteral("threePointForces"), QStringLiteral("threePointTorques"), QStringLiteral("contacts"),
        QStringLiteral("sensors"), QStringLiteral("controllers"), QStringLiteral("controlInputs"),
        QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies"), QStringLiteral("scenarios"), QStringLiteral("tensionCables"),
        QStringLiteral("softStops"), QStringLiteral("flexibleCables"), QStringLiteral("pulleyCables"),
        QStringLiteral("hydraulicCylinders"), QStringLiteral("hydraulicMotors"),
        QStringLiteral("hydraulicNodes"), QStringLiteral("hydraulicComponents"),
        QStringLiteral("powerSupplies"), QStringLiteral("inverters"), QStringLiteral("electricMotors"),
        QStringLiteral("ehaActuators"), QStringLiteral("emaActuators")};
}

bool integer(const QJsonValue& value, int minimum, int* result = nullptr)
{
    if (!value.isDouble()) return false;
    const double number = value.toDouble();
    if (!std::isfinite(number) || number < minimum || number > std::numeric_limits<int>::max()
        || std::floor(number) != number) return false;
    if (result) *result = int(number);
    return true;
}

class Validator {
public:
    Validator(const NativeMotionDocument& document, QStringList& issues) : doc(document), errors(issues) {}

    void issue(const QString& where, const QString& why)
    {
        if (errors.size() < MaxReportedIssues) errors.append(where + QStringLiteral("：") + why);
    }

    void number(const QJsonObject& object, const char* key, const QString& where,
                double minimum = -std::numeric_limits<double>::infinity(), bool required = false)
    {
        const QString name = QString::fromLatin1(key);
        if (!object.contains(name) && !required) return;
        const auto value = object.value(name);
        if (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble() < minimum)
            issue(where + QLatin1Char('.') + name, QStringLiteral("需要有效数值%1").arg(std::isfinite(minimum)
                ? QStringLiteral("，且不得小于 %1").arg(minimum) : QString()));
    }

    void positive(const QJsonObject& object, const char* key, const QString& where, bool required = false)
    {
        number(object, key, where, 0.0, required);
        if (object.value(QLatin1String(key)).isDouble() && object.value(QLatin1String(key)).toDouble() <= 0)
            issue(where + QLatin1Char('.') + QLatin1String(key), QStringLiteral("必须大于零"));
    }

    void enumeration(const QJsonObject& object, const char* key, const QStringList& allowed,
                     const QString& where, bool required = false)
    {
        const QString name = QString::fromLatin1(key);
        if (!object.contains(name) && !required) return;
        if (!object.value(name).isString() || !allowed.contains(object.value(name).toString()))
            issue(where + QLatin1Char('.') + name, QStringLiteral("未知类型 %1").arg(object.value(name).toVariant().toString()));
    }

    void vector(const QJsonObject& object, const char* key, const QString& where, bool required = false)
    {
        const QString name = QString::fromLatin1(key);
        if (!object.contains(name) && !required) return;
        if (!object.value(name).isObject()) { issue(where + QLatin1Char('.') + name, QStringLiteral("需要 {x,y,z} 对象")); return; }
        for (const auto* axis : {"x", "y", "z"}) number(object.value(name).toObject(), axis, where + QLatin1Char('.') + name,
            -std::numeric_limits<double>::infinity(), true);
    }

    void nonzeroVector(const QJsonObject& object, const char* key, const QString& where, bool required = false)
    {
        vector(object, key, where, required);
        if (!object.value(QLatin1String(key)).isObject()) return;
        const auto value = object.value(QLatin1String(key)).toObject();
        const double x = value.value("x").toDouble(), y = value.value("y").toDouble(), z = value.value("z").toDouble();
        if (std::max({std::abs(x), std::abs(y), std::abs(z)}) <= 1e-15)
            issue(where + QLatin1Char('.') + QLatin1String(key), QStringLiteral("方向向量不能为零"));
    }

    void quaternion(const QJsonObject& object, const char* key, const QString& where)
    {
        if (!object.contains(QLatin1String(key))) return;
        vector(object, key, where);
        const auto value = object.value(QLatin1String(key)).toObject();
        number(value, "w", where + QLatin1Char('.') + QLatin1String(key), -std::numeric_limits<double>::infinity(), true);
        double maximum = 0;
        for (const auto* component : {"w", "x", "y", "z"}) maximum = std::max(maximum, std::abs(value.value(QLatin1String(component)).toDouble()));
        if (maximum <= 1e-15) issue(where + QLatin1Char('.') + QLatin1String(key), QStringLiteral("四元数不能全部为零"));
    }

    void ref(const QJsonObject& object, const char* key, const char* target, const QString& where,
             bool allowGround = false, bool required = false)
    {
        const QString name = QString::fromLatin1(key);
        if (!object.contains(name) && !required) return;
        int id = -2;
        if (!integer(object.value(name), allowGround ? -1 : 0, &id)) {
            issue(where + QLatin1Char('.') + name, QStringLiteral("需要有效的引用 ID")); return;
        }
        if (allowGround && id == -1) return;
        if (!ids.value(QLatin1String(target)).contains(id))
            issue(where + QLatin1Char('.') + name, QStringLiteral("引用的 %1 ID=%2 不存在").arg(QLatin1String(target)).arg(id));
    }

    void idArray(const QJsonObject& object, const char* key, const QString& where, const char* target = nullptr)
    {
        const QString name = QString::fromLatin1(key);
        if (!object.contains(name)) return;
        if (!object.value(name).isArray()) { issue(where + QLatin1Char('.') + name, QStringLiteral("需要 ID 数组")); return; }
        QSet<int> seen;
        for (const auto& value : object.value(name).toArray()) {
            int id;
            if (!integer(value, 0, &id)) { issue(where + QLatin1Char('.') + name, QStringLiteral("含无效 ID")); continue; }
            if (seen.contains(id)) issue(where + QLatin1Char('.') + name, QStringLiteral("重复 ID=%1").arg(id));
            seen.insert(id);
            if (target && !ids.value(QLatin1String(target)).contains(id))
                issue(where + QLatin1Char('.') + name, QStringLiteral("引用的 %1 ID=%2 不存在").arg(QLatin1String(target)).arg(id));
        }
    }

    void numericArray(const QJsonObject& object, const char* key, const QString& where, int count = -1)
    {
        const QString name = QString::fromLatin1(key);
        if (!object.contains(name)) return;
        if (!object.value(name).isArray()) { issue(where + QLatin1Char('.') + name, QStringLiteral("需要数值数组")); return; }
        const auto values = object.value(name).toArray();
        if (count >= 0 && !values.isEmpty() && values.size() != count)
            issue(where + QLatin1Char('.') + name, QStringLiteral("需要 %1 个分量").arg(count));
        for (const auto& value : values) if (!value.isDouble() || !std::isfinite(value.toDouble())) {
            issue(where + QLatin1Char('.') + name, QStringLiteral("含非数值或非有限值")); break;
        }
    }

    void table(const QJsonObject& object, const char* xKey, const char* yKey, const QString& where, bool restoring = false)
    {
        numericArray(object, xKey, where); numericArray(object, yKey, where);
        const auto x = object.value(QLatin1String(xKey)).toArray(), y = object.value(QLatin1String(yKey)).toArray();
        if (x.isEmpty() && y.isEmpty()) return;
        if (x.size() != y.size() || x.size() < 2) {
            issue(where, QStringLiteral("表格 X/Y 长度必须相等且至少有两个点")); return;
        }
        for (int i = 0; i < x.size(); ++i) {
            if (i && x[i].toDouble() <= x[i - 1].toDouble()) issue(where, QStringLiteral("表格 X 必须严格递增"));
            if (restoring && (x[i].toDouble() < 0 || y[i].toDouble() < 0)) issue(where, QStringLiteral("软限位压缩量和恢复力均不能为负"));
        }
        if (restoring && (x.first().toDouble() != 0 || y.first().toDouble() != 0))
            issue(where, QStringLiteral("软限位表格必须从 (0,0) 开始"));
    }

    void basic(const QJsonObject& object, const QString& where)
    {
        QStringList booleans = {"isFixed", "isCustomMassProps", "isUserRename", "enabled", "visible", "actionOnly", "winchPayoutEnabled", "endWinchPayoutEnabled",
            "allowSliding", "dampingEnabled", "reverse", "applyOffset", "useConvexHullAction", "useConvexHullBase",
            "frictionEnabled", "actionUseFacetFile", "baseUseFacetFile", "actionUseMaxFacetSize", "baseUseMaxFacetSize",
            "usePreset", "solverVerbose", "hasTable", "outputModeShapes", "outputStressStrain", "rigidBodyModeFilter",
            "hydraulicSteadyInit", "checkPhase", "positionAssemblyPerStep", "quadraticInvariants", "useCustomModalDamping",
            "contactEnabled"};
        for (const auto& key : booleans)
            if (object.contains(key) && !object.value(key).isBool()) issue(where + QLatin1Char('.') + key, QStringLiteral("需要布尔值"));
        const QStringList strings = {"name", "expression", "forceFunction", "torqueFunction", "dampingFunction",
            "commandExpression", "pressureExpression", "speedExpression", "flowExpression", "voltageExpression"};
        for (const auto& key : strings)
            if (object.contains(key) && !object.value(key).isString()) issue(where + QLatin1Char('.') + key, QStringLiteral("需要文本"));
        for (const auto* coord : {"schemX", "schemY"}) number(object, coord, where);
    }

    void bodyPair(const QJsonObject& object, const QString& where, bool required = false)
    {
        ref(object, "bodyIId", "bodies", where, true, required);
        ref(object, "bodyJId", "bodies", where, true, required);
        vector(object, "localI", where, required); vector(object, "localJ", where, required);
        if (object.contains("bodyIId") && object.contains("bodyJId") && object.value("bodyIId") == object.value("bodyJId"))
            issue(where, QStringLiteral("两个端点必须属于不同运动体或大地"));
    }

    void topology(const QJsonObject& object, const char* key, const QString& where)
    {
        if (!object.contains(QLatin1String(key))) return;
        const auto value = object.value(QLatin1String(key));
        if (!value.isArray()) { issue(where + QLatin1Char('.') + QLatin1String(key), QStringLiteral("需要 {partId,index} 数组")); return; }
        for (const auto& entry : value.toArray()) {
            const auto binding = entry.toObject();
            if (!entry.isObject() || !integer(binding.value("partId"), 1) || !integer(binding.value("index"), 1))
                issue(where + QLatin1Char('.') + QLatin1String(key), QStringLiteral("OCC 部件 ID 和拓扑序号必须为正整数"));
        }
    }

    void curve(const QJsonObject& object, const QString& where, const QJsonObject& scenario)
    {
        QMap<QString, QString> sources{{"Body", "bodies"}, {"Joint", "joints"}, {"Marker", "markers"},
            {"Drive", "drives"}, {"BodyDrive", "bodyDrives"}, {"Coupling", "couplings"}, {"Sensor", "sensors"}, {"Controller", "controllers"},
            {"Spring", "springs"}, {"TensionCable", "tensionCables"}, {"SoftStop", "softStops"},
            {"FlexibleCable", "flexibleCables"}, {"PulleyCable", "pulleyCables"},
            {"VectorForce", "vectorForces"}, {"ScalarForce", "scalarForces"}, {"ScalarTorque", "scalarTorques"},
            {"ThreePointForce", "threePointForces"}, {"ThreePointTorque", "threePointTorques"}, {"AutoFlexBody", "autoFlexBodies"},
            {"ImportedMnfBody", "importedMnfBodies"}, {"Contact", "contacts"}, {"HydraulicCylinder", "hydraulicCylinders"},
            {"HydraulicMotor", "hydraulicMotors"}, {"HydraulicNode", "hydraulicNodes"}, {"HydraulicComponent", "hydraulicComponents"},
            {"PowerSupply", "powerSupplies"}, {"Inverter", "inverters"}, {"ElectricMotor", "electricMotors"},
            {"EhaActuator", "ehaActuators"}, {"EmaActuator", "emaActuators"}};
        // Original files use PascalCase enum aliases. New native curves use
        // the exact collection keys so every recorded force/flexible channel
        // survives .motion.json export without narrowing to the legacy enum.
        for (const auto& collection : sources.values()) sources.insert(collection, collection);
        sources.insert(QStringLiteral("FlexStrainGauge"), QStringLiteral("bodies"));
        sources.insert(QStringLiteral("flexStrainGauges"), QStringLiteral("bodies"));
        sources.insert(QStringLiteral("controlInputs"),QStringLiteral("controlInputs"));
        sources.insert(QStringLiteral("actions"),QStringLiteral("actions"));
        sources.insert(QStringLiteral("matrixFields"),QStringLiteral("matrixFields"));
        sources.insert(QStringLiteral("markerLoads"),QStringLiteral("markerLoads"));
        sources.insert(QStringLiteral("plantOutputs"),QStringLiteral("plantOutputs"));
        sources.insert(QStringLiteral("distanceConstraints"),QStringLiteral("distanceConstraints"));
        sources.insert(QStringLiteral("coordinateCouplings"),QStringLiteral("coordinateCouplings"));
        sources.insert(QStringLiteral("aircraftStruts"),QStringLiteral("aircraftStruts"));
        sources.insert(QStringLiteral("AircraftStrut"),QStringLiteral("aircraftStruts"));
        enumeration(object, "sourceType", sources.keys(), where, true);
        const QString srcType = object.value("sourceType").toString();
        const auto target = sources.value(srcType).toLatin1();
        if (target=="actions") {
            const int id=object.value("sourceId").toInt(-1);
            if (resultAction(scenario,id).isEmpty())
                issue(where + QStringLiteral(".sourceId"), QStringLiteral("所属方案中没有唯一匹配的动作"));
            if (object.value("variable").toString()!="ActionState")
                issue(where + QStringLiteral(".variable"), QStringLiteral("时序动作仅提供动作状态"));
            if (object.contains("component") && object.value("component").toInt(-1)!=0 && object.value("component")!="X")
                issue(where + QStringLiteral(".component"), QStringLiteral("动作状态是标量"));
        } else if (!target.isEmpty()) ref(object, "sourceId", target.constData(), where, false, true);
        if (object.value("component").isDouble()) {
            const bool isGauge = (srcType == QLatin1String("flexStrainGauges") || srcType == QLatin1String("FlexStrainGauge"));
            const int minComp = isGauge ? -2 : -1;
            const int maxComp = isGauge ? 999999 : 1023;
            int component = -3;
            if (!integer(object.value("component"), minComp, &component) || component > maxComp)
                issue(where + QStringLiteral(".component"), QStringLiteral("分量索引超出允许范围"));
        } else enumeration(object, "component", {"X", "Y", "Z", "Magnitude"}, where);
        if (object.contains("visible") && !object.value("visible").isBool()) issue(where, QStringLiteral("visible 需要布尔值"));
    }

    void record(const QString& kind, const QJsonObject& object)
    {
        const QString where = QStringLiteral("%1[%2] %3").arg(kind).arg(object.value("id").toInt(-1)).arg(object.value("name").toString());
        basic(object, where);
        const auto checkTable=[&](const QJsonObject& owner) {
            if (!owner.contains("tableFunction")) return;
            auto function=owner["tableFunction"].toObject();
            if (kind=="markerLoads") function["abscissa"]="x";
            const auto error=validateTableFunction(doc,function);
            if (!error.isEmpty()) issue(where,error);
        };
        if (kind=="splineTables") {
            const auto error=validateSignalTable(object);
            if (!error.isEmpty()) issue(where,error);
        } else if (kind=="plantOutputs") {
            const auto q=object["quantity"].toString();
            const bool angular=q=="AX" || q=="AY" || q=="AZ" || q=="THETA";
            const bool state=q=="DIF" || q=="DIF1";
            const bool load=q=="Force" || q=="Torque";
            enumeration(object,"quantity",{"DX","DY","DZ","DM","VX","VY","VZ","VM","VR","ACCX","ACCY","ACCZ",
                "WX","WY","WZ","WDTX","WDTY","WDTZ","AX","AY","AZ","THETA","DIF","DIF1","Force","Torque","Time"},where,true);
            const bool forceState=state && doc.entity("springs",object["targetId"].toInt(-1))["axialState"].toObject()["quantity"]=="Force";
            const QString unit=forceState?(q=="DIF"?"N":"N/s"):angular?"rad":q=="Force"?"N":q=="Torque"?"N·mm":q.startsWith("ACC")?"mm/s²":
                q.startsWith("WDT")?"rad/s²":q.startsWith("W")?"rad/s":
                (q.startsWith("V") || q=="DIF1")?"mm/s":"mm";
            if (object.contains("tableFunction")) {
                checkTable(object);
                if (object["unit"].toString().trimmed().isEmpty() || state || load) issue(where,"曲线输出的单位或输入类型无效");
            } else if (q=="Time" || object["unit"]!=unit) issue(where,QStringLiteral("系统输出应采用 %1").arg(unit));
            if (state) {
                ref(object,"targetId","springs",where,false,true);
                if (!doc.entity("springs",object["targetId"].toInt(-1))["axialState"].isObject())
                    issue(where,"状态输出缺少对应的反馈方程");
            } else if (load) {
                const auto target=object["targetType"].toString();
                if (!QStringList{"markerLoads","springs","contacts","joints"}.contains(target) ||
                    (target=="springs" && q=="Torque")) issue(where,"受力来源或分量无效");
                else ref(object,"targetId",target.toLatin1().constData(),where,false,true);
                enumeration(object,"end",{"I","J"},where,true);
                if (!integer(object["component"],0) || object["component"].toInt()>2) issue(where,"请选择力的分量");
                ref(object,"axisMarkerId","markers",where,true,true);
            } else if (q!="Time") {
                ref(object,"markerIId","markers",where,false,true);
                for (const auto* key:{"markerJId","axisMarkerId","frameMarkerId"}) ref(object,key,"markers",where,true,true);
                if (angular && object["axisMarkerId"].toInt(-1)>=0) issue(where,"角位移只使用两端标记点");
            }
        } else if (kind=="markerLoads") {
            ref(object,"markerIId","markers",where,false,true);
            ref(object,"axisMarkerId","markers",where,true,true);
            ref(object,"baseBodyId","bodies",where,true,true);
            if (doc.entity("markers",object["markerIId"].toInt(-1))["bodyId"]==object["baseBodyId"])
                issue(where,QStringLiteral("六分量载荷作用端与反力端不能属于同一运动体"));
            if (object["singleForce"].toBool()) {
                ref(object,"markerJId","markers",where,false,true);
                const auto j=doc.entity("markers",object["markerJId"].toInt(-1));
                if (j["bodyId"]!=object["baseBodyId"] || object["axisMarkerId"]!=object["markerJId"] ||
                    !object["actionOnly"].isBool() || !object["hasForce"].toBool() || object["hasTorque"].toBool())
                    issue(where,"单分量力方向、作用方式与参考端不一致");
            } else if (object["actionOnly"].toBool()) issue(where,"单端施力需要定义参考标记点");
            const auto components=object["components"].toArray();
            if (components.size()!=6) issue(where,QStringLiteral("请完整定义三向力和三向力矩"));
            for (int index=0;index<components.size();++index) {
                const auto c=components.at(index).toObject();
                if (object["singleForce"].toBool() && index!=2 &&
                    (c["expression"]!="0" || c.contains("tableFunction") || !c["inputs"].toArray().isEmpty()))
                    issue(where,"单分量力只能定义沿指定方向的标量值");
                const auto text=c["expression"].toString().trimmed();
                checkTable(c);
                const auto formula=c.contains("tableFunction")?c["tableFunction"].toObject()["abscissa"].toString():text;
                if (text.isEmpty()!=c.contains("tableFunction") || !c["inputs"].isArray() ||
                    !NativeMeasuredExpression::valid(formula,c["inputs"].toArray().size()))
                    issue(where,QStringLiteral("载荷分量表达式或测量定义不完整"));
                for (const auto& v:c["inputs"].toArray()) {
                    const auto binding=v.toObject();
                    if (NativeLoadDependencies::isLoad(binding["variable"].toString())) {
                        ref(binding,"sourceId","markerLoads",where,false,true);
                        ref(binding,"axisMarkerId","markers",where,true,true);
                        continue;
                    }
                    enumeration(binding,"variable",{"DX","DY","DZ","DM","VX","VY","VZ","VM","VR","WX","WY","WZ","AX","AY","AZ"},where,true);
                    ref(binding,"markerIId","markers",where,false,true);
                    for (const auto* key:{"markerJId","axisMarkerId","frameMarkerId"})
                        ref(binding,key,"markers",where,true,true);
                }
            }
        } else if (kind=="coordinateCouplings") {
            const auto terms=object["terms"].toArray();
            if (terms.size()!=2 && terms.size()!=3) issue(where,"行程关联需要两个或三个运动副");
            QSet<int> visited;
            double smallest=std::numeric_limits<double>::infinity(),largest=0;
            for (const auto& value:terms) {
                const auto term=value.toObject();
                const int id=term["jointId"].toInt(-1);
                const auto joint=doc.entity("joints",id);
                if (visited.contains(id) || joint.isEmpty() || (object["enabled"].toBool(true) && !joint["enabled"].toBool(true)))
                    issue(where,"行程关联引用了重复、缺失或未启用的运动副");
                visited.insert(id);
                const auto coord=term["coordinate"].toString(),type=joint["jointType"].toString();
                if ((coord!="Translation" && coord!="Rotation") ||
                    (type!="Cylindrical" && type!=(coord=="Rotation"?"Revolute":"Translational")))
                    issue(where,"传动自由度与运动副不相符");
                number(term,"initial",where);
                const double weight=std::abs(term["weight"].toDouble());
                if (!std::isfinite(weight) || weight==0.) issue(where,"传动系数须为有限的非零数");
                largest=std::max(largest,weight);smallest=std::min(smallest,weight);
            }
            if (smallest<largest*1.e-12) issue(where,"传动系数相差过大，请核对量纲");
        } else if (kind == "distanceConstraints" || kind == "matrixFields") {
            ref(object, "markerIId", "markers", where, false, true);
            ref(object, "markerJId", "markers", where, false, true);
            const auto a=doc.entity("markers", object["markerIId"].toInt(-1));
            const auto b=doc.entity("markers", object["markerJId"].toInt(-1));
            if (a["bodyId"].toInt(-1)==b["bodyId"].toInt(-1))
                issue(where,QStringLiteral("两个标记点应位于不同刚体上"));
            if (kind=="distanceConstraints") positive(object,"length",where,true);
            else {
                for (const auto* key:{"stiffnessMatrix","reference","preload"}) {
                    if (!object.contains(key)) issue(where,QStringLiteral("缺少场力参数 %1").arg(key));
                    numericArray(object,key,where,QString::fromLatin1(key)=="stiffnessMatrix"?36:6);
                }
                if (object.contains("dampingMatrix")==object.contains("dampingRatioTime"))
                    issue(where,QStringLiteral("请仅选用一种方式定义阻尼"));
                numericArray(object,"dampingMatrix",where,36);
                number(object,"dampingRatioTime",where,0);
            }
        } else if (kind == "bodies") {
            idArray(object, "geoEntityIds", where);
            if (object.contains("geoEntityNames")) {
                const auto names = object.value("geoEntityNames").toArray();
                const auto ids = object.value("geoEntityIds").toArray();
                if (!object.value("geoEntityNames").isArray())
                    issue(where, QStringLiteral("geoEntityNames 必须为文本数组"));
                else if (!ids.isEmpty() && names.size() != ids.size())
                    issue(where, QStringLiteral("geoEntityNames 必须与非空 geoEntityIds 逐项对应"));
                for (const auto& name : names) if (!name.isString()) issue(where, QStringLiteral("几何名称必须为文本"));
            }
            number(object, "mass", where, 0); numericArray(object, "inertia", where, 6);
            enumeration(object, "inertiaConvention", {"auto", "tensor", "products"}, where);
            vector(object, "centerOfMass", where); vector(object, "initialVelocity", where); vector(object, "initialAngularVelocity", where);
        } else if (kind == "joints") {
            enumeration(object, "jointType", {"Revolute", "Translational", "Cylindrical", "Spherical", "Fixed", "Universal",
                "PointPlane", "Line", "Parallel", "Perpendicular", "Direction", "Centripetal", "ConstantVelocity", "Hooke",
                "Screw", "Planar", "Coupling", "Gear", "PointLine", "PointOnCurve", "PointOnSurface", "CurveOnCurve"}, where, true);
            ref(object, "actionBodyId", "bodies", where, true); ref(object, "baseBodyId", "bodies", where, true);
            vector(object, "origin", where); nonzeroVector(object, "axis", where);
            for (const auto* key : {"actionSpin", "actionPin", "baseSpin", "basePin", "actionVector", "baseVector"}) nonzeroVector(object, key, where);
            number(object, "lead", where);
            for (const auto* key : {"surfaceFaceIds", "curveEdgeIds", "curveIEdgeIds", "curveJEdgeIds"}) idArray(object, key, where);
            for (const auto* key : {"occSurfaceFaces", "occCurveEdges", "occCurveIEdges", "occCurveJEdges"}) topology(object, key, where);
            for (const auto* key : {"friction", "limit"}) {
                if (!object.contains(QLatin1String(key))) continue;
                if (!object.value(QLatin1String(key)).isObject()) { issue(where, QStringLiteral("%1 必须为对象").arg(QLatin1String(key))); continue; }
                const auto nested = object.value(QLatin1String(key)).toObject();
                basic(nested, where + QLatin1Char('.') + QLatin1String(key));
                if (QLatin1String(key) == "friction") {
                    for (const auto* field : {"staticCoefficient", "kineticCoefficient", "viscousCoefficient", "viscousDamping", "translationDamping", "rotationDamping", "effectiveRadius"}) number(nested, field, where, 0);
                    positive(nested, "transitionSpeed", where);
                    const auto why=jointFrictionIssue(object);
                    if(!why.isEmpty() && object.value("enabled").toBool(true)) issue(where,why);
                } else {
                    for (const auto* field : {"lowerValue", "upperValue"}) number(nested, field, where);
                    for (const auto* field : {"lowerCushion", "upperCushion", "lowerStiffness", "upperStiffness", "lowerDamping", "upperDamping"}) number(nested, field, where, 0);
                    if (nested.value("enabled").toBool() && nested.value("lowerEnabled").toBool() && nested.value("upperEnabled").toBool()
                        && nested.value("lowerValue").toDouble() > nested.value("upperValue").toDouble()) issue(where, QStringLiteral("限位下限大于上限"));
                }
            }
        } else if (kind == "drives") {
            enumeration(object, "driveType", {"JointDrive"}, where);
            enumeration(object, "targetType", {"Joint", "Body"}, where);
            enumeration(object, "motionType", {"Rotation", "Translation"}, where);
            enumeration(object, "controlMode", {"Position", "Velocity", "Acceleration", "Force", "Torque"}, where);
            for(const auto* key:{"effortLimit","powerLimit","noLoadSpeed"})number(object,key,where,0);
            const auto control=object.value("controlMode").toString();
            if((control=="Force"&&object.value("motionType").toString()!="Translation")
                ||(control=="Torque"&&object.value("motionType").toString()!="Rotation"))
                issue(where,QStringLiteral("力执行器需要平移类型，力矩执行器需要旋转类型"));
            if((control=="Force"||control=="Torque")&&object.value("noLoadSpeed").toDouble()>0&&object.value("effortLimit").toDouble()<=0)
                issue(where,QStringLiteral("启用空载速度包络时必须指定正的 effortLimit"));
            ref(object, "targetJointId", "joints", where, false, object.value("targetType").toString("Joint") == "Joint");
            ref(object, "targetBodyId", "bodies", where);
            const auto jointType=doc.entity("joints",object.value("targetJointId").toInt(-1)).value("jointType").toString();
            const bool rotation=object.value("motionType").toString()=="Rotation";
            if((jointType=="Revolute"&&!rotation)||(jointType=="Translational"&&rotation))
                issue(where,QStringLiteral("驱动方向与目标副的自由度不一致：旋转副只能旋转，移动副只能平移"));
            table(object, "driveTableX", "driveTableY", where);
        } else if (kind == "bodyDrives") {
            enumeration(object, "bodyDriveMode", {"LinearPosition", "LinearSpeed", "RotationAngle", "RotationSpeed", "Pose"}, where, true);
            ref(object, "targetBodyId", "bodies", where, false, true);
            ref(object, "referenceBodyId", "bodies", where, true);
            const int target = object.value("targetBodyId").toInt(-1);
            const int reference = object.value("referenceBodyId").toInt(-1);
            if (target >= 0 && target == reference)
                issue(where, QStringLiteral("运动体与参考体不能相同"));
            if (doc.entity("bodies", target).value("isFixed").toBool())
                issue(where, QStringLiteral("驱动目标需要可运动的刚体"));
            vector(object, "origin", where);
            const bool pose = object.value("bodyDriveMode").toString() == "Pose";
            if (pose) vector(object, "frameAngles", where);
            else nonzeroVector(object, "axis", where);
            if (object.contains("guide") && !object.value("guide").isBool())
                issue(where, QStringLiteral("轴向导向设置需要布尔值"));
            const auto channels = object.value("channels").toObject();
            const QString axes = pose ? QStringLiteral("XYZABC") : QStringLiteral("X");
            for (const auto axis : axes) {
                const QString key(axis);
                const auto channel = channels.value(key).toObject();
                if (channel.isEmpty() || !channel.value("expression").isString())
                    issue(where, QStringLiteral("驱动分量 %1 缺少函数").arg(key));
                table(channel, "driveTableX", "driveTableY", where + "." + key);
            }
        } else if (kind == "markers") {
            ref(object, "bodyId", "bodies", where, true);
            vector(object, "localPosition", where); quaternion(object, "localRotation", where); number(object, "size", where, 0);
        } else if (kind == "springs") {
            enumeration(object, "springType", {"Translational", "Torsional", "BodyPoint"}, where, true);
            if (object.value("springType").toString() == "BodyPoint") bodyPair(object, where, true);
            else ref(object, "jointId", "joints", where, false, true);
            quaternion(object, "localRotI", where); quaternion(object, "localRotJ", where);
            for (const auto* key : {"stiffness", "damping", "freeValue", "installValue"}) number(object, key, where, 0);
            number(object, "preload", where);
            if (object.contains("tableFunction")) {
                checkTable(object);
                if (object["springType"]!="BodyPoint" || object.contains("axialState") ||
                    object["stiffness"].toDouble()!=0 || object["damping"].toDouble()!=0 || object["preload"].toDouble()!=0 ||
                    !object["forceFunction"].toString().trimmed().isEmpty() || !object["dampingFunction"].toString().trimmed().isEmpty() ||
                    !object["tableX"].toArray().isEmpty() || !object["tableY"].toArray().isEmpty() ||
                    !object["velocityCurve"].toObject().isEmpty())
                    issue(where,"两点曲线力不能与其他轴向力、预载或反馈方程叠加");
            }
            if (object.contains("axialState")) {
                const auto s=object["axialState"].toObject();
                const auto label=where+QStringLiteral(" 反馈状态");
                const bool force=s["quantity"]=="Force";
                if (s.contains("quantity") && !force && s["quantity"]!="Length") issue(label,"反馈量必须为力或长度");
                if (force && (s.contains("direction") || (s["sign"]!=1 && s["sign"]!=-1) || s["ratePerS"].toDouble()<=0))
                    issue(label,"力反馈需要明确的正负方向与正回归速率");
                number(s,force?"initialN":"initialMm",label,-std::numeric_limits<double>::infinity(),true);
                number(s,"ratePerS",label,0,true);
                number(s,force?"equilibriumN":"equilibriumMm",label,-std::numeric_limits<double>::infinity(),true);
                nonzeroVector(s,"direction",label);
                if (object["springType"]!="BodyPoint" || !object["forceFunction"].toString().trimmed().isEmpty() ||
                    !object["dampingFunction"].toString().trimmed().isEmpty() || !object["tableX"].toArray().isEmpty() ||
                    !object["tableY"].toArray().isEmpty() || !object["velocityCurve"].toObject().isEmpty())
                    issue(label,QStringLiteral("仅支持两点间线性拉压弹簧，不能同时使用其他力函数或曲线"));
            }
            for (const auto* key : {"springDirectionMode", "dampingDirectionMode"})
                enumeration(object, key, {"Bidirectional", "PositiveOnly", "NegativeOnly"}, where);
            table(object, "tableX", "tableY", where);
        } else if (kind == "couplings") {
            enumeration(object, "couplingType", {"Gear", "GearRack", "Cable"}, where, true);
            ref(object, "firstJointId", "joints", where, false, true); ref(object, "secondJointId", "joints", where, false, true);
            for (const auto* key : {"gearRatio", "ratio", "phaseDeg"}) number(object, key, where);
            for (const auto* key : {"pressureAngleDeg", "helixAngleDeg"}) {
                number(object, key, where, -85.0);
                if (object.value(QLatin1String(key)).isDouble() && std::abs(object.value(QLatin1String(key)).toDouble()) >= 85.0)
                    issue(where + QLatin1Char('.') + QLatin1String(key), QStringLiteral("啮合角度绝对值须小于 85°"));
            }
            for (const auto* key : {"radius", "pitchRadius1", "pitchRadius2", "toothCount1", "toothCount2"}) number(object, key, where, 0);
        } else if (kind == "vectorForces") {
            enumeration(object, "loadType", {"Force", "Torque", "UniForce", "UniTorque", "TriForce", "TriTorque", "GeneralForce",
                "Gravity", "ForceField", "LinearSpringDamper", "TireForce", "Bushing", "Aerodynamic"}, where);
            ref(object, "bodyId", "bodies", where, true); ref(object, "baseBodyId", "bodies", where, true);
            if (object["loadType"]=="Bushing" && (object.contains("markerIId") || object.contains("markerJId"))) {
                ref(object,"markerIId","markers",where,false,true);
                ref(object,"markerJId","markers",where,false,true);
                const auto a=doc.entity("markers",object["markerIId"].toInt(-1));
                const auto b=doc.entity("markers",object["markerJId"].toInt(-1));
                if (a["bodyId"].toInt(-1)!=object["bodyId"].toInt(-1) ||
                    b["bodyId"].toInt(-1)!=object["baseBodyId"].toInt(-1) || a["bodyId"]==b["bodyId"])
                    issue(where,QStringLiteral("衬套的两个安装标记与所属运动体不一致"));
                for (const auto* key:{"stiffness","damping","preloadForce","preloadTorque"}) {
                    if (!object.contains(key)) issue(where,QStringLiteral("衬套缺少六向参数"));
                    numericArray(object,key,where,QString::fromLatin1(key).startsWith("preload")?3:6);
                }
                if (object["applyOffset"].toBool())
                    issue(where,QStringLiteral("两端标记已定义实际安装位置，请在标记点中调整偏置"));
            }
            vector(object, "actionPoint", where); vector(object, "direction", where); vector(object, "offset", where);
            number(object, "magnitude", where);
            enumeration(object, "magnitudeMode", {"Constant", "Expression"}, where);
            enumeration(object, "directionMode", {"GlobalFixed", "BodyFixed"}, where);
            const auto pointIssue=NativePointMode::issue(object);
            if(!pointIssue.isEmpty()) issue(where,pointIssue);
            const bool aero=object["loadType"]=="Aerodynamic";
            if(aero && object.value("enabled").toBool(true)) {
                const auto reason=aerodynamicIssue(doc,object);
                if(!reason.isEmpty()) issue(where,reason);
            } else if(!aero && object.contains("aerodynamics")) issue(where,"请移除旧的气动力定义。");
            if(object.contains("pressureFace") || object.contains("pressureAreaMm2") || object.contains("pressureMPa") ||
               object.contains("pressureReverse") || object.contains("pressureExpression")) {
                const auto face=object.value("pressureFace").toObject();
                if(!integer(face.value("nodeId"),1) || !integer(face.value("faceId"),1) ||
                   face.value("signature").toString().isEmpty())
                    issue(where,QStringLiteral("受压面缺少有效的实例、面序号或几何标识。请重新拾取。"));
                if((!aero && object.value("loadType")!="Force") || object.contains("velocityCurve") || object.contains("velocityCurveLaw") ||
                   !object.value("cadReferences").toObject().isEmpty())
                    issue(where,QStringLiteral("平面压力不能与其他力元类型、速度本构或独立作用点同时使用。"));
                if(object.contains("pressureReverse") && !object.value("pressureReverse").isBool())
                    issue(where,QStringLiteral("受压面反向选项须为布尔值。"));
                ref(object,"bodyId","bodies",where,false,true);
                positive(object,"pressureAreaMm2",where);
                const bool formula=object.value("magnitudeMode")=="Expression";
                if(!aero) number(object,"pressureMPa",where,0.,!formula);
                if(formula && object.value("pressureExpression").toString().trimmed().isEmpty())
                    issue(where,QStringLiteral("请填写压力函数，目标单位为 MPa。"));
            }
            for (const auto* key : {"stiffness", "damping"}) numericArray(object, key, where, 6);
            for (const auto* key : {"preloadForce", "preloadTorque"}) numericArray(object, key, where, 3);
        } else if (kind == "scalarForces" || kind == "scalarTorques") {
            bodyPair(object, where);
            vector(object, "fixedDirection", where); vector(object, "fixedAxis", where); number(object, "magnitude", where);
            for (const auto* key : {"directionMode", "axisMode"})
                if (object.contains(QLatin1String(key)) && (!integer(object.value(QLatin1String(key)), 0) || object.value(QLatin1String(key)).toInt() > 3))
                    issue(where, QStringLiteral("%1 无效").arg(QLatin1String(key)));
        } else if (kind == "threePointForces" || kind == "threePointTorques") {
            for (const auto* key : {"bodyIId", "targetBodyId", "originBodyId"}) ref(object, key, "bodies", where, true);
            for (const auto* key : {"localI", "localTarget", "localOrigin"}) vector(object, key, where);
            number(object, "magnitude", where);
        } else if (kind == "contacts") {
            enumeration(object, "contactType", {"CADContact", "FacetContact"}, where);
            if (object.value("frictionLaw")=="SmoothCoulomb") {
                const double vs=object.value("stictionVelocity").toDouble(),vd=object.value("frictionVelocity").toDouble();
                if (!(vs>0. && vd>vs && std::isfinite(vd)) || object.value("normalLaw")!="PowerStep")
                    issue(where,QStringLiteral("接触摩擦过渡速度或法向模型无效"));
            }
            enumeration(object, "geometryMode", {"Auto", "ExactMesh", "ConvexHull"}, where);
            enumeration(object, "flexSampling", {"Balanced", "Action", "Base"}, where);
            ref(object, "actionBodyId", "bodies", where, false, true); ref(object, "baseBodyId", "bodies", where, false, true);
            for (const auto* key : {"stiffness", "forceExponent", "materialDamping", "penetrationDepth", "staticFriction", "dynamicFriction",
                "forceModelTolerance", "actionDistanceTolerance", "angleTolerance", "actionMaxFacetSize", "baseDistanceTolerance", "baseMaxFacetSize"}) number(object, key, where, 0);
            if (object.contains("analyticContact")) {
                const auto configuration = object.value("analyticContact").toObject();
                if (configuration.isEmpty())
                    issue(where, QStringLiteral("解析接触配置必须为对象"));
                for (const auto* end : {"actionShape", "baseShape"}) {
                    const auto shape = configuration.value(QLatin1String(end)).toObject();
                    enumeration(shape, "kind", {"Sphere", "Box"}, where, true);
                    vector(shape, "center", where, true);
                    if (shape.value("kind").toString() == "Sphere") {
                        if (shape.value("radius").toDouble() <= 0)
                            issue(where, QStringLiteral("解析接触球半径必须为正"));
                    } else {
                        vector(shape, "size", where, true);
                        const auto size=shape.value("size").toObject();
                        for (const auto* dimension : {"x", "y", "z"})
                            if (size.value(QLatin1String(dimension)).toDouble() <= 0)
                                issue(where, QStringLiteral("解析接触盒体尺寸必须为正"));
                    }
                }
                if (object.value("stiffness").toDouble() <= 0)
                    issue(where, QStringLiteral("解析接触法向刚度必须为正"));
                for (const auto* key : {"normalDampingRate", "tangentialStiffness", "tangentialDampingRate", "collisionMargin"})
                    number(configuration, key, where, 0);
            }
        } else if (kind == "sensors") {
            enumeration(object, "sensorType", {"BodyDisplacement", "BodyVelocity", "BodyAcceleration", "JointReaction", "DriveActuation", "Distance", "Angle", "Output", "Expression"}, where, true);
            enumeration(object, "coordSystem", {"GlobalFixed", "BodyFixed"}, where);
            enumeration(object, "componentMode", {"X", "Y", "Z", "Magnitude", "All"}, where);
            ref(object, "referenceBodyId", "bodies", where, true);
            const auto type = object.value("sensorType").toString();
            if(type=="Output" || type=="Expression") {
                if(object.value("enabled").toBool(true)) {
                    const auto problem=signalIssue(doc,object);
                    if(!problem.isEmpty()) issue(where,problem);
                }
            } else if (type.startsWith("Body")) {
                ref(object, "targetBodyId", "bodies", where, false, true); vector(object, "referencePoint", where);
                enumeration(object, "variable", {"Position", "Velocity", "Acceleration", "AngularVelocity", "AngularAcceleration", "Rotation"}, where);
            } else if (type == "JointReaction") {
                ref(object, "targetJointId", "joints", where, false, true);
                enumeration(object, "variable", {"ReactionForce", "ReactionTorque", "JointReactionForce", "JointReactionTorque", "JointCoordinate", "JointRate", "FrictionForceZ", "FrictionTorqueZ", "RadialLoad", "SwingAngle"}, where);
                const auto variable=object.value("variable").toString();
                const auto jointType=doc.entity("joints",object.value("targetJointId").toInt(-1)).value("jointType").toString();
                if(variable=="FrictionForceZ" || variable=="FrictionTorqueZ" || variable=="RadialLoad") {
                    const auto why=jointFrictionIssue(doc.entity("joints",object.value("targetJointId").toInt(-1)),variable);
                    if(!why.isEmpty()) issue(where,why);
                }
                if(variable=="SwingAngle" && jointType!="Spherical")
                    issue(where,QStringLiteral("球铰摆角只适用于球副"));
                if((variable=="JointCoordinate" || variable=="JointRate") && jointType!="Revolute" && jointType!="Translational")
                    issue(where,QStringLiteral("单自由度坐标与速度只适用于转动副和移动副"));
                if(object.value("useMomentPoint").toBool()) {
                    const auto p=object.value("momentPoint").toObject();
                    if(p.isEmpty()) issue(where,QStringLiteral("请指定取矩点"));
                    ref(p,"bodyId","bodies",where,true);
                    vector(p,"localPos",where);
                }
            } else if (type == "DriveActuation") {
                ref(object, "targetDriveId", "drives", where, false, true);
                enumeration(object, "variable", {"ActuationForce", "ActuationTorque", "ImposedValue", "ImposedSpeed", "ImposedAcc", "Coordinate", "Rate", "CoordinateAcceleration", "ReactionForce", "ReactionTorque"}, where);
                const auto drive=doc.entity("drives",object.value("targetDriveId").toInt(-1));
                const auto mode=drive.value("controlMode").toString(),variable=object.value("variable").toString();
                const bool effort=mode=="Force"||mode=="Torque";
                if(effort&&variable.startsWith("Imposed"))issue(where,QStringLiteral("力/力矩执行器没有指定运动量，请选实际坐标、速度或加速度"));
                if(!effort&&(variable=="Coordinate"||variable=="Rate"||variable=="CoordinateAcceleration"))issue(where,QStringLiteral("当前运动驱动请使用 ImposedValue/ImposedSpeed/ImposedAcc；实际坐标变量用于力/力矩执行器"));
            } else if (type == "Distance") {
                for (const auto* key : {"pointA", "pointB"}) {
                    if (!object.value(QLatin1String(key)).isObject()) { issue(where, QStringLiteral("距离传感器缺少端点 %1").arg(QLatin1String(key))); continue; }
                    const auto point = object.value(QLatin1String(key)).toObject();
                    ref(point, "bodyId", "bodies", where, true); vector(point, "localPos", where);
                }
                enumeration(object, "variable", {"Distance", "RelVelocity", "RelAcceleration", "DeltaPosition", "DeltaVelocity", "DeltaAcceleration", "SignedPlaneDistance", "SurfaceDistance", "PointEdgeDistance", "EdgeEdgeDistance", "EdgeFaceDistance", "FaceFaceDistance"}, where);
                if(object.value("variable")=="SignedPlaneDistance") nonzeroVector(object,"planeNormal",where);
                const auto feature=object.value("variable").toString();
                if(feature=="SurfaceDistance" || feature.endsWith("EdgeDistance") || feature.endsWith("FaceDistance")) {
                    if(object.value("surfaceRef").toObject().isEmpty() && object.value("surfaceTriangles").toArray().isEmpty())
                        issue(where,feature.endsWith("EdgeDistance")?QStringLiteral("请在 B 拾取有限边"):QStringLiteral("请在 B 拾取有限面"));
                    if(feature!="PointEdgeDistance" && feature!="SurfaceDistance" && object.value("featureRefA").toObject().isEmpty()
                       && object.value("featureTrianglesA").toArray().isEmpty()) issue(where,QStringLiteral("请在 A 拾取有限边或面"));
                    number(object,"surfaceDeflectionMm",where,1.e-6);
                }
            } else if (type == "Angle") {
                for (const auto* key : {"axisBodyId", "bodyAId", "bodyBId"}) ref(object, key, "bodies", where, true);
                nonzeroVector(object, "axisDirection", where);
                if(object.value("variable")=="SwingAngle") {
                    if(!object.contains("axisDirectionB")) issue(where,QStringLiteral("请选择体 B 的轴线方向"));
                    else nonzeroVector(object,"axisDirectionB", where);
                }
            }
        } else if (kind == "controllers") {
            enumeration(object, "controllerType", {"PID"}, where, true);
            ref(object, "targetDriveId", "drives", where, false, true);
            ref(object, "targetInputId", "controlInputs", where, true);
            ref(object, "feedbackSensorId", "sensors", where, true);
            enumeration(object, "feedbackType", {"Position", "Velocity"}, where);
            enumeration(object, "feedbackSource", {"DriveDof", "Sensor"}, where);
            if(object.value("enabled").toBool(true)&&object.value("feedbackSource").toString()=="Sensor"){
                const auto sensor=doc.entity("sensors",object.value("feedbackSensorId").toInt(-1));
                const auto failure=feedbackIssue(doc,sensor);
                if(!failure.isEmpty()) issue(where,failure);
            }
            for (const auto* key : {"targetValue", "feedbackSign", "kp", "ki", "kd"}) number(object, key, where);
            number(object,"outputLimit",where,0);
        } else if (kind == "controlInputs") {
            enumeration(object, "inputType", {"Constant", "Linear", "Quadratic", "Cubic", "CustomCurve", "Expression"}, where, true);
            const auto failure=controlFunctionIssue(doc,object);
            if(!failure.isEmpty()) issue(where,failure);
            number(object, "timeStart", where); number(object, "timeEnd", where); numericArray(object, "polyCoeffs", where);
            if (object.contains("curvePoints")) {
                if (!object.value("curvePoints").isArray()) issue(where, QStringLiteral("curvePoints 需要数值对数组"));
                double previous = -std::numeric_limits<double>::infinity();
                for (const auto& value : object.value("curvePoints").toArray()) {
                    const auto pair = value.toArray();
                    if (!value.isArray() || pair.size() != 2 || !pair[0].isDouble() || !pair[1].isDouble()
                        || !std::isfinite(pair[0].toDouble()) || !std::isfinite(pair[1].toDouble()) || pair[0].toDouble() <= previous)
                        issue(where, QStringLiteral("自定义输入曲线必须为有限数值对，时间严格递增"));
                    if (pair.size() == 2) previous = pair[0].toDouble();
                }
            }
        } else if (kind == "autoFlexBodies") {
            ref(object, "targetBodyId", "bodies", where, false, true);
            for (const auto* key:{"modalDampingRatio","rayleighAlpha","rayleighBeta","rayleighMass","rayleighStiffness",
                                  "frequencyCutoffHz","freqCutoff","connectionRadius"}) number(object,key,where,0.);
            if (object.contains("dampingType") && (!integer(object.value("dampingType"),0) || object.value("dampingType").toInt()>2))
                issue(where,QStringLiteral("请选择无阻尼、模态阻尼或瑞利阻尼。"));
            idArray(object, "attachPoints", where);
            // The original exporter contains only a materialId, not a material
            // database or tetra mesh. Keep these references/extension data intact;
            // preparing the flexible solve must resolve the actual dependencies.
        } else if (kind == "importedMnfBodies") {
            ref(object, "targetBodyId", "bodies", where, false, true);
            if (object.value("mnfFile").toString().trimmed().isEmpty())
                issue(where, QStringLiteral("需要 MNF 文件路径"));
            for (const auto* key : {"referenceTranslationMm", "referenceEuler321Deg"}) {
                numericArray(object, key, where, 3);
                const auto value = object.value(QLatin1String(key));
                if (value.isArray() && value.toArray().isEmpty())
                    issue(where + QLatin1Char('.') + QLatin1String(key), QStringLiteral("需要三个分量"));
            }
            if (object.contains("jointBindings")) {
                const auto bindings = object.value("jointBindings");
                if (!bindings.isObject()) {
                    issue(where, QStringLiteral("jointBindings 需要为对象"));
                } else {
                    const auto entries = bindings.toObject();
                    for (auto binding = entries.begin(); binding != entries.end(); ++binding) {
                        bool numeric = false;
                        const int joint = binding.key().toInt(&numeric);
                        if (!numeric || binding.key() != QString::number(joint))
                            continue;
                        if (ids.value("joints").contains(joint) && !integer(binding.value(), 0))
                            issue(where, QStringLiteral("无效运动副接口节点号 %1").arg(binding.key()));
                    }
                }
            }
            for (const auto* key:{"modalDampingRatio","rayleighAlpha","rayleighBeta","rayleighMass","rayleighStiffness"})
                number(object,key,where,0.);
            if (object.contains("dampingType") && (!integer(object.value("dampingType"),0) || object.value("dampingType").toInt()>2))
                issue(where,QStringLiteral("请选择无阻尼、模态阻尼或瑞利阻尼。"));
        } else if (kind == "scenarios") {
            positive(object, "endTime", where); positive(object, "stepSize", where); vector(object, "gravity", where);
            enumeration(object,"analysisType",{"Dynamic","Kinematic","Static","PreloadedDynamics","QuasiStatic"},where);
            for(const auto* key:{"staticMaxIterations","staticTolerance","staticConstraintTolerance","staticStepDamping"})positive(object,key,where);
            if(object.value("staticMaxIterations").toDouble(100)>1000||std::floor(object.value("staticMaxIterations").toDouble(100))!=object.value("staticMaxIterations").toDouble(100))
                issue(where,QStringLiteral("staticMaxIterations 必须为 1…1000 的整数"));
            if(object.value("staticStepDamping").toDouble(1)>1)issue(where,QStringLiteral("staticStepDamping 不能大于 1"));
            enumeration(object, "presetMode", {"AUTO", "FAST", "CONTACT", "ROBUST", "HIGH_PRECISION"}, where);
            enumeration(object, "integratorType", {"EULER_IMPLICIT_LINEARIZED", "EULER_IMPLICIT_PROJECTED", "EULER_IMPLICIT",
                "TRAPEZOIDAL", "TRAPEZOIDAL_LINEARIZED", "HHT", "HEUN", "RUNGEKUTTA45", "EULER_EXPLICIT", "LEAPFROG", "NEWMARK", "CUSTOM_INTEGRATOR"}, where);
            enumeration(object, "mnfIntegratorType", {"HHT", "EULER_IMPLICIT_LINEARIZED", "RADAU_IIA5"}, where);
            positive(object, "mnfMaxInternalStep", where);
            NativeOutputSchedule schedule;
            QString scheduleError;
            if (!schedule.read(object,object["endTime"].toDouble(),object["stepSize"].toDouble(),scheduleError,false))
                issue(where,scheduleError);
            enumeration(object, "independentPositionProjection", {"MASS", "MASS_STIFFNESS"}, where);
            if (object.contains("positionAssemblyIterations")
                && (!integer(object.value("positionAssemblyIterations"), 1) || object.value("positionAssemblyIterations").toInt() > 50))
                issue(where, QStringLiteral("positionAssemblyIterations 必须为 1…50 的整数"));
            enumeration(object, "solverType", {"PSOR", "PSSOR", "PJACOBI", "PMINRES", "BARZILAIBORWEIN", "APGD", "ADDM",
                "SPARSE_LU", "SPARSE_QR", "PARDISO_MKL", "PARDISO_PROJECT", "MUMPS", "GMRES", "MINRES", "BICGSTAB", "CUSTOM_SOLVER"}, where);
            for (const auto* key : {"integratorAlpha", "integratorBeta"}) number(object, key, where);
            for (const auto* key : {"integratorMaxIters", "integratorTol", "solverMaxIters", "solverTolerance"}) positive(object, key, where);
            idArray(object, "trackedMarkerIds", where, "markers");
            if (object.contains("curveRequests") && !object.value("curveRequests").isArray()) issue(where, QStringLiteral("curveRequests 需要数组"));
            for (const auto& request : object.value("curveRequests").toArray()) {
                if (!request.isObject()) issue(where, QStringLiteral("曲线请求必须为对象"));
                else curve(request.toObject(), where + QStringLiteral(".curveRequests"), object);
            }
        } else if (kind == "tensionCables" || kind == "softStops") {
            if (object.contains("markerIId") || object.contains("markerJId")) {
                ref(object, "markerIId", "markers", where, false, true); ref(object, "markerJId", "markers", where, false, true);
            } else bodyPair(object, where, true);
            number(object, "damping", where, 0);
            if (kind == "tensionCables") {
                positive(object, "visualDiameter", where);
                number(object, "stressArea", where, 0.0);
                enumeration(object, "preloadMode", {"FreeLength", "PreloadForce"}, where);
                const QString preloadMode = object.value("preloadMode").toString("FreeLength");
                if (preloadMode == "PreloadForce") {
                    number(object, "preloadForce", where, 0.0, true);
                    number(object, "initialSlack", where, 0.0);
                    positive(object, "freeLength", where, false);
                } else {
                    positive(object, "freeLength", where, true);
                }
                positive(object, "stiffness", where, true);
                number(object, "engagementWidth", where, 0);
            } else {
                nonzeroVector(object, "direction", where, true);
                if (!integer(object.value("directionMode"), 1) || object.value("directionMode").toInt() > 3)
                    issue(where, QStringLiteral("directionMode 必须为 1、2 或 3"));
                if (!integer(object.value("side"), -1) || std::abs(object.value("side").toInt()) != 1)
                    issue(where, QStringLiteral("side 必须为 -1 或 1"));
                number(object, "stopPosition", where, -std::numeric_limits<double>::infinity(), true);
                number(object, "dampingDepth", where, 0);
                const bool usesTable = object.value("hasTable").toBool(!object.value("tableX").toArray().isEmpty());
                if (usesTable) {
                    table(object, "tableX", "tableY", where, true);
                    if (object.value("tableX").toArray().size() < 2) issue(where, QStringLiteral("已选择表格软限位，但没有至少两个表格点"));
                } else { positive(object, "stiffness", where, true); number(object, "exponent", where, 1, true); }
            }
        } else if (kind == "flexibleCables") {
            ref(object, "bodyIId", "bodies", where, true, true);
            ref(object, "bodyJId", "bodies", where, true, true);
            vector(object, "localI", where, true);
            vector(object, "localJ", where, true);
            enumeration(object, "formulation", {"CorotationalBeam", "ANCFCable"}, where);
            enumeration(object, "routeMode", {"Straight", "Arch", "Waypoints"}, where);
            const QString routeMode = object.value("routeMode").toString("Straight");
            if (routeMode == "Arch") {
                number(object, "archHeight", where);
                for (const auto* key:{"archOffsetI","archOffsetMid","archOffsetJ"}) number(object,key,where);
                nonzeroVector(object, "archDirection", where);
            } else if (routeMode == "Waypoints") {
                if (!object.value("waypoints").isArray() || object.value("waypoints").toArray().isEmpty()) {
                    issue(where, QStringLiteral("多控制点走线至少需要 1 个中间路径点"));
                } else {
                    const auto wps = object.value("waypoints").toArray();
                    for (int wi = 0; wi < wps.size(); ++wi) {
                        const auto wp = wps.at(wi).toObject();
                        if (!wps.at(wi).isObject()) {
                            issue(where + QStringLiteral(".waypoints[%1]").arg(wi), QStringLiteral("路径点必须为对象"));
                            continue;
                        }
                        vector(wp, "point", where + QStringLiteral(".waypoints[%1]").arg(wi), true);
                        if (wp.contains("bodyId") && wp.value("bodyId").toInt(-1) >= 0)
                            ref(wp, "bodyId", "bodies", where + QStringLiteral(".waypoints[%1]").arg(wi), true);
                        enumeration(wp, "clampMode", {"Free", "Pinned", "Clamped"}, where + QStringLiteral(".waypoints[%1]").arg(wi));
                    }
                }
            }
            const auto routeIssue = cableRouteIssue(object);
            if (!routeIssue.isEmpty())
                issue(where, routeIssue);
            number(object, "minimumBendRadius", where, 0.0);
            number(object, "routingClearance", where, 0.0);
            number(object, "inspectionDiameter", where, 0.0);
            enumeration(object, "discretizationMode", {"Uniform", "CurvatureAdaptive"}, where);
            if (object.contains("sectionYDirection")) nonzeroVector(object, "sectionYDirection", where);
            int elemCount = 8;
            if (object.contains("elementCount") && (!integer(object.value("elementCount"), 2, &elemCount) || elemCount > 64))
                issue(where + QStringLiteral(".elementCount"), QStringLiteral("离散单元数必须为 2…64 的整数"));
            enumeration(object, "sectionMode", {"Circular", "Rectangular", "DirectRigidity"}, where);
            const QString sectionMode = object.value("sectionMode").toString("Circular");
            if (sectionMode == "Circular") {
                positive(object, "outerDiameter", where, true);
                number(object, "innerDiameter", where, 0.0);
                if (object.value("outerDiameter").isDouble() && object.value("innerDiameter").isDouble()
                    && object.value("innerDiameter").toDouble() >= object.value("outerDiameter").toDouble())
                    issue(where, QStringLiteral("线缆内径必须小于外径"));
                positive(object, "youngModulus", where, true);
                number(object, "poissonRatio", where, 0.0);
                if (object.value("poissonRatio").isDouble() && object.value("poissonRatio").toDouble(0.3) >= 0.5)
                    issue(where, QStringLiteral("泊松比必须小于 0.5"));
                positive(object, "density", where, true);
            } else if (sectionMode == "Rectangular") {
                positive(object, "widthY", where, true);
                positive(object, "thicknessZ", where, true);
                positive(object, "youngModulus", where, true);
                number(object, "poissonRatio", where, 0.0);
                if (object.value("poissonRatio").isDouble() && object.value("poissonRatio").toDouble(0.3) >= 0.5)
                    issue(where, QStringLiteral("泊松比必须小于 0.5"));
                positive(object, "density", where, true);
            } else {
                positive(object, "axialRigidityEA", where, true);
                number(object, "bendingRigidityEIy", where, 0.0, true);
                number(object, "bendingRigidityEIz", where, 0.0, true);
                number(object, "torsionRigidityGJ", where, 0.0);
                positive(object, "massPerLength", where, true);
                positive(object, "visualDiameter", where);
            }
            number(object, "preloadForce", where, 0.0);
            positive(object, "restLengthScale", where);
            enumeration(object, "stretchMode", {"Force", "Scale", "Length"}, where);
            if (object.value("stretchMode")=="Length" || object.contains("referenceLength") || hasCableMaterialStations(object)) {
                FlexibleCableLengths lengths;
                const auto lengthError=flexibleCableLengths(object,lengths);
                if (!lengthError.isEmpty()) issue(where,lengthError);
            }
            enumeration(object, "stressFreeState", {"Straight", "Assembled"}, where);
            const auto startIssue=cableDynamicStartIssue(object);
            if (!startIssue.isEmpty()) issue(where+QStringLiteral(".dynamicStart"),startIssue);
            enumeration(object, "endConditionI", {"Clamped", "Pinned", "Free"}, where);
            enumeration(object, "endConditionJ", {"Clamped", "Pinned", "Free"}, where);
            number(object, "rayleighAlpha", where, 0.0);
            number(object, "rayleighBeta", where, 0.0);
            enumeration(object,"contactMethod",{"Node","Distributed"},where);
            if (object.value("contactEnabled").toBool(false)) {
                positive(object, "contactRadius", where, true);
                if (object.value("contactMethod")=="Distributed") {
                    positive(object,"contactMaxSpacing",where,true);
                    positive(object,"contactLineStiffness",where,true);
                    number(object,"contactLineDamping",where,0.,true);
                } else {
                    positive(object, "contactStiffness", where, true);
                    number(object, "contactDamping", where, 0.0);
                }
                positive(object, "contactDampingDepth", where);
                positive(object, "contactTransitionSpeed", where);
                number(object, "contactFriction", where, 0.0);
                if (object.contains("contactBodyIds")) idArray(object, "contactBodyIds", where, "bodies");
            }
        } else if (kind == "pulleyCables") {
            for (const auto& prefix:{QStringLiteral("winch"),QStringLiteral("endWinch")}) {
                NativeWinchCurve curve;
                enumeration(object,(prefix+"Interpolation").toLatin1().constData(),{"ShapePreserving","CubicSpline","CubicRest","QuinticRest"},where);
                const auto error=curve.configure(object,prefix=="endWinch");
                if (!error.isEmpty()) issue(where+"."+prefix+"Payout",error);
                else if (object.value(prefix+"PayoutEnabled").toBool(false) && curve.empty())
                    issue(where+"."+prefix+"Payout",QStringLiteral("请填写收放曲线或取消按时间收放。"));
            }
            number(object, "stressArea", where, 0.0);
            ref(object, "bodyIId", "bodies", where, true, true);
            ref(object, "bodyJId", "bodies", where, true, true);
            vector(object, "localI", where, true);
            vector(object, "localJ", where, true);
            const auto pulleys = object.value("pulleys").toArray();
            if (!object.value("pulleys").isArray() || pulleys.isEmpty() || pulleys.size() > 16) {
                issue(where + QStringLiteral(".pulleys"), QStringLiteral("滑轮拉索至少需要 1 个、至多 16 个滑轮或导向孔"));
            } else {
                for (int pi = 0; pi < pulleys.size(); ++pi) {
                    const QString pWhere = where + QStringLiteral(".pulleys[%1]").arg(pi);
                    if (!pulleys.at(pi).isObject()) {
                        issue(pWhere, QStringLiteral("滑轮定义必须为对象"));
                        continue;
                    }
                    const auto p = pulleys.at(pi).toObject();
                    ref(p, "bodyId", "bodies", pWhere, true, false);
                    vector(p, "center", pWhere, true);
                    nonzeroVector(p, "axis", pWhere, true);
                    number(p, "radius", pWhere, 0.0, true);
                    if (p.contains("wrapSide") && (!integer(p.value("wrapSide"), -1) || std::abs(p.value("wrapSide").toInt()) != 1))
                        issue(pWhere + QStringLiteral(".wrapSide"), QStringLiteral("绕向 wrapSide 必须为 1 或 -1"));
                    number(p, "frictionCoeff", pWhere, 0.0);
                    number(p, "slipTransitionMmS", pWhere, 0.0);
                    if (p.contains("keepWrap") && !p.value("keepWrap").isBool())
                        issue(pWhere, QStringLiteral("保持包绕须为开关值"));
                }
            }
            enumeration(object, "tensionMode", {"EqualTension", "CapstanFriction"}, where);
                enumeration(object, "axialLaw", {"Linear", "CurrentSpan"}, where);
            enumeration(object, "preloadMode", {"PreloadForce", "FreeLength"}, where);
            if (object.value("preloadMode").toString("PreloadForce") == "PreloadForce") {
                number(object, "preloadForce", where, 0.0, true);
                number(object, "initialSlack", where, 0.0);
                positive(object, "freeLength", where, false);
            } else {
                positive(object, "freeLength", where, true);
            }
            positive(object, "stiffness", where, true);
            number(object, "damping", where, 0.0);
            number(object, "engagementWidth", where, 0.0);
            positive(object, "visualDiameter", where);
        } else if (kind == "hydraulicCylinders") {
            enumeration(object, "mountMode", {"Points", "Joint"}, where, true);
            enumeration(object,"extensionDirection",{"AlongAxis","AgainstAxis"},where);
            const QString mountMode = object.value("mountMode").toString();
            if (mountMode == "Joint") {
                ref(object, "targetJointId", "joints", where, false, true);
                const auto jointType = doc.entity("joints", object.value("targetJointId").toInt(-1)).value("jointType").toString();
                if (!jointType.isEmpty() && jointType != "Translational" && jointType != "Cylindrical")
                    issue(where, QStringLiteral("关联运动副模式需要移动副或柱面副"));
            } else if (mountMode == "Points") {
                bodyPair(object, where, true);
                if (object.value("localI").isObject() && object.value("localJ").isObject()) {
                    const auto pi = object.value("localI").toObject(), pj = object.value("localJ").toObject();
                    const double dx = pi.value("x").toDouble() - pj.value("x").toDouble();
                    const double dy = pi.value("y").toDouble() - pj.value("y").toDouble();
                    const double dz = pi.value("z").toDouble() - pj.value("z").toDouble();
                    if (std::hypot(dx, std::hypot(dy, dz)) <= 1e-6)
                        issue(where, QStringLiteral("液压缸两端安装点不能重合"));
                }
            }
            positive(object, "pistonDiameter", where, true);
            number(object, "rodDiameter", where, 0.0, true);
            if (object.value("pistonDiameter").isDouble() && object.value("rodDiameter").isDouble()
                && object.value("rodDiameter").toDouble() >= object.value("pistonDiameter").toDouble())
                issue(where, QStringLiteral("活塞杆径必须小于缸径"));
            positive(object, "stroke", where, true);
            number(object, "initialStroke", where, 0.0, true);
            if (object.value("stroke").isDouble() && object.value("initialStroke").isDouble()
                && object.value("initialStroke").toDouble() > object.value("stroke").toDouble())
                issue(where, QStringLiteral("初始行程不能超过总行程"));
            positive(object, "deadVolumeA", where);
            positive(object, "deadVolumeB", where);
            number(object, "viscousFriction", where, 0.0);
            number(object, "internalLeakage", where, 0.0);
            enumeration(object, "supplyMode", {"DirectionalValve", "FlowCommand", "ClosedPort", "ExternalCircuit"}, where, true);
            ref(object, "portANodeId", "hydraulicNodes", where, true);
            ref(object, "portBNodeId", "hydraulicNodes", where, true);
            positive(object, "ratedFlowLpm", where);
            positive(object, "ratedPressureDrop", where);
            number(object, "initialPressureA", where, 0.0);
            number(object, "initialPressureB", where, 0.0);
            table(object, "commandTableX", "commandTableY", where);
        } else if (kind == "hydraulicMotors") {
            ref(object, "targetJointId", "joints", where, false, true);
            const auto jointType = doc.entity("joints", object.value("targetJointId").toInt(-1)).value("jointType").toString();
            if (!jointType.isEmpty() && jointType != "Revolute" && jointType != "Cylindrical")
                issue(where, QStringLiteral("液压马达仅支持关联旋转副或圆柱副"));
            positive(object, "displacementCcRev", where, true);
            positive(object, "mechanicalEfficiency", where);
            if (object.value("mechanicalEfficiency").isDouble() && object.value("mechanicalEfficiency").toDouble() > 1.0)
                issue(where, QStringLiteral("机械效率不能大于 1"));
            positive(object, "chamberVolumeA", where);
            positive(object, "chamberVolumeB", where);
            number(object, "viscousDamping", where, 0.0);
            number(object, "internalLeakage", where, 0.0);
            enumeration(object, "supplyMode", {"DirectionalValve", "FlowCommand", "ClosedPort", "ExternalCircuit"}, where, true);
            ref(object, "portANodeId", "hydraulicNodes", where, true);
            ref(object, "portBNodeId", "hydraulicNodes", where, true);
            positive(object, "ratedFlowLpm", where);
            positive(object, "ratedPressureDrop", where);
            number(object, "initialPressureA", where, 0.0);
            number(object, "initialPressureB", where, 0.0);
            table(object, "commandTableX", "commandTableY", where);
        } else if (kind == "hydraulicNodes") {
            enumeration(object, "nodeType", {"Tank", "PressureSource", "Chamber"}, where, true);
            number(object, "pressureMPa", where, 0.0);
            positive(object, "volumeMl", where);
            number(object, "initialPressureMPa", where, 0.0);
            table(object, "pressureTableX", "pressureTableY", where);
        } else if (kind == "hydraulicComponents") {
            enumeration(object, "componentType", {
                "Pump", "FlowSource", "DirectionalValve", "ServoValve",
                "ReliefValve", "PressureReducingValve", "SequenceValve",
                "CheckValve", "ThrottleValve", "Pipe", "Filter",
                "Accumulator", "PortConnection"
            }, where, true);
            for (const auto* nkey : {"inletNodeId", "outletNodeId", "suctionNodeId", "deliveryNodeId",
                                     "portPNodeId", "portTNodeId", "portANodeId", "portBNodeId", "targetNodeId"})
                ref(object, nkey, "hydraulicNodes", where, true);
            const QString ctype = object.value("componentType").toString();
            if (ctype == "Pump") {
                positive(object, "displacementCcRev", where, true);
                positive(object, "volumetricEfficiency", where);
                positive(object, "mechanicalEfficiency", where);
                if (object.value("volumetricEfficiency").toDouble(0.95) > 1.0
                    || object.value("mechanicalEfficiency").toDouble(0.90) > 1.0)
                    issue(where, QStringLiteral("泵容积效率与机械效率不得大于 1"));
                positive(object, "ratedPressureMPa", where);
            } else if (ctype == "DirectionalValve" || ctype == "ServoValve") {
                positive(object, "ratedFlowLpm", where, true);
                positive(object, "ratedPressureDropMPa", where, true);
                enumeration(object, "centerMode", {"ClosedCenter", "TandemUnload", "FloatAB"}, where);
                number(object, "responseTimeMs", where, 0.0);
                if (ctype == "ServoValve") positive(object, "responseTimeMs", where);
                number(object, "underlap", where, 0.0);
                if (object.value("underlap").toDouble(0.0) > 0.5)
                    issue(where, QStringLiteral("阀芯负遮盖比不得超过 0.5"));
            } else if (ctype == "ReliefValve") {
                number(object, "crackingPressureMPa", where, 0.0, true);
                positive(object, "pressureOverrideMPa", where, true);
                positive(object, "ratedFlowLpm", where, true);
            } else if (ctype == "PressureReducingValve") {
                number(object, "regulatedPressureMPa", where, 0.0, true);
                positive(object, "pressureBandMPa", where, true);
                positive(object, "ratedFlowLpm", where, true);
                positive(object, "ratedPressureDropMPa", where, true);
            } else if (ctype == "SequenceValve") {
                number(object, "sequencePressureMPa", where, 0.0, true);
                positive(object, "pressureBandMPa", where, true);
                positive(object, "ratedFlowLpm", where, true);
                positive(object, "ratedPressureDropMPa", where, true);
            } else if (ctype == "CheckValve") {
                number(object, "crackingPressureMPa", where, 0.0, true);
                positive(object, "ratedFlowLpm", where, true);
                positive(object, "ratedPressureDropMPa", where, true);
                if (object.value("ratedPressureDropMPa").isDouble() && object.value("crackingPressureMPa").isDouble()
                    && object.value("ratedPressureDropMPa").toDouble() <= object.value("crackingPressureMPa").toDouble())
                    issue(where, QStringLiteral("单向阀额定压差必须大于开启压力"));
            } else if (ctype == "ThrottleValve") {
                positive(object, "ratedFlowLpm", where, true);
                positive(object, "ratedPressureDropMPa", where, true);
            } else if (ctype == "Pipe") {
                positive(object, "lengthMm", where, true);
                positive(object, "diameterMm", where, true);
                number(object, "localLossCoeff", where, 0.0);
            } else if (ctype == "Filter") {
                positive(object, "ratedFlowLpm", where, true);
                positive(object, "cleanPressureDropMPa", where, true);
                number(object, "foulingFactor", where, 1.0);
            } else if (ctype == "Accumulator") {
                positive(object, "prechargePressureMPa", where, true);
                positive(object, "gasVolumeL", where, true);
                number(object, "polytropicGamma", where, 1.0);
                if (object.value("polytropicGamma").toDouble(1.3) > 2.0)
                    issue(where, QStringLiteral("多变指数应在 1.0…2.0 之间"));
            } else if (ctype == "PortConnection") {
                enumeration(object, "actuatorType", {"Cylinder", "Motor"}, where, true);
                enumeration(object, "actuatorPort", {"A", "B"}, where, true);
                if (object.value("actuatorType").toString("Cylinder") == "Motor")
                    ref(object, "actuatorId", "hydraulicMotors", where, true);
                else
                    ref(object, "actuatorId", "hydraulicCylinders", where, true);
                positive(object, "conductanceLpm", where);
            }
            table(object, "commandTableX", "commandTableY", where);
        } else if (kind == "powerSupplies") {
            positive(object, "nominalVoltage", where, true);
            positive(object, "internalResistance", where, true);
            positive(object, "capacitanceMf", where, true);
            positive(object, "maxCurrent", where, true);
            number(object, "chopperVoltage", where, 0.0);
            positive(object, "chopperResistance", where);
            table(object, "voltageTableX", "voltageTableY", where);
        } else if (kind == "inverters") {
            ref(object, "supplyId", "powerSupplies", where, true);
            positive(object, "nominalBusVoltage", where, true);
            enumeration(object, "controlMode", {"DutyCommand", "CurrentClosedLoop", "SpeedClosedLoop", "PositionClosedLoop"}, where, true);
            positive(object, "efficiency", where, true);
            if (object.value("efficiency").isDouble() && object.value("efficiency").toDouble() > 1.0)
                issue(where, QStringLiteral("逆变器效率不能大于 1"));
            positive(object, "maxCurrent", where, true);
            for (const auto* g : {"kpPosition", "kpSpeed", "kiSpeed", "kpCurrent"}) number(object, g, where, 0.0);
            table(object, "commandTableX", "commandTableY", where);
        } else if (kind == "electricMotors") {
            ref(object, "targetJointId", "joints", where, false, true);
            const auto jointType = doc.entity("joints", object.value("targetJointId").toInt(-1)).value("jointType").toString();
            if (!jointType.isEmpty() && jointType != "Revolute" && jointType != "Cylindrical")
                issue(where, QStringLiteral("电机仅支持关联旋转副或圆柱副"));
            positive(object, "resistance", where, true);
            number(object, "inductanceMh", where, 0.0, true);
            positive(object, "torqueConstant", where, true);
            number(object, "backEmfConstant", where, 0.0, true);
            number(object, "gearRatio", where, -1.0e9, true);
            if (std::abs(object.value("gearRatio").toDouble(1.0)) <= 1.0e-9)
                issue(where, QStringLiteral("减速比不能为零"));
            positive(object, "gearEfficiency", where);
            if (object.value("gearEfficiency").toDouble(0.96) > 1.0)
                issue(where, QStringLiteral("传动效率不能大于 1"));
            number(object, "viscousDamping", where, 0.0);
            positive(object, "busVoltage", where);
            positive(object, "maxCurrent", where);
            enumeration(object, "controlMode", {"SpeedClosedLoop", "PositionClosedLoop", "CurrentClosedLoop", "VoltageCommand", "ExternalInverter"}, where, true);
            ref(object, "inverterId", "inverters", where, true);
            for (const auto* g : {"kpPosition", "kpSpeed", "kiSpeed", "kpCurrent"}) number(object, g, where, 0.0);
            table(object, "commandTableX", "commandTableY", where);
        } else if (kind == "ehaActuators" || kind == "emaActuators") {
            enumeration(object, "mountMode", {"Points", "Joint"}, where, true);
            enumeration(object,"extensionDirection",{"AlongAxis","AgainstAxis"},where);
            const QString mountMode = object.value("mountMode").toString();
            if (mountMode == "Joint") {
                ref(object, "targetJointId", "joints", where, false, true);
                const auto jointType = doc.entity("joints", object.value("targetJointId").toInt(-1)).value("jointType").toString();
                if (!jointType.isEmpty() && jointType != "Translational" && jointType != "Cylindrical")
                    issue(where, QStringLiteral("关联运动副模式需要移动副或柱面副"));
            } else if (mountMode == "Points") {
                bodyPair(object, where, true);
                if (object.value("localI").isObject() && object.value("localJ").isObject()) {
                    const auto pi = object.value("localI").toObject(), pj = object.value("localJ").toObject();
                    const double dx = pi.value("x").toDouble() - pj.value("x").toDouble();
                    const double dy = pi.value("y").toDouble() - pj.value("y").toDouble();
                    const double dz = pi.value("z").toDouble() - pj.value("z").toDouble();
                    if (std::hypot(dx, std::hypot(dy, dz)) <= 1e-6)
                        issue(where, QStringLiteral("作动器两端安装点不能重合"));
                }
            }
            positive(object, "stroke", where, true);
            number(object, "initialStroke", where, 0.0, true);
            if (object.value("stroke").isDouble() && object.value("initialStroke").isDouble()
                && object.value("initialStroke").toDouble() > object.value("stroke").toDouble())
                issue(where, QStringLiteral("初始行程不能超过总行程"));
            positive(object, "resistance", where, true);
            positive(object, "torqueConstant", where, true);
            number(object, "backEmfConstant", where, 0.0, true);
            positive(object, "busVoltage", where);
            positive(object, "maxCurrent", where);
            number(object, "viscousFriction", where, 0.0);
            ref(object, "inverterId", "inverters", where, true);
            for (const auto* g : {"kpPosition", "kpSpeed", "kiSpeed", "kpCurrent"}) number(object, g, where, 0.0);
            table(object, "commandTableX", "commandTableY", where);
            if (kind == "ehaActuators") {
                positive(object, "pistonDiameter", where, true);
                number(object, "rodDiameter", where, 0.0, true);
                if (object.value("pistonDiameter").isDouble() && object.value("rodDiameter").isDouble()
                    && object.value("rodDiameter").toDouble() >= object.value("pistonDiameter").toDouble())
                    issue(where, QStringLiteral("EHA 杆径必须小于缸径"));
                positive(object, "deadVolume", where);
                positive(object, "pumpDisplacementCcRev", where, true);
                number(object, "boostPressureMPa", where, 0.0);
                positive(object, "maxReliefPressureMPa", where);
                number(object, "internalLeakage", where, 0.0);
                positive(object, "pumpEfficiency", where);
                if (object.value("pumpEfficiency").toDouble(0.92) > 1.0)
                    issue(where, QStringLiteral("EHA 泵效率不能大于 1"));
                positive(object, "rotorInertia", where);
                enumeration(object, "controlMode", {"PositionServo", "SpeedCommand", "VoltageCommand", "ExternalInverter"}, where, true);
            } else {
                positive(object, "screwLead", where, true);
                positive(object, "gearRatio", where, true);
                number(object, "inductanceMh", where, 0.0);
                positive(object, "mechanicalEfficiency", where);
                if (object.value("mechanicalEfficiency").toDouble(0.90) > 1.0)
                    issue(where, QStringLiteral("EMA 机械效率不能大于 1"));
                enumeration(object, "controlMode", {"PositionServo", "VelocityServo", "VoltageCommand", "ExternalInverter"}, where, true);
            }
        }
    }

    void checkImportedMnfConnections()
    {
        const auto imports = doc.collection("importedMnfBodies");
        QMap<int, QJsonObject> importedByBody;
        for (const auto& entry : imports) {
            const auto definition = entry.toObject();
            if (!definition.value("enabled").toBool(true)) continue;
            const int body = definition.value("targetBodyId").toInt(-1);
            if (!ids.value("bodies").contains(body)) continue;
            if (importedByBody.contains(body))
                issue("importedMnfBodies", QStringLiteral("运动体 %1 重复绑定 MNF").arg(body));
            importedByBody.insert(body, definition.value("jointBindings").toObject());
        }
        if (!importedByBody.isEmpty()) {
            for (const auto& entry : doc.collection("bodies")) {
                const auto body = entry.toObject();
                const int id = body.value("id").toInt(-1);
                if (importedByBody.contains(id) && body.value("isFixed").toBool())
                    issue("importedMnfBodies", QStringLiteral("MNF 的目标运动体 %1 必须为可动运动体").arg(id));
            }
            for (const auto& entry : doc.collection("autoFlexBodies")) {
                const auto autoFlex = entry.toObject();
                const int target = autoFlex.value("targetBodyId").toInt(-1);
                if (importedByBody.contains(target) && autoFlex.value("enabled").toBool(true))
                    issue("importedMnfBodies", QStringLiteral("运动体 %1 同时启用了自动柔性体和 MNF").arg(target));
            }
        }

        bool hasAnalyticContact=false, hasMeshContact=false;
        for (const auto& entry : doc.collection("contacts")) {
            const auto contact = entry.toObject();
            if (!contact.value("enabled").toBool(true)) continue;
            if (isFlexContact(doc,contact)) {
                const auto problem=flexContactIssue(contact);
                if (!problem.isEmpty())
                    issue("contacts",QStringLiteral("接触 %1 %2").arg(contact.value("id").toInt()).arg(problem));
                continue;
            }
            if (contact.contains("analyticContact")) hasAnalyticContact=true;
            else hasMeshContact=true;
        }
        if (hasAnalyticContact && hasMeshContact)
            issue("contacts", QStringLiteral("解析形状与 CAD 或面片接触采用不同的接触力模型，当前求解方案不能同时启用。"));
    }

    void run()
    {
        errors.clear();
        if (!doc.root.value("motionData").isObject()) { issue("motionData", QStringLiteral("缺少原始 Motion 设置对象")); return; }
        const int version=doc.root.value("formatVersion").toInt(1);
        const int required=requiredMotionVersion(doc.root.value("motionData").toObject(),doc.root.value("modelMigration").toObject());
        if (doc.root.contains("formatVersion") && (!integer(doc.root.value("formatVersion"),1) || version>nativeMotionVersion))
            issue("formatVersion",QStringLiteral("无法读取该运动数据格式版本"));
        else if (version<required)
            issue("formatVersion",QStringLiteral("该模型含较新的求解设置或对象，请使用版本 %1 或更高的运动数据").arg(required));
        const auto data = doc.root.value("motionData").toObject();
        int total = 0;
        QSet<int> forceIds;
        for (const auto& v : doc.root.value("aircraftStruts").toArray()) {
            const int id=v.toObject().value("id").toInt(-1);
            if(id<0 || ids["aircraftStruts"].contains(id)) issue("aircraftStruts","油气支柱安装记录重复或无效。");
            ids["aircraftStruts"].insert(id);
        }
        const QStringList forceCollections = {"vectorForces", "scalarForces", "scalarTorques", "threePointForces", "threePointTorques"};
        for (const auto& name : collectionNames()) {
            if (!data.contains(name)) continue;
            if (!data.value(name).isArray()) { issue(name, QStringLiteral("需要对象数组")); continue; }
            const auto items = data.value(name).toArray();
            total += items.size();
            if (total > MaxEntities) { issue(name, QStringLiteral("实体数量超过 100000")); return; }
            for (const auto& item : items) {
                int id;
                if (!item.isObject() || !integer(item.toObject().value("id"), 0, &id)) {
                    issue(name, QStringLiteral("每个对象必须有非负整数 id")); continue;
                }
                if (ids[name].contains(id)) issue(name, QStringLiteral("重复 ID=%1").arg(id));
                ids[name].insert(id);
                if (forceCollections.contains(name)) {
                    if (forceIds.contains(id)) issue(name, QStringLiteral("力元素共用 ID 空间，ID=%1 重复").arg(id));
                    forceIds.insert(id);
                }
            }
        }
        for (const auto& name : collectionNames())
            for (const auto& item : doc.collection(name)) if (item.isObject()) record(name, item.toObject());
        try {
            const auto list=doc.collection("markerLoads");
            const NativeLoadDependencies network(list);
            for (const auto& v:list) network.program(v.toObject()["id"].toInt(-1));
        } catch (const std::exception& ex) {issue("markerLoads",QString::fromUtf8(ex.what()));}
        const auto harness=Harness::issue(doc.collection("flexibleCables"),doc.collection("bodies"));
        if (!harness.isEmpty()) issue("flexibleCables",harness);
        if (data.contains("hydraulicFluid")) {
            if (!data.value("hydraulicFluid").isObject()) {
                issue("hydraulicFluid", QStringLiteral("需要油液参数对象"));
            } else {
                const auto fluid = data.value("hydraulicFluid").toObject();
                positive(fluid, "bulkModulus", "hydraulicFluid");
                positive(fluid, "density", "hydraulicFluid");
                number(fluid, "tankPressure", "hydraulicFluid", 0.0);
                number(fluid, "supplyPressure", "hydraulicFluid", 0.0);
                if (fluid.value("supplyPressure").isDouble() && fluid.value("tankPressure").isDouble()
                    && fluid.value("supplyPressure").toDouble() < fluid.value("tankPressure").toDouble())
                    issue("hydraulicFluid", QStringLiteral("供油压力不能低于油箱回油压力"));
                positive(fluid, "kinematicViscosity", "hydraulicFluid");
            }
        }
        checkImportedMnfConnections();
    }

    const NativeMotionDocument& doc;
    QStringList& errors;
    QMap<QString, QSet<int>> ids;
};

} // namespace

QJsonArray NativeMotionDocument::collection(const QString& name) const
{
    if(name=="aircraftStruts")return root.value(name).toArray();
    return root.value(QStringLiteral("motionData")).toObject().value(name).toArray();
}

QJsonObject NativeMotionDocument::entity(const QString& collectionName, int id) const
{
    for (const auto& value : collection(collectionName)) {
        const auto object = value.toObject();
        if (object.value(QStringLiteral("id")).toInt(-1) == id) return object;
    }
    return {};
}

QString NativeMotionDocument::assetPath(const QString& file) const
{
    if (projectAssetDirectory && projectAssetNames.contains(file))
        return projectAssetDirectory->filePath(file);
    return QDir(baseDirectory).absoluteFilePath(file);
}

bool validateNativeMotionDocument(const NativeMotionDocument& document, QStringList& issues)
{
    Validator(document, issues).run();
    return issues.isEmpty();
}

bool validateNativeMotionDocument(const NativeMotionDocument& document, QString& error)
{
    QStringList issues;
    const bool valid = validateNativeMotionDocument(document, issues);
    error = issues.join(QLatin1Char('\n'));
    return valid;
}

bool extractBalancedJsonSlice(const QByteArray& bytes, int openPos, char openCh, char closeCh, QByteArray& outSlice, int* nextPos = nullptr)
{
    if (openPos < 0 || openPos >= bytes.size() || bytes[openPos] != openCh)
        return false;
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    const char* data = bytes.constData();
    const int n = bytes.size();
    for (int i = openPos; i < n; ++i) {
        const char c = data[i];
        if (inString) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') inString = false;
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == openCh) {
            ++depth;
        } else if (c == closeCh) {
            --depth;
            if (depth == 0) {
                outSlice = bytes.mid(openPos, i - openPos + 1);
                if (nextPos) *nextPos = i + 1;
                return true;
            }
        }
    }
    return false;
}

bool parseOversizedMxMotionTopObject(const QByteArray& bytes, QJsonObject& outTopObj, QString& error)
{
    const auto findTopKeyValueStart = [&](const QByteArray& keyToken) -> int {
        int depth = 0;
        bool inString = false;
        bool escaped = false;
        const char* d = bytes.constData();
        const int n = bytes.size();
        for (int i = 0; i < n; ++i) {
            const char c = d[i];
            if (inString) {
                if (escaped) { escaped = false; continue; }
                if (c == '\\') { escaped = true; continue; }
                if (c == '"') inString = false;
                continue;
            }
            if (c == '"') {
                if (depth == 1 && bytes.mid(i, keyToken.size()) == keyToken) {
                    int p = i + keyToken.size();
                    while (p < n && (d[p] == ' ' || d[p] == '\t' || d[p] == '\r' || d[p] == '\n')) ++p;
                    if (p < n && d[p] == ':') {
                        ++p;
                        while (p < n && (d[p] == ' ' || d[p] == '\t' || d[p] == '\r' || d[p] == '\n')) ++p;
                        return p;
                    }
                }
                inString = true;
            } else if (c == '{' || c == '[') {
                ++depth;
            } else if (c == '}' || c == ']') {
                --depth;
            }
        }
        return -1;
    };

    const int modelPos = findTopKeyValueStart(QByteArrayLiteral("\"model\""));
    QByteArray modelSlice;
    if (modelPos < 0 || !extractBalancedJsonSlice(bytes, modelPos, '{', '}', modelSlice)) {
        error = QStringLiteral("超大 .mxmotion 文件缺少有效的 model 对象。");
        return false;
    }
    QJsonParseError modelErr;
    const QJsonDocument modelDoc = QJsonDocument::fromJson(modelSlice, &modelErr);
    if (modelErr.error != QJsonParseError::NoError || !modelDoc.isObject()) {
        error = QStringLiteral("超大 .mxmotion model 段解析失败：%1").arg(modelErr.errorString());
        return false;
    }

    QJsonArray partsArr;
    const int partsPos = findTopKeyValueStart(QByteArrayLiteral("\"parts\""));
    if (partsPos >= 0 && partsPos < bytes.size() && bytes[partsPos] == '[') {
        const char* d = bytes.constData();
        const int n = bytes.size();
        int cur = partsPos + 1;
        while (cur < n) {
            while (cur < n && (d[cur] == ' ' || d[cur] == '\t' || d[cur] == '\r' || d[cur] == '\n' || d[cur] == ','))
                ++cur;
            if (cur >= n || d[cur] == ']')
                break;
            if (d[cur] != '{')
                break;
            QByteArray elemSlice;
            int nextCur = cur;
            if (!extractBalancedJsonSlice(bytes, cur, '{', '}', elemSlice, &nextCur))
                break;
            const QJsonDocument elemDoc = QJsonDocument::fromJson(elemSlice);
            if (elemDoc.isObject())
                partsArr.append(elemDoc.object());
            cur = nextCur;
        }
    }

    outTopObj = QJsonObject{};
    outTopObj.insert(QStringLiteral("format"), QStringLiteral("mxmotion"));
    outTopObj.insert(QStringLiteral("model"), modelDoc.object());
    if (!partsArr.isEmpty())
        outTopObj.insert(QStringLiteral("parts"), partsArr);
    return true;
}

bool parseNativeMotionDocument(const QByteArray& bytes, NativeMotionDocument& out, QString& error, const QString& baseDirectory)
{
    error.clear();
    if (bytes.size() > MaxDocumentBytes) { error = QStringLiteral("Motion JSON 超过 512 MiB。 "); return false; }
    QJsonParseError parseError;
    const auto parsed = QJsonDocument::fromJson(bytes, &parseError);
    QJsonObject topObj;
    if (parseError.error == QJsonParseError::NoError && parsed.isObject()) {
        topObj = parsed.object();
    } else if (parseError.error == QJsonParseError::DocumentTooLarge && bytes.contains("\"mxmotion\"")) {
        // 突破 Qt5 QJsonDocument 内部 128 MB 二进制树上限，分段解析内嵌大规模几何的 .mxmotion 工程
        if (!parseOversizedMxMotionTopObject(bytes, topObj, error))
            return false;
    } else {
        error = QStringLiteral("Motion JSON 解析失败（字节 %1）：%2").arg(parseError.offset).arg(parseError.errorString()); return false;
    }

    NativeMotionDocument document;
    if (topObj.value(QStringLiteral("format")).toString() == QLatin1String("mxmotion")) {
        const QJsonObject modelObj = topObj.value(QStringLiteral("model")).toObject();
        const QJsonObject nm = modelObj.value(QStringLiteral("nativeMotion")).toObject();
        document.baseDirectory = baseDirectory;
        if (!nm.isEmpty()) {
            document.root = nm.value(QStringLiteral("document")).toObject();
            for (const auto& bv : nm.value(QStringLiteral("bindings")).toArray()) {
                const auto b = bv.toObject();
                const int bodyId = b.value(QStringLiteral("bodyId")).toInt(-1);
                if (bodyId < 0) continue;
                QVector<int> pids;
                for (const auto& pv : b.value(QStringLiteral("partIds")).toArray()) {
                    const int pid = pv.toInt(-1);
                    if (pid > 0) pids.append(pid);
                }
                if (!pids.isEmpty())
                    document.bodyPartBindings.insert(bodyId, pids);
            }
            // 将 nativeMotion.curveRequests 按 scenarioId 回填至对应 scenario（若该方案未自带 curveRequests）
            const QJsonArray nmCurveGroups = nm.value(QStringLiteral("curveRequests")).toArray();
            if (!nmCurveGroups.isEmpty()) {
                QMap<int, QJsonArray> reqByScenario;
                for (const auto& gv : nmCurveGroups) {
                    const QJsonObject go = gv.toObject();
                    const int scId = go.value(QStringLiteral("scenarioId")).toInt(-1);
                    const QJsonArray reqs = go.value(QStringLiteral("requests")).toArray();
                    if (scId >= 0 && !reqs.isEmpty())
                        reqByScenario.insert(scId, reqs);
                }
                if (!reqByScenario.isEmpty()) {
                    QJsonObject md = document.root.value(QStringLiteral("motionData")).toObject();
                    QJsonArray scArr = md.value(QStringLiteral("scenarios")).toArray();
                    bool updated = false;
                    for (int i = 0; i < scArr.size(); ++i) {
                        QJsonObject sc = scArr[i].toObject();
                        const int scId = sc.value(QStringLiteral("id")).toInt(-1);
                        if (sc.value(QStringLiteral("curveRequests")).toArray().isEmpty() && reqByScenario.contains(scId)) {
                            sc.insert(QStringLiteral("curveRequests"), reqByScenario.value(scId));
                            scArr[i] = sc;
                            updated = true;
                        }
                    }
                    if (updated) {
                        md.insert(QStringLiteral("scenarios"), scArr);
                        document.root.insert(QStringLiteral("motionData"), md);
                    }
                }
            }
            const QJsonArray assets = nm.value(QStringLiteral("assets")).toArray();
            if (!assets.isEmpty()) {
                auto assetDir = std::make_shared<QTemporaryDir>();
                if (assetDir->isValid()) {
                    for (const auto& av : assets) {
                        const auto aObj = av.toObject();
                        const QString name = aObj.value(QStringLiteral("name")).toString();
                        if (QFileInfo(name).fileName() != name || name == "." || name == "..") {
                            error = QStringLiteral("内嵌资源名称无效：%1").arg(name);
                            return false;
                        }
                        const QByteArray raw = QByteArray::fromBase64(aObj.value(QStringLiteral("data")).toString().toLatin1());
                        if (!name.isEmpty() && !raw.isEmpty()) {
                            QFile af(assetDir->filePath(name));
                            if (af.open(QIODevice::WriteOnly)) {
                                af.write(raw);
                                af.close();
                                document.projectAssetNames.insert(name);
                            }
                        }
                    }
                    document.projectAssetDirectory = std::move(assetDir);
                }
            }
        } else {
            // v1 纯刚体工程将运动体、运动副、驱动及方案直接保存在 model 中。
            auto toVec3Obj = [](const QJsonValue& v, double fx, double fy, double fz, double scale = 1.0) -> QJsonObject {
                if (v.isArray()) {
                    const QJsonArray a = v.toArray();
                    if (a.size() >= 3) {
                        return QJsonObject{
                            {QStringLiteral("x"), a[0].toDouble(fx) * scale},
                            {QStringLiteral("y"), a[1].toDouble(fy) * scale},
                            {QStringLiteral("z"), a[2].toDouble(fz) * scale}
                        };
                    }
                } else if (v.isObject()) {
                    const QJsonObject o = v.toObject();
                    return QJsonObject{
                        {QStringLiteral("x"), o.value(QStringLiteral("x")).toDouble(fx) * scale},
                        {QStringLiteral("y"), o.value(QStringLiteral("y")).toDouble(fy) * scale},
                        {QStringLiteral("z"), o.value(QStringLiteral("z")).toDouble(fz) * scale}
                    };
                }
                return QJsonObject{{QStringLiteral("x"), fx}, {QStringLiteral("y"), fy}, {QStringLiteral("z"), fz}};
            };

            QJsonArray outBodies;
            for (const auto& bv : modelObj.value(QStringLiteral("bodies")).toArray()) {
                const QJsonObject b = bv.toObject();
                const int bid = b.value(QStringLiteral("id")).toInt(-1);
                if (bid < 0) continue;
                const int pid = b.value(QStringLiteral("partId")).toInt(-1);
                const bool hasCom = (b.value(QStringLiteral("centerMm")).isArray() && b.value(QStringLiteral("centerMm")).toArray().size() >= 3)
                                 || b.value(QStringLiteral("centerOfMass")).isObject();
                const QJsonArray inerKgM2 = b.value(QStringLiteral("inertiaKgM2")).toArray();
                const QJsonArray inerMm2  = b.value(QStringLiteral("inertia")).toArray();
                const bool hasIner = (inerKgM2.size() == 6) || (inerMm2.size() == 6);

                QJsonObject ob;
                ob[QStringLiteral("id")] = bid;
                ob[QStringLiteral("name")] = b.value(QStringLiteral("name")).toString(QStringLiteral("构件_%1").arg(bid));
                ob[QStringLiteral("isFixed")] = b.contains(QStringLiteral("fixed"))
                    ? b.value(QStringLiteral("fixed")).toBool(false)
                    : b.value(QStringLiteral("isFixed")).toBool(false);
                ob[QStringLiteral("mass")] = b.contains(QStringLiteral("massKg"))
                    ? b.value(QStringLiteral("massKg")).toDouble(0.0)
                    : b.value(QStringLiteral("mass")).toDouble(0.0);
                if (b.contains(QStringLiteral("densityKgM3")))
                    ob[QStringLiteral("density")] = b.value(QStringLiteral("densityKgM3")).toDouble(7850.0) * 1.0e-9;
                ob[QStringLiteral("isCustomMassProps")] = (hasCom && hasIner);
                ob[QStringLiteral("useCustomMass")] = (hasCom && hasIner);
                ob[QStringLiteral("centerOfMass")] = b.contains(QStringLiteral("centerMm"))
                    ? toVec3Obj(b.value(QStringLiteral("centerMm")), 0.0, 0.0, 0.0)
                    : toVec3Obj(b.value(QStringLiteral("centerOfMass")), 0.0, 0.0, 0.0);
                if (inerKgM2.size() == 6) {
                    QJsonArray ia;
                    for (int k = 0; k < 6; ++k) ia.append(inerKgM2[k].toDouble() * 1.0e6);
                    ob[QStringLiteral("inertia")] = ia;
                } else if (inerMm2.size() == 6) {
                    ob[QStringLiteral("inertia")] = inerMm2;
                }
                if (pid > 0) {
                    ob[QStringLiteral("geoEntityIds")] = QJsonArray{pid};
                    document.bodyPartBindings.insert(bid, QVector<int>{pid});
                }
                outBodies.append(ob);
            }

            QSet<int> translationalJointIds;
            QJsonArray outJoints;
            for (const auto& jv : modelObj.value(QStringLiteral("joints")).toArray()) {
                const QJsonObject j = jv.toObject();
                const int jid = j.value(QStringLiteral("id")).toInt(-1);
                if (jid < 0) continue;
                const QString rawKind = j.value(QStringLiteral("kind")).toString(j.value(QStringLiteral("jointType")).toString()).trimmed().toLower();
                QString mappedType = QStringLiteral("Revolute");
                if (rawKind == QLatin1String("translational") || rawKind == QLatin1String("prismatic")) {
                    mappedType = QStringLiteral("Translational");
                    translationalJointIds.insert(jid);
                } else if (rawKind == QLatin1String("cylindrical")) mappedType = QStringLiteral("Cylindrical");
                else if (rawKind == QLatin1String("spherical"))     mappedType = QStringLiteral("Spherical");
                else if (rawKind == QLatin1String("universal"))     mappedType = QStringLiteral("Universal");
                else if (rawKind == QLatin1String("planar"))        mappedType = QStringLiteral("Planar");
                else if (rawKind == QLatin1String("fixed"))         mappedType = QStringLiteral("Fixed");

                const int actionId = j.contains(QStringLiteral("movingBodyId"))
                    ? j.value(QStringLiteral("movingBodyId")).toInt(-1)
                    : j.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int rawBase = j.value(QStringLiteral("baseBodyId")).toInt(-1);

                QJsonObject oj;
                oj[QStringLiteral("id")] = jid;
                oj[QStringLiteral("name")] = j.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid));
                oj[QStringLiteral("jointType")] = mappedType;
                oj[QStringLiteral("actionBodyId")] = actionId;
                oj[QStringLiteral("baseBodyId")] = (rawBase <= 0) ? -1 : rawBase;
                oj[QStringLiteral("origin")] = j.contains(QStringLiteral("originMm"))
                    ? toVec3Obj(j.value(QStringLiteral("originMm")), 0.0, 0.0, 0.0)
                    : toVec3Obj(j.value(QStringLiteral("origin")), 0.0, 0.0, 0.0);
                oj[QStringLiteral("axis")] = toVec3Obj(j.value(QStringLiteral("axis")), 0.0, 0.0, 1.0);
                outJoints.append(oj);
            }

            QJsonArray outDrives;
            for (const auto& dv : modelObj.value(QStringLiteral("drives")).toArray()) {
                const QJsonObject d = dv.toObject();
                const int did = d.value(QStringLiteral("id")).toInt(-1);
                const int jid = d.contains(QStringLiteral("jointId"))
                    ? d.value(QStringLiteral("jointId")).toInt(-1)
                    : d.value(QStringLiteral("targetJointId")).toInt(-1);
                if (did < 0 || jid < 0) continue;
                const QString rawKind = d.value(QStringLiteral("kind")).toString(d.value(QStringLiteral("controlMode")).toString()).trimmed().toLower();
                QString ctrlMode = QStringLiteral("Velocity");
                if (rawKind == QLatin1String("position") || rawKind == QLatin1String("displacement") || rawKind == QLatin1String("angle"))
                    ctrlMode = QStringLiteral("Position");
                else if (rawKind == QLatin1String("acceleration"))
                    ctrlMode = QStringLiteral("Acceleration");
                else if (rawKind == QLatin1String("torque"))
                    ctrlMode = QStringLiteral("Torque");
                else if (rawKind == QLatin1String("force"))
                    ctrlMode = QStringLiteral("Force");

                const double val = d.contains(QStringLiteral("value"))
                    ? d.value(QStringLiteral("value")).toDouble(0.0)
                    : d.value(QStringLiteral("constantValue")).toDouble(0.0);
                const bool isTrans = translationalJointIds.contains(jid);

                QJsonObject od;
                od[QStringLiteral("id")] = did;
                od[QStringLiteral("name")] = d.value(QStringLiteral("name")).toString(QStringLiteral("驱动_%1").arg(did));
                od[QStringLiteral("enabled")] = d.value(QStringLiteral("enabled")).toBool(true);
                od[QStringLiteral("driveType")] = QStringLiteral("JointDrive");
                od[QStringLiteral("targetType")] = QStringLiteral("Joint");
                od[QStringLiteral("targetJointId")] = jid;
                od[QStringLiteral("motionType")] = isTrans ? QStringLiteral("Translation") : QStringLiteral("Rotation");
                od[QStringLiteral("controlMode")] = ctrlMode;
                od[QStringLiteral("inputMode")] = QStringLiteral("Constant");
                od[QStringLiteral("constantValue")] = val;
                od[QStringLiteral("expression")] = QString::number(val, 'g', 15);
                outDrives.append(od);
            }

            QJsonArray outScenarios;
            for (const auto& sv : modelObj.value(QStringLiteral("scenarios")).toArray()) {
                const QJsonObject s = sv.toObject();
                QJsonObject os;
                os[QStringLiteral("id")] = s.value(QStringLiteral("id")).toInt(outScenarios.size());
                os[QStringLiteral("name")] = s.value(QStringLiteral("name")).toString(QStringLiteral("动力学方案"));
                os[QStringLiteral("analysisType")] = s.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic"));
                os[QStringLiteral("endTime")] = s.contains(QStringLiteral("duration"))
                    ? s.value(QStringLiteral("duration")).toDouble(1.0)
                    : s.value(QStringLiteral("endTime")).toDouble(1.0);
                os[QStringLiteral("stepSize")] = s.contains(QStringLiteral("step"))
                    ? s.value(QStringLiteral("step")).toDouble(0.005)
                    : s.value(QStringLiteral("stepSize")).toDouble(0.005);
                os[QStringLiteral("gravity")] = s.contains(QStringLiteral("gravityMS2"))
                    ? toVec3Obj(s.value(QStringLiteral("gravityMS2")), 0.0, 0.0, -9806.65, 1000.0)
                    : toVec3Obj(s.value(QStringLiteral("gravity")), 0.0, 0.0, -9806.65, 1.0);
                os[QStringLiteral("usePreset")] = true;
                if (s.value(QStringLiteral("curveRequests")).isArray()) {
                    QJsonArray mappedReqs;
                    for (const auto& rv : s.value(QStringLiteral("curveRequests")).toArray()) {
                        QJsonObject ro = rv.toObject();
                        if (!ro.contains(QStringLiteral("sourceType"))) {
                            const QString metric = ro.value(QStringLiteral("metric")).toString().trimmed().toLower();
                            if (metric == QLatin1String("joint_coordinate")) {
                                ro[QStringLiteral("sourceType")] = QStringLiteral("joints");
                                ro[QStringLiteral("variable")]   = QStringLiteral("Coordinate");
                            } else if (metric == QLatin1String("joint_speed")) {
                                ro[QStringLiteral("sourceType")] = QStringLiteral("joints");
                                ro[QStringLiteral("variable")]   = QStringLiteral("Speed");
                            } else if (metric == QLatin1String("body_position")) {
                                ro[QStringLiteral("sourceType")] = QStringLiteral("bodies");
                                ro[QStringLiteral("variable")]   = QStringLiteral("Position");
                            } else if (metric == QLatin1String("body_displacement")) {
                                ro[QStringLiteral("sourceType")] = QStringLiteral("bodies");
                                ro[QStringLiteral("variable")]   = QStringLiteral("Displacement");
                            } else if (metric == QLatin1String("body_velocity")) {
                                ro[QStringLiteral("sourceType")] = QStringLiteral("bodies");
                                ro[QStringLiteral("variable")]   = QStringLiteral("Velocity");
                            } else if (metric == QLatin1String("body_acceleration")) {
                                ro[QStringLiteral("sourceType")] = QStringLiteral("bodies");
                                ro[QStringLiteral("variable")]   = QStringLiteral("Acceleration");
                            }
                        }
                        if (!ro.contains(QStringLiteral("requestId")) && ro.contains(QStringLiteral("id")))
                            ro[QStringLiteral("requestId")] = ro.value(QStringLiteral("id"));
                        if (!ro.contains(QStringLiteral("requestName")) && ro.contains(QStringLiteral("name")))
                            ro[QStringLiteral("requestName")] = ro.value(QStringLiteral("name"));
                        if (ro.contains(QStringLiteral("sourceType")))
                            mappedReqs.append(ro);
                    }
                    os[QStringLiteral("curveRequests")] = mappedReqs;
                }
                outScenarios.append(os);
            }

            QJsonObject md;
            md[QStringLiteral("bodies")] = outBodies;
            md[QStringLiteral("joints")] = outJoints;
            md[QStringLiteral("drives")] = outDrives;
            md[QStringLiteral("scenarios")] = outScenarios;
            document.root = QJsonObject{
                {QStringLiteral("formatVersion"), 1},
                {QStringLiteral("motionData"), md}
            };
        }
        const QJsonArray mxParts = topObj.value(QStringLiteral("parts")).toArray();
        if (!mxParts.isEmpty())
            document.root.insert(QStringLiteral("_mxmotionParts"), mxParts);
    } else {
        document.root = topObj;
        document.baseDirectory = baseDirectory;
    }

    if (document.bodyPartBindings.isEmpty()) {
        const QJsonObject gx = document.root.value(QStringLiteral("geometryExchange")).toObject();
        document.stepInstanceBindings = gx.value("instanceOrder")=="step";
        for (const auto& bv : gx.value(QStringLiteral("bindings")).toArray()) {
            const auto b = bv.toObject();
            const int bodyId = b.value(QStringLiteral("bodyId")).toInt(-1);
            if (bodyId < 0) continue;
            QVector<int> pids;
            for (const auto& pv : b.value(QStringLiteral("partIds")).toArray()) {
                const int pid = pv.toInt(-1);
                if (pid > 0) pids.append(pid);
            }
            // 实例绑定表示零件集合，与管理器的升序遍历保持一致，避免相同绑定被误判为另一版装配。
            if(document.stepInstanceBindings) std::sort(pids.begin(),pids.end());
            if (!pids.isEmpty())
                document.bodyPartBindings.insert(bodyId, pids);
        }
    }

    migrateActionCurveReferences(document);
    if (!NativeMnfAssets::restore(document,error)) return false;
    if (!validateNativeMotionDocument(document, error)) return false;
    out = std::move(document);
    return true;
}

bool readNativeMotionDocument(const QString& path, NativeMotionDocument& out, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error = QStringLiteral("无法读取 Motion JSON：%1").arg(file.errorString()); return false; }
    if (file.size() > MaxDocumentBytes) { error = QStringLiteral("Motion JSON 超过 512 MiB。"); return false; }
    return parseNativeMotionDocument(file.readAll(), out, error, QFileInfo(path).absolutePath());
}

bool writeNativeMotionDocument(const QString& path, const NativeMotionDocument& document, QString& error,
                               bool copyExchangeAssets)
{
    if (!validateNativeMotionDocument(document, error)) return false;
    auto root = document.root;
    std::unique_ptr<QTemporaryDir> exportedAssets;
    if (copyExchangeAssets || !document.projectAssetNames.isEmpty()) {
        const QDir parent(QFileInfo(path).absolutePath());
        const QDir canonicalParent(parent.canonicalPath());
        QMap<QString, QString> attached;
        auto motion = root.value("motionData").toObject();
        const auto rewrite = [&](const QString& collection, const QString& field, const QString& extension) {
            const auto source = motion.value(collection);
            if (!source.isArray()) return true;
            auto definitions = source.toArray();
            for (int row = 0; row < definitions.size(); ++row) {
                auto definition = definitions.at(row).toObject();
                const auto reference = definition.value(field).toString();
                if (collection == "importedMnfBodies" && NativeMnfAssets::contains(root,reference)) continue;
                const bool packed = collection == "importedMnfBodies" && document.projectAssetNames.contains(reference);
                if (reference.isEmpty() || (!packed && !copyExchangeAssets)) continue;
                const QFileInfo input(document.assetPath(reference));
                const auto sourcePath = input.canonicalFilePath();
                if (!input.isFile() || sourcePath.isEmpty()) {
                    error = QStringLiteral("找不到运动数据附件：%1").arg(input.absoluteFilePath());
                    return false;
                }
                const auto existingRelative = canonicalParent.relativeFilePath(sourcePath);
                QString relative;
                if (!packed && QDir::isRelativePath(existingRelative) && !existingRelative.startsWith("../")) {
                    relative = existingRelative;
                } else {
                    const auto key = sourcePath + '|' + extension;
                    relative = attached.value(key);
                    if (relative.isEmpty()) {
                        if (!exportedAssets) {
                            exportedAssets = std::make_unique<QTemporaryDir>(parent.filePath("mxmotion-assets-XXXXXX"));
                            if (!exportedAssets->isValid()) {
                                error = QStringLiteral("无法创建运动数据附件目录：%1").arg(exportedAssets->errorString());
                                return false;
                            }
                        }
                        const auto filename = QStringLiteral("asset-%1.%2").arg(attached.size() + 1).arg(extension);
                        if (!QFile::copy(sourcePath, exportedAssets->filePath(filename))) {
                            error = QStringLiteral("无法导出运动数据附件：%1").arg(input.fileName());
                            return false;
                        }
                        relative = QFileInfo(exportedAssets->path()).fileName() + '/' + filename;
                        attached.insert(key, relative);
                    }
                }
                definition[field] = relative;
                definitions[row] = definition;
            }
            motion[collection] = definitions;
            return true;
        };
        if (!rewrite("importedMnfBodies", "mnfFile", "mnf")
            || !rewrite("autoFlexBodies", "meshFile", "vol")) return false;
        root["motionData"] = motion;
    }
    const auto bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (bytes.size() > MaxDocumentBytes) { error = QStringLiteral("Motion JSON 超过 512 MiB。"); return false; }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error = QStringLiteral("保存 Motion JSON 失败：%1").arg(file.errorString()); return false;
    }
    if (exportedAssets) exportedAssets->setAutoRemove(false);
    error.clear();
    return true;
}

} // namespace MotionOcc
