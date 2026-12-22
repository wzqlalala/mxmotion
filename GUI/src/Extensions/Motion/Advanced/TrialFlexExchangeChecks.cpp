#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "mMechMainWindow.h"
#include "IRibbonHost.h"
#include <QApplication>
#include <QFile>
#include <QToolButton>
#include <QMouseEvent>
#include <QPointer>
#include <QElapsedTimer>

namespace MxMotionExt {
namespace {
void settle(int ms=60){
    QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();
}
bool clickButton(QAbstractButton* b) {
    if(!b || !b->isEnabled() || !b->isVisible())return false;
    const auto p=b->rect().center();
    auto mouse=[&](QEvent::Type kind,Qt::MouseButtons buttons){
        QMouseEvent e(kind,p,b->mapToGlobal(p),Qt::LeftButton,buttons,Qt::NoModifier);
        QApplication::sendEvent(b,&e);
    };
    mouse(QEvent::MouseButtonPress,Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease,Qt::NoButton);
    return true;
}
bool saveFromDialog(QWidget* parent,const QString& name,const QString& path) {
    const auto target=QFileInfo(path).absoluteFilePath();
    QObject scope;
    bool accepted=false;
    QTimer::singleShot(180,&scope,[&]{
        auto* picker=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if(!picker)return;
        picker->setDirectory(QFileInfo(target).absolutePath());
        settle(70);
        auto* nameEdit=picker->findChild<QLineEdit*>("fileNameEdit");
        if(!nameEdit){picker->reject();return;}
        nameEdit->setText(QFileInfo(target).fileName());
        settle(40);
        if(picker->selectedFiles().isEmpty() || QFileInfo(picker->selectedFiles().first()).absoluteFilePath()!=target){
            picker->reject();return;
        }
        QTimer::singleShot(1200,picker,[picker]{
            if(auto* active=qobject_cast<QDialog*>(QApplication::activeModalWidget());active && active!=picker)active->reject();
            picker->reject();
        });
        QMetaObject::invokeMethod(picker,"accept",Qt::DirectConnection);
        accepted=picker->result()==QDialog::Accepted;
        if(!accepted)picker->reject();
    });
    const bool result=clickButton(parent->findChild<QPushButton*>(name));
    return result && accepted && QFileInfo(target).size()>50;
}
}

bool verifyFlexExchange(QWidget* main,const QDir& dir,QString& detail,
                        const std::function<bool(const QString&,bool)>& capture) {
    auto* host=MechMainWindow::mMechMainWindow::getInstance()->getRibbonHost();
    if(!host)return false;
    host->switchToPage("柔性体");
    settle();
    auto clickCommand=[&](const QString& id){
        for(auto* button:main->findChildren<QToolButton*>())
            if(button->isVisible() && (button->property("mxActionId").toString()==id || button->text()==id))
                return clickButton(button);
        return false;
    };
    const bool old=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto silent=qApp->property("mxmotion_silent_ui");
    qApp->setProperty("mxmotion_silent_ui",true);
    bool groups=false,bdf=false,inp=false,csv=false,deck=false,checked=false;
    {
        QObject scope;
        QTimer::singleShot(170,&scope,[&]{
            auto* w=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!w)return;
            auto* label=w->findChild<QLabel*>("mxInterfaceFeedback");
            auto* table=w->findChild<QTableWidget*>("mxInterfaceAssignments");
            if(table && table->rowCount()==3 && label && clickButton(w->findChild<QPushButton*>("mxCheckFlexGroups"))){
                settle();
                groups=label->text().contains("组 2 有 16 个节点") && w->grab().save(dir.filePath("sleeves-ribbon-groups.png"));
            }
            w->reject();
        });
        if(!clickCommand("mxFlexGroupsCommand"))detail+="共点识别按钮不可用。";
    }
    {
        QObject scope;
        QTimer::singleShot(170,&scope,[&]{
            auto* w=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!w)return;
            auto* ports=w->findChild<QTableWidget*>("mxFlexDeckPorts");
            auto* format=w->findChild<QComboBox*>("mxFlexDeckFormat");
            if(ports && format && ports->rowCount()==2 && ports->columnCount()==4) {
                deck=ports->item(0,2)->text()=="16" && ports->item(1,2)->text()=="16" &&
                     ports->item(1,1)->text().contains("、") && w->grab().save(dir.filePath("sleeves-deck.png"));
                const auto deckPath=dir.filePath("sleeves-board.bdf");
                bdf=saveFromDialog(w,"mxFlexSaveDeck",deckPath);
                QFile input(deckPath);
                bdf=bdf && input.open(QIODevice::ReadOnly|QIODevice::Text) &&
                    input.readAll().contains("DISPLACEMENT(PLOT) = ALL\nBEGIN BULK\nPARAM,POST,-1\nPARAM,COUPMASS,-1\n");
                format->setCurrentIndex(1);
                inp=saveFromDialog(w,"mxFlexSaveDeck",dir.filePath("sleeves-board.inp"));
                csv=saveFromDialog(w,"mxFlexSaveNodes",dir.filePath("sleeves-board.csv"));
            }
            w->reject();
        });
        if(!clickCommand("mxFlexDeckCommand"))detail+="计算模型按钮不可用。";
    }
    if(clickCommand("模态检查器")){
        settle(200);
        for(auto* w:QApplication::topLevelWidgets())if(w->isVisible() && w->objectName()=="mxModeInspectorDialog") {
            auto* freq=w->findChild<QTableWidget*>("mxModeInspectorFreqTable");
            auto* body=w->findChild<QComboBox*>("mxModeInspectorBody");
            checked=body && !body->currentText().isEmpty() && freq && freq->rowCount()==6 &&
                    w->grab().save(dir.filePath("sleeves-inspector.png")) &&
                    saveFromDialog(w,"mxModeInspectorExport",dir.filePath("sleeves-modes.csv"));
            w->close();break;
        }
    }else detail+="模态检查器按钮不可用。";
    qApp->setProperty("mxmotion_silent_ui",silent);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,old);
    detail+=QString("共点识别 %1，计算模型 %2，BDF %3，INP %4，节点表 %5，检查器振型 %6。")
        .arg(groups).arg(deck).arg(bdf).arg(inp).arg(csv).arg(checked);
    return groups && deck && bdf && inp && csv && checked && capture("sleeves-flex-page",false);
}
}
