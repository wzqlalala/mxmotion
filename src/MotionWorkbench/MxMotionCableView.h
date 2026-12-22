#pragma once
#include "RenderBgfx/MxCamera.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace MxMotionUi::CableView {
// 无需变换真实几何。以当前相机的屏幕投影范围取景，只调整视图中心和正交半高。
struct Extent {
    QVector3D x,y,z,low,high;
    bool valid=false;
    explicit Extent(const MxRender::MxCamera& camera) :
        x(camera.rightDir()),y(camera.upDir()),z(camera.forwardDir()) {}
    void add(const QVector3D& p) {
        if (!qIsFinite(p.lengthSquared())) return;
        const QVector3D v(QVector3D::dotProduct(p,x),QVector3D::dotProduct(p,y),QVector3D::dotProduct(p,z));
        if (!valid) {low=high=v;valid=true;return;}
        for (int i=0;i<3;++i) {
            low[i]=std::min(low[i],v[i]);
            high[i]=std::max(high[i],v[i]);
        }
    }
    template<class V> void apply(V* view,float pad) const {
        if (!view || !valid || view->height()<=1 || view->width()<=1) return;
        auto& camera=view->camera();
        if (!camera.isOrthographic()) return;
        const auto d=.5f*(high-low),t=.5f*(high+low);
        const float aspect=float(view->width())/view->height();
        const float h=std::max(d.x()/aspect,d.y());
        if (!qIsFinite(h) || h<=1.e-5f) return;
        camera.setTarget(t.x()*x+t.y()*y+t.z()*z);
        camera.setOrthoHalfHeight(h*pad);
    }
};

template<class V> void scene(V* view) {
    if (!view) return;
    view->fitAll();
    auto& camera=view->camera();
    const auto& b=camera.sceneBounds();
    if (b.isValid()) {
        Extent e(camera);
        for (int i=0;i<8;++i) e.add({(i&1)?b.maxPt.x():b.minPt.x(),
            (i&2)?b.maxPt.y():b.minPt.y(),(i&4)?b.maxPt.z():b.minPt.z()});
        e.apply(view,1.12f);
    }
    view->update();
}
} // namespace MxMotionUi::CableView
