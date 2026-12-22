#pragma once
#include "../check_models.h"
#include <algorithm>

namespace flexible_regression {
inline QJsonObject point(double x, double y = 0., double z = 0.) {
    return {{"x", x}, {"y", y}, {"z", z}};
}

// 双端夹具初距 100 mm。移动夹具沿给定轴在 0.1 s 内平滑位移 0.1 mm，再保持 0.05 s。
inline Doc fixture(QJsonObject axis, bool arch = false) {
    Doc d;
    for (int id : {0, 1})
        put(d, "bodies", {{"id", id}, {"name", id ? "滑块" : "机座"}, {"enabled", true},
            {"isFixed", id == 0}, {"isCustomMassProps", true}, {"mass", 1.},
            {"centerOfMass", point(100. * id)}, {"inertia", QJsonArray{100.,100.,100.,0.,0.,0.}}});
    put(d, "joints", {{"id", 0}, {"name","移动副"}, {"enabled",true}, {"jointType","Translational"},
        {"actionBodyId",1}, {"baseBodyId",0}, {"origin",point(100.)}, {"axis",axis}});
    put(d, "drives", {{"id", 0}, {"name","位移"}, {"enabled",true}, {"targetJointId",0},
        {"targetType","Joint"}, {"motionType","Translation"}, {"controlMode","Position"},
        {"expression", arch ? "0[mm]" : "step(t,0[s],0[mm],0.1[s],0.1[mm])"}});
    put(d, "scenarios", {{"id",0}, {"name","无重力"}, {"analysisType","Dynamic"},
        {"endTime",arch ? .0002 : .15}, {"stepSize",arch ? .0001 : .001}, {"gravity",point(0.)}});
    put(d, "flexibleCables", {{"id",1}, {"name","试件"}, {"enabled",true},
        {"bodyIId",0}, {"bodyJId",1}, {"localI",point(0.)}, {"localJ",point(100.)},
        {"formulation","ANCFCable"}, {"elementCount",6}, {"sectionMode","DirectRigidity"},
        {"axialRigidityEA",10000.}, {"bendingRigidityEIy",10000.}, {"bendingRigidityEIz",10000.},
        {"massPerLength",.05}, {"visualDiameter",4.}, {"endConditionI","Pinned"},
        {"endConditionJ","Pinned"}, {"stressFreeState","Assembled"},
        {"routeMode",arch ? "Arch" : "Straight"}, {"archDirection",point(0.,0.,1.)}, {"archHeight",5.}});
    return d;
}

inline void stretch(bool middle, bool beam = false, bool mountedOnSlider = false) {
    auto d = fixture(point(1.));
    auto cable = d.entity("flexibleCables",1);
    if (beam) cable["formulation"] = "CorotationalBeam";
    put(d,"flexibleCables",cable);
    if (middle) {
        auto row = d.entity("flexibleCables",1);
        row["elementCount"] = 12;
        row["routeMode"] = "Waypoints";
        row["waypoints"] = QJsonArray{QJsonObject{{"point",point(50.)},{"bodyId",mountedOnSlider?1:0},{"clampMode","Pinned"}}};
        put(d,"flexibleCables",row);
    }
    const auto r = solve(d);
    const auto &pos = channel(r,"bodies",1,"Position");
    const auto &ti = channel(r,"flexibleCables",1,"EndTensionI");
    const auto &tj = channel(r,"flexibleCables",1,"EndTensionJ");
    const auto &fi = channel(r,"flexibleCables",1,"ClampForceI");
    const auto &fj = channel(r,"flexibleCables",1,"ClampForceJ");
    require(r.frames.size() >= 4 && nearValue(r.frames.back().seconds,.15) &&
            pos.size() == 3*r.frames.size() && fi.size() == pos.size() && fj.size() == pos.size() &&
            ti.size() == r.frames.size() && tj.size() == ti.size(), "直索结果维数或终止时间不符");
    const QString tag = QString(beam ? "共旋梁 " : "索单元 ") +
        (middle ? (mountedOnSlider ? "中夹随动" : "中点固定") : "两端铰接");
    const auto middleForces = middle ? channel(r,"flexibleCables",1,"ClampForce_1") : std::vector<double>{};
    if (middle) require(middleForces.size()==fi.size(), tag+" 中夹力维数错误");
    // 小应变参照 EA·ΔL/L。中点固定时，只有后 50 mm 参与伸长，反力平衡还包含中间夹具。
    const double left = middle ? (mountedOnSlider ? 20. : 0.) : 10.;
    const double right = middle ? (mountedOnSlider ? 0. : 20.) : 10.;
    // 中点共用斜率，12 单元线性 Hermite 参照的端点力约 -0.20、-20.20 N，另留有限应变余量。
    const double tolerance = middle ? .45 : .2;
    bool travel = true, tension = true, forces = true, balance = true;
    for (size_t i = ti.size()-4; i < ti.size(); ++i) {
        const auto k = 3*i;
        travel &= r.frames[i].seconds > .10 && std::abs(pos[k]-pos[0]-.1)<.0002;
        tension &= std::abs(ti[i]-left)<tolerance && std::abs(tj[i]-right)<tolerance;
        // 世界坐标，线缆作用于夹具。不能仅以两端之和为零判定通过。
        forces &= std::abs(fi[k]-left)<tolerance && std::abs(fj[k]+right)<tolerance &&
                  std::hypot(fi[k+1],fi[k+2])<.01 && std::hypot(fj[k+1],fj[k+2])<.01;
        const double center = middle ? middleForces[k] : 0.;
        balance &= std::abs(fi[k]+center+fj[k])<.05 && std::abs(center-(right-left))<.7;
    }
    const auto k = pos.size()-3;
    test(tag+" 位移保持",travel,QString("Δx=%1 mm").arg(pos[k]-pos[0]));
    test(tag+" 两端轴力",tension,QString("I=%1 J=%2 N").arg(ti.back()).arg(tj.back()));
    test(tag+" 夹具受力及方向",forces,QString("Ix=%1 Jx=%2 N").arg(fi[k]).arg(fj[k]));
    test(tag+" 轴向平衡",balance,middle ? QString("中夹 Ix=%1 N").arg(middleForces[k]) : QString());
}

inline void precurve(bool assembled) {
    auto d = fixture(point(1.),true);
    auto row = d.entity("flexibleCables",1);
    row["stressFreeState"] = assembled ? "Assembled" : "Straight";
    put(d,"flexibleCables",row);
    const auto r = solve(d);
    require(nearValue(r.frames.front().seconds,0.),"缺少初始帧");
    const double m = channel(r,"flexibleCables",1,"MaxBendingMoment").front();
    const bool noStress = std::none_of(r.channels.begin(),r.channels.end(),[](const auto& c){
        return c.sourceType=="flexibleCables" && c.variable=="MaxEquivalentStress";
    });
    // 显示直径不能确定截面，输入刚度时仅对比内力。
    test(assembled ? "预弯装配初始无弯矩" : "直线参考预弯有弯矩",
         noStress && (assembled ? std::abs(m)<1.e-5 : std::isfinite(m) && m>1.e-5),
         QString("初始弯矩=%1 N·mm").arg(m));
}

inline void rectangle(bool weak) {
    auto d = fixture(weak ? point(0.,0.,1.) : point(0.,1.,0.));
    auto row = d.entity("flexibleCables",1);
    row["formulation"]="CorotationalBeam";
    row["sectionMode"]="Rectangular";
    row["widthY"]=10.;
    row["thicknessZ"]=2.;
    row["youngModulus"]=1000.;
    row["density"]=1500.;
    row["endConditionI"]="Clamped";
    row["endConditionJ"]="Clamped";
    put(d,"flexibleCables",row);
    const auto r = solve(d);
    const auto value = [&](QString key){return last(r,"flexibleCables",1,key);};
    // 直梁局部 Y 沿全局 Y 的反向。单平面无扭转，按截面两端的弯矩峰值给出正应力界限。
    const double m = value("MaxBendingMoment"), s = value("MaxEquivalentStress");
    const double bending = m/(weak ? 10.*2.*2./6. : 2.*10.*10./6.);
    const double axial = std::max(std::abs(value("MaxTension")),std::abs(value("MinTension")))/20.;
    test(weak ? "矩形绕弱轴弯曲" : "矩形绕强轴弯曲",
         m>1.e-4 && axial<.1*bending && s>=.99*bending && s<=1.01*bending+axial,
         QString("弯矩=%1 N·mm 纯弯=%2 轴向上界=%3 输出=%4 MPa").arg(m).arg(bending).arg(axial).arg(s));
}
} // namespace flexible_regression

inline void checkFlexibleRegression() {
    using namespace flexible_regression;
    const auto run = [](QString name, auto fn) {
        try { fn(); }
        catch (const std::exception &e) { test(name,false,QString::fromUtf8(e.what())); }
    };
    run("直索",[]{ stretch(false); });
    run("中间夹具",[]{ stretch(true); });
    run("随动中夹",[]{ stretch(true,false,true); });
    run("直梁",[]{ stretch(false,true); });
    run("梁中间夹具",[]{ stretch(true,true); });
    run("梁随动中夹",[]{ stretch(true,true,true); });
    run("装配参考",[]{ precurve(true); });
    run("直线参考",[]{ precurve(false); });
    run("弱轴",[]{ rectangle(true); });
    run("强轴",[]{ rectangle(false); });
}
