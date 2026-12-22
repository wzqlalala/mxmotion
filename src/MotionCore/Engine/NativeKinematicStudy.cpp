#include "NativeKinematicStudy.h"
#include "NativePhysicalInput.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <QRegularExpression>

namespace MotionOcc {
namespace {
using V=Vector3d;
constexpr double pi=3.14159265358979323846;
[[noreturn]] void reject(const QString& s){throw std::invalid_argument(s.toStdString());}
V add(const V& a,const V& b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
V sub(const V& a,const V& b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
V mul(const V& a,double k){return {k*a[0],k*a[1],k*a[2]};}
double dot(const V& a,const V& b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
V cross(const V& a,const V& b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
double length(const V& a){return std::sqrt(dot(a,a));}
V rotate(const Quaterniond& q,const V& p,bool backward=false) {
    const V v{q[1],q[2],q[3]};
    const double n=q[0]*q[0]+dot(v,v);
    if(!(n>1.e-20)) reject("结果帧中的姿态无效。");
    const V t=cross(v,p);
    return add(p,mul(add(mul(t,backward?-q[0]:q[0]),cross(v,t)),2/n));
}
const BodyState& bodyAt(const RigidFrame& f,int id) {
    for(const auto& b:f.bodies) if(b.bodyId==id) return b;
    reject(QString("结果中没有运动体 #%1 的位姿。").arg(id));
}
const ResultChannel* find(const RigidResult& r,const QString& kind,int id,const QString& variable) {
    for(const auto& ch:r.channels)
        if(ch.sourceType==kind && ch.sourceId==id && ch.variable==variable) return &ch;
    return nullptr;
}
void check(const ResultChannel& c,size_t count,int n,const QString& unit={}) {
    if(c.components!=n || c.values.size()!=count*n || (!unit.isEmpty() && c.unit!=unit) ||
        !std::all_of(c.values.begin(),c.values.end(),[](double x){return std::isfinite(x);}))
        reject(QString("通道 %1 #%2 · %3 的单位、分量或采样无效。").arg(c.sourceType).arg(c.sourceId).arg(c.variable));
}
const ResultChannel& need(const RigidResult& r,const QString& kind,int id,const QString& var,int n,const QString& unit={}) {
    auto* c=find(r,kind,id,var);
    if(!c) reject(QString("结果缺少 %1 #%2 · %3。").arg(kind).arg(id).arg(var));
    check(*c,r.frames.size(),n,unit);
    return *c;
}
V triple(const ResultChannel& c,size_t i){return {c.values[3*i],c.values[3*i+1],c.values[3*i+2]};}
double amplitude(const ResultChannel& c,size_t i){return c.components==1?std::abs(c.values[i]):length(triple(c,i));}
double peak(const ResultChannel& c) {
    double v=0;
    for(size_t i=0;i<c.values.size()/c.components;++i) v=std::max(v,amplitude(c,i));
    return v;
}
const ResultChannel& position(const RigidResult& r,int id){return need(r,"joints",id,"Position",3,"mm");}
void checkTime(const RigidResult& r) {
    if(r.frames.empty()) reject("没有有效结果帧。");
    for(size_t i=0;i<r.frames.size();++i)
        if(!std::isfinite(r.frames[i].seconds) || (i && r.frames[i].seconds<=r.frames[i-1].seconds))
            reject("结果时间轴不连续或次序错误。");
}
void track(const RigidResult& r,const PointTrack& p,std::vector<PathSample>& path) {
    const auto* recorded=p.marker>=0?&need(r,"markers",p.marker,"Position",3,"mm")
                                   :p.joint>=0?&position(r,p.joint):nullptr;
    path.reserve(r.frames.size());
    for(size_t i=0;i<r.frames.size();++i) {
        const auto& fr=r.frames[i];
        V point=p.localMm;
        if(recorded) point=triple(*recorded,i);
        else if(p.body>=0) {
            const auto& b=bodyAt(fr,p.body);
            point=add(b.positionMm,rotate(b.rotation,p.localMm));
        }
        if(p.relativeTo>=0) {
            const auto& ref=bodyAt(fr,p.relativeTo);
            point=rotate(ref.rotation,sub(point,ref.positionMm),true);
        }
        if(!std::isfinite(length(point))) reject("测点轨迹包含无效坐标。");
        path.push_back({fr.seconds,point});
    }
}
void sampleActuator(const NativeMotionDocument& doc,const RigidResult& r,StudyActuator& a) {
    const auto obj=doc.entity(a.kind,a.id);
    if(a.id<0 || obj.isEmpty() || !obj.value("enabled").toBool(true)) reject("请选择已启用的作动器。");
    const bool drive=a.kind=="drives";
    bool rot=a.kind=="hydraulicMotors" || (drive && obj.value("motionType")=="Rotation");
    a.rotational=rot;
    const int jointId=obj.value("targetJointId").toInt(-1);
    const auto& travel=drive?need(r,"joints",jointId,"Coordinate",1,rot?"°":"mm"):
                            need(r,a.kind,a.id,rot?"Angle":"Stroke",1,rot?"°":"mm");
    const auto bounds=std::minmax_element(travel.values.begin(),travel.values.end());
    a.range=*bounds.second-*bounds.first;
    const bool effort=drive && find(r,a.kind,a.id,"EffortApplied");
    const auto& load=need(r,a.kind,a.id,effort?"EffortApplied":drive?(rot?"ActuationTorque":"ActuationForce"):(rot?"Torque":"Force"),
                          drive && !effort?3:1,rot?"N·mm":"N");
    a.peakEffort=peak(load)*(rot?.001:1.);
    if(!drive || effort) a.peakPowerW=peak(need(r,a.kind,a.id,drive?"MechanicalPower":"Power",1,"W"));
    else {
        const auto& rate=need(r,"joints",jointId,"Rate",1,rot?"°/s":"mm/s");
        a.peakPowerW=0;
        for(size_t i=0;i<r.frames.size();++i) {
            const double w=amplitude(load,i)*std::abs(rate.values[i])*.001*(rot?pi/180.:1.);
            a.peakPowerW=std::max(a.peakPowerW,w);
        }
    }
}
void validateTarget(const std::vector<PathSample>& target) {
    if(target.size()<2) reject("目标轨迹至少需要两个点。");
    for(size_t i=0;i<target.size();++i) {
        const double s=target[i].seconds;
        if(!(s>=0 && s<=1) || (i && s<=target[i-1].seconds) || !std::isfinite(length(target[i].positionMm)))
            reject("目标进度须在 0 到 1 之间严格递增，坐标须为有限数。");
    }
}
double pathError(const std::vector<PathSample>& path,const std::vector<PathSample>& target,
                 std::vector<PathSample>& atTarget) {
    if(path.size()<2)reject("轨迹拟合需要至少两帧有效结果。");
    atTarget.clear();atTarget.reserve(target.size());
    validateTarget(target);
    double total=0;
    size_t j=1;
    for(const auto& p:target) {
        const auto t=path.front().seconds+p.seconds*(path.back().seconds-path.front().seconds);
        while(j+1<path.size() && path[j].seconds<t) ++j;
        const auto& l=path[j-1];const auto& h=path[j];
        const V actual=add(l.positionMm,mul(sub(h.positionMm,l.positionMm),(t-l.seconds)/(h.seconds-l.seconds)));
        atTarget.push_back({t,actual});
        const V d=sub(actual,p.positionMm);
        total+=dot(d,d);
    }
    return std::sqrt(total/target.size());
}
double sphereDistance(const std::vector<PathSample>& path,const V& c,double radius) {
    double result=std::numeric_limits<double>::max();
    if(!(radius>0) || !std::isfinite(radius) || !std::isfinite(length(c))) reject("禁入球范围无效。");
    for(size_t i=1;i<path.size();++i) {
        const auto& a=path[i-1].positionMm;
        const V v=sub(path[i].positionMm,a);
        const double f=dot(v,v)>0?std::clamp(dot(sub(c,a),v)/dot(v,v),0.,1.):0.;
        result=std::min(result,length(sub(add(a,mul(v,f)),c))-radius);
    }
    return result;
}
}
bool samplePointPath(const RigidResult& r,const PointTrack& p,std::vector<PathSample>& path,QString& error) {
    error.clear();path.clear();
    try {checkTime(r);track(r,p,path);return true;}
    catch(const std::exception& ex){path.clear();error=QString::fromUtf8(ex.what());return false;}
}

bool analyzeKinematicStudy(const NativeMotionDocument& doc,const RigidResult& r,
                           const StudyRequest& req,StudyMetrics& out,QString& error) {
    error.clear();out=StudyMetrics{};
    try {
        checkTime(r);
        if(!r.complete() || r.frames.size()<2) reject("候选未完成全程，不能参加优化。");
        const size_t n=r.frames.size();
        auto violation=[&](const QString& why,double delta) {
            out.violations<<why;
            out.violation+=delta;
        };
        for(const auto& c:r.channels) {
            if(c.sourceType=="joints" && c.variable=="ReactionForce") {
                check(c,n,3,"N");
                out.peakReactionN=std::max(out.peakReactionN,peak(c));out.hasForce=true;
            } else if(c.sourceType=="joints" && c.variable=="ReactionTorque") {
                check(c,n,3,"N·mm");
                out.peakReactionNmm=std::max(out.peakReactionNmm,peak(c));out.hasTorque=true;
            } else if(c.sourceType=="bodies" && c.variable=="Acceleration" && !doc.entity("bodies",c.sourceId).value("isFixed").toBool()) {
                check(c,n,3,"mm/s²");
                out.peakAccelMmS2=std::max(out.peakAccelMmS2,peak(c));out.hasAccel=true;
            }
        }
        if(req.transmission) {
            if(req.jointA==req.jointB || req.jointO4==req.jointB || req.jointA==req.jointO4)
                reject("A、B、O4 需要选取三个不同的铰点。");
            const auto& A=position(r,req.jointA);
            const auto& B=position(r,req.jointB);
            const auto& O=position(r,req.jointO4);
            out.transmissionDeg.reserve(n);
            out.minTransmissionDeg=91;
            for(size_t i=0;i<n;++i) {
                const V u=sub(triple(A,i),triple(B,i)),v=sub(triple(O,i),triple(B,i));
                if(length(u)<1.e-9 || length(v)<1.e-9) reject(QString("%1 s 两铰点重合，无法计算传动角。").arg(r.frames[i].seconds));
                const double rad=std::atan2(length(cross(u,v)),std::abs(dot(u,v)));
                const double angle=rad*180./pi;
                out.transmissionDeg.push_back(angle);
                if(angle<out.minTransmissionDeg) {
                    out.minTransmissionDeg=angle;out.minTime=r.frames[i].seconds;
                    // 两列为单位杆向量的 3 x 2 矩阵，最小奇异值为 sqrt(1-|cos|)。
                    out.minSigma=std::sqrt(2.)*std::sin(.5*rad);
                }
            }
            if(out.minTransmissionDeg<req.minAngleDeg || out.minSigma<req.minSigma || out.minSigma<=1.e-10)
                violation(QString("%1 s 传动角 %2°，两杆方向矩阵最小奇异值 %3")
                    .arg(out.minTime,0,'g',8).arg(out.minTransmissionDeg,0,'f',4).arg(out.minSigma,0,'g',5),
                    std::max(0.,req.minAngleDeg-out.minTransmissionDeg)/90.+std::max(0.,req.minSigma-out.minSigma));
        }
        if(req.track || !req.target.empty() || req.avoidSphere) {
            track(r,req.tracked,out.path);
            if(!req.target.empty()) {
                out.rmseMm=pathError(out.path,req.target,out.atTarget);
                if(req.maxRmseMm>=0 && out.rmseMm>req.maxRmseMm)
                    violation(QString("轨迹均方根误差 %1 mm 超限").arg(out.rmseMm),(out.rmseMm-req.maxRmseMm)/std::max(1.,req.maxRmseMm));
            }
            if(req.avoidSphere) {
                out.minClearanceMm=sphereDistance(out.path,req.obstacleCenterMm,req.exclusionRadiusMm);
                if(out.minClearanceMm<0)
                    violation(QString("测点路径进入禁入球 %1 mm").arg(-out.minClearanceMm),-out.minClearanceMm/req.exclusionRadiusMm);
            }
        }
        out.actuators=req.actuators;
        for(auto& a:out.actuators) sampleActuator(doc,r,a);
        if(req.sensor>=0 || req.boundSensor) {
            auto* ch=find(r,"sensors",req.sensor,"SensorValue");
            if(!ch || ch->components!=1) reject("请选择输出标量、单个分量或模值的有效测量。");
            check(*ch,n,1);
            out.sensorUnit=ch->unit;
            auto minmax=std::minmax_element(ch->values.begin(),ch->values.end());
            out.sensorMin=*minmax.first;out.sensorMax=*minmax.second;
            if(req.boundSensor) {
                if(!(req.sensorMin<=req.sensorMax)) reject("测量上限低于下限。");
                if(out.sensorMin<req.sensorMin || out.sensorMax>req.sensorMax)
                    violation(QString("测量 S%1 范围 [%2, %3] %4 越界").arg(req.sensor).arg(out.sensorMin).arg(out.sensorMax).arg(out.sensorUnit),
                        (std::max(0.,req.sensorMin-out.sensorMin)+std::max(0.,out.sensorMax-req.sensorMax))/std::max(1.,req.sensorMax-req.sensorMin));
            }
        }
        return true;
    } catch(const std::exception& ex) {error=QString::fromUtf8(ex.what());out=StudyMetrics{};out.violations<<error;return false;}
}

namespace {
// 原生导出会给运行编号加双引号，并将编号内的双引号写两次。
QStringList pathCsvFields(const QString& line,int row) {
    QStringList fields;
    int i=0;
    do {
        const int first=i;
        QString field;
        if(i<line.size() && line[i]=='"') {
            ++i;
            for(;;) {
                if(i==line.size())reject(QString("第 %1 行引号未闭合。").arg(row));
                const auto c=line.at(i++);
                if(c!='"')field+=c;
                else if(i<line.size() && line[i]=='"'){field+='"';++i;}
                else break;
            }
            if(i<line.size() && line[i]!=',')reject(QString("第 %1 行引号后需要逗号。").arg(row));
        } else {
            while(i<line.size() && line[i]!=',') {
                if(line[i]=='"')reject(QString("第 %1 行含有未转义的引号。").arg(row));
                ++i;
            }
            field=line.mid(first,i-first);
        }
        fields.append(field);
        if(fields.size()>9)reject(QString("第 %1 行应有九列。").arg(row));
    } while(i++<line.size());
    return fields;
}
}

bool parseStudyTargets(const QByteArray& csv,std::vector<PathSample>& target,QString& error,bool* worldOnly) {
    target.clear();error.clear();
    if(worldOnly)*worldOnly=false;
    try {
        if(csv.size()>8*1024*1024) reject("目标轨迹文件超过 8 MB。");
        const auto text=QString::fromUtf8(csv.constData(),csv.size());
        if(text.contains(QChar::Null) || text.contains(QChar::ReplacementCharacter))reject("请使用 UTF-8 编码的轨迹 CSV 文件。");
        const QRegularExpression separator("[,;\\t]");
        int count=0;
        QString source,run;
        qint64 frame=-1;
        for(int i=0,pos=0;pos<text.size();++i) {
            int end=text.indexOf('\n',pos);
            if(end<0)end=text.size();
            const QString line=text.mid(pos,end-pos).trimmed();
            pos=end+1;
            if(line.isEmpty() || line.startsWith('#')) continue;
            const auto fields=count==9 ? pathCsvFields(line,i+1) : line.split(separator);
            if(!count) {
                count=fields.size();
                if(count==9) {
                    if(line!="time_s,x_mm,y_mm,z_mm,frame,source,reference,run_id,partial")
                        reject("请保留点轨迹 CSV 的九列表头和列序，时间单位为 s，坐标单位为 mm。");
                    continue;
                }
                if(count!=3 && count!=4) reject("请使用 x,y,z、progress,x,y,z 或原生九列点轨迹 CSV，坐标单位 mm。");
                if(fields.at(count-3).trimmed().toLower().startsWith("x")) {
                    if(count==4 && !QStringList{"progress","进度","归一化进度"}.contains(fields[0].trimmed().toLower())) reject("首列应为归一化进度 progress。");
                    for(int k=0;k<3;++k) {
                        const auto label=QString("xyz").mid(k,1);
                        if(!QStringList{label,label+"_mm",label+"[mm]",label+"(mm)"}.contains(fields[k+count-3].trimmed().toLower()))
                            reject("列名和单位须为 x_mm、y_mm、z_mm。");
                    }
                    continue;
                }
            }
            if(fields.size()!=count) reject(QString("第 %1 行列数不一致。").arg(i+1));
            const int numeric=count==3 ? 3 : 4;
            PathSample p;
            for(int k=0;k<numeric;++k) {
                bool ok=false;const auto v=fields[k].trimmed().toDouble(&ok);
                if(!ok || !std::isfinite(v)) reject(QString("第 %1 行第 %2 列不是有效数值。").arg(i+1).arg(k+1));
                if(k==0 && numeric==4) p.seconds=v;
                else p.positionMm[k+3-numeric]=v;
            }
            if(count==9) {
                if(fields[8]!="0")reject(QString("第 %1 行缺少完整求解标记。请导出完整求解的轨迹（partial=0）。").arg(i+1));
                if(fields[6]!="World")reject(QString("第 %1 行参考系不符。请在世界坐标系（World）下重新导出点轨迹。").arg(i+1));
                if(fields[5].trimmed().isEmpty() || fields[7].trimmed().isEmpty())
                    reject(QString("第 %1 行缺少测点来源或运行编号。").arg(i+1));
                if(target.empty()){source=fields[5];run=fields[7];}
                if(fields[5]!=source || fields[7]!=run)
                    reject(QString("第 %1 行的测点来源或运行编号发生变化。请使用同一次求解的同一测点。").arg(i+1));
                if(!target.empty() && p.seconds<=target.back().seconds)
                    reject(QString("第 %1 行时间未严格递增。请检查重复或倒序的采样时刻。").arg(i+1));
                bool ok=false;
                const auto index=fields[4].toLongLong(&ok);
                if(!ok || index<=frame)reject(QString("第 %1 行帧号应为严格递增的非负整数。").arg(i+1));
                frame=index;
            }
            target.push_back(p);
        }
        if(count==3 && target.size()>=2)
            for(size_t i=0;i<target.size();++i) target[i].seconds=double(i)/(target.size()-1);
        if(count==9 && target.size()>=2) {
            // 用导出区间的实际时刻保留不等间隔采样和停留，不能用帧号代替时间。
            const double start=target.front().seconds,span=target.back().seconds-start;
            if(!(span>0.) || !std::isfinite(span))reject("轨迹起止时间差无效。");
            for(auto& p:target)p.seconds=(p.seconds-start)/span;
        }
        validateTarget(target);
        if(worldOnly)*worldOnly=count==9;
        return true;
    } catch(const std::exception& ex) {target.clear();error=QString::fromUtf8(ex.what());return false;}
}
}
