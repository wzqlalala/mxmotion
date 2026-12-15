#pragma once

#include "MotionMediaExporter.h"
#include "MotionPostSignalAnalyzer.h"
#include "NativeMotionDocument.h"
#include "RigidMotion.h"

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

namespace MxMotionUi
{
    enum class SignalProcessMode : int
    {
        TimeDomain = 0,         // 原始时域 / X-Y 跨通道曲线
        FftAmplitude = 1,       // FFT 单边相干幅值谱
        FftDb = 2,              // FFT 分贝谱 (dB) 与声振级
        Psd = 3,                // 功率谱密度 PSD (unit^2/Hz)
        FirstDerivative = 4,    // 一阶时间导数 dy/dt
        SecondDerivative = 5,   // 二阶时间导数 d^2y/dt^2
        CumulativeIntegral = 6, // 累积时间积分 ∫y dt
        LowPassButterworth = 7, // 二阶零相位巴特沃斯低通滤波
        MovingAverage = 8       // 对称滑动平均平滑
    };

    enum class FftWindowKind : int
    {
        Hann = 0,
        Hamming = 1,
        Blackman = 2,
        Rectangular = 3
    };

    struct PlotSeriesData
    {
        QString title;
        QString unit;
        QColor color{24, 144, 255};
        bool dashed = false;
        bool showPeakPin = false;
        QVector<double> x;
        QVector<double> y;
    };

    struct DiscoveredChannelInfo
    {
        int flatIndex = 0;
        QString domainKey;      // "bodies", "markers", "joints", "drives", "springs", "forces", "contacts", "control", "multiphysics", "flex"
        QString domainLabel;
        int entityId = -1;
        QString entityLabel;
        QString variableKey;
        QString variableLabel;
        QString label;
        QString unit;
        QColor defaultColor;
        QVector<double> t;
        QVector<double> y;
    };

    struct ActiveOverlayCurve
    {
        int uid = 0;
        int channelIndex = -1; // >=0 绑定发现通道；<0 自定义曲线（虚拟应变片 / 多工况对比 / 试验 CSV）
        QString title;
        QString unit;
        QColor color{24, 132, 242};
        bool visible = true;
        bool dashed = false;
        bool isExternalTest = false;
        QVector<double> customX;
        QVector<double> customY;
    };

    class MxScientificPlotCanvas : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxScientificPlotCanvas(QWidget* parent = nullptr);

        void setSeries(const QVector<PlotSeriesData>& series, const QString& xAxisTitle, const QString& yAxisTitle);
        void setTimeCursor(double timeSec, bool visible);
        void setShowPeakAnnotations(bool show);
        bool showPeakAnnotations() const noexcept { return m_showPeakPins; }
        void resetZoomView();
        bool isZoomed() const noexcept { return m_hasCustomView; }

    signals:
        void cursorScrubRequested(double xValue);
        void viewZoomChanged(bool zoomed);

    protected:
        void paintEvent(QPaintEvent* ev) override;
        void mousePressEvent(QMouseEvent* ev) override;
        void mouseMoveEvent(QMouseEvent* ev) override;
        void mouseReleaseEvent(QMouseEvent* ev) override;
        void mouseDoubleClickEvent(QMouseEvent* ev) override;
        void wheelEvent(QWheelEvent* ev) override;
        void leaveEvent(QEvent* ev) override;

    private:
        QRect computePlotRect() const;
        void computeAutoBounds(double& outXMin, double& outXMax, double& outYMin, double& outYMax) const;
        void activeBounds(double& outXMin, double& outXMax, double& outYMin, double& outYMax) const;
        void handleScrubAt(int px);

        QVector<PlotSeriesData> m_series;
        QString m_xTitle{QStringLiteral("时间 / s")};
        QString m_yTitle{QStringLiteral("响应幅值")};
        double m_cursorX = 0.0;
        bool m_showCursor = false;
        bool m_showPeakPins = true;

        // 交互式缩放、框选放大、右键平移与鼠标悬停十字准星读数
        bool m_hasCustomView = false;
        double m_viewXMin = 0.0, m_viewXMax = 1.0;
        double m_viewYMin = -1.0, m_viewYMax = 1.0;

