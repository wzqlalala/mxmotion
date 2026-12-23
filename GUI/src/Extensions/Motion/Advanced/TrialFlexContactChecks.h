#pragma once

#include "NativeMotionDocument.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QAction>
#include <QMenu>
#include <QTableView>
#include <QToolButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPointer>
#include <QScrollArea>
#include <QTimer>
#include <functional>

// 只从隔离桌面的试验入口调用。切换现有面板与控件，不修改练习源文件。
namespace MxFlexTrial {

inline bool roundTrip(const QString& prefix, const MotionOcc::NativeMotionDocument& doc,
                      QString& error, const std::function<void(const QString&)>& exportFile = {})
{
    const QString folder = prefix + "-project";
    if (!QDir().mkpath(folder)) {
        error = QStringLiteral("无法创建试验目录");
        return false;
    }
    const QString file = QDir(folder).filePath("saved.motion.json");
    MotionOcc::NativeMotionDocument restored;
    if (exportFile) exportFile(file);
    else if (!writeNativeMotionDocument(file, doc, error, true)) return false;
    if (!readNativeMotionDocument(file, restored, error)) return false;
    const auto original = doc.root.value("geometryExchange").toObject();
    if (original.value("instanceOrder") == "step") {
        const auto asset = restored.root.value("geometryExchange").toObject().value("stepFile").toString();
        const auto dir = QDir(folder).canonicalPath() + '/';
        const QFileInfo cad(QDir(folder).filePath(asset));
        if (!QDir::isRelativePath(asset) || !cad.isFile() ||
            !cad.canonicalFilePath().startsWith(dir, Qt::CaseInsensitive)) {
            error = QStringLiteral("另存的工程缺少配套几何文件");
            return false;
        }
    }
    for (const auto* key : {"contacts", "autoFlexBodies", "flexibleCables", "scenarios"}) {
        if (restored.collection(key) != doc.collection(key)) {
            error = QStringLiteral("工程重开后数据不一致 · %1").arg(QString::fromLatin1(key));
            return false;
        }
    }
    return true;
}

inline void process(int ms = 60)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

inline QComboBox* visibleSampling()
{
    for (auto* w : QApplication::allWidgets())
        if (w->isVisible() && w->objectName() == QStringLiteral("MotionFlexSampling"))
            return qobject_cast<QComboBox*>(w);
    return nullptr;
}

inline bool accessible(QWidget* w)
{
    QPointer<QWidget> target = w;
    if (!target || !w->isVisible() || !w->isEnabled()) return false;
    for (QWidget* p = w->parentWidget(); p; p = p->parentWidget())
        if (auto* area = qobject_cast<QScrollArea*>(p)) {
            const auto pt = w->mapTo(area->widget(), w->rect().center());
            area->ensureVisible(pt.x(), pt.y(), 4, w->height()/2 + 6);
        }
    process();
    if (!target) return false;
    const QRect box = w->visibleRegion().boundingRect();
    return box.width() >= w->width() - 2 && box.height() >= w->height() - 2;
}

inline bool monitor(const QString& prefix, const std::function<bool(const QString&)>& snapshot,
                    const std::function<bool(QAbstractButton*)>& checkPlot, QString& problem)
{
    process(100);
    QWidget* panel = nullptr;
    for (auto* w : QApplication::allWidgets())
        if (w->objectName() == "mxMeasurementMonitor" && w->isVisible()) { panel = w; break; }
    auto* table = panel ? panel->findChild<QTableView*>("mxReadoutTable") : nullptr;
    if (!table || !table->model()) { problem = "未找到监测表"; return false; }
    auto* data = table->model();
    int row = -1;
    for (int i = 0; i < data->rowCount(); ++i) {
        const auto line = data->index(i, 2).data().toString();
        if (line.contains("最深接触点坐标") && line.endsWith("Z")) { row = i; break; }
    }
    if (row < 0) { problem = "未找到最深接触点的 Z 坐标"; return false; }
    table->setCurrentIndex(data->index(row, 2));
    table->selectRow(row);
    table->scrollTo(table->currentIndex(), QAbstractItemView::PositionAtCenter);
    process();
    if (!snapshot(prefix + "-monitor.png")) { problem = "未保存监测表"; return false; }
    auto* more = panel->findChild<QToolButton*>("mxReadoutMore");
    auto* detail = panel->findChild<QAbstractButton*>("mxReadoutDetails");
    if (!detail || !detail->isEnabled()) { problem = "详细曲线不可用"; return false; }
    for (const auto& name : {"mxMonitorSearch", "mxReadoutExport", "mxReadoutStart", "mxReadoutEnd",
                             "mxApplyReadoutRange", "mxResetReadoutRange"}) {
        auto* w = panel->findChild<QWidget*>(name);
        if (!w || !w->isVisible() || !panel->rect().contains(QRect(w->mapTo(panel, QPoint()), w->size()))) {
            problem = QStringLiteral("监测控件超出可见区域 · ") + name;
            return false;
        }
    }
    if (more && more->isVisible()) {
        auto* menu = more->menu();
        menu->popup(more->mapToGlobal(more->rect().bottomLeft()));
        process(90);
        auto* action = menu->findChild<QAction*>("mxCurrentOnlyAction");
        auto* current = panel->findChild<QCheckBox*>("mxCurrentOnly");
        const bool ok = action && current && menu->isVisible() && menu->grab().save(prefix + "-more.png");
        menu->close();
        if (!ok) { problem = "监测菜单不可用"; return false; }
        const bool initial = current->isChecked();
        action->trigger();
        if (initial == current->isChecked()) { problem = "菜单未切换当前值"; return false; }
        action->trigger();
        if (current->isChecked() != initial) { problem = "未恢复监测表"; return false; }
    } else if (!detail->isVisible()) { problem = "详细曲线入口不可见"; return false; }
    if (!checkPlot(detail)) { problem = "含分离帧的曲线未按时间分段显示"; return false; }
    return true;
}

inline bool exercise(QWidget* window, const QString& prefix, const std::function<void()>& open,
                     const std::function<void()>& close, const std::function<QJsonObject()>& current,
                     const std::function<bool(const QString&)>& capture, QString& error)
{
    const auto original = current();
    const int idA = original["actionBodyId"].toInt(-1);
    const int idB = original["baseBodyId"].toInt(-1);
    const auto mode = original["flexSampling"].toString("Balanced");
    QJsonObject report{{"width", window->width()}, {"height", window->height()},
                       {"dpr", window->devicePixelRatioF()}};
    auto record = [&](const QString& name, bool valid) {
        report[name] = valid;
        if (!valid) error += " " + name;
        return valid;
    };
    auto run = [&]() {
        open();
        process(240);
        QPointer<QComboBox> box = visibleSampling();
        if (!record("sampling", box && box->count() == 3 && box->currentData() == mode)) return;
        QWidget* panel = box->parentWidget();
        while (panel && !panel->findChild<QCheckBox*>("MotionContactFriction"))
            panel = panel->parentWidget();
        if (!record("panel", panel != nullptr)) return;
        QPointer<QCheckBox> friction = panel->findChild<QCheckBox*>("MotionContactFriction");
        QPointer<QLineEdit> speed = panel->findChild<QLineEdit*>("MotionContactSlidingSpeed");
        auto* stiffness = panel->findChild<QLineEdit*>("MotionContactStiffness");
        record("capture", capture(prefix + "-contact.png"));
        record("visible", accessible(box) && box->width() > 68 &&
               box->fontMetrics().horizontalAdvance(box->currentText()) < box->width() - 14);
        report["sampleWidth"] = box->width();
        report["panelWidth"] = panel->width();
        report["sampleFamily"] = box->font().family();
        record("enterStiffness", accessible(stiffness));
        if (!record("friction", accessible(friction) && speed)) return;
        if (!friction->isChecked()) friction->click();
        process(120);
        record("speedsVisible", accessible(speed));
        record("frictionCapture", capture(prefix + "-speeds.png"));
        if (!record("frictionEditor", !friction.isNull())) return;
        if (friction->isChecked() != original["frictionEnabled"].toBool(false)) friction->click();
        process();
        accessible(box);
        // 取消列表选择后保持之前的采样方向。
        if (!record("panelAfterFriction", !box.isNull())) return;
        box->showPopup();
        process();
        QPointer<QAbstractItemView> view = box ? box->view() : nullptr;
        if (view && view->isVisible()) {
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(view, &esc);
            process();
        }
        if (!record("popupPanel", !box.isNull())) return;
        record("cancel", view && !view->isVisible() && current()["flexSampling"].toString("Balanced") == mode);
        box->hidePopup();
        auto* root = box->parentWidget();
        QPointer<QComboBox> body;
        for (; root && !body; root = root->parentWidget())
            for (auto* option : root->findChildren<QComboBox*>())
                if (option != box && option->isVisible() && option->currentData().toInt() == idA &&
                    option->findData(idB) >= 0 && option->findData(2) >= 0) {
                    body = option;
                    break;
                }
        if (record("bodyPicker", body && idA != 2 && idB != 2)) {
            body->setCurrentIndex(body->findData(2));
            process();
            if (!record("validBodyFields", box && body)) return;
            record("changeBody", current()["actionBodyId"].toInt(-1) == 2 && !box->isHidden());
            body->setCurrentIndex(body->findData(idA));
            process();
            record("restoreBody", current()["actionBodyId"].toInt(-1) == idA);
        }
        if (!record("samplingAfterBody", !box.isNull())) return;
        const QString alt = mode == "Balanced" ? "Action" : "Balanced";
        box->setCurrentIndex(box->findData(alt));
        process();
        record("changeSampling", current()["flexSampling"].toString() == alt);
        close();
        process();
        open();
        process(200);
        box = visibleSampling();
        if (!record("readAfterClose", box && box->currentData().toString() == alt)) return;
        box->setCurrentIndex(box->findData(mode));
        process();
        const auto restored = current();
        record("restored", restored["flexSampling"].toString() == mode &&
               restored["frictionEnabled"].toBool() == original["frictionEnabled"].toBool() &&
               restored["actionBodyId"].toInt(-1) == idA && restored["baseBodyId"].toInt(-1) == idB &&
               restored["materialDamping"] == original["materialDamping"] &&
               restored["stiffness"] == original["stiffness"]);
    };
    error.clear();
    run();
    close();
    process(100);
    QFile json(prefix + "-controls.json");
    if (!json.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    json.write(QJsonDocument(report).toJson());
    return error.isEmpty();
}

} // namespace MxFlexTrial
