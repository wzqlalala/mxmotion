#include "MxNativeParameterBinding.h"
#include "NativeMotionTypedPanels.h"
#include "NativePhysicalInput.h"
#include "MxParameterValue.h"
#include "MxParameterMatch.h"
#include <QRegularExpression>
#include <cmath>

namespace MotionOcc {

// 旧参数表将导程简写为 mm，仅对导程字段延续“每转”的含义。
static QString boundUnit(const ThreeDimParamTarget& target,QString unit) {
    unit=unit.trimmed();
    if(target.bindingKey.endsWith(":screwLead") && unit=="mm") return "mm/rev";
    return unit;
}

QVector<ThreeDimParamTarget> collectThreeDimParameterTargets(const NativeMotionDocument& doc)
{
    struct Spec { const char* col; const char* field; const char* cat; const char* cnProp; const char* unit; };
    static const Spec kSpecs[] = {
        {"electricMotors",      "torqueConstant",    "电机与驱动", "转矩常数Kt",   "N·m/A"},
        {"electricMotors",      "resistance", "电机与驱动", "绕组电阻R",    "Ω"},
        {"electricMotors",      "inductanceMh", "电机与驱动", "绕组电感L",    "mH"},
        {"electricMotors",      "maxCurrent",        "电机与驱动", "最大电流", "A"},
        {"electricMotors",      "busVoltage",        "电机与驱动", "母线电压", "V"},
        {"electricMotors",      "gearRatio",         "电机与驱动", "减速比", "1"},
        {"electricMotors",      "rotorInertia",      "电机与驱动", "转子惯量J",    "kg·mm²"},
        {"inverters",           "ratedVoltage",      "电机与驱动", "额定母线电压", "V"},
        {"inverters",           "maxCurrent",        "电机与驱动", "峰值限流",     "A"},
        {"powerSupplies",           "voltage",           "电机与驱动", "电源电压",     "V"},
        {"drives",              "constantValue",     "电机与驱动", "驱动给定幅值", "°/s"},
        {"drives",              "effortLimit",       "电机与驱动", "驱动出力限幅", "N·mm"},
        {"drives",              "powerLimit",        "电机与驱动", "功率上限", "W"},
        {"ehaActuators",        "maxForce",          "液压与阀缸", "EHA最大推力",  "N"},
        {"emaActuators",        "screwLead",         "电机与驱动", "EMA丝杠导程",  "mm/rev"},
        {"emaActuators",        "inductanceMh",      "电机与驱动", "电机相电感",    "mH"},
        {"ehaActuators",        "pumpDisplacementCcRev", "液压与阀缸", "微泵排量", "mL/rev"},
        {"hydraulicComponents", "displacementCcRev", "液压与阀缸", "液压泵排量",   "mL/rev"},
        {"hydraulicMotors",     "displacementCcRev", "液压与阀缸", "液压马达排量", "mL/rev"},
        {"hydraulicCylinders",  "pistonDiameter",    "液压与阀缸", "活塞缸径D",    "mm"},
        {"hydraulicCylinders",  "rodDiameter",       "液压与阀缸", "活塞杆径d",    "mm"},
        {"hydraulicCylinders",  "stroke",            "液压与阀缸", "工作行程S",    "mm"},
        {"hydraulicCylinders",  "initialStroke",     "液压与阀缸", "初始行程", "mm"},
        {"hydraulicCylinders",  "ratedFlowLpm",      "液压与阀缸", "额定流量", "L/min"},
        {"hydraulicCylinders",  "ratedPressureDrop", "液压与阀缸", "额定压降", "MPa"},
        {"hydraulicCylinders",  "viscousFriction",   "液压与阀缸", "黏性摩擦", "N·s/mm"},
        {"hydraulicCylinders",  "internalLeakage",   "液压与阀缸", "内漏系数", "L/min/MPa"},
        {"hydraulicCylinders",  "deadVolumeA",       "液压与阀缸", "A 腔死容积", "mm³"},
        {"hydraulicCylinders",  "deadVolumeB",       "液压与阀缸", "B 腔死容积", "mm³"},
        {"hydraulicCylinders",  "initialPressureA",  "液压与阀缸", "无杆腔初压",   "MPa"},
        {"hydraulicCylinders",  "initialPressureB",  "液压与阀缸", "有杆腔初压",   "MPa"},
        {"hydraulicNodes",      "pressureMPa",       "液压与阀缸", "节点油压",     "MPa"},
        {"hydraulicComponents", "ratedFlowLpm",      "液压与阀缸", "额定流量",     "L/min"},
        {"proportionalValves",  "ratedFlowLpm",      "液压与阀缸", "比例阀流量",   "L/min"},
        {"servoValves",         "ratedFlowLpm",      "液压与阀缸", "伺服阀流量",   "L/min"},
        {"controllers",         "kp",                "控制器增益", "比例增益Kp",   "-"},
        {"controllers",         "ki",                "控制器增益", "积分增益Ki",   "1/s"},
        {"controllers",         "kd",                "控制器增益", "微分增益Kd",   "s"},
        {"controllers",         "targetValue",          "控制器增益", "目标设定值",   "-"},
        {"springs",             "stiffness",         "弹簧与阻尼", "刚度系数K",    "N/mm"},
        {"springs",             "damping",           "弹簧与阻尼", "阻尼系数C",    "N·s/mm"},
        {"springs",             "freeValue",         "弹簧与阻尼", "自由长度/角",  "mm"},
        {"springs",             "preload",           "弹簧与阻尼", "预紧载荷",     "N"},
        {"couplings",           "gearRatio",         "其它",       "传动比i",      "-"},
        {"vectorForces",        "magnitude",         "其它",       "外载荷幅值",   "N"}
    };

    QVector<ThreeDimParamTarget> out;
    for (const auto& sp : kSpecs)
    {
        const QString col = QString::fromLatin1(sp.col);
        const QString fld = QString::fromLatin1(sp.field);
        for (const auto& v : doc.collection(col))
        {
            const QJsonObject o = v.toObject();
            double physical=o.value(fld).toDouble();
            bool exists=o.value(fld).isDouble();
            if(col=="hydraulicComponents" && fld=="displacementCcRev" && o["componentType"]!="Pump") continue;
            if(col=="drives" && fld=="constantValue") {
                const auto expr=o["expression"].toString().trimmed();
                if(!expr.isEmpty()) physical=expr.toDouble(&exists);
                if(!o["driveTableX"].toArray().isEmpty()) continue;
            }
            if(!exists)
                continue;
            const int id = o.value(QStringLiteral("id")).toInt(-1);
            const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("%1_%2").arg(col).arg(id));
            ThreeDimParamTarget t;
            t.bindingKey   = QStringLiteral("%1:%2:%3").arg(col).arg(id).arg(fld);
            t.displayLabel = QStringLiteral("%1 · %2").arg(nm, QString::fromUtf8(sp.cnProp));
            t.category     = QString::fromUtf8(sp.cat);
            t.unit         = QString::fromUtf8(sp.unit);
            t.currentVal   = physical;
            if(t.unit=="-") t.unit="1";
            if(col=="drives") {
                if(fld=="constantValue") t.unit=nativeDriveCommandUnit(o);
                else if(fld=="effortLimit") t.unit=o["motionType"]=="Rotation"?"N·mm":"N";
            }
            if(col=="vectorForces") {
                const auto type=o["loadType"].toString();
                if(type=="Aerodynamic" || o.contains("pressureFace") || o["magnitudeMode"]=="Expression") continue;
                if(type.contains("Torque")) t.unit="N·mm";
            }
            if(col=="springs" && o["springType"]=="Torsional") {
                if(fld=="stiffness") t.unit="N·mm/°";
                if(fld=="damping") t.unit="N·mm·s/°";
                if(fld=="freeValue") t.unit="°";
                if(fld=="preload") t.unit="N·mm";
            }
            if(col=="controllers") {
                const auto u=nativeControllerFeedbackUnit(o,doc);
                const auto y=nativeControllerOutputUnit(o,doc);
                if(u.isEmpty() || u=="未确定" || y.isEmpty()) continue;
                if(fld=="targetValue") t.unit=u;
                else t.unit=y+"/("+u+")"+(fld=="ki"?"/s":fld=="kd"?"·s":"");
            }
            out.push_back(t);
        }
    }
    // 内置和外接伺服采用各自的速度反馈及输出量。逆变器必须唯一绑定后才推测增益。
    for(const QString& kind:QStringList{"electricMotors","inverters","emaActuators","ehaActuators"}) {
        for(const auto& item:doc.collection(kind)) {
            const auto row=item.toObject();
            const int id=row.value("id").toInt(-1);
            if(id<0) continue;
            const auto u=nativeServoUnits(kind,row,doc);
            const auto name=row.value("name").toString(QString("%1_%2").arg(kind).arg(id));
            auto addGain=[&](const QString& field,const QString& label,const QString& unit,double fallback) {
                if(unit.isEmpty()) return;
                const auto key=QString("%1:%2:%3").arg(kind).arg(id).arg(field);
                out.push_back({key,name+" · "+label,"控制器增益",unit,row.value(field).toDouble(fallback)});
            };
            const bool ema=kind=="emaActuators", eha=kind=="ehaActuators";
            addGain("kpPosition","位置环比例",u.kpPosition,ema ? 12. : eha ? 60. : 8.);
            addGain("kpSpeed","速度环比例",u.kpSpeed,ema ? 0.35 : kind=="inverters" ? 0.30 : 0.25);
            addGain("kiSpeed","速度环积分",u.kiSpeed,ema ? 2. : eha ? 3. : 2.5);
            addGain("kpCurrent","电流环比例",u.kpCurrent,kind=="electricMotors" ? 6. : 5.);
        }
    }
    return out;
}


