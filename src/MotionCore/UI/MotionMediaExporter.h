#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QColor>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

class QPainter;
class QWidget;

namespace MxMotionExt
{
    // 出版级多曲线序列数据描述：用于直接渲染矢量 SVG、PDF 与高分辨率抗锯齿 PNG 曲线图
    struct PublicationCurveSeries
    {
        QString chartTitle;
        QString subtitle;
        QString xAxisTitle = QStringLiteral("时间 s");
        QString yAxisTitle = QStringLiteral("数值");
        QVector<QVector<double>> xs;
        QVector<QVector<double>> ys;
        QStringList titles;
        QVector<QColor> colors;
        bool showPeakAnnotations = true;
        QVector<bool> actionStates; // 状态码按前一有效值保持至下一帧，不改变源数据。
        bool isValid() const
        {
            return !xs.isEmpty() && xs.size() == ys.size() && xs.size() == titles.size();
        }
    };

    // 高性能动画导出参数（支持 MP4 H.264 / GIF 动图 / 无损 AVI / PNG 序列帧）
    struct AnimationExportOptions
    {
        QString filePath;            // 目标文件路径（按扩展名 .mp4 / .gif / .avi / .png 自动选择编码器）
        int fps = 25;                // 输出帧率 (1 ~ 60)
        int totalOutputFrames = 90;  // 导出采样总帧数 (>= 2)
        int targetWidth = 0;         // <= 0 表示跟随当前视口宽度（或按 scaleFactor 缩放）
        int targetHeight = 0;        // <= 0 表示跟随当前视口高度
        double scaleFactor = 1.0;    // 视口分辨率倍率（targetWidth<=0 时生效，如 1.0 / 1.5 / 2.0）
        double startTimeSec = 0.0;   // 导出起始物理时间 (s)
        double endTimeSec = 0.0;     // 导出结束物理时间 (s)
        bool overlayTimeStamp = true;// 是否叠加物理时刻与工况标题水印
        QString overlayPrefix;       // 水印前缀（如方案名或云图物理量名）
    };

    // 统一高性能多媒体结果输出器（三维高清截图、MP4/GIF/AVI/序列帧动画、SVG/PDF/PNG 出版级曲线图表）
    class MX_EXT_MOTION_EXPORT MotionMediaExporter
    {
    public:
        // 0) 注入新一代 D3D11/bgfx 视口与 HUD 图例合成抓取器（彻底解耦旧版 OSG 视口）
        static void setViewportCaptureProvider(std::function<QImage()> provider);

        // 1) 三维视口真实帧缓冲 + HUD 图例合成抓取与高清图像输出
        static QImage captureActiveViewportImage(
            double scaleFactor = 1.0,
            int explicitWidth = 0,
            int explicitHeight = 0,
            const QString& overlayStampText = {});

        static void stampOverlayBadge(QImage& image, const QString& badgeText);

        static bool exportViewportImageToFile(
            const QString& filePath,
            double scaleFactor = 1.0,
            const QString& overlayStampText = {},
            QString* outError = nullptr,
            QSize* outPixelSize = nullptr);

        static bool exportViewportImageInteractive(
            QWidget* parent = nullptr,
            const QString& defaultBaseName = QStringLiteral("motion_viewport"),
            const QString& defaultOverlayText = {});

        // 2) 高性能多格式动画编码输出（.mp4 / .gif / .avi / .png 序列帧）
        // frameGrabber: 输入 (simTimeSec, sampleIndex, totalSamples) -> 返回已渲染好的当前帧 QImage
        // progressCallback: 输入 (doneFrames, totalFrames) -> 返回 false 表示用户请求取消
        static bool exportAnimationSequence(
            const AnimationExportOptions& opts,
            const std::function<QImage(double, int, int)>& frameGrabber,
            QString* outError = nullptr,
            const std::function<bool(int, int)>& progressCallback = {});

        // 直接从一组已抓取的帧图像序列编码写出视频/动图文件（便于单元自检与批处理）
        static bool writeFramesToVideoFile(
            const QString& filePath,
            const QVector<QImage>& frames,
            int fps,
            QString* outError = nullptr);

        // 3) 出版级曲线与专项分析图表输出（支持 .png 高清位图 / .svg 无损矢量图 / .pdf 矢量文档 / .jpg）
        static void renderPublicationSeriesChart(
            QPainter& painter,
            const QRectF& bounds,
            const PublicationCurveSeries& series);

        static bool exportPublicationSeriesToFile(
            const QString& filePath,
            const PublicationCurveSeries& series,
            QSize pixelSize = QSize(1600, 960),
            QString* outError = nullptr);

        static bool exportPublicationSeriesInteractive(
            QWidget* parent,
            const PublicationCurveSeries& series,
            const QString& defaultBaseName = QStringLiteral("motion_curve"));

        static bool exportWidgetChartToFile(
            QWidget* chartWidget,
            const QString& filePath,
            const QString& titleBanner = {},
            double scaleFactor = 2.0,
            QString* outError = nullptr);

        static bool exportWidgetChartInteractive(
            QWidget* parent,
            QWidget* chartWidget,
            const QString& defaultBaseName = QStringLiteral("motion_chart"),
            const QString& titleBanner = {});
    };
} // namespace MxMotionExt
