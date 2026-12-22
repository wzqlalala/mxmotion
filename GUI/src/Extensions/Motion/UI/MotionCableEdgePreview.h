#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCableEdge.h"
#include "UiMetrics.h"
#include "MotionCableControls.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>
#include <utility>

namespace MxMotionExt {

// 两台宿主只提供拾取、当前装配、标记及一次写回。草稿不进文档和撤销栈。
class MotionCableEdgePreview final : public QWidget {
public:
    using Path=MotionOcc::CableEdge::Path;
    using Source=std::function<QString(int,Path&)>;
    struct Services {
        std::function<QJsonObject()> current;
        std::function<QString(const QJsonObject&)> verify;
        std::function<void(const Path&)> mark;
        std::function<void(const QJsonObject&)> replace;
        std::function<void()> release;
        std::function<void()> relayout;
    };
    static QString hint() {
        return QStringLiteral("选一条开口边，按安装位置取点。仅替换路径，保留两端的安装体和连接方式。Esc 取消。");
    }

    MotionCableEdgePreview(QWidget* host,QWidget* picker,const QString& prefix,Services services)
        :QWidget(host),control(picker),service(std::move(services)) {
        setMinimumWidth(0);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto* box=new QVBoxLayout(this);
        box->setContentsMargins(0,0,0,0);
        const auto gap=std::max(4,int(MxFunctions::UiMetrics::baseG()));
        box->setSpacing(gap);
        box->addWidget(control);
        control->setObjectName(prefix+"pickEdge");
        control->setMinimumWidth(0);
        control->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        control->setToolTip(hint());
        auto bar=[&](const QString& name) {
            auto* line=new QWidget(this);
            line->setObjectName(prefix+name);
            auto* h=new QHBoxLayout(line);
            h->setContentsMargins(0,0,0,0);h->setSpacing(gap);
            box->addWidget(line);
            return line;
        };
        countRow=bar("edgeSampleRow");
        auto* title=new QLabel("采样点数",countRow);
        countRow->layout()->addWidget(title);
        count=new QSpinBox(countRow);
        count->setObjectName(prefix+"edgeCount");
        count->setRange(MotionOcc::CableEdge::minSamples,MotionOcc::CableEdge::maxSamples);
        count->setValue(MotionOcc::CableEdge::defaultSamples);
        count->setKeyboardTracking(false);
        count->setToolTip("含首尾两端。中间为自由路径点，只控制初始走向。单元数在离散设置中调整。");
        count->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        countRow->layout()->addWidget(count);
        info=new QLabel(this);
        info->setObjectName(prefix+"edgeInfo");
        info->setWordWrap(true);
        info->setTextFormat(Qt::PlainText);
        info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        box->addWidget(info);
        actions=bar("edgeActions");
        const auto action=[&](const QString& key,const QString& name,const QString& tip,int weight) {
            auto* b=new QPushButton(name,actions);
            styleCableRowAction(b);
            b->setObjectName(prefix+key);
            b->setToolTip(tip);
            static_cast<QHBoxLayout*>(actions->layout())->addWidget(b,weight);
            return b;
        };
        reverse=action("reverseEdge","反向","交换首末端坐标，反转路径点次序。两端的安装体保持原位。",3);
        accept=action("replaceEdge","替换路径","更新两端位置，替换全部路径点和中间夹具。可一次撤销。",5);
        auto* discard=action("discardEdge","取消","丢弃预览，保留原有路径和夹具。",3);
        connect(count,qOverload<int>(&QSpinBox::valueChanged),this,[this]{if (source) sample();});
        connect(reverse,&QPushButton::clicked,this,[this]{
            if (draft.empty()) return;
            flipped=!flipped;
            showRoute();
        });
        connect(discard,&QPushButton::clicked,this,[this]{reset();});
        connect(accept,&QPushButton::clicked,this,[this]{submit();});
        info->hide();countRow->hide();actions->hide();
    }

    void begin() {
        clear(false);
        watching=true;
        qApp->installEventFilter(this);
    }
    void picked(Source read) {
        if (!watching || !read) return;
        source=std::move(read);
        original=service.current();
        sample();
    }
    void released() {
        if (watching && !source) clear(false);
    }
    bool active() const {return watching;}
    void reset() {clear(true);}

private:
    QWidget *control,*actions,*countRow;
    QLabel* info;
    QSpinBox* count;
    QPushButton *reverse,*accept;
    Services service;
    bool watching=false,flipped=false;
    Source source;
    QJsonObject original,target;
    Path draft;