ParameterPreview previewBoundParameter(const ThreeDimParamTarget& target,QString raw,QString sourceUnit)
{
    ParameterPreview p;
    if(target.bindingKey.isEmpty() || target.unit.isEmpty()) {
        p.error="找不到目标或目标不再是常数，请重新绑定。";
        return p;
    }
    const bool legacyLead=target.bindingKey.endsWith(":screwLead") && sourceUnit.trimmed()=="mm";
    sourceUnit=boundUnit(target,sourceUnit);
    const bool infer=sourceUnit.isEmpty() || sourceUnit=="-" || sourceUnit=="—";
    if(infer) sourceUnit=target.unit;
    QString error;
    double input=0., factor=0.;
    if(!convertPhysicalValue(1.,sourceUnit,target.unit,factor)) {
        p.error=QString("%1 不能写入 %2（%3）。请核对单位或改选目标。")
            .arg(sourceUnit,target.displayLabel,target.unit);
        if((sourceUnit=="N·m" || sourceUnit=="N*m" || sourceUnit=="N·mm") && target.unit=="N")
            p.error+="力矩换成力还需要有效力臂。";
        return p;
    }
    if(!parsePhysicalValue(raw.trimmed(),sourceUnit,input,error) || !std::isfinite(input) || !std::isfinite(input*factor)) {
        p.error=QString("“%1”不能作为 %2 输入。%3").arg(raw,sourceUnit,error);
        return p;
    }
    p.value=input*factor;
    p.summary=QString("%1 %2 → %3 %4").arg(QString::number(input,'g',12),sourceUnit,
       QString::number(p.value,'g',12),target.unit);
    if(infer) p.summary+="（未标单位，按目标单位读取）";
    if(legacyLead) p.summary+="（旧导程单位 mm 按每转毫米读取）";
    p.valid=true;
    return p;
}

