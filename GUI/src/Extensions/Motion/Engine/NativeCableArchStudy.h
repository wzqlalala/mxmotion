#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableDynamics.h"
#include "NativeCableDefaults.h"
#include "NativeCableHarness.h"
#include "NativeCablePartStudy.h"
#include "NativeMotionSolver.h"
#include "motion/fea/CableArchSearch.h"
#include <QJsonArray>
#include <QJsonObject>
#include <atomic>
#include <memory>

namespace MotionOcc::CableArchStudy {

using Search=motion::fea::CableArchSearch;
using Evaluation=motion::fea::CableArchEvaluation;
using Goal=motion::fea::CableSearchGoal;
using Profile=motion::fea::CableArch;

inline bool measure(const RigidResult& result,int id,Evaluation& response,const QJsonObject& row) {
    const auto field=CableField::read(result,id);
    if (!result.complete() || !CableField::validate(field,result) || !field.limit) return false;
    const auto channel=[&](const char* key,int n,const char* unit)->const double* {
        const double* data=nullptr;
        for (const auto& c:result.channels)
            if (c.sourceType=="flexibleCables" && c.sourceId==id && c.variable==key) {
                if (data || c.components!=n || c.values.size()!=n*result.frames.size() || c.unit!=unit) return nullptr;
                data=c.values.data();
            }
        return data;
    };
    const auto* i=channel("ClampForceI",3,"N");
    const auto* j=channel("ClampForceJ",3,"N");
    // 已承重的首帧中心线可能缩短，留量按平衡前的安装路径比较。
    const bool balanced=cableStartsInEquilibrium(row);
    const auto* length=channel(balanced?"InstalledLength":"CenterlineLength",1,"mm");
    if (!i || !j || !length || !result.frames.size()) return false;
    if (balanced) {
        if (!(length[0]>0.) || !std::isfinite(length[0])) return false;
        for (int f=1;f<field.frames;++f) if (length[f]!=length[0]) return false;
    }
    Evaluation a(field.limit);
    a.lengthMm=length[0];
    try {
        a.samples.reserve(field.frames);
        for (int f=0;f<field.frames;++f)
            a.add(result.frames[f].seconds,field.row(CableField::Curvature,f),field.count,i+3*f,j+3*f);
    } catch (const std::invalid_argument&) {
        return false;
    }
    a.complete=true;
    response=std::move(a);
    return response.valid();
}

inline QJsonObject modify(QJsonObject row,const Profile& p) {
    row["archOffsetI"]=p.quarterMm;
    row["archOffsetMid"]=p.middleMm;
    row["archOffsetJ"]=p.threeQuarterMm;
    return row;
}

inline bool replace(NativeMotionDocument& doc,const QJsonObject& before,const QJsonObject& after) {
    auto data=doc.root.value("motionData").toObject();
    auto rows=data.value("flexibleCables").toArray();
    // 计算之后其他线缆可能新建了指向当前线的连接，写入前按现有工程再核一次。
    if (Harness::coupled(before,rows)) return false;
    for (int j=0;j<rows.size();++j) if (rows.at(j).toObject()==before) {
        rows[j]=after;
        data["flexibleCables"]=rows;
        doc.root["motionData"]=data;
        return true;
    }
    return false;
}

inline QString eligibility(const QJsonObject& c,const QJsonArray& lines) {
    // 其他支线或接触对也可能引用当前主线，必须核对同一求解快照。
    if (Harness::coupled(c,lines))
        return QString("“%1”参与分支连接、导向夹或线缆接触。余量优化只适用于独立线缆，请用整机求解检查夹具受力和净距。").arg(Harness::title(c));
    if (c["routeMode"]!="Arch" || std::abs(c["archHeight"].toDouble(25.))<1.e-8)
        return "余量优化需要非零拱高的拱形路径。";
    if (c["endConditionI"].toString("Clamped")!="Clamped" || c["endConditionJ"].toString("Clamped")!="Clamped")
        return "余量优化需要两端固接。";
    if (c["minimumBendRadius"].toDouble()<=0.) return "请先设置最小弯曲半径并求解。";
    if (std::abs(c["restLengthScale"].toDouble(1.)-1.)>1.e-12 ||
        std::abs(c["preloadForce"].toDouble())>1.e-12 || c.value("referenceLength").toDouble()>0.)
        return "当前线缆指定了原长或预紧力，请先按安装长度建立无预紧工况。";
    return {};
}

// 只在当前批次生效。零件索引仅指向本次求解保存的装配网格。
struct Conditions {
    double forceLimitN=0.;
    int partIndex=-1;
    double partGapMm=0.;
};

// 所有积分只接收准备好的只读快照。没有运行时外部控制器时不允许代算耦合驱动。
struct Job {
    NativeMotionInput input;
    QJsonObject original;
    std::unique_ptr<Search> search;
    std::atomic_bool cancel{false};
    std::atomic_int progress{0};
    QString message;
    std::vector<QString> errors;
    std::vector<double> times;
    int id=-1;