    bool eventFilter(QObject* object,QEvent* event) override {
        if (!watching || (event->type()!=QEvent::KeyPress && event->type()!=QEvent::ShortcutOverride)) return false;
        auto* key=static_cast<QKeyEvent*>(event);
        if (key->key()!=Qt::Key_Escape || QApplication::activePopupWidget() || QApplication::activeModalWidget()) return false;
        const auto* widget=qobject_cast<QWidget*>(object);
        if (!widget || !isVisible() || widget->window()!=window()) return false;
        key->accept();
        if (event->type()==QEvent::KeyPress) reset();
        return true;
    }
    void hideEvent(QHideEvent* e) override {
        QWidget::hideEvent(e);
        if (watching) reset();
    }
    void clear(bool release) {
        if (!watching) return;
        watching=false;
        qApp->removeEventFilter(this);
        const bool hasSource=bool(source);
        source={};flipped=false;
        original={};target={};draft.clear();
        if (hasSource) {
            info->clear();info->hide();countRow->hide();actions->hide();
            service.mark({});
            service.relayout();
        }
        if (release) service.release();
    }
    void problem(const QString& why,bool retry) {
        target={};draft.clear();
        info->setText(why);info->setToolTip(why);
        info->show();actions->show();countRow->setVisible(retry);
        reverse->setEnabled(false);accept->setEnabled(false);
        service.mark({});
        service.relayout();
    }
    static QString coordinates(const MotionOcc::CableEdge::Point& p,int digits) {
        return QString("(%1, %2, %3)").arg(QString::number(p[0],'g',digits),QString::number(p[1],'g',digits),QString::number(p[2],'g',digits));
    }
    void sample() {
        using namespace MotionOcc::CableEdge;
        if (original.isEmpty() || service.current()!=original) {
            problem("线缆已变化，请重新选择边线。",false);
            return;
        }
        Path fresh;
        auto error=source(count->value(),fresh);
        if (error.isEmpty()) error=validate(fresh,count->value());
        if (!error.isEmpty()) {problem(error,!draft.empty() || countRow->isVisible());return;}
        draft=std::move(fresh);
        showRoute();
    }
    void showRoute() {
        using namespace MotionOcc::CableEdge;
        target={};
        QString why=route(original,draft,flipped,target);
        if (why.isEmpty()) why=service.verify(target);
        auto shown=draft;
        if (flipped) std::reverse(shown.begin(),shown.end());
        const auto lines=[&](int precision) {
            return QString("I  %1 mm\nJ  %2 mm").arg(coordinates(shown.front(),precision),coordinates(shown.back(),precision));
        };
        auto text=lines(7);
        const auto old=original.value("waypoints").toArray();
        int n=0;
        for (const auto v:old) if (v.toObject().value("clampMode").toString("Free")!="Free") ++n;
        if (!old.isEmpty()) {
            text+=QString("\n将替换原有 %1 个路径点").arg(old.size());
            if (n) text+=QString("，移除 %1 个中夹").arg(n);
            text+="。";
        }
        if (!why.isEmpty()) text+="\n"+why;
        info->setText(text);
        info->setToolTip(lines(15)+"\n红色为首端 I，蓝色为末端 J，橙色为中间点。\n"+hint());
        info->show();actions->show();countRow->show();
        reverse->setEnabled(true);accept->setEnabled(why.isEmpty() && target!=original);
        service.mark(shown);
        service.relayout();
    }
    void submit() {
        using namespace MotionOcc::CableEdge;
        if (!source || target.isEmpty() || !accept->isEnabled()) return;
        if (original.isEmpty() || service.current()!=original) {problem("线缆已变化，请重新选择边线。",false);return;}
        Path fresh;
        auto why=source(count->value(),fresh);
        if (!why.isEmpty() || !same(fresh,draft)) {problem("边线已变化，请重新选择。",false);return;}
        why=service.verify(target);
        if (!why.isEmpty()) {problem(why,false);return;}
        const auto next=target;
        clear(true);
        service.replace(next);
    }
};
} // namespace MxMotionExt
