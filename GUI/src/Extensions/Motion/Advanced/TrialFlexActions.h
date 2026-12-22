#pragma once
#pragma execution_character_set("utf-8")
#include "TrialDesktopActions.h"
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QStorageInfo>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <cmath>

namespace MxMotionExt::Trial {

// 只读取本次从界面另存的文件。用计算模型窗口中的节点号核对两种格式的固定边界。
inline bool checkTrialFlexDeck(const QString& path,const QSet<int>& fixed)
{
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly|QIODevice::Text))return false;
    const auto text=file.readAll();
    if(!text.contains("MX_UNITS=N,MM,S,TONNE\n") || !text.contains("MX_MODES 6 0\n") ||
       !text.contains("MX_PORT 1 J0\n") || !text.contains("MX_PORT 2 J1 J2\n"))return false;
    if(path.endsWith(".bdf")){
        if(!text.contains("SOL 103\n") || !text.contains("PARAM,POST,-1\nPARAM,COUPMASS,-1\n") ||
           text.count("\nGRID*")!=255 || text.count("\nCTETRA,")!=672 ||
           text.count("\nSPC1,")!=fixed.size() || !text.endsWith("ENDDATA\n"))return false;
        for(int node:fixed)if(!text.contains("\nSPC1,7,123,"+QByteArray::number(node)+"\n"))return false;
    }else{
        const int nodes=text.indexOf("*NODE,NSET=ALLNODES\n");
        const int cells=text.indexOf("*ELEMENT,TYPE=C3D4,ELSET=STRUCTURE\n");
        const int section=text.indexOf("*SOLID SECTION,");
        const int boundary=text.indexOf("*BOUNDARY\n");
        const int step=text.indexOf("*STEP\n*FREQUENCY\n6\n");
        if(nodes<0 || cells<=nodes || section<=cells || boundary<=section || step<=boundary ||
           text.mid(nodes,cells-nodes).count('\n')!=256 || text.mid(cells,section-cells).count('\n')!=673 ||
           !text.endsWith("*NODE FILE\nU\n*END STEP\n"))return false;
        const auto constraints=text.mid(boundary,step-boundary);
        if(constraints.count('\n')!=fixed.size()+1)return false;
        for(int node:fixed)if(!constraints.contains("\n"+QByteArray::number(node)+",1,3,0.\n"))return false;
    }
    return true;
}

inline bool checkTrialFlexModes(const QString& path,QTableWidget* frequencies)
{
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly|QIODevice::Text) || !file.readLine().startsWith(
        "basis,mode,frequency_hz,node_index_0,x_mm,y_mm,z_mm,phi_x_raw,phi_y_raw,phi_z_raw,"
        "phi_x_normalized,phi_y_normalized,phi_z_normalized"))return false;
    for(int i=0;i<6;++i){
        const auto* item=frequencies->item(i,1);
        const double hz=item?item->text().toDouble():0.;
        if(!(hz>0.) || !std::isfinite(hz))return false;
        double peak=0.;
        for(int n=0;n<255;++n){
            const auto fields=file.readLine().trimmed().split(',');
            if(fields.size()<13 || fields[0]!="FixedInterface" || fields[1]!=QByteArray::number(i+1) ||
               fields[3]!=QByteArray::number(n))return false;
            double v[13]{};
            for(int c=2;c<13;++c){
                bool ok=false;
                v[c]=fields[c].toDouble(&ok);
                if(!ok || !std::isfinite(v[c]))return false;
            }
            if(std::abs(v[2]-hz)>1.e-8*hz)return false;
            peak=qMax(peak,std::hypot(v[10],v[11],v[12]));
        }
        if(std::abs(peak-1.)>1.e-9)return false;
    }
    return file.atEnd();
}

