#pragma execution_character_set("utf-8")

#include "MotionPostSignalAnalyzer.h"
#include "MotionReportBuilderDialog.h"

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
        constexpr double kPi = 3.14159265358979323846;

        double lerpSample(const QVector<double>& xs, const QVector<double>& ys, double x)
        {
            const int n = std::min(xs.size(), ys.size());
            if (n <= 0)
                return 0.0;
            if (n == 1 || x <= xs.front())
                return ys.front();
            if (x >= xs[n - 1])
                return ys[n - 1];

            const auto it = std::lower_bound(xs.begin(), xs.begin() + n, x);
            if (it == xs.begin())
                return ys.front();
            if (it == xs.begin() + n)
                return ys[n - 1];
            const int hi = static_cast<int>(it - xs.begin());
            const int lo = hi - 1;
            const double dt = xs[hi] - xs[lo];
            if (std::abs(dt) <= 1e-15)
                return ys[lo];
            const double alpha = (x - xs[lo]) / dt;
            return ys[lo] + alpha * (ys[hi] - ys[lo]);
        }

        // 原地基-2 Cooley-Tukey FFT（n 必须为 2 的整数次幂）
        void fftRadix2(std::vector<std::complex<double>>& a, bool invert)
        {
            const std::size_t n = a.size();
            if (n <= 1)
                return;

            for (std::size_t i = 1, j = 0; i < n; ++i)
            {
                std::size_t bit = n >> 1;
                for (; j & bit; bit >>= 1)
                    j ^= bit;
                j ^= bit;
                if (i < j)
                    std::swap(a[i], a[j]);
            }

            for (std::size_t len = 2; len <= n; len <<= 1)
            {
                const double ang = 2.0 * kPi / static_cast<double>(len) * (invert ? 1.0 : -1.0);
                const std::complex<double> wlen(std::cos(ang), std::sin(ang));
                for (std::size_t i = 0; i < n; i += len)
                {
                    std::complex<double> w(1.0, 0.0);
                    const std::size_t half = len >> 1;
                    for (std::size_t j = 0; j < half; ++j)
                    {
                        const std::complex<double> u = a[i + j];
                        const std::complex<double> v = a[i + j + half] * w;
                        a[i + j] = u + v;
                        a[i + j + half] = u - v;
                        w *= wlen;
                    }
                }
            }

            if (invert)
            {
                const double invN = 1.0 / static_cast<double>(n);
                for (auto& x : a)
                    x *= invN;
            }
        }

        // Bluestein Chirp-Z 精确任意长度 O(N log N) DFT（消除非 2^k 点数零填充频率栅栏偏移）
        std::vector<std::complex<double>> exactArbitraryFft(const std::vector<double>& realInput)
        {
            const std::size_t n = realInput.size();
            if (n == 0)
                return {};
            if ((n & (n - 1)) == 0)
            {
                std::vector<std::complex<double>> buf(n);
                for (std::size_t i = 0; i < n; ++i)
                    buf[i] = std::complex<double>(realInput[i], 0.0);
                fftRadix2(buf, false);
                return buf;
            }

            std::size_t m = 1;
            while (m < 2 * n - 1)
                m <<= 1;

            std::vector<std::complex<double>> chirp(n);
            std::vector<std::complex<double>> a(m, {0.0, 0.0});
            std::vector<std::complex<double>> b(m, {0.0, 0.0});

            for (std::size_t k = 0; k < n; ++k)
            {
                // (k^2 mod 2n) 防止大点数相位精度损失
                const std::uint64_t k2Mod = (static_cast<std::uint64_t>(k) * static_cast<std::uint64_t>(k))
                                            % (2ULL * static_cast<std::uint64_t>(n));
                const double angle = kPi * static_cast<double>(k2Mod) / static_cast<double>(n);
                chirp[k] = std::complex<double>(std::cos(angle), -std::sin(angle));
                a[k] = realInput[k] * chirp[k];
                b[k] = std::conj(chirp[k]);
                if (k > 0)
                    b[m - k] = b[k];
            }

            fftRadix2(a, false);
            fftRadix2(b, false);
            for (std::size_t i = 0; i < m; ++i)
                a[i] *= b[i];
            fftRadix2(a, true);

            std::vector<std::complex<double>> out(n);
            for (std::size_t k = 0; k < n; ++k)
                out[k] = a[k] * chirp[k];
            return out;
        }

        // IEC 61672-1 A 计权传递函数增益 R_A(f)（线性倍率，1000 Hz 归一化为 0 dB）
        double iecAWeightingLinear(double freqHz)
        {
            if (freqHz <= 1.0)
                return 0.0;
            const double f2 = freqHz * freqHz;
            const double c1 = 20.6 * 20.6;
            const double c2 = 107.7 * 107.7;
            const double c3 = 737.9 * 737.9;
            const double c4 = 12194.0 * 12194.0;
            const double num = c4 * f2 * f2;
            const double den = (f2 + c1) * std::sqrt((f2 + c2) * (f2 + c3)) * (f2 + c4);
            if (den <= 1e-30)
                return 0.0;
            // 1000 Hz 处 20*log10(R_A(1000)) = -2.000 dB -> 乘以 10^(2/20) = 1.2589254
            return (num / den) * 1.2589254117941673;
        }

        enum class PhysicalSignalClass
        {
            AccelerationMmS2,
            AccelerationMS2,
            VelocityMmS,
            VelocityMS,
            ForceN,
            Generic
        };

        PhysicalSignalClass classifySignalHint(const QString& hint)
        {
            const QString h = hint.toLower();
            if (h.contains(QStringLiteral("加速度")) || h.contains(QStringLiteral("acc"))
                || h.contains(QStringLiteral("s^2")) || h.contains(QStringLiteral("s²")))
            {
                if (h.contains(QStringLiteral("m/s")) && !h.contains(QStringLiteral("mm/s")))
                    return PhysicalSignalClass::AccelerationMS2;
                return PhysicalSignalClass::AccelerationMmS2;
            }
            if (h.contains(QStringLiteral("速度")) || h.contains(QStringLiteral("vel"))
                || h.contains(QStringLiteral("speed")) || h.contains(QStringLiteral("rate")))
            {
                if (h.contains(QStringLiteral("m/s")) && !h.contains(QStringLiteral("mm/s")))
                    return PhysicalSignalClass::VelocityMS;
                return PhysicalSignalClass::VelocityMmS;
            }
            if (h.contains(QStringLiteral("力")) || h.contains(QStringLiteral("force"))
                || h.contains(QStringLiteral("反力")) || h.contains(QStringLiteral("(n)")))
            {
                return PhysicalSignalClass::ForceN;
            }
            return PhysicalSignalClass::Generic;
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
                return QStringLiteral("0");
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
        return QStringLiteral("试验对比 %1: 重叠 %2 点 | RMSE=%3 | 峰值偏差=%4% | 相关系数 R=%5")
            .arg(seriesName)
            .arg(overlapSamples)
            .arg(fmtNum(rmse, 4))
            .arg(QString::number(peakRelErrorPct, 'f', 2))
            .arg(QString::number(correlationR, 'f', 4));
    }

    QString FftVibroAcousticResult::summaryLine() const
    {
        if (!valid)
            return QStringLiteral("频谱分析无效");
        QString peakText = QStringLiteral("无显著交流主频");
        if (!dominantPeaks.isEmpty())
        {
            QStringList items;
            for (int i = 0; i < std::min(3, dominantPeaks.size()); ++i)
            {
                items.push_back(QStringLiteral("%1 Hz · 幅值 %2")
                                    .arg(dominantPeaks[i].freqHz, 0, 'f', 2)
                                    .arg(fmtNum(dominantPeaks[i].amplitude, 3)));
            }
            peakText = QStringLiteral("主频: ") + items.join(QStringLiteral(", "));
        }
        return QStringLiteral("%1 | %2=%3 dB | 1m等效辐射噪声=%4 dBA")
            .arg(peakText, vibLevelLabel)
            .arg(vibLevelDb, 0, 'f', 1)
            .arg(soundPressureDba, 0, 'f', 1);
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
        double sum = 0.0;
        double sumSq = 0.0;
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
            sum += yi;
            sumSq += yi * yi;
            ++validCount;
        }

        s.sampleCount = validCount;
        if (validCount <= 0)
        {
            s.minVal = 0.0;
            s.maxVal = 0.0;
            return s;
        }

        const double invN = 1.0 / static_cast<double>(validCount);
        s.meanVal = sum * invN;
        s.rmsVal = std::sqrt(std::max(0.0, sumSq * invN));
        const double var = std::max(0.0, sumSq * invN - s.meanVal * s.meanVal);
        s.stdDev = std::sqrt(var);
        s.peakToPeak = s.maxVal - s.minVal;
        const double maxAbs = std::max(std::abs(s.minVal), std::abs(s.maxVal));
        s.crestFactor = (s.rmsVal > 1e-15) ? (maxAbs / s.rmsVal) : 0.0;
        return s;
    }

    TestDataComparisonResult MotionPostSignalAnalyzer::compareWithExternalCsv(
        const QVector<double>& simT,
        const QVector<double>& simY,
        const QString& csvFilePath,
        int valueColumnIndex,
        QString* outError)
    {
        TestDataComparisonResult res;
        res.sourceFilePath = csvFilePath;

        const int nSim = std::min(simT.size(), simY.size());
        if (nSim < 2)
        {
            if (outError)
                *outError = QStringLiteral("当前仿真曲线采样点不足，至少需要 2 个点，无法开展试验对比。");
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

        const int colIdx = std::max(1, valueColumnIndex);
        QString headerColName;
        const QRegularExpression sepRe(QStringLiteral("[,;\\t]+|\\s+"));
        const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), QString::SkipEmptyParts);

        struct PairSample
        {
            double t = 0.0;
            double y = 0.0;
        };
        QVector<PairSample> samples;
        samples.reserve(lines.size());

        for (const QString& rawLine : lines)
        {
            const QString line = rawLine.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('%'))
                || line.startsWith(QStringLiteral("//")))
            {
                continue;
            }

            QStringList tokens;
            if (line.contains(QLatin1Char(',')))
                tokens = line.split(QLatin1Char(','), QString::KeepEmptyParts);
            else if (line.contains(QLatin1Char(';')))
                tokens = line.split(QLatin1Char(';'), QString::KeepEmptyParts);
            else if (line.contains(QLatin1Char('\t')))
                tokens = line.split(QLatin1Char('\t'), QString::KeepEmptyParts);
            else
                tokens = line.split(sepRe, QString::SkipEmptyParts);

            if (tokens.size() <= colIdx)
                continue;

            bool okT = false;
            bool okY = false;
            const double tv = tokens[0].trimmed().toDouble(&okT);
            const double yv = tokens[colIdx].trimmed().toDouble(&okY);
            if (!okT || !okY || !std::isfinite(tv) || !std::isfinite(yv))
            {
                if (samples.isEmpty() && headerColName.isEmpty())
                    headerColName = tokens[colIdx].trimmed().remove(QLatin1Char('"'));
                continue;
            }
            samples.push_back({tv, yv});
        }

        if (samples.size() < 2)
        {
            if (outError)
                *outError = QStringLiteral("试验文件未解析到至少 2 行有效的时间与数值序列，列索引=%1。").arg(colIdx + 1);
            return res;
        }

        std::sort(samples.begin(), samples.end(), [](const PairSample& a, const PairSample& b) {
            return a.t < b.t;
        });

        res.expT.reserve(samples.size());
        res.expY.reserve(samples.size());
        for (const auto& sp : samples)
        {
            res.expT.push_back(sp.t);
            res.expY.push_back(sp.y);
        }

        const QString baseName = QFileInfo(csvFilePath).completeBaseName();
        res.seriesName = headerColName.isEmpty()
            ? QStringLiteral("试验 · %1").arg(baseName)
            : QStringLiteral("试验 · %1 · %2").arg(baseName, headerColName);

        const double tStart = std::max(simT.front(), res.expT.front());
        const double tEnd = std::min(simT[nSim - 1], res.expT.back());
        if (tEnd <= tStart + 1e-12)
        {
            if (outError)
            {
                *outError = QStringLiteral("试验数据时间区间 %1 ~ %2 s 与仿真时间区间 %3 ~ %4 s 无有效重叠。")
                                .arg(res.expT.front(), 0, 'g', 6)
                                .arg(res.expT.back(), 0, 'g', 6)
                                .arg(simT.front(), 0, 'g', 6)
                                .arg(simT[nSim - 1], 0, 'g', 6);
            }
            return res;
        }

        // 选取重叠窗口内的评估时刻（优先使用重叠区内试验采样时刻，若少于 16 点则加密均匀采样）
        QVector<double> evalT;
        for (double te : res.expT)
        {
            if (te >= tStart - 1e-12 && te <= tEnd + 1e-12)
                evalT.push_back(std::clamp(te, tStart, tEnd));
        }
        if (evalT.size() < 16)
        {
            evalT.clear();
            const int nGrid = std::max(64, std::min(512, nSim));
            for (int i = 0; i < nGrid; ++i)
                evalT.push_back(tStart + (tEnd - tStart) * static_cast<double>(i) / static_cast<double>(nGrid - 1));
        }

        const int m = evalT.size();
        double sumSqErr = 0.0;
        double sumAbsErr = 0.0;
        double maxErr = 0.0;
        double maxErrT = tStart;
        double simMaxAbs = 0.0;
        double expMaxAbs = 0.0;
        double sumSim = 0.0;
        double sumExp = 0.0;

        QVector<double> sVals(m), eVals(m);
        for (int i = 0; i < m; ++i)
        {
            const double ti = evalT[i];
            const double sv = lerpSample(simT, simY, ti);
            const double ev = lerpSample(res.expT, res.expY, ti);
            sVals[i] = sv;
            eVals[i] = ev;
            const double err = std::abs(sv - ev);
            sumSqErr += err * err;
            sumAbsErr += err;
            if (err > maxErr)
            {
                maxErr = err;
                maxErrT = ti;
            }
            simMaxAbs = std::max(simMaxAbs, std::abs(sv));
            expMaxAbs = std::max(expMaxAbs, std::abs(ev));
            sumSim += sv;
            sumExp += ev;
        }

        const double meanSim = sumSim / static_cast<double>(m);
        const double meanExp = sumExp / static_cast<double>(m);
        double cov = 0.0;
        double varSim = 0.0;
        double varExp = 0.0;
        for (int i = 0; i < m; ++i)
        {
            const double ds = sVals[i] - meanSim;
            const double de = eVals[i] - meanExp;
            cov += ds * de;
            varSim += ds * ds;
            varExp += de * de;
        }

        res.valid = true;
        res.overlapSamples = m;
        res.overlapStartSec = tStart;
        res.overlapEndSec = tEnd;
        res.rmse = std::sqrt(sumSqErr / static_cast<double>(m));
        res.mae = sumAbsErr / static_cast<double>(m);
        res.maxAbsError = maxErr;
        res.maxAbsErrorTime = maxErrT;
        res.simPeakAbs = simMaxAbs;
        res.expPeakAbs = expMaxAbs;
        const double denomPeak = std::max({expMaxAbs, simMaxAbs, 1e-12});
        res.peakRelErrorPct = std::abs(simMaxAbs - expMaxAbs) / denomPeak * 100.0;
        const double denomCorr = std::sqrt(varSim * varExp);
        res.correlationR = (denomCorr > 1e-15) ? std::clamp(cov / denomCorr, -1.0, 1.0) : 1.0;
        return res;
    }

    FftVibroAcousticResult MotionPostSignalAnalyzer::computeFftAndVibroAcoustics(
        const QVector<double>& t,
        const QVector<double>& y,
        const QString& quantityHint,
        double radiatingAreaM2,
        double radiationEfficiency,
        QString* outError)
    {
        FftVibroAcousticResult out;
        out.sourceSeriesTitle = quantityHint;

        const int rawCount = std::min(t.size(), y.size());
        if (rawCount < 8)
        {
            if (outError)
                *outError = QStringLiteral("时程曲线采样点数不足：当前 %1 点，频谱分析至少需要 8 个采样点。").arg(rawCount);
            return out;
        }

        const double t0 = t.front();
        const double t1 = t[rawCount - 1];
        const double duration = t1 - t0;
        if (duration <= 1e-12)
        {
            if (outError)
                *outError = QStringLiteral("时程曲线总时长为 0，无法计算频谱。");
            return out;
        }

        // 等步长重采样：保持精确物理采样率 fs = (N - 1) / T，避免变步长求解器的非均匀时间网格失真
        const int nSamples = std::clamp(rawCount, 16, 16384);
        const double dt = duration / static_cast<double>(nSamples - 1);
        const double fs = 1.0 / dt;

        std::vector<double> uniformY(static_cast<std::size_t>(nSamples), 0.0);
        double meanY = 0.0;
        for (int i = 0; i < nSamples; ++i)
        {
            const double ti = t0 + static_cast<double>(i) * dt;
            const double yi = lerpSample(t, y, ti);
            uniformY[static_cast<std::size_t>(i)] = std::isfinite(yi) ? yi : 0.0;
            meanY += uniformY[static_cast<std::size_t>(i)];
        }
        meanY /= static_cast<double>(nSamples);

        // 去直流分量并施加周期型 Hann 窗（抑制瞬态截断频谱泄漏，同时保持周期信号精确落格）
        std::vector<double> windowed(static_cast<std::size_t>(nSamples), 0.0);
        double winSum = 0.0;
        double acSqSum = 0.0;
        for (int i = 0; i < nSamples; ++i)
        {
            const double ac = uniformY[static_cast<std::size_t>(i)] - meanY;
            acSqSum += ac * ac;
            const double w = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(nSamples)));
            windowed[static_cast<std::size_t>(i)] = ac * w;
            winSum += w;
        }

        const double overallRmsAc = std::sqrt(acSqSum / static_cast<double>(nSamples));
        const auto spectrum = exactArbitraryFft(windowed);
        if (spectrum.empty() || winSum <= 1e-15)
        {
            if (outError)
                *outError = QStringLiteral("FFT 频谱变换失败。");
            return out;
        }

        const PhysicalSignalClass sigClass = classifySignalHint(quantityHint);
        double refValue = 1e-6;
        switch (sigClass)
        {
        case PhysicalSignalClass::AccelerationMmS2:
            out.vibLevelLabel = QStringLiteral("振动加速度级 La");
            refValue = 1e-3; // ISO 1683: a0 = 1e-6 m/s^2 = 1e-3 mm/s^2
            break;
        case PhysicalSignalClass::AccelerationMS2:
            out.vibLevelLabel = QStringLiteral("振动加速度级 La");
            refValue = 1e-6; // ISO 1683: a0 = 1e-6 m/s^2
            break;
        case PhysicalSignalClass::VelocityMmS:
            out.vibLevelLabel = QStringLiteral("振动速度级 Lv");
            refValue = 1e-6; // ISO 1683: v0 = 1e-9 m/s = 1e-6 mm/s
            break;
        case PhysicalSignalClass::VelocityMS:
            out.vibLevelLabel = QStringLiteral("振动速度级 Lv");
            refValue = 1e-9; // ISO 1683: v0 = 1e-9 m/s
            break;
        case PhysicalSignalClass::ForceN:
            out.vibLevelLabel = QStringLiteral("动态载荷力级 Lf");
            refValue = 1.0;  // F0 = 1 N
            break;
        case PhysicalSignalClass::Generic:
            out.vibLevelLabel = QStringLiteral("动态响应级 L");
            refValue = 1e-3;
            break;
        }

        const int nBins = nSamples / 2 + 1;
        const double df = fs / static_cast<double>(nSamples);
        out.freqHz.resize(nBins);
        out.amplitude.resize(nBins);
        out.levelDb.resize(nBins);

        // 声辐射估算参数：空气特征阻抗 rho0*c0 = 413.3 Pa·s/m，1m 半球面面积 S_hemi = 2*pi*1^2 = 6.2832 m^2
        const double rhoC = 413.3;
        const double areaEff = std::clamp(radiatingAreaM2, 1e-4, 20.0);
        const double sigmaRad = std::clamp(radiationEfficiency, 0.01, 2.0);
        const double p0 = 20e-6; // 20 uPa
        double sumWeightedSoundPressureSq = 0.0;

        for (int k = 0; k < nBins; ++k)
        {
            const double fk = static_cast<double>(k) * df;
            const double mag = std::abs(spectrum[static_cast<std::size_t>(k)]);
            double amp = 0.0;
            if (k == 0)
            {
                amp = std::abs(meanY);
            }
            else if (k == nSamples / 2 && (nSamples % 2 == 0))
            {
                amp = mag / winSum;
            }
            else
            {
                amp = (2.0 * mag) / winSum;
            }

            out.freqHz[k] = fk;
            out.amplitude[k] = amp;
            const double rmsBin = (k == 0) ? amp : (amp / std::sqrt(2.0));
            out.levelDb[k] = 20.0 * std::log10(std::max(rmsBin, refValue * 1e-3) / refValue);

            if (k > 0 && fk >= 5.0)
            {
                // 将当前频线幅值折算为等效振动表面法向速度有效值 v_rms (m/s)
                double vRmsMS = 0.0;
                switch (sigClass)
                {
                case PhysicalSignalClass::AccelerationMmS2:
                    vRmsMS = (rmsBin * 1e-3) / (2.0 * kPi * fk);
                    break;
                case PhysicalSignalClass::AccelerationMS2:
                    vRmsMS = rmsBin / (2.0 * kPi * fk);
                    break;
                case PhysicalSignalClass::VelocityMmS:
                    vRmsMS = rmsBin * 1e-3;
                    break;
                case PhysicalSignalClass::VelocityMS:
                    vRmsMS = rmsBin;
                    break;
                case PhysicalSignalClass::ForceN:
                    // 典型精密机座结构导纳 Y ~ 2.5e-4 m/(s·N)
                    vRmsMS = rmsBin * 2.5e-4;
                    break;
                case PhysicalSignalClass::Generic:
                    vRmsMS = rmsBin * 1e-3;
                    break;
                }

                // 辐射声功率 W_k = rho0 * c0 * S_rad * sigma_rad * v_rms^2
                // 1 m 半球自由场声强 I_k = W_k / (2*pi*r^2)，声压均方 p_k^2 = rho0 * c0 * I_k
                const double soundPowerW = rhoC * areaEff * sigmaRad * (vRmsMS * vRmsMS);
                const double pSq = rhoC * (soundPowerW / (2.0 * kPi * 1.0 * 1.0));
                const double aGain = iecAWeightingLinear(fk);
                // Hann 窗等效噪声带宽修正 (ENBW = 1.5 bins -> 避免相邻谱线重复累加能量除以 1.5)
                sumWeightedSoundPressureSq += (pSq * aGain * aGain) / 1.5;
            }
        }

        // 提取局部谱峰 Top-5（排除直流 k=0）
        QVector<FftVibroAcousticResult::PeakItem> candidates;
        for (int k = 1; k < nBins; ++k)
        {
            const double prevAmp = (k > 1) ? out.amplitude[k - 1] : 0.0;
            const double nextAmp = (k + 1 < nBins) ? out.amplitude[k + 1] : 0.0;
            if (out.amplitude[k] >= prevAmp && out.amplitude[k] >= nextAmp && out.amplitude[k] > 1e-15)
            {
                // 抛物线三点插值精化主频位置（消除离散栅栏误差）
                double refinedFreq = out.freqHz[k];
                double refinedAmp = out.amplitude[k];
                if (k > 1 && k + 1 < nBins)
                {
                    const double a1 = std::log(std::max(1e-20, out.amplitude[k - 1]));
                    const double a2 = std::log(std::max(1e-20, out.amplitude[k]));
                    const double a3 = std::log(std::max(1e-20, out.amplitude[k + 1]));
                    const double denom = a1 - 2.0 * a2 + a3;
                    if (std::abs(denom) > 1e-12)
                    {
                        const double delta = std::clamp(0.5 * (a1 - a3) / denom, -0.5, 0.5);
                        refinedFreq = (static_cast<double>(k) + delta) * df;
                        refinedAmp = std::exp(a2 - 0.25 * (a1 - a3) * delta);
                    }
                }
                const double peakRms = refinedAmp / std::sqrt(2.0);
                const double peakDb = 20.0 * std::log10(std::max(peakRms, refValue * 1e-3) / refValue);
                candidates.push_back({refinedFreq, refinedAmp, peakDb});
            }
        }

        std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
            return a.amplitude > b.amplitude;
        });
        if (candidates.size() > 5)
            candidates.resize(5);

        out.valid = true;
        out.resampledCount = nSamples;
        out.sampleRateHz = fs;
        out.freqResolutionHz = df;
        out.dominantPeaks = candidates;
        out.overallRmsAc = overallRmsAc;
        out.vibLevelDb = 20.0 * std::log10(std::max(overallRmsAc, refValue * 1e-3) / refValue);
        out.soundPressureDba = 10.0 * std::log10(std::max(sumWeightedSoundPressureSq, p0 * p0 * 0.01) / (p0 * p0));
        return out;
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
            "body { font-family: 'Source Han Sans SC', '思源黑体', 'Microsoft YaHei', 'PingFang SC', sans-serif; color: #1f2937; margin: 24px 32px; line-height: 1.55; }"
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
            ".caption { font-size: 12px; color: #64748b; margin-top: 4px; }"
            "</style></head><body>")
                    .arg(payload.scenarioName.toHtmlEscaped());

        html += QStringLiteral("<h1>MxSim.Motion 多体系统动力学仿真分析报告</h1>");
        html += QStringLiteral("<div class=\"meta\">模型名称：<b>%1</b> &nbsp;|&nbsp; 分析方案：<b>%2</b> &nbsp;|&nbsp; "
                               "求解类型：<b>%3</b> &nbsp;|&nbsp; 时长与步长：<b>%4 s / %5 s · %6 帧</b> &nbsp;|&nbsp; 生成时间：%7</div>")
                    .arg(payload.modelName.isEmpty() ? QStringLiteral("当前多体模型") : payload.modelName.toHtmlEscaped(),
                         payload.scenarioName.isEmpty() ? QStringLiteral("默认方案") : payload.scenarioName.toHtmlEscaped(),
                         payload.analysisTypeLabel.isEmpty() ? QStringLiteral("动力学分析") : payload.analysisTypeLabel.toHtmlEscaped(),
                         QString::number(payload.totalTimeSec, 'g', 6),
                         QString::number(payload.stepSizeSec, 'g', 6),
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
                "<table><tr><th>曲线名称</th><th class=\"num\">点数</th><th class=\"num\">最小值与时刻 s</th>"
                "<th class=\"num\">最大值与时刻 s</th><th class=\"num\">均值 Mean</th>"
                "<th class=\"num\">有效值 RMS</th><th class=\"num\">标准差 Std</th><th class=\"num\">峰峰值 P-P</th></tr>");
            for (const auto& st : payload.curveStats)
            {
                html += QStringLiteral(
                    "<tr><td>%1</td><td class=\"num\">%2</td><td class=\"num\">%3 · %4s</td>"
                    "<td class=\"num\">%5 · %6s</td><td class=\"num\">%7</td>"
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
            html += QStringLiteral("<h2>4. 瞬态非线性 FFT 频谱与振动噪声级评估</h2>");
            html += QStringLiteral(
                "<div class=\"box\">重采样点数：<b>%1</b> &nbsp;|&nbsp; 等效采样率：<b>%2 Hz</b> &nbsp;|&nbsp; "
                "频率分辨率：<b>%3 Hz</b> &nbsp;|&nbsp; 交流有效值 RMS：<b>%4</b><br>"
                "<b>%5：</b>%6 dB &nbsp;|&nbsp; <b>1 m 半球自由场等效辐射声压级：</b>%7 dBA</div>")
                        .arg(payload.fftResult.resampledCount)
                        .arg(payload.fftResult.sampleRateHz, 0, 'f', 2)
                        .arg(payload.fftResult.freqResolutionHz, 0, 'f', 3)
                        .arg(fmtNum(payload.fftResult.overallRmsAc))
                        .arg(payload.fftResult.vibLevelLabel.toHtmlEscaped())
                        .arg(payload.fftResult.vibLevelDb, 0, 'f', 2)
                        .arg(payload.fftResult.soundPressureDba, 0, 'f', 2);

            if (!payload.fftResult.dominantPeaks.isEmpty())
            {
                html += QStringLiteral("<table><tr><th>阶次</th><th class=\"num\">特征频率 Hz</th>"
                                       "<th class=\"num\">单边幅值</th><th class=\"num\">分贝级 dB</th></tr>");
                for (int i = 0; i < payload.fftResult.dominantPeaks.size(); ++i)
                {
                    const auto& pk = payload.fftResult.dominantPeaks[i];
                    html += QStringLiteral("<tr><td>第 %1 主频</td><td class=\"num\">%2</td>"
                                           "<td class=\"num\">%3</td><td class=\"num\">%4</td></tr>")
                                .arg(i + 1)
                                .arg(pk.freqHz, 0, 'f', 3)
                                .arg(fmtNum(pk.amplitude))
                                .arg(pk.levelDb, 0, 'f', 2);
                }
                html += QStringLiteral("</table>");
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
            html += QStringLiteral(
                "<table><tr><th>试验序列</th><th class=\"num\">重叠窗口 s</th><th class=\"num\">均方根误差 RMSE</th>"
                "<th class=\"num\">平均绝对误差 MAE</th><th class=\"num\">最大绝对偏差</th>"
                "<th class=\"num\">峰值相对误差</th><th class=\"num\">相关系数 R</th></tr>"
                "<tr><td>%1</td><td class=\"num\">%2 ~ %3 · %4点</td><td class=\"num\">%5</td>"
                "<td class=\"num\">%6</td><td class=\"num\">%7 · %8s</td>"
                "<td class=\"num\">%9%</td><td class=\"num\">%10</td></tr></table>")
                        .arg(tc.seriesName.toHtmlEscaped())
                        .arg(tc.overlapStartSec, 0, 'f', 3)
                        .arg(tc.overlapEndSec, 0, 'f', 3)
                        .arg(tc.overlapSamples)
                        .arg(fmtNum(tc.rmse), fmtNum(tc.mae), fmtNum(tc.maxAbsError))
                        .arg(tc.maxAbsErrorTime, 0, 'f', 3)
                        .arg(tc.peakRelErrorPct, 0, 'f', 2)
                        .arg(tc.correlationR, 0, 'f', 4);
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
