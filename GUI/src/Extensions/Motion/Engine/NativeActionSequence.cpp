#include "NativeActionSequence.h"
#include "NativeSequenceRules.h"
#include "NativeDriveRestraints.h"
#include "NativeMeasurements.h"
#include "NativePhysicalInput.h"
#include "motion/physics/LinkMotorLinear.h"
#include "motion/physics/LinkMotorRotation.h"
#include <QSet>
#include <QVarLengthArray>
#include <QSaveFile>
#include <QTextStream>
#include <cmath>
#include <algorithm>

namespace MotionOcc {
namespace {
constexpr double eps=1.e-11;
constexpr double rad=.01745329251994329577;
enum Stage { Waiting, Moving, Finished, Timeout, Blocked };
[[noreturn]] void reject(const QString& why) {throw std::invalid_argument(why.toStdString());}
QString label(const QJsonObject& row) {return row.value("name").toString("动作 "+QString::number(row.value("id").toInt()));}
bool enabled(const QJsonObject& row) {return !row.isEmpty() && row.value("enabled").toBool(true);}
bool hasCondition(const QString& kind) {return kind=="AtLeast" || kind=="AtMost" || kind=="Formula";}
double seconds(const QJsonObject& o,const char* key,double fallback=0.) {
    const auto v=o.value(key);
    if(v.isUndefined()) return fallback;
    const double x=v.toDouble(-1);
    if(!std::isfinite(x) || x<0) reject(label(o)+" · 时间或回差不能为负。");
    return x;
}
QVector<QJsonObject> checkedRows(const NativeMotionDocument& doc,const QJsonObject& scenario) {
    if(!scenario.value("sequenceEnabled").toBool()) return {};
    const auto analysis=scenario.value("analysisType").toString("Dynamic");
    if(analysis!="Dynamic" && analysis!="Kinematic" && analysis!="PreloadedDynamics")
        reject("动作时序支持动力学、预载后动力学和运动学方案。");
    const double interval=seconds(scenario,"eventSampleStep");
    if(interval>0. && interval<=eps) reject("条件采样上限过小，请增大间隔或设为 0 跟随方案步长。");
    QMap<int,QJsonObject> byId;
    for(const auto& v:scenario.value("actionSequence").toArray()) {
        const auto a=v.toObject();
        if(!enabled(a)) continue;
        const int id=a.value("id").toInt(-1),driveId=a.value("driveId").toInt(-1);
        if(id<0 || byId.contains(id)) reject(label(a)+" · 动作编号缺失或重复。");
        const auto drive=doc.entity("drives",driveId);
        if(!enabled(drive)) reject(label(a)+" · 指定驱动已删除或停用。");
        if(drive.value("controlMode").toString("Position")!="Position")
            reject(label(a)+" · 保持与平滑到位需要位移或转角驱动。");
        for(const auto& c:doc.collection("controllers"))
            if(enabled(c.toObject()) && c.toObject().value("targetDriveId").toInt(-1)==driveId)
                reject(label(a)+" · 驱动已由控制器「"+label(c.toObject())+"」接管。");
        const auto kind=a.value("trigger").toString("Time");
        if(kind!="Time" && kind!="After" && !hasCondition(kind)) reject(label(a)+" · 启动条件无效。");
        auto validOption=[&](const char* key,const char* option1,const char* option2,const QString& name) {
            if(a.contains(key) && a.value(key)!=option1 && a.value(key)!=option2)
                reject(label(a)+" · "+name+"无效。");
        };
        validOption("finishMode","Time","Reached","完成条件");
        validOption("join","All","Any","前序组合");
        validOption("timeBase","Local","Global","时间基准");
        validOption("profile","Cubic","Quintic","位移曲线");
        if(a.contains("afterId") && a.value("afterId").toInt(-2)<-1)reject(label(a)+" · 前置动作编号无效。");
        if(a.contains("afterIds") && !a.value("afterIds").isArray())reject(label(a)+" · 前置动作列表无效。");
        for(const auto& v:a.value("afterIds").toArray())
            if(v.toInt(-1)<0)reject(label(a)+" · 前置动作编号无效。");
        if(kind=="After" && actionDependencies(a).isEmpty()) reject(label(a)+" · 请选择前置动作。");
        if(a.value("finishMode")=="Reached") {
            if(seconds(a,"endTolerance",.01)<=0.)reject(label(a)+" · 到位公差必须大于零。");
            if(seconds(a,"reachTimeout",1.)<=eps || seconds(a,"settleTime")>seconds(a,"reachTimeout",1.)+eps)
                reject(label(a)+" · 到位等待上限必须为正，且不小于稳定时间。");
        }
        if(seconds(a,"duration")<=eps || !a.value("target").isDouble() || !std::isfinite(a.value("target").toDouble()))
            reject(label(a)+" · 持续时间须为正数，目标值须为有限数值。");
        seconds(a,"start");
        if(hasCondition(kind)) {
            if(seconds(a,"timeout")<=eps || !a.value("threshold").isDouble())
                reject(label(a)+" · 请设置阈值和大于零的等待上限。");
            seconds(a,"hysteresis");
            if(seconds(a,"dwell")>seconds(a,"timeout")) reject(label(a)+" · 条件持续时间超过等待上限。");
            if(kind=="Formula") {
                QString err;
                if(!checkAcceptedCondition(a.value("condition").toString(),a.value("conditionUnit").toString(),doc,&err))
                    reject(label(a)+" · "+err);
            } else {
                const auto row=doc.entity("sensors",a.value("sensorId").toInt(-1));
                if(!enabled(row)) reject(label(a)+" · 请选择有效的测量。");
                auto spec=nativeMeasure(row,&doc);
                nativeComponent(spec,a.value("component").toString(row.value("componentMode").toString("Magnitude")));
            }
        }
        byId[id]=a;
    }
    if(byId.isEmpty()) reject("时序已启用，请添加动作或关闭时序。");
    // 拓扑排序后同一已接受时刻可完成前序并启动后继，与表格行顺序无关。
    QVector<QJsonObject> sorted;
    QSet<int> visiting,visited;
    std::function<void(int)> visit=[&](int i) {
        if(visited.contains(i)) return;
        const auto a=byId.value(i);
        if(visiting.contains(i)) reject(label(a)+" · 前置动作形成循环。");
        visiting.insert(i);
        for(int pred:actionDependencies(a)) {
            if(!byId.contains(pred)) reject(label(a)+" · 前置动作不存在或未启用。");
            visit(pred);
        }
        visiting.remove(i);visited.insert(i);sorted.append(a);
    };
    for(int i:byId.keys()) visit(i);
    // 全部完成时合并必经关系，任一完成时只保留每条路径的公共前序。
    // 两条并联分支中一条尚在运动时，另一条不得提前启动同一驱动的后继。
    QMap<int,QSet<int>> guaranteed;
    for(const auto& row:sorted) {
        const int id=row.value("id").toInt();
        QSet<int> parents;
        bool first=true;
        for(int p:actionDependencies(row)) {
            auto chain=guaranteed.value(p);chain.insert(p);
            if(row.value("join")=="Any" && !first)parents.intersect(chain);
            else parents.unite(chain);
            first=false;
        }
        guaranteed.insert(id,parents);
    }
    for(int i=0;i<sorted.size();++i) for(int j=0;j<i;++j) {
        const auto& a=sorted[i];const auto& b=sorted[j];
        auto da=doc.entity("drives",a.value("driveId").toInt()),db=doc.entity("drives",b.value("driveId").toInt());
        if(da.value("targetJointId")!=db.value("targetJointId") || da.value("motionType")!=db.value("motionType")) continue;
        if(a.value("driveId")==b.value("driveId")) {
            if(guaranteed.value(a.value("id").toInt()).contains(b.value("id").toInt())) continue;
            if(a.value("trigger").toString("Time")=="Time" && b.value("trigger").toString("Time")=="Time" &&
               actionDependencies(a).isEmpty() && actionDependencies(b).isEmpty() &&
               a.value("finishMode")!="Reached" && b.value("finishMode")!="Reached" &&
               (seconds(a,"start")+seconds(a,"duration")<=seconds(b,"start")+eps ||
                seconds(b,"start")+seconds(b,"duration")<=seconds(a,"start")+eps)) continue;
        }
        reject(label(a)+" 与 "+label(b)+" 可能同时控制同一自由度，请设置前置关系或分开执行时段。");
    }
    return sorted;
}

// 每个驱动共用一条分段平滑曲线。函数调用不改变时序状态，试算及回退只读。
struct Segment {
    double start=0,duration=0,initial=0,target=0;
    bool cubic=false;
    double value(double time,int order) const {
        if(duration<=0 || time<=start) return order==0?initial:0.;
        if(time>=start+duration) return order==0?target:0.;
        const double u=(time-start)/duration,d=target-initial;
        if(cubic) {
            if(order==1)return 6.*d*u*(1.-u)/duration;
            if(order==2)return 6.*d*(1.-2.*u)/(duration*duration);
            return initial+d*u*u*(3.-2.*u);
        }
        if(order==1) return d*30*u*u*(1-u)*(1-u)/duration;
        if(order==2) return d*60*u*(1-u)*(1-2*u)/(duration*duration);
        return initial+d*u*u*u*(10.+u*(-15.+6.*u));
    }
};
class SequenceFunction final : public motion::MotionFunction {
public:
    explicit SequenceFunction(double value):part(std::make_shared<Segment>()) {part->initial=value;part->target=value;}
    SequenceFunction* Clone() const override {return new SequenceFunction(*this);}
    double Get_y(double t) const override {return part->value(t,0);}
    double Get_y_dx(double t) const override {return part->value(t,1);}
    double Get_y_dxdx(double t) const override {return part->value(t,2);}
    std::shared_ptr<Segment> part;
};
struct Action {
    QJsonObject row;
    QString name,trigger,unit,measureUnit;
    int id=-1,drive=-1;
    QVector<int> predecessors;
    bool any=false,checkPosition=false;
    double tolerance=.01,settle=0.,reachLimit=1.,stableSince=-1.,actual=0.,goal=0.;
    std::function<double()> position;
    std::shared_ptr<double> localOrigin;
    DriveRestraint restraint;
    Stage stage=Waiting;
    double scale=1.,offset=0.,duration=0.,target=0.,threshold=0.,hysteresis=0.,timeout=0.,dwell=0.;
    double began=-1.,ended=-1.,satisfied=-1.,value=0.;
    bool relative=true,armed=true,condition=false;
    std::shared_ptr<SequenceFunction> function;
    std::function<double(double)> read;
    std::vector<double> history;
    double targetAt(double current) const {return target*scale+(relative?current:0.);}
};
} // namespace

bool actionMeasureHasComponents(const NativeMotionDocument& doc,const QJsonObject& sensor) {
    if(sensor.isEmpty()) return false;
    try {return motion::measure::isVector(nativeMeasure(sensor,&doc).quantity);}
    catch(const std::invalid_argument&) {return false;} // 缺失来源交给时序校验提示。
}

QMap<int,double> actionPreviewEndTimes(const QJsonArray& rows) {
    // 等所有父项均可预估后才取最早或最晚值。条件未定、缺失和成环的分支保留虚线。
    QMap<int,QJsonObject> planned;
    QMap<int,QVector<int>> children;
    QMap<int,int> remaining;
    QVector<int> ready;
    for(const auto& v:rows) {
        const auto row=v.toObject();
        const int id=row.value("id").toInt(-1);
        const auto kind=row.value("trigger").toString("Time");
        if(id<0 || !enabled(row) || (kind!="Time" && kind!="After")) continue;
        const auto parents=actionDependencies(row);
        if(kind=="After" && parents.isEmpty()) continue;
        planned[id]=row;
        remaining[id]=parents.size();
        if(parents.isEmpty()) ready.append(id);
        for(int parent:parents) children[parent].append(id);
    }
    QMap<int,double> finish;
    while(!ready.isEmpty()) {
        const int id=ready.takeLast();
        const auto row=planned.value(id);
        const auto parents=actionDependencies(row);
        double prior=parents.isEmpty()?0.:finish.value(parents.first());
        for(int parent:parents) prior=row.value("join")=="Any"?
            qMin(prior,finish.value(parent)):qMax(prior,finish.value(parent));
        finish[id]=actionReadyTime(row,prior)+row.value("duration").toDouble()+
            (row.value("finishMode")=="Reached"?row.value("settleTime").toDouble():0.);
        for(int child:children.value(id)) if(--remaining[child]==0) ready.append(child);
    }
    return finish;
}

bool exportActionEvents(const QJsonArray& events,const QString& path,QString& error) {
    if(events.isEmpty()) {error="请先求解并生成事件。";return false;}
    QSaveFile out(path);
    if(!out.open(QIODevice::WriteOnly)) {error=out.errorString();return false;}
    QTextStream ts(&out);ts.setCodec("UTF-8");ts.setGenerateByteOrderMark(true);
    ts<<QStringLiteral("全局时间[s],动作编号,动作,驱动编号,事件,开始判定[s],局部时间[s],指令,目标,到位实测,偏差,公差,单位,稳定起点[s],条件实测,阈值,条件单位,说明\r\n");
    const QStringList fields{"time","actionId","name","driveId","event","readyTime","localTime","command","target",
                             "actual","residual","tolerance","unit","withinSince","measured","threshold","measurementUnit","reason"};
    for(const auto& value:events) {
        const auto row=value.toObject();
        QStringList cells;
        for(const auto& key:fields) {
            const auto entry=row.value(key);
            if(entry.isDouble()) cells<<QString::number(entry.toDouble(),'g',15);
            else if(entry.isString()) {
                auto text=entry.toString();
                if(!text.trimmed().isEmpty() && QString("=+-@").contains(text.trimmed().at(0))) text.prepend(QLatin1Char(39));
                const auto quote=QString(QChar(34));
                cells<<quote+text.replace(quote,quote+quote)+quote;
            } else cells<<QString();
        }
        ts<<cells.join(',')<<"\r\n";
    }
    ts.flush();
    if(ts.status()!=QTextStream::Ok || !out.commit()) {error=out.errorString();return false;}
    error.clear();return true;
}

bool validateActionSequence(const NativeMotionDocument& doc,const QJsonObject& scenario,QString& error) {
    try {checkedRows(doc,scenario);error.clear();return true;}
    catch(const std::exception& ex) {error=QString::fromUtf8(ex.what());return false;}
}

class NativeActionSequence final : public motion::MotionStepEventHook {
public:
    NativeActionSequence(NativeMotionSystem& sys,const NativeMotionInput& input,const QVector<QJsonObject>& rows) {
        const auto scenario=input.document.entity("scenarios",input.scenario.id);
        sampleStep=seconds(scenario,"eventSampleStep");
        std::map<int,std::shared_ptr<SequenceFunction>> functions;
        for(const auto& row:rows) {
            Action a;
            a.row=row;
            a.name=label(row); a.id=row.value("id").toInt();
            a.trigger=row.value("trigger").toString("Time");
            a.drive=row.value("driveId").toInt();
            a.restraint=driveRestraint(input.document,a.drive);
            a.predecessors=actionDependencies(row);
            a.any=row.value("join")=="Any";
            a.checkPosition=row.value("finishMode")=="Reached";
            a.offset=seconds(row,"start");a.duration=seconds(row,"duration");
            a.target=row.value("target").toDouble();a.relative=row.value("relative").toBool(true);
            const bool angular=input.document.entity("drives",a.drive).value("motionType")=="Rotation";
            a.scale=angular?rad:1.;
            a.unit=angular?"°":"mm";
            if(!sys.nativeMotors.count(a.drive)) reject(a.name+" · 未找到对应驱动。");
            if(!functions.count(a.drive)) {
                const auto motor=sys.nativeMotors.at(a.drive);
                const auto original=motor->GetMotorFunction();
                if(!original) reject(a.name+" · 驱动初始函数缺失。");
                double initial=original->Get_y(0);
                const auto initialOverrides=scenario.value("initialDriveValues").toObject();
                if(initialOverrides.contains(QString::number(a.drive)))
                    initial=initialOverrides.value(QString::number(a.drive)).toDouble()*a.scale;
                if(!std::isfinite(initial)) reject(a.name+" · 驱动初始值无效。");
                auto fn=std::make_shared<SequenceFunction>(initial);
                motor->SetMotorFunction(fn);
                functions[a.drive]=fn;
            }
            a.function=functions[a.drive];
            if(a.checkPosition) {
                a.tolerance=seconds(row,"endTolerance",.01);
                a.settle=seconds(row,"settleTime");
                a.reachLimit=seconds(row,"reachTimeout",1.);
                const auto motor=sys.nativeMotors.at(a.drive);
                if(auto rotary=std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(motor))
                    a.position=[rotary]{return rotary->GetMotorRot()/rad;};
                else if(auto linear=std::dynamic_pointer_cast<motion::MotionLinkMotorLinear>(motor))
                    a.position=[linear]{return linear->GetMotorPos();};
                else reject(a.name+" · 当前驱动不提供实际位置，无法校验到位。");
            }
            a.condition=hasCondition(a.trigger);
            if(a.condition) {
                a.armed=!row.value("crossing").toBool();
                a.threshold=row.value("threshold").toDouble();
                a.hysteresis=seconds(row,"hysteresis");a.timeout=seconds(row,"timeout");a.dwell=seconds(row,"dwell");
                if(a.trigger=="Formula") {
                    a.measureUnit=row.value("conditionUnit").toString();
                    a.localOrigin=std::make_shared<double>(0.);
                    a.read=acceptedCondition(sys,input.document,row.value("condition").toString(),a.measureUnit,a.localOrigin);
                } else {
                    const auto sensor=input.document.entity("sensors",row.value("sensorId").toInt());
                    const auto spec=nativeMeasure(sensor,&input.document);
                    auto axis=nativeComponent(spec,row.value("component").toString(sensor.value("componentMode").toString("Magnitude")));
                    a.measureUnit=nativeMeasureUnit(spec);
                    if(!spec.expression.isEmpty()) a.read=acceptedCondition(sys,input.document,spec.expression,a.measureUnit);
                    else a.read=[&sys,spec,axis](double t) {
                        return motion::measure::evaluate(spec,recordedView(sys,t)).select(axis)*nativeMeasureScale(spec);
                    };
                }
            }
            positions.insert(a.id,actions.size());
            actions.push_back(std::move(a));
        }
    }
    std::string GetName() const override {return "Motion.ActionSequence";}
    void OnBeforeStep(motion::MotionSystem&,double now,double& step) override {
        auto shrink=[&](double boundary) {if(boundary>now+eps) step=std::min(step,boundary-now);};
        for(const auto& a:actions) {
            if(a.stage==Moving) {
                const double end=a.began+a.duration;
                shrink(end);
                if(a.checkPosition && end<=now+eps) {
                    shrink(end+a.reachLimit);
                    if(a.stableSince>=0.)shrink(a.stableSince+a.settle);
                    if(sampleStep>eps)shrink(end+(std::floor((now-end+eps)/sampleStep)+1.)*sampleStep);
                }
                continue;
            }
            if(a.stage!=Waiting) continue;
            const double earliest=readyAt(a);
            if(!std::isfinite(earliest)) continue;
            shrink(earliest);
            if(a.condition && earliest<=now+eps) {
                shrink(earliest+a.timeout);
                if(a.satisfied>=0) shrink(a.satisfied+a.dwell);
                // 以本动作可判定的起点为基准。普通输出帧、其他动作边界均不得移动采样点。
                if(sampleStep>eps) {
                    const double index=std::floor((now-earliest+eps)/sampleStep)+1.;
                    shrink(earliest+index*sampleStep);
                }
            }
        }
    }
    motion::StepEventAction OnAfterAcceptedStep(motion::MotionSystem&,double,double time) override {
        using Result=motion::StepEventAction;
        if(time<=last) return stop?Result::StopSimulation:Result::Continue;
        last=time;
        const auto firstEvent=events.size();
        // 先统一观察原状态，避免同行互相影响。只在已完整记录的帧后调用。
        try {
            for(auto& a:actions) {
                if(a.stage==Moving && a.began+a.duration<=time+eps) {
                    if(a.checkPosition) {
                        // 只读收敛后的驱动坐标，不以指令值替代机构实测值。
                        a.actual=a.position();
                        if(!std::isfinite(a.actual))reject(a.name+" · 实测位置无效。");
                        if(std::abs(a.actual-a.goal)>a.tolerance+eps)a.stableSince=-1.;
                        else if(a.stableSince<0.)a.stableSince=time;
                        if(a.stableSince<0. || time+eps<a.stableSince+a.settle) {
                            if(time+eps>=a.began+a.duration+a.reachLimit) {
                                a.stage=Timeout;stop=true;timedOut=true;
                                reason=QStringLiteral("动作「%1」到位超时，t=%2 s，目标 %3 %4，实测 %5 %4，公差 ±%6 %4，需连续稳定 %7 s。")
                                    .arg(a.name).arg(time,0,'g',12).arg(a.goal,0,'g',12).arg(a.unit)
                                    .arg(a.actual,0,'g',12).arg(a.tolerance,0,'g',8).arg(a.settle,0,'g',8);
                                addEvent(a,time,"到位超时");
                            }
                            continue;
                        }
                    }
                    a.stage=Finished; a.ended=time;
                    addEvent(a,time,"完成");
                }
            }
            // 同一接受帧先收齐条件和冲突，再统一写驱动。单个动作超时不得使同帧其他动作
            // 因编号不同而提前启动，也不能漏掉另一个已超时的动作。
            struct Pending {Action* action;double current,target;};
            QVarLengthArray<Pending,8> pending;
            for(auto& a:actions) {
                if(a.stage!=Waiting) continue;
                const double start=readyAt(a);
                if(start>time+eps) continue;
                if(a.condition) {
                    if(a.localOrigin)*a.localOrigin=start;
                    try {
                        a.value=a.read(time);
                        if(!std::isfinite(a.value)) reject("测量值无效。");
                    }
                    catch(const std::exception& ex) {
                        stop=true;
                        reason=QString("动作「%1」在 t=%2 s 的条件求值失败，%3")
                            .arg(a.name).arg(time,0,'g',12).arg(QString::fromUtf8(ex.what()));
                        addEvent(a,time,"条件无效");
                        auto event=events.last().toObject();
                        event.remove("measured");event.remove("since");
                        event["reason"]=reason;
                        event["sourceType"]="drives";event["sourceId"]=a.drive;
                        events[events.size()-1]=event;
                        continue;
                    }
                    const double margin=(a.trigger=="AtMost"?-1.:1.)*(a.value-a.threshold);
                    const double tol=1.e-10*std::max(1.,std::abs(a.threshold));
                    if(margin < -a.hysteresis-tol) {a.armed=true;a.satisfied=-1.;}
                    if(a.armed && margin>=-tol && a.satisfied<0) a.satisfied=time;
                    if(a.satisfied<0 || time+eps<a.satisfied+a.dwell) {
                        if(time+eps>=start+a.timeout) {
                            a.stage=Timeout;stop=true;timedOut=true;
                            reason=QStringLiteral("动作「%1」等待超时，t=%2 s，实测 %3 %4，要求 %5 %6 %4，持续 %7 s。")
                                .arg(a.name).arg(time,0,'g',12).arg(a.value,0,'g',10).arg(a.measureUnit,
                                    a.trigger=="AtMost"?"≤":"≥").arg(a.threshold,0,'g',10).arg(a.dwell,0,'g',9);
                            addEvent(a,time,"超时");
                        }
                        continue;
                    }
                }
                const double current=a.function->Get_y(time);
                pending.append(Pending{&a,current,a.targetAt(current)});
            }
            if(!stop) for(const auto& p:pending) {
                auto& a=*p.action;
                const double current=p.current,target=p.target;
                if(a.row.value("expectedStart").isDouble() &&
                   std::abs(current/a.scale-a.row.value("expectedStart").toDouble())>1.e-7) {
                    reason=a.name+QString(" · 指定起点与保持值 %1 %2 不一致。").arg(current/a.scale,0,'g',10).arg(a.unit);
                    block(a,time,"起点冲突");continue;
                }
                if(std::abs(a.function->Get_y_dx(time))>1.e-8) {
                    reason=a.name+" · 前序动作尚未停稳。";block(a,time,"速度冲突");continue;
                }
                if(a.restraint.locked() && std::abs(target-current)>eps) {
                    reason=QString("动作「%1」在 t=%2 s 满足启动条件，但%3当前值 %4 %5，目标 %6 %5。请核对锁止连接，启动条件本身不会解除约束。")
                        .arg(a.name).arg(time,0,'g',12).arg(a.restraint.description)
                        .arg(current/a.scale,0,'g',12).arg(a.unit).arg(target/a.scale,0,'g',12);
                    block(a,time,"机构锁止",a.restraint.jointId);
                }
            }
            if(!stop) for(const auto& p:pending) {
                auto& a=*p.action;
                a.stage=Moving;a.began=time;
                a.goal=p.target/a.scale;
                *a.function->part={time,a.duration,p.current,p.target,a.row.value("profile")=="Cubic"};
                addEvent(a,time,"启动");
            }
        } catch(const std::exception& ex) {
            stop=true;reason="时序测量失败，"+QString::fromUtf8(ex.what());
        }
        if(stop && events.size()-firstEvent>1) {
            QStringList issues;
            for(int i=firstEvent;i<events.size();++i) {
                const QString message=events.at(i).toObject().value("reason").toString();
                if(!message.isEmpty())issues.append(message);
            }
            if(!reason.isEmpty() && !issues.contains(reason)) issues.append(reason);
            reason=issues.join("\n");
        }
        for(auto& a:actions) a.history.push_back(double(a.stage));
        return stop?Result::StopSimulation:Result::Continue;
    }
    void append(RigidResult& result) const {
        QStringList pending;
        for(const auto& a:actions) {
            if(a.history.size()!=result.frames.size())
                reject(a.name+" · 时序记录与结果帧数量不符。");
            result.channels.push_back({"actions",a.id,"ActionState","",1,a.history});
            if(a.stage!=Finished) pending<<a.name;
        }
        result.events=events;
        if(!pending.isEmpty() && result.termination==ResultTermination::EndTime) {
            result.termination=conflict?ResultTermination::ConstraintConflict:
                timedOut?ResultTermination::SequenceTimeout:stop?ResultTermination::NumericalTermination:ResultTermination::SequenceIncomplete;
            result.attemptedTime=last;
            result.diagnostics.append(reason.isEmpty()?"终时已到，未完成的动作："+pending.join("、"):reason);
        }
    }
    double last=-1.;
private:
    QVector<Action> actions;
    QMap<int,int> positions;
    QJsonArray events;
    double sampleStep=0.;
    bool stop=false,timedOut=false,conflict=false;
    QString reason;
    double readyAt(const Action& a) const {
        const auto inf=std::numeric_limits<double>::infinity();
        double r=a.any && !a.predecessors.empty()?inf:0.;
        for(int id:a.predecessors) {
            const auto& parent=actions.at(positions.value(id));
            const double done=parent.stage==Finished?parent.ended:inf;
            r=a.any?std::min(r,done):std::max(r,done);
        }
        return actionReadyTime(a.row,r);
    }
    void block(Action& a,double t,const QString& what,int joint=-1) {
        stop=true;conflict=true;a.stage=Blocked;
        addEvent(a,t,what);
        auto event=events.last().toObject();
        event["sourceType"]=joint>=0?"joints":"drives";
        event["sourceId"]=joint>=0?joint:a.drive;
        event["reason"]=reason;
        events[events.size()-1]=event;
    }
    void addEvent(const Action& a,double t,const QString& what) {
        // 尚未启动时，共享的分段函数仍保存上一个动作的目标。
        const double current=a.function->Get_y(t);
        QJsonObject e{{"actionId",a.id},{"name",a.name},{"driveId",a.drive},{"time",t},{"event",what},
            {"command",current/a.scale},{"unit",a.unit},{"target",a.began<0.?a.targetAt(current)/a.scale:a.goal}};
        if(a.stage==Timeout) {
            e["sourceType"]="drives";e["sourceId"]=a.drive;e["reason"]=reason;
        }
        if(a.condition) {
            e["measured"]=a.value;e["threshold"]=a.threshold;e["measurementUnit"]=a.measureUnit;
            if(a.satisfied>=0) e["since"]=a.satisfied;
        }
        if(a.checkPosition && (a.stage==Finished || a.stage==Timeout) && a.began>=0.) {
            e["actual"]=a.actual;e["tolerance"]=a.tolerance;e["target"]=a.goal;
            e["residual"]=a.actual-a.goal;
            if(a.stableSince>=0)e["withinSince"]=a.stableSince;
        }
        const auto ready=readyAt(a);
        if(std::isfinite(ready)){e["readyTime"]=ready;e["localTime"]=std::max(0.,t-ready);}
        events.append(e);
    }
};

std::shared_ptr<NativeActionSequence> installActionSequence(NativeMotionSystem& sys,const NativeMotionInput& input) {
    const auto scenario=input.document.entity("scenarios",input.scenario.id);
    const auto rows=checkedRows(input.document,scenario);
    if(rows.empty()) return {};
    auto sequence=std::make_shared<NativeActionSequence>(sys,input,rows);
    sys.RegisterStepEventHook(sequence);
    return sequence;
}
bool atScheduledActionEnd(const NativeMotionSystem& system) {
    const double t=system.GetMotionTime();
    if(system.scheduledFrameTime < 0. || std::abs(t-system.scheduledFrameTime)>eps) return false;
    for(const auto& item:system.nativeMotors) {
        if(!item.second) continue;
        const auto fn=std::dynamic_pointer_cast<SequenceFunction>(item.second->GetMotorFunction());
        if(fn && fn->part->duration>0. && std::abs(t-(fn->part->start+fn->part->duration))<=eps)
            return true;
    }
    return false;
}
double nextActionStep(const std::shared_ptr<NativeActionSequence>& seq,NativeMotionSystem& sys,double now,double target) {
    if(!seq) return target;
    double dt=target-now;
    seq->OnBeforeStep(sys,now,dt);
    // 同一时刻的输出和事件只产生一帧，避免对浮点尾差做极短积分。
    return now+dt+eps>=target?target:now+dt;
}
bool acceptActionFrame(const std::shared_ptr<NativeActionSequence>& seq,NativeMotionSystem& sys) {
    if(!seq) return true;
    return seq->OnAfterAcceptedStep(sys,seq->last,sys.GetMotionTime())!=motion::StepEventAction::StopSimulation;
}
void appendActionResults(const std::shared_ptr<NativeActionSequence>& seq,RigidResult& r) {
    if(seq) seq->append(r);
}
} // namespace MotionOcc
