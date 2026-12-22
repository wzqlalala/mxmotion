#pragma execution_character_set("utf-8")
#include "MotionTrialRibbon.h"
#include "MxMateJointRules.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "TrialAdvanced.h"
#include "mRibbonButton.h"
#include <QToolButton>
#include <QMenu>

namespace MxMotionExt {
static QMenu* setupMotionMenu(QToolButton* button) {
    auto* menu=new QMenu(button);
    menu->setMinimumWidth(214);
    button->setMenu(menu);
    button->setPopupMode(QToolButton::MenuButtonPopup);
    if(auto* rb=qobject_cast<MechMainWindow::mRibbonButton*>(button)) {
        // 工作台分动按钮自行绘制箭头，右侧区域发出独立的下拉信号。
        rb->setHasArrow(true);
        QObject::connect(rb,&MechMainWindow::mRibbonButton::dropClicked,
                         rb,&MechMainWindow::mRibbonButton::showMenu,Qt::UniqueConnection);
    }
    // 预留独立的箭头区域，避免窄按钮挤压长名称。
    button->setMinimumWidth(qMax(button->minimumWidth(),button->fontMetrics().horizontalAdvance(button->text())+32));
    return menu;
}

void installLoadTransferMenu(QToolButton* button) {
    if(!button)return;
    auto* menu=setupMotionMenu(button);
    button->setToolTip(QStringLiteral("导出连接点载荷或构件静力工况。点击右侧箭头可导入结构工况。"));
    menu->addAction(QStringLiteral("载荷与工况导出"),button,&QToolButton::click);
    auto* load=menu->addAction(QStringLiteral("导入结构工况"));
    load->setObjectName("mxOpenLoadImport");
    load->setData(1);
    QObject::connect(load,&QAction::triggered,button,[]{
        if(auto* hub=MotionPanelHub::instance())hub->openLoadImportPanel();
    });
}

void installTrialEditMenu(QToolButton* button,QWidget* owner,const QString& command) {
    if(!button)return;
    auto* menu=setupMotionMenu(button);
    menu->addAction("新建"+button->text()+"…");
    QObject::connect(menu,&QMenu::aboutToShow,menu,[button,menu,owner,command]{
        menu->clear();
        menu->addAction("新建"+button->text()+"…",button,&QToolButton::click);
        const auto* model=activeMeasurementModel();
        if(!model)return;
        const auto doc=measurementDocument();
        bool first=true;
        const auto append=[&first,owner,menu,button,model,command](const QString& group,const QJsonObject& obj) {
            const auto id=obj["id"].toInt(-1);
            if(id<0)return;
            if(first){menu->addSeparator();first=false;}
            const auto label=obj["name"].toString(button->text()).replace("&","&&");
            auto* item=menu->addAction(MxMateJoints::cleanLabel(label,button->text()));
            item->setData(id);item->setProperty("mxDomain",group);
            QObject::connect(item,&QAction::triggered,menu,[owner,model,id,group,command]{
                if(activeMeasurementModel()!=model)return;
                if(command=="custom"){
                    const auto row=measurementDocument().entity(group,id);
                    if(row.isEmpty())return;
                    // 已指定另一套方向或载荷表的常规力元继续使用完整编辑器，保留全部属性。
                    if(row.value("directionMode").toInt()!=0 || row.value("axisMode").toInt()!=0 ||
                       row.contains("forceTable") || row.contains("torqueTable") || row.contains("timeTable"))
                        MotionPanelHub::instance()->openEditVectorForce(id);
                    else MotionPanelHub::instance()->openCustomForce(group,id);
                }else openAdvanced(command+":"+QString::number(id),owner);
            });
        };
        if(command=="custom"){
            for(const auto* group:{"scalarForces","scalarTorques","threePointForces","threePointTorques"})
                for(const auto& v:doc.collection(group))append(group,v.toObject());
        }else if(command=="road" || command=="tire"){
            const auto section=doc.root.value("pluginExtensions").toObject()["vehicle"].toObject();
            for(const auto& v:section["entities"].toArray()){
                const auto item=v.toObject();
                if(item["kind"].toInt()==(command=="road"?2:1))append("vehicle",item);
            }
        }else if(command=="assembly"){
            for(const auto& v:doc.root.value("assemblyOffsets").toArray())append("assemblyOffsets",v.toObject());
        }else{
            for(const auto& v:doc.collection("vectorForces")){
                const auto row=v.toObject();
                if(command=="aero"?row["loadType"]=="Aerodynamic":
                  row["loadType"]!="Aerodynamic" && row.contains("pressureFace"))append("vectorForces",row);
            }
        }
    });
}
}
