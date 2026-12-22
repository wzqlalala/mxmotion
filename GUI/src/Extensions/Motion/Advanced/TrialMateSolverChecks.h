#pragma once
#include "TrialMates.h"
#include <QJsonDocument>
#include <cmath>

namespace MxGeo {
// 用解析几何和独立目标值核对求解结果。测试均使用临时文档，不改当前工程。
inline bool verifyAdvancedMateSolver(QString& log) {
    using Vec=QVector3D;
    using Matrix=QMatrix4x4;
    using Row=QJsonObject;
    const Vec x(1,0,0),y(0,1,0),z(0,0,1);
    auto move=[](Vec p){ Matrix m;m.translate(p);return m; };
    auto spin=[](float deg,Vec axis){ Matrix m;m.rotate(deg,axis);return m; };
    auto p=[](Vec v){return pointArray(v);};
    auto fix=[](int id){return Row{{"id",id},{"name","支座"},{"moving",id},{"type",Fixed}};};
    auto mate=[&](int type){
        return Row{{"id",2},{"name","测试定位"},{"moving",2},{"reference",1},{"type",type},
                   {"stepCoordinates",true},{"movingPoint",p({})},{"referencePoint",p({})},
                   {"movingAxis",p(z)},{"referenceAxis",p(z)}};
    };
    auto matchesVector=[](Vec a,Vec b){return (a-b).length()<1.e-4f;};
    Poses out;
    MotionOcc::NativeMotionDocument doc;
    QString issue;
    int cases=0;
    auto solve=[&](const Row& row,QJsonArray more=QJsonArray()){
        QJsonArray all{fix(1),row};
        for(auto item:more)all.append(item);
        doc.root["assemblyOffsets"]=all;
        ++cases;
        return solveMates(doc,4,out,issue);
    };
    auto dof=[&](int n){
        issue=assemblyFreedom(doc,4,2);
        return issue.startsWith(QStringLiteral("剩余自由度 %1（").arg(n));
    };
    auto origin=[&](){return out.value(2).map(Vec());};
    auto axis=[&](Vec v){return out.value(2).mapVector(v).normalized();};
    auto drag=[&](const Matrix& m,bool project=true){
        ++cases;
        return solveDrivenMates(doc,4,Poses{{2,m}},project,out,issue);
    };
    auto fail=[&](const QString& where){
        const auto v=origin();
        log=QStringLiteral("%1 未通过，位移 (%2, %3, %4) mm。%5")
              .arg(where).arg(v.x()).arg(v.y()).arg(v.z()).arg(issue);
        return false;
    };
    auto width=mate(Width);
    width["movingWidth"]=20.;width["referenceWidth"]=30.;
    width["movingPoint"]=p(8*z);
    if(!solve(width) || !matchesVector(origin(),-8*z) || !dof(3) ||
       !drag(move(5*x+4*y+6*z)) || !matchesVector(origin(),5*x+4*y-8*z))return fail("双侧各 5 mm 与面内试拖");
    width["widthMode"]="offset";width["value"]=2.;
    if(!solve(width) || !matchesVector(origin(),-6*z))return fail("两侧间隙 7/3 mm");
    width["widthMode"]="ratio";width["value"]=.25;
    if(!solve(width) || !matchesVector(origin(),-10.5f*z))return fail("两侧间隙 2.5/7.5 mm");
    width["referenceWidth"]=40.;
    if(!solve(width) || !matchesVector(origin(),-13*z))return fail("槽宽改变后比例保持");
    const auto before=out;
    width["referenceWidth"]=19.;
    if(solve(width) || out!=before)return fail("净宽不足回滚");
    width["referenceWidth"]=30.;width["widthMode"]="free";
    if(!solve(width) || !matchesVector(origin(),-3*z) || !dof(4) ||
       !drag(move(-11*z)) || !matchesVector(origin(),-11*z) ||
       !drag(move(-24*z)) || !matchesVector(origin(),-13*z))return fail("自由宽度双限位");
    width["widthTarget"]="axis";width["movingAxis"]=p(x);width["widthMode"]="center";
    if(!solve(width) || !matchesVector(origin(),-8*z) || !dof(4))return fail("轴线居中");
    width["widthTarget"]="point";width["movingAxis"]=p({});
    if(!solve(width) || !matchesVector(origin(),-8*z) || !dof(5))return fail("点居中");
    auto sym=mate(Symmetry);
    sym["referencePoint"]=p(7*x+y);sym["third"]=3;sym["thirdAxis"]=p(x);sym["thirdPoint"]=p(2*x);
    sym["movingAxis"]=sym["referenceAxis"]=p({});
    auto ref=fix(3);ref["fixedPose"]=matrixArray(move(x));
    if(!solve(sym,{ref}) || !matchesVector(origin(),-x+y) || !dof(3))return fail("随第三零件移动的对称面");
    sym["third"]=0;sym["thirdDatum"]=5;
    doc.root["assemblyDatums"]=QJsonArray{Row{{"id",5},{"origin",p(4*x)},{"z",p(x)}}};
    if(!solve(sym) || !matchesVector(origin(),x+y))return fail("基准面对称");
    doc.root.remove("assemblyDatums");
    if(solve(sym))return fail("对称面已删除");
    auto middle=mate(EqualSpacing);
    middle["third"]=3;middle["thirdPoint"]=p({});
    auto other=middle;other["id"]=3;other["moving"]=3;other["reference"]=2;
    other["third"]=4;other["thirdPoint"]=p(30*x+15*z);
    if(!solve(middle,{other,fix(4)}) || !matchesVector(origin(),10*x+5*z) ||
       !matchesVector(out.value(3).map(Vec()),20*x+10*z))return fail("四件等间距");
    auto tangent=mate(Tangent);tangent["movingRadius"]=7.;tangent["movingAxis"]=p({});
    tangent["tangentKind"]="spherePlane";
    if(!solve(tangent) || !matchesVector(origin(),7*z) || !dof(5))return fail("球面相切");
    tangent["tangentKind"]="cylinderPlane";tangent["movingAxis"]=p(x);tangent["flip"]=true;
    if(!solve(tangent) || !matchesVector(origin(),-7*z) || !dof(4))return fail("圆柱与平面反向相切");
    tangent["reverseRoles"]=true;tangent["movingAxis"]=p(z);tangent["referenceAxis"]=p(x);
    tangent["referenceRadius"]=4.;tangent["flip"]=false;
    if(!solve(tangent) || !matchesVector(origin(),-4*z) || !dof(4))return fail("移动平面相切");
    tangent["tangentKind"]="cylinderCylinder";tangent["referenceAxis"]=p(z);
    tangent["reverseRoles"]=false;tangent["movingPoint"]=p(5*x);
    if(!solve(tangent) || !matchesVector(origin(),6*x) || !dof(3))return fail("圆柱外切");
    tangent["internal"]=true;
    if(!solve(tangent) || !matchesVector(origin(),-2*x) || !dof(3))return fail("圆柱内切");
    auto geom=mate(PointOnLine);geom["movingPoint"]=p(2*x+4*y+8*z);geom["movingAxis"]=p({});
    if(!solve(geom) || !matchesVector(origin(),-2*x-4*y) || !dof(4))return fail("点在线上");
    geom["type"]=PointOnPlane;
    if(!solve(geom) || !matchesVector(origin(),-8*z) || !dof(5))return fail("点在面上");
    geom["type"]=LineOnPlane;geom["movingAxis"]=p(z);
    if(!solve(geom) || std::abs(axis(z).z())>=1.e-5 ||
       std::abs(out.value(2).map(2*x+4*y+8*z).z())>=1.e-4 || !dof(4))return fail("线在面上");
    auto coax=mate(Coaxial);coax["lockRotation"]=true;coax["movingX"]=p(x);coax["referenceX"]=p(y);
    if(!solve(coax) || !matchesVector(axis(x),y) || !dof(1) || !drag(move(3*z)*spin(70,z)) ||
       !matchesVector(axis(x),y) || !matchesVector(origin(),3*z))return fail("锁转只留轴移");
    coax["axial"]=true;coax["value"]=6.;
    if(!solve(coax) || !matchesVector(origin(),6*z) || !dof(0))return fail("锁转并轴向定位");
    auto frame=mate(FrameAlign);
    frame["movingX"]=p(x);frame["referenceX"]=p(y);frame["referencePoint"]=p(6*y);frame["flip"]=true;
    if(!solve(frame) || !matchesVector(axis(x),y) || !matchesVector(axis(z),-z) || !matchesVector(origin(),6*y) || !dof(0))
        return fail("坐标系对齐反向");
    auto rigid=mate(RigidGroup);rigid["relativeTransform"]=matrixArray(move(5*x)*spin(90,z));
    if(!solve(rigid) || !matchesVector(axis(x),y) || !matchesVector(origin(),5*x) || !dof(0))return fail("刚性组合");
    doc.root["assemblyOffsets"]=QJsonArray{rigid};
    if(!solveDrivenMates(doc,4,Poses{{1,move(4*z)*spin(90,z)}},false,out,issue) ||
       !matchesVector(origin(),5*y+4*z) || !matchesVector(axis(x),-x))return fail("主动拖动参考件带动组合");
    if(!drag(move(4*z+5*y)*spin(180,z),false) || !matchesVector(out.value(1).map(Vec()),4*z) ||
       !matchesVector(out.value(1).mapVector(x),y))return fail("拖动组合成员带动参考件");
    auto distance=mate(DistanceRange);distance["min"]=-2.;distance["max"]=6.;
    if(!solve(distance) || !dof(6) || !checkMateIndependence(doc,4,2,issue) ||
       !drag(move(-5*z)) || !matchesVector(origin(),-2*z) || !drag(move(3*z)) || !matchesVector(origin(),3*z) ||
       !drag(move(8*z)) || !matchesVector(origin(),6*z))return fail("有符号距离范围");
    const auto previous=out;
    if(drag(move(8*z),false) || previous!=out)return fail("精确定位超范围拒绝");
    auto turn=mate(AngleRange);turn["min"]=25.;turn["max"]=70.;
    auto angleIs=[&](double degrees){
        return std::abs(std::atan2(double(Vec::crossProduct(z,axis(z)).length()),
                       double(Vec::dotProduct(z,axis(z))))*180./std::acos(-1.)-degrees)<1.e-3;
    };
    if(!solve(turn) || !angleIs(25.) || !dof(6) || !drag(spin(42,y)) || !angleIs(42.) ||
       !drag(spin(125,y)) || !angleIs(70.))return fail("角度范围与平行初值");
    turn["min"]=0.;
    if(!solve(turn) || !checkMateIndependence(doc,4,2,issue))return fail("零夹角范围独立性");
    turn["max"]=0.;
    if(!solve(turn) || !dof(4))return fail("角度范围合并为平行");
    auto slot=mate(SlotMate);slot["referenceX"]=p(x);slot["min"]=-12.;slot["max"]=12.;
    if(!solve(slot) || !dof(2) || !drag(move(27*x+3*y-8*z)*spin(30,z)) ||
       !matchesVector(origin(),12*x) || !matchesVector(axis(x),spin(30,z).mapVector(x)))return fail("直槽端部与绕销转动");
    auto duplicate=slot;duplicate["id"]=3;
    if(!solve(slot,{duplicate}) || checkMateIndependence(doc,4,3,issue) || !issue.contains("重复"))
        return fail("重复槽配合");
    const auto json=QJsonDocument(doc.root).toJson(QJsonDocument::Compact);
    doc.root=QJsonDocument::fromJson(json).object();
    if(!drag(move(-20*x+8*y)) || !matchesVector(origin(),-12*x))return fail("文档序列化后槽限位");
    log=QStringLiteral("高级装配 %1 次求解与试拖通过，包含三件联动、四件等距、自由度、限位、重复与拒绝回滚。").arg(cases);
    return true;
}
}
