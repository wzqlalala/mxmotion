#pragma once
#pragma execution_character_set("utf-8")

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <cmath>

namespace MotionOcc::CableSectionFile {

// 仅包含一个截面。文件读取端可先读 MaxFileBytes + 1 字节，再交给 decode。
inline constexpr int MaxFileBytes = 16 * 1024;

namespace detail {

enum class Range { Positive, Nonnegative, Poisson };
struct Field {
    const char* key;
    const char* unit;
    double fallback;
    Range range = Range::Positive;
};

// 缺省值只用于旧工程行，取自 NativeMotionCables.cpp 的 computeCableSectionProps。
// 专用文件需要显式写明有效类型的全部数值和单位，检查外径除外。
inline constexpr Field circle[] = {
    {"outerDiameter", "mm", 6.},
    {"innerDiameter", "mm", 0., Range::Nonnegative},
    {"youngModulus", "MPa", 2500.},
    {"poissonRatio", "1", .32, Range::Poisson},
    {"density", u8"kg/m³", 1800.}
};
inline constexpr Field rectangle[] = {
    {"widthY", "mm", 10.},
    {"thicknessZ", "mm", 3.},
    {"youngModulus", "MPa", 1500.},
    {"poissonRatio", "1", .32, Range::Poisson},
    {"density", u8"kg/m³", 1800.}
};
inline constexpr Field direct[] = {
    {"axialRigidityEA", "N", 50000.},
    {"bendingRigidityEIy", u8"N·mm²", 180000., Range::Nonnegative},
    {"bendingRigidityEIz", u8"N·mm²", 180000., Range::Nonnegative},
    {"torsionRigidityGJ", u8"N·mm²", 120000., Range::Nonnegative},
    {"massPerLength", "kg/m", .08},
    {"visualDiameter", "mm", 6.},
    {"inspectionDiameter", "mm", 0., Range::Nonnegative}
};

inline QString normalize(const QJsonObject& source, bool row, QJsonObject& result, QJsonObject& units)
{
    const auto modeKey = QStringLiteral("sectionMode");
    const auto mode = source.value(modeKey);
    const auto kind = row && mode.isUndefined() ? QStringLiteral("Circular") : mode.toString();
    result.insert(modeKey, kind);

    const auto read = [&](const auto& fields) -> QString {
        for (const auto& field : fields) {
            const auto key = QString::fromLatin1(field.key);
            const auto value = source.value(key);
            if (value.isUndefined() && !row && key != QStringLiteral("inspectionDiameter"))
                return QStringLiteral("截面缺少必填项 %1。").arg(key);
            if (!value.isUndefined() && !value.isDouble())
                return QStringLiteral("截面参数 %1 必须是数值。").arg(key);

            const double x = value.toDouble(field.fallback);
            if (!std::isfinite(x))
                return QStringLiteral("截面参数 %1 必须是有限数值。").arg(key);
            if (field.range == Range::Poisson && (x < 0. || x >= .5))
                return QStringLiteral("泊松比必须大于等于 0 且小于 0.5。");
            if (field.range == Range::Positive && x <= 0.)
                return QStringLiteral("截面参数 %1 必须大于零。").arg(key);
            if (x < 0.)
                return QStringLiteral("截面参数 %1 不能为负。").arg(key);
            result.insert(key, x);
            units.insert(key, QString::fromUtf8(field.unit));
        }
        return {};
    };

    QString error;
    if (kind == QStringLiteral("Circular")) {
        error = read(circle);
        if (error.isEmpty() && result.value(QStringLiteral("innerDiameter")).toDouble()
                                >= result.value(QStringLiteral("outerDiameter")).toDouble())
            return QStringLiteral("内径必须小于外径。");
    } else if (kind == QStringLiteral("Rectangular")) {
        error = read(rectangle);
    } else if (kind == QStringLiteral("DirectRigidity")) {
        error = read(direct);
    } else {
        return QStringLiteral("缺少有效的截面类型或类型不受支持。");
    }
    if (!error.isEmpty()) return error;
    if (!row) {
        for (auto it = source.constBegin(); it != source.constEnd(); ++it)
            if (!result.contains(it.key()))
                return QStringLiteral("截面包含无关字段 %1。").arg(it.key());
    }
    return {};
}

// Qt 解析 JSON 时会合并重复键。合法文件仅有根对象及两个平铺子对象。
// 保留原文键数以识别转义拼写的重名键，并拦住 Qt 5 接受的非标准转义和小数。
inline int memberCount(const QByteArray& bytes)
{
    int count = 0;
    bool quoted = false;
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (int i = 0; i < bytes.size(); ++i) {
        const char c = bytes.at(i);
        if (quoted && c == '\\') {
            if (++i >= bytes.size() || !QByteArrayLiteral("\"\\/bfnrtu").contains(bytes.at(i))) return -1;
        }
        else if (c == '"') quoted = !quoted;
        else if (!quoted && c == ':') ++count;
        else if (!quoted && c == '.' &&
                 (i == 0 || i+1 >= bytes.size() || !digit(bytes.at(i-1)) || !digit(bytes.at(i+1)))) return -1;
    }
    return count;
}

inline QString format() { return QStringLiteral("MxMotion.CableSection"); }

} // namespace detail

// 只提取当前截面的常数。路径、安装方向、夹具、预张力及表达式元数据不进入文件。
inline QString fromRow(const QJsonObject& row, QJsonObject& section)
{
    QJsonObject result, units;
    const auto error = detail::normalize(row, true, result, units);
    if (error.isEmpty()) section = result;
    return error;
}

inline QString encode(const QJsonObject& section, QByteArray& bytes)
{
    QJsonObject result, units;
    const auto error = detail::normalize(section, false, result, units);
    if (!error.isEmpty()) return error;
    const QJsonObject root{
        {QStringLiteral("format"), detail::format()},
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("units"), units},
        {QStringLiteral("section"), result}
    };
    bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    return {};
}

