#pragma execution_character_set("utf-8")

#include "MotionPostSignalAnalyzer.h"
#include "MotionSpectrum.h"
#include "MotionComparison.h"
#include "MotionReportBuilderDialog.h"
#include "NativePhysicalInput.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextCodec>
#include <QTextDocument>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <vector>

namespace MxMotionExt
{
    namespace
    {
        bool isTimeSeries(const QVector<double>& times, const QVector<double>& values)
        {
            if (times.size() != values.size()) return false;
            for (int i = 0; i < times.size(); ++i) {
                if (!std::isfinite(times[i]) || !std::isfinite(values[i])
                    || (i > 0 && times[i] <= times[i - 1])) return false;
            }
            return true;
        }


        QString imageToDataUriPng(const QImage& img)
        {
            if (img.isNull())
                return {};
            QByteArray bytes;
            QBuffer buf(&bytes);
            buf.open(QIODevice::WriteOnly);
            img.save(&buf, "PNG");
            return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
        }

        QString fmtNum(double v, int prec = 4)
        {
            if (!std::isfinite(v))
                return QStringLiteral("未定义");
            const double av = std::abs(v);
            if (av > 0.0 && (av < 1e-3 || av >= 1e6))
                return QString::number(v, 'e', 3);
            return QString::number(v, 'f', prec);
        }
    } // namespace

    QString TestDataComparisonResult::summaryLine() const
    {
        if (!valid)
            return QStringLiteral("试验对比无效");
        const auto unit = valueUnit.isEmpty() ? QString() : QStringLiteral(" ") + valueUnit;
        return QStringLiteral("%1  实测 %2 点  RMSE %3  MAE %4  最大偏差 %5（%6 s）  峰值偏差 %7%  R=%8")
            .arg(seriesName)
            .arg(overlapSamples)
            .arg(QString::number(rmse,'g',8)+unit, QString::number(mae,'g',8)+unit,
                 QString::number(maxAbsError,'g',8)+unit,QString::number(maxAbsErrorTime,'g',12),
                 QString::number(peakRelErrorPct,'f',2),
                 std::isfinite(correlationR) ? QString::number(correlationR,'f',4) : QStringLiteral("未定义"))
            + QStringLiteral("  仿真绝对峰值 %1  实测绝对峰值 %2")
                .arg(QString::number(simPeakAbs,'g',8)+unit,QString::number(expPeakAbs,'g',8)+unit);
    }

    QString FftVibroAcousticResult::summaryLine() const
    {
        if (!valid) return QStringLiteral("频谱分析无效");
        QStringList peaks;
        for (int i=0;i<std::min(3,dominantPeaks.size());++i) {
            const auto& pk=dominantPeaks[i];
            peaks.append(QStringLiteral("%1 Hz，幅值 %2").arg(QString::number(pk.freqHz,'g',8),
                QString::number(pk.amplitude,'g',8))+(sourceUnit.isEmpty()?QString():" "+sourceUnit));
        }
        QString text=peaks.isEmpty()?QStringLiteral("无显著交流主频"):QStringLiteral("主频 ")+peaks.join("、");
        if (std::isfinite(vibLevelDb))
            text+=QStringLiteral("  |  %1 %2 dB").arg(vibLevelLabel).arg(vibLevelDb,0,'f',2);
        if (!dbReference.isEmpty()) text+=QStringLiteral("  |  分贝基准 ")+dbReference;
        if (hasSoundEstimate && std::isfinite(soundPressureDba))
            text+=QStringLiteral("  |  1 m 估算声压级 %1 dB(A)（5 Hz 至 20 kHz 内有效频格，均匀法向振动，%2 m²，辐射效率 %3）")
                .arg(soundPressureDba,0,'f',1).arg(radiatingAreaM2).arg(radiationEfficiency);
        if (!dominantPeaks.isEmpty() && windowName!=QStringLiteral("矩形") &&
            (dominantPeaks.first().freqHz<=2.*freqResolutionHz ||
             dominantPeaks.first().freqHz>=sampleRateHz*.5-2.*freqResolutionHz))
            text+=QStringLiteral("  |  主峰接近频带边缘，加窗可能使相邻频格重叠。请增加记录长度或用整周期矩形窗复核。");
        if (!samplingNote.isEmpty()) text+=QStringLiteral("  |  ")+samplingNote;
        return text;
    }

