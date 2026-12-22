#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMotionGeometry.h"
#include "TrialAdvanced.h"
#include "mFramelessMessageBox.h"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace MxMotionExt {
using namespace MotionOcc;
namespace {
// 仅改变求解快照，原方案、时间步长和初始条件均保持不变。
void limitIndustryDuration(NativeMotionInput& input) {
    auto& doc = input.document;
    auto model = doc.root["motionData"].toObject();
    auto scenarios = model["scenarios"].toArray();
    const bool heavy = !doc.collection("autoFlexBodies").isEmpty() ||
                       !doc.collection("importedMnfBodies").isEmpty() ||
                       !doc.collection("contacts").isEmpty() || doc.collection("bodies").size() > 25;
    for (int i = 0; i < scenarios.size(); ++i) {
        auto sc = scenarios[i].toObject();
        if (sc["id"].toInt(-1) != input.scenario.id || sc["analysisType"].toString() == "Static")
            continue;
        const double h = std::max(1.e-5, sc["stepSize"].toDouble(.005));
        input.scenario.duration = std::min(input.scenario.duration, (heavy ? 8. : 16.) * h);
        sc["endTime"] = input.scenario.duration;
        scenarios[i] = sc;
        model["scenarios"] = scenarios;
        doc.root["motionData"] = model;
        break;
    }
}

bool validFrames(const RigidResult& r) {
    if (!r.complete() || r.frames.empty())
        return false;
    for (const auto& f : r.frames) {
        if (!std::isfinite(f.seconds))
            return false;
        for (const auto& body : f.bodies) {
            for (double v : body.positionMm)
                if (!std::isfinite(v)) return false;
            for (double v : body.rotation)
                if (!std::isfinite(v)) return false;
        }
    }
    return true;
}
}

// 每例在独立进程执行，避免工程共享状态。由 tools/trial_engine_checks/legacy.py 提供工作副本。
int runLegacyChecks(QWidget*, const QString& output) {
    QFile log(QDir(output).filePath("legacy.txt"));
    if (!log.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 2;
    QElapsedTimer timer;
    timer.start();
    auto line = [&](QString s) {
        log.write(QString("%1 ms  %2\n").arg(timer.elapsed()).arg(s).toUtf8());
        log.flush();
    };
    auto done = [&](bool ok, QString s) {
        line((ok ? "PASS  " : "FAIL  ") + s);
        return ok ? 0 : 1;
    };
    const QString path = qEnvironmentVariable("MX_LEGACY_MODEL");
    const QString group = qEnvironmentVariable("MX_LEGACY_GROUP");
    line("导入 " + path);
    if (!QFileInfo(path).isFile() || !qApp->property("mxmotion_silent_ui").toBool())
        return done(false, "请通过静默旧例回归脚本启动");
    QTimer guard;
    QObject::connect(&guard, &QTimer::timeout, &guard, [&] {
        auto* w = QApplication::activeModalWidget();
        if (auto* m = qobject_cast<MechMainWindow::mFramelessMessageBox*>(w)) {
            line("提示 " + m->windowTitle());
            m->reject();
        } else if (auto* m = qobject_cast<QMessageBox*>(w)) {
            line("提示 " + m->text());
            m->reject();
        }
    });
    guard.start(150);
    initAdvanced();
    auto* hub = MotionPanelHub::instance();
    auto* md = activeMeasurementModel();
    if (!hub || !md) return done(false, "工程未就绪");
    hub->importMotionJsonInteractive(path);
    QApplication::processEvents();
    auto& record = mxMotionRecord(md);
    syncRecordToDocument(md, record);
    const auto& doc = record.extDoc;
    line(QString("运动体=%1 方案=%2 绑定=%3")
        .arg(doc.collection("bodies").size()).arg(doc.collection("scenarios").size()).arg(doc.bodyPartBindings.size()));
    if (doc.collection("scenarios").isEmpty() || doc.collection("bodies").isEmpty())
        return done(false, "导入后缺少运动体或方案");
    NativeMotionInput input;
    QString err;
    if (!prepareBaseNativeMotion(md, record, -1, input, err, line))
        return done(false, "准备失败 " + err);
    const auto name = QFileInfo(path).fileName();
    if (name == "native-modal-inspector.mxmotion") {
        RigidFlexResult mode;
        if (!input.geometry || input.geometry->flexBodies.empty()) return done(false, "缺少自动柔性体");
        const auto state = inspectNativeFlexModes(input, input.geometry->flexBodies.front().id, mode, err);
        auto& hz = mode.modalBasis.frequenciesHz;
        const double f = hz.empty() ? 0. : hz.front();
        return done(state == SolveStatus::Completed && hz.size() == 4 && f > 100. && f < 110.,
                    QString("模态=%1 一阶=%2 Hz %3").arg(hz.size()).arg(f).arg(err));
    }
    const auto duration = input.scenario.duration;
    if (group == "industry" && !qEnvironmentVariableIsSet("MX_LEGACY_FULL"))
        limitIndustryDuration(input);
    line(QString("原终时=%1 s 求解终时=%2 s 步长=%3 s")
        .arg(duration,0,'g',12).arg(input.scenario.duration,0,'g',12).arg(input.scenario.step,0,'g',12));
    RigidResult r;
    const auto state = solveNativeMotion(input, r, err);
    bool ok = state == SolveStatus::Completed && validFrames(r);
    if (name == "native-independent-beam.mxmotion" || group == "ug") ok &= !r.flexBodies.empty();
    if (group == "zip") ok &= r.frames.size() >= 2;
    if (name == "native-forces.mxmotion") {
        double mass = 0.;
        for (const auto& body : input.bodies)
            if (!body.body.fixed) mass = body.properties.massKg;
        line(QString("转子质量=%1 kg").arg(mass));
        ok &= r.frames.size() == 101 && std::abs(mass - 2.) < 1.e-3;
    }
    if (name == "rigid_results.mxmotion") {
        double angle = 0.;
        if (!r.frames.empty() && !r.frames.back().joints.empty()) angle = r.frames.back().joints.front().position;
        line(QString("终帧角度=%1°").arg(angle));
        ok &= r.frames.size() == 402 && std::abs(std::abs(angle) - 210.315) < 1.5;
    }
    return done(ok, QString("帧数=%1 末帧=%2 s 柔性体=%3 %4 %5 %6")
        .arg(r.frames.size()).arg(r.frames.empty() ? -1. : r.frames.back().seconds,0,'g',12)
        .arg(r.flexBodies.size()).arg(terminationText(r.termination),err,ok ? QString() : r.diagnostics.join(" ")));
}
} // namespace MxMotionExt
