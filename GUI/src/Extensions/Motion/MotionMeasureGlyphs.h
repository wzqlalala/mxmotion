#pragma once
#include "NativeMotionSolver.h"
#include <QWidget>
#include <glm/vec3.hpp>
#include <QPointer>
#include <memory>

namespace mxr {class CCSMRendWidget;}
namespace MxMotionExt {
struct MeasureMark {
    enum Kind {Ruler,Force,Point} kind=Point;
    QString key,title,unit,text;
    int channel=-1,component=0;
    double value=0;
    glm::dvec3 p{0.},q{0.};
};

// 显示和导出只读取结果快照。箭头表示全局力矢量，尺寸线连接实际测量点。
class MeasureGlyphs final:public QWidget {
public:
    explicit MeasureGlyphs(mxr::CCSMRendWidget*);
    ~MeasureGlyphs() override;
    void setSamples(const MotionOcc::NativeMotionInput&,const MotionOcc::RigidResult&,int frame,QVector<MeasureMark> samples);
    void clearData();
    static bool writeCsv(const QString&,const MotionOcc::NativeMotionInput&,const MotionOcc::RigidResult&,
                         int first,int last,const QVector<MeasureMark>&,QString& error);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    struct State;
    std::unique_ptr<State> state;
};
}