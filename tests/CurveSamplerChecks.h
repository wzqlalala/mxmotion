#pragma once
#include "../src/MotionWorkbench/MotionCurveTicks.h"
#include "../src/MotionWorkbench/MxMotionCurveSampler.h"
#include <QTemporaryFile>

namespace MxCurveRegression {

// 无界面测试。返回首个失败场景，便于现有检查入口输出错误。
inline bool run(QString* why = nullptr)
{
    auto fail = [&](const QString& reason) { if (why) *why = reason; return false; };
    const auto force = MotionCurveTicks::labels(45000.2,45000.,2);
    if (force != QStringList{"45000.2","45000.1","45000"}) return fail("大偏置下极值标尺");
    const auto time = MotionCurveTicks::labels(0.,.001,1);
    if (time.first() != "0" || time.last() != "0.001") return fail("毫秒时间轴");
    if (MotionCurveTicks::labels(0.,20000000.,2).last().toDouble() != 20000000. ||
        MotionCurveTicks::labels(0.,.001,1) != time) return fail("时间轴独立于力单位");
    const auto adjacent = MotionCurveTicks::labels(1.,std::nextafter(1.,2.),2);
    if (adjacent.first() == adjacent.last() || !adjacent[1].isEmpty()) return fail("相邻浮点数间无中点");
    const auto tiny = MotionCurveTicks::labels(-1.e-17,20.,2);
    if (tiny.first().toDouble() != -1.e-17 || tiny.last() != "20") return fail("保留非零端点");
    {
        using namespace MotionCurveTicks;
        const auto pressure = grid(2.8,107.2,5);
        if (pressure.size()!=5) return fail("自动范围保留整格线");
        for (int i=0; i<5; ++i)
            if (pressure[i].label != QString::number(20*(i+1)) ||
                std::abs(pressure[i].position-(20.*(i+1)-2.8)/104.4)>1.e-12)
                return fail("主刻度位置与真实压力一致");
        const auto seconds = grid(0.,4.,10);
        if (seconds.size()!=9 || seconds[1].label!="0.5") return fail("半秒间隔");
        const auto ms = grid(-.0004,.0004,4);
        if (ms.size()!=5 || ms[2].label!="0" || ms[3].label.toDouble()!=.0002)
            return fail("跨零毫秒标注");
        const auto offset = grid(45000.,45000.2,4);
        if (offset.size()!=5 || offset[1].label!="45000.05") return fail("大偏置下保留步长");
        const auto adjacentTicks = grid(1.e16,std::nextafter(1.e16,2.e16),32);
        if (adjacentTicks.size()!=2 || adjacentTicks.first().label==adjacentTicks.last().label)
            return fail("极大偏置下相邻端点不重复且循环有界");
        double lo=1.e-16,hi=lo;
        expandConstant(lo,hi);
        if (!(lo>0. && lo<1.e-16 && hi>1.e-16 && hi<2.e-16) ||
            !grid(0.,std::numeric_limits<double>::infinity(),5).isEmpty())
            return fail("常值范围按量级展开并排除无穷值");
        struct TestMetrics {
            double height() const { return 15.; }
            double horizontalAdvance(const QString& text) const { return 8.*text.size(); }
        };
        const auto narrow = horizontal(45000.,45000.2,120.,4.,4.,TestMetrics{});
        if (narrow.isEmpty()) return fail("窄横轴保留可读起点");
        double right=-4.;
        for (const auto& tick:narrow) {
            if (tick.left<right || tick.left+tick.width>124.) return fail("横轴标签不得越界重叠");
            right=tick.left+tick.width+4.;
        }
    }
    using namespace MxMotionUi;
    using namespace MxMotionUi::CurveSampler;
    const auto linear = jointUnits("mm","mm/s","Revolute");
    const auto angular = jointUnits("","","Revolute");
    if (linear.position != "mm" || linear.speed != "mm/s" ||
        angular.position != "°" || angular.speed != "°/s" ||
        jointUnits("","","Translational").speed != "mm/s" || jointUnits("","","").speed == "deg/s")
        return fail("移动副和转动副的单位来源");
    PlotSeriesData sim,exp;
    sim.title = "sim";
    sim.x = {0.,1.,2.,3.,4.};
    sim.y = {10.,11.,12.,13.,14.};
    exp.title = "exp";
    exp.x = {.5,1.,1.5,2.,2.5,3.,3.5};
    exp.y = {2.,2.,100.,2.,2.,2.,3.};
    exp.isExternalTest = true;
    auto csv = [&](const QVector<PlotSeriesData>& series,double step=0.,int skip=0) {
        QString buf;
        QTextStream out(&buf);
        if (!writeCsv(out,series,"t",',',step,skip,why)) return QStringList{};
        return buf.split('\n',Qt::SkipEmptyParts);
    };
    auto duplicate = sim;
    duplicate.title = "dup";
    const auto raw = csv({sim,duplicate,exp});
    if (raw.size()!=8 || raw[0]!="t,sim,dup,试验时间(s),exp" || raw[3]!="2,12,12,1.5,100" ||
        raw.last()!=",,,3.5,3") return fail("异步采样原始导出");
    const auto thin = csv({sim,exp},0.,2);
    if (thin.size()!=4 || thin[2]!="3,13,2,2" || thin[3]!="4,14,3.5,3")
        return fail("各时间轴独立抽样与末点");
    const auto grid = csv({sim,exp},.5);
    if (grid.size()!=10 || grid[1]!="0,10," || grid[4]!="1.5,11.5,100" || grid.last()!="4,14,")
        return fail("指定网格与越界留空");
    const auto sparse = csv({sim,exp},.6,2);
    if (sparse.size()!=5 || sparse.last()!="4,14,") return fail("网格抽样末点");
    auto state = sim;
    state.discrete=true;
    if (csv({state},.5)[2]!="0.5,10") return fail("离散重采样");
    if (quoted("x,\"z\"",',')!="\"x,\"\"z\"\"\"" || quoted("x\ty",'\t')!="\"x\ty\"")
        return fail("列名转义");
    if (std::isfinite(valueAt(exp.x,exp.y,0.,false)) || std::isfinite(valueAt(exp.x,exp.y,4.,false)) ||
        nearest(exp,4.,2.,1.,1.)!=-1) return fail("测量区间以外游标");
    exp.x = {0.,1.,1.,2.};
    exp.y = {0.,1.,9.,10.};
    const auto jump = csv({sim,exp},0.,4);
    if (jump.size()!=5 || jump[2]!="4,14,1,1" || jump[3]!=",,1,9" ||
        valueAt(exp.x,exp.y,.5,false)!=.5 || valueAt(exp.x,exp.y,1.,false)!=9. ||
        valueAt(exp.x,exp.y,1.5,false)!=9.5 || nearest(exp,1.,9.,1.,1.)!=2)
        return fail("重复时间左右值与游标");
    if (valueAt(exp.x,exp.y,.5,true)!=0. || valueAt(exp.x,exp.y,1.5,true)!=9.)
        return fail("离散状态不作线性插值");
    exp.xy=true;
    exp.x={0.,1.,0.}; exp.y={0.,10.,20.};
    if (nearest(exp,0.,20.,1.,1.)!=2 || csv({exp}).last()!="0,20") return fail("回程坐标");
    exp.ordered=false;
    exp.xy=false;
    if (csv({exp},.5).last()!="0,20") return fail("非单调原序列保持行序");
    exp.ordered=true;
    exp.xy=false;
    exp.x={.1}; exp.y={std::nextafter(1.,2.)};
    if (csv({exp}).last().section(',',1,1).toDouble()!=exp.y[0]) return fail("单样本往返精度");
    exp.x.append(1.);
    if (!csv({exp}).isEmpty()) return fail("横纵坐标缺项");
    if (why) why->clear();
    return true;
}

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
    if (!result.valid || result.expY.size()!=42) {
        if (why) *why = error;
        return false;
    }
    for (int i=0; i<40; ++i) {
        if (result.expT[i+1]!=1. || result.expY[i+1]!=i) {
            if (why) *why = QStringLiteral("试验时刻相同时须保留文件顺序");
            return false;
        }
    }
    return true;
}

} // namespace MxCurveRegression
