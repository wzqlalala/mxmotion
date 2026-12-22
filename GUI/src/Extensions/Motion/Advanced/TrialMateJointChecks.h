#pragma once
#include "MxMateJointChecks.h"
#include "MxMateJointAdapter.h"

namespace MxMotionExt::Trial {
inline bool checkMateJointProposals(QString& error) {
    using namespace MxMateJoints;
    if(!checkRules(error))return false;
    Doc d=fixture(2,1);
    const QJsonArray z{0,0,1},zero{0,0,0};
    QJsonObject m{{"id",1},{"moving",2},{"reference",1},{"movingAxis",z},{"referenceAxis",z},
        {"movingPoint",zero},{"referencePoint",zero},{"type",0},{"axial",true},{"value",6.}};
    auto suppressed=m;suppressed["id"]=2;suppressed["suppressed"]=true;
    d.root["assemblyOffsets"]=QJsonArray{m,suppressed};
    MxGeo::MxAssemblyDocument a;
    a.instances[1].worldTransform.translate(100,0,0);
    a.instances[2].worldTransform.translate(100,0,6);
    auto locked=m;locked["lockRotation"]=true;locked["axial"]=false;
    locked["movingX"]=QJsonArray{1,0,0};locked["referenceX"]=QJsonArray{1,0,0};
    auto sliding=d;sliding.root["assemblyOffsets"]=QJsonArray{locked};
    const auto slide=fromAssembly(a,sliding);
    if(slide.size()!=1 || slide.first().type!="Translational" || !appendSelected(sliding,slide,{0},error) ||
       sliding.collection("joints").first().toObject()["jointType"]!="Translational"){
        error="同轴锁转未写入移动副。"+error;return false;
    }
    sliding=d;locked["referenceX"]=QJsonArray{0,1,0};sliding.root["assemblyOffsets"]=QJsonArray{locked};
    if(fromAssembly(a,sliding).value(0).allowed()){error="周向位置错误时不应创建移动副。";return false;}
    const auto c=fromAssembly(a,d);
    if(c.size()!=1 || c.first().type!="Revolute" || c.first().origin!=V(100,0,6) ||
       !appendSelected(d,c,{0},error) || fromAssembly(a,d).first().allowed()){
        error="轴向偏置 6 mm、停用过滤或重复校验失败。"+error;return false;
    }
    return true;
}
}
