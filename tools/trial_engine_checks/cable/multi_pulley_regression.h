#pragma once
#include "../check_models.h"
#include "NativeMotionCables.h"
#include <algorithm>
#include <array>
#include <vector>

// 等半径外公切线。每轮沿 +Z 逆时针包绕 90°，各跨方向依次为下、右、上、左。
inline void checkMultiPulleyRegression() {
    const double pi = std::acos(-1.);
    using XY = std::array<double, 2>;
    const XY u[] = {{0., -1.}, {1., 0.}, {0., 1.}, {-1., 0.}};
    const XY centers[] = {{0., 0.}, {120., 0.}, {120., 120.}};
    const auto point = [](XY p) { return QJsonObject{{"x", p[0]}, {"y", p[1]}, {"z", 0.}}; };
    const auto run = [&](QString label, int n, double in, double out, double middleRim,
                         bool slack, bool crossing) {
        Doc d;
        const auto body = [&](int id, XY pos, XY vel, double rim, bool fixed) {
            put(d, "bodies", {{"id", id}, {"name", QString("试件%1").arg(id)}, {"isFixed", fixed},
                {"mass", 1.}, {"inertia", QJsonArray{500., 500., 500., 0., 0., 0.}},
                {"centerOfMass", point(pos)}, {"initialVelocity", point(vel)},
                {"initialAngularVelocity", QJsonObject{{"x", 0.}, {"y", 0.}, {"z", rim * 6. / pi}}}});
        };
        const XY i = {crossing ? -30.001 : -30., 100.};
        const XY j = n == 2 ? XY{150., 100.} : XY{20., 150.};
        body(1, i, {crossing ? 20. : 0., -in}, 0., false);
        body(2, j, {out * u[n][0], out * u[n][1]}, 0., false);
        QJsonArray wheels;
        for (int k = 0; k < n; ++k) {
            const double rim = k == 1 ? middleRim : 0.;
            body(3 + k, centers[k], {0., 0.}, rim, rim == 0.);
            wheels.append(QJsonObject{{"bodyId", 3 + k}, {"center", point(centers[k])},
                {"axis", QJsonObject{{"x", 0.}, {"y", 0.}, {"z", 1.}}},
                {"radius", 30.}, {"wrapSide", 1}, {"frictionCoeff", .2}});
        }
        const double length = 200. + 120. * (n - 1) + n * 15. * pi;
        const double freeLength = length + (slack ? 2. : -4.);
        put(d, "pulleyCables", {{"id", 1}, {"name", "外公切线绕绳"}, {"bodyIId", 1},
            {"bodyJId", 2}, {"localI", point(i)}, {"localJ", point(j)}, {"pulleys", wheels},
            {"preloadMode", "FreeLength"}, {"freeLength", freeLength}, {"stiffness", 10.},
            {"damping", slack ? 2. : 0.}, {"tensionMode", "CapstanFriction"}});
        put(d, "scenarios", {{"id", 1}, {"name", "多轮过绳"}, {"analysisType", "Dynamic"},
            {"gravity", point({0., 0.})}, {"stepSize", 1.e-5}, {"endTime", 1.e-4}});
        const auto r = solve(d);
        require(r.complete() && r.frames.size() >= 2 && std::abs(r.frames.front().seconds) < 1.e-10,
                label + " 缺少初始帧或积分结果");
        const auto values = [&](QString name) -> const std::vector<double>& {
            return channel(r, "pulleyCables", 1, name);
        };
        const auto& lengths = values("TotalLength");
        const auto& extensions = values("Extension");
        bool geometry = std::abs(lengths.front() - length) < 1.e-6;
        for (std::size_t f = 0; f < lengths.size(); ++f)
            geometry &= std::abs(lengths[f] - extensions.at(f) - freeLength) < 1.e-6;
        test(label + " 解析弧长与自由长", geometry, QString("初始长度 %1 mm").arg(lengths.front(), 0, 'g', 12));

        // 最后两个顶点为端盖中心。逐帧核对外公切线两端的完整环中心。
        constexpr int sides = MotionOcc::kCableTubeSides;
        constexpr std::size_t stride = 3*sides;
        bool sampled = false;
        double worst = 0.;
        for (const auto& mesh : r.flexBodies) {
            if (mesh.flexId != 20001) continue;
            sampled = mesh.nodePositions.size() == r.frames.size();
            for (const auto& xyz : mesh.nodePositions) {
                require(xyz.size() >= 2*stride+6 && (xyz.size() - 6) % stride == 0, label + " 环网格不完整");
                for (int k = 0; k < n; ++k) {
                    for (int s : {k, k + 1}) {
                        const XY target = {centers[k][0] + 30. * u[s][1], centers[k][1] - 30. * u[s][0]};
                        double nearest = 1.e10;
                        for (std::size_t a = 0; a + stride <= xyz.size() - 6; a += stride) {
                            double x = 0., y = 0.;
                            for (int m = 0; m < sides; ++m) {
                                x += xyz[a + 3 * m] / sides;
                                y += xyz[a + 3 * m + 1] / sides;
                            }
                            nearest = std::min(nearest, std::hypot(x - target[0], y - target[1]));
                        }
                        worst = std::max(worst, nearest);
                    }
                }
            }
        }
        // 横移总量 0.002 mm，允许切点及运动轮中心有微小真实位移。
        test(label + " 切点轨迹", sampled && worst < .01, QString("最大偏差 %1 mm").arg(worst));
        if (crossing) return;

        // 均匀分配总伸长速率，独立地从入口速度推导第 k 轮的过绳速度。
        std::vector<double> t{1.};
        // 圆弧半长 a=15π/2。按解析直跨与相邻半弧相加，独立计算各轮中点的弧长坐标。
        const double endLength=100.+7.5*pi, middleLength=120.+15.*pi;
        const auto coordinate=[&](int k) { return (endLength+k*middleLength)/length; };
        double sum = endLength;
        for (int k = 0; k < n; ++k) {
            const double rope = in + (out - in) * coordinate(k);
            const double slip = rope - (k == 1 ? middleRim : 0.);
            t.push_back(t.back() * std::exp(.1 * pi * std::tanh(slip / 2.)));
            sum += t.back() * (k+1==n ? endLength : middleLength);
        }
        const double base = slack ? 0. : 40.;
        for (auto& tension : t) tension *= base * length / sum;
        const auto& fi = values("AnchorForceI");
        const auto& fj = values("AnchorForceJ");
        bool forces = true;
        for (int a = 0; a < 2; ++a) {
            forces &= std::abs(fi.at(a) - t.front() * u[0][a]) < 1.e-5;
            forces &= std::abs(fj.at(a) + t.back() * u[n][a]) < 1.e-5;
        }
        double rimPower = 0.;
        for (int k = 0; k < n; ++k) {
            const auto& f = values(QString("PulleyReaction_%1").arg(k + 1));
            for (int a = 0; a < 2; ++a)
                forces &= std::abs(f.at(a) + t[k] * u[k][a] - t[k + 1] * u[k + 1][a]) < 1.e-5;
            if (k == 1) {
                // 正交进出方向，合力沿两方向的投影之和就是出入张力差。
                for (int a = 0; a < 2; ++a)
                    rimPower += middleRim * f.at(a) * (u[k][a] + u[k + 1][a]);
            }
        }
        if (slack)
            for (double v : values("MaxTension")) forces &= std::abs(v) < 1.e-7;
        test(label + " 端力与各轮反力", forces, QString("首末张力 %1 / %2 N")
             .arg(-fi.at(1)).arg(-fj.at(0) * u[n][0] - fj.at(1) * u[n][1]));
        const double net = -fi.at(1) * in + (fj.at(0) * u[n][0] + fj.at(1) * u[n][1]) * out
                         + rimPower + base * (out - in);
        test(label + " 摩擦耗散", slack ? std::abs(net) < 1.e-6 : net < -1.e-3,
             QString("净功率 %1 N·mm/s").arg(net));
        double losses = 0.;
        bool streams = true;
        for (int k = 0; k <= n; ++k) {
            const auto& span = values(QString("SpanTension_%1").arg(k+1));
            streams &= span.size() == lengths.size() && std::abs(span.front()-t[k]) < 1.e-5;
            if (k == n) break;
            const auto& beta = values(QString("WrapAngle_%1").arg(k+1));
            const auto& slip = values(QString("PulleySlip_%1").arg(k+1));
            const auto& loss = values(QString("PulleyLoss_%1").arg(k+1));
            const double expected = in + (out-in)*coordinate(k) - (k==1 ? middleRim : 0.);
            streams &= std::abs(slip.front()-expected) < 1.e-5 && std::abs(beta.front()-90.) < 1.e-5;
            streams &= loss.size()==lengths.size() && beta.size()==loss.size() && slip.size()==loss.size();
            const auto& next = values(QString("SpanTension_%1").arg(k+2));
            for(size_t i=0; i<loss.size(); ++i)
                streams &= loss[i] >= -1.e-10 && std::abs(loss[i]*1000. - (next.at(i)-span.at(i))*slip.at(i)) < 1.e-7;
            losses += 1000.*loss.front();
        }
        test(label+" 逐跨张力与逐轮功率", streams && std::abs(losses+net)<1.e-4,
             QString("摩擦耗散功率 %1 W").arg(losses*.001));
    };
    run("双轮正向", 2, 20., 20., 0., false, false);
    run("双轮反向", 2, -20., -20., 0., false, false);
    run("双轮单端送绳", 2, 20., 0., 0., false, false);
    run("双轮伸长与中轮转动", 2, -2., 3., 1., false, false);
    run("三轮顶端收绳", 3, .4, -4.6, -.3, false, false);
    run("三轮连续过绳", 3, 20., 20., 0., false, false);
    run("三轮中轮超前", 3, 20., 20., 40., false, false);
    run("双轮松弛拉伸", 2, -20., 20., 0., true, false);
    run("首轮跨越直角", 2, 0., 0., 0., false, true);
}
