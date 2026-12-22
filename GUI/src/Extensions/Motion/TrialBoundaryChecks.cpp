#pragma execution_character_set("utf-8")
#include "NativeMotionGeometry.h"
#include "MxReadoutGeometry.h"
#include "NativeMotionSolver.h"
#include "MotionMeasurementPanels.h"
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MxMotionExt {
namespace {
using namespace MotionOcc;
using Report=std::function<void(bool,QString,QString)>;
QJsonObject xyz(double x=0.,double y=0.,double z=0.) {
    return {{"x",x},{"y",y},{"z",z}};
}
void setRows(NativeMotionDocument& d,const QString& section,const QJsonArray& rows) {
    auto data=d.root["motionData"].toObject();
    data[section]=rows;
    d.root["motionData"]=data;
}
void settings(NativeMotionInput& input,const QJsonObject& sc){
    replaceMeasurementRow(input.document,"scenarios",sc);
    input.scenario.duration=sc["endTime"].toDouble(input.scenario.duration);
    input.scenario.step=sc["stepSize"].toDouble(input.scenario.step);
}
bool aligned(const RigidResult& result){
    for(const auto& channel:result.channels)
        if(channel.values.size()!=result.frames.size()*channel.components)return false;
    return !result.frames.empty();
}
QString details(const RigidResult& r,const QString& why) {
    return QString("%1 帧，截止 %2 s，最后尝试 %3 s。%4 %5").arg(r.frames.size())
        .arg(r.frames.empty()?-1.:r.frames.back().seconds).arg(r.attemptedTime).arg(why)
        .arg(r.diagnostics.join(" ").right(166));
}
const ResultChannel* channel(const RigidResult& r,const QString& source,int id,const QString& key){
    for(const auto& c:r.channels)if(c.sourceType==source && c.sourceId==id && c.variable==key)return &c;
    return nullptr;
}
void curveBoundary(const NativeMotionInput& source,const Report& report){
    QString why;
    for(const QString& analysis:QStringList{"Dynamic","Kinematic","QuasiStatic"}){
        auto input=source;
        auto& d=input.document;
        auto force=d.entity("scalarForces",4);
        force["forceFunction"]="table_strict(S12,[mm],[N],95.1,98,101,-20)";
        replaceMeasurementRow(d,"scalarForces",force);
        auto scenario=d.entity("scenarios",input.scenario.id);
        scenario["analysisType"]=analysis;
        settings(input,scenario);
        if(analysis=="QuasiStatic"){
            RigidResult r;
            const auto status=solveNativeMotion(input,r,why);
            report(status==SolveStatus::Completed && aligned(r) && r.frames.size()==1 &&
                   r.termination==ResultTermination::NumericalTermination && std::abs(r.attemptedTime-.002)<1.e-9 &&
                   r.diagnostics.join(" ").contains("未平衡载荷"),"B08 准静态无支承仅保留初态",details(r,why));
            replaceMeasurementRow(d,"joints",{{"id",1},{"name","受力端支承"},{"jointType","Fixed"},
                {"enabled",true},{"actionBodyId",2},{"baseBodyId",0},{"origin",xyz(0,150)},{"axis",xyz(0,0,1)}});
        }
        RigidResult result;
        why.clear();
        const auto status=solveNativeMotion(input,result,why);
        const auto event=result.events.isEmpty()?QJsonObject{}:result.events.last().toObject();
        report(status==SolveStatus::Completed && !result.complete() && aligned(result) && result.frames.size()==25 &&
               std::abs(result.frames.back().seconds-.048)<1.e-9 && std::abs(result.attemptedTime-.05)<1.e-9 &&
               event["sourceType"]=="scalarForces" && event["sourceId"].toInt(-1)==4 &&
               result.diagnostics.join(" ").contains("超出试验曲线范围"),"A11 B08 "+analysis+" 曲线越界",details(result,why));
    }
}
void geometryBoundary(const NativeMotionInput& source,const Report& report){
    for(const int samples:{2,500,0}){
        const bool plane=samples==0;
        // 有限几何位于原点至 10 mm。约束几何存储在机架质心系。
        auto input=source;
        auto& d=input.document;
        auto b=d.entity("bodies",1);
        b["centerOfMass"]=xyz(5,5,5);b["initialVelocity"]=xyz(10.);
        setRows(d,"bodies",{d.entity("bodies",0),b});
        for(const QString& key:QStringList{"drives","sensors","scalarForces"})setRows(d,key,{});
        input.bodies.erase(std::remove_if(input.bodies.begin(),input.bodies.end(),[](const auto& item){
            return item.body.id==2;
        }),input.bodies.end());
        Vector3d center{};
        for(auto& item:input.bodies){
            if(item.body.id==1)item.properties.centerMm={5.,5.,5.};
            if(item.body.id==0)center=item.properties.centerMm;
        }
        auto j=d.entity("joints",0);
        j["name"]="滑道末端";j["jointType"]=plane?"PointOnSurface":"PointOnCurve";
        j["origin"]=xyz(5,plane?5.:0.);
        j[plane?"surfaceFaceIds":"curveEdgeIds"]=QJsonArray{1};
        replaceMeasurementRow(d,"joints",j);
        auto geometry=std::make_shared<NativeMotionGeometry>();
        auto& g=geometry->joints[0];
        if(plane){
            g.surface.nodes={0.,0.,0.,10.,0.,0.,10.,10.,0.,0.,10.,0.};
            g.surface.triangles={0,1,2,0,2,3};
        }else for(int i=0;i<samples;++i)
            g.curveJ.nodes.insert(g.curveJ.nodes.end(),{10.*i/(samples-1),0.,0.});
        auto& nodes=plane?g.surface.nodes:g.curveJ.nodes;
        for(size_t i=0;i<nodes.size();++i)nodes[i]-=center[i%3];
        input.geometry=geometry;
        auto sc=d.entity("scenarios",input.scenario.id);sc["stepSize"]=.01;sc["endTime"]=1.;
        settings(input,sc);
        RigidResult r;QString error;
        const auto status=solveNativeMotion(input,r,error);
        double last=-1.,maxDiff=0.;
        for(const auto& f:r.frames)for(const auto& body:f.bodies)if(body.bodyId==1){
            last=body.positionMm[0];maxDiff=std::max(maxDiff,std::abs(last-5.-10.*f.seconds));
        }
        const auto event=r.events.isEmpty()?QJsonObject{}:r.events.last().toObject();
        report(status==SolveStatus::Completed && aligned(r) && r.termination==ResultTermination::GeometryBoundary &&
               r.frames.size()==51 && std::abs(r.attemptedTime-.51)<1.e-9 && std::abs(last-10.)<1.e-7 && maxDiff<1.e-7 &&
               event["sourceType"]=="joints" && event["sourceId"].toInt(-1)==0 && event["event"]=="几何越界",
               plane?"B08 有限面终点":samples==2?"B08 双端点直边终点":"B08 采样直边终点",QString("位置 %1 mm，最大差 %2 mm，").arg(last).arg(maxDiff)+details(r,error));
    }
}
// 保留机构上主铰和滑座的实际约束，分别验证相容、不相容和初始不相容三类命令。
void interlocks(const NativeMotionInput& source,const Report& report){
    for(const auto& analysis:QStringList{"Dynamic","Kinematic"}){
        for(const auto& kind:QStringList{"未解除保险","保持不动","经固定支架","普通驱动","错轴双铰","锁住滑座","停用保险","初始矛盾"}){
            auto input=source;
            auto& d=input.document;
            auto j=d.entity("joints",2);
            auto sc=d.entity("scenarios",input.scenario.id);
            sc["analysisType"]=analysis;
            if(kind=="保持不动"){
                auto rows=sc["actionSequence"].toArray();
                auto target=rows[1].toObject();target["target"]=0.;rows[1]=target;sc["actionSequence"]=rows;
            }else if(kind=="经固定支架"){
                auto b=d.entity("bodies",0);b["id"]=3;b["name"]="第二固定支架";
                replaceMeasurementRow(d,"bodies",b);j["baseBodyId"]=3;
                auto it=std::find_if(input.bodies.begin(),input.bodies.end(),[](const auto& v){return v.body.id==0;});
                if(it==input.bodies.end()){report(false,"B07 机架","没有固定体");continue;}
                auto frame=*it;frame.body.id=3;frame.body.name="第二固定支架";input.bodies.push_back(frame);
            }else if(kind=="普通驱动" || kind=="初始矛盾"){
                sc["sequenceEnabled"]=false;
                auto drive=d.entity("drives",1);
                drive["expression"]=kind=="初始矛盾"?"15deg":"step(t,0.5[s],0[deg],1.5[s],30[deg])";
                replaceMeasurementRow(d,"drives",drive);
            }else if(kind=="错轴双铰"){j["jointType"]="Revolute";j["origin"]=xyz(10,150);}
            else if(kind=="锁住滑座"){j["actionBodyId"]=1;j["origin"]=xyz(100);}
            else if(kind=="停用保险")j["enabled"]=false;
            settings(input,sc);replaceMeasurementRow(d,"joints",j);
            RigidResult r;QString error;
            const auto status=solveNativeMotion(input,r,error);
            const auto name="B07 B08 "+analysis+" "+kind;
            if(kind=="初始矛盾"){
                report(status==SolveStatus::Failed && r.frames.empty(),name,details(r,error));continue;
            }
            const bool full=kind=="停用保险" || kind=="保持不动", slide=kind=="锁住滑座";
            bool good=status==SolveStatus::Completed && aligned(r) && r.frames.size()==size_t(full?201:slide?1:51) &&
                r.termination==(full?ResultTermination::EndTime:ResultTermination::ConstraintConflict);
            double peak=0.,end=-999.,travel=-999.;
            for(const auto& f:r.frames)for(const auto& state:f.joints){
                if(state.jointId==1){end=state.position;peak=std::max(peak,std::abs(end));}
                if(state.jointId==0)travel=state.position;
                if(state.jointId==2 && kind=="停用保险")good=false;
            }
            good=good && std::abs(end-(kind=="停用保险"?30.:0.))<1.e-4 && (kind=="停用保险" || peak<1.e-6) &&
                 std::abs(travel-(slide || kind=="普通驱动"?0.:10.))<1.e-6;
            auto ev=r.events.isEmpty()?QJsonObject():r.events.last().toObject();
            auto id=ev["sourceId"].toInt(-1);
            if(!full){
                if(kind=="错轴双铰"){
                    const bool joint=ev["sourceType"]=="joints" && (id==1 || id==2);
                    const bool drive=ev["sourceType"]=="drives" && id==1;
                    good=good && (joint || drive) && std::abs(r.attemptedTime-.51)<1.e-9 &&
                         r.diagnostics.join(" ").contains(d.entity(joint?"joints":"drives",id)["name"].toString());
                }else good=good && ev["sourceType"]=="joints" && id==2 && r.diagnostics.join(" ").contains("未释放的保险销");
                if(kind=="未解除保险"){
                    const auto* stage=channel(r,"actions",2,"ActionState");
                    good=good && stage && !stage->values.empty() && stage->values.back()==4. && ev["event"]=="机构锁止" &&
                         std::abs(ev["target"].toDouble()-30.)<1.e-8 && std::abs(ev["measured"].toDouble()-10.)<1.e-8;
                }
            }
            report(good,name,QString("主铰 %1°，行程 %2 mm，%3 #%4。").arg(end).arg(travel)
                        .arg(ev["sourceType"].toString()).arg(id)+details(r,error));
        }
    }
}
// 5 ms 补采与 17 ms 普通输出不共用同一时钟，3 ms 延迟从前序实际完成时起算。
void triggering(const NativeMotionInput& source,const Report& report) {
    for(const auto& analysis:QStringList{"Dynamic","Kinematic"}){
        for(int mode=0;mode<3;++mode){
            auto input=source;auto& doc=input.document;
            auto scenario=doc.entity("scenarios",input.scenario.id);
            scenario["analysisType"]=analysis;scenario["stepSize"]=.017;scenario["eventSampleStep"]=.005;
            auto sequence=scenario["actionSequence"].toArray();
            auto row=sequence.at(1).toObject();
            row["trigger"]="Formula";row["conditionUnit"]="N";row["threshold"]=20.;
            row["dwell"]=.03;row["hysteresis"]=.2;
            row["condition"]="S12_X * 2[N/mm]";
            if(mode){
                row["afterId"]=1;row["start"]=.003;
                row["condition"]=mode==1?"table_strict(t,[s],[N],0.503,19,0.508,20,0.6,22)":
                                          "table_strict(t,[s],[N],0.503,19,0.509,19.1)";
            }
            sequence[1]=row;scenario["actionSequence"]=sequence;
            settings(input,scenario);
            RigidResult r;QString error;
            const auto status=solveNativeMotion(input,r,error);
            double eventTime=-1.;int count=0;
            for(const auto& e:r.events){
                const auto event=e.toObject();
                if(event["actionId"]==2 && event["event"]==(mode==2?"条件无效":"启动")){
                    eventTime=event["time"].toDouble(-1.);++count;
                }
            }
            bool ok=status==SolveStatus::Completed && aligned(r) && r.complete()==(mode!=2) && count==1 &&
                     std::abs(eventTime-(mode==2?.51:mode?.538:.53))<1.e-9;
            if(mode==2)ok=ok && std::abs(r.frames.back().seconds-.51)<1.e-8 &&
                !r.events.last().toObject().contains("measured") && r.diagnostics.join(" ").contains("主铰展开");
            report(ok,"B06 "+analysis+(mode==2?" 延迟条件超出有效范围":mode?" 延迟条件在有效范围内":" 连续满足条件"),
                QString("事件时刻 %1 s，共 %2 条。").arg(eventTime).arg(count)+details(r,error));
        }
    }
}
void tyreDisplay(const NativeMotionInput& source,const RigidResult& r,const Report& report){
    const ReadoutGeometryIndex index(&source.document,r.channels);
    const auto* contact=channel(r,"tires",1,"Contact");
    const auto* force=channel(r,"tires",1,"Fz");
    bool ok=contact && force && aligned(r);
    int on=0,off=0;
    for(size_t frame=0;ok && frame<r.frames.size();++frame){
        const auto& poses=r.frames[frame].bodies;
        const auto geometry=index.resolve(poses,int(frame),*force,0);
        if(contact->values.at(frame)>.5){
            ++on;
            ok=geometry.anchored && geometry.force && std::abs(geometry.globalForceN[2]-force->values.at(frame))<1.e-9;
        }else{
            ++off;
            ok=!geometry.anchored && !geometry.force && force->values.at(frame)==0.;
        }
    }
    report(ok && on>0 && off>0,"T02 离地帧不显示接地箭头",QString("接地 %1 帧，离地 %2 帧。").arg(on).arg(off));
}
void rebound(const NativeMotionInput& source,const Report& report) {
    auto input=source;
    auto& d=input.document;
    setRows(d,"drives",{});
    auto sc=d.entity("scenarios",input.scenario.id);
    sc["linearizedSubsteps"]=1;
    settings(input,sc);
    RigidResult coarse;QString error;
    const double exact=1000.*std::cos(std::sqrt(1000.)*.025);
    double end=-1.;
    const bool solved=solveNativeMotion(input,coarse,error)==SolveStatus::Completed;
    if(const auto* load=channel(coarse,"tires",1,"Fz");load && !load->values.empty())end=load->values.back();
    report(solved && coarse.complete() && aligned(coarse) && std::abs(end-exact)<2.,"T04 无驱动自由回弹",
        QString("解析值 %1 N，0.1 ms 结果 %2 N。").arg(exact).arg(end)+error);
    auto plugin=d.root["pluginExtensions"].toObject(),section=plugin["vehicle"].toObject();
    auto rows=section["entities"].toArray();
    auto setRoad=[&](const QJsonObject& road){
        rows[1]=road;section["entities"]=rows;plugin["vehicle"]=section;d.root["pluginExtensions"]=plugin;
    };
    auto road=rows.at(1).toObject();
    road["subType"]="Profile";
    road["params"]=QJsonObject{{"samples",QJsonArray{QJsonArray{0.,0.},QJsonArray{10.,0.}}}};
    setRoad(road);sc["stepSize"]=.00005;settings(input,sc);
    RigidResult fine;
    error.clear();
    const bool done=solveNativeMotion(input,fine,error)==SolveStatus::Completed;
    double impulse=0.,momentum=-1.,value=-1.;
    if(const auto* f=channel(fine,"tires",1,"Fz");f && !f->values.empty()){
        value=f->values.back();
        for(size_t i=1;i<f->values.size();++i)impulse+=input.scenario.step*(f->values[i]+f->values[i-1])*.5;
    }
    if(!fine.frames.empty())for(const auto& b:fine.frames.back().bodies)if(b.bodyId==1)momentum=.1*b.velocityMmS[2];
    report(done && aligned(fine) && fine.complete() && std::abs(value-exact)<std::abs(end-exact) &&
           std::abs(impulse-momentum)<.02,"T04 有限道面边界与冲量守恒",
           QString("0.05 ms 结果 %1 N，冲量 %2 N·s，动量 %3 kg·m/s。").arg(value).arg(impulse).arg(momentum)+error);
    road["hardpointOrigin"]=xyz(1.);setRoad(road);
    RigidResult invalid;
    error.clear();
    const bool failed=solveNativeMotion(input,invalid,error)==SolveStatus::Failed;
    report(failed && invalid.frames.empty() && error.contains("超出"),"T04 轮胎基点真实越界拒绝计算",error);
}
}
void checkTrialBoundaries(int example,const MotionOcc::NativeMotionInput& source,const MotionOcc::RigidResult& result,const Report& report) {
    if(example==1){curveBoundary(source,report);geometryBoundary(source,report);}
    if(example==2)triggering(source,report);
    if(example==14 || example==15)tyreDisplay(source,result,report);
    if(example==17)interlocks(source,report);
    if(example==14)rebound(source,report);
}
}
