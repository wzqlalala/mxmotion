#pragma once
#pragma execution_character_set("utf-8")
#include "MotionPostSignalAnalyzer.h"
#include <QTemporaryFile>
#include <QVector>
#include <cmath>

namespace MxCurveRegression {
// 同一组实测点不因仿真额外输出帧而改变均值误差，最大偏差仍覆盖折点。
template<class Analyzer>
inline bool checkComparison(QString* why)
{
    using Values = QVector<double>;
    QString error;
    bool io = true;
    const auto fail = [&](const QString& title) {
        if (why) *why = title + (error.isEmpty() ? QString() : QStringLiteral("  ") + error);
        return false;
    };
    const auto sample = [&](Values t, Values y, const QByteArray& data, int column=1, const QString& unit={}) {
        QTemporaryFile csv;
        if (!csv.open() || csv.write(data)!=data.size()) io=false;
        csv.close();
        return Analyzer::compareWithExternalCsv(t,y,csv.fileName(),column,&error,unit);
    };
    const auto close = [](double a, double b){return std::abs(a-b)<1.e-10;};
    auto r=sample({0.,1.},{0.,0.},"0,0\n.5,100\n1,0\n");
    if (!r.valid || r.overlapSamples!=3 || r.expPeakAbs!=100. || r.maxAbsErrorTime!=.5 ||
        !close(r.rmse,100./std::sqrt(3.)) || !close(r.mae,100./3.) || std::isfinite(r.correlationR) ||
        !r.summaryLine().contains("未定义")) return fail("稀疏实测脉冲、常量相关性");
    r=sample({0.,.5,1.},{0.,100.,0.},"0,0\n1,0\n");
    if (!r.valid || r.overlapSamples!=2 || r.rmse!=0. || r.mae!=0. || r.simPeakAbs!=100. ||
        r.maxAbsError!=100. || r.maxAbsErrorTime!=.5) return fail("两实测点之间的仿真峰");
    r=sample({0.,1.,2.},{0.,100.,0.},"time,a,b\n0,1,0\n1,2,\n2,3,0\n",2);
    if (!r.valid || r.overlapSamples!=2 || r.maxAbsError!=0.) return fail("缺测区间不虚构比较值");
    r=sample({0.,1.,2.},{0.,100.,0.},"0;0\n1;NaN\n2;0\n");
    if (!r.valid || r.overlapSamples!=2 || r.maxAbsError!=0.) return fail("缺测标记");
    r=sample({0.,1.,2.},{1.,2.,3.},"t\ta\tb\n0\t1\t0\n\t2\t88\n2\t3\t5\n");
    if (!r.valid || r.overlapSamples!=2 || r.mae!=0.) return fail("制表符首列缺失不移列");
    r=sample({0.,1.,2.},{0.,10.,20.},
        "time,sim,试验时间(s),\"实测,力 [N]\"\n0,1,.5,5\n1,2,1.5,15\n2,3,,\n",3,"N");
    if (!r.valid || r.rmse!=0. || r.overlapStartSec!=.5 || r.overlapEndSec!=1.5 ||
        r.expT.size()!=2 || !close(r.correlationR,1.)) return fail("多时间列与带逗号的信号名");
    r=sample({0.,.05,.1},{100.,95.,90.},"time_ms,位移 [cm]\n0,10\n50,9.5\n100,9\n",1,"mm");
    if (!r.valid || !close(r.rmse,0.) || !close(r.expT.last(),.1)) return fail("时间和测量值分别换算");
    r=sample({0.,.35},{0.,350.},"time_ms,value\n0,0\n350,350\n");
    if (!r.valid || r.overlapEndSec!=.35 || r.overlapSamples!=2 || r.rmse!=0. ||
        r.expT.last()!=350.*.001) return fail("毫秒换算后的边界舍入");
    r=sample({0.,1.},{0.,10.},"时间 (s),力 [N]\n0,0\n1,10\n",1,"mm");
    if (r.valid || !error.contains("mm") || !error.contains("N")) return fail("量纲不相容");
    r=sample({0.,1.},{10.,20.},"-1,999\n0,20\n1,10\n2,999\n");
    if (!r.valid || r.overlapSamples!=2 || r.expT.size()!=4 || r.maxAbsErrorTime!=0. ||
        r.expPeakAbs!=20. || !close(r.correlationR,-1.)) return fail("窗口外保留原值、窗口内取最早并列峰");
    r=sample({0.,1.},{0.,1.},"-1,0\n2,0\n");
    if (r.valid || !error.contains("两个不同")) return fail("不能只靠插值补齐覆盖");
    r=sample({0.,1.},{0.,1.},"1,1\n2,2\n");
    if (r.valid || !error.contains("两个不同")) return fail("重叠只有单点");
    r=sample({0.,1.},{0.,1.},"0,0\n1,1\n0,2\n1,3\n");
    if (r.valid || !error.contains("倒退")) return fail("时钟倒退不能混排");
    r=sample({0.,1.,.5},{0.,1.,2.},"0,0\n1,1\n");
    if (r.valid || error.isEmpty()) return fail("仿真时间必须严格递增");
    r=sample({0.,1.},{0.},"0,0\n1,1\n");
    if (r.valid || error.isEmpty()) return fail("仿真时间和数据长度不一致");
    r=sample({0.,1.e-14},{0.,1.e-200},"0,0\n5e-15,5e-201\n1e-14,1e-200\n");
    if (!r.valid || !close(r.correlationR,1.) || r.maxAbsError!=0.) return fail("极短有效时段与小信号");
    r=sample({0.,1.},{0.,1.e200},"0,0\n1,0\n");
    if (!r.valid || !close(r.rmse/1.e200,1./std::sqrt(2.))) return fail("大数值均方根误差");
    if (!io) return fail("试验数据临时文件写入");
    return true;
}

// 主程序检查入口可附加调用 checkImport<MxMotionExt::MotionPostSignalAnalyzer>()。
template<class Analyzer>
inline bool checkImport(QString* why = nullptr)
{
    if (!checkComparison<Analyzer>(why)) return false;
    QTemporaryFile csv;
    if (!csv.open()) return false;
    QByteArray data("0,2\n");
    for (int i=0; i<40; ++i) data += "1," + QByteArray::number(i) + "\n";
    data += "2,5\n";
    if (csv.write(data) != data.size()) return false;
    csv.close();
    QString error;
    const auto result = Analyzer::compareWithExternalCsv({0.,1.,2.},{2.,5.,5.},csv.fileName(),1,&error);
    if (!result.valid && error.contains("多个不同的数值")) return true;
    if (why) *why = QStringLiteral("主版试验同一时刻异值应提示冲突");
    return false;
}

} // namespace MxCurveRegression