    std::vector<int> partners;
    using Traces=std::vector<CableClearance::Series>;
    Traces originalTraces;
    double limitMm=0.;
    Conditions limits;
    CableStudy::PartQuery surface;
    Evaluation baseline;
    double chord=0.,extraLengthMm=0.;
    Profile shape;
    Goal objective=Goal::Bend;

    bool capture(const RigidResult& r,Traces& traces,QString& why) const {
        if (partners.empty() && !surface.part()) return true;
        traces.resize(1+partners.size());
        for (std::size_t k=0;k<traces.size();++k) {
            const int target=k?partners[k-1]:id;
            if (!CableStudy::solverPath(r,target,traces[k],why)) {
                why=CableStudy::name(input.document,target)+"  "+why;
                return false;
            }
        }
        return true;
    }
    void spacing(const Traces& traces,Evaluation& value) const {
        value.forceLimitN=limits.forceLimitN;
        if (const auto* p=surface.part()) {
            value.checkSurface(p->bodyId,p->partId,limits.partGapMm,traces.front(),p->nodes,p->triangles,surface.poses);
        }
        value.spacing.limitMm=limitMm;
        for (std::size_t k=0;k<partners.size();++k) {
            if (cancel.load()) return;
            value.spacing.check(partners[k],traces.front(),traces[k+1]);
        }
    }

    QString prepare(const NativeMotionInput& snapshot,const RigidResult& r,int cable,double extraMm,Goal goal,
                    double minGapMm=0.,Conditions constraints={}) {
        if (!std::isfinite(constraints.forceLimitN) || constraints.forceLimitN<0.)
            return "请检查夹具合力上限。";
        if (!std::isfinite(constraints.partGapMm) || constraints.partGapMm<0. ||
            constraints.partIndex< -1 || (constraints.partIndex<0 && constraints.partGapMm!=0.))
            return "请检查零件及表面净距下限。";
        limits=constraints;
        id=cable;
        original=snapshot.document.entity("flexibleCables",id);
        if (const auto reason=eligibility(original,snapshot.document.collection("flexibleCables"));!reason.isEmpty()) return reason;
        if (!std::isfinite(minGapMm) || minGapMm<0.) return "净距阈值应为非负长度。";
        if (!measure(r,id,baseline,original)) return "请完成全时段求解，并保留两端夹具载荷和分段结果。";
        const auto scenario=snapshot.document.entity("scenarios",r.scenarioId);
        if (scenario.isEmpty() || scenario["analysisType"].toString("Dynamic")!="Dynamic")
            return "请选择动力学求解方案。";
        for (const auto* kind:{"hydraulicCylinders","hydraulicNodes","hydraulicComponents"})
            if (!snapshot.document.collection(kind).isEmpty()) return "外部耦合工况需在原联算环境中复算。";
        const auto a=original.value("localI").toObject(),b=original.value("localJ").toObject();
        input=snapshot;
        for (const auto& v:input.document.collection("flexibleCables")) {
            const auto row=v.toObject();
            if (row["enabled"].toBool(true) && row["id"].toInt(-1)!=id)
                partners.push_back(row["id"].toInt(-1));
        }
        limitMm=partners.empty()?0.:minGapMm;
        QString reason;
        if (constraints.partIndex>=0) {
            if (!input.geometry || !input.geometry->cableParts) return "没有零件表面，请重新求解。";
            surface.source=input.geometry->cableParts;
            surface.index=constraints.partIndex;
            if (!CableStudy::gatherPart(r,surface,reason)) return reason;
        }
        if (!capture(r,originalTraces,reason)) return reason;
        for (const auto* key:{"x","y","z"}) chord=std::hypot(chord,b[key].toDouble()-a[key].toDouble());
        shape=Profile{original.value("archOffsetI").toDouble(),original.value("archOffsetMid").toDouble(),original.value("archOffsetJ").toDouble()};
        extraLengthMm=extraMm;
        objective=goal;
        times.reserve(r.frames.size());
        for (const auto& f:r.frames) times.push_back(f.seconds);
        return {};
    }

