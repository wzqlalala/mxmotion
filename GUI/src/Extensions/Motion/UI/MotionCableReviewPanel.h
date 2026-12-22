#pragma once
#include "MotionCableScene.h"
#include "MotionModelStore.h"
#include "MotionCableBendPanel.h"

namespace MxMotionExt {
class CableReviewPanel final : public CableBendPanel {
public:
    explicit CableReviewPanel(MechMainWindow::FoldSection* parent,
        std::function<void(double,const MotionOcc::RigidResult*)> seek)
        : CableBendPanel(parent,[seek](const MotionOcc::BendSample& target,
                                      const MotionOcc::RigidResult* result,const QString&) {
              seek(target.time,result);
          }) {}

    CableScene::FrameMarks display(const MotionModelRecord* record,int scenario,int scope,
                                  const QSet<int>& ids,int frame,int count,double outputTime,double shownTime) {
        if (!record || ids.isEmpty() || !record->solvedResults.count(scenario)) {clear();return {};}
        const auto& result=record->solvedResults.at(scenario);
        if (!result || frame<0 || frame>=count || result->frames.size()!=size_t(count) ||
            std::abs(result->frames[frame].seconds-outputTime)>1.e-8) {clear();return {};}
        const auto marks=displayBends(record->extDoc,result.get(),scope,ids,frame,shownTime);
        CableScene::FrameMarks out;
        out.violations=marks.violations;
        out.selected=marks.selected;
        return out;
    }
};
} // namespace MxMotionExt
