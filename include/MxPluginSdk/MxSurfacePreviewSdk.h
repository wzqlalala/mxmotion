#pragma once
#include <QVector>
#include <QVector3D>

namespace MxPluginSdk {
// 可选能力。旧宿主和插件继续使用原主接口，网格预览仅在编辑期间显示。
// 同一横向坐标的点顺序相邻。空数据清除此预览，不影响已导入几何或求解。
class IMxSurfacePreviewHost {
public:
    virtual ~IMxSurfacePreviewHost()=default;
    virtual void previewPanelSurface(int columns,const QVector<QVector3D>& points)=0;
};
}
