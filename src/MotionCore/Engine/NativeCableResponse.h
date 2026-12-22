#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableStudy.h"
#include "NativeCableMaterial.h"
#include "motion/fea/CableCycleStudy.h"
#include "motion/fea/CableVibration.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonParseError>

namespace MotionOcc::CableResponse {
namespace Vibration=motion::fea::CableVibration;
using Curve=motion::fea::CableStrainLifeCurve;
using CycleOptions=motion::fea::CableCycleOptions;
using CableStudy::number;
using CableStudy::quoted;
using CableStudy::TableWriter;

inline QString loadCurve(const QString& file,Curve& target) {
    target={};
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly)) return input.errorString();
    if (input.size()>1024*1024) return "寿命曲线文件超过 1 MB。";
    QJsonParseError error;
    const auto data=QJsonDocument::fromJson(input.readAll(),&error);
    if (error.error!=QJsonParseError::NoError || !data.isObject()) return "无法读取寿命曲线，请检查 JSON 格式。";
    const auto root=data.object();
    if (root.value("format")!="MxMotion.StrainLife" || root.value("version").toInt(-1)!=1)
        return "请选择版本 1 的应变幅寿命曲线。";
    if (root.value("strainUnit")!="1") return "曲线应变须为无量纲比值。例如 0.5% 写为 0.005。";
    if (!root.value("minMeanStrain").isDouble() || !root.value("maxMeanStrain").isDouble())
        return "曲线缺少平均应变的适用范围。";
    Curve c;
    c.source=root.value("source").toString().trimmed().toStdString();
    c.conditions=root.value("conditions").toString().trimmed().toStdString();
    c.minMeanStrain=root.value("minMeanStrain").toDouble();
    c.maxMeanStrain=root.value("maxMeanStrain").toDouble();
    const auto points=root.value("points").toArray();
    if (points.size()<2) return "应变幅寿命曲线至少需要两个标定点。";
    for (const auto& row:points) {
        const auto p=row.toObject();
        c.points.push_back({p.value("amplitudeStrain").toDouble(-1.),p.value("cyclesToFailure").toDouble(-1.)});
    }
    const auto problem=motion::fea::CableCycleDetail::curveIssue(c);
    if (!problem.empty()) return QString::fromStdString(problem);
    target=std::move(c);
    return {};
}

inline QString vibrationProblem(Vibration::Status s) {
    using Status=Vibration::Status;
    switch(s) {
    case Status::Complete: return {};
    case Status::InvalidWindow: return "起止时间须在已保存时段内，结束时间须晚于开始时间。";
    case Status::InvalidFrequency: return "请输入正频率，或留空仅查看时域统计。";
    case Status::NonUniformSampling: return "所选时段有缺帧或采样不均。请选择等间隔时段或减小输出步长。";
    case Status::ShortWindow: return "请选择至少三帧。拟合同频幅值时，至少须包含一个完整周期。";
    case Status::UnderSampled: return "指定频率须小于采样频率的一半，请减小输出步长。";
    case Status::IllConditioned: return "样本不足以区分正余弦分量，请减小步长或延长时段。";
    default: return "线缆节点、坐标或时刻无效，请重新求解。";
    }
}

struct Study {
    CableStudy::Path path;
    Vibration::Result vib;
    motion::fea::CableCycleStudyResult cycles;
    CycleOptions settings;
    CableField::MaterialView material;
    std::size_t first=0,last=0;
    bool cyclic=false,valid=false;
    QString note;
    int selectedNode=-1;
    void clear() {*this=Study{};}

