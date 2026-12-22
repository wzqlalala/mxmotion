#pragma once
#include "MxMateJointRules.h"
#include "TrialAdvanced.h"
#include "MotionTrial.h"
#include "MotionJsonBridge.h"
#include "BaseMotionPrepare.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include <QComboBox>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QLabel>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPushButton>
#include <QSpinBox>
#include <QCheckBox>
#include <QFileDialog>
#include <QGroupBox>
#include <QScrollArea>
#include <QHeaderView>
#include <QTableWidget>
#include <QTimer>
#include <QGuiApplication>
#include <QScreen>
#include <QFile>
#include <QSaveFile>
#include <QDir>
#include <QtConcurrent/QtConcurrentRun>
#include <QProgressDialog>
#include <QFutureWatcher>
#include <QEventLoop>
#include <atomic>
#include <memory>
namespace MxMotionExt::Trial {
using namespace MotionOcc;
using Model=ModelData::mModelData;
using Dialog=MechMainWindow::mFramelessDialog;
using Notice=MechMainWindow::mFramelessMessageBox;
struct Context {
    QWidget* parent;
    Model* model;
    MotionModelRecord& rec;
    NativeMotionDocument doc;
    int scenario;
    QString stepFile() const {
        auto name=doc.root["geometryExchange"].toObject()["stepFile"].toString();
        if (!name.isEmpty() && QDir::isRelativePath(name)) name=QDir(doc.baseDirectory).filePath(name);
        return QFileInfo(name).isFile()?name:MotionModelStore::resolveSourceCadPath(rec);
    }
    void commit(const QString& what) {commitTrialEdit(model,doc,what);}
    void warn(const QString& text) const {Notice::warning(parent,"机构分析",text);}
};
inline void updateRow(NativeMotionDocument& doc,QString group,const QJsonObject& row) {
    auto data=doc.root.value("motionData").toObject();
    auto list=data[group].toArray();
    int index=0;
    while(index<list.size() && list[index].toObject()["id"]!=row["id"]) ++index;
    if(index==list.size())list.append(row);
    else list[index]=row;
    data[group]=list;
    doc.root["motionData"]=data;
}
inline QComboBox* choices(const NativeMotionDocument& doc,QString group,int id=-1,bool world=false) {
    auto* b=new QComboBox;
    if(world)b->addItem("世界坐标系",-1);
    const auto labels=MxMateJoints::objectLabels(doc.collection(group),"未命名");
    for(const auto& v:doc.collection(group)){
        auto row=v.toObject();
        if(!row.value("enabled").toBool(true))continue;
        int key=row["id"].toInt(-1);
        b->addItem(labels.value(key),key);
    }
    if(b->findData(id)>=0)b->setCurrentIndex(b->findData(id));
    return b;
}
inline QSpinBox* integer(int v,int lo,int hi) {
    auto* box=new QSpinBox;box->setRange(lo,hi);box->setValue(v);return box;
}
inline QLineEdit* number(double v) {return new QLineEdit(QString::number(v,'g',12));}
inline QWidget* row(std::initializer_list<QWidget*> items) {
    auto* panel=new QWidget;auto* layout=new QHBoxLayout(panel);layout->setContentsMargins(0,0,0,0);
    for(auto* item:items)layout->addWidget(item);
    return panel;
}
struct Form {
    Dialog dialog;
    QWidget* body=new QWidget;
    QVBoxLayout* root=new QVBoxLayout(body);
    QFormLayout* fields=new QFormLayout;
    QLabel* status=new QLabel;
    QDialogButtonBox* buttons=new QDialogButtonBox;
    Form(QWidget* owner,const QString& title,const QString& id,int w=580,int h=480):dialog(owner){
        dialog.setWindowTitle(title);dialog.setObjectName(id);
        // 首次打开时保留标题栏和底部操作区，窗口跨屏时采用所属工作区。
        auto* top=owner?owner->window():nullptr;
        const QRect bounds=top && top->isVisible()?QRect(top->mapToGlobal({}),top->size()):QRect();
        auto* screen=bounds.isValid()?QGuiApplication::screenAt(bounds.center()):nullptr;
        if(!screen)screen=QGuiApplication::primaryScreen();
        QRect room=screen?screen->availableGeometry():bounds;
        if(bounds.isValid() && room.intersects(bounds))room=room.intersected(bounds);
        if(room.isValid()) {
            dialog.resize(qBound(qMin(w,460),room.width()-42,w),qBound(qMin(h,360),room.height()-76,h));
            QTimer::singleShot(0,&dialog,[this,room]{
                if(!room.contains(dialog.frameGeometry()))
                    dialog.move(room.center()-dialog.rect().center());
            });
        } else dialog.resize(w,h);
        root->setSpacing(8);root->setContentsMargins(12,12,12,12);
        fields->setSpacing(6);fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        root->addLayout(fields);root->addStretch(1);
        status->setWordWrap(true);status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        root->addWidget(status);root->addWidget(buttons);
        auto* close=buttons->addButton("关闭",QDialogButtonBox::RejectRole);
        QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::reject);
        dialog.setContentWidget(body);
    }
    QPushButton* button(const QString& label) {
        auto* b=buttons->addButton(label,QDialogButtonBox::ActionRole);
        b->setMinimumHeight(26);b->setAutoDefault(false);return b;
    }
};
template<class F> bool background(QWidget* parent,const QString& text,F action) {
    QProgressDialog bar(text,"取消",0,100,parent);
    bar.setWindowModality(Qt::WindowModal);
    bar.setMinimumDuration(0);bar.setAutoClose(false);bar.setAutoReset(false);
    std::atomic_bool stop{false};
    std::atomic_int progress{0};
    auto task=QtConcurrent::run([&]{return action(stop,progress);});
    QFutureWatcher<bool> watcher;
    QEventLoop loop;
    QObject::connect(&watcher,&QFutureWatcher<bool>::finished,&loop,&QEventLoop::quit);
    QObject::connect(&bar,&QProgressDialog::canceled,&loop,[&]{stop=true;});
    QTimer update;
    QObject::connect(&update,&QTimer::timeout,&loop,[&]{if(!stop)bar.setValue(progress.load());});
    update.start(60);watcher.setFuture(task);
    if(!task.isFinished())loop.exec();
    return !stop && task.result();
}
void geometryPanel(Context&,bool sweep=false);
void pressurePanel(Context&,int initial=-2);
void assemblyPanel(Context&);
void datumPanel(Context&,int initial=-1);
void referencesPanel(Context&);
void studyPanel(Context&);
void flexPanel(Context&);
}
