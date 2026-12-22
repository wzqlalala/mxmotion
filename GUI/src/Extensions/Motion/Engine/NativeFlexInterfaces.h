#pragma once
#include "NativeMotionDocument.h"
#include <QVector3D>

namespace MotionOcc {

struct FlexAttachment {
    int joint=-1;
    int otherBody=-1;
    QString name;
    QString otherName;
    QString type;
    QVector3D point;
    QVector3D axis;
    int suggestedGroup=0; // 表格中从 1 开始编号
    QString note;
};

struct FlexInterfacePlan {
    QVector<FlexAttachment> attachments;
    QVector<QVector3D> centers;
    QJsonArray ports;
    bool needsReview=false;
    QStringList diagnostics;
    QString error;
};

// 明确映射先于网格节点搜索，避免先按重合坐标合并后丢失副到端口的对应关系。
FlexInterfacePlan planFlexInterfaces(const NativeMotionDocument& doc,const QJsonObject& definition);
QString validateInterfaceNodes(const QJsonArray& patches, const std::vector<double>& nodesMm);
} // namespace MotionOcc
