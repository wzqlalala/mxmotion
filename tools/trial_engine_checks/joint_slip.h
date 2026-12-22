#pragma once
#include "check_models.h"
#include "NativeJointSlip.h"

// 对相同位置驱动分别开关摩擦。利用两次驱动反力之差独立验证实际施加的摩擦力和读出方向。
static Doc slipFor(bool rot,bool friction,double speed) {
    Doc d=read("joint-friction");
    auto data=d.root["motionData"].toObject();
    data["sensors"]=QJsonArray();d.root["motionData"]=data;
    auto j=d.entity("joints",0); auto f=j["friction"].toObject();
    j["jointType"]=rot?"Revolute":"Translational"; f["enabled"]=friction; f["transitionSpeed"]=speed;
    j["friction"]=f;put(d,"joints",j);
    auto body=d.entity("bodies",1);body.remove("initialVelocity");body.remove("initialAngularVelocity");put(d,"bodies",body);
    auto scen=d.entity("scenarios",0);scen["integratorType"]="EULER_IMPLICIT";
    scen["stepSize"]=.00025;scen["endTime"]=.1;put(d,"scenarios",scen);
    QJsonObject drive{{"id",0},{"name","换向"},{"enabled",true},{"targetJointId",0},
        {"targetType","Joint"},{"motionType",rot?"Rotation":"Translation"},{"controlMode","Position"},
        {"expression",rot?"step(t,0.01[s],0[deg],0.05[s],1[deg])-step(t,0.05[s],0[deg],0.09[s],1[deg])":
                          "step(t,0.01[s],0[mm],0.05[s],0.1[mm])-step(t,0.05[s],0[mm],0.09[s],0.1[mm])"}};
    put(d,"drives",drive);return d;
}
static void checkJointReversal() {
    for (bool rot:{false,true}) {
        const auto free=solve(slipFor(rot,false,1.));
        const QString kind=rot?"旋转副":"移动副";
        const QString effort=rot?"ActuationTorque":"ActuationForce";
        const QString units=rot?"N·mm":"N";
        const auto& base=channel(free,"drives",0,effort);
        for (double speed:{.35,1.,2.}) {
            auto specimen=slipFor(rot,true,speed);
            auto r=solve(specimen);
            auto& applied=channel(r,"drives",0,effort);
            const auto& readout=channel(r,"joints",0,rot?"FrictionTorqueZ":"FrictionForceZ");
            const auto& radial=channel(r,"joints",0,"RadialLoad");
            const auto& rate=channel(r,"joints",0,"Rate");
            bool ok=free.complete() && r.complete() && r.frames.size()==401 &&
                    base.size()==3*rate.size() && applied.size()==base.size();
            double loadError=0.,signalError=0.,power=0.,radialError=0.;
            bool forward=false,reverse=false;
            if (ok) for (int i=0;i<401;++i) {
                const double u=rate[i]*(rot?std::acos(-1.)/180.:1.);
                const double arm=rot?5.:1.;
                const double x=arm*u/speed;
                const double f=.2*std::tanh(10.*x)+.1*x*std::exp((1.-x*x)/2.);
                const double expected=-20.*arm*f-(rot?2.:.01)*u;
                radialError=std::max(radialError,std::abs(radial[i]-20.));
                signalError=std::max(signalError,std::abs(readout[i]-expected));
                loadError=std::max(loadError,std::abs(applied[3*i+2]-base[3*i+2]-expected));
                power=std::max(power,readout[i]*u);
                forward|=u>.02 && readout[i]<-1.;
                reverse|=u<-.02 && readout[i]>1.;
            }
            test(kind+QString(" 双向驱动 %1 mm/s，反力差、读出及耗散").arg(speed),
                 ok && forward && reverse && radialError<1.e-6 && signalError<1.e-6 && loadError<2.e-5 && power<1.e-12,
                 QString("驱动差误差 %1 %2  读数误差 %3 %2  径向误差 %4 N  最大正功率 %5 mW")
                 .arg(loadError).arg(units).arg(signalError).arg(radialError).arg(power));
        }
        auto d=slipFor(rot,true,0.);
        test(kind+" 拒绝零过渡速度",!validateNativeMotionDocument(d,err));
        double diff=0.;
        for (double speed:{.2,1.,10.}) for(double x:{-6.,-1.5,-1.,-.03,0.,.07,1.,1.5,4.}) {
            JointSlip::Law law{.3,.2,speed,rot?5.:1.,rot?2000.:10.};
            const double u=speed*x/law.arm,eps=speed*1.e-6/law.arm;
            const double fd=(law.evaluate(u-eps,2.e4).effort-law.evaluate(u+eps,2.e4).effort)/(2.*eps);
            diff=std::max(diff,std::abs(law.evaluate(u,2.e4).resistance-fd)/(2.e4*law.arm*law.arm/speed));
        }
        test(kind+" 过零及峰值处速度导数",diff<1.e-8,QString("归一误差 %1").arg(diff));
    }
}

