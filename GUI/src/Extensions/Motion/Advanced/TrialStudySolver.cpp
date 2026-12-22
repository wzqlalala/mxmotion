#include "TrialStudySolver.h"
#include "NativeKinematicStudy.h"
#include "TrialMates.h"
#include <QFile>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonDocument>
#include <QDir>
#include <QSet>
#include <cmath>
#include <algorithm>
#include <numeric>

namespace MxMotionExt::Trial {
using namespace MotionOcc;
using namespace MxMotionUi;
QStringList spatialObjectives() {
    return {"最小化约束反力峰值","最小化质心加速度峰值","最大化作动器行程","最大化最小传动角",
            "最小化三维轨迹均方根误差","最小化约束反力矩峰值","降低测量峰值","提高测量下限"};
}
namespace {
struct Variable {
    int entityId=-1;
    QString group,field,axis,name;
    double lowerBound=0,upperBound=0;
    QJsonObject source;
};
struct Plan {
    StudyRequest study;
    QVector<Variable> variables;
    QVector<double> start;
    int objKind=0;
    bool transEnabled=false,trajEnabled=false,actEnabled=false,degraded=false;
    double ratedEffort=1,ratedPower=1,maxStroke=1,jamLoad=0,minMargin=0,weightTraj=0,weightTrans=0;
};
bool decodeVariable(const NativeMotionDocument& doc,const QJsonObject& o,Variable& v,double& current,QString& error) {
    v.source=o;v.entityId=o["entityId"].toInt(-1);v.name=o["name"].toString();
    v.group=o["collection"].toString("joints");
    const auto path=o["fieldPath"].toString().split('.');
    const auto entity=doc.entity(v.group,v.entityId);
    const bool point=path.size()==2 &&
        ((v.group=="joints" && path[0]=="origin") || (v.group=="markers" && path[0]=="localPosition"));
    if(!point || path[1].size()!=1 || !QString("xyz").contains(path[1]) || !entity.value("enabled").toBool(true) ||
       !entity[path[0]].toObject()[path[1]].isDouble() || entity["cadReferences"].toObject().contains(path[0])){
        error=v.name+" · 请选择独立坐标定义的运动副或标记点，检查几何关联及启用状态。";return false;
    }
    v.field=path[0];v.axis=path[1];
    if(v.name.isEmpty())v.name=entity["name"].toString()+" "+v.axis.toUpper();
    v.lowerBound=o["lowerBound"].toDouble();v.upperBound=o["upperBound"].toDouble();
    current=entity[v.field].toObject()[v.axis].toDouble();
    if(!o["lowerBound"].isDouble() || !o["upperBound"].isDouble() || v.lowerBound>=v.upperBound ||
        current<v.lowerBound-1.e-10 || current>v.upperBound+1.e-10 || o["unit"].toString("mm")!="mm"){
        error=v.name+" · 请输入包含当前位置的有效范围，单位 mm。";return false;
    }
    v.source["name"]=v.name;v.source["unit"]="mm";v.source["initialValue"]=current;
    return true;
}
bool buildPlan(const NativeMotionDocument& doc,const QJsonObject& settings, Plan& snap,QString& error){
    if(!doc.collection("autoFlexBodies").isEmpty()){
        error="空间寻优需要刚体方案，请先移除柔性接口。";return false;
    }
    QSet<QString> keys;
    for(auto row:settings["variables"].toArray()){
        const auto o=row.toObject();
        if(!o["enabled"].toBool(true))continue;
        Variable v;double current=0;
        if(!decodeVariable(doc,o,v,current,error))return false;
        auto reserve=[&](const QString& group,int id,const QString& path){
            const auto key=group+"/"+QString::number(id)+"/"+path;
            if(keys.contains(key)){error=v.name+" · 同一坐标不能同时由多个变量控制。";return false;}
            keys.insert(key);return true;
        };
        if(!reserve(v.group,v.entityId,v.field+"."+v.axis))return false;
        for(auto link:o["linkedTargets"].toArray()) {
            auto target=link.toObject();
            if(!reserve(target["collection"].toString(v.group),target["entityId"].toInt(-1),target["fieldPath"].toString()))return false;
        }
        const int linked=o["linkedEntityId"].toInt(-1);
        if(linked>=0 && linked!=v.entityId && !reserve(v.group,linked,v.field+"."+v.axis))return false;
        snap.variables<<v;snap.start<<current;
    }
    if(snap.variables.isEmpty()){error="请启用至少一个位置变量。";return false;}
    const auto c=settings["config"].toObject();
    snap.objKind=c["objectiveIndex"].toInt(6);
    if(snap.objKind<0 || snap.objKind>=spatialObjectives().size()){error="请选择有效的寻优目标。";return false;}
    auto& r=snap.study;
    snap.transEnabled=c["enableTransmissionCheck"].toBool();
    snap.trajEnabled=c["enableTrajectoryFit"].toBool();
    snap.actEnabled=c["enableActuatorCapability"].toBool();
    snap.weightTrans=c["weightTransmission"].toDouble();
    snap.weightTraj=c["weightTrajectory"].toDouble();
    r.transmission=snap.transEnabled || snap.objKind==3;
    r.jointA=c["couplerJointAId"].toInt(1);r.jointB=c["sharedJointBId"].toInt(2);r.jointO4=c["followerPivotJointO4Id"].toInt(3);
    if(snap.transEnabled){
        r.minAngleDeg=c["minAllowedTransmissionDeg"].toDouble();r.minSigma=c["minAllowedSingularValue"].toDouble();
        if(r.minSigma<0 || r.minSigma>1 || r.minAngleDeg<0 || r.minAngleDeg>90){error="请核对传动角和最小奇异值范围。";return false;}
    }
    r.boundSensor=c["boundSensor"].toBool();
    r.sensorMin=c["sensorMin"].toDouble();r.sensorMax=c["sensorMax"].toDouble();
    if(r.boundSensor || snap.objKind==6 || snap.objKind==7){
        r.sensor=c["sensorId"].toInt(-1);
        if(r.sensor<0 || (r.boundSensor && r.sensorMin>r.sensorMax)){error="请指定标量测量并核对上下限。";return false;}
    }
    r.avoidSphere=c["avoidSphere"].toBool();
    r.track=snap.trajEnabled || snap.objKind==4 || r.avoidSphere;
    r.tracked.marker=c["targetMarkerId"].toInt(-1);
    r.tracked.joint=c["trackedJointId"].toInt(-1);
    r.tracked.body=c["trackedBodyId"].toInt(-1);
    r.tracked.relativeTo=c["referenceBodyId"].toInt(-1);
    if(r.track && r.tracked.marker<0 && r.tracked.joint<0 && r.tracked.body<0) {
        for(auto body:doc.collection("bodies"))if(!body.toObject()["isFixed"].toBool()){
            r.tracked.body=body.toObject()["id"].toInt(-1);break;
        }
        if(r.tracked.body<0){error="请指定跟踪点。";return false;}
    }
    const auto center=c["obstacleCenter"].toObject();
    r.obstacleCenterMm={center["x"].toDouble(),center["y"].toDouble(),center["z"].toDouble()};
    r.exclusionRadiusMm=c["exclusionRadiusMm"].toDouble();
    if(r.avoidSphere && r.exclusionRadiusMm<=0){error="禁入球半径必须大于零。";return false;}
    if(snap.trajEnabled || snap.objKind==4){
        if(c["targetWorldOnly"].toBool() && r.tracked.relativeTo!=-1) {
            error="九列点轨迹只能在世界坐标系下拟合。请更改参考系。";return false;
        }
        if(c["matchOrientation"].toBool() || !c["matchByProgress"].toBool(true)){
            error="空间曲线按进度匹配三维位置，请核对匹配方式。";return false;
        }
        for(auto value:c["targetTrajectory"].toArray()){
            auto row=value.toObject(),v=row["position"].toObject();
            if(!row["progress"].isDouble() || !v["x"].isDouble() || !v["y"].isDouble() || !v["z"].isDouble()){
                error="目标轨迹缺少进度或位置坐标。";return false;
            }
            r.target.push_back({row["progress"].toDouble(),{v["x"].toDouble(),v["y"].toDouble(),v["z"].toDouble()}});
        }
        if(r.target.size()<2){error="请导入至少两个目标轨迹点。";return false;}
        if(snap.trajEnabled)r.maxRmseMm=c["maxAllowedPosRmseMm"].toDouble(-1);
    }
    if(snap.actEnabled || snap.objKind==2){
        const auto kind=c["actuatorKind"].toString("drives");
        const int first=c["primaryActuator"].toInt(-1),second=c["secondaryActuator"].toInt(-1);
        if(first<0 || (snap.actEnabled && first==second)){error="请选择有效的主作动器，主副作动器不能重复。";return false;}
        r.actuators.push_back({kind,first});
        if(snap.actEnabled && second>=0)r.actuators.push_back({kind,second});
        snap.ratedEffort=c["ratedEffort"].toDouble(1.e12);snap.ratedPower=c["ratedPowerW"].toDouble(1.e12);
        snap.maxStroke=c["maxStroke"].toDouble(1.e12);snap.minMargin=c["minMargin"].toDouble();
        snap.jamLoad=c["jamLoad"].toDouble();snap.degraded=c["degraded"].toBool();
        if(snap.ratedEffort<=0 || snap.ratedPower<=0 || snap.maxStroke<=0 || snap.minMargin<0 || snap.minMargin>=100 || snap.jamLoad<0){
            error="请检查额定载荷、功率、行程、卡滞载荷和最小余量。";return false;
        }
    }
    if(c["vibEnabled"].toBool()){error="频响约束请使用设计优化中的频域分析。";return false;}
    return true;
}
bool assign(NativeMotionDocument& doc,const QVector<Variable>& vars,const QVector<double>& x,QString& error) {
    if(x.size()!=vars.size()){error="候选参数数量与设计变量不符。";return false;}
    auto data=doc.root["motionData"].toObject();
    for(int i=0;i<x.size();++i){
        const auto& v=vars[i];
        auto write=[&](QString group,int id,QString key,double value,bool relative=false){
            auto rows=data[group].toArray();auto names=key.split('.');
            if(names.size()!=2 || !std::isfinite(value) || names[1].size()!=1 || !QString("xyz").contains(names[1]) ||
               !((group=="joints" && names[0]=="origin") || (group=="markers" && names[0]=="localPosition")))return false;
            for(int k=0;k<rows.size();++k){
                auto row=rows.at(k).toObject();if(row["id"].toInt()!=id)continue;
                if(!row["enabled"].toBool(true) || row["cadReferences"].toObject().contains(names[0]))return false;
                auto point=row[names[0]].toObject();if(!point[names[1]].isDouble())return false;
                if(relative)value+=point[names[1]].toDouble();
                point[names[1]]=value;row[names[0]]=point;rows[k]=row;data[group]=rows;return true;
            }
            return false;
        };
        const auto path=v.field+"."+v.axis;
        const int linked=v.source["linkedEntityId"].toInt(-1);
        if(x[i]<v.lowerBound || x[i]>v.upperBound || !write(v.group,v.entityId,path,x[i]) ||
           (linked>=0 && linked!=v.entityId && !write(v.group,linked,path,x[i]))){
            error=v.name+" · 候选超出范围或位置引用已失效。";return false;
        }
        for(auto t:v.source["linkedTargets"].toArray()){
            auto target=t.toObject();
            bool relative=target["relativeDelta"].toBool();
            const double val=target["scale"].toDouble(1.)*(x[i]-(relative?v.source["initialValue"].toDouble():0.))+target["offset"].toDouble();
            if(!write(target["collection"].toString(v.group),target["entityId"].toInt(-1),target["fieldPath"].toString(),val,relative)){
                error=v.name+" · 联动位置引用已失效。";return false;
            }
        }
    }
    doc.root["motionData"]=data;return true;
}
OptEvalMetrics evaluate(const NativeMotionInput& input,const Plan& snap,const QVector<double>& x,std::atomic_bool& stop) {
    OptEvalMetrics m;
    auto invalid=[&](const QString& why){m.issue=why;m.feasible=false;return m;};
    if(stop)return invalid("已取消");
    auto candidate=input;QString err;
    if(!assign(candidate.document,snap.variables,x,err))return invalid(err);
    const auto& docTry=candidate.document;
    const auto exchange=docTry.root["geometryExchange"].toObject();
    if(!exchange["jointPlacements"].toArray().isEmpty()){
        MxGeo::Poses poses;
        if(!MxGeo::solveMates(docTry,exchange["parts"].toArray().size(),poses,err))return invalid(err);
    }
    RigidResult res;
    SolverCallbacks cb;cb.stopRequested=[&]{return stop.load();};
    if(solveNativeMotion(candidate,res,err,cb)!=SolveStatus::Completed || !res.complete())return invalid(err.isEmpty()?"未完成全程。":err);
    MotionOcc::StudyMetrics study;
    if(!MotionOcc::analyzeKinematicStudy(docTry,res,snap.study,study,err)) return invalid(err);
    if((snap.objKind==0 && !study.hasForce) || (snap.objKind==5 && !study.hasTorque) ||
       (snap.objKind==1 && !study.hasAccel)) return invalid("结果缺少所选目标通道。");
    m.peakReactionForce=study.peakReactionN;m.peakTorqueNmm=study.peakReactionNmm;
    m.hasSensor=snap.study.sensor>=0;
    m.sensorUnit=study.sensorUnit;m.sensorMin=study.sensorMin;m.sensorMax=study.sensorMax;
    m.clearance=snap.study.avoidSphere;
    if(m.clearance)m.minClearanceMm=study.minClearanceMm;
    if(m.hasSensor) {
        for(const auto& channel:res.channels) {
            if(channel.sourceType!="sensors" || channel.sourceId!=snap.study.sensor || channel.variable!="SensorValue" ||
               channel.components!=1 || channel.values.size()!=res.frames.size())continue;
            for(size_t i=0;i<res.frames.size();++i)m.samples.push_back({res.frames[i].seconds,channel.values[i]});
            break;
        }
    } else if(study.transmissionDeg.size()==res.frames.size()) {
        for(size_t i=0;i<res.frames.size();++i)m.samples.push_back({res.frames[i].seconds,study.transmissionDeg[i]});
    }
    m.peakComAccelMmS2=study.peakAccelMmS2;
    m.hasTransmission=snap.study.transmission;
    m.minTransmissionDeg=study.minTransmissionDeg;m.minSingularValue=study.minSigma;
    m.timeMin=study.minTime;
    m.hasPathError=!snap.study.target.empty();
    m.trajectoryRmseMm=study.rmseMm;
    for(const auto& p:study.path) {
        m.simulatedPathMm.push_back(QVector3D(p.positionMm[0],p.positionMm[1],p.positionMm[2]));
        m.timedPath.push_back({p.seconds,p.positionMm[0],p.positionMm[1],p.positionMm[2]});
    }
    for(size_t i=0;i<study.atTarget.size();++i) {
        const auto& q=study.atTarget[i]; const auto& ref=snap.study.target[i];
        m.matchedPath.push_back({ref.seconds,q.seconds,q.positionMm[0],q.positionMm[1],q.positionMm[2],
                                ref.positionMm[0],ref.positionMm[1],ref.positionMm[2]});
    }
    if(snap.study.sensor>=0) m.measurementRange=QString("S%1  [%2, %3] %4").arg(snap.study.sensor)
        .arg(study.sensorMin,0,'g',6).arg(study.sensorMax,0,'g',6).arg(study.sensorUnit);
    if(!study.actuators.empty()) {
        m.hasActuator=true;
        m.rotation=study.actuators.front().rotational;
        m.actuatorRange=study.actuators.front().range;
        m.effortMarginPct=m.powerMarginPct=m.strokeMarginPct=100.;
        for(const auto& act:study.actuators) {
            if(act.rotational!=m.rotation) return invalid("主副通道须为相同运动类型。");
            m.peakActuatorEffort=std::max(m.peakActuatorEffort,act.peakEffort);
            m.peakPowerW=std::max(m.peakPowerW,act.peakPowerW);
            const double load=act.peakEffort+(snap.degraded?snap.jamLoad:0.);
            m.effortMarginPct=std::min(m.effortMarginPct,100.*(1.-load/snap.ratedEffort));
            m.strokeMarginPct=std::min(m.strokeMarginPct,100.*(1.-act.range/snap.maxStroke));
            m.powerMarginPct=std::min(m.powerMarginPct,100.*(1.-act.peakPowerW/snap.ratedPower));
        }
        const auto margin=std::min({m.effortMarginPct,m.strokeMarginPct,m.powerMarginPct});
        if(snap.actEnabled && margin<snap.minMargin) {
            study.violations<<QString("作动器最低余量 %1%").arg(margin,0,'f',2);
            study.violation+=(snap.minMargin-margin)/100.;
        }
    }
    double J=m.peakReactionForce;
    if(snap.objKind==1) J=m.peakComAccelMmS2;
    if(snap.objKind==2) J=-m.actuatorRange;
    if(snap.objKind==3) J=-m.minTransmissionDeg;
    if(snap.objKind==4) J=m.trajectoryRmseMm;
    if(snap.objKind==5) J=m.peakTorqueNmm;
    if(snap.objKind==6) J=study.sensorMax;
    if(snap.objKind==7) J=-study.sensorMin;
    if(snap.trajEnabled && snap.objKind!=4) J+=snap.weightTraj*m.trajectoryRmseMm;
    if(snap.transEnabled && snap.objKind!=3) J+=snap.weightTrans*(90.-m.minTransmissionDeg);
    if(!std::isfinite(J)) return invalid("候选目标值无效。");
    m.calculated=true;m.feasible=study.feasible();m.issue=study.violations.join("，");
    m.objective=J;
    m.searchCost=m.feasible?J:1.e20*(1.+study.violation);
    return m;
}
} // namespace

QString studyAssemblyHash(const NativeMotionDocument& doc) {
    QJsonObject fields;
    for(auto key:{"geometryExchange","assemblyPositions","assemblyOffsets","assemblyDatums","pluginExtensions","_resultGeometrySource"})
        if(doc.root.contains(key) && !doc.root.value(key).isNull())fields[key]=doc.root.value(key);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QJsonDocument(fields).toJson(QJsonDocument::Compact));
    auto name=doc.root["geometryExchange"].toObject()["stepFile"].toString();
    if(!name.isEmpty()){
        QFile file(QDir(doc.baseDirectory).absoluteFilePath(name));
        if(!file.open(QIODevice::ReadOnly|QIODevice::Text) || !hash.addData(&file))return {};
    }
    return QString::fromLatin1(hash.result().toHex());
}
QString studyModelHash(const NativeMotionDocument& doc) {
    auto root=doc.root;
    auto data=root["motionData"].toObject();
    if(!root["geometryExchange"].toObject()["jointPlacements"].toArray().isEmpty()){
        // 姿态由源实例、定位规则及运动副唯一确定。运行时的变换缓存不参与模型签名。
        data.remove("cadPartWorldTransforms");
        data.remove("assemblyBindingSignatures");
    }
    root["motionData"]=data;
    return optimizationModelHash(root);
}
bool studyMatches(const SpatialResult& r,const NativeMotionDocument& doc,const QJsonObject& settings){
    int i=0;
    for(auto v:settings["variables"].toArray()){
        auto active=v.toObject();
        if(!active["enabled"].toBool(true))continue;
        if(i>=r.variables.size())return false;
        auto stored=r.variables.at(i++).toObject();
        for(auto key:{"collection","entityId","fieldPath","linkedEntityId","linkedTargets","lowerBound","upperBound"})
            if(active.value(key)!=stored.value(key))return false;
    }
    return i==r.variables.size() && !r.assemblyHash.isEmpty() && r.settingsHash==optimizationSettingsHash(settings) &&
        r.modelHash==studyModelHash(doc) && r.assemblyHash==studyAssemblyHash(doc);
}
void setStudy(NativeMotionDocument& doc,QJsonObject settings,const SpatialResult* result) {
    if(result)settings["result"]=result->toJson();else settings.remove("result");
    auto data=doc.root["motionData"].toObject();
    data["designOptimization"]=settings;
    doc.root["motionData"]=data;
}
bool applySpatialValues(NativeMotionDocument& doc,const QJsonArray& variables,const QVector<double>& x,QString& error){
    QVector<Variable> active;
    for(auto value:variables){
        Variable v;double current;
        if(!decodeVariable(doc,value.toObject(),v,current,error))return false;
        active<<v;
    }
    return assign(doc,active,x,error);
}
bool spatialVerify(const NativeMotionInput& base,const QJsonObject& settings,
                   const QVector<double>& x,SpatialMetrics& metric,QString& error,std::atomic_bool& stop) {
    Plan plan;
    if(!buildPlan(base.document,settings,plan,error))return false;
    metric=evaluate(base,plan,x,stop);error=metric.issue;
    return metric.calculated && metric.feasible && !stop.load();
}
bool spatialSearch(const NativeMotionInput& base,const QJsonObject& settings,
                   SpatialResult& out,QString& error,std::atomic_bool& stop,std::atomic_int& progress,bool baselineOnly) {
    Plan snap;
    if(!buildPlan(base.document,settings,snap,error))return false;
    const auto& actVars=snap.variables;
    const auto& x0=snap.start;const int n=x0.size();
    const auto c=settings["config"].toObject();
    const double sensFrac=std::clamp(c["sensitivityPerturbRatio"].toDouble(.02),.005,.5);
    const double tol=std::max(0.,c["functionTolerance"].toDouble(1.e-5));
    const int maxIters=std::clamp(c["maxIterations"].toInt(32),1,500);
    const int warmCnt=c["warmStartFromDoe"].toBool(true)?std::clamp(c["doeSampleCount"].toInt(12),2,12):0;
    const int doeSeed=std::clamp(c["randomSeed"].toInt(2026),0,1000000);
    const bool coordinateSearch=c["algorithm"]=="Coordinate";
    SpatialResult completed;
    int evalCnt=0;
    auto& trials=completed.trials;
    auto& outHistory=completed.history;
    auto evalCounted=[&](const QVector<double>& x){
        ++evalCnt;
        auto metric=evaluate(base,snap,x,stop);
        QJsonArray params;for(auto value:x)params.append(value);
        trials.append(QJsonObject{{"index",evalCnt},{"values",params},{"calculated",metric.calculated},
            {"feasible",metric.feasible},{"objective",metric.calculated?QJsonValue(metric.objective):QJsonValue()},
            {"issue",metric.issue}});
        return metric;
    };
    auto outBestM=completed.baseline=evalCounted(x0);
    auto outBestParams=x0;
    const auto record=[&](int iteration){
        if(!outBestM.calculated || (!outHistory.isEmpty() && outHistory.back().evalCount==evalCnt))return;
        outHistory.push_back({iteration,evalCnt,outBestM.objective,outBestM.minTransmissionDeg,
                              outBestM.minSingularValue,outBestM.trajectoryRmseMm});
    };
    record(0);
    if(!baselineOnly){
        // 各变量局部差分和有界初始采样均使用实际算例的完整时间历程。
        auto select=[&](const QVector<double>& x){
            auto m=evalCounted(x);
            if(m.calculated && m.searchCost<outBestM.searchCost){outBestM=m;outBestParams=x;}
        };
        for(int k=0;k<n;++k) {
            if(stop)return false;
            auto x=x0;
            x[k]=std::clamp(x[k]+sensFrac*(actVars[k].upperBound-actVars[k].lowerBound),actVars[k].lowerBound,actVars[k].upperBound);
            select(x);progress=20*(k+1)/n;
        }
        for(int j=0;j<warmCnt;++j){
            if(stop)return false;
            QVector<double> x(n);
            for(int k=0;k<n;++k){
                // 步距不与分层数互质时，每走完一个周期就切换余数类，保证每列覆盖所有分层。
                const int stride=2*k+3;
                const int period=warmCnt/std::gcd(stride,warmCnt);
                const int bin=(j*stride+k*7+doeSeed+j/period)%warmCnt;
                const double u=((bin<0?bin+warmCnt:bin)+.5)/warmCnt;
                x[k]=actVars[k].lowerBound+u*(actVars[k].upperBound-actVars[k].lowerBound);
            }
            select(x);progress=20+15*(j+1)/warmCnt;
        }
        if (!coordinateSearch)
        {
            struct Vertex { QVector<double> x; OptEvalMetrics m; };
            std::vector<Vertex> simplex(static_cast<std::size_t>(n + 1));
            simplex[0] = {outBestParams, outBestM};
            for (int i = 0; i < n; ++i)
            {
                if (stop.load())
                    return false;
                QVector<double> xi = outBestParams;
                const double step = 0.18 * (actVars[i].upperBound - actVars[i].lowerBound);
                xi[i] = (xi[i] + step <= actVars[i].upperBound)
                    ? (xi[i] + step)
                    : std::clamp(xi[i] - step, actVars[i].lowerBound, actVars[i].upperBound);
                simplex[static_cast<std::size_t>(i + 1)] = {xi, evalCounted(xi)};
            }

            auto clampVec = [&](QVector<double> v) {
                for (int i = 0; i < n; ++i)
                    v[i] = std::clamp(v[i], actVars[i].lowerBound, actVars[i].upperBound);
                return v;
            };

            const auto updateSimplex=[&]{
                std::sort(simplex.begin(), simplex.end(), [](const Vertex& a, const Vertex& b) {
                    return a.m.searchCost < b.m.searchCost;
                });
                if (simplex.front().m.calculated && simplex.front().m.searchCost < outBestM.searchCost)
                {
                    outBestM = simplex.front().m;
                    outBestParams = simplex.front().x;
                }
            };
            updateSimplex();
            for (int it = 1; it <= maxIters; ++it)
            {
                if (stop.load())
                    return false;
                if (std::abs(simplex.back().m.searchCost - simplex.front().m.searchCost) <= tol) {
                    record(it);
                    break;
                }

                QVector<double> centroid(n, 0.0);
                for (int k = 0; k < n; ++k)
                    for (int i = 0; i < n; ++i)
                        centroid[i] += simplex[static_cast<std::size_t>(k)].x[i] / double(n);

                QVector<double> xr(n);
                for (int i = 0; i < n; ++i)
                    xr[i] = 2.0 * centroid[i] - simplex.back().x[i];
                xr = clampVec(xr);
                const OptEvalMetrics mr = evalCounted(xr);
                if (stop.load())
                    return false;

                if (mr.searchCost < simplex.front().m.searchCost)
                {
                    QVector<double> xe(n);
                    for (int i = 0; i < n; ++i)
                        xe[i] = centroid[i] + 2.0 * (xr[i] - centroid[i]);
                    xe = clampVec(xe);
                    const OptEvalMetrics me = evalCounted(xe);
                    simplex.back() = (me.searchCost < mr.searchCost) ? Vertex{xe, me} : Vertex{xr, mr};
                }
                else if (mr.searchCost < simplex[static_cast<std::size_t>(n - 1)].m.searchCost)
                {
                    simplex.back() = {xr, mr};
                }
                else
                {
                    QVector<double> xc(n);
                    for (int i = 0; i < n; ++i)
                        xc[i] = centroid[i] + 0.5 * (simplex.back().x[i] - centroid[i]);
                    xc = clampVec(xc);
                    const OptEvalMetrics mc = evalCounted(xc);
                    if (mc.searchCost < simplex.back().m.searchCost)
                    {
                        simplex.back() = {xc, mc};
                    }
                    else
                    {
                        for (std::size_t k = 1; k <= static_cast<std::size_t>(n); ++k)
                        {
                            if (stop.load())
                                return false;
                            for (int i = 0; i < n; ++i)
                                simplex[k].x[i] = 0.5 * (simplex[0].x[i] + simplex[k].x[i]);
                            simplex[k].x = clampVec(simplex[k].x);
                            simplex[k].m = evalCounted(simplex[k].x);
                        }
                    }
                }
                // 本轮反射、扩张、收缩或整体缩放后再登记候选和累计评价次数。
                updateSimplex();
                record(it);
                progress=35 + static_cast<int>(std::round(65.0 * it / maxIters));
            }
        }
        else
        {
            double stepFrac = 0.22;
            for (int it = 1; it <= maxIters; ++it)
            {
                if (stop.load())
                    return false;
                const double prevObj = outBestM.searchCost;
                bool improved = false;
                for (int i = 0; i < n; ++i)
                {
                    if (stop.load())
                        return false;
                    const double delta = stepFrac * (actVars[i].upperBound - actVars[i].lowerBound);
                    for (double dir : {-1.0, 1.0})
                    {
                        QVector<double> cand = outBestParams;
                        cand[i] = std::clamp(outBestParams[i] + dir * delta, actVars[i].lowerBound, actVars[i].upperBound);
                        const OptEvalMetrics mc = evalCounted(cand);
                        if (mc.calculated && mc.searchCost + 1.0e-9 < outBestM.searchCost)
                        {
                            outBestM = mc;
                            outBestParams = cand;
                            improved = true;
                            break;
                        }
                    }
                }
                record(it);
                progress=35 + static_cast<int>(std::round(65.0 * it / maxIters));
                if (!improved)
                    stepFrac *= 0.5;
                if (stepFrac < 0.005 || (improved && std::abs(prevObj - outBestM.searchCost) <= tol))
                    break;
            }
        }
    }
    if(stop)return false;
    if(!outBestM.calculated){error=completed.baseline.issue;return false;}
    completed.initialValues=x0;completed.values=outBestParams;completed.candidate=outBestM;
    completed.evaluations=evalCnt;
    completed.modelHash=studyModelHash(base.document);
    completed.assemblyHash=studyAssemblyHash(base.document);
    completed.settingsHash=optimizationSettingsHash(settings);
    for(const auto& v:snap.variables)completed.variables.append(v.source);
    completed.title=spatialObjectives()[snap.objKind];
    if(outBestM.hasSensor){
        completed.curveTitle=QString("S%1 · %2 / %3").arg(snap.study.sensor)
            .arg(base.document.entity("sensors",snap.study.sensor)["name"].toString(),outBestM.sensorUnit);
        if(snap.objKind>=6)completed.title+="  "+completed.curveTitle;
    }else if(outBestM.hasTransmission)completed.curveTitle="传动角 / °";
    out=std::move(completed);progress=100;return true;
}
}
