#pragma once

#include "NativeMotionDocument.h"
#include <cmath>
#include <vector>

namespace MotionOcc {
class NativeMotionSystem;
struct NativeMotionInput;
struct NativeFlexRuntime;
struct RigidResult;

inline bool usesFlexibleBody(const NativeMotionDocument& doc,int body) {
    if (body<0) return false;
    for (const char* group:{"autoFlexBodies","importedMnfBodies"})
        for (const auto& value:doc.collection(QLatin1String(group))) {
            const auto row=value.toObject();
            if (row.value("enabled").toBool(true) && row.value("targetBodyId").toInt(-1)==body) return true;
        }
    return false;
}

inline bool isFlexContact(const NativeMotionDocument& doc,const QJsonObject& row) {
    return usesFlexibleBody(doc,row.value("actionBodyId").toInt(-1))
        || usesFlexibleBody(doc,row.value("baseBodyId").toInt(-1));
}

inline bool hasFlexContact(const NativeMotionDocument& doc) {
    for (const auto& v:doc.collection("contacts")) {
        const auto row=v.toObject();
        if (row.value("enabled").toBool(true) && isFlexContact(doc,row)) return true;
    }
    return false;
}

// 编辑确认与求解前共用相同规则。旧工程未指定采样方式时使用双侧均分。
inline QString flexContactIssue(const QJsonObject& o) {
    const int a=o.value("actionBodyId").toInt(-1), b=o.value("baseBodyId").toInt(-1);
    if (a<0 || b<0 || a==b) return QStringLiteral("请选择两个不同的运动体，固定支承请选有几何的固定体。");
    if (o.contains("analyticContact"))
        return QStringLiteral("柔性接触需要实际外表面，请关闭解析形状。");
    const auto mode=o.value("geometryMode").toString("Auto");
    if (mode!="Auto" && mode!="ExactMesh")
        return QStringLiteral("柔性接触需要实际外表面，请选自动匹配或精确曲面网格。");
    const auto side=o.value("flexSampling").toString("Balanced");
    if (side!="Balanced" && side!="Action" && side!="Base")
        return QStringLiteral("请选择双侧均分、动作侧或基准侧采样。");
    const auto curve=o.value(o.contains("contactCurve") ? "contactCurve" : "contactCurveLaw").toObject();
    if (curve.value("enabled").toBool(false) &&
        (curve.value("stiffnessMode").toString()!="BaseConstant" ||
         curve.value("dampingMode").toString()!="BaseConstant"))
        return QStringLiteral("柔性接触采用幂律刚度和渐入阻尼，请关闭接触曲线或改用常数。");
    for (const char* key:{"stiffness","forceExponent","penetrationDepth","materialDamping","staticFriction","dynamicFriction"}) {
        const auto field=QLatin1String(key);
        if (!o.contains(field)) continue;
        const auto value=o.value(field);
        const double x=value.toDouble();
        const bool positive=field==QLatin1String("stiffness") || field==QLatin1String("forceExponent") || field==QLatin1String("penetrationDepth");
        if (!value.isDouble() || !std::isfinite(x) || (positive?x<=0.:x<0.))
            return positive?QStringLiteral("接触刚度、指数和阻尼渐入深度须为正数。")
                           :QStringLiteral("阻尼与摩擦系数须为非负数。");
    }
    if (o.value("frictionEnabled").toBool(false)) {
        for (const char* key:{"stictionVelocity","frictionVelocity"}) {
            const auto value=o.value(QLatin1String(key));
            if (!value.isUndefined() && (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble()<=0.))
                return QStringLiteral("启用摩擦时，静摩擦速度和动摩擦速度均须为正数。");
        }
    }
    return {};
}

void buildFlexContacts(NativeMotionSystem& system,const NativeMotionInput& input,
                       const std::vector<NativeFlexRuntime>& runtimes);
void appendFlexContactResults(const NativeMotionSystem& system,const NativeMotionInput& input,
                              RigidResult& result);
} // namespace MotionOcc
