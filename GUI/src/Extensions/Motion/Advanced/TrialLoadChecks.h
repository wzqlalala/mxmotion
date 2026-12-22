#pragma once
#pragma execution_character_set("utf-8")
#include "TrialDesktopActions.h"
#include "TrialCaseMapping.h"
#include "TrialStructureChecks.h"
#include "TrialComparisonChecks.h"
#include "MotionPanelHub.h"
#include "NativeMotionLoadExport.h"
#include <QApplication>
#include <QFileDialog>
#include <QTreeView>
#include <QScrollArea>
#include <QTimer>
#include <QPointer>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QCheckBox>
#include <QTableWidget>
#include <QToolButton>
#include <QSpinBox>

namespace MxMotionExt::Trial {

inline bool openLoadLeaf(DesktopActions& ui,const QString& scenario) {
    for (auto* tree:QApplication::allWidgets()) {
        auto* view=qobject_cast<QTreeView*>(tree);
        if (!view || !view->isVisible() || !view->model()) continue;
        auto* model=view->model();
        std::function<QModelIndex(QModelIndex,int)> find=[&](QModelIndex parent,int depth)->QModelIndex {
            if (depth>12) return {};
            for (int r=0;r<model->rowCount(parent);++r) {
                const auto index=model->index(r,0,parent);
                if (index.data().toString()=="载荷与工况导出" && parent.data().toString().contains(scenario)) return index;
                const auto inner=find(index,depth+1);
                if (inner.isValid()) return inner;
            }
            return {};
        };
        const auto index=find({},0);
        if (!index.isValid()) continue;
        QList<QModelIndex> path;
        for (auto i=index.parent();i.isValid();i=i.parent()) path.prepend(i);
        for (const auto& i:path) view->expand(i);
        view->scrollTo(index,QAbstractItemView::PositionAtCenter);
        ui.wait(120);
        if (!ui.tap(view->viewport(),view->visualRect(index).center())) return false;
        ui.wait(180);
        return ui.visible("mxConnectionLoads")!=nullptr;
    }
    return false;
}

template<class Test>
void checkLoads(QWidget* main,const QDir& out,const QString& id,int sid,const QString& name,
                const MotionOcc::NativeMotionInput& in,const MotionOcc::RigidResult& result,Test test)
{
    QString log;
    DesktopActions ui(main,out,id+"-load",log);
    auto* hub=MotionPanelHub::instance();
    if (!hub) {test(false,id+" 载荷工作台",{});return;}
    hub->uneditAll(true);
    ui.wait(120);
    if (id=="06" || id=="01") {
        auto* button=ui.ribbon("运动结果","载荷与工况导出");
        const bool clicked=button && ui.tap(button);
        ui.wait(225);
        test(clicked && ui.visible("mxConnectionLoads"),id+" 功能区打开连接点载荷",log);
        hub->uneditAll(true);
        ui.wait(90);
    }
    const auto scenario=in.document.entity("scenarios",sid)["name"].toString();
    const bool fromTree=openLoadLeaf(ui,scenario);
    test(fromTree,id+" 模型树打开当前方案载荷",scenario);
    if (!fromTree) {
        hub->openNativeLoadExportPanel(sid);
        ui.wait(220);
    }
    auto* panel=ui.visible("mMotionLoadExportPanel");
    if (!panel) {test(false,id+" 载荷面板",{});return;}
    const auto get=[&](const char* key){return panel->findChild<QComboBox*>(key);};
    auto* mode=get("mxLoadPanelModeCombo");
    auto* chosen=get("mxLoadScenario");
    auto* frameMode=get("mxLoadFrameMode");
    auto* format=get("mxLoadExportFormatCombo");
    auto* ref=get("mxLoadPeakSource");
    auto* src=panel->findChild<QTableWidget*>("mxLoadMultiSourceTable");
    auto* preview=panel->findChild<QTableWidget*>("mxLoadPeakPreviewTable");
    auto* write=panel->findChild<QPushButton*>("mxLoadExportExecuteBtn");
    auto* frame=panel->findChild<QSpinBox*>("mxLoadSpecifiedFrameSpin");
    auto* note=panel->findChild<QLabel*>("mxLoadStatus");
    auto* all=panel->findChild<QPushButton*>("mxLoadAll");
    if (!chosen || !mode || !src || !preview || !format || !frame || !frameMode || !ref || !note || !write || !all) {
        test(false,id+" 载荷控件",{});
        return;
    }
    test(chosen->currentData().toInt()==sid && frame->minimum()==1 &&
         frame->maximum()==int(result.frames.size()) && preview->rowCount()>0 && write->isEnabled(),
         id+" 载荷方案与归档的帧范围一致",QString("%1 %2–%3").arg(chosen->currentText()).arg(frame->minimum()).arg(frame->maximum()));
    const auto show=[&](QWidget* w) {
        if (!w || !w->isVisible()) return false;
        for (auto* p=w->parentWidget();p;p=p->parentWidget()) if (auto* scroll=qobject_cast<QScrollArea*>(p)) {
            scroll->ensureWidgetVisible(w,2,2);
            ui.wait(70);
        }
        for (auto* p=w->parentWidget();p && p!=main;p=p->parentWidget()) {
            const QRect rect(w->mapTo(p,{}),w->size());
            if (!p->rect().adjusted(-1,-1,1,1).contains(rect)) {
                log+=QString("%1 %2,%3 %4x%5 in %6 %7x%8 ").arg(w->objectName()).arg(rect.x()).arg(rect.y())
                    .arg(rect.width()).arg(rect.height()).arg(p->metaObject()->className()).arg(p->width()).arg(p->height());
                return false;
            }
        }
        return true;
    };
    const auto save=[&](QAbstractButton* button,const QString& suffix,bool openExisting=false) {
        const QString path=out.filePath(id+suffix);
        if (!button || !button->isEnabled() || QFileInfo::exists(path)!=openExisting) return QByteArray{};
        const auto original=qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
        QTimer timer;
        QObject::connect(&timer,&QTimer::timeout,&timer,[&] {
            auto* file=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!file || (file->acceptMode()==QFileDialog::AcceptOpen)!=openExisting) return;
            timer.stop();
            file->setDirectory(QFileInfo(path).absolutePath());
            if (auto* field=file->findChild<QLineEdit*>("fileNameEdit")) field->setText(QFileInfo(path).fileName());
            else file->selectFile(path);
            QMetaObject::invokeMethod(file,"accept",Qt::DirectConnection);
        });
        QTimer::singleShot(5000,&timer,[&]{if (auto* w=QApplication::activeModalWidget()) w->close();});
        timer.start(105);
        const bool saved=ui.tap(button);
        timer.stop();
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs,original);
        ui.wait(190);
        QFile file(path);
        return saved && file.open(QIODevice::ReadOnly)?file.readAll():QByteArray{};
    };
    ui.wait(225);
    panel->grab().save(out.filePath(id+"-load-panel.png"));
    test(show(write) && show(all) && show(preview),id+" 来源和导出可完整显示",log);
    const bool selected=ui.tap(all);
    ui.wait(250);
    QComboBox* pair=nullptr;int cableRow=-1;
    if (name=="cable-capstan.motion.json" || name=="cable-press.motion.json" || name=="ribbon-slide.motion.json") {
        for (int i=0;i<src->rowCount();++i) {
            const auto data=src->item(i,0)->data(Qt::UserRole).toString();
            if (data!="pulleyCables" && data!="flexibleCables") continue;
            auto* side=qobject_cast<QComboBox*>(src->cellWidget(i,1));
            if (side && side->findText("两端")>=0) {pair=side;cableRow=i;break;}
        }
        const int before=preview->rowCount();
        if (pair) pair->setCurrentIndex(pair->findText("两端"));
        ui.wait(90);
        test(pair && src->isRowHidden(cableRow+1) && preview->rowCount()==before+1,
             id+" 同时选取两端并在 CSV 模式收起节点号",note->text());
    }
    const int n=preview->rowCount();
    test(selected && n>1 && ref->count()==n && write->isEnabled(),id+" 多源同时刻预览",
         QString("%1/%2 %3 %4").arg(n).arg(src->rowCount()).arg(note->text(),log));
    frameMode->setCurrentIndex(3);
    frame->setValue(frame->maximum());
    ui.wait(220);
    const auto csv=save(write,"-ends.csv");
    test(csv.count('\n')==1+int(result.frames.size())*n && csv.contains("Mx_Nmm") && csv.contains("PointX_mm"),
         id+" 归档重开后同帧导出全部受力端",QString("%1 行，%2 源 %3").arg(csv.count('\n')).arg(n).arg(log));
    if (name=="support-moment.motion.json")
        test(csv.contains("支座") && csv.contains("偏心载荷") && csv.contains("1000"),id+" 支座反力矩与偏心力同表",note->text());
    if (name=="cable-capstan.motion.json")
        test(csv.contains("滑轮 1") && csv.contains("滑轮 2"),id+" 两个轮心均可提取",note->text());
    if (name=="cable-press.motion.json")
        test(csv.contains("夹具 1"),id+" 中间夹具载荷可提取",note->text());
    if (name=="ribbon-slide.motion.json")
        test(csv.contains("扁平排线"),id+" 排线端部载荷可提取",note->text());
    format->setCurrentIndex(format->findData(int(MotionOcc::NativeLoadFormat::NastranBdf)));
    ui.wait(150);
    test(!write->isEnabled() && note->text().contains("节点"),id+" 未给结构节点时不能写卡片",note->text());
    for (int i=0;i<src->rowCount();++i)
        if (auto* node=qobject_cast<QLineEdit*>(src->cellWidget(i,2));node && node->isEnabled())
            node->setText(QString::number(501+i));
    ui.wait(175);
    if (pair) {
        auto* ni=qobject_cast<QLineEdit*>(src->cellWidget(cableRow,2));
        auto* nj=qobject_cast<QLineEdit*>(src->cellWidget(cableRow+1,2));
        if (ni && nj) {
            const auto i=ni->text(),j=nj->text();
            test(!i.isEmpty() && !j.isEmpty() && i!=j && !src->isRowHidden(cableRow+1),id+" 两端结构节点独立",note->text());
            pair->setCurrentIndex(pair->findData(int(MotionOcc::NativeLoadEnd::J)));
            ui.wait(80);
            test(ni->text()==j && src->isRowHidden(cableRow+1) && preview->rowCount()==n-1,id+" 切回 J 端沿用 J 节点号",ni->text());
            pair->setCurrentIndex(pair->findData(int(MotionOcc::NativeLoadEnd::I)));
            test(ni->text()==i,id+" 切回 I 端沿用 I 节点号",ni->text());
            pair->setCurrentIndex(pair->findText("两端"));
            src->scrollToItem(src->item(cableRow+1,0));
            ui.wait(100);
            test(ni->text()==i && nj->text()==j && preview->rowCount()==n,id+" 保留两端受力节点",note->text());
            panel->grab().save(out.filePath(id+"-joint-pair.png"));
        } else test(false,id+" 两端结构节点独立",note->text());
    }
    const auto bdf=save(write,"-cases.bdf");
    test(bdf.contains("BEGIN BULK") && bdf.count("SUBCASE ")==int(result.frames.size()) &&
         bdf.contains("ENDDATA"),id+" 每个时刻一个载荷集",note->text());
    panel->grab().save(out.filePath(id+"-load-nodes.png"));
    if (id=="06") {
        mode->setCurrentIndex(1);
        ui.wait(285);
        auto* exportCase=panel->findChild<QPushButton*>("mxExportBodyLoadCasesBtn");
        auto* caseFormat=get("mxCaseFormat");
        auto* prompt=panel->findChild<QLabel*>("mxCaseStatus");
        auto* body=get("mxCaseBody");
        if (body) body->setCurrentIndex(body->findData(1));
        test(exportCase && exportCase->isEnabled() && show(exportCase),id+" 静力工况入口",log);
        const auto mx=save(exportCase,"-body.mx");
        test(mx.contains("*subcase") && mx.contains("900001") && mx.contains("1000"),
             id+" 恒定支座力矩写入静力工况",prompt?prompt->text():QString());
        if (caseFormat) caseFormat->setCurrentIndex(1);
        const auto js=save(exportCase,"-body.json");
        test(QJsonDocument::fromJson(js).object()["cases"].toArray().size()==1,id+" 恒载只产生首帧",
             prompt?prompt->text():QString());
        panel->grab().save(out.filePath(id+"-load-cases.png"));
        MxCaseRegression::checkMapping(panel,out,id,out.filePath(id+"-body.json"),
            [&](const QString& title,bool pass,const QString& detail){test(pass,id+" "+title,detail);},
            [&](QPushButton* b){if (show(b)) ui.tap(b);},[&]{ui.wait(155);},show);
    }
    mode->setCurrentIndex(2);
    ui.wait(210);
    const auto history=save(panel->findChild<QPushButton*>("mxHistoryCsv"),"-history.csv");
    auto* historyStatus=panel->findChild<QLabel*>("mxHistoryStatus");
    test(history.count('\n')==int(result.frames.size())+1 && history.startsWith("time_s,"),id+" 全部求解通道",
         historyStatus?historyStatus->text():QString());
    mode->setCurrentIndex(0);
    ui.wait(185);
    test(preview->rowCount()==n && write->isEnabled(),id+" 切回连接点保留选择",note->text());
    hub->uneditAll(true);
    ui.wait(90);
    if (id=="06") {
        QString issue;
        const auto ok=MxCurveRegression::checkImport<MotionPostSignalAnalyzer>(&issue);
        test(ok,"试验数据原始时标、单位换算与缺测区间",issue);
    }
    if (id=="06" && qEnvironmentVariableIsSet("MX_CHECK_CLOUDS")) {
        hub->openLoadExportPanel(710031);
        ui.wait(170);
        auto* current=ui.visible("mMotionLoadExportPanel");
        auto* selected=current?current->findChild<QComboBox*>("mxLoadScenario"):nullptr;
        auto* table=current?current->findChild<QTableWidget*>("mxLoadPeakPreviewTable"):nullptr;
        auto* submit=current?current->findChild<QPushButton*>("mxLoadExportExecuteBtn"):nullptr;
        test(selected && selected->currentData().toInt()==710031 && table && !table->rowCount() &&
             submit && !submit->isEnabled(),"模型树未解算方案不回退到上一个结果",selected?selected->currentText():QString());
        hub->uneditAll(true);ui.wait(100);
        const auto path=out.filePath(id+"-body.json");
        auto* transfer=ui.ribbon("运动结果","载荷与工况导出");
    const bool imported=transfer && ui.menuItem(transfer,transfer->menu(),1,"import-menu");
    ui.wait(160);
    auto* browse=qobject_cast<QPushButton*>(ui.visible("mxLoadReceiveBrowse"));
    auto* receive=qobject_cast<QLineEdit*>(ui.visible("mxLoadReceiveFile"));
    test(imported && browse && receive && receive->text().isEmpty(),"从功能区下拉打开空白结构工况",log);
    const bool loaded=imported && !save(browse,"-body.json",true).isEmpty();
    test(loaded && receive && QFileInfo(receive->text())==QFileInfo(path),"选择刚导出的构件静力工况",log);
    ui.save("import-loaded");
        ui.wait(180);
        auto* generate=qobject_cast<QPushButton*>(ui.visible("mxLoadReceiveGenerate"));
        auto* bound=qobject_cast<QComboBox*>(ui.visible("mxLoadReceiveTarget"));
        test(bound && !bound->isEnabled() && bound->currentData().toInt()==1 && generate && generate->isEnabled(),
            "导入端只读取声明的目标体",bound?bound->currentText():QString());
        QFile good(path);
        QJsonObject document;
        if (good.open(QIODevice::ReadOnly)) document=QJsonDocument::fromJson(good.readAll()).object();
        auto badInfo=document.value("info").toObject();
        badInfo.remove("unitSystem");
        document["info"]=badInfo;
        QFile invalid(out.filePath(id+"-ambiguous.json"));
        if (invalid.open(QIODevice::WriteOnly)) {
            invalid.write(QJsonDocument(document).toJson());invalid.close();
            hub->openLoadImportPanel(invalid.fileName());
            ui.wait(140);
            generate=qobject_cast<QPushButton*>(ui.visible("mxLoadReceiveGenerate"));
            bound=qobject_cast<QComboBox*>(ui.visible("mxLoadReceiveTarget"));
            test(bound && bound->count()==0 && generate && !generate->isEnabled(),"单位缺失时清空旧绑定并停用生成",{});
        } else test(false,"生成缺单位测试文件",invalid.errorString());
        hub->uneditAll(true);ui.wait(130);
        checkReceivingNodes(test);
    }
}
} // namespace MxMotionExt::Trial
