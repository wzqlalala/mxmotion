#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace MotionOcc {
// 分段工况共用全局起点和连续状态。首段由方案原有步长控制，末段跟随方案结束时刻。
// changes 只描述后续各段的起点及输出间隔，不存重复、可互相矛盾的时间字段。
struct NativeOutputSchedule {
    std::vector<double> frames;
    double maxInternalStep=0.;
    int segments=1;
    bool read(const QJsonObject& scenario,double end,double firstStep,QString& error,bool expand=true)
    {
        const auto changes=scenario.value("outputChanges");
        const auto maximum=scenario.value("maxInternalStep");
        frames.clear();
        segments=1;
        maxInternalStep=0.;
        if (changes.isUndefined() && maximum.isUndefined()) return true;
        const auto type=scenario.value("analysisType").toString("Dynamic");
        const bool dynamic=type=="Dynamic" || type=="PreloadedDynamics";
        if (!std::isfinite(end) || !std::isfinite(firstStep) || end<=0 || firstStep<=0) {
            error="请确认方案的结束时间和首段输出间隔";return false;
        }
        if (!maximum.isUndefined()) {
            maxInternalStep=maximum.toDouble(-1.);
            if (!(maxInternalStep>0.) || !std::isfinite(maxInternalStep)) {
                error="最大动力学步长须为正数";return false;
            }
            if (dynamic && (!std::isfinite(end/maxInternalStep) || end/maxInternalStep>1.e8 ||
                maxInternalStep<=1.e-12 || maxInternalStep<=256.*std::numeric_limits<double>::epsilon()*end)) {
                error="要求的内部积分步数过多或精度不足，请核对方案时长、时间单位和最大动力学步长";return false;
            }
        }
        if (changes.isUndefined()) return true;
        if (!changes.isArray() || changes.toArray().size()>9999) {
            error="分段输出格式不正确或段数超过一万";return false;
        }
        const auto stages=changes.toArray();
        if (stages.isEmpty()) return true;
        if (!dynamic && type!="Kinematic") {
            error="分段输出用于动力学和运动学，请先清除分段设置再切换分析类型";return false;
        }
        const double tol=std::max(1.e-12,256.*std::numeric_limits<double>::epsilon()*std::max(1.,end));
        double start=0.,step=firstStep;
        int total=0;
        segments=1+stages.size();
        if (expand) frames.push_back(0.);
        for (int k=0;k<segments;++k) {
            const auto next=k<stages.size()?stages.at(k).toObject():QJsonObject{};
            const double finish=k<stages.size()?next.value("time").toDouble(-1.):end;
            const double span=finish-start;
            if (!std::isfinite(finish) || span<=tol || (k<stages.size() && finish>=end-tol)) {
                error=QStringLiteral("第 %1 段的时间范围不正确，请按递增顺序填写总时长以内的分界时间").arg(k+1);return false;
            }
            if (!std::isfinite(step) || step<=tol || step>span+tol || span/step>1000000.+1.e-8) {
                error=QStringLiteral("第 %1 段输出间隔无效，请核对时长与单位").arg(k+1);return false;
            }
            const int count=std::max(1,int(std::ceil((span-tol)/step)));
            if (count>1000000-total) {
                error="所有分段合计超过一百万个输出间隔，请增大间隔或缩短时长";return false;
            }
            total+=count;
            if (expand) {
                for (int i=1;i<count;++i) frames.push_back(start+i*step);
                frames.push_back(finish);
            }
            start=finish;
            step=next.value("stepSize").toDouble(-1.);
        }
        return true;
    }
};
} // namespace MotionOcc
