#pragma once
#include "MotionSpectrum.h"
#include "MotionUniformGrid.h"

namespace MxMotionExt {
namespace MotionSpectrum {

// 常规帧来自求解时的方案快照。保持原始采样时刻，不用当前方案步长或平均间隔代替。
struct Options {
    int window=0;
    bool regularOnly=false;
    double step=0.;
    double area=0.;
    double efficiency=0.;
};

inline FftVibroAcousticResult evaluate(const QVector<double>& t,const QVector<double>& y,
    const QString& title,const QString& unit,const Options& settings,QString* error)
{
    if (!settings.regularOnly)
        return calculate(t,y,title,unit,settings.window,error,settings.area,settings.efficiency);
    MotionUniformGrid::Request request;
    request.step=settings.step;
    MotionUniformGrid::Result regular;
    if(!MotionUniformGrid::select(t,y,request,regular,error))return {};
    auto out=calculate(regular.t,regular.y,title,unit,settings.window,error,settings.area,settings.efficiency);
    if(out.valid)out.samplingNote=regular.note;
    return out;
}

// 现场读数限制在几行，其余峰值、分贝参考和采样说明保留在工具提示及报告中。
inline QString concise(const FftVibroAcousticResult& fft,bool estimateRequested=false)
{
    if (!fft.valid) return {};
    const auto number=[](double value){return QString::number(value,'g',6);};
    const auto unit=fft.sourceUnit.isEmpty()?QString():" "+fft.sourceUnit;
    QString text;
    if (!fft.dominantPeaks.isEmpty()) {
        const auto& peak=fft.dominantPeaks.first();
        text=QStringLiteral("主频 %1 Hz    幅值 %2").arg(number(peak.freqHz),number(peak.amplitude))+unit;
    } else text=QStringLiteral("无显著交流主频");
    if(fft.hasSoundEstimate) text+=QStringLiteral("\n估算声压级 %1 dB(A)").arg(fft.soundPressureDba,0,'f',1);
    if(estimateRequested && !fft.hasSoundEstimate) {
        if(fft.dominantPeaks.isEmpty()) text+=QStringLiteral("\n无有效交流分量，未估算声压。");
        else if (fft.dominantPeaks.first().freqHz<5. || fft.dominantPeaks.first().freqHz>20000.)
            text+=QStringLiteral("\n主峰在 5 Hz 至 20 kHz 之外，未估算声压。");
        else text+=QStringLiteral("\n频带内有效响应不足，未估算声压。");
    }
    if(!fft.samplingNote.isEmpty())
        text+=QStringLiteral("\n常规帧 %1 点    注意混叠").arg(fft.resampledCount);
    return text;
}
}
}