inline QString decode(const QByteArray& bytes, QJsonObject& section)
{
    if (bytes.size() > MaxFileBytes) return QStringLiteral("截面文件超过 16 KiB。");
    if (bytes.trimmed().isEmpty()) return QStringLiteral("截面文件为空。");
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError)
        return QStringLiteral("截面文件的 JSON 格式有误，字节偏移 %1。").arg(parse.offset);
    const auto root = doc.object();
    if (!doc.isObject() || root.value(QStringLiteral("format")).toString() != detail::format())
        return QStringLiteral("请选择专用的线缆截面文件。");
    if (root.value(QStringLiteral("schemaVersion")).toDouble() != 1.)
        return QStringLiteral("截面文件版本缺失或不受支持。");
    const auto data = root.value(QStringLiteral("section"));
    const auto labels = root.value(QStringLiteral("units"));
    if (root.size() != 4 || !data.isObject() || !labels.isObject())
        return QStringLiteral("截面文件必须且只能包含 format、schemaVersion、units 和 section。");

    const auto source = data.toObject();
    const auto units = labels.toObject();
    QJsonObject result, required;
    const auto error = detail::normalize(source, false, result, required);
    if (!error.isEmpty()) return error;
    const auto diameter = QStringLiteral("inspectionDiameter");
    if (!source.contains(diameter) && !units.contains(diameter)) required.remove(diameter);
    for (auto it = required.constBegin(); it != required.constEnd(); ++it)
        if (units.value(it.key()) != it.value())
            return QStringLiteral("参数 %1 的单位应为 %2。").arg(it.key(), it.value().toString());
    if (units.size() != required.size())
        return QStringLiteral("单位表含有与当前截面无关的字段。");
    const int count = detail::memberCount(bytes);
    if (count < 0) return QStringLiteral("截面文件的转义或小数格式有误。");
    if (count != root.size() + source.size() + units.size())
        return QStringLiteral("截面文件含有重复字段。");
    section = result;
    return {};
}

} // namespace MotionOcc::CableSectionFile
