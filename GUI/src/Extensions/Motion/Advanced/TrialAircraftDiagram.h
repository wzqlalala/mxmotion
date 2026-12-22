#pragma once
#pragma execution_character_set("utf-8")
#include "TrialAircraft.h"
#include "VehicleSchematic.h"
#include <AircraftSystems.h>

namespace MxMotionExt::Trial::Air {
inline MxVehicleView::Road deckProfile(const Parameters& p,int lane) {
    using MxVehicleView::number;
    MxVehicleView::Road view;
    const int kind=int(p.roadType);
    const double x0=kind?p.roadStart_m-.25*p.roadPeriod_m:0.;
    const double dx=kind?(kind==1?1.5:2.25)*p.roadPeriod_m:8.;
    view.title=kind==0?"平道":kind==1?"单个凸包或凹坑":"连续波浪";
    if(kind)view.title+=lane==1?"　仅左侧":lane==2?"　仅右侧":"　全宽";
    view.length=kind?QString("起点 %1 m　波长 %2 m").arg(number(p.roadStart_m),number(p.roadPeriod_m)):"前进方向";
    view.height=QString("峰高 %1 mm").arg(number(kind?p.roadHeight_m*1000:0));
    view.description=kind?"起伏车道中心线":"平直道面";
    // 左右断面及中部过渡带均调用与轮胎接触一致的道面函数。
    for(int i=0;i<=144;++i)view.station<<(x0+dx*i/144.)*1000.;
    for(int j=-8;j<=8;++j) {
        const double y=j*.20;
        view.lateral<<y*1000.;
        for(double x:view.station)
            view.z<<motion::aircraft::systems::roadAt(p,lane,x*.001,y).height_m*1000.;
    }
    if(kind && lane)view.profile=lane==1?12:4;
    return view;
}
inline MxVehicleView::Tire tireView(const Parameters& p,double radius,bool detailed) {
    MxVehicleView::Tire view;
    view.radius=radius*1000;
    view.stiffness=p.tireK_N_m/1000;
    view.detail="径向刚度 "+MxVehicleView::number(view.stiffness)+" N/mm";
    view.detailed=detailed;
    return view;
}
}  // namespace MxMotionExt::Trial::Air
