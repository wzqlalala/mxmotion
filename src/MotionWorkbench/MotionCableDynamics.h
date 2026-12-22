#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableDynamics.h"
#include "NativeCableStudy.h"

#include <QComboBox>
#include <QLabel>
#include <QSignalBlocker>

namespace MxMotionExt {

class CableDynamicReading {
    using Contour=MotionOcc::CableField::Contour;
    using History=MotionOcc::CableField::History;
    using Snapshot=MotionOcc::CableStudy::Snapshot;
    using Run=MotionOcc::RigidResult;
    using Column=MotionOcc::CableField::Column;
    using Field=MotionOcc::CableField::Quantity;
    MotionOcc::CableField::View data;
    History bends{0.};
    Field field=Field::Curvature;
    bool radius=true;

    static QString num(double v) {return QString::number(v,'g',5);}
    static QString time(double t) {return QString::number(t,'g',7)+" s";}
    int segment(int frame) const {
        const auto* row=data.row(MotionOcc::CableField::source(field),frame);
        return int(std::max_element(row,row+data.count)-row);
    }
    QString value(int frame,int e) const {
        const double v=data.value(field,frame,e);
        if (!radius) return num(v)+" N·mm";
        const auto k=data.get(Column::Curvature,frame,e);
        return k>1.e-12?num(1./k)+" mm":QStringLiteral("直线");
    }

public:
    int code=0;
    bool hasFirst() const {return radius && bends.overFrames>0;}
    bool checkBends() const {return radius;}
    double firstTime() const {return bends.firstOverTimeS;}
    void reset() {*this=CableDynamicReading{};}

    bool bind(const Run& run,const MotionOcc::NativeMotionDocument& doc,int id,QComboBox* selector,
              Snapshot& signal,QString& error) {
        namespace F=MotionOcc::CableField;
        const QSignalBlocker block(selector);
        const int preferred=selector->currentData().toInt();
        selector->clear();
        reset();
        data=F::read(run,id);
        if (!F::validate(data,run) || !data.history(run,bends)) {
            error="没有完整的分段结果，请重新求解。";
            return false;
        }
        if (data.supports(Field::Utilization)) selector->addItem("弯曲利用率 (%)",int(Contour::Utilization));
        selector->addItem("曲率 (1/mm)",int(Contour::Curvature));
        selector->addItem("弯矩 (N·mm)",int(Contour::Moment));
        if (data.supports(Field::TorsionalMoment)) selector->addItem("扭矩 (N·mm)",int(Contour::Torsion));
        selector->setCurrentIndex(std::max(0,selector->findData(preferred)));
        code=selector->currentData().toInt();
        radius=code==Contour::Utilization || code==Contour::Curvature;
        field=code==Contour::Utilization?Field::Utilization:code==Contour::Curvature?Field::Curvature:
              code==Contour::Moment?Field::Moment:Field::TorsionalMoment;
        const auto key=radius?"PeakCurvature":code==Contour::Moment?"MaxBendingMoment":"MaxTorsionalMoment";
        return MotionOcc::CableStudy::capture(run,doc,id,key,signal,error);
    }

    // 读取实际保存帧。时程中的全线极值、段号和颜色来自同一批结果。
    bool show(QLabel* label,const Snapshot& s,int i,double displayed) const {
        if (i<0 || i>=data.frames || s.peak<0 || s.peak>=data.frames ||
            s.trace.frames.size()!=std::size_t(data.frames)) return false;
        const int now=segment(i),peak=segment(s.peak);
        const double t=s.trace.frames[std::size_t(i)].seconds;
        const bool nearFrame=std::abs(t-displayed)>1.e-9*std::max(1.,std::abs(t));
        const auto current=nearFrame?QStringLiteral("近帧"):QStringLiteral("当前");
        QString text=QString("%1  %2   第 %3 段").arg(current,value(i,now)).arg(now+1);
        text+=QString("\n%1  %2   第 %3 段").arg(radius?"最小半径":"最大值",value(s.peak,peak)).arg(peak+1);
        text+="\n峰值时刻  "+time(s.time());
        if (radius && bends.hasLimit()) {
            text+=QString("\n下限  %1 mm   %2").arg(num(data.limit),
                bends.overFrames?QString("超限 %1 帧").arg(bends.overFrames):QStringLiteral("未超限"));
            if (code==Contour::Utilization) {
                text+=QString("\n利用率  %1%   峰值 %2%").arg(num(data.value(field,i,now)),num(data.value(field,s.peak,peak)));
            }
        }
        if (!s.trace.run.complete) text+="\n仅统计已保存时段";
        QString tip=QString("第 %1 / %2 帧，%3\n单元由首端向尾端编号，共 %4 段。").arg(i+1).arg(data.frames).arg(time(t)).arg(data.count);
        if (radius) {
            tip+=QString("\n本帧最小半径处距首端 %1 mm。").arg(num(data.get(Column::Station,i,now)));
            if (hasFirst()) tip+="\n首次超限  "+time(firstTime());
        }
        if (nearFrame) tip+="\n回放插值位置的读数取最近保存帧。";
        const bool changed=label->text().count('\n')!=text.count('\n');
        if (label->text()!=text) label->setText(text);
        label->setToolTip(tip);
        return changed;
    }
};
} // namespace MxMotionExt
