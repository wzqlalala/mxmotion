#pragma once
#include "../check_models.h"

// 单轴自由衰减，沿 +Z 运动时弹簧缩短。参考值由 spring_reference.py 独立积分。
inline void checkSpringRegression() {
    struct Case {
        const char* name;
        double c, cubic, x, v;
    };
    const Case cases[] = {
        {"停用阻尼", 0., 0., 16.829419696, 108.060461174},
        {"线性阻尼", 20., 0., 10.670143902, 25.238591655},
        {"线性加三次阻尼", 10., .00025, 11.651373055, 41.628763254}
    };
    for (const QString method : {"EULER_IMPLICIT_LINEARIZED", "EULER_IMPLICIT_PROJECTED"})
    for (const auto& law : cases)
    for (int sign : {-1, 1}) {
        auto d = read("joint-friction");
        auto data = d.root["motionData"].toObject();
        data.remove("sensors");
        data.remove("drives");
        d.root["motionData"] = data;
        auto joint = d.entity("joints", 0);
        joint.remove("friction");
        joint["jointType"] = "Translational";
        put(d, "joints", joint);
        const QJsonObject zero{{"x",0.},{"y",0.},{"z",0.}};
        auto body = d.entity("bodies", 1);
        body["mass"] = 2000.;
        body["inertia"] = QJsonArray{12000000.,12000000.,12000000.,0.,0.,0.};
        body["initialAngularVelocity"] = zero;
        body["initialVelocity"] = QJsonObject{{"x",0.},{"y",0.},{"z",sign*200.}};
        put(d, "bodies", body);
        auto sc = d.entity("scenarios", 0);
        sc["integratorType"] = method;
        sc["gravity"] = zero;
        sc["endTime"] = .1;
        sc["stepSize"] = .0005;
        sc["linearizedSubsteps"] = 1;
        put(d, "scenarios", sc);
        QJsonObject spring{{"id",1},{"name","轴向试件"},{"enabled",true},
            {"springType","Translational"},{"jointId",0},{"bodyIId",1},{"bodyJId",0},
            {"installValue",800.},{"freeValue",800.},{"stiffness",200.},{"preload",0.},
            {"dampingEnabled",law.c>0.},{"damping",law.c>0.?law.c:20.}};
        if (law.cubic > 0.) spring["dampingFunction"] = "-0.00025*v*v*v";
        put(d, "springs", spring);
        const QString label = QString("轴向弹簧 %1 %2 初速度 %3").arg(method, QString::fromUtf8(law.name)).arg(sign*200);
        const auto result = solve(d);
        const auto& x = channel(result,"springs",1,"Deformation");
        const auto& v = channel(result,"springs",1,"Speed");
        const auto& f = channel(result,"springs",1,"SignedForce");
        const auto& u = channel(result,"bodies",1,"Velocity");
        require(x.size()==201 && x.size()==v.size() && x.size()==f.size() && u.size()==3*x.size(),
                label+" 通道长度异常");
        bool valid = result.complete();
        for (size_t i=0; i<x.size(); ++i) {
            const double residual = f[i]+200.*x[i]+law.c*v[i]+law.cubic*v[i]*v[i]*v[i];
            valid = valid && std::abs(residual)<.01 && std::abs(v[i]+u[3*i+2])<.001;
        }
        test(label+" 逐帧有符号力和相对速度",valid);
        test(label+" 末帧压缩量与轴向速度",
             std::abs(-x.back()-sign*law.x)<.1 && std::abs(u.back()-sign*law.v)<1.5,
             QString("压缩量=%1 mm，速度=%2 mm/s").arg(-x.back()).arg(u.back()));
    }
}
