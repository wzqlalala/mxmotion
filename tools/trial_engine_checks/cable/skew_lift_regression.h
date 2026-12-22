#pragma once
#include "../check_models.h"
#include "NativePulleyPath.h"

// 两个轮轴垂直。首轮包角归零，检验脱离前后路线与第二轮运动量。
inline void checkSkewLiftRegression() {
    using V = motion::MotionVector<>;
    const V o(0.,0.,0.), z(0.,0.,1.), y(0.,1.,0.);
    const double pi = std::acos(-1.);
    const auto route = [&](double h, bool hold) {
        return PulleyPath::compute(V(-100.,-30.,h), V(120.,-30.,h-120.),
            {o,V(100.,-30.,h-20.)}, {z,y}, {30.,20.}, {1,1}, {hold,true});
    };
    // h=10 时，若保持首轮在槽内，第二轮入口绕 +Y 相对 +Z 旋转 alpha。
    // 100 sin(alpha) - 10 cos(alpha) + 20 = 0，取行进方向为正的支。
    const double alpha = std::atan2(10.,100.) - std::asin(20. / std::sqrt(10100.));
    const double expected = std::sqrt(10100.) + std::sqrt(9700.) + 100. + 20.*(pi/2.-alpha);
    const auto constrained = route(10.,true);
    require(constrained.error.isEmpty(),constrained.error);
    test("正交轮零包角保槽解析解",
         std::abs(constrained.totalLengthMm-expected)<1.e-7 &&
         std::abs(constrained.wrapAngleRad[0])<1.e-9 &&
         std::abs(constrained.wrapAngleRad[1]-(pi/2.-alpha))<1.e-9,
         QString("保槽长度 %1 mm").arg(constrained.totalLengthMm,0,'g',14));

    // 携带上个已接受状态，区分首次布置允许自动选路与运动中不能无提示跳长。
    const auto transition = PulleyPath::compute(V(-100.,-30.,10.),V(120.,-30.,-110.),
        {o,V(100.,-30.,-10.)},{z,y},{30.,20.},{1,1},{false,true},{1.e-8,pi/2.-alpha});
    test("空间脱离保持绳长连续或明确拒绝",
         !transition.error.isEmpty() || std::abs(transition.totalLengthMm-expected)<1.e-6,
         transition.error.isEmpty()?QString("保槽绳长差 %1 mm").arg(transition.totalLengthMm-expected):transition.error);

    // 稳定脱离期间直跨可以保持空间偏置。反向重新进槽必须做同样的接触检查。
    const auto free=PulleyPath::compute(V(-100.,-30.,10.),V(120.,-30.,-110.),
        {o,V(100.,-30.,-10.)},{z,y},{30.,20.},{1,1},{false,true},{0.,pi/2.},{true,false});
    test("已脱离空间跨保持直连",free.error.isEmpty() && free.lifted[0] &&
         std::abs(free.totalLengthMm-300.-10.*pi)<1.e-7);
    const auto recontact=PulleyPath::compute(V(-100.,-29.99,10.),V(120.,-29.99,-110.),
        {o,V(100.,-29.99,-10.)},{z,y},{30.,20.},{1,1},{false,true},{0.,pi/2.},{true,false});
    test("拒绝不相切的空间回槽",recontact.error.contains("轮槽") && recontact.error.contains("滑轮 1"),recontact.error);
    const auto noise=PulleyPath::compute(V(-32.,-30.,1.1e-6),V(18.,-30.,1.1e-6),
        {o},{z},{30.},{1},{false},{1.e-7},{false});
    const auto skew=PulleyPath::compute(V(-32.,-30.,1.1e-3),V(18.,-30.,1.1e-3),
        {o},{z},{30.},{1},{false},{1.e-7},{false});
    test("近共面舍入误差允许连续脱离",noise.error.isEmpty() && noise.lifted[0] &&
        std::abs(noise.totalLengthMm-50.)<1.e-12,noise.error);
    test("微米级偏移报告轴向差",skew.error.contains("轴向偏差") && skew.error.contains("0.0011") &&
        skew.error.contains("脱离"),skew.error);
    test("短跨近端转角跳变仍拒绝",
         !PulleyPath::continuousLift(.001,3000.,1.e-7,0.) &&
         !PulleyPath::continuousLift(3000.,.001,1.e-7,0.) &&
         !PulleyPath::continuousLift(0.,3.,0.,0.));
    test("尺度与方向改变不影响判断",
         PulleyPath::continuousLift(.032,.018,1.1e-9,.1) &&
         PulleyPath::continuousLift(18000.,32000.,-1.1e-3,-.1) &&
         !PulleyPath::continuousLift(18000.,32000.,1.1,-.1));
    const auto planar=PulleyPath::compute(V(-100.,-29.99,0.),V(100.,-29.99,0.),
        {o},{z},{30.},{1},{false},{0.},{true});
    test("共面脱离后允许回槽",planar.error.isEmpty() && !planar.lifted[0] &&
         planar.wrapAngleRad[0]>0. && planar.wrapAngleRad[0]<.001,planar.error);

    // h=0 时两跨共线。保留或移除零包角、零摩擦、无反力的中间支点不能翻转第二轮的扭矩。
    const auto freePath = route(0.,false), heldPath = route(0.,true);
    require(freePath.error.isEmpty() && heldPath.error.isEmpty(),freePath.error+heldPath.error);
    test("共线零包角两种几何等价",std::abs(freePath.totalLengthMm-300.-10.*pi)<1.e-7 &&
         std::abs(heldPath.totalLengthMm-freePath.totalLengthMm)<1.e-7);
    const auto solveCase = [&](bool hold) {
        Doc d;
        const auto pt = [](const V& p) { return QJsonObject{{"x",p.x()},{"y",p.y()},{"z",p.z()}}; };
        const auto body = [&](int id, V p, V v) {
            put(d,"bodies",{{"id",id},{"name",QString("部件%1").arg(id)},{"isFixed",id==3},
                {"mass",1.},{"inertia",QJsonArray{500.,500.,500.,0.,0.,0.}},
                {"centerOfMass",pt(p)},{"initialVelocity",pt(v)}});
        };
        const V i(-100.,-30.,0.), j(120.,-30.,-120.), c(100.,-30.,-20.);
        body(1,i,V(3.,0.,0.));
        body(2,j,V(0.,0.,2.));
        body(3,o,o);
        const QJsonObject first{{"bodyId",3},{"center",pt(o)},{"axis",pt(z)},{"radius",30.},
            {"wrapSide",1},{"frictionCoeff",0.},{"keepWrap",hold}};
        const QJsonObject second{{"bodyId",3},{"center",pt(c)},{"axis",pt(y)},{"radius",20.},
            {"wrapSide",1},{"frictionCoeff",.2},{"keepWrap",true}};
        put(d,"pulleyCables",{{"id",1},{"name","正交轮零包角"},{"bodyIId",1},{"bodyJId",2},
            {"localI",pt(i)},{"localJ",pt(j)},{"pulleys",QJsonArray{first,second}},
            {"preloadMode","PreloadForce"},{"preloadForce",40.},{"stiffness",10.},
            {"damping",0.},{"tensionMode","CapstanFriction"}});
        put(d,"scenarios",{{"id",1},{"name","支点等价"},{"analysisType","Dynamic"},
            {"gravity",pt(o)},{"stepSize",1.e-5},{"endTime",1.e-4}});
        return solve(d);
    };
    const auto a = solveCase(false), b = solveCase(true);
    const auto scalar = [](const R& result,QString name,int index) {
        return channel(result,"pulleyCables",1,name).at(index);
    };
    const double va=scalar(a,"PulleySlip_2",0), vb=scalar(b,"PulleySlip_2",0);
    const double ma=scalar(a,"PulleyMoment_2",1), mb=scalar(b,"PulleyMoment_2",1);
    const double share=(200.+5.*pi)/(300.+10.*pi);
    const double slip=3.-share*5.;
    const double ratio=std::exp(.1*pi*std::tanh(slip/2.));
    const double first=40./(share+(1.-share)*ratio);
    test("跨长与两侧半弧分摊伸长率",std::abs(va-slip)<1.e-7 &&
         std::abs(scalar(a,"SpanTension_1",0)-first)<1.e-6 &&
         std::abs(scalar(a,"SpanTension_3",0)-first*ratio)<1.e-6 &&
         std::abs(ma-20.*first*(ratio-1.))<1.e-6,
         QString("滑差 %1 mm/s，轮矩 %2 N·mm").arg(va).arg(ma));
    test("共线支点切换不改变下游滑差与轴矩",
         std::abs(va-vb)<1.e-7 && std::abs(ma-mb)<1.e-6 &&
         std::abs(scalar(a,"CableLengthRate",0)+5.)<1.e-7 &&
         std::abs(scalar(b,"CableLengthRate",0)+5.)<1.e-7,
         QString("自动与保留，滑差 %1 / %2 mm/s，轴矩 %3 / %4 N·mm").arg(va).arg(vb).arg(ma).arg(mb));
}