    void run() {
        try {
            spacing(originalTraces,baseline);
            originalTraces.clear();
            if (cancel.load()) return;
            search=std::make_unique<Search>(chord,original.value("archHeight").toDouble(25.),shape,baseline,extraLengthMm,objective);
            errors.resize(search->trials.size());
            const auto n=search->trials.size()-1;
            SolverCallbacks cb;
            cb.stopRequested=[this]{return cancel.load();};
            for (std::size_t k=1;k<=n;++k) {
                if (cancel.load()) return;
                auto data=input;
                const auto next=modify(original,search->trials[k].shape);
                if (!replace(data.document,original,next)) {message="工况中的线缆已改变。";return;}
                cb.progress=[this,k,n](double v){
                    if (std::isfinite(v)) progress.store(int(1000.*(k-1+std::clamp(v,0.,1.))/n));
                };
                RigidResult result;
                Evaluation response;
                QString why;
                const auto state=solveNativeMotion(data,result,why,cb);
                if (cancel.load()) return;
                bool aligned=state==SolveStatus::Completed && result.complete() && result.frames.size()==times.size();
                for (std::size_t i=0;i<times.size() && aligned;++i)
                    aligned=std::abs(result.frames[i].seconds-times[i])<1.e-9;
                Traces traces;
                // 线缆可反作用于运动体，候选不得沿用原路径的刚体位姿。
                if (!aligned || !measure(result,id,response,next) || !capture(result,traces,why) ||
                    (surface.part() && !CableStudy::gatherPart(result,surface,why))) {
                    errors[k]=why.isEmpty()?QStringLiteral("求解未完成或输出帧不一致"):why;
                } else {
                    spacing(traces,response);
                    if (cancel.load()) return;
                    if (!search->comparable(response)) errors[k]="候选路径与原工况不一致。";
                    else search->submit(k,response);
                }
                progress.store(int(1000*k/n));
            }
        } catch (const std::exception& e) {message=QString::fromUtf8(e.what());}
          catch (...) {message="求解中断，请检查工况。";}
    }

    QString reason(std::size_t index) const {
        const auto& t=search->trials[index];
        const auto& a=t.response;
        if (!a.valid()) return errors[index].isEmpty()?QStringLiteral("求解未完成"):errors[index];
        QStringList why;
        if (a.bends.overFrames) why<<"弯曲超限";
        if (a.firstOverload()) why<<"夹具力超限";
        if (!a.spacing.resolved) why<<"线间净距未定";
        else if (!a.spacing.passes()) why<<"线间净距不足";
        if (!a.surface.passes()) why<<(a.surface.resolved()?"零件净距不足":"零件净距未定");
        if (!t.eligible && why.isEmpty()) why<<"长度超限";
        return why.join("、");
    }

