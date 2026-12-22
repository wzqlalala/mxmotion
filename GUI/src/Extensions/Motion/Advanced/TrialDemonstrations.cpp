#pragma execution_character_set("utf-8")
#include "TrialDesktopActions.h"
#include "TrialPanels.h"
#include "mPointPickerWidget.h"
#include "mDirectionSelectorWidget.h"
#include "mPickWidgetController.h"
#include <QScrollArea>
#include "TrialVehicleView.h"
#include "MotionTrial.h"
#include "MotionSolverController.h"
#include "MotionWorkbenchSignals.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "MotionModelStore.h"
#include "mMotionAnimationPanel.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/CCSMPreRender.h"
#include <QApplication>
#include <QListWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QSlider>
#include <QStyleOptionSlider>
#include <QStyle>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QPlainTextEdit>
#include <QKeyEvent>
#include <QTreeWidget>
#include <QTableWidget>
#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QMenu>
#include <QJsonDocument>
#include <QPointer>
#include <QFileDialog>
#include <QTemporaryDir>
#include <QStorageInfo>
#include <QFile>
#include <QUrl>
#include <QDockWidget>
#include "TrialCurveActions.h"
#include "TrialFlexActions.h"
#include "TrialCylinderActions.h"
#include "TrialSurfaceActions.h"
#include <QToolButton>
#include <QAction>