    CurveStatisticalSummary MotionPostSignalAnalyzer::computeCurveStatistics(
        const QVector<double>& t,
        const QVector<double>& y,
        const QString& seriesTitle)
    {
        CurveStatisticalSummary s;
        s.seriesTitle = seriesTitle;
        const int n = std::min(t.size(), y.size());
        if (n <= 0)
            return s;

        s.minVal = std::numeric_limits<double>::infinity();
        s.maxVal = -std::numeric_limits<double>::infinity();
        double mean = 0.0;
        double centeredSquares = 0.0;
        int validCount = 0;

        for (int i = 0; i < n; ++i)
        {
            const double ti = t[i];
            const double yi = y[i];
            if (!std::isfinite(ti) || !std::isfinite(yi))
                continue;
            if (yi < s.minVal)
            {
                s.minVal = yi;
                s.minTime = ti;
            }
            if (yi > s.maxVal)
            {
                s.maxVal = yi;
                s.maxTime = ti;
            }
            // 坐标量级可能远大于行程。在线更新中心矩，避免平方差消掉小位移。
            ++validCount;
            const double delta = yi - mean;
            mean += delta / validCount;
            centeredSquares += delta * (yi - mean);
        }

        s.sampleCount = validCount;
        if (validCount <= 0)
        {
            s.minVal = 0.0;
            s.maxVal = 0.0;
            return s;
        }

        s.meanVal = mean;
        s.stdDev = std::sqrt(std::max(0.0, centeredSquares / static_cast<double>(validCount)));
        s.rmsVal = std::hypot(mean, s.stdDev);
        s.peakToPeak = s.maxVal - s.minVal;
        const double maxAbs = std::max(std::abs(s.minVal), std::abs(s.maxVal));
        s.crestFactor = (s.rmsVal > 0.0) ? (maxAbs / s.rmsVal) : 0.0;
        return s;
    }

