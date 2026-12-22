#pragma once

#include <QDir>
#include <QEvent>
#include <QImage>
#include <QPointer>
#include <QPoint>
#include <QString>
#include <QFile>
#include <QElapsedTimer>
#include <QTextStream>
#include <QWidget>
class QToolButton;
class QDialog;
class QAbstractButton;
class QMenu;
class QLineEdit;

namespace MxMotionExt::Trial {
QSize trialWindowPixels();
bool trialWindowSizeMatches(QSize actual);
QImage trialWindowImage(QWidget* window);
// 只供隔离桌面回归使用。对实际控件投递鼠标事件，帧与轨迹使用同一组局部、全局坐标。
class DesktopActions {
public:
    DesktopActions(QWidget* main,const QDir& output,const QString& id,QString& log);
    void wait(int ms=70);
    bool save(const QString& tag);
    bool hover(QWidget* w,QPoint local) {
        if(!w || !w->isVisible() || !w->rect().contains(local))return false;
        QPointer<QWidget> check=w;
        motion(w,w->mapToGlobal(local));
        wait(100);
        return check && check->isVisible();
    }
    bool tap(QWidget*,QPoint local={-1,-1});
    bool replaceText(QLineEdit*,const QString& text);
    bool doubleTap(QWidget*,QPoint local);
    bool slide(QWidget*,QPoint start,QPoint end,int samples=0);
    bool menuItem(QAbstractButton*,QMenu*,int id,const QString& tag,const QString& label={});
    void settle(int ms=650);
    QToolButton* ribbon(const QString& page,const QString& name);
    QWidget* visible(const QString& key) const;
    bool closeDialog(QDialog*);
    bool isRecording()const{return recording;}
    void key(QWidget*,int,Qt::KeyboardModifiers mods=Qt::NoModifier);
    bool choose(QWidget*,const QString& label);
    bool good=true;
    QString& log;
private:
    void motion(QWidget*,QPoint target);
    void send(QWidget*,QPoint global,QEvent::Type type);
    void frame(QWidget* target,const QString& event,int duration);
    QImage grab();
    QPointer<QWidget> window;
    QDir out,folder;
    QString prefix;
    bool recording=false,held=false;
    int sequence=0;
    QPoint pointer;
    QFile ledger;
    QTextStream events;
    QElapsedTimer elapsed;
};
}
