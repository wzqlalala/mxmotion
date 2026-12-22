#pragma once
#pragma execution_character_set("utf-8")

#include <QComboBox>
#include <QSignalBlocker>
#include "MotionCore/MxFlexStressRecovery.h"
#include "MotionCore/Engine/NativeCableReview.h"
#include "MotionCore/Engine/NativeMotionSolver.h"
#include "MotionCore/Engine/NativeMotionGeometry.h"

namespace MxMotionUi::FlexReview {

using Q=MxMotionCore::FlexDynamicQuantity;
using Evaluators=std::vector<MxMotionCore::MxFlexStressEvaluator>;
using Envelope=MxMotionCore::FlexFieldEnvelope;

// 求解后和读档后，构件名称、材料、承载面积等均以本次结果对应的输入为准。
inline QString name(const MotionOcc::NativeMotionDocument& doc,int body) {
    const auto entity=[&](const QString& group,int id,const QString& type) {
        return doc.entity(group,id).value("name").toString(type+QString::number(id+1));
    };
    if (body<=-30000) return entity("tensionCables",-body-30000,"只拉绳索");
    if (body<=-20000) return entity("pulleyCables",-body-20000,"滑轮拉索");
    if (body<=-10000) return entity("flexibleCables",-body-10000,"柔性线缆");
    return entity("bodies",body,"柔性体");
}

inline void build(const MotionOcc::RigidResult& result,const MotionOcc::NativeMotionInput& input,
                  Evaluators& evaluators,Envelope& envelope) {
    evaluators.clear();
    evaluators.resize(result.flexBodies.size());
    for (size_t i=0;i<result.flexBodies.size();++i) {
        const auto& body=result.flexBodies[i];
        double youngMPa=206000., nu=.30;
        if (body.bodyId>-10000 && input.geometry) {
            for (const auto& geometry:input.geometry->flexBodies) {
                if (geometry.id!=body.flexId && geometry.bodyId!=body.bodyId) continue;
                if (geometry.youngModulus>0.) youngMPa=geometry.youngModulus*.001;
                if (geometry.poissonRatio>-1. && geometry.poissonRatio<.5) nu=geometry.poissonRatio;
                break;
            }
        }
        evaluators[i].build(body,youngMPa,nu,MotionOcc::supportsCableStress(result,body.bodyId,input.document));
        if (body.bodyId<=-10000 && body.bodyId>-20000) evaluators[i].bindCableField(result,body);
    }
    envelope.scan(result,evaluators,Envelope::preferred(result,evaluators,-1,Q::VonMisesStress));
}

inline int group(Q field) {
    const auto n=int(field);
    if (MotionOcc::CableField::Contour::field(n)) return 4;
    if (n<10) return 0;
    if (n<14 || field==Q::NominalTensileStress) return 1;
    return n<20 ? 2 : 3;
}

// 数据少时仅保留一个选择器。结构件按类别选择，避免在一条长列表中查找分量。
inline void populate(QComboBox* category,QComboBox* quantity,const MotionOcc::RigidResult& result,
                     const Evaluators& evaluators,int scope,Q preferred,int selectedGroup=-1) {
    const QSignalBlocker blockGroup(category),blockField(quantity);
    category->clear();
    quantity->clear();
    std::vector<MxMotionCore::FlexQuantityMeta> entries;
    const QStringList groups{"位移","应力","应力分量","应变","线缆"};
    for (const auto& meta:MxMotionCore::allFlexQuantities()) {
        if (!Envelope::available(result,evaluators,scope,meta.quantity)) continue;
        entries.push_back(meta);
        const int key=group(meta.quantity);
        if (category->findData(key)<0) category->addItem(groups.at(key),key);
    }
    if (selectedGroup<0) selectedGroup=group(Envelope::preferred(result,evaluators,scope,preferred));
    category->setCurrentIndex(std::max(0,category->findData(selectedGroup)));
    const bool grouped=entries.size()>6 && category->count()>1;
    if (!grouped) category->clear();
    for (const auto& item:entries) {
        if (grouped && group(item.quantity)!=category->currentData().toInt()) continue;
        const QString text=item.displayName+(item.unit=="-"?QString():QString(" (%1)").arg(item.unit));
        quantity->addItem(text,int(item.quantity));
        quantity->setItemData(quantity->count()-1,text,Qt::ToolTipRole);
    }
    quantity->setCurrentIndex(std::max(0,quantity->findData(int(preferred))));
    quantity->setEnabled(quantity->count()>1);
    quantity->setToolTip(quantity->count()==1
        ? QStringLiteral("当前构件只保存了这一物理量。拉索应力需要在求解前填写承载面积。")
        : QStringLiteral("仅列出当前范围内有数据的物理量。灰色线缆只显示形状，不参与极值统计。"));
}

} // namespace MxMotionUi::FlexReview
