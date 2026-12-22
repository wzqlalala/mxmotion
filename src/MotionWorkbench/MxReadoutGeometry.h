#pragma once
#include "MotionCore/Engine/RigidMotion.h"
#include "MotionCore/Engine/NativeMotionDocument.h"
#include "RenderBgfx/MxPostOverlayTypes.h"
#include <QHash>

namespace MxMotionUi {

// 区间导出保留求解器精度，直至交给渲染器时才转为单精度。
struct ReadoutGeometry {
    bool anchored=false, ruler=false, force=false;
    MotionOcc::Vector3d a{}, b{}, globalForceN{};
    void project(MxRender::MeasurementLabel& label,double mmPerN) const;
};

class ReadoutGeometryIndex {
public:
    ReadoutGeometryIndex(const MotionOcc::NativeMotionDocument* document,
                         const std::vector<MotionOcc::ResultChannel>& channels);
    ReadoutGeometry resolve(const std::vector<MotionOcc::BodyState>& poses,int frame,
                            const MotionOcc::ResultChannel& channel,int component) const;
private:
    const MotionOcc::NativeMotionDocument* m_document;
    QHash<QString,QHash<int,QHash<QString,const MotionOcc::ResultChannel*>>> m_channels;
};

}
