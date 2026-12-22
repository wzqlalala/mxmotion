#pragma once
#include <QSet>
#include "TrialMates.h"
class QListWidget;
class QWidget;
namespace ModelData { class mModelData; }
namespace mxr {class CCSMRendWidget;}
namespace MxMotionExt::Trial {
// 子装配仅引用 STEP 实例。叶项仍沿用工作台部件编号，重复名称和共享实例不按名称去重。
struct AssemblyBranch {
    int parent=0;
    QString title;
    QVector<int> leaves;
};
struct AssemblyStructure {
    QMap<int,AssemblyBranch> branches;
    QMap<int,int> liveToGroup,liveToSlot;
};
AssemblyStructure assemblyStructure(ModelData::mModelData*,const MotionOcc::NativeMotionDocument&);
void fixSelectedParts(bool freeze);
bool selectAssemblyParts(mxr::CCSMRendWidget*,const QSet<int>& liveIds);
void drawPlacement(mxr::CCSMRendWidget*,const QMap<int,int>& slotToLive,
                   QSet<int>& previewed,const MxGeo::Poses&);
QListWidget* placementList(QWidget* owner);
class PartHighlight {
    QSet<int> saved,last;
    bool active=false;
public:
    void set(mxr::CCSMRendWidget* surface,const QSet<int>& next);
    void restore(mxr::CCSMRendWidget* surface);
};
}
