#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>

namespace MxMotionExt
{
    // 单条结果曲线时域统计特征摘要
    struct CurveStatisticalSummary
    {
        QString seriesTitle;
        int sampleCount = 0;
        double minVal = 0.0;
        double minTime = 0.0;
        double maxVal = 0.0;
        double maxTime = 0.0;
        double meanVal = 0.0;
        double rmsVal = 0.0;
        double stdDev = 0.0;
        double peakToPeak = 0.0;
        double crestFactor = 0.0;
    };

    // 外部试验数据 CSV/TXT 导入与仿真曲线同屏对比误差指标
    struct TestDataComparisonResult
    {
        bool valid = false;
        QString seriesName;
        QString sourceFilePath;
        QVector<double> expT;
        QVector<double> expY;
        int overlapSamples = 0;
        double overlapStartSec = 0.0;
        double overlapEndSec = 0.0;
        double rmse = 0.0;
        double mae = 0.0;
        double maxAbsError = 0.0;
        double maxAbsErrorTime = 0.0;
        double simPeakAbs = 0.0;
        double expPeakAbs = 0.0;
        double peakRelErrorPct = 0.0;
        double correlationR = 0.0;

        QString summaryLine() const;
    };

    // 瞬态非线性结果 FFT 频谱与振动噪声级（La / Lv / 等效 A 计权辐射声压级）分析结果
    struct FftVibroAcousticResult
    {
        struct PeakItem
        {
            double freqHz = 0.0;
            double amplitude = 0.0;
            double levelDb = 0.0;
        };

        bool valid = false;
        QString sourceSeriesTitle;
        int resampledCount = 0;
        double sampleRateHz = 0.0;
        double freqResolutionHz = 0.0;
        QVector<double> freqHz;
        QVector<double> amplitude;
        QVector<double> levelDb;
        QVector<PeakItem> dominantPeaks;
        double overallRmsAc = 0.0;
        QString vibLevelLabel;       // 例如 "振动加速度级 La" / "振动速度级 Lv" / "动态响应级 L"
        double vibLevelDb = 0.0;     // 按 ISO 1683 基准折算的振动分贝级
        double soundPressureDba = 0.0; // 1 m 半球自由场等效 A 计权辐射声压级 dB(A)

        QString summaryLine() const;
    };

    // 工程后处理分析报告输入数据包（支持导出自包含 UTF-8 HTML 与多页矢量 PDF）
    struct AnalysisReportPayload
    {
        QString modelName;
        QString scenarioName;
        QString analysisTypeLabel;
        double totalTimeSec = 0.0;
        double stepSizeSec = 0.0;
        int frameCount = 0;
        QVector<QPair<QString, QString>> topologySummary;
        QString solverDiagnostics;
        QImage viewportSnapshot;
        QImage curveChartImage;
        QImage spectrumChartImage;
        QVector<CurveStatisticalSummary> curveStats;
        TestDataComparisonResult testComparison;
        FftVibroAcousticResult fftResult;
        QString flexHotspotSummary;
    };

    class MX_EXT_MOTION_EXPORT MotionPostSignalAnalyzer
    {
    public:
        // 1) 计算单条时程曲线的完整统计特征（最小值/最大值及对应时刻、均值、有效值 RMS、标准差、峰峰值、峰值因子）
        static CurveStatisticalSummary computeCurveStatistics(
            const QVector<double>& t,
            const QVector<double>& y,
            const QString& seriesTitle = {});

        // 2) 解析外部试验 CSV / TXT 序列并与当前仿真曲线进行重叠时间窗对齐误差分析
        static TestDataComparisonResult compareWithExternalCsv(
            const QVector<double>& simT,
            const QVector<double>& simY,
            const QString& csvFilePath,
            int valueColumnIndex = 1,
            QString* outError = nullptr);

        // 3) 对非均匀或均匀瞬态时间序列做等步长重采样、Hann 窗相干幅值补偿精确 FFT 及振动噪声级评估
        // quantityHint 可传入曲线标题或单位（含 "加速度"/"mm/s^2"、"速度"/"mm/s"、"力"/"N" 等自动识别物理基准）
        static FftVibroAcousticResult computeFftAndVibroAcoustics(
            const QVector<double>& t,
            const QVector<double>& y,
            const QString& quantityHint = {},
            double radiatingAreaM2 = 0.04,
            double radiationEfficiency = 0.65,
            QString* outError = nullptr);

        // 4) 生成工程级后处理分析报告（按扩展名自动输出 .html 自包含网页报告或 .pdf 矢量报告）
        static QString buildAnalysisReportHtml(const AnalysisReportPayload& payload);
        static bool exportAnalysisReport(
            const QString& outputFilePath,
            const AnalysisReportPayload& payload,
            QString* outError = nullptr);
    };
} // namespace MxMotionExt
