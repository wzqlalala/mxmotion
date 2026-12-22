#pragma once
#include "MotionCore/MxMotionCadLinks.h"
#include "UiShell/MxParamWidgets.h"

namespace MxMotionUi {
inline void rememberPickedPoint(QJsonObject& row, const QString& key, const MxGeo::MxAssemblyDocument* assembly,
                                const MotionOcc::NativeMotionDocument& model, MxUi::MxPointPickerWidget* widget,
                                QVector3D direction={}) {
    if (!assembly || !widget) return;
    auto refs=row.value("cadReferences").toObject();
    const auto action=widget->property("mxCadReferenceAction").toInt();
    if (action!=0) {
        widget->setProperty("mxCadReferenceAction",0);
        const auto ref=action<0?QJsonObject{}:MxMotionCore::motionCadReference(*assembly,model,
            widget->lastPickedHit(),widget->coordinate(),direction);
        if (ref.isEmpty()) refs.remove(key);
        else refs[key]=ref;
    } else {
        // 用户单独改了方向时保留点引用，方向改用用户输入。
        auto ref=refs.value(key).toObject();
        if (ref.contains("localAxis") && direction.lengthSquared()>0.000001f) {
            const auto a=ref.value("localAxis").toObject();
            const auto world=assembly->effectiveWorldMatrix(ref.value("nodeId").toInt()).mapVector(
                QVector3D(float(a.value("x").toDouble()),float(a.value("y").toDouble()),float(a.value("z").toDouble()))).normalized();
            if ((world-direction.normalized()).length()>1.e-5f) { ref.remove("localAxis"); refs[key]=ref; }
        }
    }
    if (refs.isEmpty()) row.remove("cadReferences");
    else row["cadReferences"]=refs;
}

inline void rememberPickedFeatures(QJsonObject& row, const QString& key, const MxGeo::MxAssemblyDocument* assembly,
                                   const MotionOcc::NativeMotionDocument& model, const MxUi::MxTopoPickRowWidget* picker) {
    if (!assembly || !picker || picker->hits().empty()) return;
    auto refs=row.value("cadReferences").toObject();
    QJsonArray list;
    for (const auto& hit:picker->hits()) {
        auto ref=MxMotionCore::motionCadReference(*assembly,model,hit,hit.worldHitPoint);
        ref.remove("local");
        if (!ref.isEmpty()) list.append(ref);
    }
    if (!list.isEmpty()) { refs[key]=list; row["cadReferences"]=refs; }
}
} // namespace MxMotionUi
