#include "check_models.h"
#include <algorithm>

namespace {

// 练习 40 和 43 的接触双方都由内嵌柔性网格或线缆离散给出，不需要加载 CAD。
void checkInterruption(bool cable) {
    const auto name = cable ? "cable-leaf-distributed" : "press-ff";
    auto doc = read(name);
    const auto group = cable ? "flexibleCables" : "contacts";
    const auto force = cable ? "CableContactNormal" : "NormalForce";
    const int id = doc.collection(group).first().toObject()["id"].toInt(-1);
    require(id >= 0, QString("未找到试验对象 ") + name);

    bool stop = false;
    SolverCallbacks callbacks;
    callbacks.progress = [&](double fraction) {
        if (fraction >= .4)
            stop = true;
    };
    callbacks.stopRequested = [&] { return stop; };

    const auto partial = solve(doc, callbacks);
    const auto& before = channel(partial, group, id, force);
    const auto time = partial.frames.back().seconds;
    require(partial.termination == Term::UserStopped && !partial.runId.isEmpty() &&
                time > .07 && time < .18 && before.size() == partial.frames.size(),
            QString("%1 中止后的有效时间段不符，末帧 %2 s").arg(name).arg(time));
    require(before.front() == 0. && before.back() > 0., "中止时的接触状态不符");
    test(QString("%1 中止后保留已接受帧").arg(name), true,
         QString("%1 帧，%2 s，%3 N").arg(before.size()).arg(time).arg(before.back(), 0, 'g', 9));

    const auto full = solve(doc);
    const auto& all = channel(full, group, id, force);
    require(full.complete() && full.frames.size() == 2801 && !full.runId.isEmpty() &&
                partial.runId != full.runId && std::abs(full.frames.back().seconds - .28) < 1.e-10,
            "重新求解的批次或终止时刻不符");
    require(all.size() == full.frames.size() && all.back() == 0., "退回后仍有接触力");
    for (size_t i = 0; i < before.size(); ++i) {
        require(std::abs(full.frames[i].seconds - partial.frames[i].seconds) < 1.e-10 &&
                    std::abs(all[i] - before[i]) < 1.e-7,
                QString("中止和完整计算第 %1 帧不一致").arg(i + 1));
    }
    test(QString("%1 重新求解与已接受帧一致").arg(name), true);
    if (!cable) {
        const auto& point = channel(full, group, id, "ContactPoint");
        require(point.size() == 3 * all.size(), "接触点维数错误");
        for (size_t i = 0; i < all.size(); ++i)
            for (int axis = 0; axis < 3; ++axis) {
                const auto v = point[3 * i + axis];
                require(all[i] > 0. ? std::isfinite(v) : std::isnan(v), "分离点的有效性错误");
            }
        test("最深点坐标随分离失效", true);
    }

    auto object = doc.entity(group, id);
    object[cable ? "contactEnabled" : "enabled"] = false;
    put(doc, group, object);
    const auto off = solve(doc);
    require(off.complete() && off.frames.size() == full.frames.size() && off.runId != full.runId,
            "停用后未完成重新求解");
    for (const auto& c : off.channels)
        if (c.sourceType == group && c.sourceId == id && c.variable == force) {
            require(cable && std::all_of(c.values.begin(), c.values.end(),
                                         [](double x) { return x == 0.; }),
                    "停用后残留上一批次的接触力");
        }
    test(QString("%1 停用后无残余载荷").arg(name), true);
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().size() < 2)
        return 2;
    library = QDir(app.arguments().at(1));
    for (bool cable : {false, true}) {
        try {
            err.clear();
            checkInterruption(cable);
        } catch (const std::exception& error) {
            test(cable ? "线缆与柔性支承" : "两片柔性悬臂", false, QString::fromUtf8(error.what()) + err);
        }
    }
    return failures ? 1 : 0;
}
