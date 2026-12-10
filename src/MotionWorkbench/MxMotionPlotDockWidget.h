#pragma once

#include "MotionPostSignalAnalyzer.h"
#include "RigidMotion.h"

#include <QColor>
#include <QImage>
#include <QString>
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

namespace MxMotionUi
{
    struct PlotSeriesData
    {
        QString title;
        QString unit;
        QColor color{24, 144, 255};
        QVector<double> x;
        QVector<double> y;
    };

    class MxScientificPlotCanvas : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxScientificPlotCanvas(QWidget* parent = nullptr);

        void setSeries(const QVector<PlotSeriesData>& series, const QString& xAxisTitle, const QString& yAxisTitle);
        void setTimeCursor(double timeSec, bool visible);

    signals:
        void cursorScrubRequested(double xValue);

    protected:
        void paintEvent(QPaintEvent* ev) override;
        void mousePressEvent(QMouseEvent* ev) override;
        void mouseMoveEvent(QMouseEvent* ev) override;

    private:
        void handleScrubAt(int px);

        QVector<PlotSeriesData> m_series;
        QString m_xTitle{QStringLiteral("时间 (s)")};
        QString m_yTitle{QStringLiteral("响应幅值")};
        double m_cursorX = 0.0;
        bool m_showCursor = false;
    };

    // 前后处理统一停靠结果曲线与 FFT 频谱分析窗口（彻底平替旧版 Qwt / PlotView 黑盒库）
    class MxMotionPlotDockWidget : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxMotionPlotDockWidget(QWidget* parent = nullptr);

        void setResultData(const MotionOcc::RigidResult& result,
                           const QString& hotspotTitle = {},
                           const QString& hotspotUnit = {},
                           const QVector<double>& hotspotTimes = {},
                           const QVector<double>& hotspotValues = {});

        void clearPlot();
        void setPlaybackCursorTime(double timeSec);
        void setSpectrumMode(bool fftMode);
        bool isSpectrumMode() const noexcept { return m_fftMode; }

        int availableChannelCount() const;
        bool selectChannelByIndex(int index);
        MxMotionExt::FftVibroAcousticResult currentFftResult() const { return m_lastFft; }
        MxMotionExt::CurveStatisticalSummary currentStats() const { return m_lastStats; }
        bool exportCurrentCsv(const QString& filePath, QString* outError = nullptr) const;
        QImage captureChartImage() const;

    signals:
        void timeScrubRequested(double timeSec);

    private:
        void rebuildActivePlot();

        struct ChannelEntry
        {
            QString label;
            QString unit;
            QVector<double> t;
            QVector<double> y;
            QColor color;
        };

        QVector<ChannelEntry> m_channels;
        bool m_fftMode = false;
        double m_cursorTimeSec = 0.0;

        QComboBox* m_channelCombo = nullptr;
        QPushButton* m_btnTimeMode = nullptr;
        QPushButton* m_btnFftMode = nullptr;
        QPushButton* m_btnExportCsv = nullptr;
        QLabel* m_statsLabel = nullptr;
        MxScientificPlotCanvas* m_canvas = nullptr;

        MxMotionExt::CurveStatisticalSummary m_lastStats;
        MxMotionExt::FftVibroAcousticResult m_lastFft;
    };
}