bool applyParameterImports(NativeMotionDocument& doc,const QJsonArray& imports,QString& error,int* count)
{
    error.clear();
    if(count) *count=0;
    if(imports.isEmpty()) return true;
    QMap<QString,ThreeDimParamTarget> allowed;
    for(const auto& t:collectThreeDimParameterTargets(doc)) allowed.insert(t.bindingKey,t);
    auto data=doc.root["motionData"].toObject();
    QMap<QString,QString> claimed;
    for(const auto& ev:imports) {
        auto entry=ev.toObject();
        const auto pkg=entry["oneDimPackage"].toObject();
        if(!entry.value("enabled").toBool(true) || !entry.value("autoSyncToSolver").toBool(true)
            || !pkg.value("autoSyncToSolver").toBool(true)) continue;
        const auto overrides=pkg.value("parameterOverrides").toObject();
        const auto params=pkg.value("parameters").isArray()?pkg.value("parameters").toArray():entry.value("parameters").toArray();
        QMap<QString,int> counts;
        for(const auto& pv:params)++counts[pv.toObject().value("name").toString().trimmed()];
        for(const auto& pv:params) {
            const auto po=pv.toObject();
            const auto key=ParameterExchange::canonicalKey(po.value("targetBinding").toString(po.value("binding").toString()));
            if(key.isEmpty()) continue;
            const auto name=po.value("name").toString().trimmed();
            const auto title=entry.value("name").toString("一维参数")+" / "+(name.isEmpty()?key:name);
            if(claimed.contains(key)) {
                error=QString("%1 与 %2 同时写入 %3，请保留一个来源。").arg(title,claimed[key],allowed.value(key).displayLabel);
                return false;
            }
            QJsonValue value;
            if(overrides.contains(name) && counts.value(name)>1){
                error=title+"　同名参数无法共用一个覆盖值，请逐行指定。";
                return false;
            }
            if(overrides.contains(name)) value=overrides[name];
            else for(auto field:{"currentValue","value","defaultValue"}) {
                if(po.contains(field)) {value=po.value(field);break;}
            }
            const auto raw=value.isDouble()?QString::number(value.toDouble(),'g',17):value.isBool()?QString::number(value.toBool()?1:0):value.toString();
            const auto result=previewBoundParameter(allowed.value(key),raw,po.value("unit").toString());
            if(!result.valid) {
                error=title+"  "+result.error;
                return false;
            }
            const auto target=allowed.value(key);
            double source=0.;
            const auto unit=boundUnit(target,po.value("unit").toString());
            const QString valueUnit=unit.isEmpty() || unit=="-" || unit=="—"?target.unit:unit;
            auto lo=ParameterExchange::limitText(po.value("minValue"));
            auto hi=ParameterExchange::limitText(po.value("maxValue"));
            QString why;
            if(!convertPhysicalValue(result.value,target.unit,valueUnit,source) || !std::isfinite(source)) {
                error=title+"  无法按源单位换算数值。";
                return false;
            }
            if(!ParameterExchange::checkLimits(source,valueUnit,lo,hi,why)) {
                error=title+"  "+result.summary+"，"+why;
                return false;
            }
            const auto keys=key.split(':');
            auto rows=data.value(keys[0]).toArray();
            for(int i=0;i<rows.size();++i) {
                auto row=rows.at(i).toObject();
                if(row.value("id").toInt(-1)!=keys[1].toInt()) continue;
                row[keys[2]]=result.value;
                if(keys[0]=="drives" && keys[2]=="constantValue")
                    row["expression"]=QString::number(result.value,'g',17);
                rows[i]=row;
                data[keys[0]]=rows;
                claimed[key]=title;
                break;
            }
        }
    }
    if(!claimed.isEmpty()) doc.root["motionData"]=data;
    if(count) *count=claimed.size();
    return true;
}

