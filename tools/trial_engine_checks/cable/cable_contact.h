#pragma once
#include "flexible_regression.h"
#include "NativeCableSurface.h"
#include "NativeCableTargets.h"

// 固定窄板仅覆盖中间节点。比较无接触、离开、从上/下挤入及无目标体。
namespace cable_contact_test {
using flexible_regression::point;
inline NativeMotionInput make(bool beam, double offset, bool enabled, bool meshPresent=true) {
    auto d=flexible_regression::fixture(point(1.));
    auto b=d.entity("bodies",0);
    b["id"]=2;
    b["name"]="挡板";
    put(d,"bodies",b);
    auto drive=d.entity("drives",0);
    drive["expression"]="0[mm]";
    put(d,"drives",drive);
    auto scenario=d.entity("scenarios",0);
    scenario["endTime"]=.0003;
    scenario["stepSize"]=.00001;
    put(d,"scenarios",scenario);
    auto cable=d.entity("flexibleCables",1);
    cable["formulation"]=beam?"CorotationalBeam":"ANCFCable";
    cable["endConditionI"]="Clamped";cable["endConditionJ"]="Clamped";
    cable["contactRadius"]=2.;
    cable["contactStiffness"]=10.;cable["contactDamping"]=.001;
    cable["contactFriction"]=.1;
    cable["contactEnabled"]=enabled;
    cable["contactBodyIds"]=QJsonArray{2};
    cable["rayleighBeta"]=.00005;
    put(d,"flexibleCables",cable);
    auto in=prepare(d);
    if (meshPresent) {
        auto g=std::make_shared<NativeMotionGeometry>(*in.geometry);
        auto& mesh=g->bodyMeshes[2];
        const double a=offset>0.?offset:offset-2.;
        const double z=a+2.;
        mesh.nodes={43.,-6.,a, 57.,-6.,a, 57.,6.,a, 43.,6.,a, 43.,-6.,z, 57.,-6.,z, 57.,6.,z, 43.,6.,z};
        mesh.triangles={0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,1,2,6,1,6,5,2,3,7,2,7,6,3,0,4,3,4,7};
        in.geometry=g;
    }
    return in;
}
inline double sample(NativeMotionInput in) {
    R r;
    QString why;
    const auto code=solveNativeMotion(in,r,why);
    require(code==SolveStatus::Completed && r.frames.size()==31,QString("接触求解失败 ")+why);
    for(const auto& m:r.flexBodies) {
        if (m.flexId!=10001) continue;
        require(m.nodePositions.size()==r.frames.size(),"接触帧数不符");
        auto z=[](const auto& xyz) {
            double sum=0.;
            const int center=(int(xyz.size())-6)/24/2;
            for(int j=0;j<8;++j) sum+=xyz.at(center*24+3*j+2);
            return sum/8.;
        };
        return z(m.nodePositions.back())-z(m.nodePositions.front());
    }
    throw std::runtime_error("未找到线缆网格");
}
inline void topology() {
    using V = motion::MotionVector<>;
    NativeTriangleMesh mesh;
    mesh.nodes = {-5.,-5.,0., 5.,-5.,0., 5.,5.,0., -5.,5.,0.};
    mesh.triangles = {0,1,2,0,2,3};
    std::vector<NativeCableSurface::Point> work, points;
    const auto query = [&](const NativeCableSurface& surface, V p) {
        surface.contacts(p, 2., work, points);
        return points.size();
    };
    NativeCableSurface plane(mesh);
    bool ok = true;
    for (double d : {0., .00000001, .0000001, .00001, .0001, .1, .5, 1., 2.}) {
        for (double sign : {-1., 1.})
            ok &= query(plane, V(sign*d,0.,1.8))==1 && std::abs(points[0].depth-.2)<1.e-9 &&
                  points[0].normal.z()>.99999999;
    }
    test("平面公共边及其两侧无虚假接触",ok);
    test("有限板外边接触和完全脱离",query(plane,V(5.6,0.,.8))==1 && std::abs(points[0].depth-1.)<1.e-9 &&
        query(plane,V(7.01,0.,.1))==0 && query(plane,V(0.,0.,2.))==0);
    mesh.nodes.insert(mesh.nodes.end(),{-5.,-5.,8., -5.,5.,8.});
    mesh.triangles.insert(mesh.triangles.end(),{0,3,4,3,5,4});
    test("凹角两独立表面分别接触",query(NativeCableSurface(mesh),V(-3.2,0.,1.8))==2 &&
         std::abs(points[0].depth-.2)<1.e-9 && std::abs(points[1].depth-.2)<1.e-9 &&
         std::abs(points[0].normal.Dot(points[1].normal))<1.e-10);
    test("凸角棱线只计一次",query(NativeCableSurface(mesh),V(-5.6,0.,-.8))==1 &&
         std::abs(points[0].depth-1.)<1.e-9);
    mesh.nodes.insert(mesh.nodes.end(),{-5.,-5.,-.1, 5.,-5.,-.1, 5.,5.,-.1, -5.,5.,-.1});
    mesh.triangles.insert(mesh.triangles.end(),{6,7,8,6,8,9});
    test("薄板背面遮挡",query(NativeCableSurface(mesh),V(0.,0.,1.8))==1 && std::abs(points[0].depth-.2)<1.e-9);
    bool center=false, invalid=false;
    try { query(plane,V(0.,0.,0.)); } catch (const std::runtime_error&) { center=true; }
    mesh.triangles.push_back(2);mesh.triangles.push_back(4);mesh.triangles.push_back(62);
    try { NativeCableSurface bad(mesh); } catch (const std::invalid_argument&) { invalid=true; }
    test("节点中心落面及损坏三角形均提示", center && invalid);
}

inline void moving(bool beam) {
    const auto label = QString(beam?"共旋梁":"索单元")+" 移动板 ";
    for (int mode=0; mode<9; ++mode) {
        const double offset = mode==5 ? -1.95 : -1.8;
        auto in=make(beam,offset,true);
        auto b=in.document.entity("bodies",2);
        b["isFixed"]=false;
        const double mass=mode==4 ? 4. : 1.;
        b["mass"]=mass;
        b["initialVelocity"]=mode<2?point(mode==0?1.:-1.):
            mode==3?point(0.,0.,-100.):mode==7?point(0.,0.,-4000.):mode==8?point(1.):point(0.,0.,100.);
        put(in.document,"bodies",b);
        auto cable=in.document.entity("flexibleCables",1);
        if(mode==6) {cable["contactStiffness"]=.5;cable["contactDamping"]=0.;}
        if(mode==8) {cable["contactFriction"]=0.;cable["contactBodyIds"]=QJsonArray{};}
        put(in.document,"flexibleCables",cable);
        const auto geom=in.geometry;
        in=prepare(in.document);in.geometry=geom;
        R r;QString why;
        const auto status=solveNativeMotion(in,r,why);
        require(status==SolveStatus::Completed,why);
        const auto& f=channel(r,"flexibleCables",1,"CableContactForce");
        const auto& h=channel(r,"flexibleCables",1,"CableContactDepth");
        const auto& n=channel(r,"flexibleCables",1,"CableContactNormal");
        const auto& t=channel(r,"flexibleCables",1,"CableContactFriction");
        const auto& v=channel(r,"bodies",2,"Velocity");
        require(h.size()==31 && n.size()==31 && t.size()==31 && f.size()==93 && v.size()==93,label+"长度不符");
        const double expected[] = {2.,2.,2.1,1.9,2.1,.55,.1,0.,2.};
        const QString items[] = {"正向滑移","反向滑移","接近","分离","四倍质量","阻尼半过渡",
                                 "小刚度零阻尼","分离不吸附","自动选择零摩擦"};
        const bool response=std::abs(h[0]-(2.+offset))<1.e-9 && std::abs(n[0]-expected[mode])<1.e-7
                   && std::abs(f[2]-n[0])<1.e-7 && std::abs(f[1])<1.e-9;
        const bool friction=mode<2 ? (mode==0?f[0]:-f[0])>1.e-6 && std::abs(t[0]-std::abs(f[0]))<1.e-8 : std::abs(t[0])<1.e-8;
        bool limit=true;
        for (size_t i=0;i<n.size();++i)
            limit &= std::isfinite(n[i]) && n[i]>=0. && t[i]>=0. && t[i]<=(mode==8?0.:.1)*n[i]+1.e-7;
        test(label+items[mode], response && friction && limit,
             QString("深度 %1 mm 法向 %2 N 期望 %3 N 摩擦 X %4 N").arg(h[0]).arg(n[0]).arg(expected[mode]).arg(f[0]));
        if(mode>1) continue;
        double impulse=0.;
        for (size_t i=1;i<n.size();++i)
            impulse += f[3*i+2]*(r.frames[i].seconds-r.frames[i-1].seconds)*1000.;
        test(label+items[mode]+" 接触冲量与动量",*std::max_element(n.begin(),n.end())<=2.000001 &&
             std::abs(impulse+mass*(v.back()-v[2]))<.0001,
             QString("冲量 %1 kg·mm/s 运动体动量变化 %2").arg(impulse).arg(mass*(v.back()-v[2])));
    }
}
} // namespace cable_contact_test
inline void checkCableContacts() {
    using namespace cable_contact_test;
    topology();
    for (bool beam:{false,true}) {
        const auto label=QString(beam?"共旋梁":"索单元")+" 节点接触";
        moving(beam);
        auto absent=make(beam,-1.8,true,false);
        QString why;
        R r;
        const bool rejected=solveNativeMotion(absent,r,why)!=SolveStatus::Completed;
        test(label+" 缺失实体",rejected && !why.isEmpty(),why);
        const double off=sample(make(beam,-1.8,false));
        const double clear=sample(make(beam,-5.,true));
        const double bottom=sample(make(beam,-1.8,true));
        const double top=sample(make(beam,1.8,true));
        test(label+" 关闭与未触碰",std::abs(off)<1.e-7 && std::abs(clear)<1.e-7,QString("关闭 %1 mm，远离 %2 mm").arg(off).arg(clear));
        test(label+" 上下对称受压",bottom>1.e-6 && top<-1.e-6 && std::abs(bottom+top)<1.e-4,
             QString("底板 %1 mm，顶板 %2 mm").arg(bottom).arg(top));
    }
}
