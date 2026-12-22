#pragma once
#pragma execution_character_set("utf-8")
#include "CableContour.h"
#include "motion/fea/CableOutput.h"
#include <QColor>
#include <QStringList>
#include <QVector>
#include <algorithm>
#include <cmath>

namespace MxMotionExt {
// 仅为当前检查临时显示，独立保存两条时间轴，避免重采样平移极值。
struct CableHistory {
    QString unit;
    QStringList titles;
    QVector<QVector<double>> times,values;
    QVector<QColor> colors;
    bool valid() const {
        if (unit.isEmpty() || titles.isEmpty() || times.size()!=titles.size() ||
            values.size()!=titles.size() || colors.size()!=titles.size()) return false;
        for (int i=0;i<titles.size();++i)
            if (times[i].size()<2 || times[i].size()!=values[i].size()) return false;
        return true;
    }
    // 蓝线与基准各用自己的保存帧。阈值只作参考，不把帧间的极小值移到邻近帧。
    template<class Inspection> static CableHistory clearances(const Inspection& now,const Inspection* base) {
        CableHistory view;
        view.unit="mm";
        const auto append=[&](const Inspection& item,bool prior) {
            QVector<double> t,y;
            if (item.sampled.frames.size()<2) return false;
            for (const auto& w:item.sampled.frames) {
                if (!w.valid || !std::isfinite(w.seconds) || !std::isfinite(w.gapMm) ||
                    (!t.isEmpty() && t.back()>=w.seconds)) return false;
                t.append(w.seconds);y.append(w.gapMm);
            }
            const auto pair=item.self()?item.firstName+" · 自身":item.firstName+" / "+item.secondName;
            auto name=pair+" · 逐帧净距";
            if (base) name=(prior?"基准 · ":"当前 · ")+name;
            if (!item.complete) name+="（已保存时段）";
            view.titles<<name;
            view.colors.append(prior?QColor(202,105,20):QColor(18,103,193));
            view.times.append(std::move(t));view.values.append(std::move(y));
            return true;
        };
        if (!append(now,false) || (base && !append(*base,true))) return {};
        const auto threshold=now.options.thresholdMm;
        view.titles<<QString("净距阈值 %1 mm").arg(threshold,0,'g',6);
        view.colors.append(QColor(116,114,130));
        view.times.append(QVector<double>{now.from,now.to});
        view.values.append(QVector<double>{threshold,threshold});
        return view;
    }
    template<class Snapshot> static bool hasStraight(const Snapshot& snap) {
        return snap.radius() && std::any_of(snap.trace.frames.begin(),snap.trace.frames.end(),
                                          [](const auto& p){return p.value<=1.e-12;});
    }
    template<class Snapshot> static CableHistory from(const Snapshot& now,const Snapshot* base,int field=0) {
        CableHistory view;
        using Contour=MotionOcc::CableField::Contour;
        const bool percent=field==Contour::Utilization && now.radius() && now.limitMm>0.;
        if (percent && base && base->limitMm<=0.) base=nullptr;
        const bool curvature=!percent && (field==Contour::Curvature || hasStraight(now) || (base && hasStraight(*base)));
        view.unit=percent?"%":curvature?"1/mm":now.unit;
        const auto add=[&](const Snapshot& snap,bool old) {
            QVector<double> t,y;
            for (const auto& p:snap.trace.frames) {
                const double value=percent?motion::fea::cableBendPercent(p.value,snap.limitMm):
                                   snap.radius() && !curvature?1./p.value:p.value;
                if (!std::isfinite(value) || !std::isfinite(p.seconds) || (!t.isEmpty() && t.back()>=p.seconds)) return false;
                t.append(p.seconds);y.append(value);
            }
            auto title=percent?QStringLiteral("弯曲利用率"):curvature?QStringLiteral("最大曲率"):snap.title;
            if (snap.trace.globalAxis>=0) title=title.section("（",0,0);
            title=snap.object+" · "+title;
            if (base) title=(old?"基准 · ":"当前 · ")+title;
            if (!snap.trace.run.complete) title+="（已保存时段）";
            view.titles<<title;
            view.colors.append(old?QColor(202,105,20):QColor(18,103,193));
            view.times.append(std::move(t));view.values.append(std::move(y));
            return true;
        };
        if (!add(now,false) || (base && !add(*base,true))) return {};
        return view;
    }
};
} // namespace MxMotionExt
