#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCableDefaults.h"
#include <QComboBox>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QStandardItemModel>

namespace MxMotionExt::CableStation {
inline const QString manualHint=QStringLiteral("沿未拉伸的线缆从首端 I 量到中夹。指定后，移动夹具或改变单元数时保留该材料点。");
inline const QString fixedHint=QStringLiteral("已指定中夹的材料位置。请先将相应中夹切回按比例分配。");
inline void option(QComboBox* box,const QString& key,bool enabled,const QString& hint) {
    auto* model=box?qobject_cast<QStandardItemModel*>(box->model()):nullptr;
    if (!model) return;
    if (auto* item=model->item(box->findData(key))) {
        if (enabled!=item->isEnabled()) item->setEnabled(enabled);
        if (hint!=item->toolTip()) item->setToolTip(hint);
    }
}
inline void syncChoices(const QJsonObject& row,QComboBox* mode,QComboBox* definition,QComboBox* route) {
    const auto hint=MotionOcc::cableMaterialHint(row);
    mode->setToolTip(hint);
    option(mode,"Fixed",row.value("formulation")!="ANCFCable",hint);
    const bool available=!MotionOcc::hasCableMaterialStations(row);
    for (const auto* k:{"Force","Scale"}) option(definition,k,available,available?QString{}:fixedHint);
    for (const auto* k:{"Straight","Arch"}) option(route,k,available,available?QString{}:fixedHint);
}
inline QString changePosition(QJsonObject& next,int index,double position) {
    auto items=next.value("waypoints").toArray();
    if (index<0 || index>=items.size()) return QStringLiteral("请重新选择中夹。");
    auto p=items.at(index).toObject();
    if (!p.contains("materialStation")) return QStringLiteral("请先改为按原长指定材料位置。");
    p.insert("materialStation",position);
    items.replace(index,p);
    next["waypoints"]=items;
    MotionOcc::FlexibleCableLengths info;
    return MotionOcc::flexibleCableLengths(next,info);
}
inline QString modeChangeHint(const QJsonObject& old,const QJsonObject& next) {
    if (old.value("stretchMode")!="Length" && next.value("stretchMode")=="Length")
        return QStringLiteral("已按原长输入，保留总原长 %1 mm。").arg(next.value("referenceLength").toDouble(),0,'g',10);
    return {};
}
} // namespace MxMotionExt::CableStation