namespace MxMotionExt {
namespace {
using Trial::DesktopActions;
using namespace MotionOcc;

// 在真实点击打开的模态窗口内继续操作，窗口尚未出现时不触发下一步。
bool dialogAction(DesktopActions& ui,std::function<bool()> launch,
                  std::function<bool(QDialog*)> action) {
    QPointer<QWidget> parent=QApplication::activeModalWidget();
    QTimer scan;
    bool acted=false,ok=false;
    QObject::connect(&scan,&QTimer::timeout,&scan,[&]{
        QPointer<QDialog> dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog || dialog==parent || !dialog->isVisible())return;
        scan.stop();
        ui.wait(130);
        if(!dialog || !dialog->isVisible())return;
        acted=true;
        ok=action(dialog);
        if(dialog && dialog->isVisible() && !ui.closeDialog(dialog))ok=false;
    });
    scan.start(80);
    const auto clicked=launch();
    ui.wait(80);
    scan.stop();
    return clicked && acted && ok;
}
bool tab(DesktopActions& ui,QTabWidget* tabs,int index) {
    return tabs && tabs->isVisible() && index>=0 && index<tabs->count() &&
        ui.tap(tabs->tabBar(),tabs->tabBar()->tabRect(index).center()) && tabs->currentIndex()==index;
}
bool selectCombo(DesktopActions& ui,QComboBox* box,int id) {
    if(!box || !box->isVisible() || id<0 || id>=box->count())return false;
    if(box->currentIndex()==id)return true;
    if(!ui.tap(box,{box->width()-11,box->height()/2}))return false;
    auto* list=box->view();
    const auto item=box->model()->index(id,box->modelColumn(),box->rootModelIndex());
    const bool open=list && list->isVisible();
    if(open && !list->viewport()->rect().intersects(list->visualRect(item))){
        list->scrollTo(item,QAbstractItemView::EnsureVisible);
        ui.wait(80);
    }
    // 下拉项的布局宽度可能超过弹出窗口。只在实际可见且命中目标行的位置点击。
    const auto rect=open?list->visualRect(item).intersected(list->viewport()->rect()):QRect();
    const auto pos=open?list->viewport()->mapToGlobal(rect.center()):QPoint();
    const bool good=!rect.isEmpty() && list->indexAt(rect.center())==item && ui.tap(list->viewport(),rect.center());
    if(!good || box->currentIndex()!=id){
        const auto origin=box->mapToGlobal(box->rect().center());
        ui.log+=QString(" 下拉 %1，可用 %2，控件中心 (%3, %4)，目标 (%5, %6)，行宽 %7，高 %8。")
            .arg(open).arg(box->isEnabled()).arg(origin.x()).arg(origin.y()).arg(pos.x()).arg(pos.y())
            .arg(rect.width()).arg(rect.height());
        ui.save("combo-"+box->objectName());
    }
    if(list && list->isVisible())ui.key(list,Qt::Key_Escape);
    if(!good || box->currentIndex()!=id){
        ui.log+=QString(" %1 目标行 %2，当前行 %3，点击 %4。")
            .arg(box->objectName()).arg(id+1).arg(box->currentIndex()+1).arg(good);
        return false;
    }
    return true;
}
bool tableRow(DesktopActions& ui,QTableView* table,int index,int column=0) {
    if(!table || !table->model() || index>=table->model()->rowCount())return false;
    auto row=table->model()->index(index,column);
    return ui.tap(table->viewport(),table->visualRect(row).center()) && table->currentIndex().row()==index;
}
bool observe(DesktopActions& ui,const QString& tag,int ms=1200) {
    ui.settle(ms);return ui.save(tag);
}
bool reveal(DesktopActions& ui,QWidget* w){
    if(!w)return false;
    for(auto* parent=w->parentWidget();parent;parent=parent->parentWidget())
        if(auto* scroll=qobject_cast<QScrollArea*>(parent))scroll->ensureWidgetVisible(w,6,12);
    ui.wait(100);
    return w->isVisible() && !w->visibleRegion().isEmpty();
}
bool vehicleAction(DesktopActions& ui,std::function<bool()> launch,std::function<bool(QWidget*)> inspect){
    if(!launch())return false;
    ui.wait(240);
    QPointer<QWidget> panel=ui.visible("mxVehicleProperties");
    if(!panel || QApplication::activeModalWidget())return false;
    const bool ok=inspect(panel);
    if(panel && panel->isVisible()){
        auto* cancel=panel->findChild<QPushButton*>("mxVehicleCancel");
        if(!reveal(ui,cancel) || !ui.tap(cancel))return false;
    }
    ui.wait(120);
    return ok && !ui.visible("mxVehicleProperties");
}
QModelIndex findTreeEntry(QAbstractItemModel* model,const QModelIndex& parent,const QString& label,int depth=0) {
    if(!model || depth>9)return {};
    for(int r=0,n=model->rowCount(parent);r<n;++r){
        const auto item=model->index(r,0,parent);
        if(!item.isValid())continue;
        if(item.data().toString()==label)return item;
        if(!model->hasChildren(item))continue;
        auto next=findTreeEntry(model,item,label,depth+1);
        if(next.isValid())return next;
    }
    return {};
}
bool verifyVehicleTree(QWidget* main,int caseId,const QDir& out,QString& notes,bool createOnly=false) {
    DesktopActions ui(main,out,QString::number(caseId).rightJustified(2,'0')+(createOnly?"-road-create":"-vehicle-tree"),notes);
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* pre=vm?vm->getPreRenderWidget():nullptr;
    auto* model=activeMeasurementModel();
    if(!pre || !model)return false;
    const auto entities=[](const NativeMotionDocument& doc){
        return doc.root.value("pluginExtensions").toObject()["vehicle"].toObject()["entities"].toArray();
    };
    const auto entry=[&](int id){
        for(auto row:entities(measurementDocument()))if(row.toObject()["id"].toInt()==id)return row.toObject();
        return QJsonObject();
    };
    auto locate=[&](const QString& label,QTreeView** found=nullptr){
        for(auto* view:main->findChildren<QTreeView*>()){
            if(!view->isVisible() || !view->model())continue;
            const auto idx=findTreeEntry(view->model(),{},label);
            if(idx.isValid()){
                if(found)*found=view;
                return idx;
            }
        }
        return QModelIndex();
    };
    auto before=entities(measurementDocument());
    const int initial=pre->property("mxSavedRoads").toInt();
    const int wheels=pre->property("mxSavedWheels").toInt();
    const auto count=[&](){return pre->property("mxSavedRoads").toInt();};
    auto* button=ui.ribbon("车辆","道面模型");
    if(!button || !ui.tap(button))return false;
    auto* panel=ui.visible("mxVehicleProperties");
    auto* accept=panel?panel->findChild<QPushButton*>("mxVehicleOk"):nullptr;
    if(!panel || !accept || !observe(ui,"plane",650))return false;
    if(createOnly || caseId==14){
        auto* kind=panel->findChild<QComboBox*>("mxRoadType");
        auto* h=panel->findChild<QLineEdit*>("mxRoadHeight");
        if(!kind || !reveal(ui,kind) || !selectCombo(ui,kind,kind->findData("Sine")) ||
           !h || !reveal(ui,h) || !ui.replaceText(h,"5 cm"))return false;
        ui.key(h,Qt::Key_Tab);ui.wait(210);
        if(h->text().toDouble()!=50. || !observe(ui,"profile",1150))return false;
    }
    if(!reveal(ui,accept) || !ui.tap(accept) || !observe(ui,"created",1450))return false;
    auto after=entities(measurementDocument());int id=-1;
    QSet<int> old;
    for(auto r:before)old.insert(r.toObject()["id"].toInt());
    for(auto r:after)if(!old.contains(r.toObject()["id"].toInt()))id=r.toObject()["id"].toInt();
    notes+=QString(" 道面 %1→%2，轮胎 %3，新增 #%4。").arg(initial).arg(count()).arg(wheels).arg(id);
    if(id<0 || after.size()!=before.size()+1 || count()!=initial+1 || pre->property("mxSavedRoadNodes").toInt()<4 ||
       ui.visible("mxVehicleProperties")){notes+=pre->property("mxVehicleDisplayIssue").toString();return false;}
    const auto name=entry(id)["name"].toString();
    QTreeView* tree=nullptr;
    auto idx=locate(name,&tree);
    if(name.isEmpty() || !tree || !idx.isValid()){notes+=" 模型树找不到"+name;return false;}
    if(!createOnly){
        for(auto parent=idx.parent();parent.isValid();parent=parent.parent())tree->expand(parent);
        tree->scrollTo(idx);ui.wait(120);
    }
    idx=locate(name,&tree);
    const auto itemRect=tree->visualRect(idx).intersected(tree->viewport()->rect());
    const QPoint target(itemRect.left()+std::min(55,itemRect.width()/2),itemRect.center().y());
    if(itemRect.isEmpty() || !ui.tap(tree->viewport(),target)){
        notes+=QString(" 无法点选新道面。树行 %1、%2，范围 %3 × %4。").arg(itemRect.x()).arg(itemRect.y()).arg(itemRect.width()).arg(itemRect.height());return false;
    }
    if(!observe(ui,"road-visible",1150))return false;
    if(pre->property("mxVehicleHighlights").toInt()!=1){
        notes+=QString(" 未高亮。已选 %1，当前项 %2，行 %3。").arg(tree->selectionModel()->selectedRows().size()).arg(tree->currentIndex().data().toString()).arg(idx.row());return false;
    }
    const auto changed=QString("跑道试验段");
    if(tree->currentIndex()!=idx){notes+=" 新道面没有选中。";return false;}
    ui.key(tree,Qt::Key_F2);ui.wait(170);
    QLineEdit* label=nullptr;
    for(auto* input:tree->viewport()->findChildren<QLineEdit*>())
        if(input->isVisible() && input->text()==name){label=input;break;}
    if(!label || !ui.replaceText(label,changed)){notes+=" 道面 F2 改名失败。";return false;}
    ui.save("rename-input");ui.key(label,Qt::Key_Return);
    ui.wait(480);
    if(entry(id)["name"].toString()!=changed || !locate(changed).isValid() || !observe(ui,"renamed",360))return false;
    if(createOnly)return observe(ui,"done",1250) && ui.good;
    Trial::setVehicleVisible(model->getModelDataID(),id,false);ui.wait(370);
    if(count()!=initial || Trial::vehicleVisible(measurementDocument(),id) || !observe(ui,"hidden",400))return false;
    const auto step=[&](bool redo=false){const auto ok=undoTrialEdit(model,redo);ui.wait(380);return ok;};
    if(!step() || count()!=initial+1 || !step() || entry(id)["name"].toString()!=name || !step() || count()!=initial ||
       entities(measurementDocument())!=before || !step(true) || !step(true) || entry(id)["name"].toString()!=changed){
        notes+=" 道面撤销或重做失败。";return false;
    }
    if(caseId==14){
        const auto tire=entry(1),road=entry(2);
        const auto roadIndex=locate(road["name"].toString(),&tree);
        if(wheels<1 || !roadIndex.isValid() || !tree->model()->setData(roadIndex,"起降试验道",Qt::EditRole))return false;
        ui.wait(500);
        if(entry(1)!=tire || entry(2)["name"]!="起降试验道" || !locate("起降试验道").isValid())return false;
        const bool opened=vehicleAction(ui,[&]{
            auto* b=ui.ribbon("车辆","轮胎模型");return b && ui.menuItem(b,b->menu(),1,"road-ref");
        },[&](QWidget* panel){
            for(auto* c:panel->findChildren<QComboBox*>())
                if(c->currentText()=="起降试验道" && c->currentData().toInt()==2)return observe(ui,"linked",500);
            return false;
        });
        if(!opened){notes+=" 轮胎未沿用道面引用。";return false;}
        if(!step())return false;
    }
    const auto tmp=out.absoluteFilePath("road-roundtrip.motion.json");
    auto current=measurementDocument();NativeMotionDocument saved;QString issue;
    if(!writeNativeMotionDocument(tmp,current,issue) || !readNativeMotionDocument(tmp,saved,issue) ||
       entities(saved)!=entities(current)){notes+=" 保存、重读失败。"+issue;return false;}
    if(!step() || !step() || entities(measurementDocument())!=before || count()!=initial)return false;
    notes+=" 模型树改名、显示隐藏、撤销重做、文件回读通过。";
    return ui.good;
}
bool tireCommands(QWidget* main,const QDir& out,QString& notes) {
    DesktopActions ui(main,out,"14-tire",notes);
    auto saved=measurementDocument().root.value("pluginExtensions");
    for(bool road:{false,true}) {
        auto* command=ui.ribbon("车辆",road?"道面模型":"轮胎模型");
        if(!command || !command->menu()){notes+="未找到车辆页入口。";return false;}
        ui.settle(600);
        for(bool edit:{false,true}){
            const auto name=QString(road?"road":"tire")+(edit?"-edit":"-new");
            const auto ready=vehicleAction(ui,[&]{
                return edit?ui.menuItem(command,command->menu(),road?2:1,name+"-list"):ui.tap(command);
            },[&](QWidget* dialog){
                const auto fields=dialog->findChildren<MechMainWindow::mDirectionSelectorWidget*>();
                const auto points=dialog->findChildren<MechMainWindow::mPointPickerWidget*>();
                const bool populated=dialog->property("entityId").toInt()==(road?2:1);
                const bool standard=fields.size()==2 && points.size()==1 &&
                    !dialog->findChild<QLineEdit*>(road?"mxVehRoadNameEdit":"mxVehTireNameEdit");
                notes+=QString(" 公共拾取 %1/%2，面板宽 %3。").arg(points.size()).arg(fields.size()).arg(dialog->width());
                if(!standard)return false;
                auto* options=dialog->findChild<QComboBox*>(road?"mxRoadType":"mxTireModelType");
                const bool mode=options && options->currentData().toString()==(road?"Plane":"Linear");
                return observe(ui,name,edit?1600:750) && populated==edit && (!edit || mode);
            });
            if(!ready || saved!=measurementDocument().root.value("pluginExtensions")){
                notes+="检查失败 "+name;return false;
            }
        }
    }
    return ui.good;
}
bool assemblyGap(QWidget* main,const QDir& out,QString& notes) {
    DesktopActions ui(main,out,"08-mate",notes);
    auto* button=ui.ribbon("几何","mxCreateAssemblyMate");
    if(!button || !button->menu())return false;
    ui.settle(950);
    const auto distance=[]{
        return measurementDocument().root.value("assemblyOffsets").toArray().at(0).toObject()["value"].toDouble();
    };
    const auto initial=distance();
    const auto openMate=[&](const QString& key)->QWidget*{
        if(!ui.menuItem(button,button->menu(),1,key))return nullptr;
        QElapsedTimer t;t.start();
        while(t.elapsed()<10000){
            auto* p=ui.visible("mxAssemblyOffset");
            if(p && p->property("ready").toBool())return p;
            ui.wait(40);
        }
        return nullptr;
    };
    QPointer<QWidget> p=openMate("choose");
    auto* offset=p?p->findChild<QLineEdit*>("mxMateOffset"):nullptr;
    if(!offset || !offset->isVisible() || offset->text().toDouble()!=6. || !observe(ui,"initial"))return false;
    if(!ui.replaceText(offset,"1.2 cm") || !observe(ui,"input",950))return false;
    if(!ui.tap(p->findChild<QPushButton*>("mxMateOk")) || !observe(ui,"applied",1300))return false;
    const auto applied=distance();
    notes+=QString("轴向配合 %1 → %2 mm。").arg(initial).arg(applied);
    p=openMate("review");
    offset=p?p->findChild<QLineEdit*>("mxMateOffset"):nullptr;
    const bool reopened=offset && offset->isVisible() && offset->text().toDouble()==12. && observe(ui,"reopened",1550)
        && ui.tap(p->findChild<QPushButton*>("mxMateCancel"));
    ui.settle();
    return initial==6. && applied==12. && reopened && distance()==12. && ui.good;
}
bool tireBench(QWidget* main,const QDir& out,QString& notes) {
    DesktopActions ui(main,out,"14-bench",notes);
    auto* bench=ui.ribbon("车辆","单轮试验台");
    ui.settle();
    const QString file="compression-120.csv";
    const QDir source(trialFolder());
    // 录像使用临时数据目录，只陈列随练习分发的标定曲线。
    const QString root=ui.isRecording()?QStorageInfo(source.absolutePath()).rootPath():QDir::tempPath();
    QTemporaryDir work(QDir(root).filePath("MxSim.Motion-XXXXXX"));
    if(!work.isValid())return false;
    const QDir base(work.filePath("轮胎试验数据"));
    const auto abs=base.absoluteFilePath(file);
    if(!QDir().mkpath(base.path()) || !QFile::copy(source.absoluteFilePath(file),abs))return false;
    const bool previous=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto folder=QDir::currentPath();
    QDir::setCurrent(base.path());
    const bool used=dialogAction(ui,[&]{return ui.tap(bench);},[&](QDialog* dialog){
        auto* samples=dialog->findChild<QTableView*>("mxTireSamples");
        auto* fit=dialog->findChild<QPushButton*>("mxTireFit");
        auto* ref=dialog->findChild<QPushButton*>("mxTireRef");
        if(!samples || !fit || !ref || !observe(ui,"initial"))return false;
        auto current=[&]{return samples->model()->index(20,3).data().toDouble();};
        const double start=current();
        if(std::abs(start-1000.)>1.e-7){notes+=QString("起始 %1").arg(start);return false;}
        const bool loaded=dialogAction(ui,[&]{return ui.tap(ref);},[&](QDialog* d){
            auto* browse=qobject_cast<QFileDialog*>(d);
            if(!browse)return false;
            browse->setSidebarUrls({QUrl::fromLocalFile(base.absolutePath())});
            auto* edit=browse->findChild<QLineEdit*>("fileNameEdit");
            auto* buttons=browse->findChild<QDialogButtonBox*>();
            if(!edit || !buttons)return false;
            if(browse->directory().canonicalPath()!=base.canonicalPath()){
                browse->setDirectory(base.absolutePath());
                ui.wait(200);
            }
            ui.settle(600);
            bool chosen=false;
            for(auto* view:browse->findChildren<QAbstractItemView*>()){
                if(!view->isVisible() || !view->model())continue;
                const auto idx=view->model()->index(0,0,view->rootIndex());
                if(idx.data().toString()!=file)continue;
                const auto hit=view->visualRect(idx).intersected(view->viewport()->rect());
                if(!hit.isEmpty())chosen=ui.tap(view->viewport(),hit.center());
                break;
            }
            if(!chosen || browse->selectedFiles().isEmpty() ||
               QFileInfo(browse->selectedFiles().first()).canonicalFilePath()!=QFileInfo(abs).canonicalFilePath())return false;
            ui.settle(400);
            return ui.tap(buttons->button(QDialogButtonBox::Open)) && !browse->isVisible();
        });
        if(!loaded || !fit->isEnabled()){notes+="没有读入曲线。";return false;}
        if(!observe(ui,"reference") || !ui.tap(fit) || !tableRow(ui,samples,20,3) || !observe(ui,"fitted",1700))return false;
        const auto fitted=current();
        notes+=QString("试验 10 mm 时 %1→%2 N。").arg(start).arg(fitted);
        return std::abs(fitted-1200.)<1.e-6 && ui.tap(dialog->findChild<QPushButton*>("mxTireKeep"));
    });
    QDir::setCurrent(folder);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,previous);
    if(!used)return false;
    ui.settle();
    return ui.good;
}
bool sequence(QWidget* main,const QDir& out,QString& notes) {
    DesktopActions ui(main,out,"19-actions",notes);
    auto* button=ui.ribbon("求解","动作时序");
    ui.settle();
    const bool clock=dialogAction(ui,[&]{return ui.tap(button);},[&](QDialog* d){
        auto* t=d->findChild<QTableWidget*>("mxActionTable");
        auto* events=d->findChild<QTreeWidget*>("mxActionEvents");
        auto* finish=d->findChild<QComboBox*>("mxActionFinish");
        auto* pred=d->findChild<QListWidget*>("mxActionAfter");
        auto* tabs=d->findChild<QTabWidget*>();
        if(!t || !events || !finish || !pred || !tabs || t->rowCount()!=8 || !observe(ui,"timeline"))return false;
        if(!tableRow(ui,t,2) || finish->currentData().toString()!="Reached" || !observe(ui,"reached"))return false;
        if(!tableRow(ui,t,3) || !observe(ui,"joined"))return false;
        if(!ui.isRecording() && !d->grab().save(out.filePath("19-joined-dialog.png")))return false;
        int checked=0;
        for(int i=0;i<pred->count();++i)if(pred->item(i)->checkState()==Qt::Checked)++checked;
        auto count=events->topLevelItemCount();
        if(!tab(ui,tabs,1) || !observe(ui,"events",1400))return false;
        const auto* first=events->topLevelItem(0);
        const auto* reached=events->topLevelItem(1);
        const auto* retract=events->topLevelItem(8);
        const bool actual=events->columnCount()==7 && !events->isColumnHidden(3) && !events->isColumnHidden(4) &&
            first && first->text(4)=="—" && first->text(5)=="0 mm" && first->text(6)=="65 mm" &&
            first->toolTip(0).contains("最早启动时刻") && first->toolTip(0).contains("全局时刻") &&
            reached && reached->text(4)=="65 mm" && reached->toolTip(4).contains("到位偏差") &&
            retract && retract->text(0)=="2.2" && retract->text(2)=="启动" &&
            retract->text(3)=="0.45 s" && retract->text(5)=="90 °" && retract->text(6)=="0 °";
        if(!actual && retract)for(int col=0;col<events->columnCount();++col)notes+=" ["+retract->text(col)+"]";
        if(actual && !ui.isRecording()){
            ui.key(events,Qt::Key_Home);
            for(int i=0;i<8;++i)ui.key(events,Qt::Key_Down);
            if(events->currentItem()!=retract || t->currentRow()!=4 ||
               t->item(4,0)->text()!=retract->text(1) || !d->grab().save(out.filePath("19-events-dialog.png")))return false;
            bool previousVisible=false;
            for(int i=0;i<pred->count();++i) {
                auto* previous=pred->item(i);
                if(previous->checkState()==Qt::Checked && previous->text()=="放下支柱")
                    previousVisible=pred->viewport()->rect().contains(pred->visualItemRect(previous).center());
            }
            if(!previousVisible){notes+=" 已选前序不在可视范围。";return false;}
            notes+=" 选中收回事件已同步动作及可见前序。";
        }
        notes+=QString("八动作，放下等待 %1 个前序，事件 %2 条。指令、目标、实测位置与起算时刻 %3。")
            .arg(checked).arg(count).arg(actual);
        return checked==2 && count==16 && actual;
    });
    return clock && ui.good;
}
bool optimization(QWidget* main,int example,const QDir& out,QString& notes) {
    const bool spatial=example==22;
    DesktopActions ui(main,out,spatial?"22-study":"09-study",notes);
    const auto initial=measurementDocument().entity("joints",1).value("origin").toObject();
    auto* model=activeMeasurementModel();
    auto* button=ui.ribbon("设计分析","空间寻优");
    ui.settle();
    const bool result=dialogAction(ui,[&]{return ui.tap(button);},[&](QDialog* d){
        auto* pages=d->findChild<QTabWidget*>("mxSpatialStudyTabs");
        auto* variables=d->findChild<QTableWidget*>("mxStudyVariables");
        if(!pages || !variables || variables->rowCount()!=(spatial?2:1))return false;
        ui.settle(750);
        if(!tab(ui,pages,0) || !observe(ui,"variables") || !tab(ui,pages,1) || !observe(ui,"constraints"))return false;
        if(!ui.choose(d,"开始寻优"))return false;
        QElapsedTimer wait;wait.start();
        while(pages->currentIndex()!=2 && wait.elapsed()<30000)ui.wait(100);
        notes+=QString("空间寻优，%1 页。").arg(pages->count());
        if(pages->currentIndex()!=2 || pages->count()!=(spatial?5:4) || !observe(ui,"comparison",2000) ||
           !tab(ui,pages,3) || !observe(ui,"evaluations",1200))return false;
        if(spatial && (!tab(ui,pages,4) || !observe(ui,"curves",2000)))return false;
        return tab(ui,pages,2) && ui.choose(d,"复算选中项") && observe(ui,"verified",1250) &&
               ui.choose(d,"写回候选") && !d->isVisible();
    });
    if(!result || !model || activeMeasurementModel()!=model || !observe(ui,"applied",1850))return false;
    const auto updated=measurementDocument();
    const auto x=updated.entity("joints",1).value("origin").toObject().value("x").toDouble();
    const auto z=updated.entity("joints",2).value("origin").toObject().value("z").toDouble();
    const auto applied=std::abs(x-(spatial?48.:42.))<.002 && (!spatial || std::abs(z-72.)<.02);
    // 录制止于实际提交的几何。随后复原练习初始位置，便于继续独立验证轨迹和包络。
    const bool undone=undoTrialEdit(model) && measurementDocument().entity("joints",1).value("origin").toObject()==initial;
    notes+=QString("候选 X=%1 mm，写回 %2，撤销 %3。").arg(x,0,'g',11).arg(applied).arg(undone);
    return applied && undone && ui.good;
}
bool saveTrialOutput(DesktopActions& ui,QPushButton* button,const QDir& folder,const QString& name,int rows,const QString& option={}) {
    const auto full=folder.absoluteFilePath(name);
    if(QFile::exists(full) || !reveal(ui,button))return false;
    const bool old=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,true);
    const bool saved=dialogAction(ui,[&]{
        return option.isEmpty()?ui.tap(button):ui.menuItem(button,button->menu(),-1,"export",option);
    },[&](QDialog* d){
        auto* browse=qobject_cast<QFileDialog*>(d);
        if(!browse)return false;
        auto* edit=browse->findChild<QLineEdit*>("fileNameEdit");
        auto* buttons=browse->findChild<QDialogButtonBox*>();
        if(!edit || !buttons)return false;
        browse->setDirectory(folder.absolutePath());ui.wait(230);
        return ui.replaceText(edit,name) && ui.tap(buttons->button(QDialogButtonBox::Save));
    });
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,old);
    QFile result(full);
    if(rows<0)return saved && result.open(QIODevice::ReadOnly) && result.size()>180 &&
                  result.readLine().contains("ISO-10303-21");
    return saved && result.open(QIODevice::ReadOnly) && result.readAll().count('\n')==rows+1;
}
bool sweptVolume(QWidget* main,const QDir& out,QString& notes) {
    DesktopActions ui(main,out,"22-sweep",notes);
    auto* button=ui.ribbon("运动结果","运动包络");
    ui.settle();
    if(!ui.tap(button))return false;
    ui.wait(260);
    QPointer<QWidget> d=ui.visible("mxMotionGeometryPanel");
    if(!d || QApplication::activeModalWidget())return false;
    const bool result=[&]{

        auto* scope=d->findChild<QComboBox*>("mxSweepSource");
        auto* accuracy=d->findChild<QComboBox*>("mxSweepAccuracy");
        auto* label=d->findChild<QLabel*>("mxGeometryDetails");
        auto* step=d->findChild<QPushButton*>("mxGeometryStep");
        auto* appearance=d->findChild<QComboBox*>("mxSweepDisplayMode");
        ui.settle(850);
        if(!label || !step || !appearance || !selectCombo(ui,scope,2) || !selectCombo(ui,accuracy,2) ||
           !ui.tap(d->findChild<QCheckBox*>("mxSweepSeal")) ||
           !reveal(ui,d->findChild<QPushButton*>("mxBuildMotionGeometry")) ||
           !ui.tap(d->findChild<QPushButton*>("mxBuildMotionGeometry")))return false;
        QElapsedTimer t;t.start();
        while(d && d->property("calculating").toBool() && t.elapsed()<90000)ui.wait(110);
        ui.wait(400);

        notes+=label->text();
        if(!observe(ui,"surface",1750) || !step->isEnabled()){
            notes+=QString(" STEP 导出可用 %1。").arg(step->isEnabled());
            return false;
        }
        auto* smooth=d->findChild<QCheckBox*>("mxSweepSmooth");
        if(!reveal(ui,appearance) || !selectCombo(ui,appearance,1) || !observe(ui,"shaded",1200) ||
           !ui.tap(smooth) || !observe(ui,"check",1000) || !ui.tap(smooth))return false;
        return selectCombo(ui,appearance,2) && observe(ui,"edges",1300) &&
               selectCombo(ui,appearance,0) && observe(ui,"finish",1700) &&
               saveTrialOutput(ui,d->findChild<QPushButton*>("mxGeometryTable"),out,"envelope.csv",1) &&
               saveTrialOutput(ui,step,out,"envelope.step",-1) && observe(ui,"saved",1500);
    }();
    auto* close=d->findChild<QPushButton*>("mxPropertyClose");
    if(!reveal(ui,close) || !ui.tap(close))return false;

    return result && ui.good;
}
bool roadGrid(QWidget* main,const QDir& out,QString& notes) {
    DesktopActions ui(main,out,"23-terrain",notes);
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* pre=vm?vm->getPreRenderWidget():nullptr;
    auto* button=ui.ribbon("车辆","道面模型");
    const auto snapshot=measurementDocument().root.value("pluginExtensions");
    if(!pre || !button || !button->menu())return false;
    ui.settle();
    const bool previous=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const bool result=vehicleAction(ui,[&]{return ui.menuItem(button,button->menu(),2,"choose");},[&](QWidget* d){
        auto* kind=d->findChild<QComboBox*>("mxRoadType");
        auto* plot=d->findChild<QWidget*>("mxRoadProfileChart");
        auto* on=d->findChild<QCheckBox*>("mxRoadPreview");
        auto* save=d->findChild<QPushButton*>("mxRoadSave");
        auto* status=d->findChild<QLabel*>("mxRoadInfo");
        auto count=[&]{return pre->property("mxVehicleMeshPoints").toInt();};
        notes+=QString("原始道面 %1 点。").arg(count());
        if(!kind || kind->currentData()!="Grid" || !plot || !reveal(ui,plot) || !on || !status ||
           !save || !save->isEnabled() || count()!=707 || !observe(ui,"mesh",1300))return false;
        if(!ui.tap(on,QPoint(8,on->height()/2)) || count()!=0 || !observe(ui,"off",750) ||
           !ui.tap(on,QPoint(8,on->height()/2)) || count()!=707 || !ui.tap(plot) || !observe(ui,"tip"))return false;
        if(!saveTrialOutput(ui,save,out,"road-grid.csv",707))return false;
        if(!reveal(ui,kind) || !selectCombo(ui,kind,kind->findData("Sine")))return false;
        auto* h=d->findChild<QLineEdit*>("mxRoadHeight");
        auto* len=d->findChild<QLineEdit*>("mxRoadLength");
        auto* phase=d->findChild<QLineEdit*>("mxRoadPhase");
        if(!h || !len || !phase || !ui.replaceText(h,"2 N") || save->isEnabled() || count()!=0 ||
           !status->text().contains("量纲") || !observe(ui,"mismatch"))return false;
        for(const auto& item:QList<QPair<QLineEdit*,QString>>{{h,"1.8 cm"},{len,"1 m"},{phase,"0 rad"}}){
            if(!ui.replaceText(item.first,item.second)){notes+="输入失败 "+item.first->text();return false;}
            ui.key(item.first,Qt::Key_Tab);
        }
        ui.wait(180);
        notes+=QString("幅值 %1 周期 %2 相位 %3 预览 %4 %5。").arg(h->text(),len->text(),phase->text()).arg(count()).arg(status->text());
        if(!observe(ui,"sine") || !plot->isVisible() || !save->isEnabled() || count()!=965 ||
            h->text().toDouble()!=18. || len->text().toDouble()!=1000.)return false;
        notes+="异量纲拦截，正弦高程 18 mm，波长 1000 mm，965 点。";
        return saveTrialOutput(ui,save,out,"road-sine.csv",965);
    });
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,previous);
    return result && ui.good && snapshot==measurementDocument().root.value("pluginExtensions") &&
        pre->property("mxVehicleMeshPoints").toInt()==0 && pre->property("mxSavedRoadNodes").toInt()==707;
}

