#pragma once
#include "TrialAdvanced.h"
#include "MotionTrial.h"
#include "MotionMeasurementPanels.h"
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>

namespace MxMotionExt::Trial {
inline bool verifyMateJointCase(QWidget* main,const QDir& out,int caseId,QString& info) {
    auto* model=activeMeasurementModel();
    const auto before=measurementDocument();
    if(!model || !before.collection("joints").isEmpty()){
        info="试装模型应从未建副状态开始。";return false;
    }
    const int revolute=caseId==1?1:caseId==2?4:caseId==3?0:6;
    const int cylindrical=caseId==4?1:0;
    const int spherical=caseId==3?2:0;
    const int expected=revolute+cylindrical+spherical;
    bool chosen=false,duplicate=false;
    QTimer driver;
    QObject::connect(&driver,&QTimer::timeout,&driver,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d || d->objectName()!="mxMateJoints")return;
        driver.stop();
        auto* tree=d->findChild<QTreeWidget*>("mxMateJointList");
        auto* make=d->findChild<QPushButton*>("mxCreateMateJoints");
        auto* all=d->findChild<QCheckBox*>("mxMateJointAll");
        if(!tree || !make || !all || make->isEnabled()){d->reject();return;}
        if(chosen) {
            duplicate=!all->isEnabled();
            d->reject();return;
        }
        all->click();
        int checked=0;
        for(int i=0;i<tree->topLevelItemCount();++i) {
            auto* item=tree->topLevelItem(i);
            if(item->checkState(0)==Qt::Checked)++checked;
            else info+=item->text(1)+" "+item->text(2)+" ";
        }
        d->grab().save(out.filePath(QString("%1-mate-joints.png").arg(caseId,2,10,QLatin1Char('0'))));
        chosen=make->isEnabled() && checked==expected;
        if(chosen)make->click();else d->reject();
    });
    driver.start(80);
    openAdvanced("mateJoints",main);
    driver.stop();
    const auto after=measurementDocument();
    QStringList types;
    for(const auto& v:after.collection("joints"))types<<v.toObject().value("jointType").toString();
    bool ok=chosen && types.size()==expected && types.count("Revolute")==revolute &&
        types.count("Cylindrical")==cylindrical && types.count("Spherical")==spherical &&
        after.bodyPartBindings==before.bodyPartBindings &&
        before.root.value("assemblyOffsets")==after.root.value("assemblyOffsets");
    if(chosen && !types.isEmpty()) {
        driver.start(80);
        openAdvanced("mateJoints",main);
        driver.stop();
        const bool restored=undoTrialEdit(model);
        const auto undo=measurementDocument();
        ok=ok && restored && duplicate && undo.collection("joints").isEmpty() &&
            undo.bodyPartBindings==before.bodyPartBindings;
    }
    info=QString("绑定 %1，新增 %2 · ").arg(before.bodyPartBindings.size()).arg(types.size())+types.join(", ")+
         (ok?QString():QString(" 重复保护 %1 ").arg(duplicate)+info);
    return ok;
}
}
