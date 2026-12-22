#pragma once
#include "../check_models.h"

// 半圆绕绳，I 在下，J 在上。两端质心即锚点，沿 I→J 正向过绳时 J 为紧边。
inline void checkPulleyRegression() {
    const double pi = std::acos(-1.);
    const auto vec = [](double x, double y, double z) {
        return QJsonObject{{"x", x}, {"y", y}, {"z", z}};
    };
    // flow 为相对整架的过绳速度，stretch 为每端向外拉伸速度，rim 为相对整架的轮缘速度。
    const auto run = [&](QString label, double flow, double stretch, double rim,
                         double frameOmega, double mu, bool equal) {
        Doc d;
        const bool fixed = frameOmega == 0. && rim == 0.;
        const double vx = frameOmega == 0. ? 0. : 17.;
        const double vy = frameOmega == 0. ? 0. : -11.;
        const auto body = [&](int id, QJsonObject p, QJsonObject v, double omega) {
            put(d, "bodies", {{"id", id}, {"name", QString("试件%1").arg(id)},
                {"isFixed", id == 3 && fixed}, {"mass", 1.},
                {"inertia", QJsonArray{500., 500., 500., 0., 0., 0.}},
                {"centerOfMass", p}, {"initialVelocity", v},
                {"initialAngularVelocity", vec(0., 0., omega * 180. / pi)}});
        };
        const auto i = vec(-100., -30., 0.), j = vec(-100., 30., 0.), origin = vec(0., 0., 0.);
        const double vi = vx + 30. * frameOmega + flow - stretch;
        const double vj = vx - 30. * frameOmega - flow - stretch;
        const double omega = frameOmega + rim / 30.;
        body(1, i, vec(vi, vy - 100. * frameOmega, 0.), frameOmega);
        body(2, j, vec(vj, vy - 100. * frameOmega, 0.), frameOmega);
        body(3, origin, vec(vx, vy, 0.), omega);
        const QJsonObject wheel{{"bodyId", 3}, {"center", origin}, {"axis", vec(0., 0., 1.)},
                                {"radius", 30.}, {"wrapSide", 1}, {"frictionCoeff", mu}};
        put(d, "pulleyCables", {{"id", 1}, {"name", "半圆绕绳"}, {"bodyIId", 1}, {"bodyJId", 2},
            {"localI", i}, {"localJ", j}, {"pulleys", QJsonArray{wheel}},
            {"preloadMode", "PreloadForce"}, {"preloadForce", 40.}, {"stiffness", 10.},
            {"damping", 0.}, {"tensionMode", equal ? "EqualTension" : "CapstanFriction"}});
        put(d, "scenarios", {{"id", 1}, {"name", "瞬时过绳"}, {"analysisType", "Dynamic"},
            {"gravity", origin}, {"stepSize", 1.e-5}, {"endTime", 1.e-4}});
        const auto r = solve(d);
        require(r.complete() && r.frames.size() >= 2 && std::abs(r.frames.front().seconds) < 1.e-10,
                label + " 缺少初始帧或动力学积分结果");
        const auto initial = [&](QString name) { return channel(r, "pulleyCables", 1, name).at(0); };
        const double ti = initial("AnchorForceI"), tj = initial("AnchorForceJ");
        const double fx = initial("PulleyReaction_1");
        // 仅在零滑差或饱和滑动区核对，避免将低速正则化公式当成物理基准。
        const double slip = flow - rim;
        const double ratio = equal || slip == 0. ? 1. : std::exp(std::copysign(mu * pi, slip));
        const double expectedI = 80. / (1. + ratio);
        const double expectedJ = 80. - expectedI;
        // 由两处切向力矩及轮心合力恢复功率，加回弹性储能变化率，单位 N·mm/s。
        const double power = ti * vi + tj * vj + fx * vx + 30. * (tj - ti) * omega + 80. * stretch;
        const double expectedPower = (expectedI - expectedJ) * slip;
        const bool ok = std::abs(initial("TotalLength") - (200. + 30. * pi)) < 1.e-6 &&
            std::abs(initial("Extension") - 4.) < 1.e-6 &&
            std::abs(ti - expectedI) < 1.e-5 && std::abs(tj - expectedJ) < 1.e-5 &&
            std::abs(ti + tj + fx) < 1.e-6 && std::abs(power - expectedPower) < 1.e-3;
        test("滑轮 " + label, ok, QString("首端 %1 N，尾端 %2 N，净功率 %3 N·mm/s")
            .arg(ti, 0, 'g', 10).arg(tj, 0, 'g', 10).arg(power, 0, 'g', 10));

        // 固定轮纯过绳时直接从积分后的两端速度和弹性势能复核机械能变化。
        if (fixed && stretch == 0. && expectedPower < 0.) {
            const auto& a = channel(r, "bodies", 1, "Velocity");
            const auto& b = channel(r, "bodies", 2, "Velocity");
            const auto& ext = channel(r, "pulleyCables", 1, "Extension");
            const auto energy = [&](std::size_t frame) {
                double e = 5. * ext.at(frame) * ext.at(frame);
                for (std::size_t k = 3 * frame; k < 3 * frame + 3; ++k)
                    e += .0005 * (a.at(k) * a.at(k) + b.at(k) * b.at(k));
                return e;
            };
            const double change = energy(r.frames.size() - 1) - energy(0);
            test("滑轮 " + label + " 动力学耗散", change < -1.e-4,
                 QString("机械能变化 %1 N·mm").arg(change, 0, 'g', 10));
        }
    };
    run("正向过绳", 20., 0., 0., 0., .2, false);
    run("反向过绳", -20., 0., 0., 0., .2, false);
    run("两端同步拉伸", 0., 20., 0., 0., .2, false);
    run("轮缘随绳", 20., 0., 20., 0., .2, false);
    run("轮缘超前", 20., 0., 40., 0., .2, false);
    run("整架平移转动", 0., 0., 0., 1., .2, false);
    run("整架运动叠加过绳", 20., 0., 0., 1., .2, false);
    run("无摩擦", 20., 0., 0., 0., 0., false);
    run("等张力模式", 20., 0., 0., 0., .2, true);
}
