#pragma once
#pragma execution_character_set("utf-8")

#include <QVector3D>
#include "MotionUiHelpers.h"
#include "NativeCableReview.h"
#include "MotionCableStudyPanel.h"
#include "mFoldSection.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QPointer>
#include <QSet>
#include <functional>

namespace MxMotionExt {

// 回放定位始终跳到实际输出时刻。连续播放时可看最近保存点的读数，不在插值画面绘制离散的热点。
struct BendMarks {
    QVector<QVector3D> violations,selected;
};

class CableBendPanel : public QObject {
    using Sample=MotionOcc::BendSample;
    MechMainWindow::FoldSection* section;
    QLabel* reading;
    QWidget* actions;
    QPushButton* minimum;
    QPushButton* first;
    MotionOcc::CableBendReview lookup;
    Sample tightest,violation;
    const MotionOcc::RigidResult* source=nullptr;
    int focusId=-1;
    int activeScope=-1,focus=-1;
    QString runId;
    QPointer<MotionCableStudyPanel> study;
    bool shown=true;

    static QString val(double v,int digits=6) {return QString::number(v,'g',digits);}
    static QVector3D point(const Sample& s) {
        return QVector3D(float(s.point[0]),float(s.point[1]),float(s.point[2]));
    }
    void show(bool visible) {
        if (!visible) {focus=focusId=-1;source=nullptr;tightest={};violation={};}
        if (shown==visible) return;
        shown=visible;
        for (auto* w:QList<QWidget*>{reading,actions}) section->setRowVisible(w,visible);
        section->refreshLayout();
    }
public:
    explicit CableBendPanel(MechMainWindow::FoldSection* parent,
        std::function<void(const Sample&,const MotionOcc::RigidResult*,const QString&)> seek)
        : QObject(parent),section(parent),reading(new QLabel(parent)),actions(new QWidget(parent)) {
        reading->setObjectName("motionCableRadius");
        reading->setTextFormat(Qt::PlainText);
        reading->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        reading->setWordWrap(true);
        section->addRow(reading);
        auto* line=new QHBoxLayout(actions);
        line->setContentsMargins(0,0,0,0);
        line->setSpacing(4);
        actions->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        minimum=new QPushButton("定位最小半径",actions);
        first=new QPushButton("定位首次超限",actions);
        minimum->setObjectName("motionCableMinimum");
        first->setObjectName("motionCableFirstViolation");
        for (auto* b:{minimum,first}) {
            styleMotionSecondaryButton(b);
            b->setProperty("mxBtnNoTheme",true);
            b->setProperty("mxBtnNoMinCap",true);
            b->setStyleSheet(b->styleSheet()+" QPushButton { width:auto; min-width:0px; padding:0px 4px; }");
            b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            line->addWidget(b,1);
            connect(b,&QPushButton::clicked,this,[this,b,seek] {
                const auto target=b==minimum?tightest:violation;
                if (!source || target.frame<0) return;
                if (study) study->resetFocus();
                focus=target.frame;
                focusId=target.id;
                seek(target,source,runId);
            });
        }
        section->addRow(actions);
        show(false);
    }

    void bindStudy(MotionCableStudyPanel* panel) {study=panel;}
    void bindOptimization(QLineEdit* length,CableArchStudyPanel::Apply apply,std::function<bool()> visible) {
        if (study) study->bindOptimization(length,std::move(apply),std::move(visible));
    }
    void bindContour(QComboBox* values,QComboBox* groups,std::function<void(int)> fit) {
        if (study) study->bindContour(values,groups,std::move(fit));
    }
    void onDeselect(std::function<void()> fn) {if (study) study->onDeselect(std::move(fn));}
    void clear() {show(false); if (study) study->clear();}