inline bool flexActions(QWidget* main,const QDir& out,QString& notes)
{
    DesktopActions ui(main,out,"18-interface",notes);
    auto observe=[&](const QString& tag,int ms=1200){ui.settle(ms);return ui.save(tag);};
    // 打开计算模型后还会进入一层“另存为”。只在本次点击产生的新模态窗口里操作。
    auto modal=[&](QWidget* button,auto action){
        QPointer<QWidget> parent=QApplication::activeModalWidget();
        QTimer scan;
        bool ok=false;
        QObject::connect(&scan,&QTimer::timeout,&scan,[&]{
            QPointer<QDialog> d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d || d==parent || !d->isVisible())return;
            scan.stop();
            ui.wait(130);
            if(!d || !d->isVisible())return;
            ok=action(d.data());
            if(d && d->isVisible() && !ui.closeDialog(d))ok=false;
        });
        scan.start(80);
        const bool clicked=ui.tap(button);
        scan.stop();
        return clicked && ok && ui.good;
    };
    auto* groups=ui.ribbon("柔性体","mxFlexGroupsCommand");
    ui.settle();
    if(!modal(groups,[&](QDialog* d){
        auto* t=d->findChild<QTableWidget*>("mxInterfaceAssignments");
        auto* status=d->findChild<QLabel*>("mxInterfaceFeedback");
        ui.settle(850);
        return t && t->rowCount()==3 && status && ui.tap(d->findChild<QPushButton*>("mxCheckFlexGroups")) &&
               observe("groups",1700) && status->text().contains("组 2 有 16 个节点");
    })){notes+=" 共点分组检查失败。";return false;}
    notes+=" 共点识别通过。";

    // 录像只展示本练习文件，另存成功后原样保留到本次输出目录，重复执行不覆盖旧文件。
    const QString root=ui.isRecording()?QStorageInfo(out.absolutePath()).rootPath():QDir::tempPath();
    QTemporaryDir work(QDir(root).filePath("MxSim.Motion-XXXXXX"));
    if(!work.isValid() || !QDir().mkpath(work.filePath("柔性体计算")))return false;
    const QDir folder(work.filePath("柔性体计算"));
    auto save=[&](QPushButton* button,const QString& tag,const QString& name){
        auto target=name;
        for(int i=2;out.exists(target);++i)
            target=QFileInfo(name).completeBaseName()+QString("-%1.").arg(i)+QFileInfo(name).suffix();
        const auto path=folder.absoluteFilePath(target);
        const bool old=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,true);
        const bool saved=modal(button,[&](QDialog* dialog){
            auto* picker=qobject_cast<QFileDialog*>(dialog);
            if(!picker || picker->acceptMode()!=QFileDialog::AcceptSave)return false;
            picker->setSidebarUrls({QUrl::fromLocalFile(folder.absolutePath())});
            picker->setDirectory(folder.absolutePath());
            ui.wait(230);
            auto* edit=picker->findChild<QLineEdit*>("fileNameEdit");
            auto* buttons=picker->findChild<QDialogButtonBox*>();
            if(!buttons || !ui.replaceText(edit,target) || picker->selectedFiles().size()!=1 ||
               QFileInfo(picker->selectedFiles().first()).absoluteFilePath()!=path || QFile::exists(path) ||
               !observe(tag+"-save",850))return false;
            return ui.tap(buttons->button(QDialogButtonBox::Save)) && !picker->isVisible() &&
                   picker->result()==QDialog::Accepted;
        });
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,old);
        const auto kept=out.absoluteFilePath(target);
        if(!saved || !QFile::copy(path,kept) || !observe(tag+"-saved",1000)){
            notes+=" 导出失败 "+target+"。";return QString();
        }
        notes+=" 已保存 "+target+"。";
        return kept;
    };
    if(!modal(ui.ribbon("柔性体","mxFlexDeckCommand"),[&](QDialog* d){
        auto* t=d->findChild<QTableWidget*>("mxFlexDeckPorts");
        auto* f=d->findChild<QComboBox*>("mxFlexDeckFormat");
        auto* button=d->findChild<QPushButton*>("mxFlexSaveDeck");
        auto* status=d->findChild<QLabel*>("mxFlexDeckStatus");
        if(!t || t->rowCount()!=2 || !t->item(1,1) || !t->item(1,1)->text().contains("、") ||
           !f || f->currentData()!="bdf" || !button || !status)return false;
        QSet<int> fixed;
        for(int r=0;r<2;++r){
            if(!t->item(r,2) || t->item(r,2)->text()!="16" || !t->item(r,3))return false;
            const auto ids=t->item(r,3)->text().split(',');
            if(ids.size()!=16)return false;
            for(const auto& id:ids)fixed.insert(id.toInt());
        }
        if(fixed.size()!=32 || fixed.contains(0))return false;
        notes+=" 两组接口各 16 个节点，第二组由两个运动副共用。";
        auto exportDeck=[&](const QString& format){
            if(f->currentData().toString()!=format || !observe(format))return false;
            const auto path=save(button,format,"18-board."+format);
            return !path.isEmpty() && status->text()=="已导出 "+QFileInfo(path).fileName() &&
                   checkTrialFlexDeck(path,fixed);
        };
        if(!exportDeck("bdf") || !ui.tap(f,{f->width()-11,f->height()/2}))return false;
        auto* list=f->view();
        const auto idx=f->model()->index(f->findData("inp"),f->modelColumn(),f->rootModelIndex());
        if(!list || !list->isVisible() || !idx.isValid())return false;
        const auto hit=list->visualRect(idx).intersected(list->viewport()->rect());
        const bool selected=!hit.isEmpty() && ui.tap(list->viewport(),hit.center());
        if(list->isVisible())ui.key(list,Qt::Key_Escape);
        return selected && exportDeck("inp");
    })){notes+=" 固定接口计算文件核对失败。";return false;}
    notes+=" BDF、INP 均为 255 节点、672 个四面体，固定节点与界面一致。";

    if(!ui.tap(ui.ribbon("柔性体","模态检查器")))return false;
    ui.wait(250);
    QPointer<QDialog> dialog=qobject_cast<QDialog*>(ui.visible("mxModeInspectorDialog"));
    if(!dialog)return false;
    auto* freq=dialog->findChild<QTableWidget*>("mxModeInspectorFreqTable");
    bool modes=freq && freq->rowCount()==6 && observe("modes",1300) &&
        ui.tap(freq->viewport(),freq->visualRect(freq->model()->index(2,0)).center()) &&
        freq->currentRow()==2 && observe("mode3",1450);
    if(modes){
        const auto path=save(dialog->findChild<QPushButton*>("mxModeInspectorExport"),"modes","18-modes.csv");
        modes=!path.isEmpty() && dialog && freq->currentRow()==2 && checkTrialFlexModes(path,freq);
        if(modes)notes+=QString(" 第 3 阶 %1 Hz，已核对 6 阶频率和 1530 行振型数据。").arg(freq->item(2,1)->text());
    }
    if(!modes)notes+=" 六阶振型或第 3 阶选择核对失败。";
    return dialog && ui.closeDialog(dialog) && modes && ui.good;
}
}