// 拾取时窗口主动让出视口，回填后才可再次编辑。同一个定时器跟踪两次显示和中间的实际点选。
bool geometryClick(QWidget* main,int id,const QDir& out,QString& notes) {
    const bool wheel=id==14;
    DesktopActions ui(main,out,wheel?"14-wheel":"22-point",notes);
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* pre=vm?vm->getPreRenderWidget():nullptr;
    auto* canvas=pre?pre->getOsgWidget():nullptr;
    if(!canvas || !pre->getCameraController())return false;
    auto* button=ui.ribbon(wheel?"车辆":"运动结果",wheel?"轮胎模型":"测点轨迹");
    ui.settle(650);
    if(!button || (wheel && !button->menu()))return false;
    auto before=measurementDocument();
    if(wheel){
        using namespace MechMainWindow;
        return vehicleAction(ui,[&]{return ui.menuItem(button,button->menu(),1,"choose");},[&](QWidget* d){
            auto* point=d->findChild<mPointPickerWidget*>();
            auto* spin=d->findChild<QWidget*>("mxWheelSpin");
            auto* axis=spin?spin->findChild<mDirectionSelectorWidget*>():nullptr;
            if(!point || !axis || !point->pickController())return false;
            if(!reveal(ui,point))return false;
            const auto cam=pre->getCameraController();
            // 取随附模型外压盖端面中心，避免投影到旁边的轮毂螺母。
            const auto xy=cam->worldToScreen({0,-83.85f,315});
            const auto pixel=pre->devicePixelRatioF();
            const QPoint hit(qRound(xy.x/pixel),qRound(xy.y/pixel));
            auto* hub=d->findChild<QComboBox*>("mxWheelHub");
            auto* hubView=d->findChild<QWidget*>("mxWheelHubPick");
            auto* hubPick=d->findChild<mPickWidgetController*>("mxWheelHubPickController");
            if(!hub || !hubView || !hubPick || !reveal(ui,hubView)) {notes+=" 无轮毂拾取入口。";return false;}
            const auto previous=hub->currentData();
            if(!ui.isRecording()){
                if(!ui.tap(hubView) || !hubPick->isPickActive()){notes+=" 轮毂拾取未激活。";return false;}
                ui.key(canvas,Qt::Key_Escape);
                ui.wait(100);
                if(hubPick->isPickActive() || hub->currentData()!=previous){notes+=" 轮毂取消未复位。";return false;}
                hub->setCurrentIndex(-1);
            }
            if(!observe(ui,"hub",720) || !ui.tap(hubView) || !hubPick->isPickActive() ||
               !ui.tap(canvas,hit) || !observe(ui,"hub-body",940))return false;
            ui.wait(150);
            notes+=QString(" 视口拾轮毂 %1，激活 %2。").arg(hub->currentData().toInt()).arg(hubPick->isPickActive());
            if(hubPick->isPickActive() || hub->currentData().toInt()!=1)return false;
            if(!reveal(ui,point))return false;
            auto* pick=point->pickController()->widget();
            if(!observe(ui,"mount",900) || !ui.tap(pick) || !ui.tap(canvas,hit))return false;
            ui.wait(250);
            const auto& data=point->pickController()->getAllData().pickedData;
            notes+=QString(" 已激活 %1，点选 %2,%3，拾取组 %4。").arg(point->pickController()->isPickActive()).arg(hit.x()).arg(hit.y()).arg(data.size());
            for(const auto& entry:data)notes+=QString(" 类型 %1 数量 %2。").arg(int(entry.first)).arg(entry.second.size());
            ui.save("point-selection");
            QToolButton* apply=nullptr;
            for(auto* b:point->findChildren<QToolButton*>())if(b->text()=="应用")apply=b;
            if(!apply || !apply->isEnabled() || !ui.tap(apply))return false;
            ui.wait(170);
            const auto p=point->coordinate();
            notes+=QString(" 轮心 %1,%2,%3 mm。").arg(p.x()).arg(p.y()).arg(p.z());
            if(!observe(ui,"center",1250) || std::abs(p.x())>.01 || std::abs(p.y()+83.85)>.01 || std::abs(p.z()-315)>.01)return false;
            if(!reveal(ui,axis))return false;
            auto* mode=axis->findChild<MxFunctions::mCheckComboBox*>();
            if(!mode){notes+=" 未找到轴方向定义方式。";return false;}
            const auto pickMode=[&](int value){
                const auto idx=mode->findData(value);
                if(idx<0 || !ui.tap(mode))return false;
                auto* list=mode->list();
                return list && list->isVisible() && ui.tap(list->viewport(),list->visualItemRect(list->item(idx)).center())
                     && mode->currentIndex()==idx;
            };
            if(!pickMode(mDirectionSelectorWidget::SelectObject))return false;
            ui.wait(260);
            auto* object=axis->objectPickController();
            if(!object || !reveal(ui,object->widget()))return false;
            if(!object->isPickActive() && !ui.tap(object->widget()))return false;
            if(!ui.tap(canvas,hit) || !observe(ui,"axis-face",900))return false;
            const auto byFace=axis->getDirection().value<QVector3D>();
            notes+=QString(" 端面方向 %1,%2,%3。").arg(byFace.x()).arg(byFace.y()).arg(byFace.z());
            if(object->getAllData().pickedData.empty() || qAbs(qAbs(byFace.y())-1)>1.e-5)return false;
            if(!pickMode(mDirectionSelectorWidget::YAxis)){
                notes+=QString(" 方向下拉 %1/%2。").arg(mode->currentIndex()).arg(mode->count());
                ui.save("axis-mode");return false;
            }
            if(!observe(ui,"axis-y",420))return false;
            QToolButton* reverse=nullptr;
            for(auto* b:axis->findChildren<QToolButton*>())if(b->toolTip()=="反向")reverse=b;
            if(!reverse || !ui.tap(reverse) || !observe(ui,"reverse")){notes+=" 未能点击反向。";return false;}
            const auto v=axis->getDirection().value<QVector3D>();
            notes+=QString(" Y 轴反向后 %1,%2,%3。").arg(v.x()).arg(v.y()).arg(v.z());
            return (v-QVector3D(0,-1,0)).length()<1.e-6;
        }) && before.root.value("pluginExtensions")==measurementDocument().root.value("pluginExtensions");
    }
    const auto camera=pre->getCameraController();
    const auto ratio=pre->devicePixelRatioF();
    const auto onScreen=camera->worldToScreen(glm::vec3(110,-8,67));
    const QPoint spot(qRound(onScreen.x/ratio),qRound(onScreen.y/ratio));
    const bool opened=ui.tap(button);ui.wait(300);
    QPointer<QWidget> panel=ui.visible("mxMotionGeometryPanel");
    if(!opened || !panel || QApplication::activeModalWidget())return false;
    auto* pick=panel->findChild<QPushButton*>("mxPathPick");
    if(!reveal(ui,pick) || !ui.tap(pick))return false;
    ui.wait(280);
    const bool hit=ui.tap(canvas,spot);ui.wait(400);
    notes+=QString("点选 (%1, %2) %3。").arg(spot.x()).arg(spot.y()).arg(hit);
    bool done=false;
    if(hit && panel && panel->isVisible()){

                auto* kind=panel->findChild<QComboBox*>("mxPathPoint");
                auto* body=panel->findChild<QComboBox*>("mxGeometryBody");
                auto* step=panel->findChild<QPushButton*>("mxGeometryStep");
                auto* status=panel->findChild<QLabel*>("mxGeometryDetails");
                done=kind && kind->currentData().toInt()==-1 && body && body->currentData().toInt()==2 &&
            observe(ui,"anchor") && reveal(ui,panel->findChild<QPushButton*>("mxBuildMotionGeometry")) &&
            ui.tap(panel->findChild<QPushButton*>("mxBuildMotionGeometry")) &&
                     step && step->isEnabled() && observe(ui,"track",1700) &&
             saveTrialOutput(ui,panel->findChild<QPushButton*>("mxGeometryTable"),out,"joint-track.csv",201) &&
             saveTrialOutput(ui,step,out,"joint-track.step",-1) && observe(ui,"saved",1300);
                if(status)notes+=status->text();
    }
    auto* close=panel->findChild<QPushButton*>("mxPropertyClose");
    if(!reveal(ui,close) || !ui.tap(close))done=false;
    ui.settle();

    const auto after=measurementDocument();
    return opened && done && ui.good && before.root.value("pluginExtensions")==after.root.value("pluginExtensions") &&
        before.root.value("motionReferenceGeometry")==after.root.value("motionReferenceGeometry");
}
bool loadScan(QWidget* main,const QDir& out,QString& notes) {
    DesktopActions ui(main,out,"01-scan",notes);
    auto* entry=ui.ribbon("连接与力元","mxCreateCustomForce");
    ui.settle(550);
    if(!entry || !entry->menu() || !ui.menuItem(entry,entry->menu(),4,"existing"))return false;
    QPointer<QWidget> panel=ui.visible("mxCustomForcePanel");
    if(!panel)return false;
    ui.settle(700);
    const bool edit=dialogAction(ui,[&]{return ui.tap(panel->findChild<QPushButton*>("mxModelFunctionEditor"));},[&](QDialog* d){
        auto* expr=d->findChild<QPlainTextEdit*>("mxFunctionExpression");
        auto* inputs=d->findChild<QTableWidget*>("mxFunctionInputs");
        auto* output=d->findChild<QLabel*>("mxFunctionOutput");
        auto* axis=d->findChild<QComboBox*>("mxScanAxis");
        auto* left=d->findChild<QLineEdit*>("mxScanMinimum");
        auto* right=d->findChild<QLineEdit*>("mxScanMaximum");
        if(!expr || !inputs || !output || !axis || !left || !right || !expr->toPlainText().startsWith("20["))return false;
        int row=-1;
        for(int i=0;i<inputs->rowCount();++i)if(inputs->item(i,1)->text()=="S12")row=i;
        if(row<0 || !ui.doubleTap(inputs->viewport(),inputs->visualItemRect(inputs->item(row,3)).center()))return false;
        QPointer<QLineEdit> value=inputs->findChild<QLineEdit*>();
        if(!value || !ui.replaceText(value,"0.09m"))return false;
        ui.key(value,Qt::Key_Return);
        auto preview=[&](int force){
            if(!ui.tap(d->findChild<QPushButton*>("mxTryFunction")))return false;
            ui.wait(160);
            notes+=output->text().simplified()+"。";
            return output->text().simplified()==QString("结果 %1 N").arg(force) && observe(ui,QString::number(force),1550);
        };
        if(!preview(200) || !ui.tap(expr->viewport()))return false;
        ui.key(expr,Qt::Key_Home,Qt::ControlModifier);
        ui.key(expr,Qt::Key_Right);
        ui.key(expr,Qt::Key_Right,Qt::ShiftModifier);
        QKeyEvent down(QEvent::KeyPress,Qt::Key_5,Qt::NoModifier,"5");
        QKeyEvent up(QEvent::KeyRelease,Qt::Key_5,Qt::NoModifier,"5");
        QApplication::sendEvent(expr,&down);QApplication::sendEvent(expr,&up);
        ui.settle(480);
        if(!expr->toPlainText().startsWith("25[") || !preview(250))return false;
        if(!selectCombo(ui,axis,axis->findData("S12")) || !ui.replaceText(left,"80mm") || !ui.replaceText(right,"120mm") ||
           !ui.tap(d->findChild<QPushButton*>("mxScanFunction")) || !observe(ui,"curve",1950))return false;
        notes+=output->text().simplified()+"。";
        return output->text().contains("201 点试算") && ui.tap(d->findChild<QPushButton*>("mxAcceptFunction"));
    });
    if(!edit || !panel || !ui.choose(panel,"保存"))return false;
    ui.settle(650);
    return ui.good && measurementDocument().entity("scalarForces",4)["forceFunction"].toString().startsWith("25[");
}
bool resultPosition(QWidget* main,int id,const QDir& out,QString& notes) {
    const bool stress=id==10;
    DesktopActions ui(main,out,stress?"10-peak":"17-stop",notes);
    auto* button=ui.ribbon(stress?"运动结果":"求解",stress?"柔性接口与应力":"求解记录");
    ui.settle(600);
    const bool jumped=dialogAction(ui,[&]{return ui.tap(button);},[&](QDialog* d){
        if(stress){
            return observe(ui,"model",900) && ui.choose(d,"计算逐节点包络") &&
                observe(ui,"peak",1800) && ui.choose(d,"定位峰值帧");
        }
        auto* frame=d->findChild<QSpinBox*>("mxRunFrame");
        return frame && frame->value()==51 && frame->maximum()==51 &&
            observe(ui,"record",2200) && ui.choose(d,"查看结果");
    });
    if(!jumped || !observe(ui,"position",2150))return false;
    auto* panel=MotionPanelHub::instance()->activeAnimationPanel();
    auto* bar=panel?panel->findChild<QSlider*>("mxAnimationTimeline"):nullptr;
    auto* time=panel?panel->findChild<QLabel*>("mxAnimationTime"):nullptr;
    if(!panel || !bar || !time || bar->value()!=(stress?111:50))return false;
    notes+=QString("回看第 %1 帧，%2。").arg(bar->value()+1).arg(time->text());
    if(!stress){
        auto* clock=qobject_cast<QLabel*>(ui.visible("mxReadoutClock"));
        return ui.good && clock && clock->text().contains("51 / 51") && time->text().contains("0.500 s");
    }
    auto* peak=panel->findChild<QLabel*>("motionFlexPeakSummary");
    return ui.good && peak && peak->text().contains("0.053893") && peak->text().contains("#2") &&
        peak->text().contains("MPa") && time->text().contains("0.0111 s") &&
        panel->flexContourQuantity()==int(MxMotionExt::FlexDynamicQuantity::VonMisesStress);
}
// 单侧装配试用只走工作台公开控件。检查重新求解的事件与通道值，不能将旧结果误认成改参结果。
bool airframeRun(QWidget* main,int id,const QDir& out,const QString& clip,QString& notes) {
    const bool mass=clip=="mass";
    const bool modify=clip=="adjust",run=modify || mass || clip=="rerun";
    const bool view=clip=="motion" || run || clip.isEmpty();
    using namespace MechMainWindow;
    DesktopActions ui(main,out,QString::number(id)+"-"+(clip.isEmpty()?"gear":clip),notes);
    auto* md=activeMeasurementModel();if(!md)return false;
    const auto input=measurementDocument();
    const auto cfg=input.collection("scenarios").at(0).toObject();
    const auto actions=cfg["actionSequence"].toArray();
    const int sid=cfg["id"].toInt(-1);
    if(actions.size()!=10 || sid<0)return false;
    const auto result=[&](){
        const auto& records=MotionModelStore::instance().ensure(md).solvedResults;
        const auto it=records.find(sid);
        return it==records.end()?decltype(it->second)():it->second;
    };
    auto original=result();
    if(!original)return false;
    const auto report=[&](const QString& failure){notes+=" "+failure+"。";ui.save("check");return false;};
    ui.wait(220);
    if(!observe(ui,"start",1400))return false;
    if(mass){
        const auto name=input.entity("bodies",4)["name"].toString();
        QTreeView* tree=nullptr;QModelIndex target;
        for(auto* candidate:main->findChildren<QTreeView*>()){
            if(!candidate->isVisible() || !candidate->model())continue;
            target=findTreeEntry(candidate->model(),{},name);
            if(target.isValid()){tree=candidate;break;}
        }
        if(!tree || name.isEmpty() || !target.isValid())return report("找不到轮组");
        const auto rect=tree->visualRect(target).intersected(tree->viewport()->rect());
        if(rect.isEmpty() || !ui.tap(tree->viewport(),rect.center()))return report("不能选择轮组");
        ui.wait(330);
        auto* edit=qobject_cast<QLineEdit*>(ui.visible("mxMotionBodyMass"));
        if(!edit || !reveal(ui,edit) || edit->text().toDouble()!=150. || !observe(ui,"wheel",1450))return report("不能读取初始质量");
        if(!ui.isRecording()){
            for(const auto& bad : {QStringLiteral("2 N"), QStringLiteral("0 kg"), QStringLiteral("-1 kg")}){
                if(!ui.replaceText(edit,bad))return report("不能填写带单位的参数 "+edit->text());
                ui.key(edit,Qt::Key_Return);
                if(measurementDocument().entity("bodies",4)["mass"].toDouble()!=150. || !edit->toolTip().contains("保留原值"))
                    return report("质量或单位检查失败 "+bad);
                ui.key(edit,Qt::Key_Escape);
            }
        }
        if(!ui.replaceText(edit,"225000 g"))return report("不能输入轮组质量 "+edit->text());
        ui.key(edit,Qt::Key_Return);
        ui.key(edit,Qt::Key_Tab);
        if(!observe(ui,"modified",1650))return false;
        const auto wheel=measurementDocument().entity("bodies",4);
        const auto initialWheel=input.entity("bodies",4);
        if(wheel["mass"].toDouble()!=225. || wheel["inertia"]!=initialWheel["inertia"]
            || wheel["centerOfMass"]!=initialWheel["centerOfMass"] || wheel["inertiaConvention"]!=initialWheel["inertiaConvention"]
            || wheel["initialVelocity"]!=initialWheel["initialVelocity"] || wheel["initialAngularVelocity"]!=initialWheel["initialAngularVelocity"]){
            notes+=QString(" 编辑值 %1，当前 %2。").arg(edit->text()).arg(wheel["mass"].toDouble());
            return report("未接受轮组质量");
        }
        notes+=QString(" %1，轮组质量 150 → 225 kg。").arg(name);
    }
    auto sequencePage=[&](bool edit){
        auto* command=ui.ribbon("求解","动作时序");
        if(!command)return false;
        ui.settle(650);
        return dialogAction(ui,[&]{return ui.tap(command);},[&](QDialog* d){
            auto* t=d->findChild<QTableWidget*>("mxActionTable");
            auto* events=d->findChild<QTreeWidget*>("mxActionEvents");
            auto* pred=d->findChild<QListWidget*>("mxActionAfter");
            auto* timeBase=d->findChild<QComboBox*>("mxActionClock");
            auto* duration=d->findChild<QLineEdit*>("mxActionDuration");
            auto* tabs=d->findChild<QTabWidget*>();
            if(!t || !events || !pred || !tabs || !timeBase || !duration || t->rowCount()!=10)return false;
            if(!observe(ui,edit?"before":"timing",1300))return false;
            auto choose=[&](int i){
                auto idx=t->model()->index(i,0);
                if(!t->viewport()->rect().contains(t->visualRect(idx).center())){
                    if(!ui.tap(t->viewport(),t->visualRect(t->currentIndex()).center()))return false;
                    while(t->currentRow()<i){const int r=t->currentRow();ui.key(t,Qt::Key_Down);if(t->currentRow()<=r)return false;}
                    return t->currentRow()==i;
                }
                return tableRow(ui,t,i);
            };
            if(!choose(5) || !observe(ui,edit?"duration":"condition",2300))return false;
            int checked=0;
            for(int i=0;i<pred->count();++i)if(pred->item(i)->checkState()==Qt::Checked)++checked;
            notes+=QString(" 前序 %1，%2，轮架 %3 s。").arg(checked).arg(timeBase->currentText(),duration->text());
            if(checked!=2 || timeBase->currentData()!="Local")return false;
            if(edit){
                if(modify){
                    if(!reveal(ui,duration) || !ui.replaceText(duration,"12"))return false;
                    ui.key(duration,Qt::Key_Tab);
                    if(!observe(ui,"changed",1850))return false;
                }
                return ui.tap(d->findChild<QPushButton*>("mxSequenceSolve"));
            }
            if(!choose(8) || !observe(ui,"global",1700) || timeBase->currentData()!="Global")return false;
            if(!tab(ui,tabs,1) || !observe(ui,"events",2100))return false;
            const int count=events->topLevelItemCount();
            notes+=QString(" 事件 %1。").arg(count);
            if(count!=(id==26?9:20))return false;
            if(id==26) {
                const QStringList targets{"-300 mm","-766.03957 mm","139.89648 °","52.007557 °","20 °"};
                for(int i=4;i<count;++i){
                    const auto* event=events->topLevelItem(i);
                    if(!event || event->text(0)!="4.75" || event->text(2)!="超时" || event->text(3)!="82 °" ||
                       event->text(5)!=(i<6?"0 mm":"0 °") || event->text(6)!=targets[i-4] ||
                       !event->toolTip(2).contains("86") || !event->toolTip(3).contains("阈值 86")) {
                        notes+=QString(" 第 %1 项超时的触发读数或目标不符。").arg(i-3);
                        return false;
                    }
                }
            }
            const int target=4;
            if(!ui.tap(events->viewport(),events->visualItemRect(events->topLevelItem(target)).center()))return false;
            if(!observe(ui,"trigger",1600) || t->currentRow()<0 || !t->item(t->currentRow(),0) ||
               t->item(t->currentRow(),0)->text()!=events->topLevelItem(target)->text(1))return false;
            if(count>5){
                ui.key(events,Qt::Key_End);
                if(!observe(ui,id==26?"timeouts":"completed",1850))return false;
            }
            return true;
        });
    };
    if(run){
        const auto silent=qApp->property("mxmotion_silent_ui");
        qApp->setProperty("mxmotion_silent_ui",false);
        bool notified=false,success=false,inMessage=false;
        QTimer message;
        QObject::connect(&message,&QTimer::timeout,&message,[&]{
            if(inMessage)return;
            if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget())){
                if(d->objectName()=="mxSequenceDialog" || d->windowTitle()=="求解计算")return;
                inMessage=true;
                ui.wait(100);ui.settle(1100);ui.save("solved");
                for(auto* b:d->findChildren<QPushButton*>())if(b->isVisible() && b->isEnabled() &&
                    (b->text().contains("确定") || b->text().contains("确认") || b->text()=="OK")){
                    ui.tap(b);inMessage=false;return;
                }
                ui.key(d,Qt::Key_Return);inMessage=false;
            }
        });
        QObject::connect(MotionWorkbenchSignals::instance(),&MotionWorkbenchSignals::solveFinishedSig,&message,
            [&](int solved,bool ok){if(solved==sid){notified=true;success=ok;}});
        message.start(140);
        bool clicked=sequencePage(true);
        QElapsedTimer elapsed;elapsed.start();
        if(clicked) {
            ui.wait(180);
            if(!notified)ui.save("progress");
            while(!notified && elapsed.elapsed()<180000 && MotionSolverController::instance()->isBusy()){
                ui.settle(180);ui.wait(100);
            }
        }
        ui.wait(380);
        message.stop();
        qApp->setProperty("mxmotion_silent_ui",silent);
        auto after=result();
        const auto action=measurementDocument().entity("scenarios",sid)["actionSequence"].toArray().at(5).toObject();
        notes+=QString(" 保存 %1 通知 %2 有结果 %3 轮架 %4 s。").arg(clicked).arg(notified).arg(success).arg(action["duration"].toDouble());
        if(!clicked || !notified || !success || !after || after->runId==original->runId ||
            (modify && action["duration"].toDouble()!=12.))return report("未获得新求解记录");
        QFile file(out.filePath(QString::number(id)+"-"+clip+"-solved.json"));
        if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(after->events).toJson());
    }
    if(clip!="motion" && !mass && !sequencePage(false))return report("时序与实际记录核查失败");
    if(!view)return ui.good;
    auto* monitor=ui.ribbon("运动结果","mxOpenNumericalMonitor");ui.settle(550);
    if(!ui.tap(monitor))return report("数值监测未展开");
    auto* watched=qobject_cast<QCheckBox*>(ui.visible("mxOnlyWatched"));
    auto* chart=qobject_cast<QCheckBox*>(ui.visible("mxInlineCurve"));
    auto* compact=qobject_cast<QCheckBox*>(ui.visible("mxCurrentOnly"));
    if(!watched || !chart || !compact)return report("缺少监测控件");
    if(!compact->isChecked() && !ui.tap(compact,{9,compact->height()/2}))return false;
    if(!watched->isChecked() && !ui.tap(watched,{9,watched->height()/2}))return false;
    if(!chart->isChecked() && !ui.tap(chart,{9,chart->height()/2}))return false;
    auto* table=qobject_cast<QTableView*>(ui.visible("mxReadoutTable"));
    auto* play=ui.ribbon("运动结果","动画与柔性云图");ui.settle(600);
    if(!ui.tap(play))return report("回放面板未打开");
    ui.wait(450);
    auto* panel=MotionPanelHub::instance()->activeAnimationPanel();
    if(!panel || !table || !table->model())return report("未找到回放或数值表");
    auto* bar=panel->findChild<QSlider*>("mxAnimationTimeline");
    if(!bar || !ui.choose(panel,"适应全程运动范围"))return report("不能适应全程运动范围");
    ui.wait(450);
    const auto select=[&](const QString& key){
        for(int i=0;i<table->model()->rowCount();++i){
            const auto index=table->model()->index(i,1);
            if(index.data(Qt::UserRole)!=key)continue;
            if(!table->viewport()->rect().contains(table->visualRect(index).center())) {
                if(table->currentIndex().row()<0)return false;
                const bool fromEnd=i>table->model()->rowCount()/2;
                ui.key(table,fromEnd?Qt::Key_End:Qt::Key_Home,Qt::ControlModifier);
                const int nKeys=fromEnd?table->model()->rowCount()-1-i:i;
                for(int n=0;n<nKeys;++n)ui.key(table,fromEnd?Qt::Key_Up:Qt::Key_Down);
            }
            return tableRow(ui,table,i,1);
        }
        notes+=" 找不到 "+key;return false;
    };
    const auto jump=[&](const QString& t){
        auto* edit=panel->findChild<QLineEdit*>("mxSeekValue");
        auto* gotoTime=panel->findChild<QPushButton*>("mxSeekApply");
        if(!ui.replaceText(edit,t) || !ui.tap(gotoTime))return false;
        ui.wait(200);return bar->value()==qRound(100.*t.toDouble());
    };
    auto* axis=table->model();
    notes+=QString(" 关注 %1 项。").arg(axis->rowCount());
    if(!observe(ui,"assembled",1300) || !select("joints/2/Displacement/2") || !observe(ui,"trajectory",1600))return report("不能显示前轮轨迹");
    if(id==26)return jump("4.75") && observe(ui,"retained",2200);
    if(!jump("4.3") || !observe(ui,"doors",1600))return report("开门时刻定位失败");
    const auto drag=[&](double end,int steps){
        QStyleOptionSlider opt;opt.initFrom(bar);opt.orientation=bar->orientation();
        opt.minimum=bar->minimum();opt.maximum=bar->maximum();opt.sliderValue=opt.sliderPosition=bar->value();
        opt.upsideDown=bar->invertedAppearance();
        const auto handle=bar->style()->subControlRect(QStyle::CC_Slider,&opt,QStyle::SC_SliderHandle,bar);
        const int x=handle.width()/2+qRound(std::min(end/24.,1.)*(bar->width()-handle.width()));
        return ui.slide(bar,handle.center(),{x,handle.center().y()},ui.isRecording()?steps:14);
    };
    if(!drag(9.3,60) || !jump("9.3") || !observe(ui,"midpoint",1550))return report("轮架时刻定位失败");
    if(!select("joints/7/ReactionForce/2") || !observe(ui,"load",2300))return report("轮架反力未显示");
    const auto shown=axis->index(table->currentIndex().row(),3).data().toString();
    notes+=" 9.3 s 下支柱反力 "+shown+" N。";
    bool numeric=false;
    const double fz=shown.toDouble(&numeric);
    const double expected=modify || id==25?-17413.68:mass || id==27?-18302.92:-17557.50;
    if(!numeric || std::abs(fz-expected)>.1)return report("下支柱反力与独立结果不符");
    if(!select("joints/27/ReactionForce/2") || !observe(ui,"strut",1450))return report("后撑杆反力未显示");
    if(mass){
        const auto other=axis->index(table->currentIndex().row(),3).data().toString().toDouble(&numeric);
        if(!numeric || std::abs(other-3586.934)>.1)return report("后撑杆反力与独立结果不符");
        if(!select("joints/2/Displacement/2") || !observe(ui,"unchanged",1950))return false;
        const auto dz=axis->index(table->currentIndex().row(),3).data().toString().toDouble(&numeric);
        return ui.good && numeric && std::abs(dz-841.45)<.05;
    }
    if(!select("joints/7/Displacement/2") || !drag(16.4,85) || !observe(ui,"retracted",950) ||
       !drag(24.,84) || !observe(ui,"closed",1550))return report("回放未完成");
    return ui.good && bar->value()==2400;
}
bool playTimeline(QWidget* main,int id,const QDir& out,QString& notes,int frames=0,double endTime=0.) {
    DesktopActions ui(main,out,QString::number(id).rightJustified(2,'0')+"-motion",notes);
    QPointer<QTableView> values;
    int gapRow=-1;
    auto verifyGap=[&](double mm){
        if(id!=8)return true;
        if(!values || gapRow<0)return false;
        auto* glyphs=ui.visible("mxMotionRulers");
        const auto raw=values->model()->index(gapRow,3).data().toString();
        notes+=QString(" 读数 %1。").arg(raw);
        bool ok=false;
        const double v=raw.toDouble(&ok);
        return ok && std::abs(v-mm)<1.e-5 && glyphs && glyphs->property("rulerCount").toInt()==1;
    };
    if(id==23 || id==18 || id==8){
        auto* monitor=ui.ribbon("运动结果","mxOpenNumericalMonitor");
        ui.settle(500);
        if(!ui.tap(monitor))return false;
        auto* watched=qobject_cast<QCheckBox*>(ui.visible("mxOnlyWatched"));
        auto* chart=qobject_cast<QCheckBox*>(ui.visible("mxInlineCurve"));
        if(!watched || !chart)return false;
        if(!watched->isChecked() && !ui.tap(watched,{8,watched->height()/2}))return false;
        if(!chart->isChecked() && !ui.tap(chart,{8,chart->height()/2}))return false;
        auto* table=qobject_cast<QTableView*>(ui.visible("mxReadoutTable"));
        const int expected=id==23?3:2;
        if(!table || table->model()->rowCount()!=expected)return false;
        const auto channel=QString::fromLatin1(id==8?"sensors/13/SensorValue/0":id==18?"joints/1/ReactionForce/-1":"tires/1/Fz/0");
        int normal=-1;
        for(int i=0;i<expected;++i)if(table->model()->index(i,1).data(Qt::UserRole)==channel)normal=i;
        if(normal<0 || !tableRow(ui,table,normal,1))return false;
        if(id==8){
            values=table;gapRow=normal;
            auto* compact=qobject_cast<QCheckBox*>(ui.visible("mxCurrentOnly"));
            if(!compact || (!compact->isChecked() && !ui.tap(compact,{8,compact->height()/2})))return false;
        }
        ui.settle(950);
    }
    auto* play=ui.ribbon("运动结果","动画与柔性云图");
    ui.settle();
    if(!ui.tap(play))return false;
    ui.wait(350);
    auto* panel=MotionPanelHub::instance()->activeAnimationPanel();
    auto* bar=panel?panel->findChild<QSlider*>("mxAnimationTimeline"):nullptr;
    if(!bar || !bar->isVisible() || !bar->isEnabled())return false;
    if(frames>0) {
        if(frames<3 || bar->maximum()+1!=frames) {
            notes+=QString("时间轴共 %1 帧，求解记录共 %2 帧。").arg(bar->maximum()+1).arg(frames);
            return false;
        }
    } else if(bar->maximum()<(id==8?50:100))return false;
    if(id==19) {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* pre=vm?vm->getPreRenderWidget():nullptr;
        auto* canvas=pre?pre->getOsgWidget():nullptr;
        if(!canvas)return false;
        const auto bounds=canvas->rect().adjusted(8,8,-8,-8);
        if(bounds.width()<80 || bounds.height()<80)return false;
        const double ratio=qMin(1.,(bounds.height()/2.-2.)/288.);
        const auto start=bounds.center()+QPoint(0,-qRound(160*ratio));
        const auto end=bounds.center()+QPoint(qRound(28*ratio),-qRound(288*ratio));
        if(!ui.slide(canvas,start,end,22))return false;
        ui.settle(600);
    }
    if(!ui.choose(panel,"适应全程运动范围"))return false;
    ui.wait(700);
    if(!observe(ui,"initial") || !verifyGap(6.))return false;
    const auto current=[&]{
        QStyleOptionSlider opt;opt.initFrom(bar);opt.orientation=bar->orientation();
        opt.minimum=bar->minimum();opt.maximum=bar->maximum();
        opt.sliderValue=opt.sliderPosition=bar->value();
        opt.upsideDown=bar->invertedAppearance();
        return bar->style()->subControlRect(QStyle::CC_Slider,&opt,QStyle::SC_SliderHandle,bar).center();
    };
    auto drag=[&](int x,int steps){auto start=current();return ui.slide(bar,start,{x,start.y()},ui.isRecording()?steps:18);};
    if(!drag(bar->width()/2,66))return false;
    // 时间轴宽度小于帧数时鼠标一像素可能跨过数帧。用方向键精确定位原始帧。
    const int ticksPerPixel=bar->maximum()/qMax(1,bar->width()-bar->style()->pixelMetric(QStyle::PM_SliderLength,nullptr,bar))+1;
    const int moves=qBound(6,2*ticksPerPixel+1,48);
    for(int attempt=0;attempt<moves && bar->value()!=bar->maximum()/2;++attempt){
        const auto before=bar->value();
        ui.key(bar,before>bar->maximum()/2?Qt::Key_Left:Qt::Key_Right);
        if(before==bar->value())break;
    }
    if(!observe(ui,"middle",850))return false;
    const int middle=bar->value();
    if(id==23 || id==18 || id==8){
        auto* glyphs=ui.visible("mxMotionRulers");
        auto* clock=qobject_cast<QLabel*>(ui.visible("mxReadoutClock"));
        const auto count=glyphs?glyphs->property("markCount").toInt():-1;
        notes+=QString("视口标注 %1 处。").arg(count);
        if(count!=(id==23?3:2) || !clock || !clock->text().contains(id==8?"26 / 51":id==18?"51 / 101":"301 / 601") || !verifyGap(4.))return false;
    }
    if(!drag(bar->width()-2,66) || !observe(ui,"end",1200) || !verifyGap(2.))return false;
    if(id==8){
        auto* csv=qobject_cast<QPushButton*>(ui.visible("mxReadoutExport"));
        if(!csv || !saveTrialOutput(ui,csv,out,"pin-marks.csv",102,"关注项与标注坐标…") || !observe(ui,"saved",1100))return false;
    }
    if(frames>0) {
        auto* label=panel->findChild<QLabel*>("mxAnimationTime");
        if(!label || middle!=bar->maximum()/2){
            notes+=QString(" 中点帧 %1，期望 %2，时间标签 %3。")
                .arg(middle+1).arg(bar->maximum()/2+1).arg(label!=nullptr);
            return false;
        }
        const auto stamps=label->text().section(':',1).split('/');
        if(stamps.size()!=2)return false;
        notes+=label->text()+QStringLiteral("。");
        // 超时模型也应停在最后保存的结果帧，不能显示工况原定的计算终时。
        for(const auto& stamp:stamps){
            bool ok=false;
            const double actual=stamp.section('s',0,0).trimmed().toDouble(&ok);
            if(!ok || std::abs(actual-endTime)>1.e-7)return false;
        }
    }
    notes+=QString("时间轴定位 %1 和 %2 / %3。").arg(middle+1).arg(bar->value()+1).arg(bar->maximum()+1);
    return ui.good && bar->value()==bar->maximum() && std::abs(middle-bar->maximum()/2)<10;
}
}
bool demonstrateTrial(QWidget* main,int id,const QDir& out,QString& notes,int frames,double endTime) {
    auto* monitor=main->findChild<QDockWidget*>("mxMeasurementDock");
    if(monitor)monitor->hide();
    const auto clip=qEnvironmentVariable("MX_TRIAL_CLIP");
    const auto want=[&](const char* name){return clip.isEmpty() || clip==QString::fromLatin1(name);};
    if((id==8 || id==14) && (clip=="vehicle-tree" || clip=="road-create"))return verifyVehicleTree(main,id,out,notes,clip=="road-create");
    if(id==16 || id==20)return Trial::surfaceActions(main,id,out,notes);
    if(id==21 && clip=="curves")return Trial::cylinderCurveActions(main,id,out,notes);
    if(id==21)return Trial::cylinderActions(main,id,out,notes);
    if(id==24 && clip=="curves")return Trial::curveActions(main,id,out,notes);
    if(id>=24 && id<=27)return airframeRun(main,id,out,clip,notes);
    if(id==1)return loadScan(main,out,notes);
    if((id>=2 && id<=7) || (id>=11 && id<=13) || id==15)
        return playTimeline(main,id,out,notes,frames,endTime);
    if(id==8 && clip=="motion")return playTimeline(main,id,out,notes);
    if(id==8)return assemblyGap(main,out,notes);
    if(id==9)return optimization(main,id,out,notes);
    if(id==10 || id==17)return resultPosition(main,id,out,notes);
    if(id==18)return (!want("interface") || Trial::flexActions(main,out,notes)) && (!want("motion") || playTimeline(main,id,out,notes));
    if(id==19)return (!want("actions") || sequence(main,out,notes)) && (!want("motion") || playTimeline(main,id,out,notes));
    if(id==22)return (!want("point") || geometryClick(main,id,out,notes)) && (!want("sweep") || sweptVolume(main,out,notes)) &&
        (!want("motion") || playTimeline(main,id,out,notes)) && (!want("study") || optimization(main,id,out,notes));
    if(id==23)return (!want("terrain") || roadGrid(main,out,notes)) && (!want("motion") || playTimeline(main,id,out,notes));
    if(id==14)return (!want("tire") || tireCommands(main,out,notes)) && (!want("wheel") || geometryClick(main,id,out,notes)) &&
        (!want("bench") || tireBench(main,out,notes));
    notes+="没有对应的场景。";return false;
}
}

