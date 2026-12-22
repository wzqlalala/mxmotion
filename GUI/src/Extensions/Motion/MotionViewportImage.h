#pragma once
#include <QImage>

namespace MxMotionViewport {
// 将 grabFramebuffer() 读回的 FBO 缓冲按原始 RGB 字节直接转为不透明 Format_RGB32（严禁调 convertToFormat 做反预乘）：
// OSG（Logo2DRender、坐标轴文字等）以非预乘 glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA) 写入 FBO，
// 使得 FBO 中 RGB 本身已是最终上屏颜色，而 Alpha 被拉低至 ~214（RGB > A）。
// Qt 将 grabFramebuffer() 标为 Premultiplied 后，convertToFormat(RGB32) 会除以 Alpha 导致 Logo 截断发白偏黄，
// QWidget::grab() 则会触发无截断反预乘整数溢出使柔金 Logo 变蓝、左下角坐标系字母变紫。
// 直接保留原始 R/G/B 并将 Alpha 置 0xFF，与屏幕实时合成逐像素完全一致。
inline QImage opaqueFrame(const QImage& raw)
{
    if (raw.isNull())
        return QImage();
    const int w = raw.width();
    const int h = raw.height();
    const QImage::Format fmt = raw.format();
    if (fmt == QImage::Format_ARGB32_Premultiplied
        || fmt == QImage::Format_ARGB32
        || fmt == QImage::Format_RGB32)
    {
        QImage out(w, h, QImage::Format_RGB32);
        for (int y = 0; y < h; ++y)
        {
            const auto* src = reinterpret_cast<const quint32*>(raw.constScanLine(y));
            auto* dst = reinterpret_cast<quint32*>(out.scanLine(y));
            for (int x = 0; x < w; ++x)
                dst[x] = 0xFF000000u | (src[x] & 0x00FFFFFFu);
        }
        return out;
    }
    if (fmt == QImage::Format_RGBA8888_Premultiplied
        || fmt == QImage::Format_RGBA8888
        || fmt == QImage::Format_RGBX8888)
    {
        QImage out(w, h, QImage::Format_RGB32);
        for (int y = 0; y < h; ++y)
        {
            const uchar* src = raw.constScanLine(y);
            auto* dst = reinterpret_cast<quint32*>(out.scanLine(y));
            for (int x = 0; x < w; ++x)
                dst[x] = qRgb(src[x * 4 + 0], src[x * 4 + 1], src[x * 4 + 2]);
        }
        return out;
    }
    return raw.convertToFormat(QImage::Format_RGB32);
}
}
