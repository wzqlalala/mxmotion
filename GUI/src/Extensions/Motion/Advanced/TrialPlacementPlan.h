#pragma once
#include "TrialAssembly.h"
#include "TrialMates.h"
namespace ModelData {class mModelData;}
namespace MxMotionExt::Trial {
struct PlacementSource {
    MxGeo::MxAssemblyDocument assembly;
    QMap<int,QVector3D> centers;
};
struct PlacementFrame {
    QVector3D center, origin;
    QMatrix4x4 axes;
};
struct PlacementDraft {
    MotionOcc::NativeMotionDocument document;
    MxGeo::Poses deltas,final;
    int followers=0;
};
bool loadPlacementShape(const QString&,const MotionOcc::NativeMotionDocument&,PlacementSource&,QString&);
bool placementFrame(const PlacementSource&,const MotionOcc::NativeMotionDocument&,const QVector<int>&,
                    int frame,PlacementFrame&,QString& issue);
bool placedDocument(const PlacementSource&,const MotionOcc::NativeMotionDocument&,const QVector<int>&,
                    const QMatrix4x4&,PlacementDraft&,QString& issue,bool constrainedDrag=false);
bool relinkPlacement(ModelData::mModelData*,PlacementSource&,PlacementDraft&,QString&);
}
