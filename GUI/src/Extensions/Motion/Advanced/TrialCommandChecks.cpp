#pragma execution_character_set("utf-8")
#include "TrialDesktopActions.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "mMotionExprBuilderWidget.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDockWidget>
#include <QLineEdit>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QScrollArea>
#include <QToolButton>
#include <QTimer>

namespace MxMotionExt {
bool verifyTrialCommands(QWidget* window,int example,const QDir& out,QString& log){
    using Trial::DesktopActions;
    bool ok=true;
    const QString code=QString("%1").arg(example,2,10,QLatin1Char('0'));
    const auto original=measurementDocument();
    DesktopActions ui(window,out,code+"-commands",log);
    if(example==1 && qEnvironmentVariable("MX_TRIAL_CLIP")=="measurement"){
        const QList<QPair<QString,QString>> presets={{"体位移","BodyDisplacement"},{"体速度","BodyVelocity"},
            {"体加速度","BodyAcceleration"},{"关节反力","JointReaction"},{"驱动输出","DriveActuation"},
            {"距离","Distance"},{"角度","Angle"},{"元件输出","Output"},{"自定义测量","Expression"}};
        for(const auto& preset:presets) {
            auto* button=ui.ribbon("传感与控制",preset.first);
            if(!button || !ui.tap(button)){log+=" 找不到入口 "+preset.first;return false;}
            ui.wait(170);
            auto* mode=qobject_cast<QComboBox*>(ui.visible("mxMeasurementType"));
            auto* panel=mode?mode->window():nullptr;
            if(!mode || !panel || QApplication::activeModalWidget() || mode->currentData().toString()!=preset.second){
                log+=" 类型没有同步 "+preset.first;return false;
            }
            auto* editor=ui.visible("mMotionSensorPanel");
            if(!editor || editor->findChild<QLineEdit*>("mxMeasurementName") || !ui.save(preset.second) ||
               !ui.choose(editor,"取消") || measurementDocument().collection("sensors")!=original.collection("sensors")){
                log+=" 取消未恢复 "+preset.first;return false;
            }
        }
        log+=" 9 种测量入口一致，取消无残留。";
        return ui.good;
    }
    if(example==1 || example==8 || example==16 || example==20) {
        const auto button=example==1?"mxCreateCustomForce":example==8?"mxCreateAssemblyMate":
                            example==16?"mxCreatePlanarPressure":"mxCreateAerodynamic";
        auto* command=ui.ribbon(example==8?"几何":"连接与力元",button);
        if(!command || !command->menu() || command->popupMode()!=QToolButton::MenuButtonPopup){log+="找不到分栏按钮。";return false;}
        ui.settle();
        bool opened[2]{};
        const int id=example==1?4:example==8?1:example==16?5:6;
        for(int item=0;item<2;++item){
            const bool action=item?ui.menuItem(command,command->menu(),id,"menu"):ui.tap(command);
        if(example==16 || example==20){
            QElapsedTimer elapsed;elapsed.start();
            const bool pressure=example==16;
            auto* panel=ui.visible(pressure?"mxPlanarPressure":"mxAerodynamics");
            while((!panel || (pressure && !panel->property("ready").toBool())) && elapsed.elapsed()<12000){
                ui.wait(25);panel=ui.visible(pressure?"mxPlanarPressure":"mxAerodynamics");
            }
            if(panel && !QApplication::activeModalWidget()) {
                bool matching=false;
                if(pressure) {
                    auto* c=panel->findChild<QComboBox*>("mxPressureRecord");
                    matching=c && c->currentData().toInt()==(item?5:-1);
                }else{
                    auto* table=panel->findChild<QTableWidget*>("mxAeroPolar");
                    auto* mode=panel->findChild<QComboBox*>("mxAeroMode");
                    matching=table && mode && (item?mode->currentIndex()==1 && table->rowCount()==9:mode->currentIndex()==0);
                }
                ui.settle(item?1450:850);
                opened[item]=ui.save(item?"existing":"new") && matching;
                auto* cancel=panel->findChild<QPushButton*>(pressure?"mxPressureCancel":"mxAeroCancel");
                if(cancel)for(auto* a=cancel->parentWidget();a;a=a->parentWidget())
                    if(auto* scroll=qobject_cast<QScrollArea*>(a)){scroll->ensureWidgetVisible(cancel,4,8);break;}
                ui.wait(120);
                if(!cancel || !ui.tap(cancel))opened[item]=false;
            }
        }
        if(example==8){
                QElapsedTimer timer;timer.start();
                auto* panel=ui.visible("mxAssemblyOffset");
                while((!panel || !panel->property("ready").toBool()) && timer.elapsed()<8000){
                    ui.wait(30);panel=ui.visible("mxAssemblyOffset");
                }
                auto* c=panel?panel->findChild<QComboBox*>("mxMateRecord"):nullptr;
                ui.settle(item?1450:850);
                opened[item]=!QApplication::activeModalWidget() && panel && panel->isVisible() &&
                    c && c->currentIndex()==item && ui.save(item?"existing":"new");
                if(panel && !ui.tap(panel->findChild<QPushButton*>("mxMateCancel")))opened[item]=false;
            }
            if(example==1){
                auto* panel=ui.visible("mxCustomForcePanel");
                if(panel) {
                    auto* formula=panel->findChild<MechMainWindow::mMotionExprBuilderWidget*>("mxCustomFormula");
                    auto* mode=panel->findChild<QComboBox*>("mxCustomForceType");
                    ui.settle(item?1450:850);
                    opened[item]=ui.save(item?"existing":"new") && formula && mode && mode->isEnabled()!=bool(item) &&
                        (item?formula->expression().contains("S12"):formula->expression().isEmpty());
                    if(!ui.choose(panel,"取消")){MotionPanelHub::instance()->uneditAll(true);opened[item]=false;}
                }
            }
            ok=ok && action && opened[item];
            log+=QString("%1点击 %2 面板 %3。").arg(item?"下拉":"主键").arg(action).arg(opened[item]);
        }
        const auto after=measurementDocument();
        const bool same=original.collection("scalarForces")==after.collection("scalarForces") &&
                        original.collection("vectorForces")==after.collection("vectorForces") &&
                        original.root.value("assemblyOffsets")==after.root.value("assemblyOffsets");
        if(!same)log+="取消后模型发生变化。";
        ok=ok && same;
    }
    return ok && ui.good;
}
bool verifyTrialReadout(QWidget* window,int example,const QDir& out,QString& log){
    using Trial::DesktopActions;
    const QString code=QString("%1").arg(example,2,10,QLatin1Char('0'));
    DesktopActions ui(window,out,code+"-monitor",log);
    if(auto* old=ui.visible("mxMeasurementDock"))old->hide();
    auto* button=ui.ribbon("运动结果","mxOpenNumericalMonitor");
    ui.settle(750);
    if(!ui.tap(button)){log+="数值监测入口未触发。";return false;}
    ui.settle(1050);
    auto* t=qobject_cast<QTableView*>(ui.visible("mxReadoutTable"));
    auto* csv=qobject_cast<QPushButton*>(ui.visible("mxReadoutExport"));
    const bool first=t && t->model() && t->model()->rowCount()>0 && t->viewport()->height()>25 &&
            t->visualRect(t->model()->index(0,0)).height()>0;
    bool menuOk=false,shot=ui.save("table");
    auto* only=qobject_cast<QCheckBox*>(ui.visible("mxOnlyWatched"));
    auto* inlineCurve=qobject_cast<QCheckBox*>(ui.visible("mxInlineCurve"));
    auto* clock=qobject_cast<QLabel*>(ui.visible("mxReadoutClock"));
    bool focus=first && only && inlineCurve && clock;
    int total=first?t->model()->rowCount():0;
    if(focus){
        if(!only->isChecked())focus=ui.tap(only) && only->isChecked();
        if(!inlineCurve->isChecked())focus=ui.tap(inlineCurve) && inlineCurve->isChecked() && focus;
        auto* trend=ui.visible("mxReadoutTrend");
        focus=focus && trend && t->model()->rowCount()==(example==23?3:2);
        if(focus){
            auto cell=[&](int row,int col){return t->visualRect(t->model()->index(row,col)).center();};
            const int row=example==1?1:0;
            focus=ui.tap(t->viewport(),cell(row,1)) && t->currentIndex().row()==row;
            ui.settle(900);
            const auto previous=clock->text();
            if(focus && example==1){
                focus=ui.doubleTap(t->viewport(),cell(row,7));
            }else if(focus){
                ui.save("trend-before");
                const auto a=trend->property("mxPlotRect").toRectF();
                log+=QString("曲线 %1×%2，坐标 %3,%4，范围 %5×%6，").arg(trend->width()).arg(trend->height()).arg(a.x()).arg(a.y()).arg(a.width()).arg(a.height());
                focus=a.width()>=48 && a.height()>=25 && ui.tap(trend,QPoint(example==23?trend->width()/2:trend->width()*2/3,trend->height()/2));
            }
            ui.settle(1450);
            log+=QString("关注 %1 项，定位后 %2。").arg(t->model()->rowCount()).arg(clock->text());
            focus=focus && previous!=clock->text() && ui.save("curve");
            if(example==1)focus=focus && clock->text().contains("51 / 51") &&
                 std::abs(t->model()->index(row,3).data().toString().toDouble()-200.)<1.e-6;
        }
    }
    if(csv && csv->menu()){
        auto* menu=csv->menu();
        QObject scope;
        QTimer::singleShot(150,&scope,[&]{
            if(!menu->isVisible())return;
            const auto* single=menu->findChild<QAction*>("mxExportSelectedFrame");
            const auto* bends=menu->findChild<QAction*>("mxExportCableBend");
            int visible=0;
            menuOk=single && single->isVisible() && single->isEnabled() && bends && !bends->isVisible();
            for(auto* action:menu->actions()) if(action->isVisible()) {
                ++visible;
                menuOk=menuOk && menu->actionGeometry(action).width()>=menu->fontMetrics().horizontalAdvance(action->text())+26;
            }
            const int right=window->mapToGlobal(QPoint(window->width(),0)).x();
            const int edge=menu->mapToGlobal(QPoint(menu->width(),0)).x();
            log+=QString("可见项 %1，菜单与窗口右边间距 %2 px。").arg(visible).arg(right-edge);
            menuOk=menuOk && visible==4 && edge<=right;
            menuOk=ui.save("menu") && menuOk;
            ui.settle(950);
            ui.key(menu,Qt::Key_Escape);
            if(menu->isVisible())menu->close();
        });
        ui.tap(csv);
        ui.wait(150);
    }
    if(only && only->isChecked())only->setChecked(false);
    if(inlineCurve && inlineCurve->isChecked())inlineCurve->setChecked(false);
    MotionPanelHub::instance()->uneditAll(true);
    ui.wait();
    log+=QString("首次展开 %1 行，关注与曲线 %2，导出菜单 %3。").arg(total).arg(focus).arg(menuOk);
    return first && shot && menuOk && focus && ui.good;
}
}
