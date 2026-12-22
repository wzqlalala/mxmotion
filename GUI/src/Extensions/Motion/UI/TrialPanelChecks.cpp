#pragma execution_character_set("utf-8")
#include "MotionMeasurementPanels.h"
#include "MotionViewportNavigation.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include "MotionCurveTable.h"
#include "../Engine/NativePhysicalInput.h"
#include "../Engine/NativeMeasurementReplay.h"
#include <cmath>
#include "MotionPanelHub.h"
#include "MotionTrial.h"
#include "mPanelHostProvider.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QTabWidget>

namespace MxMotionExt {
namespace {
// 仅由 --trial-panels 调用，在当前进程使用 Qt 信号进行检查，不注入桌面键鼠事件。
template<class Widget>
Widget* visibleControl(const QString& name) {
    for(auto* w:QApplication::allWidgets())
        if(w->objectName()==name && w->isVisible())
            if(auto* result=qobject_cast<Widget*>(w)) return result;
    return nullptr;
}

template<class Open,class Inspect>
bool checkModal(const QString& name,Open open,Inspect inspect,QString& details) {
    QTimer timer;
    bool called=false,ok=false;
    int attempts=0;
    QObject::connect(&timer,&QTimer::timeout,[&]{
        auto* dialog=visibleControl<QDialog>(name);
        if(dialog && !called) {
            called=true;
            ok=inspect(dialog);
            if(dialog->isVisible()) dialog->reject();
        } else if(++attempts>=20) {
            if(auto* blocking=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                details+=" 阻塞窗口 "+blocking->windowTitle();
                blocking->reject();
            }
        }
    });
    timer.start(120);
    open();
    timer.stop();
    if(!called) details+=" 未打开 "+name;
    return called && ok;
}

bool verifyViewNavigation(QPushButton* edit,QWidget* main,QString& details) {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* view=vm?vm->getPreRenderWidget():nullptr;
    auto cam=view?view->getCameraController():nullptr;
    if(!view || !cam) {details+=" A04 无当前三维视口";return false;}
    const auto before=cam->getCameraState();
    const auto mode=viewNavigation();
    auto selections=[&] {
        QVector<QPersistentModelIndex> selected;
        for(auto* t:main->findChildren<QTreeView*>()) {
            if(!t->isVisible() || !t->selectionModel()) continue;
            for(const auto& i:t->selectionModel()->selectedIndexes()) selected.push_back(i);
        }
        return selected;
    };
    const auto original=selections();
    const auto draft=QStringLiteral("25[N/mm]*(100[mm]-S12)");
    setViewNavigation(ViewNavigation::MiddleChord);
    int phase=0,attempts=0;
    bool pan=false,rotation=false,zoom=false,restored=false;
    QTimer timer;
    QObject::connect(&timer,&QTimer::timeout,[&] {
        auto* d=visibleControl<QDialog>("mxMeasurementFunction");
        if(++attempts>28) {
            if(d) d->reject();
            else {QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(view,&esc);}
            return;
        }
        if(phase==0 && d) {
            auto* input=d->findChild<QPlainTextEdit*>("mxFunctionExpression");
            auto* pick=d->findChild<QPushButton*>("mxPickFunctionBody");
            if(!input || !pick || !pick->isVisible()) {d->reject();return;}
            input->setPlainText(draft);
            phase=1;
            pick->click();
        } else if(phase==1 && !d) {
            phase=2;
            auto* receiver=view->getOsgWidget();
            if(!receiver) receiver=view;
            auto send=[&](QEvent::Type type,Qt::MouseButton key,Qt::MouseButtons held,int x,int y) {
                const auto p=receiver->rect().center()+QPoint(x,y);
                QMouseEvent e(type,p,receiver->mapToGlobal(p),key,held,Qt::NoModifier);
                QApplication::sendEvent(receiver,&e);
            };
            const auto l=Qt::LeftButton,r=Qt::RightButton,m=Qt::MiddleButton,none=Qt::NoButton;
            const auto p0=cam->getCameraState();
            send(QEvent::MouseButtonPress,m,m,0,0);
            send(QEvent::MouseMove,none,m,20,20);
            const auto p1=cam->getCameraState();
            send(QEvent::MouseButtonPress,r,m|r,20,20);
            send(QEvent::MouseMove,none,m|r,60,25);
            const auto p2=cam->getCameraState();
            send(QEvent::MouseButtonRelease,r,m,60,25);
            send(QEvent::MouseButtonPress,l,m|l,60,25);
            send(QEvent::MouseButtonRelease,l,m,60,25);
            send(QEvent::MouseMove,none,m,60,-15);
            const auto p3=cam->getCameraState();
            send(QEvent::MouseButtonRelease,m,none,60,-15);
            send(QEvent::MouseButtonPress,m,m,0,0);
            send(QEvent::MouseButtonPress,l,m|l,0,0);
            send(QEvent::MouseButtonRelease,m,l,0,0);
            send(QEvent::MouseButtonRelease,l,none,0,0);
            pan=glm::length(p0.center-p1.center)+glm::length(p0.pan_offset-p1.pan_offset)>1.e-10;
            rotation=glm::length(p1.eye_dir-p2.eye_dir)>1.e-7;
            zoom=(p2.ortho_zoom>p3.ortho_zoom || p2.eye_center_distance>p3.eye_center_distance) &&
                 glm::length(p2.eye_dir-p3.eye_dir)<1.e-10;
            QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
            QApplication::sendEvent(receiver,&esc);
        } else if(phase==2 && d) {
            const auto* input=d->findChild<QPlainTextEdit*>("mxFunctionExpression");
            const auto* filter=d->findChild<QLineEdit*>("mxVariableFilter");
            restored=input && input->toPlainText()==draft && filter && filter->text().isEmpty();
            phase=3;
            d->reject();
        }
    });
    timer.start(110);
    edit->click();
    timer.stop();
    setViewNavigation(mode);
    cam->setCameraState(before);
    cam->applyStateToCamera();
    cam->update();
    view->updatePaint();
    const bool unchanged=selections()==original;
    details+=QString(" A04 平移=%1 旋转=%2 缩放=%3 拾取取消保留草稿=%4 树选择保留=%5 阶段=%6")
        .arg(pan).arg(rotation).arg(zoom).arg(restored).arg(unchanged).arg(phase);
    return phase==3 && pan && rotation && zoom && restored && unchanged;
}

// 只读取练习 01 的已接受帧。正反法向测量仅用于本地复核，不加入工程或撤销栈。
bool verifyTrialUnits(const MotionOcc::NativeMotionDocument& doc,QString& details) {
    using namespace MotionOcc;
    QString issue;
    double x=0,y=0;
    if(!parsePhysicalValue("0.01 m","mm",x,issue) || !parsePhysicalValue("10mm","mm",y,issue)
        || x!=10. || y!=10.) {details+=" A05 长度换算失败 "+issue;return false;}
    const auto& rec=MotionModelStore::instance().ensure(activeMeasurementModel());
    const auto it=rec.solvedResults.find(doc.collection("scenarios").first().toObject().value("id").toInt(-1));
    if(it==rec.solvedResults.end() || !it->second) {details+=" A05 缺少有效帧";return false;}
    const auto& r=*it->second;
    auto sensor=doc.entity("sensors",12);
    ResultChannel length,positive,negative;
    if(!replayMeasurement(doc,sensor,r,length,issue)) {details+=" A05 "+issue;return false;}
    const auto a=sensor.value("pointA");
    sensor["pointA"]=sensor.value("pointB");sensor["pointB"]=a;
    sensor["variable"]="SignedPlaneDistance";
    for(int sign:{1,-1}) {
        sensor["id"]=14+sign;
        sensor["planeNormal"]=QJsonObject{{"x",sign},{"y",0},{"z",0}};
        if(!replayMeasurement(doc,sensor,r,sign>0?positive:negative,issue)) {details+=" A05 "+issue;return false;}
    }
    if(length.values.size()!=51 || positive.values.size()!=51 || negative.values.size()!=51 ||
       !(std::abs(positive.values.back()-90.)<1.e-6)) {details+=" A05 参考长度或帧数不符";return false;}
    for(size_t i=0;i<length.values.size();++i)
        if(!(std::abs(length.values[i]-positive.values[i])<1.e-8 && std::abs(length.values[i]+negative.values[i])<1.e-8)) {
            details+=" A05 正反向投影与长度不一致";return false;
        }
    details+=" A05 0.01 m=10 mm，51 帧法向反转，末值 ±90 mm";
    if(!parsePhysicalValue("1 N·m","N·mm",x,issue) || x!=1000. ||
       parsePhysicalValue("1 N·m","N",y,issue) || issue.isEmpty() ||
       parsePhysicalValue("10mm+5N","N",y,issue) || issue.isEmpty() ||
       !parsePhysicalValue("1[N*m] / 100[mm]","N",y,issue) || !(std::abs(y-10.)<1.e-8)) {
        details+=" A06 力矩或量纲检查失败 "+issue;return false;
    }
    details+=" A06 1 N·m=1000 N·mm，100 mm 力臂得 10 N，两项量纲错误已拒绝";
    return true;
}

bool verifyTrialCurves(QWidget* owner,const QString& out,const MotionOcc::NativeMotionDocument& doc,QString& details) {
    using namespace MotionOcc;
    // 在独立表格上复用正式导入接口，防止负例覆盖用户的曲线。
    QTableWidget table(2,2,owner);
    setCurveHeaders(&table,"位移 / mm","载荷 / N");
    for(int i=0;i<2;++i) for(int j=0;j<2;++j)
        table.setItem(i,j,new QTableWidgetItem(QString::number(i*10+j)));
    auto unchanged=[&]{
        if(table.rowCount()!=2) return false;
        for(int i=0;i<2;++i) for(int j=0;j<2;++j)
            if(!table.item(i,j) || table.item(i,j)->text()!=QString::number(i*10+j)) return false;
        return true;
    };
    QString error;
    for(const auto& bad:QStringList{"1","2,1,3","1,","1,abc","0,1","-1,2"}) {
        QTimer guard;
        QObject::connect(&guard,&QTimer::timeout,[]{
            if(auto* d=visibleControl<QDialog>("mxCurveImportReview")) d->reject();
        });
        guard.start(120);
        if(importCurveText(&table,"位移[mm],载荷[N]\n0,0\n"+bad,true,error)!=0 ||
           !error.contains("第 3 行") || !unchanged()) {details+=" A11 解析错误未保留原表 "+bad+" "+error;return false;}
    }
    const QString source="位移[cm],载荷[kN]\n8,0.4\n10,0\n";
    auto review=[&](const QString& text,int invalidColumn,bool apply) {
        int count=-1;
        const bool reviewed=checkModal("mxCurveImportReview",[&]{count=importCurveText(&table,text,true,error);},[&](QDialog* d){
            auto* submit=d->findChild<QPushButton*>("mxCurveApply");
            auto* status=d->findChild<QLabel*>("mxCurveStatus");
            if(!submit || !status) return false;
            if(invalidColumn) {
                if(submit->isEnabled() || !status->text().contains(QString("第 %1 列").arg(invalidColumn))) return false;
                d->reject();
            } else if(apply) {
                if(!submit->isEnabled() || !d->grab().save(QDir(out).filePath("curve-review.png"))) return false;
                submit->click();
            } else d->reject();
            return true;
        },details);
        return reviewed && (apply?count==2:(count==0 && unchanged()));
    };
    if(!review("x[mm],y[unknown]\n0,0\n1,1",2,false) || !review("x[s],y[N]\n0,0\n1,1",1,false) ||
       !review("0,0\n1,1",1,false) || !review(source,0,false) || !review(source,0,true)) {
        details+=" A11 来源单位复核或取消后原表检查失败 "+error;return false;
    }
    QVector<double> x,y;
    if(!readCurveCells(&table,x,y,error) || x.size()!=2 || y.size()!=2 ||
        std::abs(x[0]-80.)>1.e-9 || std::abs(x[1]-100.)>1.e-9 || std::abs(y[0]-400.)>1.e-9 || y[1]!=0. ||
        !saveCurveText(&table,QDir(out).filePath("curve-converted.csv"),error)) {
        details+=" A11 cm、kN 转换或导出失败 "+error;return false;
    }
    QString expr;
    double value=0;
    for(bool hold:{true,false}) {
        if(!measuredCurveExpression(source.toUtf8(),"S12","mm",hold,expr,error) ||
           !previewPhysicalInput(expr,"N",doc,{{"S12",90.}},0.,value,error) || !(std::abs(value-200.)<1.e-7)) {
            details+=" A11 表格插值失败 "+error;return false;
        }
        const bool outside=previewPhysicalInput(expr,"N",doc,{{"S12",75.}},0.,value,error);
        if(outside!=hold || (hold && !(std::abs(value-400.)<1.e-7)) || (!hold && error.isEmpty())) {
            details+=" A11 曲线越界处理不符 "+error;return false;
        }
    }
    details+=" A11 六种异常行、未知/错误/缺失单位和取消均保留原表，cm/kN 转 mm/N，90 mm 得 200 N，越界保持及拒绝通过";
    return true;
}
}

bool verifyTrialPanels(QWidget* main,const QString& out,QString& details) {
    auto* model=activeMeasurementModel();
    if(!model || !QDir().mkpath(out)) {details+=" 当前工程或输出目录无效";return false;}
    auto save=[&](QWidget* w,const QString& file) {
        if(w && w->grab().save(QDir(out).filePath(file+".png"))) return true;
        details+=" 截图失败 "+file;
        return false;
    };
    auto* hub=MotionPanelHub::instance();
    const auto doc=measurementDocument();
    const auto sensor=doc.entity("sensors",12);
    if(sensor.value("sensorType")!="Distance") {details+=" 缺少 S12 距离测量";return false;}
    hub->openMeasurement(12);
    QApplication::processEvents();
    auto* panel=visibleControl<QWidget>("mMotionSensorPanel");
    auto* type=panel?panel->findChild<QComboBox*>("mxMeasurementType"):nullptr;
    auto* quantity=panel?panel->findChild<QComboBox*>("mxDistanceQuantity"):nullptr;
    const bool measured=type && type->currentData()=="Distance" && quantity
            && quantity->currentData().toString()==sensor.value("variable").toString()
            && save(panel,"measurement");
    details+=QString(" S12=%1").arg(quantity?quantity->currentData().toString():"?");
    if(auto* host=MechCommon::panelHostRef()) host->unEditInfoWindow();
    if(!measured) {details+=" 测量绑定检查失败";return false;}

    if(!doc.collection("scalarForces").isEmpty()) {
        if(!verifyTrialUnits(doc,details) || !verifyTrialCurves(main,out,doc,details)) return false;
        const auto row=doc.collection("scalarForces").first().toObject();
        const int id=row.value("id").toInt(-1);
        const auto orig=row.value("forceFunction").toString();
        const auto changed=QString(orig).replace("20[N/mm]","25[N/mm]");
        if(orig==changed || id<0) {details+=" 练习载荷不匹配";return false;}
        hub->openEditVectorForce(id);
        QApplication::processEvents();
        auto* edit=visibleControl<QPushButton>("mxModelFunctionEditor");
        if(!edit) {details+=" 找不到力元模型函数入口";return false;}
        if(!verifyViewNavigation(edit,main,details) ||
           measurementDocument().entity("scalarForces",id).value("forceFunction").toString()!=orig) return false;
        const bool edited=checkModal("mxMeasurementFunction",[&]{edit->click();},[&](QDialog* d){
            auto* expr=d->findChild<QPlainTextEdit*>("mxFunctionExpression");
            auto* inputs=d->findChild<QTableWidget*>("mxFunctionInputs");
            auto* calc=d->findChild<QPushButton*>("mxTryFunction");
            auto* result=d->findChild<QLabel*>("mxFunctionOutput");
            auto* axis=d->findChild<QComboBox*>("mxScanAxis");
            auto* left=d->findChild<QLineEdit*>("mxScanMinimum");
            auto* right=d->findChild<QLineEdit*>("mxScanMaximum");
            auto* scan=d->findChild<QPushButton*>("mxScanFunction");
            auto* accept=d->findChild<QPushButton*>("mxAcceptFunction");
            if(!expr || !inputs || !calc || !result || !axis || !left || !right || !scan || !accept
                || expr->toPlainText().trimmed()!=orig) {details+=" 函数回填不一致";return false;}
            auto test=[&](int load){
                for(int i=0;i<inputs->rowCount();++i) {
                    if(inputs->item(i,1)->text()!="S12") continue;
                    inputs->item(i,3)->setText("0.09m");
                    calc->click();
                    details+=" "+result->text().simplified();
                    return result->text().simplified()==QString("结果 %1 N").arg(load)
                        && save(d,QString("function-%1").arg(load));
                }
                details+=" 缺少试算输入 S12";
                return false;
            };
            if(!test(200)) return false;
            expr->setPlainText("20[N]*S12");
            if(accept->isEnabled()) {details+=" 量纲错配未被拦截";return false;}
            expr->setPlainText(changed);
            if(!test(250)) return false;
            axis->setCurrentIndex(axis->findData("S12"));
            left->setText("80mm");right->setText("120mm");scan->click();
            details+=" "+result->text().simplified();
            if(!result->text().contains("201 点试算") || !result->text().contains("500") || !save(d,"function-scan")) return false;
            left->setText("100mm");
            if(!result->text().isEmpty()){details+=" 改变扫描范围后仍保留上一次极值";return false;}
            scan->click();
            if(!result->text().contains("最大 0 N")){details+=" 扫描区间未更新 "+result->text();return false;}
            right->setText("140mm");
            if(!result->text().isEmpty())return false;
            accept->click();
            return d->result()==QDialog::Accepted;
        },details);
        auto current=[&]{return measurementDocument().entity("scalarForces",id).value("forceFunction").toString();};
        if(!edited || current()!=changed) {details+=" 函数未写入 "+current();return false;}
        if(!undoTrialEdit(model) || current()!=orig || !undoTrialEdit(model,true) || current()!=changed
            || !undoTrialEdit(model) || current()!=orig) {details+=" 函数撤销或重做不一致";return false;}
        details+=" 函数撤销、重做及恢复通过";
        return true;
    }

    const auto sc=doc.collection("scenarios").first().toObject();
    const int sid=sc.value("id").toInt(-1);
    const auto rows=sc.value("actionSequence").toArray();
    if(rows.size()!=2 || sid<0) {details+=" 动作表不匹配";return false;}
    const bool saved=checkModal("mxSequenceDialog",[&]{hub->openActionSequence(sid);},[&](QDialog* d){
        auto* table=d->findChild<QTableWidget*>("mxActionTable");
        auto* list=d->findChild<QTreeWidget*>("mxActionEvents");
        auto* target=d->findChild<QLineEdit*>("mxActionTarget");
        auto* accept=d->findChild<QPushButton*>("mxSaveSequence");
        auto* status=d->findChild<QLabel*>("mxSequenceStatus");
        if(!table || !list || !target || !accept || !status || table->rowCount()!=2
            || !d->findChild<QWidget*>("mxActionTimeline")) {details+=" 动作表控件缺失";return false;}
        table->setCurrentCell(1,0);
        details+=QString(" 动作 %1 条，事件 %2 条").arg(table->rowCount()).arg(list->topLevelItemCount());
        if(!save(d,"sequence")) return false;
        for(auto* tabs:d->findChildren<QTabWidget*>()) {
            if(tabs->indexOf(list)<0) continue;
            tabs->setCurrentWidget(list);
            if(!save(d,"sequence-events")) return false;
        }
        table->setCurrentCell(0,0);
        target->setText("10N");
        accept->click();
        if(!d->isVisible()) {details+=" 非法单位未拦截";return false;}
        auto* finish=d->findChild<QComboBox*>("mxActionFinish");
        auto* tolerance=d->findChild<QLineEdit*>("mxActionTolerance");
        auto* settle=d->findChild<QLineEdit*>("mxActionSettle");
        if(!finish || !tolerance || !settle)return false;
        finish->setCurrentIndex(finish->findData("Reached"));
        tolerance->setText("0.01mm");settle->setText("23ms");
        target->setText("0.012m");
        if(!save(d,"sequence-feedback"))return false;
        accept->click();
        if(d->result()!=QDialog::Accepted) {details+=" "+status->text();return false;}
        return true;
    },details);
    if(!saved) return false;
    auto targetValue=[&] {
        return measurementDocument().entity("scenarios",sid).value("actionSequence").toArray()
                .first().toObject().value("target").toDouble();
    };
    const auto a=measurementDocument().entity("scenarios",sid).value("actionSequence").toArray().first().toObject();
    if(a["finishMode"]!="Reached" || std::abs(a["settleTime"].toDouble()-.023)>1.e-10 ||
       targetValue()!=12 || !undoTrialEdit(model) || targetValue()!=rows.first().toObject().value("target").toDouble()) {
        details+=" 动作单位换算或撤销不一致";return false;
    }
    details+=" 动作目标单位换算、量纲检查及撤销通过";
    return true;
}
} // namespace MxMotionExt