    bool save(const QString& path,QString& issue) const {
        if (!search || cancel.load() || !message.isEmpty() || progress.load()!=1000) {
            issue="请先完成候选路径求解。";
            return false;
        }
        QByteArray data("\xEF\xBB\xBF",3);
        // 前十九列顺序保持原样。未启用、未收敛或缺失的物理量不写成零。
        const QStringList heading=QStringLiteral(
            "方案,状态,推荐,初始长度(mm),增加长度(mm),最小半径(mm),弯曲利用率(%),弯曲峰值时刻(s),超限帧数,夹具峰值力(N),受力端,受力峰值时刻(s),四分之一偏移(mm),中点偏移(mm),四分之三偏移(mm),线间净距阈值(mm),最小线间净距(mm),净距时刻(s),相邻线缆编号,"
            "夹具合力上限(N),首次过载时刻(s),首次过载端,首次过载合力(N),运动体编号,运动体,零件编号,零件,零件净距下限(mm),最小零件净距(mm),零件最近时刻(s),首次触及时刻(s),线段,三角面,中心线X(mm),中心线Y(mm),中心线Z(mm),零件表面X(mm),零件表面Y(mm),零件表面Z(mm),说明,最大增量(mm),最小允许半径(mm),弯曲峰值单元,首次弯曲超限(s)").split(',');
        data+=heading.join(',').toUtf8()+"\r\n";
        const auto* part=surface.part();
        const auto cell=[](double v){return QString::number(v,'g',16);};
        const auto end=[](int i){return i?QStringLiteral("J"):QStringLiteral("I");};
        for (std::size_t k=0;k<search->trials.size();++k) {
            const auto& t=search->trials[k];
            const auto& a=t.response;
            QStringList row;
            row<<QString::number(int(k))<<(!a.valid()?"未完成":t.eligible?QStringLiteral("满足"):reason(k))
               <<(int(k)==search->best?"1":"0");
            if (a.valid()) {
                row<<cell(a.lengthMm)<<cell(a.lengthMm-search->trials[0].response.lengthMm)
                   <<(a.bends.peakPerMm>1.e-12?cell(1./a.bends.peakPerMm):QString())
                   <<cell(motion::fea::cableBendPercent(a.bends.peakPerMm,a.bends.limitMm))
                   <<cell(a.bends.peakTimeS)<<cell(double(a.bends.overFrames))<<cell(a.forceN)<<end(a.forceEnd)<<cell(a.forceTimeS);
            } else while (row.size()<12) row<<QString();
            row<<cell(t.shape.quarterMm)<<cell(t.shape.middleMm)<<cell(t.shape.threeQuarterMm)
               <<(partners.empty()?QString():cell(limitMm));
            if (a.valid() && a.spacing.resolved && a.spacing.minimum.valid)
                row<<cell(a.spacing.minimum.gapMm)<<cell(a.spacing.minimum.seconds)<<QString::number(a.spacing.nearest);
            else row<<QString()<<QString()<<QString();
            row<<(limits.forceLimitN>0.?cell(limits.forceLimitN):QString());
            if (const auto* first=a.firstOverload())
                row<<cell(first->timeS)<<end(first->end)<<cell(first->mountForceN);
            else row<<QString()<<QString()<<QString();
            QString detail=errors[k];
            if (part) {
                row<<QString::number(part->bodyId)<<CableStudy::quoted(part->bodyName)<<QString::number(part->partId)
                   <<CableStudy::quoted(part->name)<<cell(limits.partGapMm);
                const auto& r=a.surface.result;
                if (a.valid() && a.surface.resolved()) {
                    const auto& m=r.minimum;
                    row<<cell(m.gapMm)<<cell(m.seconds)<<(r.first.valid?cell(r.first.seconds):QString())
                       <<QString::number(qulonglong(m.segment+1))<<QString::number(qulonglong(m.triangle+1))
                       <<CableStudy::xyz(m.pointA)<<CableStudy::xyz(m.pointB);
                } else if (detail.isEmpty() && r.reason) detail=QString::fromUtf8(r.reason);
            }
            while (row.size()<39) row<<QString();
            row<<CableStudy::quoted(detail)<<cell(extraLengthMm)<<cell(baseline.bends.limitMm)
               <<(a.valid() && a.bends.peakPerMm>0.?QString::number(qulonglong(a.bends.peakSegment+1)):QString())
               <<(a.valid() && a.bends.overFrames?cell(a.bends.firstOverTimeS):QString());
            if (row.size()!=heading.size()) {issue="候选路径记录不完整。";return false;}
            data+=row.join(',').toUtf8()+"\r\n";
        }
        QSaveFile output(path);
        if (output.open(QIODevice::WriteOnly) && output.write(data)==data.size() && output.commit()) return true;
        issue=output.errorString();return false;
    }
};
} // namespace MotionOcc::CableArchStudy
