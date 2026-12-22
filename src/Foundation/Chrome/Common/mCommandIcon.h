#pragma once
#pragma execution_character_set("utf-8")
#include "UiPalette.h"
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPixmapCache>
#include <QToolBar>
#include <QToolButton>

namespace MxCommandIcon {
// 仅调整深色界面的工具图标轮廓。彩色标记、透明度、原始资源和视口标识保持原值。
inline QPixmap forSurface(const QPixmap& source, bool enabled)
{
    if (source.isNull() || MxFunctions::UiPalette::theme()!=MxFunctions::UiPalette::Theme::Dark) return source;
    QPixmap result;
    const auto key = QStringLiteral("mxCmd/%1/%2").arg(source.cacheKey()).arg(int(enabled));
    if (QPixmapCache::find(key,&result)) return result;
    auto image = source.toImage().convertToFormat(QImage::Format_ARGB32);
    const auto fg = enabled ? MxFunctions::UiPalette::text() : MxFunctions::UiPalette::disabled();
    for (int y=0; y<image.height(); ++y) {
        QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x=0; x<image.width(); ++x) {
            const QRgb p = line[x];
            if (!qAlpha(p)) continue;
            const int hi = qMax(qRed(p),qMax(qGreen(p),qBlue(p)));
            const int lo = qMin(qRed(p),qMin(qGreen(p),qBlue(p)));
            if (hi-lo>78 || qGray(p)>=155) continue;
            const int weight = qMin(100,155-qGray(p));
            const auto mix = [weight](int a,int b) { return (a*(100-weight)+b*weight)/100; };
            line[x] = qRgba(mix(qRed(p),fg.red()),mix(qGreen(p),fg.green()),mix(qBlue(p),fg.blue()),qAlpha(p));
        }
    }
    result = QPixmap::fromImage(image);
    result.setDevicePixelRatio(source.devicePixelRatio());
    QPixmapCache::insert(key,result);
    return result;
}

// 原生工具按钮由 Qt 绘制。保留图标的各尺寸、开关和禁用状态，在实际绘制时选取配色。
class Engine final : public QIconEngine
{
    QIcon source;
public:
    explicit Engine(const QIcon& original) : source(original) {}
    QIconEngine* clone() const override { return new Engine(source); }
    QSize actualSize(const QSize& size,QIcon::Mode mode,QIcon::State state) override {
        return source.actualSize(size,mode,state);
    }
    QPixmap pixmap(const QSize& size,QIcon::Mode mode,QIcon::State state) override {
        return forSurface(source.pixmap(size,mode,state),mode!=QIcon::Disabled);
    }
    void paint(QPainter* painter,const QRect& area,QIcon::Mode mode,QIcon::State state) override {
        const auto pm = pixmap(area.size(),mode,state);
        const auto size = pm.size()/pm.devicePixelRatio();
        painter->drawPixmap(area.x()+(area.width()-size.width())/2,area.y()+(area.height()-size.height())/2,pm);
    }
};
inline void prepare(QToolButton* button)
{
    if (!button || button->icon().isNull()) return;
    const auto name = button->objectName();
    const bool ribbon = name=="narrowButton" || name=="wideButton" || name=="FileButton" ||
        button->inherits("MechMainWindow::mRibbonButton") || button->inherits("MxFunctions::mRibbonButton");
    if (!ribbon && !name.startsWith("mxVp") && !name.startsWith("Quick") && name!="ViewButton") {
        bool inViewBar = false;
        for (QWidget* p=button->parentWidget(); p && !p->isWindow(); p=p->parentWidget())
            if (p->objectName()=="viewToolBar" || p->objectName()=="mxTreeSortTools") { inViewBar=true; break; }
        if (!inViewBar) return;
    }
    if (button->property("mxThemedIcon").toLongLong()==button->icon().cacheKey()) return;
    const QIcon themed(new Engine(button->icon()));
    button->setProperty("mxThemedIcon",themed.cacheKey());
    button->setIcon(themed);
}
} // namespace MxCommandIcon
