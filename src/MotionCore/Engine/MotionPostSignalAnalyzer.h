#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>
#include <limits>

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
        QString valueUnit;
        QVector<double> expT;
        QVector<double> expY;
        // 统计序列仅含有效行。独立保存原列以便断线、导出和重读，时标和读数已换算。
        QVector<double> rawT;
        QVector<double> rawY;
        QVector<bool> gapBefore;
        int overlapSamples = 0; // 重叠区间内的实测行数，不含插值点
        double overlapStartSec = 0.0;
        double overlapEndSec = 0.0;
        double rmse = 0.0;
        double mae = 0.0;
        double maxAbsError = 0.0;
        double maxAbsErrorTime = 0.0;
        double simPeakAbs = 0.0;
        double expPeakAbs = 0.0;
        double peakRelErrorPct = 0.0;
        double correlationR = std::numeric_limits<double>::quiet_NaN();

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
        QString vibLevelLabel;
        double vibLevelDb = std::numeric_limits<double>::quiet_NaN();
        double soundPressureDba = std::numeric_limits<double>::quiet_NaN();
        QString sourceUnit;
        double radiatingAreaM2 = 0.0, radiationEfficiency = 0.0;
        QString windowName;
        QString samplingNote;
        QVector<double> psd; // 去均值后的单边周期图，原单位的平方每赫兹。
        QString dbReference; // 频格有效值的分贝基准，零幅显示下限为 -300 dB。
        bool hasSoundEstimate = false;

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

        // 显式提供目标单位时换算测量值。保留上方旧入口及其符号。
        static TestDataComparisonResult compareWithExternalCsv(
            const QVector<double>& simT,
            const QVector<double>& simY,
            const QString& csvFilePath,
            int valueColumnIndex,
            QString* outError,
            const QString& targetUnit);

        // 3) 严格等时采样，保留原始点数。窗口依次为周期 Hann、Hamming、Blackman 和矩形。
        static FftVibroAcousticResult analyzeSpectrum(
            const QVector<double>& t, const QVector<double>& y, const QString& title,
            const QString& unit, int window, QString* error = nullptr);

        // 兼容入口使用周期 Hann 窗。标题只用于显示，缺少明确单位时仅提供相对分贝。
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
