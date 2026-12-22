#pragma once
#include "MxParameterValue.h"
#include <QJsonArray>
#include <QMap>
#include <QSet>
#include <QUuid>
#include <QXmlStreamWriter>
#include <QXmlStreamReader>
#include <QRegularExpression>

namespace MotionOcc::ParameterExchange {

// FMI 2 的 SimpleType 和 FMI 3 的标量类型可给变量提供缺省单位和范围。
// 实例上显式给出的属性优先。displayUnit 只用于显示，不用于解释 start。
class DeclaredTypes
{
    QMap<QString,QXmlStreamAttributes> definitions;
    QString current;
    bool inTypes=false;
public:
    bool visit(QXmlStreamReader& xml) {
        const auto tag=xml.name();
        if (tag==QLatin1String("TypeDefinitions")) {
            inTypes=xml.isStartElement();
            current.clear();
            return true;
        }
        if (!inTypes) return false;
        if (tag==QLatin1String("SimpleType")) {
            current=xml.isStartElement()?xml.attributes().value("name").toString():QString();
        } else if (xml.isStartElement()) {
            const auto attrs=xml.attributes();
            if (tag==QLatin1String("Real") || tag==QLatin1String("Integer")) {
                if (!current.isEmpty()) definitions.insert(current,attrs);
            } else if (tag==QLatin1String("Float64Type") || tag==QLatin1String("Float32Type")) {
                const QString key=attrs.value("name").toString();
                if (!key.isEmpty()) definitions.insert(key,attrs);
            }
        }
        return true;
    }
    QXmlStreamAttributes resolve(QXmlStreamAttributes attrs) const {
        const auto name=attrs.value("declaredType").toString();
        if (name.isEmpty() || !definitions.contains(name)) return attrs;
        const auto& base=definitions.constFind(name).value();
        for (const auto* field:{"unit","min","max"})
            if (!attrs.hasAttribute(field) && base.hasAttribute(field))
                attrs.append(QLatin1String(field),base.value(field).toString());
        return attrs;
    }
};

// 仅交换参数与端口说明。绑定关系和可编辑的原始表达式由 JSON 工程保存。
inline QByteArray modelDescription(const QJsonObject& deck, QString& why)
{
    why.clear();
    struct Entry {
        QString name, description, role, type, unit, value, lower, upper;
        quint32 reference=0;
        bool assigned=false;
    };
    QVector<Entry> entries;
    QSet<QString> names;
    QSet<quint32> reserved;
    QMap<QString,QJsonObject> units;
    for (const auto& key : {"parameters","inputPorts","outputPorts"}) {
        const bool parameter=QLatin1String(key)=="parameters";
        for (const auto& item:deck.value(key).toArray()) {
            const auto row=item.toObject();
            Entry e;
            e.name=row.value("name").toString().trimmed();
            e.role=parameter?"parameter":QLatin1String(key)=="inputPorts"?"input":"output";
            e.description=row.value("description").toString();
            e.type=row.value(parameter?"valueType":"dataType").toString("Real");
            if (e.type.isEmpty() || e.type=="Float32" || e.type=="Float64") e.type="Real";
            if (e.type=="Int32" || e.type=="Int16" || e.type=="Int8") e.type="Integer";
            if (e.type!="Real" && e.type!="Integer" && e.type!="Boolean" && e.type!="String") {
                why=QStringLiteral("%1 的类型 %2 无法写入此参数表，请另存 JSON。").arg(e.name,e.type);
                return {};
            }
            if (e.name.isEmpty() || names.contains(e.name)) {
                why=e.name.isEmpty()?QStringLiteral("存在空的参数名或端口名。"):
                    QStringLiteral("参数或端口 %1 重名，请检查源文件。").arg(e.name);
                return {};
            }
            names.insert(e.name);
            const auto vr=row.value("valueReference").toVariant().toString().trimmed();
            if (!vr.isEmpty()) {
                e.reference=vr.toUInt(&e.assigned);
                if (!e.assigned || reserved.contains(e.reference)) {
                    why=QStringLiteral("%1 的变量编号 %2 不正确或已被占用。").arg(e.name,vr);
                    return {};
                }
                reserved.insert(e.reference);
            }
            if (e.type=="Real") {
                e.unit=row.value("unit").toString().trimmed();
                if (e.unit=="-" || e.unit=="—") e.unit.clear();
                if (!e.unit.isEmpty()) {
                    // 未参与绑定的外部单位允许只按名称保留，不虚构国际单位换算因子。
                    auto spelling=e.unit;
                    spelling.replace(".",QStringLiteral("·"));
                    if (!units.contains(e.unit)) units.insert(e.unit,physicalUnitDefinition(spelling));
                }
            }
            if (parameter) {
                const auto raw=row.value("currentValue").toVariant().toString();
                e.value=raw.isEmpty() && e.type!="String"?row.value("defaultValue").toVariant().toString():raw;
                if (e.type=="Boolean") {
                    const auto v=e.value.trimmed().toLower();
                    if (v!="true" && v!="false" && v!="0" && v!="1") {
                        why=QStringLiteral("%1 需要布尔值。").arg(e.name);
                        return {};
                    }
                    e.value=v;
                } else if (e.type!="String") {
                    e.lower=limitText(row.value("minValue"));
                    e.upper=limitText(row.value("maxValue"));
                    double value=0.;
                    auto spelling=e.unit;
                    spelling.replace(".",QStringLiteral("·"));
                    if (!number(e.value,spelling,value,why) || !checkLimits(value,spelling,e.lower,e.upper,why)) {
                        why=e.name+QStringLiteral("　")+(why.isEmpty()?QStringLiteral("请输入参数值。"):why);
                        return {};
                    }
                    if (e.type=="Integer") {
                        for (auto* field:{&e.value,&e.lower,&e.upper}) {
                            if (field->isEmpty()) continue;
                            bool ok=false;
                            const int n=field->toInt(&ok);
                            if (!ok) {
                                why=QStringLiteral("%1 的数值及上下限须为整数。").arg(e.name);
                                return {};
                            }
                            *field=QString::number(n);
                        }
                    }
                }
            } else if (e.role=="input") {
                e.value=e.type=="String"?"":e.type=="Boolean"?"false":"0";
            }
            entries.push_back(e);
        }
    }
    if (entries.isEmpty()) {
        why=QStringLiteral("没有可导出的参数或端口。");
        return {};
    }

    QByteArray result;
    QXmlStreamWriter xml(&result);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(2);
    const auto attr=[&](const QString& key,const QString& value) {
        if (!value.isEmpty()) xml.writeAttribute(key,value);
    };
    const QString name=deck.value("modelName").toString().trimmed();
    QString guid=deck.value("guid").toString().trimmed();
    xml.writeStartDocument("1.0");
    xml.writeStartElement("fmiModelDescription");
    attr("fmiVersion","2.0");
    attr("modelName",name.isEmpty()?"MxMotion_1D_Subsystem":name);
    attr("guid",guid.isEmpty()?QUuid::createUuid().toString():guid);
    attr("generationTool",deck.value("generationTool").toString().isEmpty()?"MxSim.Motion":deck.value("generationTool").toString());
    attr("description",deck.value("description").toString());
    xml.writeEmptyElement("CoSimulation");
    const QRegularExpression identifier("^[A-Za-z_][A-Za-z_0-9]*$");
    attr("modelIdentifier",identifier.match(name).hasMatch()?name:"MxMotion_1D_Subsystem");
    if (!units.isEmpty()) {
        xml.writeStartElement("UnitDefinitions");
        for (auto it=units.cbegin();it!=units.cend();++it) {
            xml.writeStartElement("Unit");
            attr("name",it.key());
            const auto& def=it.value();
            if (!def.isEmpty()) {
                xml.writeEmptyElement("BaseUnit");
                for (const auto* symbol:{"kg","m","s","A","rad"})
                    if (def.value(symbol).toInt()) attr(symbol,QString::number(def.value(symbol).toInt()));
                attr("factor",QString::number(def.value("factor").toDouble(),'g',17));
            }
            xml.writeEndElement();
        }
        xml.writeEndElement();
    }
    const double step=deck.value("defaultStepSize").toDouble();
    if (step>0. && std::isfinite(step)) {
        xml.writeEmptyElement("DefaultExperiment");
        attr("startTime","0");attr("stepSize",QString::number(step,'g',17));
    }
    xml.writeStartElement("ModelVariables");
    quint32 next=1;
    QVector<int> outputs;
    for (int i=0;i<entries.size();++i) {
        const auto& e=entries[i];
        if (e.role=="output") outputs.append(i+1);
        if (!e.assigned) while (reserved.contains(next)) ++next;
        xml.writeStartElement("ScalarVariable");
        attr("name",e.name);
        attr("valueReference",QString::number(e.assigned?e.reference:next++));
        attr("causality",e.role);
        attr("variability",e.role=="parameter"?"tunable":e.type=="Real"?"continuous":"discrete");
        attr("description",e.description);
        xml.writeEmptyElement(e.type);
        if (e.role!="output") xml.writeAttribute("start",e.value);
        attr("unit",e.unit);attr("min",e.lower);attr("max",e.upper);
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeStartElement("ModelStructure");
    if (!outputs.isEmpty()) {
        for (const auto* tag:{"Outputs","InitialUnknowns"}) {
            xml.writeStartElement(tag);
            for (int index:outputs) {
                xml.writeEmptyElement("Unknown");
                attr("index",QString::number(index));
            }
            xml.writeEndElement();
        }
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) {
        why=QStringLiteral("参数说明包含不能写入 XML 的字符。");
        return {};
    }
    return result;
}
} // namespace MotionOcc::ParameterExchange