        bool m_hoverInside = false;
        QPoint m_hoverPos;
        bool m_boxZoomDragging = false;
        QPoint m_boxZoomStart;
        QPoint m_boxZoomCurrent;
        bool m_panDragging = false;
        QPoint m_panLastPos;
    };

    // 前后处理统一停靠多曲线、X-Y 跨通道、频谱/PSD/微积分/滤波与试验关联分析窗口
    class MxMotionPlotDockWidget : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxMotionPlotDockWidget(QWidget* parent = nullptr);

        void setNamedDocument(const MotionOcc::NativeMotionDocument* doc) { m_namedDoc = doc; }

        void setResultData(const MotionOcc::RigidResult& result,
                           const QString& hotspotTitle = {},
                           const QString& hotspotUnit = {},
                           const QVector<double>& hotspotTimes = {},
                           const QVector<double>& hotspotValues = {});

        void clearPlot();
        void setPlaybackCursorTime(double timeSec);
        void clearPlaybackCursor();

        // 兼容接口 + 全功能信号处理模式切换
        void setSpectrumMode(bool fftMode);
        bool isSpectrumMode() const noexcept
        {
            return m_processMode == SignalProcessMode::FftAmplitude ||
                   m_processMode == SignalProcessMode::FftDb ||
                   m_processMode == SignalProcessMode::Psd;
        }
        void setSignalProcessMode(SignalProcessMode mode);
        SignalProcessMode signalProcessMode() const noexcept { return m_processMode; }

        void setFftWindowKind(FftWindowKind winKind);
        FftWindowKind fftWindowKind() const noexcept { return m_fftWindow; }

        void setFilterParameters(double cutoffHz, int movingAvgWindow);
        double filterCutoffHz() const noexcept { return m_cutoffHz; }
        int movingAverageWindow() const noexcept { return m_movingAvgWin; }

        // 横轴通道选择（-1 = 时间 s；>=0 = 任意通道跨通道 X-Y 绘图）与时间窗截取
        void setXAxisChannelIndex(int channelIdx);
        int  xAxisChannelIndex() const noexcept { return m_xAxisChannelIdx; }
        void setTimeWindow(bool enabled, double tStartSec, double tEndSec);
        bool isTimeWindowEnabled() const noexcept { return m_timeWinEnabled; }
        double timeWindowStart() const noexcept { return m_timeWinStart; }
        double timeWindowEnd() const noexcept { return m_timeWinEnd; }

        // 三级通道发现与多曲线叠加管理
        int availableChannelCount() const { return m_channels.size(); }
        const QVector<DiscoveredChannelInfo>& discoveredChannels() const { return m_channels; }
        bool selectChannelByIndex(int index);

        int addOverlayChannel(int channelIdx, const QString& customTitle = {}, const QColor& customColor = {});
        int addCustomOverlaySeries(const QString& title,
                                   const QString& unit,
                                   const QVector<double>& x,
                                   const QVector<double>& y,
                                   const QColor& color = {},
                                   bool dashed = false,
                                   bool isExternalTest = false);
        bool setOverlayCurveVisible(int overlayIdx, bool visible);
        bool setOverlayCurveColor(int overlayIdx, const QColor& color);
        bool setOverlayCurveTitle(int overlayIdx, const QString& title);
        bool removeOverlayCurve(int overlayIdx);
        void clearOverlayCurves();
        const QVector<ActiveOverlayCurve>& overlayCurves() const { return m_overlays; }

        // 外部试验数据 CSV 同屏叠加与误差相关性评估 (RMSE / MAE / MaxError / Pearson r)
        bool importAndCompareExternalCsv(const QString& csvFilePath,
                                         int valueColumnIndex = 1,
                                         QString* outError = nullptr);
        void clearExternalTestComparison();
        MxMotionExt::TestDataComparisonResult currentTestComparison() const { return m_lastTestComp; }

        // 统计特征、FFT/声振结果与出版级多格式导出（UTF-8 BOM CSV / PNG / SVG / PDF / 剪贴板）
        MxMotionExt::FftVibroAcousticResult currentFftResult() const { return m_lastFft; }
        MxMotionExt::CurveStatisticalSummary currentStats() const { return m_lastStats; }
        const QVector<MxMotionExt::CurveStatisticalSummary>& allVisibleCurveStats() const { return m_allStats; }

        bool exportCurrentCsv(const QString& filePath,
                              QString* outError = nullptr,
                              double resampleStepSec = 0.0) const;
        MxMotionExt::PublicationCurveSeries buildPublicationSeries() const;
        bool exportPublicationChart(const QString& filePath,
                                    QSize pixelSize = QSize(1600, 960),
                                    QString* outError = nullptr) const;
        bool copyChartToClipboard() const;
        QImage captureChartImage() const;
        MxScientificPlotCanvas* canvas() const { return m_canvas; }

    signals:
        void timeScrubRequested(double timeSec);
        void curvesUpdated();
        void openConfigPanelRequested();

    private:
        void rebuildActivePlot();
        void transformSingleSeries(const QVector<double>& inT,
                                   const QVector<double>& inY,
                                   const QString& baseTitle,
                                   const QString& baseUnit,
                                   QVector<double>& outX,
                                   QVector<double>& outY,
                                   QString& outTitle,
                                   QString& outUnit,
                                   QString& outXTitle) const;

        const MotionOcc::NativeMotionDocument* m_namedDoc = nullptr;
        QVector<DiscoveredChannelInfo> m_channels;
        QVector<ActiveOverlayCurve> m_overlays;
        int m_nextOverlayUid = 1;

        SignalProcessMode m_processMode = SignalProcessMode::TimeDomain;
        FftWindowKind m_fftWindow = FftWindowKind::Hann;
        double m_cutoffHz = 25.0;
        int m_movingAvgWin = 5;

        int m_xAxisChannelIdx = -1;
        bool m_timeWinEnabled = false;
        double m_timeWinStart = 0.0;
        double m_timeWinEnd = 10.0;
        double m_cursorTimeSec = 0.0;

        QComboBox* m_channelCombo = nullptr;
        QComboBox* m_modeCombo = nullptr;
        QPushButton* m_btnAddOverlay = nullptr;
        QPushButton* m_btnResetZoom = nullptr;
        QPushButton* m_btnConfigPanel = nullptr;
        QPushButton* m_btnExportCsv = nullptr;
        QPushButton* m_btnExportImg = nullptr;
        QLabel* m_statsLabel = nullptr;
        MxScientificPlotCanvas* m_canvas = nullptr;

        QVector<PlotSeriesData> m_renderedSeries;
        QString m_renderedXTitle;
        QString m_renderedYTitle;
        MxMotionExt::CurveStatisticalSummary m_lastStats;
        QVector<MxMotionExt::CurveStatisticalSummary> m_allStats;
        MxMotionExt::FftVibroAcousticResult m_lastFft;
        MxMotionExt::TestDataComparisonResult m_lastTestComp;
    };
}