    TestDataComparisonResult MotionPostSignalAnalyzer::compareWithExternalCsv(
        const QVector<double>& simT,
        const QVector<double>& simY,
        const QString& csvFilePath,
        int valueColumnIndex,
        QString* outError,
        const QString& targetUnit)
    {
        if (outError) outError->clear();
        TestDataComparisonResult res;
        res.sourceFilePath = csvFilePath;

        if (!isTimeSeries(simT, simY)) {
            if (outError) *outError = QStringLiteral("仿真曲线须按时间严格递增，每个时刻对应一个有效数值。");
            return res;
        }
        const int nSim = simT.size();
        if (nSim < 2)
        {
            if (outError)
                *outError = QStringLiteral("当前仿真曲线采样点不足（至少需要 2 个点），无法开展试验对比。");
            return res;
        }

        QFile f(csvFilePath);
        if (!f.open(QIODevice::ReadOnly))
        {
            if (outError)
                *outError = QStringLiteral("无法读取外部试验数据文件: %1").arg(csvFilePath);
            return res;
        }

        QByteArray raw = f.readAll();
        f.close();
        if (raw.startsWith("\xEF\xBB\xBF"))
            raw.remove(0, 3);

        QString text = QString::fromUtf8(raw);
        if (text.contains(QChar::ReplacementCharacter))
        {
            if (QTextCodec* gbk = QTextCodec::codecForName("GB18030"))
                text = gbk->toUnicode(raw);
        }

        int timeIdx = 0, colIdx = std::max(1, valueColumnIndex);
        double factor = 1.0, timeFactor = 1.0;
        QString headerColName;
        res.valueUnit = targetUnit.trimmed();
        // 方括号明确声明单位，圆括号也可作为名称的一部分，只有能解析时才按单位处理。
        const auto headerUnit = [&](QString& label, const QString& expected, double& scale, bool isTime) {
            static const QRegularExpression suffix(QStringLiteral(R"(\[([^\[\]]+)\]\s*(?:\([^)]*\))?$|\(([^()]*)\)\s*$)"));
            // 本机导出的通道名也可带“ · 单位”。只在末段确认为有效单位时解释。
            if (!isTime) {
                const auto sep=label.lastIndexOf(QStringLiteral(" · "));
                if (sep>=0) {
                    const auto last=label.mid(sep+3).trimmed();
                    if (!last.isEmpty() && !MotionOcc::physicalUnitDefinition(last).isEmpty())
                        label=label.left(sep)+QStringLiteral(" [%1]").arg(last);
                }
            }
            const auto match = suffix.match(label);
            if (!match.hasMatch()) return true;
            const int index = match.capturedStart(1) >= 0 ? 1 : 2;
            const QString from = match.captured(index).trimmed();
            if (from.isEmpty()) return true;
            if (index == 2 && from != expected && MotionOcc::physicalUnitDefinition(from).isEmpty()) return true;
            if (expected.isEmpty()) {
                if (!isTime) res.valueUnit = from;
                return true;
            }
            if (from == expected) return true;
            if (!MotionOcc::convertPhysicalValue(1.0, from, expected, scale)) {
                if (outError) *outError = isTime
                    ? QStringLiteral("时间列单位 %1 无效，请使用时间量纲。").arg(from)
                    : QStringLiteral("数据单位 %1 与目标单位 %2 不兼容，请重新选择。").arg(from, expected);
                return false;
            }
            label.replace(match.capturedStart(index), match.capturedLength(index), expected);
            return true;
        };
        const auto lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), MotionComparison::skipEmpty);
        QChar separator;
        bool haveHeader = false;
        double previousTime = -std::numeric_limits<double>::infinity();
        const double missingValue=std::numeric_limits<double>::quiet_NaN();
        bool gap = false;
        for (const auto& row : lines) {
            const auto line = row.trimmed();
            if (line.isEmpty() || line.startsWith('#') || line.startsWith('%') || line.startsWith("//"))
                continue;
            QStringList tokens;
            if (!MotionComparison::splitRow(row,separator,tokens)) {
                if (outError) *outError = QStringLiteral("数据列的引号未闭合，请检查文件并将每条记录放在一行。");
                return res;
            }
            if (!haveHeader && res.expT.isEmpty() && tokens.value(0).trimmed() == QStringLiteral("帧")) {
                if (tokens.value(1).trimmed() != QStringLiteral("时间 [s]") || tokens.size() < 3
                    || (tokens.value(2) == QStringLiteral("通道") && tokens.value(3) == QStringLiteral("对象"))) {
                    if (outError) *outError = QStringLiteral("请在数值监测中选择一行，使用“导出 CSV → 选中的行…”生成包含时间和数值的文件。");
                    return res;
                }
                if ((valueColumnIndex < 2 && tokens.size() != 3) || valueColumnIndex >= tokens.size()) {
                    if (outError) *outError = QStringLiteral("无法确定要对比的监测通道，请在数值监测中仅选择一行，再使用“导出 CSV → 选中的行…”。");
                    return res;
                }
                timeIdx = 1;
                colIdx = std::max(2, valueColumnIndex);
                headerColName = tokens[colIdx].trimmed();
                if (!headerUnit(headerColName, targetUnit, factor, false)) return res;
                haveHeader = true;
                continue;
            }
            if (!haveHeader && res.expT.isEmpty()) {
                bool numeric = false;
                const auto first = tokens.value(0).trimmed();
                first.toDouble(&numeric);
                if (!numeric && !MotionComparison::missing(first)) {
                    if (colIdx >= tokens.size() || MotionComparison::timeLabel(tokens[colIdx])) {
                        if (outError) *outError = QStringLiteral("请选择有效的试验数值列。");
                        return res;
                    }
                    // 多个时间列并存时，按所选信号左侧最近的明确时间标题配对。
                    for (int k=1; k<colIdx; ++k)
                        if (MotionComparison::timeLabel(tokens[k])) timeIdx = k;
                    QString timeName = tokens[timeIdx].trimmed();
                    headerColName = tokens[colIdx].trimmed();
                    if (MotionComparison::timeLabel(timeName)) {
                        static const QRegularExpression suffix(QStringLiteral(R"([_ /]\s*(ms|us|μs|ns|s)$)"));
                        timeName.replace(suffix,QStringLiteral(" [\\1]"));
                    }
                    if (!headerUnit(timeName,QStringLiteral("s"),timeFactor,true) ||
                        !headerUnit(headerColName,targetUnit,factor,false)) return res;
                    haveHeader = true;
                    continue;
                }
            }
            const auto timeCell = tokens.value(timeIdx).trimmed();
            const auto valueCell = tokens.value(colIdx).trimmed();
            if (MotionComparison::missing(timeCell)) {
                // 两列均空时可能只是另一组时间列更长，不给本组补点。
                // 空时刻加显式缺测标记表示断段，原始行不分配一个推测的时刻。
                if (!timeCell.isEmpty() || !valueCell.isEmpty()) {
                    gap=true;
                    res.rawT.append(missingValue);
                    res.rawY.append(missingValue);
                }
                continue;
            }
            bool ok = false;
            const double tv = timeCell.toDouble(&ok)*timeFactor;
            if (!ok || !std::isfinite(tv)) {
                if (outError) *outError = QStringLiteral("试验时间无效，请检查第 %1 列。").arg(timeIdx+1);
                return res;
            }
            if (tv < previousTime) {
                if (outError) *outError = QStringLiteral("试验时间在 %1 s 处倒退，请按时间升序提供单段记录。").arg(tv,0,'g',12);
                return res;
            }
            previousTime = tv;
            res.rawT.append(tv);
            if (MotionComparison::missing(valueCell)) {
                res.rawY.append(missingValue);
                gap = true;
                continue;
            }
            const double yv = valueCell.toDouble(&ok)*factor;
            if (!ok || !std::isfinite(yv)) {
                if (outError) *outError = QStringLiteral("试验数值无效，请检查第 %1 列。").arg(colIdx+1);
                return res;
            }
            res.rawY.append(yv);
            if (!res.expT.isEmpty() && tv == res.expT.last()) {
                if (yv == res.expY.last()) continue;
                if (outError) *outError = QStringLiteral("试验数据在 %1 s 有多个不同的数值，请核对该时刻的数据。")
                    .arg(tv,0,'g',12);
                return res;
            }
            res.expT.append(tv);
            res.expY.append(yv);
            res.gapBefore.append(gap);
            gap = false;
        }
        if (res.expT.size() < 2) {
            if (outError) *outError = QStringLiteral("第 %1 列至少需要两行有效试验数据。").arg(colIdx+1);
            return res;
        }

        const QString baseName = QFileInfo(csvFilePath).completeBaseName();
        res.exportName = headerColName.isEmpty()
            ? QStringLiteral("[试验] %1").arg(baseName)
            : QStringLiteral("[试验] %1 · %2").arg(baseName, headerColName);
        if (timeIdx == 1)
            headerColName.remove(QRegularExpression(QStringLiteral(R"(\s*\([^()]+/[^()]+/[^()]+/[^()]+\)$)")));
        res.seriesName = QStringLiteral("[试验] %1").arg(headerColName.isEmpty() ? baseName : headerColName);
        MotionComparison::evaluate(simT,simY,res.gapBefore,res,outError);
        return res;
    }

    FftVibroAcousticResult MotionPostSignalAnalyzer::analyzeSpectrum(
        const QVector<double>& t, const QVector<double>& y, const QString& title,
        const QString& unit, int window, QString* error)
    {
        return MotionSpectrum::calculate(t,y,title,unit,window,error);
    }

    FftVibroAcousticResult MotionPostSignalAnalyzer::computeFftAndVibroAcoustics(
        const QVector<double>& t,
        const QVector<double>& y,
        const QString& quantityHint,
        double radiatingAreaM2,
        double radiationEfficiency,
        QString* outError,
        const QString& sourceUnit)
    {
        return MotionSpectrum::calculate(t,y,quantityHint,sourceUnit,0,outError,
                                         radiatingAreaM2,radiationEfficiency);
    }

    QString MotionPostSignalAnalyzer::buildAnalysisReportHtml(const AnalysisReportPayload& payload)
    {
        const QString nowStr = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        QString html;
        html.reserve(32768);

        html += QStringLiteral(
            "<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">"
            "<title>多体动力学仿真分析报告 - %1</title>"
            "<style>"
            "body { font-family: 'Microsoft YaHei', 'PingFang SC', sans-serif; color: #1f2937; margin: 24px 32px; line-height: 1.55; }"
            "h1 { font-size: 21px; color: #0f172a; border-bottom: 2px solid #2563eb; padding-bottom: 8px; margin-bottom: 6px; }"
            "h2 { font-size: 15px; color: #1d4ed8; background: #eff6ff; border-left: 4px solid #2563eb; padding: 5px 10px; margin-top: 20px; }"
            ".meta { font-size: 12px; color: #4b5563; margin-bottom: 14px; }"
            "table { width: 100%; border-collapse: collapse; margin: 8px 0 14px 0; font-size: 12px; }"
            "th { background: #f1f5f9; color: #0f172a; border: 1px solid #cbd5e1; padding: 6px 8px; text-align: left; }"
            "td { border: 1px solid #cbd5e1; padding: 5px 8px; }"
            ".num { text-align: right; font-family: Consolas, monospace; }"
            ".box { background: #f8fafc; border: 1px solid #e2e8f0; border-radius: 4px; padding: 8px 12px; font-size: 12px; margin: 8px 0; }"
            ".img-wrap { text-align: center; margin: 12px 0; }"
            ".img-wrap img { max-width: 100%; border: 1px solid #cbd5e1; border-radius: 4px; }"
            ".caption { font-size: 11px; color: #64748b; margin-top: 4px; }"
            "</style></head><body>")
                    .arg(payload.scenarioName.toHtmlEscaped());

        html += QStringLiteral("<h1>MxSim.Motion 多体系统动力学仿真分析报告</h1>");
        html += QStringLiteral("<div class=\"meta\">模型名称：<b>%1</b> &nbsp;|&nbsp; 分析方案：<b>%2</b> &nbsp;|&nbsp; "
                               "求解类型：<b>%3</b> &nbsp;|&nbsp; 时长与常规输出间隔：<b>%4 s / %5（%6 帧）</b> &nbsp;|&nbsp; 生成时间：%7</div>")
                    .arg(payload.modelName.isEmpty() ? QStringLiteral("当前多体模型") : payload.modelName.toHtmlEscaped(),
                         payload.scenarioName.isEmpty() ? QStringLiteral("默认方案") : payload.scenarioName.toHtmlEscaped(),
                         payload.analysisTypeLabel.isEmpty() ? QStringLiteral("动力学分析") : payload.analysisTypeLabel.toHtmlEscaped(),
                         QString::number(payload.totalTimeSec, 'g', 6),
                         payload.stepSizeSec>0. ? QString::number(payload.stepSizeSec, 'g', 9)+QStringLiteral(" s") : QStringLiteral("—"),
                         QString::number(payload.frameCount),
                         nowStr);

        // 1. 模型拓扑与求解诊断
        html += QStringLiteral("<h2>1. 模型拓扑规模与求解器诊断</h2>");
        if (!payload.topologySummary.isEmpty())
        {
            html += QStringLiteral("<table><tr><th>要素类别</th><th>数量/配置摘要</th><th>要素类别</th><th>数量/配置摘要</th></tr>");
            for (int i = 0; i < payload.topologySummary.size(); i += 2)
            {
                const auto& left = payload.topologySummary[i];
                const QPair<QString, QString> right = (i + 1 < payload.topologySummary.size())
                    ? payload.topologySummary[i + 1]
                    : qMakePair(QStringLiteral("-"), QStringLiteral("-"));
                html += QStringLiteral("<tr><td>%1</td><td><b>%2</b></td><td>%3</td><td><b>%4</b></td></tr>")
                            .arg(left.first.toHtmlEscaped(), left.second.toHtmlEscaped(),
                                 right.first.toHtmlEscaped(), right.second.toHtmlEscaped());
            }
            html += QStringLiteral("</table>");
        }
        if (!payload.solverDiagnostics.trimmed().isEmpty())
        {
            html += QStringLiteral("<div class=\"box\"><b>求解诊断摘要：</b>%1</div>")
                        .arg(payload.solverDiagnostics.trimmed().toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
        }

        // 2. 三维视口快照与时程响应曲线
        const QString vpUri = imageToDataUriPng(payload.viewportSnapshot);
        const QString curveUri = imageToDataUriPng(payload.curveChartImage);
        if (!vpUri.isEmpty() || !curveUri.isEmpty())
        {
            html += QStringLiteral("<h2>2. 三维运动机构快照与时域响应曲线</h2>");
            if (!vpUri.isEmpty())
            {
                html += QStringLiteral("<div class=\"img-wrap\"><img src=\"%1\" width=\"620\">"
                                       "<div class=\"caption\">图 2-1 多体系统三维机构与响应场视图</div></div>")
                            .arg(vpUri);
            }
            if (!curveUri.isEmpty())
            {
                html += QStringLiteral("<div class=\"img-wrap\"><img src=\"%1\" width=\"640\">"
                                       "<div class=\"caption\">图 2-2 关键物理通道时程响应曲线</div></div>")
                            .arg(curveUri);
            }
        }

        // 3. 曲线统计结果表
        html += QStringLiteral("<h2>3. 结果曲线统计特征表</h2>");
        if (payload.curveStats.isEmpty())
        {
            html += QStringLiteral("<div class=\"box\">当前方案暂未配置可见结果曲线。</div>");
        }
        else
        {
            html += QStringLiteral(
                "<table><tr><th>曲线名称</th><th class=\"num\">点数</th><th class=\"num\">最小值 (时刻 s)</th>"
                "<th class=\"num\">最大值 (时刻 s)</th><th class=\"num\">均值 Mean</th>"
                "<th class=\"num\">有效值 RMS</th><th class=\"num\">标准差 Std</th><th class=\"num\">峰峰值 P-P</th></tr>");
            for (const auto& st : payload.curveStats)
            {
                html += QStringLiteral(
                    "<tr><td>%1</td><td class=\"num\">%2</td><td class=\"num\">%3 (%4s)</td>"
                    "<td class=\"num\">%5 (%6s)</td><td class=\"num\">%7</td>"
                    "<td class=\"num\">%8</td><td class=\"num\">%9</td><td class=\"num\">%10</td></tr>")
                            .arg(st.seriesTitle.toHtmlEscaped())
                            .arg(st.sampleCount)
                            .arg(fmtNum(st.minVal), QString::number(st.minTime, 'f', 3),
                                 fmtNum(st.maxVal), QString::number(st.maxTime, 'f', 3),
                                 fmtNum(st.meanVal), fmtNum(st.rmsVal),
                                 fmtNum(st.stdDev), fmtNum(st.peakToPeak));
            }
            html += QStringLiteral("</table>");
        }

        // 4. 频谱分析与振动噪声预测
        if (payload.fftResult.valid)
        {
            const auto& fft=payload.fftResult;
            html+=QStringLiteral("<h2>4. 频谱分析</h2><div class=\"box\"><b>%1</b>　%2 窗<br>"
                "采样点数 %3　采样率 %4 Hz　频格间距 %5 Hz　交流有效值 %6 %7")
                .arg(fft.sourceSeriesTitle.toHtmlEscaped(),fft.windowName.toHtmlEscaped(),
                     QString::number(fft.resampledCount),QString::number(fft.sampleRateHz,'g',9),
                     QString::number(fft.freqResolutionHz,'g',9),QString::number(fft.overallRmsAc,'g',9),
                     fft.sourceUnit.toHtmlEscaped());
            if (!fft.samplingNote.isEmpty()) html+=QStringLiteral("<br>")+fft.samplingNote.toHtmlEscaped();
            if (std::isfinite(fft.vibLevelDb))
                html+=QStringLiteral("<br><b>%1</b> %2 dB").arg(fft.vibLevelLabel.toHtmlEscaped()).arg(fft.vibLevelDb,0,'f',2);
            if (!fft.dbReference.isEmpty())
                html+=QStringLiteral("<br>分贝按有效值计算，基准 %1，频格显示下限 −300 dB。")
                    .arg(fft.dbReference.toHtmlEscaped());
            if (fft.hasSoundEstimate && std::isfinite(fft.soundPressureDba))
                html+=QStringLiteral("<br>1 m 半球自由场估算声压级 <b>%1 dB(A)</b>"
                    "<br>仅计入 5 Hz 至 20 kHz 且不超过采样率一半的频格。假定辐射面均匀法向响应，面积 %2 m²，辐射效率 %3。仅用于比较相同假设下的工况。")
                    .arg(fft.soundPressureDba,0,'f',2).arg(fft.radiatingAreaM2).arg(fft.radiationEfficiency);
            html+=QStringLiteral("</div>");
            if (!fft.dominantPeaks.isEmpty()) {
                html+=QStringLiteral("<table><tr><th>幅值排名</th><th class=\"num\">频格 (Hz)</th>"
                                     "<th class=\"num\">单边幅值%1</th><th class=\"num\">频级 (dB)</th></tr>")
                    .arg(fft.sourceUnit.isEmpty()?QString():QStringLiteral(" (%1)").arg(fft.sourceUnit.toHtmlEscaped()));
                for (int i=0;i<fft.dominantPeaks.size();++i) {
                    const auto& pk=fft.dominantPeaks[i];
                    html+=QStringLiteral("<tr><td>%1</td><td class=\"num\">%2</td><td class=\"num\">%3</td><td class=\"num\">%4</td></tr>")
                        .arg(QString::number(i+1),QString::number(pk.freqHz,'g',9),
                             QString::number(pk.amplitude,'g',9),QString::number(pk.levelDb,'f',2));
                }
                html+=QStringLiteral("</table>");
            }

            const QString fftUri = imageToDataUriPng(payload.spectrumChartImage);
            if (!fftUri.isEmpty())
            {
                html += QStringLiteral("<div class=\"img-wrap\"><img src=\"%1\" width=\"640\">"
                                       "<div class=\"caption\">图 4-1 瞬态非线性响应单边幅值频谱</div></div>")
                            .arg(fftUri);
            }
        }

        // 5. 外部试验数据相关性与误差对比
        if (payload.testComparison.valid)
        {
            html += QStringLiteral("<h2>5. 外部试验实测数据相关性与误差对比</h2>");
            const auto& tc = payload.testComparison;
            const auto unit=tc.valueUnit.isEmpty()?QString():QStringLiteral(" ")+tc.valueUnit.toHtmlEscaped();
            html += QStringLiteral(
                "<table><tr><th>试验序列</th><th class=\"num\">重叠窗口 (s)</th><th class=\"num\">均方根误差 RMSE</th>"
                "<th class=\"num\">平均绝对误差 MAE</th><th class=\"num\">最大绝对偏差</th>"
                "<th class=\"num\">峰值相对误差</th><th class=\"num\">相关系数 R</th></tr>"
                "<tr><td>%1</td><td class=\"num\">[%2, %3] (实测 %4 点)</td><td class=\"num\">%5</td>"
                "<td class=\"num\">%6</td><td class=\"num\">%7 (%8 s)</td>"
                "<td class=\"num\">%9%</td><td class=\"num\">%10</td></tr></table>")
                        .arg(tc.seriesName.toHtmlEscaped())
                        .arg(tc.overlapStartSec,0,'g',12)
                        .arg(tc.overlapEndSec,0,'g',12)
                        .arg(tc.overlapSamples)
                        .arg(QString::number(tc.rmse,'g',8)+unit,QString::number(tc.mae,'g',8)+unit,QString::number(tc.maxAbsError,'g',8)+unit)
                        .arg(tc.maxAbsErrorTime,0,'g',12)
                        .arg(tc.peakRelErrorPct,0,'f',2)
                        .arg(std::isfinite(tc.correlationR) ? QString::number(tc.correlationR,'f',4) : QStringLiteral("未定义"));
            html += QStringLiteral("<p>仿真绝对峰值 %1，实测绝对峰值 %2。均值误差与相关系数按实测点计算，"
                                   "最大偏差另检查两条曲线在有效区间内的折点。</p>")
                .arg(QString::number(tc.simPeakAbs,'g',8)+unit,QString::number(tc.expPeakAbs,'g',8)+unit);
        }

        // 6. 柔性体动态应力热点摘要
        if (!payload.flexHotspotSummary.trimmed().isEmpty())
        {
            html += QStringLiteral("<h2>6. 柔性体动态应力与模态贡献度摘要</h2>"
                                   "<div class=\"box\">%1</div>")
                        .arg(payload.flexHotspotSummary.trimmed().toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
        }

        html += QStringLiteral("</body></html>");
        return html;
    }

    bool MotionPostSignalAnalyzer::exportAnalysisReport(
        const QString& outputFilePath,
        const AnalysisReportPayload& payload,
        QString* outError)
    {
        if (outputFilePath.trimmed().isEmpty())
        {
            if (outError)
                *outError = QStringLiteral("报告导出路径为空。");
            return false;
        }

        QFileInfo fi(outputFilePath);
        QDir().mkpath(fi.absolutePath());
        const QString html = buildAnalysisReportHtml(payload);
        const QString ext = fi.suffix().trimmed().toLower();

        if (ext == QLatin1String("docx"))
        {
            MotionReportBuildOptions opts;
            opts.templateId = MotionReportTemplateId::StandardMultibody;
            opts.assemblyTag = payload.modelName;
            opts.companyName = QStringLiteral("迈曦软件 MxSim.Motion");
            opts.author = QStringLiteral("仿真工程师");
            return MotionReportBuilderDialog::exportTemplatedDocx(payload, opts, outputFilePath, outError);
        }

        if (ext == QLatin1String("pdf"))
        {
            QPdfWriter pdf(outputFilePath);
            pdf.setPageSize(QPageSize(QPageSize::A4));
            pdf.setPageOrientation(QPageLayout::Portrait);
            pdf.setPageMargins(QMarginsF(14.0, 14.0, 14.0, 14.0), QPageLayout::Millimeter);
            pdf.setResolution(96);
            pdf.setTitle(QStringLiteral("MxSim.Motion 多体动力学仿真分析报告 - %1").arg(payload.scenarioName));

            QPainter painter(&pdf);
            if (!painter.isActive())
            {
                if (outError)
                    *outError = QStringLiteral("无法创建 PDF 分析报告文件: %1").arg(outputFilePath);
                return false;
            }

            const QRect paintRect = painter.viewport();
            const QSizeF pageSizePx(paintRect.width(), paintRect.height());

            QTextDocument doc;
            doc.setDocumentMargin(8.0);
            doc.setHtml(html);
            doc.setPageSize(pageSizePx);

            const int pageCount = std::max(1, doc.pageCount());
            for (int page = 0; page < pageCount; ++page)
            {
                if (page > 0)
                    pdf.newPage();

                painter.save();
                const QRectF pageClip(0.0, page * pageSizePx.height(), pageSizePx.width(), pageSizePx.height());
                painter.translate(0.0, -page * pageSizePx.height());
                doc.drawContents(&painter, pageClip);
                painter.restore();
            }
            painter.end();
            return QFileInfo(outputFilePath).size() > 256;
        }

        QSaveFile out(outputFilePath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            if (outError)
                *outError = QStringLiteral("无法写入 HTML 分析报告文件: %1").arg(outputFilePath);
            return false;
        }
        out.write(html.toUtf8());
        if (!out.commit())
        {
            if (outError)
                *outError = QStringLiteral("提交 HTML 分析报告失败: %1").arg(outputFilePath);
            return false;
        }
        return true;
    }
} // namespace MxMotionExt
