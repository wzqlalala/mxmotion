#pragma once
#pragma execution_character_set("utf-8")
#include <QApplication>
#include <QPushButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QFileDialog>
#include <QLineEdit>
#include <QSpinBox>
#include <QElapsedTimer>

namespace MxMotionExt {
// 由后台试用回归启动，仅在本进程内选择临时输出。通过面板菜单触发真正的保存回调。
template<class Trigger>
bool saveCableDialog(const QString& path,QTimer& guard,Trigger trigger,QFileDialog::AcceptMode mode=QFileDialog::AcceptSave) {
    const bool previous=QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs,true);
    const bool active=guard.isActive();guard.stop();
    QTimer chooser;
    int ticks=0;
    QObject::connect(&chooser,&QTimer::timeout,&chooser,[&]{
        auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ++ticks;
        if (!dialog || !dialog->isVisible()) return;
        if (ticks>=30) {dialog->reject();return;}
        if (dialog->acceptMode()!=mode) {dialog->reject();return;}
        auto* edit=dialog->findChild<QLineEdit*>("fileNameEdit");
        if (!edit) {dialog->reject();return;}
        edit->setText(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()));
        const auto files=dialog->selectedFiles();
        if (files.size()==1 && QFileInfo(files.first()).absoluteFilePath()==QFileInfo(path).absoluteFilePath()) {
            static_cast<QDialog*>(dialog)->accept();
        } else if (ticks==3) {
            QFile reason(path+".log");
            if(reason.open(QIODevice::WriteOnly))reason.write(QString("未匹配文件名，选择数量 %1，目标 %2\n").arg(files.size()).arg(QFileInfo(path).fileName()).toUtf8());
        }
    });
    chooser.start(90);trigger();chooser.stop();
    if (active) guard.start();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs,previous);
    return QFileInfo(path).size()>80;
}
inline bool saveCableEnvelopeAction(QMenu* menu,const QString& token,const QString& path,QTimer& guard) {
    if (!menu || QFileInfo::exists(path)) return false;
    QMetaObject::invokeMethod(menu,"aboutToShow",Qt::DirectConnection);
    QAction* item=nullptr;
    for(auto* v:menu->actions()) if(v->text().contains(token)) {item=v;break;}
    if (!item || !item->isEnabled()) return false;
    return saveCableDialog(path,guard,[item]{item->trigger();});
}
inline bool saveCableNodes(QWidget* root,const QString& path,QTimer& guard) {
    auto* group=root?root->findChild<QWidget*>("motionCableStudy"):nullptr;
    if (!group) return false;
    auto* src=group->findChild<QComboBox*>("mxCableStudySource");
    auto* btn=group->findChild<QPushButton*>("mxCableStudyPath");
    if (!src || src->findData(0)<0 || !btn) return false;
    src->setCurrentIndex(src->findData(0));
    return src->currentData()==QVariant(0) && btn->isVisible() && btn->isEnabled() &&
           !QFileInfo::exists(path) && saveCableDialog(path,guard,[btn]{btn->click();});
}
template<class Wait,class Test,class Shot,class Insert>
void verifyCableEnvelope(QWidget* root,const QString& code,const QDir& dir,Wait wait,Test test,Shot shot,
                         Insert insert,QTimer& guard) {
    if (!root) {test(false,code+" 线缆包络面板","属性区不存在");return;}
    QWidget* p=root->objectName()=="mxMotionGeometryPanel"?root:nullptr;
    for (auto* w:root->findChildren<QWidget*>("mxMotionGeometryPanel")) if (w->isVisible()) {p=w;break;}
    if (!p) {test(false,code+" 线缆包络面板","面板未打开");return;}
    auto* method=p->findChild<QComboBox*>("mxSweepSource");
    auto* cables=p->findChild<QComboBox*>("mxSweepCable");
    auto* size=p->findChild<QComboBox*>("mxCableSweepAccuracy");
    auto* rigid=p->findChild<QComboBox*>("mxSweepAccuracy");
    auto* stride=p->findChild<QSpinBox*>("mxSweepStride");
    auto* preview=p->findChild<QCheckBox*>("mxSweepPreview");
    auto* check=p->findChild<QCheckBox*>("mxSweepCheck");
    auto* start=p->findChild<QSpinBox*>("mxGeometryFirst");
    auto* end=p->findChild<QSpinBox*>("mxGeometryLast");
    auto* apply=p->findChild<QPushButton*>("mxBuildMotionGeometry");
    auto* keep=p->findChild<QPushButton*>("mxInsertMotionGeometry");
    auto* label=p->findChild<QLabel*>("mxGeometryDetails");
    auto* table=p->findChild<QPushButton*>("mxGeometryTable");
    auto* step=p->findChild<QPushButton*>("mxGeometryStep");
    auto* more=p->findChild<QPushButton*>("mxGeometryMore");
    if(!method||!cables||!size||!rigid||!stride||!preview||!check||!start||!end||
       !apply||!keep||!label||!table||!step) {test(false,code+" 线缆包络控件","控件缺失");return;}
    method->setCurrentIndex(method->findText("柔性线缆"));
    wait(70);
    const bool twin=code=="27" || code=="28";
    const int id=code=="28"?1:0;
    cables->setCurrentIndex(cables->findData(id));
    const auto variant=qEnvironmentVariable("MX_TRIAL_DIAMETER_CASE");
    if (variant=="missing" || variant=="zero") {
        wait(80);
        test(!apply->isEnabled() && !table->isEnabled() && !step->isEnabled() && label->text().contains("检查外径"),
             code+" 未指定外径时停用包络",label->text());
        shot(p,"envelope-disabled");
        return;
    }
    const bool ready=cables->currentIndex()>=0 && cables->count()==(twin?2:1) &&
        method->currentIndex()==3 && cables->isVisibleTo(p) && !stride->isVisibleTo(p) &&
        size->isVisibleTo(p) && !rigid->isVisibleTo(p) && !check->isVisibleTo(p) &&
        size->currentIndex()==1 && apply->isEnabled() && !table->isEnabled();
    test(ready,code+" 线缆专用选择与精度",method->currentText()+" "+cables->currentText()+" "+size->currentText());
    if (!ready)return;
    auto calculate=[&] {
        apply->click();
        QElapsedTimer clock;clock.start();
        while(p->property("calculating").toBool() && clock.elapsed()<115000) wait(25);
        wait(200);
        return step->isEnabled() && table->isEnabled() && label->text().contains("采样");
    };
    const bool done=calculate();
    test(done && (code!="24" || label->text().contains("外接圆")),code+" 逐帧线缆运动包络",label->text());
    if(!done)return;
    shot(p,"envelope");
    preview->click();wait(120);shot(p,"envelope-off");
    preview->click();wait(180);
    auto menu=more?more->menu():table->menu();
    const auto file=[&](const QString& section){return dir.filePath(code+"-envelope-"+section);};
    const bool samples=saveCableEnvelopeAction(menu,"线缆采样点",file("stations.csv"),guard);
    const bool shell=saveCableEnvelopeAction(menu,more?"外表面三角形":"外表面顶点",file("surface.csv"),guard);
    const bool stl=saveCableEnvelopeAction(more?menu:step->menu(),"STL",file("body.stl"),guard);
    const bool metadata=saveCableEnvelopeAction(menu,"JSON",file("info.json"),guard);
    test(samples && shell && stl && metadata,code+" 采样点、外表面、STL 和说明",
        QString("%1 %2 %3 %4  ").arg(samples).arg(shell).arg(stl).arg(metadata)+label->text());
    start->setValue(2);wait(50);
    const bool stale=!table->isEnabled() && !step->isEnabled() && !keep->isEnabled();
    method->setCurrentIndex(0);wait(70);
    test(stale && rigid->isVisibleTo(p) && !cables->isVisibleTo(p) && !size->isVisibleTo(p) &&
         stride->isVisibleTo(p) && check->isVisibleTo(p),code+" 变更区间与切回刚体清除预览",label->text());
    method->setCurrentIndex(3);size->setCurrentIndex(0);end->setValue(11);
    const bool shortOk=calculate();
    QString why=label->text();
    const bool inserted=shortOk && keep->isEnabled() && insert(keep,why);
    test(inserted,code+" 短时段快速包络加入装配",why);
}
} // namespace MxMotionExt
