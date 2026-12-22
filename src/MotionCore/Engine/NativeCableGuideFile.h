#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCableHarness.h"
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace MotionOcc {
namespace Harness {
inline QJsonObject guideSettings(const QJsonObject& guide) {
    QJsonObject f{{"type","MxMotion.CableGuide"},{"version",1},{"mode",guide.value("mode")}};
    if (guide.value("mode")=="Slide") f["axis"]=guide.value("axis");
    return f;
}

inline QString saveGuide(const QString& path,const QJsonObject& guide) {
    const auto settings=guideSettings(guide);
    const auto why=guideIssue(settings);
    if (!why.isEmpty()) return why;
    const auto bytes=QJsonDocument(settings).toJson();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        return QStringLiteral("未能保存夹具设置。")+file.errorString();
    return {};
}
inline QString loadGuide(const QString& path,QJsonObject& settings) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return QStringLiteral("无法读取夹具设置。")+file.errorString();
    if (file.size()>65536) return QStringLiteral("夹具设置应小于 64 KB。");
    const auto obj=QJsonDocument::fromJson(file.readAll()).object();
    if (obj.value("type")!="MxMotion.CableGuide" || obj.value("version").toInt(-1)!=1)
        return QStringLiteral("请选择本软件保存的夹具设置。");
    const auto why=guideIssue(obj);
    if (!why.isEmpty()) return why;
    settings=guideSettings(obj);
    return {};
}
} // namespace Harness
} // namespace MotionOcc
