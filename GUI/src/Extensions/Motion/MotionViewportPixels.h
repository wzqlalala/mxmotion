#pragma once
#include <QPoint>
#include <QVector2D>
#include <QWidget>
#include "mxr/basic/Camera.h"

namespace MxMotionExt {

// Qt 事件按逻辑像素报告。投影、深度和几何拾取使用当前相机的物理像素。
// 视口换屏或分数缩放时，横、纵分辨率可能分别取整。按实际绘制范围换算。
struct MotionViewportPixels {
    double xScale=1.,yScale=1.;
    MotionViewportPixels(const QWidget* view,const mxr::CameraState& camera) {
        if(view && view->width()>0 && view->height()>0 && camera.window_width>0 && camera.window_height>0) {
            xScale=double(camera.window_width)/view->width();
            yScale=double(camera.window_height)/view->height();
        }
    }
    QVector2D point(const QPoint& p) const {
        return {float(p.x()*xScale),float(p.y()*yScale)};
    }
};
}
