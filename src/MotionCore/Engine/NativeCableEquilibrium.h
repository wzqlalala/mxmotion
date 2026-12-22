#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableRoute.h"
#include <QByteArray>
#include <atomic>
#include <memory>

namespace MotionOcc {

// 单次布线预览的快照。夹具载荷与导出共用求解接受的节点，视口只借用截面网格。
struct CableWeightPreview {
    std::shared_ptr<const NativeCablePolylineSample> shape;
    CableRoute::Review loaded;
    double displacementMm=0.,supportN=0.,weightN=0.,imbalanceN=0.;
    int iterations=0;
    QByteArray nodesCsv;
    QString issue;
    bool ready() const {return shape && issue.isEmpty() && loaded.legalShape();}
};

MX_EXT_MOTION_EXPORT CableWeightPreview previewCableWeight(
    const QJsonObject& row,const CableRoute::Vec& gravityMmS2,int scenarioId,
    const CableRoute::Space* space,const std::atomic_bool* stop=nullptr);
} // namespace MotionOcc
