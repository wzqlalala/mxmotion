#pragma once
#include "Physics/TireDynamics.h"

#include <cmath>

namespace MxVehiclePlugin {

// 从整机插件入口装配，保留用户选取的参考轴。定站试验另检验其固定切平面。
template<class Check>
inline void runTireDirectionChecks(Check&& test) {
    using Frame=MxPluginSdk::BodyLoadFrame;
    using Result=MxPluginSdk::BodyLoadResult;
    const double pi=std::acos(-1.),a=5.*pi/180.;
    auto close=[](double x,double y,double tol=1.e-6){return std::abs(x-y)<=tol;};
    VehicleEntity tire,road;
    tire.id=1;tire.kind=VehicleEntityKind::TireModel;tire.subType="Combined";
    tire.primaryBodyId=1;tire.hardpointOrigin={0,0,315};tire.axisDir={0,1,0};
    tire.params=defaultTireParameters(true);
    tire.params["attachToBody"]=true;tire.params["roadId"]=2;tire.params["verticalStiffnessNmm"]=100.;
    road.id=2;road.kind=VehicleEntityKind::RoadProfile;road.subType="Plane";
    road.axisDir={0,0,1};road.params=defaultRoadParameters();
    Frame rest;
    rest.initialCenterMm=rest.centerMm={0,0,315};
    QString error;
    auto eval=[&](const Frame& frame,Result& out) {
        VehicleModelStore store;
        store.upsertEntity(1,road);store.upsertEntity(1,tire);
        QVector<MxPluginSdk::BodyLoadDefinition> loads;
        return TireLoadProvider().prepare(store.exportModelJson(1),true,loads,error) &&
            loads.size()==1 && loads[0].law && loads[0].law->evaluate(frame,out,error) &&
            out.outputs.size()==tireFields().size();
    };
    auto check=[&](const QString& title,bool ok) {
        test(title,ok,error);
        error.clear();
    };
    Result r;
    {
        const auto saved=tire.params;
        for(const auto* key:{"verticalCurve","sideCurve","tractionCurve","twistCurve"}) {
            tire.params[key]=QString("[]");
            check(QString("T05 拒绝错误类型的轮胎曲线 %1").arg(key),!eval(rest,r) && error.contains(key));
            tire.params[key]=QJsonArray{};
        }
        check("T05 保留历史工程空曲线的参数公式",eval(rest,r) && close(r.forceN[2],1000.));
        tire.params=saved;
        check("T05 保留历史工程缺省曲线的参数公式",eval(rest,r) && close(r.forceN[2],1000.));
    }
    {
        auto plane=road;
        plane.params["longitudinalAxis"]=QJsonArray{0.,1.,0.};
        auto wheel=tire;
        wheel.params["verticalCurve"]=QJsonArray{QJsonArray{0.,0.},QJsonArray{5.,500.},QJsonArray{15.,2500.}};
        wheel.params["longitudinalStiffN"]=30000.;
        VehicleModelStore original,restored;
        original.upsertEntity(1,plane);original.upsertEntity(1,wheel);
        const auto data=original.exportModelJson(1);
        restored.importModelJson(1,data);
        TireTest trial;trial.sweep="SlipRatio";trial.from=-.02;trial.to=.02;
        trial.samples=3;trial.normalLoadN=1700.;trial.output="Fx";
        TireTestResult rows;
        const auto* mounted=restored.findEntity(1,1);
        const bool valid=mounted && restored.exportModelJson(1)==data &&
            runTireTest(*mounted,restored.entities(1),trial,rows,error) && rows.samples.size()==3;
        check("T05 平面里程沿 Y，按轮荷反求压缩量并保留全局力方向",
            valid && close(rows.samples.last()[6],11.) && close(rows.samples.last()[16],0.) &&
            close(rows.samples.last()[17],600.) && close(rows.samples.last()[18],1700.));
    }
    Frame yaw=rest;
    yaw.relativeRotation={std::cos(a/2),0,0,std::sin(a/2)};
    for (int sign:{1,-1}) {
        tire.params["steeringAxis"]=QJsonArray{0,0,sign};
        check(QString("T05 转向参考轴 %1Z 的回复矩").arg(sign),eval(yaw,r) &&
              close(r.outputs[12],sign*5.) && close(r.momentNmm[2],-120000.*a));
    }
    tire.params["twistCurve"]=QJsonArray{QJsonArray{-10,3000},QJsonArray{0,0},QJsonArray{10,-7000}};
    check("T05 扭角曲线按有符号扭角查接地矩",eval(yaw,r) && close(r.momentNmm[2],1500.));
    tire.params.remove("twistCurve");
    tire.params["torsionNmmRad"]=1.e7;
    check("T05 静态扭矩按摩擦余量截限",eval(yaw,r) && close(r.momentNmm[2],-42500.));
    tire.params["torsionNmmRad"]=120000.;

    road.subType="Incline";road.axisDir={1,0,0};road.params["longitudinalAxis"]=QJsonArray{0,0,-1};
    tire.params["steeringAxis"]=QJsonArray{-1,0,0};
    Frame wall=rest;
    wall.centerMm={315,0,0};wall.relativeRotation={std::cos(a/2),std::sin(a/2),0,0};
    check("T05 旋转道面坐标系后的力与回正矩",eval(wall,r) &&
          close(r.forceN[0],1000.) && close(r.momentNmm[0],-120000.*a));
    road.subType="Plane";road.axisDir={0,0,1};road.params=defaultRoadParameters();
    tire.params["steeringAxis"]=QJsonArray{1,0,0};
    Frame turn=rest;
    turn.relativeRotation={std::sqrt(.5),0,0,std::sqrt(.5)};
    check("T05 参考轴与法向正交时无扭转法向分量",eval(turn,r) &&
          close(r.forceN[2],1000.) && close(r.momentNmm[2],0.));
    tire.params["steeringAxis"]=QJsonArray{0,0,1};

    for (int sign:{1,-1}) {
        tire.axisDir={0,float(sign),0};
        for (double v:{1000.,-1000.}) {
            Frame run=rest;
            run.velocityMmS={v,3,0};run.omegaRadS={0,v/315.,0};
            const double fy=-62000.*std::atan2(3.,1000.);
            const double mz=-25.*fy*std::copysign(1.,v)*(1.-1./(1.+(v*v+9.)/10000.));
            check(QString("T05 自转轴 %1Y、速度 %2 mm/s 的拖距方向").arg(sign).arg(v),
                  eval(run,r) && close(r.outputs[9],0.) && close(r.forceN[1],fy) && close(r.momentNmm[2],mz));
        }
    }
    tire.axisDir={0,1,0};
    Frame sideways=rest;
    sideways.velocityMmS={0,.3,0};
    check("T05 纯侧移无纵向拖距",eval(sideways,r) && r.forceN[1]<0 && close(r.momentNmm[2],0.));

    // 比较解析速度与相邻姿态的压缩量中心差分，不复用实现中的曲率公式。
    auto checkRate=[&](const QString& title,const Frame& mid) {
        const double h=1.e-6;
        Frame before=mid,after=mid;
        for (int i=0;i<3;++i) {
            before.centerMm[i]-=h*mid.velocityMmS[i];
            after.centerMm[i]+=h*mid.velocityMmS[i];
        }
        Result lo,hi;
        bool ok=eval(before,lo) && eval(after,hi) && eval(mid,r);
        if (ok) {
            const double rate=(hi.outputs[6]-lo.outputs[6])/(2.*h);
            ok=close(r.outputs[7],rate,1.e-5) && close(r.outputs[2],100.*r.outputs[6]+.42*rate,1.e-5);
        }
        check(title,ok);
    };
    Frame drive=rest;
    drive.velocityMmS={0,0,-50};
    checkRate("T06 平面阻尼单位与符号",drive);
    road.subType="Sine";road.params["amplitudeMm"]=25.;road.params["wavelengthMm"]=400.;
    drive.centerMm={50,0,315};drive.velocityMmS={1000,0,0};
    checkRate("T06 正弦道面法向随里程变化",drive);
    drive.velocityMmS[0]=-1000.;
    checkRate("T06 反向滚动压缩速度",drive);
    TireTest input;
    input.sweep="SlipRatio";input.from=-.1;input.to=.1;input.samples=3;input.stationMm=50.;
    input.normalLoadN=1000.;input.speedKmh=3.6;
    TireTestResult result;
    check("T06 定站扫描保持轮荷",runTireTest(tire,{road},input,result,error) &&
          result.samples.size()==3 && close(result.samples[1][2],1000.) && close(result.samples[1][7],0.));
    road.subType="Bump";
    checkRate("T06 减速带曲率",drive);
    road.subType="Grid";
    road.params["samples"]=QJsonArray{QJsonArray{-100,-100,8},QJsonArray{100,-100,-12},
                                      QJsonArray{-100,100,-8},QJsonArray{100,100,12}};
    drive.centerMm={30,20,315};drive.velocityMmS={400,-200,0};
    checkRate("T06 双线性道面两方向斜率变化",drive);
    road.subType="Profile";
    road.params["samples"]=QJsonArray{QJsonArray{-100,0},QJsonArray{0,0},QJsonArray{100,10}};
    drive.centerMm={0,0,315};drive.velocityMmS={1000,0,0};
    check("T06 纵向折点只取当前段斜率",eval(drive,r) && close(r.outputs[7],100./std::sqrt(1.01)));
}

}