    bool bind(const RigidResult& r,const NativeMotionDocument& doc,int id,QString& error) {
        clear();
        if (!CableStudy::solverPath(r,id,path.frames,error,false)) return false;
        path.run=r.runId;path.id=id;
        path.name=CableStudy::name(doc,id);
        if (path.frames.size()<2) {error="请先保存至少两个结果帧。";return false;}
        last=path.frames.size()-1;
        return true;
    }
    void stamp(CableStudy::Snapshot& signal,const RigidResult& r,std::size_t node) const {
        signal={};
        signal.object=path.name;
        signal.trace.run.sourceId=path.id;
        signal.trace.run.runId=path.run.toStdString();
        signal.trace.run.complete=r.termination==ResultTermination::EndTime;
        signal.trace.run.frameCount=last-first+1;
        signal.trace.frames.reserve(last-first+1);
        signal.locations.reserve(last-first+1);
        for (auto i=first;i<=last;++i) signal.locations.push_back(path.frames[i].points[node]);
    }
    bool vibration(const RigidResult& r,const Vibration::Options& opt,int selected,
                   CableStudy::Snapshot& signal,QString& error) {
        valid=false;cyclic=false;signal={};
        vib=Vibration::analyze(path.frames,opt);
        if (!vib.ok()) {error=vibrationProblem(vib.status);return false;}
        first=vib.first;last=vib.last;
        if (selected < -1 || selected>=int(vib.nodes.size())) {error="请重新选择测点。";return false;}
        selectedNode=selected<0?int(vib.highestRms):selected;
        const auto j=std::size_t(selectedNode);
        stamp(signal,r,j);
        signal.key="CableVibration";signal.unit="mm";
        signal.title=QString("节点 %1  %2 向位移").arg(selectedNode+1).arg(direction());
        if (opt.reference!=Vibration::Reference::World) signal.title+="（相对 "+reference()+" 端）";
        for (auto i=first;i<=last;++i)
            signal.trace.frames.push_back({path.frames[i].seconds,Vibration::displacementMm(path.frames,opt,i,j)});
        signal.peak=int(vib.nodes[j].peakFrame()-first);
        valid=true;
        return true;
    }
    QString direction() const {return QStringLiteral("XYZ").mid(vib.options.axis,1);}
    QString reference() const {
        return vib.options.reference==Vibration::Reference::FirstEnd?"I":
               vib.options.reference==Vibration::Reference::LastEnd?"J":"世界";
    }
    QString fiberPosition() const {
        const auto& f=cycles.critical;
        if (material.section.kind==motion::fea::CableSectionKind::Rectangular)
            return QString("Y%1 Z%2").arg(f.yMm>=0.?"+":"−").arg(f.zMm>=0.?"+":"−");
        return QString::number(11.25*f.fiber,'g',6)+"°";
    }
    bool fatigue(const RigidResult& r,double fromS,double toS,const CycleOptions& options,
                 bool stress,CableStudy::Snapshot& signal,QString& error) {
        valid=false;cyclic=true;signal={};cycles={};note.clear();
        if (path.frames.size()<2) {error="请先完成时程计算。";return false;}
        if (!r.complete() && options.repeatBlock) {error="结果未完整，不能按重复载荷块计算。";return false;}
        error=material.bind(r,path.id);
        if (!error.isEmpty()) return false;
        if (material.count+1!=int(path.frames.front().points.size())) {
            error="求解节点与单元数不一致，不能定位材料点。";return false;
        }
        const auto t0=path.frames.front().seconds,t1=path.frames.back().seconds;
        const double tol=64.*std::numeric_limits<double>::epsilon()*std::max({std::abs(t0),std::abs(t1),t1-t0});
        if (!std::isfinite(fromS) || !std::isfinite(toS) || fromS>=toS || fromS<t0-tol || toS>t1+tol) {
            error="起止时间须在已保存时段内，结束时间须晚于开始时间。";return false;
        }
        first=0;last=path.frames.size()-1;
        while (first<path.frames.size() && path.frames[first].seconds<fromS-tol) ++first;
        while (last>0 && path.frames[last].seconds>toS+tol) --last;
        if (last<=first) {error="所选时段不足两帧。";return false;}
        settings=options;
        std::vector<double> times;
        std::vector<std::vector<motion::fea::CableSegmentOutput>> frames;
        frames.reserve(last-first+1);times.reserve(last-first+1);
        for (auto i=first;i<=last;++i) {
            times.push_back(path.frames[i].seconds);
            frames.emplace_back();
            auto& row=frames.back();row.reserve(std::size_t(material.count));
            for (int j=0;j<material.count;++j) row.push_back(material.at(i,j));
        }
        try {
            cycles=motion::fea::studyCableCycles(times,frames,material.section,settings);
        } catch (const std::exception& e) {error=QString::fromUtf8(e.what());return false;}
        const auto& station=cycles.critical;
        selectedNode=int(station.segment+station.end);
        stamp(signal,r,std::size_t(selectedNode));
        signal.key=stress?"FiberStress":"FiberStrain";
        signal.unit=stress?"MPa":"%";
        signal.title=QString("单元 %1  %2 端  %3  %4").arg(station.segment+1).arg(station.end?"J":"I")
            .arg(fiberPosition()).arg(stress?"正应力":"正应变");
        for (std::size_t i=0;i<times.size();++i)
            signal.trace.frames.push_back({times[i],stress?cycles.stressHistoryMPa[i]:100.*cycles.strainHistory[i]});
        signal.peak=int(std::abs(station.minStrain)>std::abs(station.maxStrain)?station.minFrame:station.maxFrame);
        note=QString::fromStdString(cycles.issue);
        if (settings.curve.points.empty())
            note.remove(QStringLiteral("未提供应变幅寿命曲线，仅报告响应和循环。"));
        valid=true;
        return true;
    }

