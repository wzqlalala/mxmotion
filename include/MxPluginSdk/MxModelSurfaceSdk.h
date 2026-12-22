#pragma once
#include <QString>
#include <QVector>
#include <QVector3D>

namespace MxPluginSdk {
// 可选持久化适配。二进制工程中的 display 在运动文档中使用独立的根键。
class IMxModelDisplayPersistence {
public:
    virtual ~IMxModelDisplayPersistence() = default;
    virtual QString displayRootKey() const = 0;
};

// 可选模型显示能力，与临时面板预览及求解接口独立。坐标为初始世界坐标，单位毫米。
struct ModelSurface {
    int entityId = -1;
    int bodyId = -1;
    int columns = 0; // 大于零为逐行矩形网格，零为两点一组的独立线段
    QVector<QVector3D> points;
};

class IMxModelSurfaceHost {
public:
    virtual ~IMxModelSurfaceHost() = default;
    virtual void replaceModelSurfaces(const QString& owner, const QVector<ModelSurface>& surfaces) = 0;
    virtual void selectModelSurface(const QString& owner, int entityId) = 0;
};
}
