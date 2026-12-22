#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QMap>
#include <QSet>
#include <QString>

namespace MotionOcc::ParameterExchange {

// JSON 的空目标代表已解除。只有未提供映射的参数才参与首次匹配。
struct SourcePolicy {
    bool syncDeclared=false;
    QSet<QString> unbound;
    void read(const QJsonObject& root)
    {
        syncDeclared=root["autoSyncToSolver"].isBool();
        unbound.clear();
        for(const auto& v:root["parameters"].toArray()){
            const auto row=v.toObject();
            const auto key=row.contains("targetBinding")?row["targetBinding"]:row["binding"];
            if(!key.isUndefined() && key.toString().trimmed().isEmpty())
                unbound.insert(row["name"].toString().trimmed());
        }
    }
};

// 当前值、默认值可只提供其一，缺失的默认值取文件原值。空字符串保留给调用方报错。
inline QString scalarText(const QJsonValue& value,const QString& fallback={})
{
    if(value.isDouble()){
        const auto x=value.toDouble();
        auto text=QString::number(x,'g',15);
        if(text.toDouble()!=x)text=QString::number(x,'g',17);
        return text;
    }
    if(value.isBool())return value.toBool()?QStringLiteral("1"):QStringLiteral("0");
    return value.toString(fallback);
}

template<class Row>
void readFields(Row& p,const QJsonObject& row)
{
    const auto single=scalarText(row["value"]);
    p.currentValue=scalarText(row["currentValue"],row.contains("value")?single:scalarText(row["defaultValue"]));
    p.defaultValue=scalarText(row["defaultValue"],row.contains("value")?single:p.currentValue);
    p.unit=row["unit"].toString().trimmed();
    p.minValue=scalarText(row["minValue"]);
    p.maxValue=scalarText(row["maxValue"]);
    p.description=row["description"].toString();
    p.valueReference=scalarText(row["valueReference"]);
}

inline bool hasStoredData(const QJsonObject& row)
{
    const auto pkg=row["oneDimPackage"].toObject();
    // 已删除最后一行时仍保留空数组，重开不能从外部文件恢复已删除的行。
    if(pkg["parameters"].isArray() || pkg["inputPorts"].isArray() ||
       pkg["outputPorts"].isArray() || pkg["portDetails"].isObject())return true;
    return !row["parameters"].toArray().isEmpty() || !row["inputPorts"].toArray().isEmpty() ||
           !row["outputPorts"].toArray().isEmpty() || row["portDetails"].isObject();
}

// 早期工程把带单位的端口放在 portDetails，顶层只保留名字和通道。
inline QJsonValue portRows(const QJsonObject& row,bool output)
{
    const QString key=output?"outputPorts":"inputPorts";
    const QString legacy=output?"outputs":"inputs";
    const auto nested=row["oneDimPackage"].toObject();
    const auto details=nested["portDetails"].toObject();
    if(details[legacy].isArray())return details[legacy];
    if(nested[key].isArray())return nested[key];
    const auto flat=row["portDetails"].toObject();
    if(flat[legacy].isArray())return flat[legacy];
    return row[key];
}

inline QString portName(const QJsonObject& row)
{
    return row["name"].toString(row["portName"].toString()).trimmed();
}

inline QString portChannel(const QJsonObject& row)
{
    return row["binding"].toString(row["motionBinding"].toString(row["motionPort"].toString())).trimmed();
}

// FMI 中未声明 causality 的变量默认为局部变量。内部状态与计算参数不能当作可写输入。
inline bool writableScalar(const QString& causality,const QString& variability,const QString& start)
{
    if(causality!="parameter" && causality!="structuralparameter")return false;
    if(variability!="fixed" && variability!="tunable" && !variability.isEmpty())return false;
    return !start.trimmed().isEmpty();
}

inline bool scalarDeckField(const QString& key)
{
    return key!="autoSyncToSolver" && key!="defaultStepSize" && key!="schemaVersion" &&
           key!="formatVersion" && key!="fmiVersion" && key!="enabled" && key!="id";
}

template<class Rows>
QString newPortName(const Rows& inputs,const Rows& outputs,bool output)
{
    QSet<QString> used;
    for(const auto& p:inputs)used.insert(p.name.trimmed());
    for(const auto& p:outputs)used.insert(p.name.trimmed());
    const auto prefix=output?QStringLiteral("y_"):QStringLiteral("u_");
    for(int i=1;;++i) {
        const QString name=prefix+QString::number(i);
        if(!used.contains(name))return name;
    }
}

} // namespace MotionOcc::ParameterExchange
