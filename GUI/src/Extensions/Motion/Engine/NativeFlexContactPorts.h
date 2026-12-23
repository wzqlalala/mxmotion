#pragma once

#include "NativeCableTargets.h"
#include "NativeMotionDocument.h"
#include <cstddef>
#include <stdexcept>

namespace MotionOcc {

// 在自动缩减前核对用户指定的接口。转换到临时模态文件后，独立端口会表现为一个浮动参考体。
inline void validateContactPorts(const NativeMotionDocument& doc, int bodyId, std::size_t count)
{
    if (count <= 1) return;
    auto reject = [bodyId](const QString& object) {
        const auto message = QStringLiteral("%1 的运动体 %2 含多个独立接口。请改用共用参考体，或导入含外表面及节点振型的模态文件。")
                             .arg(object).arg(bodyId);
        throw std::invalid_argument(message.toUtf8().constData());
    };
    for (const auto& item : doc.collection("contacts")) {
        const auto row = item.toObject();
        if (row.value("enabled").toBool(true) &&
            (row.value("actionBodyId").toInt(-1) == bodyId || row.value("baseBodyId").toInt(-1) == bodyId))
            reject(QStringLiteral("接触 %1").arg(row.value("id").toInt(-1)));
    }
    for (const auto& item : doc.collection("flexibleCables")) {
        const auto row = item.toObject();
        if (cableUsesContactBody(row, bodyId))
            reject(QStringLiteral("线缆 %1").arg(row.value("id").toInt(-1)));
    }
}

} // namespace MotionOcc