// 零径向载荷时，是否设置干摩擦系数不应改变黏性衰减。
// m=2 kg、c=0.02 N·s/mm，J=12000 kg·mm²、C=120 N·mm·s/rad。两个速度的时间常数均为 0.1 s。
static void checkFreeJointDecay() {
    const double pi=std::acos(-1.);
    for (const QString method:{"EULER_IMPLICIT_LINEARIZED","EULER_IMPLICIT_PROJECTED","EULER_IMPLICIT"})
    for (const QString type:{"Translational","Revolute","Cylindrical"})
    for (bool dry:{true,false}) for (double sign:{1.,-1.}) {
        const bool trans=type!="Revolute",rot=type!="Translational";
        auto d=read("joint-friction");
        auto md=d.root["motionData"].toObject();
        md.remove("drives");md.remove("sensors");d.root["motionData"]=md;
        auto j=d.entity("joints",0);auto f=j["friction"].toObject();
        f["staticCoefficient"]=dry?.3:0.;f["kineticCoefficient"]=dry?.2:0.;
        f["translationDamping"]=.02;f["rotationDamping"]=120.;
        j["jointType"]=type;j["friction"]=f;put(d,"joints",j);
        auto body=d.entity("bodies",1);
        const auto vector=[](double z) {return QJsonObject{{"x",0.},{"y",0.},{"z",z}};};
        body["initialVelocity"]=vector(trans?sign*200.:0.);
        body["initialAngularVelocity"]=vector(rot?-sign*180.:0.);
        put(d,"bodies",body);
        auto s=d.entity("scenarios",0);s["integratorType"]=method;s["endTime"]=.1;
        s["gravity"]=vector(0.);
        bool ok=true;
        double previous=1.,error=0.,readError=0.,u=0.,omega=0.;
        for (double dt:{.001,.0005,.00025}) {
            s["stepSize"]=dt;put(d,"scenarios",s);
            auto r=solve(d);
            ok &= r.complete() && int(r.frames.size())==int(std::lround(.1/dt))+1;
            const auto& v=channel(r,"bodies",1,"Velocity");
            const auto& w=channel(r,"bodies",1,"AngularVelocity");
            const auto& force=trans ? channel(r,"joints",0,"FrictionForceZ") : v;
            const auto& torque=rot ? channel(r,"joints",0,"FrictionTorqueZ") : w;
            error=0.;
            for (size_t i=0;i<r.frames.size();++i) {
                const double t=r.frames[i].seconds;
                u=v.at(3*i+2);omega=w.at(3*i+2)*pi/180.;
                if (trans) {
                    readError=std::max(readError,std::abs(force.at(i)+.02*u));
                    error=std::max(error,std::abs(u/200.-sign*std::exp(-10.*t)));
                    ok &= u*force.at(i)<=1.e-10;
                }
                if (rot) {
                    readError=std::max(readError,std::abs(torque.at(i)+120.*omega));
                    error=std::max(error,std::abs(omega/pi+sign*std::exp(-10.*t)));
                    ok &= omega*torque.at(i)<=1.e-10;
                }
            }
            ok &= error < previous*.53;
            previous=error;
        }
        test(method+" "+type+(dry?" 干摩擦开启":" 纯黏性")+(sign>0?" 正向":" 反向"),
             ok && readError<1.e-6 && error<.0005,QString("v %1 mm/s，ω %2 rad/s，归一误差 %3，读出差 %4")
             .arg(u).arg(omega).arg(error).arg(readError));
    }
}
