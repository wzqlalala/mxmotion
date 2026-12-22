#pragma once
#pragma execution_character_set("utf-8")

#include <QJsonObject>
#include <QVector>
#include <QVector3D>

namespace mxr { class CCSMRendWidget; }
namespace MotionOcc { struct NativeCablePolylineSample; }

namespace MxMotionExt::CableScene {

struct FrameMarks {
    QVector<QVector3D> violations;
    QVector<QVector3D> selected;
};

struct FrameSurface {
    int body = 0;
    const QVector<QVector3D>* nodes = nullptr;
    const QVector<int>* triangles = nullptr;
    const QVector<double>* values = nullptr; // 无此物理量或不在色标范围时传空
    double lower = 0., upper = 0.;
};

// 建模与动画共用截面网格，各视口分别保存可见性和图元。结束回放后恢复安装状态。
bool accepts(const QString& group);
QVector<QVector3D> installedPoints(const QJsonObject& root);
void refresh(mxr::CCSMRendWidget* view, const QJsonObject& root);
void edit(mxr::CCSMRendWidget* view, const QString& group, const QJsonObject& row,const QJsonObject& data);
void focusStation(mxr::CCSMRendWidget* view,const QString& group,int id,int index);
bool canPreviewEdge(mxr::CCSMRendWidget* view,int id);
void previewEdge(mxr::CCSMRendWidget* view,int id,const QVector<QVector3D>& points);
void previewRoute(mxr::CCSMRendWidget* view,int id,const QJsonObject& draft,
                  const QVector<QVector3D>& handles,int active,const QVector<QVector3D>& warning,
                  const MotionOcc::NativeCablePolylineSample* solved,bool envelope=false);
void endEdit(mxr::CCSMRendWidget* view);
void paintFrame(mxr::CCSMRendWidget* view, const QVector<FrameSurface>& frame,
                const unsigned char* rgb, int colors,const FrameMarks& marks={});
void endPlayback(mxr::CCSMRendWidget* view);

} // namespace MxMotionExt::CableScene