QString plantChannelUnit(const NativeMotionDocument& doc,const QString& binding)
{
    const auto fields=binding.split(':');
    if(fields.size()!=3) return {};
    bool ok=false;
    const int id=fields[1].toInt(&ok);
    const auto& k=fields[0];
    const auto& v=fields[2];
    const auto row=doc.entity(k,id);
    if(!ok || row.isEmpty() || !row.value("enabled").toBool(true)) return {};
    if(k=="sensors" && v=="Value") return nativeSensorQuantityUnit(row,doc);
    if(k=="drives" && v=="Command") return nativeDriveCommandUnit(row);
    if(k=="controlInputs" && v=="Value") {
        auto unit=row["unit"].toString().trimmed();
        for(const auto& c:doc.collection("controllers")) {
            const auto controller=c.toObject();
            if(controller["targetInputId"].toInt(-1)!=id || !controller["enabled"].toBool(true)) continue;
            const auto feedback=nativeControllerFeedbackUnit(controller,doc);
            if(!unit.isEmpty() && unit!=feedback) {
                double f=0;
                // The control curve is a shared numeric signal. One value must mean the same to every consumer.
                if(!convertPhysicalValue(1.,unit,feedback,f) || std::abs(f-1.)>1e-12) return {};
            }
            unit=feedback;
        }
        return unit.isEmpty()?QStringLiteral("1"):unit;
    }
    if(k=="joints" && (v=="Position" || v=="Velocity")) {
        const auto type=row["jointType"].toString();
        if(type!="Revolute" && type!="Prismatic" && type!="Translational") return {};
        return (type=="Revolute"?QStringLiteral("°"):QStringLiteral("mm"))+(v=="Velocity"?"/s":"");
    }
    if(k=="bodies" && v=="VelocityMag") return "mm/s";
    if(k=="vectorForces" && v=="Command") {
        if(row["loadType"]=="Aerodynamic") return "1";
        if(row.contains("pressureFace")) return "MPa";
        return row["loadType"].toString().contains("Torque")?"N·mm":"N";
    }
    if(v=="Command" && QStringList{"inverters","ehaActuators","emaActuators","electricMotors","hydraulicCylinders",
        "hydraulicMotors","hydraulicNodes","hydraulicComponents","powerSupplies","proportionalValves","servoValves"}.contains(k)) {
        if((k=="hydraulicCylinders" || k=="hydraulicMotors") &&
           (row["supplyMode"]=="ClosedPort" || row["supplyMode"]=="ExternalCircuit")) return {};
        if((k=="electricMotors" || k=="emaActuators" || k=="ehaActuators") && row["controlMode"]=="ExternalInverter")
            return QStringLiteral("未确定");
        const auto unit=nativeCommandUnit(k,row,doc);
        return unit.isEmpty()?QStringLiteral("1"):unit;
    }
    return {};
}