    bool saveVibration(const QString& file,QString& error) const {
        if (!valid || cyclic) {error="请先计算振动响应。";return false;}
        TableWriter w(file,error);
        if (!w.start("求解批次,线缆编号,线缆,方向,参考,频率(Hz),节点,帧,时间(s),位移(mm),均值(mm),峰峰值(mm),去均值有效值(mm),同频幅值(mm)")) return false;
        const QStringList prefix{quoted(path.run),QString::number(path.id),quoted(path.name),direction(),reference(),
                                 vib.harmonic()?number(vib.options.frequencyHz):QString()};
        for (std::size_t j=0;j<vib.nodes.size();++j) {
            const auto& s=vib.nodes[j];
            const auto station=QString::number(j+1);
            const QStringList summary{number(s.meanMm),number(s.peakToPeakMm()),number(s.rmsMm),vib.harmonic()?number(s.amplitudeMm):QString()};
            for (auto i=first;i<=last;++i) {
                auto row=prefix;
                row<<station<<QString::number(i+1)<<number(path.frames[i].seconds)
                   <<number(Vibration::displacementMm(path.frames,vib.options,i,j))<<summary;
                if (!w.row(row)) return false;
            }
        }
        return w.finish();
    }
    bool saveSections(const QString& file,QString& error) const {
        if (!valid || !cyclic) {error="请先检查截面。";return false;}
        TableWriter w(file,error);
        if (!w.start("run,cable,frame,time_s,segment,end,epsilon0,kappaY_per_mm,kappaZ_per_mm,E_MPa,radius_mm,width_mm,thickness_mm")) return false;
        const auto& s=material.section;
        const QStringList section{number(s.youngModulusMPa),number(s.outerRadiusMm),number(s.widthYMm),number(s.thicknessZMm)};
        for (auto i=first;i<=last;++i) {
            const QStringList prefix{quoted(path.run),QString::number(path.id),QString::number(i+1),number(path.frames[i].seconds)};
            for (int j=0;j<material.count;++j) {
                const auto seg=material.at(i,j);
                for (int k=0;k<2;++k) {
                    auto row=prefix;
                    row<<QString::number(j+1)<<(k?"J":"I")<<number(seg.axialStrain[k])
                       <<number(seg.bendYPerMm[k])<<number(seg.bendZPerMm[k])<<section;
                    if (!w.row(row)) return false;
                }
            }
        }
        return w.finish();
    }
    QStringList stationCells() const {
        const auto& f=cycles.critical;
        return {quoted(path.run),QString::number(path.id),quoted(path.name),QString::number(f.segment+1),f.end?"J":"I",
                QString::number(f.fiber+1),number(f.yMm),number(f.zMm)};
    }
    bool saveHistory(const QString& file,QString& error) const {
        if (!valid || !cyclic) {error="请先检查截面。";return false;}
        TableWriter w(file,error);
        if (!w.start("求解批次,线缆编号,线缆,单元,端,纤维,截面Y(mm),截面Z(mm),帧,时间(s),正应变(1),正应变(%),正应力(MPa),弹性模量(MPa)")) return false;
        const auto station=stationCells();
        for (auto i=first;i<=last;++i) {
            auto row=station;
            row<<QString::number(i+1)<<number(path.frames[i].seconds)<<number(cycles.strainHistory[i-first])
               <<number(100.*cycles.strainHistory[i-first])<<number(cycles.stressHistoryMPa[i-first])<<number(material.section.youngModulusMPa);
            if (!w.row(row)) return false;
        }
        return w.finish();
    }
    bool saveCycles(const QString& file,QString& error) const {
        if (!valid || !cyclic) {error="请先计算循环。";return false;}
        TableWriter w(file,error);
        if (!w.start("求解批次,线缆编号,线缆,单元,端,纤维,截面Y(mm),截面Z(mm),计数方式,时段起(s),时段止(s),循环起始帧,循环终止帧,应变范围(1),应变幅(1),平均应变(1),次数,本项损伤,时段损伤,预计载荷块数,指定重复块数,累计损伤,统计范围下限(1),范围达标次数,曲线来源,适用条件,说明")) return false;
        auto station=stationCells();
        station<<(cycles.closed?"重复块":"开放时程")<<number(path.frames[first].seconds)<<number(path.frames[last].seconds);
        const auto& curve=settings.curve;
        const QStringList tail{cycles.hasDamage?number(cycles.damagePerBlock):QString(),
            cycles.hasLife?number(cycles.blocksToFailure):QString(),cycles.hasLife?QString::number(settings.repetitions):QString(),
            cycles.hasLife?number(cycles.damageAtRepetitions):QString(),number(settings.rangeFloorStrain),
            number(cycles.critical.cycleCountAtOrAboveFloor),quoted(QString::fromStdString(curve.source)),
            quoted(QString::fromStdString(curve.conditions)),quoted(QString::fromStdString(cycles.issue))};
        for (const auto& c:cycles.cycles) {
            auto row=station;
            row<<QString::number(first+c.startFrame+1)<<QString::number(first+c.endFrame+1)<<number(c.rangeStrain())
               <<number(c.amplitudeStrain)<<number(c.meanStrain)<<number(c.count)<<(cycles.hasDamage?number(c.damage):QString())<<tail;
            if (!w.row(row)) return false;
        }
        if (cycles.cycles.empty()) {
            station<<""<<""<<""<<""<<""<<"0"<<""<<tail;
            if (!w.row(station)) return false;
        }
        return w.finish();
    }
};
} // namespace MotionOcc::CableResponse
