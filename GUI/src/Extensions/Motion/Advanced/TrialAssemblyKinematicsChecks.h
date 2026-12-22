#pragma once
#include "TrialMates.h"
#include <cmath>

namespace MxMotionExt::Trial {
// 独立几何判据。不得以另一轮配合求解的结果充当期望值。
inline bool checkAssemblyKinematics(QString& log) {
    using namespace MxGeo;
    const auto fail=[&](const QString& what,const QString& issue) {
        log+=QStringLiteral("装配复核失败，")+what+" "+issue; return false;
    };
    MotionOcc::NativeMotionDocument model;
    QJsonArray rows;
    QString issue;
    Poses solved;
    auto add=[&](int a,int b,const QVector3D& p,const QVector3D& q,bool stop=true,int type=Coaxial) {
        int id=rows.size()+1;
        rows.append(QJsonObject{{"id",id},{"name",QStringLiteral("定位 %1").arg(id)},{"moving",a},
            {"reference",b},{"type",type},{"stepCoordinates",true},{"axial",stop},
            {"movingPoint",pointArray(p)},{"referencePoint",pointArray(q)},
            {"pointMatch",type==Coincident}});
        model.root["assemblyOffsets"]=rows;
    };
    auto has=[&](int id,int dof) {
        issue=assemblyFreedom(model,4,id);
        return issue.startsWith(QStringLiteral("剩余自由度 %1（").arg(dof));
    };
    auto drive=[&](int id,const QMatrix4x4& t,bool drag) {
        auto copy=model;
        copy.root["assemblyPositions"]=QJsonArray{QJsonObject{{"instance",id},{"transform",matrixArray(t)}}};
        return solveDrivenMates(copy,4,Poses{{id,t}},drag,solved,issue);
    };
    add(1,0,{},{},false,Fixed);
    if(!has(1,0) || !has(2,6))return fail("初始姿态",issue);
    add(2,1,{},{},false);
    if(!has(2,2))return fail("轴线重合",issue);
    QMatrix4x4 slide; slide.translate(2,4,7);
    if(!drive(2,slide,true) || (solved.value(2).map(QVector3D())-QVector3D(0,0,7)).length()>=1.e-4)
        return fail("拖动沿轴分量",issue);
    const auto before=solved;
    if(drive(2,slide,false) || before!=solved)return fail("精确目标拒绝与回滚",issue);
    rows.removeLast();
    add(2,1,{},{});
    if(!has(2,1))return fail("轴向定位",issue);
    const QVector3D a(0,0,0),b(0,200,0),c(400,200,0),d(400,0,0);
    add(3,2,b,b); add(4,1,d,d); add(3,4,c,c);
    if(!has(2,1) || !has(3,1) || !has(4,1))return fail("闭环活动度",issue);
    double peak=0.;
    for (const int angle:{-30,20,-45,10}) {
        QMatrix4x4 spin; spin.rotate(float(angle),0,0,1);
        if(!drive(2,spin,true))return fail("四杆合铰",issue);
        const auto theta=(90.+angle)*std::acos(-1.)/180.;
        const QVector3D target(float(200*std::cos(theta)),float(200*std::sin(theta)),0);
        const auto two=solved.value(2),three=solved.value(3),four=solved.value(4);
        for (auto error:{two.map(a),two.map(b)-target,three.map(b)-target,three.map(c)-(target+d),
                         four.map(c)-(target+d),four.map(d)-d,four.map(c)-three.map(c)})
            peak=std::max(peak,double(error.length()));
        if(peak>=1.e-4)return fail("四杆孔心偏差 mm",QString::number(peak,'g',7));
    }
    add(3,4,c+QVector3D(0,0,5),c);
    auto prior=solved;
    if(solveMates(model,4,solved,issue) || !issue.contains("冲突") || prior!=solved)
        return fail("矛盾闭环",issue);
    rows=QJsonArray{rows.at(0)};
    const QVector3D p(30,10,-15),q(70,50,5);
    add(2,1,p,p,false,Coincident);
    if(!has(2,3))return fail("球心定位",issue);
    add(2,1,q,q,false,Coincident);
    if(!has(2,1))return fail("斜置拉杆",issue);
    QMatrix4x4 roll;roll.translate(p); roll.rotate(31,(q-p).normalized());roll.translate(-p);
    if(!drive(2,roll,true) || (solved.value(2).map(p)-p).length()>=1.e-4 ||
       (solved.value(2).map(q)-q).length()>=1.e-4)return fail("绕空间拉杆轴扭转",issue);
    rows=QJsonArray{rows.at(0)};
    add(2,3,p,p,false,Coincident);add(3,4,p,p,false,Coincident);add(4,2,p,p,false,Coincident);
    if(!solveMates(model,4,solved,issue))return fail("可行循环引用",issue);
    log+=QStringLiteral("销轴自由度、限向拖动、空间双球心与可行及矛盾闭环通过，四杆四个姿态最大孔心误差 %1 mm。").arg(peak,0,'g',5);
    return true;
}
}