bool convertPlantPort(const NativeMotionDocument& doc,QJsonObject& port,bool input,QString& error)
{
    error.clear();
    const auto key=port["binding"].toString();
    const auto model=plantChannelUnit(doc,key);
    auto external=port["unit"].toString().trimmed();
    const auto name=port["name"].toString().trimmed();
    if(input && model=="未确定" && key.endsWith(":Command") &&
       (key.startsWith("electricMotors:") || key.startsWith("ehaActuators:") || key.startsWith("emaActuators:"))) {
        error=QString("端口 %1 由外接逆变器控制，请选用该逆变器的指令端口。").arg(name);
        return false;
    }
    if(model.isEmpty() || model=="未确定") {
        error=QString("端口 %1 的目标不存在或单位不唯一，请重新绑定。").arg(name);
        return false;
    }
    if(external.isEmpty() || QStringList{"-","cmd","SI","°/mm","deg_or_mm","rate"}.contains(external))
        external=model;
    double factor=0.;
    const auto src=input?external:model;
    const auto dst=input?model:external;
    if(!convertPhysicalValue(1.,src,dst,factor)) {
        error=QString("端口 %1 不能从 %2 换成 %3，请核对量纲。").arg(name,src,dst);
        return false;
    }
    const double gain=port.value("scale").toDouble(1.),bias=port.value("offset").toDouble();
    if(!std::isfinite(factor*gain) || gain==0 || !std::isfinite(bias) ||
       (port.contains("scale") && !port["scale"].isDouble()) || (port.contains("offset") && !port["offset"].isDouble())) {
        error=QString("端口 %1 的缩放必须是非零数，偏移必须是有限数。").arg(name);
        return false;
    }
    port["unit"]=external;
    port["nativeUnit"]=model;
    port["unitFactor"]=factor;
    port["effectiveScale"]=factor*gain;
    port["offset"]=bias;
    port["direction"]=input?"externalToModel":"modelToExternal";
    return true;
}

} // namespace MotionOcc
