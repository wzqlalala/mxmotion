#pragma once
#include "NativeAerodynamics.h"
#include "NativeEvaluationError.h"
#include "NativeMotionSolver.h"
#include "NativePhysicalInput.h"
#include "motion/functions/Function_Base.h"
#include <QJsonArray>
#include <cmath>

// 求解入口返回是否拿到结果（包括有有效帧的提前中止），每项核查由调用者记入本端报告。
template<class Solve,class Test>
void runAeroEvaluationChecks(Solve solve,Test test) {
    using namespace MotionOcc;
    const auto xyz=[](double x,double y,double z){return QJsonObject{{"x",x},{"y",y},{"z",z}};};
    const auto origin=xyz(0,0,0);
    const auto body=[&](int id) {
        return QJsonObject{{"id",id},{"name",id?"翼段":"台架"},{"isFixed",id==0},{"mass",1.},
            {"centerOfMass",origin},{"inertia",QJsonArray{9000.,9000.,9000.,0.,0.,0.}},
            {"inertiaConvention","tensor"},{"isCustomMassProps",true},{"enabled",true}};
    };
    // 轴、质心、气动力作用点重合，攻角仅由规定的转动决定。
    const QJsonObject joint{{"id",0},{"name","迎角轴"},{"enabled",true},{"baseBodyId",0},{"actionBodyId",1},
        {"jointType","Revolute"},{"origin",origin},{"axis",xyz(0,1,0)}};
    const QJsonObject drive{{"id",0},{"name","倾角"},{"enabled",true},{"targetJointId",0},{"targetType","Joint"},
        {"controlMode","Position"},{"motionType","Rotation"},{"expression","step(t,0.01s,0deg,0.09s,-12deg)"}};
    const QJsonObject scenario{{"id",0},{"name","扫角"},{"analysisType","Dynamic"},{"enabled",true},
        {"gravity",origin},{"endTime",.1},{"stepSize",.005},{"presetMode","AUTO"},{"usePreset",true}};
    const QJsonObject input{{"id",6},{"name","独立控制输入"},{"enabled",true},{"inputType","Expression"},
        {"expression","2"},{"outputUnit","1"},{"timeStart",0.},{"timeEnd",.1}};
    const QJsonObject cfg{{"densityKgM3",1.225},{"referenceAreaM2",.12},{"windMS",xyz(40,0,0)},{"cl",.45},{"cd",.03}};
    const QJsonObject wing{{"id",6},{"name","翼段气动力"},{"loadType","Aerodynamic"},{"enabled",true},
        {"bodyId",1},{"actionBodyId",1},{"actionPoint",origin},{"direction",xyz(0,0,1)},
        {"directionMode","BodyFixed"},{"magnitudeMode","Constant"},{"aerodynamics",cfg}};
    const auto model=[&](QJsonObject load,bool sameId=false) {
        QJsonObject data{{"bodies",QJsonArray{body(0),body(1)}},{"joints",QJsonArray{joint}},
            {"drives",QJsonArray{drive}},{"scenarios",QJsonArray{scenario}},{"vectorForces",QJsonArray{load}}};
        if(sameId) data["controlInputs"]=QJsonArray{input};
        NativeMotionDocument doc;
        doc.root={{"formatVersion",1},{"motionData",data}};
        return doc;
    };
    try {
        auto load=wing;
        load.remove("directionMode");
        test("气动力缺省法向随体",aerodynamicIssue(model(load),load).isEmpty(),{});
        load["directionMode"]="GlobalFixed";
        const auto issue=aerodynamicIssue(model(load),load);
        test("气动力拒绝显式全局法向并定位对象",issue.contains("翼段气动力") && issue.contains("BodyFixed"),issue);
        load=wing;
        auto bad=cfg;bad["windScale"]="1/0";load["aerodynamics"]=bad;
        const auto initial=aerodynamicIssue(model(load),load);
        test("气动力倍率初始无效时阻止求解",initial.contains("翼段气动力") && initial.contains("分母"),initial);
        const QString formula="1+sqrt(0.06-time/1[s])";
        bool ordinary=false;
        try {
            nativeTrajectoryFunction(model(wing,true),input,{},formula,"1")->Get_y(.1);
        } catch(const NativeEvaluationError& ex) {
            ordinary=ex.collection=="controlInputs" && ex.id==6;
        }
        test("普通控制输入错误仍归属控制输入",ordinary,{});
        {
            // 参数以速度输入。交换相近名称时，公式应跟随原参数行，单位和数字保持不变。
            auto air=cfg;air["windScale"]="P_gust/40[m/s]+0*P_gust2/1[m/s]";
            auto entry=wing;entry["aerodynamics"]=air;
            auto doc=model(entry);
            QJsonObject a{{"name","gust"},{"formula","80"},{"unit","m/s"}};
            QJsonObject b{{"name","gust2"},{"formula","20"},{"unit","m/s"}};
            int badRow=-1;
            QString error;
            const bool ready=applyGlobalParameters(doc,QJsonArray{a,b},error,badRow);
            const auto before=doc.root;
            a["originalName"]="gust";b["originalName"]="gust2";
            const bool refused=ready && !applyGlobalParameters(doc,QJsonArray{b},error,badRow);
            test("气动力倍率引用的参数不能删除",refused && before==doc.root && error.contains("gust"),error);
            a["name"]="gust2";
            const bool duplicate=ready && !applyGlobalParameters(doc,QJsonArray{a,b},error,badRow);
            test("气动力参数重名时整表保持原状",duplicate && before==doc.root,error);
            b["name"]="gust";
            const bool swapped=ready && applyGlobalParameters(doc,QJsonArray{a,b},error,badRow);
            const auto migrated=doc.entity("vectorForces",6);
            const auto scale=migrated["aerodynamics"].toObject()["windScale"].toString();
            double factor=0.;
            const bool same=swapped && scale=="P_gust2/40[m/s]+0*P_gust/1[m/s]" &&
                previewPhysicalInput(scale,"1",doc,{},0.,factor,error,false) && std::abs(factor-2.)<1.e-12 &&
                aerodynamicIssue(doc,migrated).isEmpty();
            test("交换气动力倍率参数名后保留单位与数值",same,scale+" "+error);
        }
        for(bool polar:{false,true}) for(bool sameId:{false,true}) {
            auto a=cfg;
            if(polar) a["polar"]=QJsonArray{QJsonArray{-1.,.1,.01},QJsonArray{1.,.2,.02}};
            else a["windScale"]=formula;
            load["aerodynamics"]=a;
            RigidResult result;
            const bool saved=solve(model(load,sameId),result);
            const auto event=result.events.size()==1?result.events.first().toObject():QJsonObject{};
            const auto diag=result.diagnostics.join(" ");
            const bool ok=saved && !result.complete() && !result.frames.empty() &&
                result.frames.back().seconds<result.attemptedTime &&
                event["sourceType"]=="vectorForces" && event["sourceId"].toInt(-1)==6 &&
                event["name"]==load["name"] && std::abs(event["time"].toDouble(-1.)-result.attemptedTime)<1.e-10 &&
                diag.contains(polar?"攻角":"函数");
            const auto label=QString("气动力%1越界定位原载荷（%2同号控制输入）")
                .arg(polar?"攻角":"倍率").arg(sameId?"有":"无");
            test(label,ok,ok?QString():diag.right(260));
        }
    } catch(const std::exception& ex) {
        test("气动力中止定位回归",false,QString::fromUtf8(ex.what()));
    }
}
