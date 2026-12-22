#pragma once
#include "MxMateJointRules.h"

namespace MxMateJoints {
inline Doc fixture(int moving=3,int base=1) {
    Doc d;
    d.bodyPartBindings.insert(1,QVector<int>{moving});
    d.bodyPartBindings.insert(0,QVector<int>{base});
    d.root["motionData"]=QJsonObject{{"bodies",QJsonArray{
        QJsonObject{{"id",0},{"name","机架"},{"isFixed",true}},
        QJsonObject{{"id",1},{"name","销轴"}}}}};
    return d;
}
inline bool checkRules(QString& error) {
    Doc d=fixture();
    Relation a;
    a.name="反向轴";a.moving=3;a.reference=1;a.flip=true;
    a.target=V(35,50,22);a.axis=V(-3,-4,0);a.direction=-a.axis;
    a.point=a.target+a.axis.normalized()*(-6.f);
    auto ok=[&](const QVector<Relation>& group,const QString& type){
        const auto out=recommendations(d,group);
        return out.size()==1 && out.first().type==type;
    };
    if(!ok({a},"Cylindrical")){error="仅同轴应保留滑移";return false;}
    auto slider=a;slider.lockRotation=true;
    if(!ok({slider},"Translational")){error="反向同轴锁转应转为移动副";return false;}
    auto blocked=slider;blocked.axial=true;blocked.offset=-6.;
    if(!ok({blocked},"")){error="轴向偏置和锁转不能产生运动副";return false;}
    Relation end=a;
    end.kind=Distance;end.offset=-6.;
    end.direction=-end.axis;end.flip=false;
    end.point+=V(0,0,40);
    if(!ok({a,end},"Revolute")) {error="同轴和端面偏置应只保留转动";return false;}
    if(!ok({slider,end},"")){error="锁转和端面定位不能产生运动副";return false;}
    std::swap(end.moving,end.reference);std::swap(end.point,end.target);
    std::swap(end.direction,end.axis);
    if(!ok({end,a},"Revolute")) {error="互换端面配合两端造成误判";return false;}
    if(!ok({end,slider},"")){error="反向端面与锁转组合误建运动副";return false;}
    end.axis=V(0,0,1);end.direction=-end.axis;end.offset=-40.;
    if(!ok({a,end},"") || !ok({a,a},"") || !ok({end},"")){error="重复轴或侧面被误判为端面定位";return false;}
    a.axial=true;a.offset=6;
    if(!ok({a},"")){error="错误偏置方向未拦截";return false;}
    a.offset=-6;
    const auto list=recommendations(d,{a});
    if(list.size()!=1 || list[0].type!="Revolute" || list[0].base!=0 || list[0].action!=1 ||
       list[0].origin!=a.point || (list[0].axis-a.axis.normalized()).length()>1.e-6) {
        error="反向轴偏置或原点重复叠加";return false;
    }
    Relation pt=a;pt.point=pt.target;pt.kind=Point;
    if(!ok({pt},"Spherical") || !ok({a,pt},"")) {error="点重合或混合定位副型错误";return false;}
    QString reason;
    const auto before=d.root;
    if(appendSelected(d,list,{},reason) || appendSelected(d,list,{0,0},reason) || d.root!=before) {
        error="空选择或重复选择产生了部分写入";return false;
    }
    if(!appendSelected(d,list,{0},reason) || d.collection("joints").size()!=1 || !ok({a},"")) {
        error="首次创建或重复建副校验失败 "+reason;return false;
    }
    d.root=before;
    d.bodyPartBindings[0].append(a.moving);
    if(!ok({a},"")){error="多重绑定未拦截";return false;}
    d.bodyPartBindings.remove(1);
    if(!ok({a},"")){error="同一刚体重复建副";return false;}
    d.bodyPartBindings.clear();
    if(!ok({a},"")){error="无绑定不能直接建副";return false;}
    error.clear();return true;
}
}
