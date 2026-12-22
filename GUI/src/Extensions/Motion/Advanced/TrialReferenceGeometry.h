#pragma once
#include "MxMotionGeometry.h"
#include <QJsonObject>
#include <QVector3D>

class QWidget;
class QLabel;
class QPushButton;
namespace ModelData {class mModelData;}
namespace MxMotionExt::Trial {
enum class GeometryFile { Step, Table, Stl, Faces, Poses, Info, Contacts };
struct ReferenceGeometry {
    bool envelope=false,smooth=false;
    int reference=-1,body=-1,first=0,last=0;
    QString label;
    MotionOcc::Vector3d at{};
    MxMotionCore::PathOptions fit;
    MxMotionCore::PathGeometry path;
    MxMotionCore::SweepResult sweep;
    const TopoDS_Shape& shape()const{return envelope?sweep.shape:path.shape;}
    QJsonObject summary()const;
    QJsonObject pack()const;
    bool restore(const QJsonObject&,bool makeSolid,QString&);
    bool save(GeometryFile,const QString&,QString&,const MxMotionCore::GeometryProgress& progress={})const;
private:
    bool decode(const QJsonObject&,bool,QString&);
};
bool pathAnchor(const MxGeo::MxAssemblyDocument&,int instance,int dim,int index,bool snap,QVector3D&,QString&);
void previewReference(ModelData::mModelData*,const ReferenceGeometry*,bool wire=false,bool translucent=false,bool markContacts=false);
void refreshReferences(int modelId);
void saveGeometry(QWidget*,QLabel*,const ReferenceGeometry&,GeometryFile);
void addGeometryExports(QPushButton*,bool,std::function<void(GeometryFile)>);
void referencePanel(QWidget* owner,int row=-1);
}
