#pragma once

#include "TrialDesktopActions.h"
#include "mCurveWindow.h"
#include "mMotionCurvePanel.h"
#include "mPlotView.h"
#include <qwt_plot.h>
#include <qwt_plot_item.h>
#include <qwt_text.h>
#include <QLabel>
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <cmath>

namespace MxMotionExt::Trial {

// 在已求解的练习上添加两条时间曲线并切换横轴。只读取控件与实际导出的表格。
inline bool pairCurveActions(QWidget* main,int id,const QDir& out,QString& notes)
{
    if(!main || (id!=21 && id!=24))return false;
    const bool cylinder=id==21;
    const auto prefix=QString::number(id)+"-curves";
    DesktopActions ui(main,out,prefix,notes);
    auto fail=[&](const QString& reason){
        notes+=" 曲线复核失败，"+reason+"。";
        ui.save("check");
        return false;
    };
    auto observe=[&](const QString& tag,int ms=1100){
        ui.settle(ms);
        return ui.save(tag);
    };
    auto combo=[&](const QString& name){return qobject_cast<QComboBox*>(ui.visible(name));};
    auto reveal=[&](QWidget* w){
        if(!w || !w->isVisible())return false;
        const auto center=w->rect().center();
        for(auto* p=w->parentWidget();p && !w->visibleRegion().contains(center);p=p->parentWidget()){
            auto* area=qobject_cast<QScrollArea*>(p);
            if(!area || !area->verticalScrollBar()->isVisible())continue;
            const auto y=w->mapTo(area->viewport(),center).y();
            ui.key(area->verticalScrollBar(),y<0?Qt::Key_Home:Qt::Key_End);
        }
        return w->visibleRegion().contains(center);
    };
    // 用展开列表的翻页键找行，再点击该行的可见区域。
    auto select=[&](QComboBox* box,int row,const QString& tag){
        if(!box || row<0 || row>=box->count() || !reveal(box))return false;
        if(!box->isEnabled())return box->currentIndex()==row && box->count()==1;
        if(!ui.tap(box,{box->width()-11,box->height()/2}))return false;
        auto* list=box->view();
        if(!list || !list->isVisible())return false;
        const auto item=box->model()->index(row,box->modelColumn(),box->rootModelIndex());
        auto* view=list->viewport();
        // 长列表在指针进入上边缘时可能自动滚动。先把指针移到列表内，再定位目标行。
        if(box->count()>box->maxVisibleItems() && !ui.hover(view,view->rect().center()))return false;
        for(int i=0;i<box->count() && list->isVisible();++i){
            const auto rect=list->visualRect(item);
            if(rect.intersects(view->rect()) && rect.center().y()>=0 && rect.center().y()<view->height())break;
            ui.key(list,rect.center().y()<0?Qt::Key_PageUp:Qt::Key_PageDown);
            if(list->visualRect(item)==rect)break;
        }
        const auto rect=list->visualRect(item).intersected(view->rect());
        const bool picked=list->isVisible() && !rect.isEmpty() && list->indexAt(rect.center())==item &&
            observe(tag,600) && ui.tap(view,rect.center());
        if(picked && list->isVisible() && list->currentIndex()==item)ui.key(list,Qt::Key_Return);
        if(list->isVisible())ui.key(list,Qt::Key_Escape);
        return picked && box->currentIndex()==row;
    };
    auto open=[&]{
        auto* cmd=ui.ribbon("运动结果","结果曲线");
        ui.settle(500);
        if(!ui.tap(cmd))return false;
        ui.wait(240);
        return combo("motionCurveSourceCombo")!=nullptr;
    };
    auto curves=[&]{return qobject_cast<QListWidget*>(ui.visible("motionCurveList"));};
    auto axis=[&]{return combo("motionCurveXAxisCombo");};
    auto request=[&](int row){
        auto* list=curves();
        auto* item=list?list->item(row):nullptr;
        return item && item->data(Qt::UserRole).isValid()?item->data(Qt::UserRole).toInt():-1;
    };
    // 先核验首次展开，不允许脚本补救过小的首屏。手动缩小后再加曲线，检查是否保留用户高度。
    int manualHeight=0;
    auto resizePlot=[&]{
        ui.wait(240);
        auto* plot=main->findChild<MechMainWindow::mCurveWindow*>();
        if(!plot || !plot->isVisible() || !plot->getPlotView())return false;
        auto* qwt=plot->getPlotView()->getQwtPlot();
        if(!qwt || !qwt->canvas())return false;
        const int initial=plot->height(),canvas=qwt->canvas()->height();
        notes+=QString(" 首次曲线窗 %1 px，绘图区 %2 px。").arg(initial).arg(canvas);
        if(!observe("automatic"))return false;
        if(initial<main->height()/4 || canvas<main->height()/6){
            for(auto* child=static_cast<QWidget*>(plot);child && child!=main;child=child->parentWidget()){
                auto* split=qobject_cast<QSplitter*>(child->parentWidget());
                if(!split || split->orientation()!=Qt::Vertical)continue;
                QStringList heights;
                for(int size:split->sizes())heights<<QString::number(size);
                notes+=QString(" 竖向分隔 %1，第 %2 区，父高 %3。").arg(heights.join('/')).arg(split->indexOf(child)+1).arg(split->height());
            }
            return false;
        }
        for(auto* child=static_cast<QWidget*>(plot);child && child!=main;child=child->parentWidget()){
            auto* split=qobject_cast<QSplitter*>(child->parentWidget());
            if(!split || split->orientation()!=Qt::Vertical || split->indexOf(child)<1)continue;
            auto* grip=split->handle(split->indexOf(child));
            if(!grip || !grip->isVisible())continue;
            const auto start=grip->rect().center();
            if(!ui.slide(grip,start,start+QPoint(0,30),16))return false;
            ui.wait(240);
            manualHeight=plot->height();
            break;
        }
        notes+=QString(" 拖动后高度 %1 px。").arg(manualHeight);
        return manualHeight>=main->height()/4 && manualHeight<initial-10;
    };
    const QString first=cylinder?"正装作动缸 · 行程 (mm)":"J7 轮架铰心 · 反力 Z (N)";
    const QString second=cylinder?"正装作动缸 · 输出力 (N)":"J27 后撑杆与轮架 · 反力 Z (N)";
    auto plotLabels=[&](int count,bool xy){
        auto* plot=main->findChild<MechMainWindow::mCurveWindow*>();
        if(!plot || !plot->isVisible() || !plot->getPlotView())return false;
        auto* qwt=plot->getPlotView()->getQwtPlot();
        if(!qwt)return false;
        QStringList labels;
        for(auto* item:qwt->itemList(QwtPlotItem::Rtti_PlotCurve))
            if(item->isVisible())labels<<item->title().text();
        const auto x=qwt->axisTitle(QwtPlot::xBottom).text();
        const auto y=qwt->axisTitle(QwtPlot::yLeft).text();
        const QString yExpected=!cylinder?"反力 Z (N)":xy?"输出力 (N)":count==1?"行程 (mm)":"数值（单位见图例）";
        notes+=QString(" 图轴 %1 / %2，高 %3，图例 %4。").arg(x,y).arg(plot->height()).arg(labels.join("、"));
        return std::abs(plot->height()-manualHeight)<=3 && x==(xy?first:QString("时间 (s)")) &&
            y==yExpected && labels.size()==count && labels.contains(xy?second:first) &&
            (count==1 || labels.contains(second));
    };

    if(!ui.good || !observe("start") || !open())return fail("运动结果页未打开结果曲线");
    if(!curves() || curves()->count()!=0)return fail("需要没有预置曲线的练习");
    auto* source=combo("motionCurveSourceCombo");
    const QString groupName=cylinder?"机电液系统":"运动副与约束";
    if(!source || !select(source,source->findText(groupName),"source"))return fail("无法选择"+groupName);
    for(int row=0;row<2;++row){
        const int objectId=cylinder?1:(row==0?7:27);
        const auto tag=cylinder?QString(row==0?"stroke-":"force-"):QString("j%1-").arg(objectId);
        const auto name=cylinder?QString("正装作动缸"):QString("J%1 ").arg(objectId);
        auto* object=combo("motionCurveObjectCombo");
        if(!object || ((!cylinder || row==0) && !select(object,object->findData(objectId),tag+"object")) ||
           object->currentData().toInt()!=objectId ||
           !object->currentText().contains(name))return fail(name+"对象选择错误");
        if(auto* group=combo("motionCurveCategoryCombo")){
            const QString category=cylinder?"行程与推力":"基本体受力";
            if((!cylinder || group->currentText()!=category) && !select(group,group->findText(category),tag+"category"))
                return fail(name+category+"不可用");
        }
        // 正装缸的输出力沿副轴为正。两条标量通道共用同一时间基准。
        const QString key=cylinder?(row==0?"Stroke":"Force"):"ReactionForce";
        const QString quantity=cylinder?(row==0?"行程":"输出力"):"反力";
        auto* variable=combo("motionCurveVariableCombo");
        if(!variable || !select(variable,variable->findData(key),tag+(cylinder?"variable":"force")))
            return fail(name+quantity+"不可用");
        if(!cylinder){
            auto* component=combo("motionCurveComponentCombo");
            if(!component || !select(component,component->findText("Z"),tag+"component"))
                return fail(name+"反力 Z 不可用");
        }
        auto* add=ui.visible("motionCurveAddButton");
        if(!reveal(add) || !observe(tag+"ready") || !ui.tap(add))return fail(name+"添加曲线失败");
        if(row==0 && !resizePlot())return fail("曲线窗首次高度或手动调整未通过核对");
        auto* target=combo("motionSignalTargetCombo");
        auto* table=qobject_cast<QTableWidget*>(ui.visible("motionCurveStatsTable"));
        if(!curves() || curves()->count()!=row+1 || request(row)<0 || !target ||
           target->itemData(row).toInt()!=request(row) || !target->itemText(row).contains(name) ||
           !target->itemText(row).contains(quantity) || !table || table->rowCount()!=row+1 ||
           !observe(tag+"plot",1900) || !plotLabels(row+1,false))return fail(name+"曲线与统计目标不一致");
        auto* line=curves()->itemWidget(curves()->item(row));
        auto* title=line?line->findChild<QLabel*>("motionCurveRowTitle"):nullptr;
        if(!title || !title->toolTip().contains(quantity) || !table->item(row,0) ||
           !table->item(row,0)->toolTip().contains(title->toolTip()))return fail(name+"曲线全名提示不完整");
        for(int c=1;c<table->columnCount();++c){
            auto* cell=table->item(row,c);
            if(!cell || table->columnWidth(c)<table->fontMetrics().horizontalAdvance(cell->text())+4)
                return fail(name+"统计值列宽不足");
        }
    }
    const int x=request(0),y=request(1);
    if(x==y || !axis() || axis()->currentData().toInt()!=-1)return fail("时间横轴或请求编号错误");

    // 在本次隔离输出目录另存，避免重复录制时覆盖已有表格。
    QString name=prefix+".csv";
    for(int n=2;out.exists(name);++n)name=prefix+QString("-%1.csv").arg(n);
    auto* button=ui.visible("motionExportCurveCsvBtn");
    if(!reveal(button) || !observe("export"))return fail("无法显示导出数据按钮");
    const bool previous=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QTimer scan;
    bool saved=false;
    QObject::connect(&scan,&QTimer::timeout,&scan,[&]{
        QPointer<QDialog> dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog || !dialog->isVisible())return;
        scan.stop();
        if(auto* browse=qobject_cast<QFileDialog*>(dialog.data())){
            auto* edit=browse->findChild<QLineEdit*>("fileNameEdit");
            auto* buttons=browse->findChild<QDialogButtonBox*>();
            browse->setDirectory(out.absolutePath());
            ui.wait(230);
            saved=buttons && ui.replaceText(edit,name) && observe("save") &&
                ui.tap(buttons->button(QDialogButtonBox::Save));
        }
        if(dialog && dialog->isVisible()){ui.closeDialog(dialog);saved=false;}
    });
    scan.start(80);
    const bool clicked=ui.tap(button);
    scan.stop();
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,previous);
    QFile csv(out.absoluteFilePath(name));
    if(!clicked || !saved || !csv.open(QIODevice::ReadOnly))return fail("未取得导出的 "+name);
    const auto columns=QString::fromUtf8(csv.readLine()).trimmed().split(',');
    if(columns.size()!=3 || columns[0]!="时间(s)" ||
       columns[1]!=(cylinder?first:QString("J7 轮架铰心_ReactForce_Z")) ||
       columns[2]!=(cylinder?second:QString("J27 后撑杆与轮架_ReactForce_Z")))
        return fail("原有 CSV 列名或顺序发生变化");
    int samples=0;
    while(!csv.atEnd()){
        const auto fields=csv.readLine().trimmed().split(',');
        if(fields.size()!=3)return fail("CSV 数据列数错误");
        double values[3];
        for(int i=0;i<3;++i){
            bool ok=false;
            values[i]=fields[i].toDouble(&ok);
            if(!ok || !std::isfinite(values[i]))return fail("CSV 含非数值数据");
        }
        if(std::abs(values[0]-samples*(cylinder?.001:.01))>1e-7)return fail("CSV 时间序列不连续");
        if(cylinder && (samples==159 || samples==310)){
            const double stroke=samples==159?95.2248344:83.2394513;
            const double force=samples==159?-22.3280662:16.7291705;
            notes+=QString(" %1 s 行程 %2 mm，输出力 %3 N。").arg(values[0]).arg(values[1],0,'f',6).arg(values[2],0,'f',6);
            if(std::abs(values[1]-stroke)>.001 || std::abs(values[2]-force)>.01)
                return fail("正装缸同帧行程和输出力与算例基准不符");
        }else if(!cylinder && samples==930){
            notes+=QString(" %1 第 931 帧 %2 s，J7 和 J27 基本体反力 Z 分别为 %3、%4 N。")
                .arg(name).arg(values[0]).arg(values[1],0,'f',5).arg(values[2],0,'f',5);
            if(std::abs(values[1]+17557.5043)>0.1 || std::abs(values[2]-3586.93831)>0.1)
                return fail("9.3 s 同帧载荷与算例基准不符");
        }
        ++samples;
    }
    const int expected=cylinder?361:2401;
    if(samples!=expected)return fail(QString("导出 %1 帧，期望 %2 帧").arg(samples).arg(expected));

    // 通过功能区重开面板，检查横轴编号和剩余纵轴目标，最后回到两条时间曲线。
    if(!select(axis(),axis()->findData(x),"axis") || !observe("xy",2100) || !plotLabels(1,true) || !open())
        return fail("切换或重开 X-Y 关系曲线失败");
    auto* target=combo("motionSignalTargetCombo");
    if(!axis() || axis()->currentData().toInt()!=x || request(0)!=x || request(1)!=y ||
       !target || target->count()!=1 || target->currentData().toInt()!=y || !observe("reopen"))
        return fail("重开后 X-Y 请求编号不一致");
    MechMainWindow::mMotionCurvePanel* panel=nullptr;
    for(auto* w=target->parentWidget();w && !panel;w=w->parentWidget())
        panel=qobject_cast<MechMainWindow::mMotionCurvePanel*>(w);
    auto* restore=panel?panel->findChild<QPushButton*>("motionCurveRestoreTimeBtn"):nullptr;
    if(!restore || restore->text()!="返回原图")return fail("X-Y 恢复按钮未随横轴变化");
    if(!select(axis(),axis()->findData(-1),"time") || target->count()!=2 || !observe("restored",1600) || !plotLabels(2,false))
        return fail("恢复两条时间曲线失败");
    if(restore->text()!="返回时域")return fail("时间横轴恢复按钮异常");
    if(!ui.isRecording() && !cylinder) {
        // 复用本次导出的 J7 基准，核对试验对比和报告的范围一致。
        auto* end=panel->findChild<QLineEdit*>("motionCurveTimeEnd");
        auto* summary=panel->findChild<QLabel*>("motionSignalDiagnosticsLabel");
        QString error;
        auto importReference=[&]{return panel->importTestCsvAndOverlay(csv.fileName(),0,1,nullptr,&error);};
        AnalysisReportPayload payload;
        auto report=[&](bool expected){
            return panel->buildAnalysisReportPayload(payload,&error) && payload.testComparison.valid==expected;
        };
        if(!end || !summary || !importReference() || !report(true))return fail("未能复用全时段对比 "+error);
        restore->click();
        if(!report(true) || !summary->isHidden())return fail("恢复原图时有效对比丢失");
        end->setText("9");
        QMetaObject::invokeMethod(end,"editingFinished");
        if(!summary->isHidden() || !report(false))return fail("截短时段后仍保留旧对比");
        if(!importReference() || !report(true))return fail("截短时段后无法重新对比 "+error);
        target->setCurrentIndex(1);
        if(!summary->isHidden() || !report(false))return fail("改选 J27 后仍保留 J7 对比");
        end->setText("24");
        QMetaObject::invokeMethod(end,"editingFinished");
        notes+=" 已核对 24 s、9 s 和目标切换后的报告对比。";
    }
    notes+=QString(" 已核对 %1 帧及重开后的横轴 %2 编号 %3、纵轴 %4 编号 %5。")
        .arg(samples).arg(cylinder?"行程":"J7").arg(x).arg(cylinder?"输出力":"J27").arg(y);
    return ui.good;
}

inline bool curveActions(QWidget* main,int id,const QDir& out,QString& notes)
{
    return id==24 && pairCurveActions(main,id,out,notes);
}

inline bool cylinderCurveActions(QWidget* main,int id,const QDir& out,QString& notes)
{
    return id==21 && pairCurveActions(main,id,out,notes);
}
}