    BendMarks displayBends(const MotionOcc::NativeMotionDocument& document,
                           const MotionOcc::RigidResult* result,int scope,const QSet<int>& ids,
                           int frame,double shownTime) {
        BendMarks marks;
        if (study) study->sync(result,document,ids,shownTime,marks.selected,frame);
        if (!result || ids.isEmpty() || frame<0 || size_t(frame)>=result->frames.size() ||
            !lookup.prepareView(result)) {show(false);return marks;}
        const bool focused=!marks.selected.isEmpty();
        if (focused) focus=focusId=-1;
        const double outputTime=result->frames[frame].seconds;
        const bool exact=std::abs(shownTime-outputTime)<=1.e-10*std::max(1.,std::abs(outputTime));
        if (activeScope!=scope || frame!=focus || !exact || source!=result || runId!=result->runId)
            focus=focusId=-1;
        runId=result->runId;
        activeScope=scope;
        source=result;
        QStringList details;
        Sample smallest,target;
        bool hasLimit=false;
        int exceeded=0;
        const auto title=[&](int id) {
            return document.entity("flexibleCables",id).value("name").toString("线缆 "+QString::number(id));
        };
        const auto sample=[&](const Sample& s) {
            if (smallest.id<0 || s.curvature>smallest.curvature) smallest=s;
            if (s.id==focusId) target=s;
            if (s.limit>0.) hasLimit=true;
            QString text=title(s.id)+"  ";
            text+=s.curved()?val(1./s.curvature)+" mm，距首端 "+val(s.station)+" mm":"直线";
            if (s.limit>0.) text+="，下限 "+val(s.limit)+" mm";
            if (s.overLimit()) {
                ++exceeded;
                text+="，超限";
                if (exact && !focused) marks.violations.append(point(s));
            }
            details<<text;
        };
        if (!lookup.evaluateView(result,frame,[&](int id){return ids.contains(id);},sample,tightest,violation)) {
            clear();return {};
        }
        const bool located=target.id>=0 && target.curved() && focus==frame && exact;
        if (located && (!target.overLimit() || exceeded>1)) marks.selected.append(point(target));
        const auto& current=located?target:smallest;
        auto label=exact?QStringLiteral("最小半径  "):QStringLiteral("近帧半径  ");
        // 汇总取当前显示范围内的线缆，可能与上方单线校核的对象不同。
        if (details.size()>1)
            label=title(current.id)+"  "+(located?QStringLiteral("半径  "):label);
        label+=current.curved()?val(1./current.curvature,5)+" mm":"直线";
        if (exceeded) {
            if (located && current.overLimit()) label+="  超限";
            else label+=details.size()==1?"  超限":QString("  %1 条超限").arg(exceeded);
        }
        if ((details.size()==1 || located) && current.limit>0.) label+="  下限 "+val(current.limit,5)+" mm";
        if (located) label+="\n距首端 "+val(current.station)+" mm";
        reading->setText(label);
        if (details.size()>1 && !located)
            details.prepend("取当前显示范围内各条线缆的最小半径。");
        details.prepend(QString("第 %1 帧，%2 s").arg(frame+1).arg(val(outputTime,9)));
        if (!exact) details.prepend("当前为插值位置，读数取最近的保存帧。");
        reading->setToolTip(details.join("\n").toHtmlEscaped().replace("\n","<br>"));
        minimum->setEnabled(tightest.frame>=0);
        first->setEnabled(violation.frame>=0);
        const auto hint=[&](const Sample& s) {
            return QString("%1  第 %2 帧，%3 s\n半径 %4 mm，距首端 %5 mm")
                .arg(title(s.id)).arg(s.frame+1).arg(val(s.time,9),val(1./s.curvature),val(s.station))
                .toHtmlEscaped().replace("\n","<br>");
        };
        minimum->setToolTip(tightest.frame>=0?hint(tightest):QStringLiteral("所选线缆的保存帧均为直线。"));
        first->setToolTip(violation.frame>=0?hint(violation):(hasLimit?QStringLiteral("已设下限的线缆在各保存帧均未超限。"):QStringLiteral("所选线缆均未设置半径下限。")));
        show(true);
        return marks;
    }
};
} // namespace MxMotionExt
