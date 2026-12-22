#pragma once
#include "../../GUI/src/Extensions/Motion/MotionCurveTicks.h"
#include <QVector>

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
    return true;
}

} // namespace MxCurveRegression
