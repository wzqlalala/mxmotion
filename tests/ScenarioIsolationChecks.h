#pragma once
#pragma execution_character_set("utf-8")

#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QMouseEvent>
#include "TrialCaseMapping.h"

namespace MxTests {

// 三个方案共用同一运动副。改变重力和帧数可以查出预览、回放和导出各自取了哪次运行。
template<class Report,class Wait,class Save>
inline void checkScenarioIsolation(MxUi::MxMainWindow& window,MotionOcc::NativeMotionDocument d,
                                   const QDir& out,Report test,Wait wait,Save save,QTimer& guard)
{
    auto* wb=window.motionWorkbench();
    if (!wb) {test("方案切换工作台",false,{});return;}
    QString error;
    for (int i=0;i<3;++i) {
        auto row=d.entity("scenarios",0);
        row["id"]=i;
        row["name"]=QString("工况%1").arg(i);
        row["gravity"]=QJsonObject{{"x",0.},{"y",0.},{"z",-1000.*(1.+i)}};
        row["endTime"]=.05*(i+1);
        MxMotionCore::MxNextMotionBridge::upsertEntity(d,"scenarios",row);
    }
    wb->applyMotionDocumentDirect(d);
    const bool first=wb->runSolveScenario(0,&error);
    const QString a=first && wb->lastSolvedResult()?wb->lastSolvedResult()->runId:QString();
    const bool second=wb->runSolveScenario(1,&error);
    const QString b=second && wb->lastSolvedResult()?wb->lastSolvedResult()->runId:QString();
    test("方案独立求解",first && second && !a.isEmpty() && a!=b && wb->hasScenarioSolvedResult(0) &&
         wb->hasScenarioSolvedResult(1) && !wb->hasScenarioSolvedResult(2),error);
    if (a.isEmpty() || b.isEmpty()) return;
    const auto run=[&]() {return wb->lastSolvedResult()?wb->lastSolvedResult()->runId:QString();};
    const auto click=[&](QString collection,int id) {
        QTreeWidgetItem item;
        item.setData(0,MxMotionUi::kMotionTreeCollectionRole,collection);
        item.setData(0,MxMotionUi::kMotionTreeEntityIdRole,id);
        wb->handleMotionTreeItemClicked(&item);
        wait();
    };
    const auto loadPanel=[&]() -> QWidget* {
        for (auto* w:QApplication::allWidgets())
            if (w->objectName()=="mMotionLoadExportPanel" && w->isVisible()) return w;
        return nullptr;
    };
    wb->openLoadExportPanel(-1);
    wait();
    auto* panel=loadPanel();
    QComboBox* cases=nullptr;
    if (panel) {
        for (auto* box:panel->findChildren<QComboBox*>()) {
            if (box->findText("工况0")>=0 && box->findText("工况1")>=0) {cases=box;break;}
        }
    }
    auto* peaks=panel?panel->findChild<QTableWidget*>("mxLoadPeakPreviewTable"):nullptr;
    auto* submit=panel?panel->findChild<QPushButton*>("mxLoadExportExecuteBtn"):nullptr;
    auto* frame=panel?panel->findChild<QSpinBox*>("mxLoadSpecifiedFrameSpin"):nullptr;
    test("连接点载荷预览控件",panel && cases && peaks && submit && frame,{});
    if (panel && cases && peaks && submit && frame) {
        const auto set=[&](int sid){
            cases->setCurrentIndex(cases->findData(sid));
            wait();
        };
        const auto preview=[&]{
            const auto* item=peaks->rowCount()?peaks->item(0,1):nullptr;
            return item?item->text():QString();
        };
        const auto saveCsv=[&](int sid,double expected){
            const QString target=out.filePath(QString("工况%1_载荷.csv").arg(sid));
            const auto state=qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
            qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
            guard.start(4500);
            QTimer context;
            if (submit->isEnabled()) save(&context,target);
            submit->click();
            guard.start(350);
            qApp->setAttribute(Qt::AA_DontUseNativeDialogs,state);
            QFile f(target);
            if (expected<=0.) return !f.exists() && !submit->isEnabled();
            if (!f.open(QIODevice::ReadOnly)) return false;
            const auto header=QString::fromUtf8(f.readLine()).trimmed().split(',');
            const auto data=QString::fromUtf8(f.readLine()).trimmed().split(',');
            const int z=header.indexOf("Fz_N");
            bool ok=false;
            const double v=data.value(z).toDouble(&ok);
            return data.value(0).contains(QString("工况%1").arg(sid)) && ok && std::abs(std::abs(v)-expected)<1.e-7;
        };
        set(1);
        const auto initial=preview();
        const int frameB=frame->maximum();
        test("预览当前工况",!initial.isEmpty() && submit->isEnabled() && frameB==51,
             QString("峰值 %1，上限 %2").arg(initial).arg(frameB));
        test("实际写出当前工况的 4 N 载荷",saveCsv(1,4.),{});
        set(2);
        auto* src=panel->findChild<QTableWidget*>("mxLoadMultiSourceTable");
        auto* state=panel->findChild<QLabel*>("mxLoadScenarioState");
        test("未求解方案无载荷源且提示先求解",src && !src->rowCount() && state && !state->isHidden() &&
             state->text().contains("先求解") && saveCsv(2,0.),{});
        panel->grab().save(out.filePath("未求解载荷.png"));
        test("未求解的工况清空峰值并禁用导出",cases->currentData().toInt()==2 && peaks->rowCount()==0 &&
             !submit->isEnabled() && frame->maximum()==0 && run()==b,
             QString("残留 %1 行，峰值 %2，上限 %3，导出 %4").arg(peaks->rowCount()).arg(preview())
                .arg(frame->maximum()).arg(submit->isEnabled()));
        const auto path=out.filePath("未求解工况.mxmres");
        test("未求解的工况不能导出其他工况的归档",!wb->exportMotionResultArchive(path,2,&error) &&
             !QFileInfo::exists(path) && !error.isEmpty(),error);
        set(0);
        const auto other=preview();
        test("实际写出另一工况的 2 N 载荷",saveCsv(0,2.),{});
        const auto settle=[&]() {
            for (int i=0;i<8;++i) wait();
        };
        const auto visibleControl=[&](QWidget* w) {
            if (!w || !w->isVisible() || w->width()<12 || w->height()<10) return false;
            // 与用户在短屏滚动到控件的效果一致，仍检查折叠组是否裁去控件边缘。
            for (auto* p=w->parentWidget();p;p=p->parentWidget()) {
                if (auto* scroll=qobject_cast<QScrollArea*>(p)) {
                    scroll->ensureWidgetVisible(w,2,2);
                    wait();
                }
                if (p==panel) break;
            }
            for (auto* p=w->parentWidget();p && p!=panel;p=p->parentWidget()) {
                const QRect rect(w->mapTo(p,QPoint{}),w->size());
                if (!p->rect().adjusted(-1,-1,1,1).contains(rect)) {
                    QFile f(out.filePath("面板尺寸.txt"));
                    if (f.open(QIODevice::Append)) {
                        QTextStream stream(&f);
                        stream<<w->objectName()<<" "<<rect.x()<<","<<rect.y()<<" "<<rect.width()<<"x"<<rect.height()
                              <<" in "<<p->metaObject()->className()<<" "<<p->objectName()<<" "<<p->width()<<"x"<<p->height()<<'\n';
                    }
                    return false;
                }
            }
            return true;
        };
        settle();
        panel->grab().save(out.filePath("已求解载荷.png"));
        auto* all=panel->findChild<QPushButton*>("mxLoadAll");
        auto* clear=panel->findChild<QPushButton*>("mxLoadClear");
        auto* mode=panel->findChild<QComboBox*>("mxLoadFrameMode");
        auto* reference=panel->findChild<QComboBox*>("mxLoadPeakSource");
        auto* format=panel->findChild<QComboBox*>("mxLoadExportFormatCombo");
        auto* follow=panel->findChild<QCheckBox*>("mxLoadTransfer");
        auto* label=panel->findChild<QLabel*>("mxLoadFrameTime");
        auto* info=panel->findChild<QLabel*>("mxLoadStatus");
        test("导出后按钮、状态和来源工具完整显示",visibleControl(submit) && visibleControl(info) &&
             visibleControl(all) && visibleControl(clear) && visibleControl(peaks),
             QString("宽 %1，高 %2").arg(panel->width()).arg(panel->height()));
        auto* page=panel->findChild<QComboBox*>("mxLoadPanelModeCombo");
        auto* caseBody=panel->findChild<QComboBox*>("mxCaseBody");
        auto* caseFormat=panel->findChild<QComboBox*>("mxCaseFormat");
        auto* tolerance=panel->findChild<QLineEdit*>("mxCaseTolerance");
        auto* caseExport=panel->findChild<QPushButton*>("mxExportBodyLoadCasesBtn");
        auto* history=panel->findChild<QPushButton*>("mxHistoryCsv");
        auto* note=panel->findChild<QLabel*>("mxCaseStatus");
        if (page && caseExport && tolerance && note && caseBody && caseFormat && history) {
            page->setCurrentIndex(1);
            settle();
            test("构件工况默认选中运动体且保留方案选择",visibleControl(cases) && visibleControl(caseBody) &&
                 caseBody->currentData().toInt()==1 && caseExport->isEnabled(),caseBody->currentText()+" "+note->text());
            set(2);settle();
            test("未求解方案清空构件工况",!caseExport->isEnabled() && !caseBody->count() &&
                 note->text().contains("求解") && run()==b,note->text());
            page->setCurrentIndex(2);settle();
            test("未求解方案禁用全通道导出",visibleControl(history) && !history->isEnabled(),{});
            set(0);settle();
            guard.start(5500);
            const auto tap=[&](QPushButton* button) {
                if (!visibleControl(button)) return;
                // 每次文件选择都有独立时限。不能让前一次对话框的剩余时间提前关闭本次选择。
                guard.start(5500);
                const auto point=button->rect().center();
                const auto screen=button->mapToGlobal(point);
                if (QApplication::widgetAt(screen)!=button && !button->visibleRegion().contains(point)) return;
                const auto view=button->mapTo(button->window(),point);
                for (bool down:{true,false}) {
                    QMouseEvent event(down?QEvent::MouseButtonPress:QEvent::MouseButtonRelease,point,view,screen,
                                      Qt::LeftButton,down?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                    QApplication::sendEvent(button,&event);
                }
            };
            const auto bytes=MxCaseRegression::fileDialog(history,out.filePath("工况0-全部.csv"),true,tap);
            test("归档中的全部通道仍取方案 A 的 26 帧",bytes.count('\n')==27 && bytes.startsWith("time_s,") &&
                 run()==b,QString::number(bytes.count('\n')));
            page->setCurrentIndex(1);settle();
            caseFormat->setCurrentIndex(1);
            tolerance->setText("-2 ms");
            caseExport->click();
            test("负合并容差不静默置零",note->text().contains("非负"),note->text());
            tolerance->setText("1 mm");
            caseExport->click();
            test("长度不能作为时间容差",note->text().contains("时间"),note->text());
            tolerance->setText("0.002 ms");
            settle();
            panel->grab().save(out.filePath("构件工况.png"));
            const auto path=out.filePath("工况0-构件.json");
            const auto json=MxCaseRegression::fileDialog(caseExport,path,true,tap);
            const auto doc=QJsonDocument::fromJson(json).object();
            const auto source=doc["info"].toObject()["source"].toObject();
            const auto saved=doc["cases"].toArray();
            const auto load=saved.isEmpty()?QJsonObject():saved.first().toObject()["loads"].toArray().at(0).toObject();
            test("工况文件取所选方案的原始反力与时间单位",saved.size()==1 && source["scenarioId"].toInt(-1)==0 &&
                 source["runId"].toString()==a && std::abs(source["mergeTolerance"].toDouble()-2.e-6)<1.e-13 &&
                 std::abs(std::abs(load["components"].toObject()["FZ"].toDouble())-2.)<1.e-6 && run()==b &&
                 visibleControl(caseExport),note->text());
            if (!json.isEmpty()) MxCaseRegression::checkMapping(panel,out,"case-A",path,test,tap,settle,visibleControl);
            page->setCurrentIndex(0);settle();
            guard.start(350);
        } else test("构件工况与全通道入口",false,{});
        if (all && clear && src && mode && reference && format && label && follow) {
            all->click();
            settle();
            test("多个载荷源显示选峰参考",reference->count()>=2 && visibleControl(reference) && submit->isEnabled(),
                 QString("源 %1，预览 %2").arg(reference->count()).arg(peaks->rowCount()));
            mode->setCurrentIndex(2);
            frame->setValue(26);
            settle();
            test("指定末帧同步预览",label->text().contains("0.05 s") && visibleControl(frame) &&
                 !reference->isVisible() && submit->isEnabled(),label->text());
            mode->setCurrentIndex(3);
            format->setCurrentIndex(format->findData(int(MotionOcc::NativeLoadFormat::AbaqusInp)));
            settle();
            test("结构卡片须填写实际节点号",!submit->isEnabled() && peaks->rowCount()>=2 &&
                 info && info->text().contains("节点"),info?info->text():QString());
            for (int i=0;i<src->rowCount();++i) {
                auto* line=qobject_cast<QLineEdit*>(src->cellWidget(i,2));
                if (line && line->isEnabled()) line->setText(QString::number(501+i));
            }
            settle();
            panel->grab().save(out.filePath("多源同步导出.png"));
            test("节点号分列显示，导出按钮可用",!src->isColumnHidden(2) && submit->isEnabled() &&
                 visibleControl(submit) && visibleControl(peaks),info?info->text():QString());
            if (submit->isEnabled()) {
                const auto path=out.filePath("多源载荷.inp");
                const auto state=qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
                qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
                QTimer context;
                guard.start(4500);
                save(&context,path);
                submit->click();
                guard.start(350);
                qApp->setAttribute(Qt::AA_DontUseNativeDialogs,state);
                QFile data(path);
                QByteArray contents;
                if (data.open(QIODevice::ReadOnly)) contents=data.readAll();
                test("界面写出 26 个独立静力步和各自的受力端",contents.count("*CLOAD, OP=NEW")==26 &&
                     contents.count("*END STEP")==26 && contents.count("501, 1, ")==26 &&
                     contents.count("502, 1, ")==26 && contents.count("503, 1, ")==26,
                     QString("共 %1 步").arg(contents.count("*END STEP")));
            }
            follow->click();
            settle();
            auto* body=panel->findChild<QComboBox*>("mxLoadTargetBody");
            if (body && body->count()>1) body->setCurrentIndex(1);
            settle();
            panel->grab().save(out.filePath("随动目标点.png"));
            test("随动选择与多源预览不互相遮挡",body && body->count()>1 && visibleControl(body) && visibleControl(peaks) &&
                 visibleControl(submit) && submit->isEnabled(),info?info->text():QString());
            panel->grab().save(out.filePath("随动结果.png"));
            follow->click();
            clear->click();
            format->setCurrentIndex(format->findData(int(MotionOcc::NativeLoadFormat::Csv)));
            mode->setCurrentIndex(0);
            src->item(0,0)->setCheckState(Qt::Checked);
        }
        test("切回工况后恢复相应载荷，当前回放保持不变",!other.isEmpty() && initial!=other &&
             frame->maximum()==26 && submit->isEnabled() && run()==b,
             QString("峰值 %1 / %2，上限 %3").arg(initial,other).arg(frame->maximum()));
        set(1);
        test("往返预览不改变当前方案",preview()==initial && frame->maximum()==frameB &&
             wb->activeScenarioId()==1 && run()==b,{});
        if (src && src->rowCount()) {
            src->item(0,0)->setCheckState(Qt::Unchecked);
            set(0);
            const bool selectedA=submit->isEnabled();
            set(1);
            test("工况切换分别保留载荷源勾选和清空状态",selectedA && !submit->isEnabled() && peaks->rowCount()==0,{});
        }
    }
    const QStringList buttons{"MxSim 接口","INP 载荷","CDB 载荷","BDF 载荷","导入网格建柔"};
    const auto formats=std::array<MotionOcc::NativeLoadFormat,4>{MotionOcc::NativeLoadFormat::MxSimMx,
        MotionOcc::NativeLoadFormat::AbaqusInp,MotionOcc::NativeLoadFormat::AnsysCdb,MotionOcc::NativeLoadFormat::NastranBdf};
    for (int i=0;i<buttons.size();++i) {
        QToolButton* btn=nullptr;
        for (auto* w:window.findChildren<QToolButton*>()) {
            if (w->text().simplified().remove(' ')==QString(buttons[i]).remove(' ')) {btn=w;break;}
        }
        if (btn) btn->click();
        for (int k=0;k<5;++k) wait();
        auto* p=loadPanel();
        auto* mode=p?p->findChild<QComboBox*>("mxLoadPanelModeCombo"):nullptr;
        auto* file=p?p->findChild<QComboBox*>("mxLoadExportFormatCombo"):nullptr;
        auto* importButton=p?p->findChild<QPushButton*>("mxImportFeMeshExecuteBtn"):nullptr;
        if (i==4 && p) {
            auto* browser=p->findChild<QPushButton*>("mxImportFeBrowse");
            p->grab().save(out.filePath("四面体导入.png"));
            test("四面体网格浏览按钮在行内",browser && browser->isVisible() && browser->parentWidget()->rect().contains(browser->geometry()),{});
        }
        test("功能区 "+buttons[i]+" 对应面板与格式",btn && mode && file && (i==4?
              (mode->currentIndex()==3 && importButton && importButton->isVisible()):
              (mode->currentIndex()==0 && file->currentData().toInt()==int(formats[i]))),
              QString("入口 %1 / %2 / %3").arg(btn?"已找到":"未找到",mode?mode->currentText():"",file?file->currentText():""));
    }
    click("scenarios",0);
    click("__post_export__",0);
    test("先选已求解方案再进入导出时恢复原运行",run()==a && wb->lastPreparedInput() &&
         wb->lastPreparedInput()->scenario.id==0 && wb->activeScenarioId()==0,run());
    wb->activateScenarioResult(1);
    click("scenarios",0);
    click("__post_animation__",0);
    test("先选已求解方案再进入回放时恢复原运行",run()==a && wb->activeScenarioId()==0,run());
    wb->activateScenarioResult(1);
    click("scenarios",0);
    click("__post_curves__",0);
    test("先选已求解方案再进入曲线时恢复原运行",run()==a && wb->activeScenarioId()==0,run());
    wb->activateScenarioResult(1);
    click("scenarios",2);
    test("切换到未求解方案后清除当前运行",run().isEmpty() && wb->activeScenarioId()==2 && !wb->lastPreparedInput(),run());
    click("__post_animation__",1);
    test("从未求解方案返回其他结果",run()==b && wb->activeScenarioId()==1,run());
    click("__post_export__",2);
    test("未求解方案的结果叶节点不能打开另一工况的载荷",!loadPanel() && run()==b,run());
    error.clear();
    const bool again=wb->runSolveScenario(0,&error);
    const auto current=run();
    test("重复求解保留上次运行",again && !current.isEmpty() && current!=a && wb->savedRunCount()>=3,error);
    const bool acceptedMissing=wb->ensureScenarioResult(0,"missing");
    test("未知运行不跳到同方案的其他结果",!acceptedMissing && run()==current,run());
    const bool activatedOld=wb->ensureScenarioResult(0,a);
    test("历史事件精确跳转到对应运行",activatedOld && run()==a &&
         wb->activeScenarioId()==0 && wb->lastPreparedInput() && wb->lastPreparedInput()->scenario.id==0,run());
    test("拒绝同一运行跨方案定位",!wb->ensureScenarioResult(1,a) && run()==a,run());
    const bool activatedNew=wb->ensureScenarioResult(0,current);
    test("返回同一方案的新运行",activatedNew && run()==current,run());
}
} // namespace MxTests
