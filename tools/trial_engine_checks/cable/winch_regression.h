#pragma once
#include "../check_models.h"
#include "NativeWinchCurve.h"

inline void checkWinch()
{
    const QJsonArray law{QJsonArray{0.,0.},QJsonArray{.1,-2.},QJsonArray{.2,6.},QJsonArray{.3,0.}};
    NativeWinchCurve f;
    test("卷筒收放表载入",f.read(law).isEmpty() && f.minimumPayout()==-2.);
    test("收放首尾保持与反向零速",f.at(-.1).payoutMm==0. && f.at(.32).speedMmS==0. &&
        f.at(.3).payoutMm==0. && f.at(.1).speedMmS==0. && f.at(.2).speedMmS==0.);
    const auto mid=f.at(.05);
    test("收绳三次段的值和导数",nearValue(mid.payoutMm,-1.) && nearValue(mid.speedMmS,-30.));
    test("重读较早时刻不沿用后一步的速度",f.at(.18).speedMmS>0. && nearValue(f.at(.05).speedMmS,-30.));
    for (const QJsonArray& incorrect:{
        QJsonArray{QJsonArray{0.,0.}},QJsonArray{QJsonArray{0.,0.},QJsonArray{0.,3.}},
        QJsonArray{QJsonArray{.1,0.},QJsonArray{.2,3.}}, QJsonArray{QJsonArray{0.,1.},QJsonArray{.1,0.}},
        QJsonArray{QJsonArray{0.,0.},QJsonArray{1.,"1 mm"}}}) {
        test("拒绝错误收放表并保留已有数据",!f.read(incorrect).isEmpty() && nearValue(f.at(.05).speedMmS,-30.));
    }
    const auto curve=f.read(QJsonArray{QJsonArray{0.,0.},QJsonArray{1.,2.},QJsonArray{4.,5.},QJsonArray{5.,5.}});
    bool bounded=curve.isEmpty();
    for (int i=0;i<=500;++i) {
        const auto q=f.at(.01*i);
        bounded=bounded && q.payoutMm>=0. && q.payoutMm<=5. && q.speedMmS>=0.;
    }
    test("非均匀时间段保形与平台保持",bounded && nearValue(f.at(1.).speedMmS,24./17.) &&
         nearValue(f.at(4.6).payoutMm,5.) && nearValue(f.at(4.6).speedMmS,0.),
         QString("1 s 时 %1 mm/s").arg(f.at(1.).speedMmS));
    const QJsonArray plateau{QJsonArray{0.,0.},QJsonArray{1.,-2.},QJsonArray{2.,-2.}};
    const bool shape=f.read(plateau).isEmpty() && f.minimumPayout()==-2. && f.at(1.5).speedMmS==0.;
    const bool spline=f.read(plateau,true).isEmpty() &&
        nearValue(f.minimumPayout(),-2.-2./9.) && nearValue(f.at(4./3.).speedMmS,0.) &&
        nearValue(f.at(1.).speedMmS,-1.5) && f.maximumPayout()==0.;
    test("三次样条检测采样点间的极小值，保形平台无过冲",shape && spline);
    const auto cubic=[](double t){return t*t*(3.-2.*t);};
    QJsonArray uneven;
    for (const double t:{0.,.08,.12,.43,.66,.94,1.}) uneven.append(QJsonArray{t,cubic(t)});
    bool smooth=f.read(uneven,true).isEmpty();
    for (int i=0;i<=1000;++i) {
        const double t=i*.001;
        smooth=smooth && std::abs(f.at(t).payoutMm-cubic(t))<1.e-13 &&
                  std::abs(f.at(t).speedMmS-6.*t*(1.-t))<1.e-12;
    }
    test("两端零速样条精确重现非均匀输入的三次多项式",smooth);
    const auto point=[](double x,double y,double z=0.){return QJsonObject{{"x",x},{"y",y},{"z",z}};};
    const auto o=point(0.,0.), axis=point(0.,0.,1.);
    const auto model=[&](bool held,double dt,QJsonArray table) {
        Doc d;
        const auto a=held?point(-100.,-30.):point(-100.,0.);
        const auto b=held?point(-100.,30.):point(100.,0.);
        for (int id:{1,2})
            put(d,"bodies",{{"id",id},{"name",QString("卷筒试件%1").arg(id)},
                {"isFixed",id==1},{"mass",1.},{"inertia",QJsonArray{100.,100.,100.,0.,0.,0.}},
                {"centerOfMass",id==1?o:b}});
        if (held) put(d,"joints",{{"id",1},{"name","固定尾端"},{"jointType","Fixed"},
            {"actionBodyId",2},{"baseBodyId",1},{"origin",b},{"axis",axis}});
        const QJsonObject guide{{"bodyId",1},{"axis",axis},{"center",o},{"radius",held?30.:0.},
                               {"wrapSide",1},{"frictionCoeff",held?.1:0.}};
        put(d,"pulleyCables",{{"id",1},{"name","卷筒收放"},{"bodyIId",1},{"bodyJId",2},
            {"localI",a},{"localJ",b},{"pulleys",QJsonArray{guide}},{"stiffness",held?10.:2.},
            {"damping",held?.1:0.},{"preloadMode","PreloadForce"},{"preloadForce",held?40.:0.},
            {"tensionMode","CapstanFriction"},{"winchPayout",table}});
        put(d,"scenarios",{{"id",1},{"name","收放与传力"},{"analysisType","Dynamic"},
            {"gravity",o},{"stepSize",dt},{"endTime",held?.31:.02}});
        return d;
    };
    auto bad=model(true,.001,QJsonArray{QJsonArray{0.,0.},QJsonArray{0.,1.}});
    QString reason;
    test("文档拒绝重复的收放时刻",!validateNativeMotionDocument(bad,reason) && reason.contains("时间"),reason);
    try {
        auto in=prepare(model(true,.001,QJsonArray{QJsonArray{0.,0.},QJsonArray{.1,-350.}}));
        R r; QString error;
        const auto state=solveNativeMotion(in,r,error);
        test("开始时拒绝全部收尽的行程",state!=SolveStatus::Completed && error.contains("自由长度"),error);
    } catch (const std::exception& e) {
        const QString message=QString::fromUtf8(e.what());
        test("开始时拒绝全部收尽的行程",message.contains("自由长度"),message);
    }
    {
        Doc d=model(true,.001,plateau);
        auto line=d.entity("pulleyCables",1);
        line["preloadMode"]="FreeLength";
        line["freeLength"]=2.1;
        line["winchInterpolation"]="CubicSpline";
        put(d,"pulleyCables",line);
        bool rejected=false;
        QString why;
        try {
            auto in=prepare(d);R probe;
            rejected=solveNativeMotion(in,probe,why)!=SolveStatus::Completed && why.contains("自由长度");
        } catch (const std::exception& e) {
            why=QString::fromUtf8(e.what());
            rejected=why.contains("自由长度");
        }
        test("样条在段内收尽也应拒绝",rejected,why);
        line["winchPayoutEnabled"]=false;
        line["preloadMode"]="PreloadForce";
        line.remove("freeLength");
        put(d,"pulleyCables",line);
        const auto held=solve(d);
        test("停用收放表恢复原有定长解",held.complete() &&
            nearValue(last(held,"pulleyCables",1,"MaxTension"),40.) &&
            std::none_of(held.channels.begin(),held.channels.end(),[](const auto& c){return c.variable=="WinchPower";}));
    }
    const auto r=solve(model(true,.001,law));
    const auto value=[&](QString key,int index){return channel(r,"pulleyCables",1,key).at(index);};
    const double pi=std::acos(-1.);
    const double ratio=std::exp(.1*pi*std::tanh(-15./2.));
    const double ti=106./(1.+ratio), tj=ti*ratio;
    test("收放时几何长度与无应力长度分列",r.complete() && nearValue(value("CablePayout",50),-1.) &&
        nearValue(value("CablePayoutRate",50),-30.) && nearValue(value("CableExtensionRate",50),30.) &&
        nearValue(value("CableLengthRate",50),0.) && nearValue(value("CableFreeLength",50),195.+30.*pi) &&
        nearValue(value("Extension",50),5.) && nearValue(value("CableElasticEnergy",50),.125));
    test("收绳摩擦两跨及功率方向",nearValue(value("PulleySlip_1",50),-15.) &&
        nearValue(value("SpanTension_1",50),ti) && nearValue(value("SpanTension_2",50),tj) &&
        nearValue(value("WinchPower",50),ti*.03) && nearValue(value("CableDampingLoss",50),.09),
        QString("张力 %1 / %2 N，功率 %3 W").arg(value("SpanTension_1",50)).arg(value("SpanTension_2",50))
            .arg(value("WinchPower",50)));
    test("放绳、松弛及重新张紧",value("WinchPower",110)<0. && nearValue(value("MaxTension",200),0.) &&
        nearValue(value("WinchPower",220),0.) && nearValue(value("MaxTension",310),40.));
    double residual=0.;
    for (int i=0;i<static_cast<int>(r.frames.size());++i) {
        const double rate=std::max(0.,value("Extension",i))*10.*value("CableExtensionRate",i)*.001;
        residual=std::max(residual,std::abs(value("WinchPower",i)-value("CableDampingLoss",i)
                            -value("PulleyLoss_1",i)-rate));
    }
    test("固定两端收放全时段功率平衡",residual<1.e-7,QString("最大余差 %1 W").arg(residual,0,'g',10));
    // 自由尾端质量 1 kg，直索拉伸刚度 2 N/mm。收绳行程为三次多项式，保持张紧到 20 ms。
    // 求解 z'' + w²z = w²p(t)，初位移和初速度为零。可检出只在输出采样时更新的假收放。
    const double w=std::sqrt(2000.), end=.02, amp=.04;
    const double a=6.*amp/(end*end*w*w);
    const double expected=-amp-a*(1.+std::cos(w*end))+2.*a*std::sin(w*end)/(end*w);
    double previousError=1.;
    for (const double step:{.001,.0005,.00025}) {
        const auto m=solve(model(false,step,QJsonArray{QJsonArray{0.,0.},QJsonArray{end,-amp}}));
        const double z=last(m,"pulleyCables",1,"TotalLength")-200.;
        const double e=std::abs(z-expected);
        test("卷筒带动自由质量的步长收敛",m.complete() && z<0. && e<.001 && e<previousError*.75,
             QString("步长 %1 s，实算 %2，解析 %3，误差 %4 mm").arg(step).arg(z,0,'g',10).arg(expected,0,'g',10).arg(e));
        previousError=e;
    }
}
