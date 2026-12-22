#pragma once
#include "MotionPostSignalAnalyzer.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

namespace MxMotionExt {
namespace MotionSpectrum {
constexpr double kPi=3.14159265358979323846;

// 原地基-2 Cooley-Tukey FFT（n 必须为 2 的整数次幂）
inline void fftRadix2(std::vector<std::complex<double>>& a, bool invert)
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
                // 长记录定期重算相位，限制递推旋转因子的累计误差。
                if (j && !(j & 255)) w = {std::cos(ang*j),std::sin(ang*j)};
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
inline std::vector<std::complex<double>> exactArbitraryFft(const std::vector<double>& realInput)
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


// 未明确声明线速度或线加速度时不计算辐射。相对分贝与总振级分开保留。
struct Reference {
    QString db, label;
    double value=1.;
    double toSI=0.;
    bool acceleration=false;
};

inline Reference reference(QString unit)
{
    const auto u=unit.trimmed().remove(' ').replace(QStringLiteral("²"),QStringLiteral("^2"));
    if (u=="mm/s^2" || u=="mm/s2")
        return {"1e-3 mm/s²","振动加速度级 La",1.e-3,.001,true};
    if (u=="m/s^2" || u=="m/s2")
        return {"1e-6 m/s²","振动加速度级 La",1.e-6,1.,true};
    if (u=="mm/s") return {"1e-6 mm/s","振动速度级 Lv",1.e-6,.001};
    if (u=="m/s") return {"1e-9 m/s","振动速度级 Lv",1.e-9,1.};
    if (u=="N") return {"1 N","力级",1.};
    if (u=="kN") return {"0.001 kN","力级",.001};
    return {unit.isEmpty() ? QStringLiteral("相对 1 输入单位") : QStringLiteral("相对 1 ")+unit,{}};
}

// 以 1 kHz 为基准的 A 计权幅值增益。用分离因子避免大频率的高次幂溢出。
inline double aWeight(double hz)
{
    return 1.2589254117941673 * std::pow(hz/std::hypot(hz,20.6),2)
        * (hz/std::hypot(hz,107.7)) * (hz/std::hypot(hz,737.9))
        * std::pow(12194./std::hypot(hz,12194.),2);
}

inline double windowValue(int window,double angle)
{
    switch (window) {
    case 0: return .5-.5*std::cos(angle);
    case 1: return .54-.46*std::cos(angle);
    case 2: return .42-.5*std::cos(angle)+.08*std::cos(2.*angle);
    default: return 1.;
    }
}

inline void selectPeaks(FftVibroAcousticResult& out,bool alternating)
{
    const auto& a=out.amplitude;
    const double maxAc=*std::max_element(a.cbegin()+1,a.cend());
    const double tolerance=maxAc*std::numeric_limits<double>::epsilon()*128.*
                           std::log2(double(out.resampledCount));
    // 对交替正负的纯奈奎斯特信号，周期窗的双侧旁瓣在邻格重叠。
    // 显示原始末格，避免对平顶或边缘套用对数抛物线造成虚高峰。
    for (int k=alternating?a.size()-1:1; k<a.size(); ++k) {
        if (!(a[k]>tolerance)) continue;
        if (k>1 && !alternating && a[k-1]-a[k]>tolerance) continue;
        if (k+1<a.size() && a[k]-a[k+1]<=tolerance) continue;
        auto& peaks=out.dominantPeaks;
        int pos=0;
        while (pos<peaks.size() && peaks[pos].amplitude>=a[k]) ++pos;
        if (pos>=5) continue;
        peaks.insert(pos,FftVibroAcousticResult::PeakItem{out.freqHz[k],a[k],out.levelDb[k]});
        if (peaks.size()>5) peaks.removeLast();
    }
}

inline FftVibroAcousticResult calculate(const QVector<double>& t,const QVector<double>& y,
    const QString& title,const QString& unit,int window,QString* error,
    double area=0.,double efficiency=0.)
{
    if (error) error->clear();
    auto fail=[&](const QString& message) {
        if (error) *error=message;
        return FftVibroAcousticResult{};
    };
    if (window<0 || window>3) return fail("频谱窗类型无效。");
    const int n=t.size();
    if (n!=y.size()) return fail("时间与测量值的点数不一致。");
    if (n<8) return fail("频谱分析至少需要 8 个采样点。");
    for (int i=0;i<n;++i) {
        if (!std::isfinite(t[i]) || !std::isfinite(y[i]))
            return fail("时程含缺测或无效值，请选择连续有效的区间。");
        if (i && t[i]==t[i-1]) return fail("时程含重复时刻，请分开选择事件前后的区间。");
        if (i && t[i]<t[i-1]) return fail("频谱分析要求时间严格递增。");
    }
    const double dt=(t.back()-t.front())/(n-1);
    const double fs=1./dt,df=fs/n;
    if (!(dt>0.) || !std::isfinite(fs) || !(df>0.))
        return fail("时程跨度或采样率超出数值范围。");
    const double rounding=8.*std::numeric_limits<double>::epsilon()*
                          std::max(std::abs(t.front()),std::abs(t.back()));
    const double tolerance=std::min(.001*dt,1.e-8*dt+rounding);
    for (int i=1;i<n;++i)
        if (std::abs((t[i]-t[i-1])-dt)>tolerance)
            return fail("频谱分析需要等间隔采样，请选择等步长区间或先重采样。");

    FftVibroAcousticResult out;
    out.sourceSeriesTitle=title;
    out.sourceUnit=unit.trimmed();
    out.resampledCount=n;
    out.sampleRateHz=fs;
    out.freqResolutionHz=df;
    static const QStringList names{"周期 Hann","周期 Hamming","周期 Blackman","矩形"};
    out.windowName=names[window];
    const auto ref=reference(out.sourceUnit);
    out.dbReference=ref.db;
    out.vibLevelLabel=ref.label;

    const auto rangeError=QStringLiteral("频谱结果超出数值范围，请调整输入单位。");
    try {
        // 用相对首点的补偿求和保留大偏置上的微小波动。常值输入的交流分量严格为零。
        double sum=0.,correction=0.;
        bool alternating=n%2==0 && y[0]!=y[1];
    const double alternatingTol=std::abs(y[1]-y[0])*std::sqrt(std::numeric_limits<double>::epsilon());
        for (int i=0;i<n;++i) {
            const double offset=(y[i]-y[0])-correction;
            const double next=sum+offset;
            correction=(next-sum)-offset;
            sum=next;
            if (std::abs(y[i]-y[i%2])>alternatingTol) alternating=false;
        }
        if (!std::isfinite(sum)) return fail(rangeError);
        const double meanOffset=sum/n;
        const double dc=std::abs(y[0]+meanOffset);
        std::vector<double> data(n);
        double sumW=0.,sumW2=0.,norm=0.;
        for (int i=0;i<n;++i) {
            const double value=(y[i]-y[0])-meanOffset;
            const double w=windowValue(window,2.*kPi*i/n);
            sumW+=w;
            sumW2+=w*w;
            data[i]=value*w;
            norm=std::hypot(norm,value);
        }
        out.overallRmsAc=norm/std::sqrt(double(n));
        if (!std::isfinite(out.overallRmsAc)) return fail(rangeError);
        if (!ref.label.isEmpty() && out.overallRmsAc>0.)
            out.vibLevelDb=20.*(std::log10(out.overallRmsAc)-std::log10(ref.value));

        const auto spectrum=exactArbitraryFft(data);
        const int bins=n/2+1;
        out.freqHz.resize(bins);
        out.amplitude.resize(bins);
        out.levelDb.resize(bins);
        out.psd.resize(bins);
        const bool radiate=ref.toSI>0. && area>0. && efficiency>0. &&
                           std::isfinite(area) && std::isfinite(efficiency);
        // 分析频带外的纯音可能只在带内留下舍入残量。不要将其误报为辐射声压。
        const double roundoffLevel=out.overallRmsAc*std::numeric_limits<double>::epsilon()*
                                   128.*std::log2(double(n));
        // 本估算只积算 5 Hz 至 20 kHz 范围内的有效频格，最多到当前奈奎斯特频率。
    const auto inBand=[](double f){return f>=5.*(1.-1.e-12) && f<=20000.*(1.+1.e-12);};
    double weightedVelocity=0.;
        for (int k=0;k<bins;++k) {
            const double f=k*df;
            const bool paired=k>0 && 2*k!=n;
            const double magnitude=std::abs(spectrum[k]);
            const double amp=k==0?dc:(magnitude/sumW)*(paired?2.:1.);
            const double rms=paired?amp/std::sqrt(2.):amp;
            // 幅值谱恢复输入均值。PSD 则保留去均值后加窗的所有频格，包含窗引起的零频残量。
            // PSD 乘格距求和等于 sum((w*交流)^2)/sum(w^2)，不把相干幅值当作频带能量。
            const double densityRoot=(magnitude/std::sqrt(sumW2))/std::sqrt(fs);
            const double density=densityRoot*densityRoot*(paired?2.:1.);
            if (!std::isfinite(amp) || !std::isfinite(density)) return fail(rangeError);
            out.freqHz[k]=f;
            out.amplitude[k]=amp;
            out.psd[k]=density;
            out.levelDb[k]=rms>0.?std::max(-300.,20.*(std::log10(rms)-std::log10(ref.value))):-300.;
            if (radiate && inBand(f) && rms>roundoffLevel) {
                double velocity=std::sqrt(density)*std::sqrt(df)*ref.toSI;
                if (ref.acceleration) velocity=velocity/f/(2.*kPi);
                weightedVelocity=std::hypot(weightedVelocity,velocity*aWeight(f));
            }
        }
        selectPeaks(out,alternating);
        // 旧入口的估计基于指定面积、效率、法向响应和一米半球自由场。
        // 带外主峰经窗泄漏进带内时，不用残余旁瓣单独作声压判断。
    if (radiate && !out.dominantPeaks.isEmpty() && inBand(out.dominantPeaks.first().freqHz)
        && weightedVelocity>0. && std::isfinite(weightedVelocity)) {
            out.soundPressureDba=20.*(std::log10(413.3/20.e-6)+std::log10(weightedVelocity))
                +10.*(std::log10(area)+std::log10(efficiency)-std::log10(2.*kPi));
            out.radiatingAreaM2=area;
            out.radiationEfficiency=efficiency;
            out.hasSoundEstimate=true;
        }
        out.valid=true;
        return out;
    } catch (const std::bad_alloc&) {
        return fail("内存不足，请缩短频谱分析区间。");
    } catch (const std::length_error&) {
        return fail("采样点数超出可分配范围，请缩短频谱分析区间。");
    }
}
} // namespace MotionSpectrum
} // namespace MxMotionExt
