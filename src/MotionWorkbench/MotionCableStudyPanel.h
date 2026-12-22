#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCablePartStudy.h"
#include "NativeCableSpanStudy.h"
#include "NativeCableHarnessExport.h"
#include "NativePhysicalInput.h"
#include "MotionCableControls.h"
#include "MotionCableResponsePanel.h"
#include "MotionCableHistory.h"
#include "MotionCableDynamics.h"
#include "MotionCableArchStudy.h"
#include "mFoldSection.h"
#include <QDir>
#include <QCheckBox>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMap>
#include <QLineEdit>
#include <QPushButton>
#include <QPointer>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolTip>
#include <QVector3D>
#include <algorithm>
#include <chrono>
#include <functional>
#include <future>
#include <limits>
#include <memory>

namespace MxMotionExt {

// 选择、读数和导出共用原始求解结果。侧栏只保留一次明确选取的基准，不写入工程。
class MotionCableStudyPanel final : public QObject {
public:
    using Section=MechMainWindow::FoldSection;
    using Solve=MotionOcc::RigidResult;
    struct View {
        const Solve* result=nullptr;
        const MotionOcc::NativeMotionDocument* document=nullptr;
        std::shared_ptr<const MotionOcc::CablePartSet> parts;
        const MotionOcc::NativeMotionInput* input=nullptr;
    };
    using Source=std::function<View()>;
    using Seek=std::function<void(double)>;
    using Plot=std::function<bool(const CableHistory*)>;

private:
    struct Reference {
        bool gap=false;
        MotionOcc::CableStudy::Snapshot signal;
        MotionOcc::CableStudy::Inspection inspection;
        bool empty() const {return gap?!inspection.result.minimum.valid:signal.peak<0;}
    };
    static Reference& baseline() {static Reference s;return s;}

    Section* section;
    Source current;
    Seek seek;
    Plot plot;
    bool showingHistory=false;
    std::function<bool()> visiblePlot;
    std::function<void()> redraw;
    QComboBox *mode,*cable,*field,*other,*quantity,*carrier,*part,*span,*mount,*axis,*extreme;
    QComboBox *harnessIndex,*harnessField;
    QPushButton *harnessExport,*gapPlot,*gapSave;
    QWidget* gapControls;
    QLineEdit* limit;
    QLabel* gapLabel;
    QCheckBox* withPart;
    QLineEdit *partGap,*partFilter;
    int partCount=0;
    QPushButton *calculate,*locate,*first,*keep,*forget,*write,*path,*history,*focusHarness;
    QWidget *jump,*framing,*lineRef,*exports;
    CableArchStudyPanel* optimizer=nullptr;
    CableResponsePanel* response=nullptr;
    bool vibrationMode() const {return mode->currentData().toString()=="vibration";}
    bool cycleMode() const {return mode->currentData().toString()=="cycles";}
    bool responseMode() const {return vibrationMode() || cycleMode();}
    bool optimizeMode() const {return mode->currentData().toString()=="optimization";}
    std::function<void(int)> frameView;
    QLabel *reading=nullptr,*comparison=nullptr,*issue=nullptr;
    QTimer poll;
    std::future<MotionOcc::CableStudy::Inspection> job;
    MotionOcc::CableStudy::Inspection report;
    MotionOcc::CableStudy::Snapshot signal;
    QSet<int> choices;
    const Solve* source=nullptr;
    const void* storage=nullptr;
    QString run;
    int serial=0,pending=-1;
    bool dimensioned=false;
    bool active=false,secondChosen=false,comparable=false;
    enum Focus { None,Peak,First };
    Focus focus=None;

    CableDynamicReading dynamics;
    int nearest=-1;
    double shownTime=0.;
    QPointer<QComboBox> contour,category;
    bool switching=false;
    bool dynamicMode() const {return mode->currentIndex()==4;}
    int desiredContour() const {
        using Field=MotionOcc::CableField::Contour;
        if (cycleMode()) return response->usesStress()?Field::NormalStress:Field::NormalStrain;
        if (vibrationMode()) return 2; // 全局合位移，仅用于三维着色
        return dynamicMode()?dynamics.code:0;
    }
    void showContour() {
        const int code=desiredContour();
        if (switching || !contour || !code || signal.peak<0 || contour->currentData().toInt()==code) return;
        // 等当前帧同步完成再切换云图，避免在绘制过程中重入刷新。
        const int token=serial;
        QTimer::singleShot(0,this,[this,token,code] {
            if (token!=serial || code!=desiredContour() || !contour || !view().result || switching || signal.peak<0) return;
            switching=true;
            const int group=MotionOcc::CableField::Contour::field(code)?4:0;
            if (category && category->findData(group)>=0) category->setCurrentIndex(category->findData(group));
            const int i=contour->findData(code);
            if (i>=0) contour->setCurrentIndex(i);
            else showError("当前显示范围没有这项云图。");
            switching=false;
        });
    }
    bool gapMode() const {return mode->currentIndex()==1 || mode->currentIndex()==2;}
    bool spanMode() const {return mode->currentIndex()==3;}
    bool partMode() const {return mode->currentIndex()==2;}
    int selected() const {return cable->currentIndex()<0?-1:cable->currentData().toInt();}
    static QString val(double n) {return QString::number(n,'g',7);}
    static QVector3D point(const MotionOcc::CableStudy::Gap::Vec& v) {
        return QVector3D(float(v[0]),float(v[1]),float(v[2]));
    }
    View view() const {
        const auto now=current();
        if (!active || !now.document || !now.result || now.result!=source ||
            now.result->runId!=run || now.result->channels.data()!=storage) return {};
        return now;
    }
    // 折叠区按 sizeHint 限高，按钮行会挤占换行后的读数。按实际栏宽保留文字高度。
    bool fitting=false;
    void fitLabels() {
        fitting=true;
        auto* searchLabel=optimizer?section->findChild<QLabel*>("mxArchReport"):nullptr;
        for (auto* field : {reading,comparison,issue,searchLabel}) {
            if (!field || field->isHidden() || field->text().isEmpty()) continue;
            const int lines=field->text().count('\n')+1;
            const auto fm=field->fontMetrics();
            const int width=std::max(60,field->contentsRect().width()-2*field->margin());
            const auto text=fm.boundingRect(QRect(0,0,width,10000),Qt::TextWordWrap,field->text());
            const int height=std::max(text.height(),fm.lineSpacing()*lines)+2*field->margin()+4;
            if (height!=field->minimumHeight()) field->setFixedHeight(height);
        }
        section->refreshLayout();
        fitting=false;
    }
    bool eventFilter(QObject* source,QEvent* event) override {
        if (!fitting && (event->type()==QEvent::Resize || event->type()==QEvent::Show ||
                         event->type()==QEvent::FontChange)) {
            fitting=true;
            QTimer::singleShot(0,this,[this]{fitLabels();});
        }
        return QObject::eventFilter(source,event);
    }
    void showError(const QString& text) {
        issue->setText(text);
        issue->setToolTip(text);
        section->setRowVisible(issue,!text.isEmpty());
        fitLabels();
    }
    QLabel* label(const QString& id) {
        auto* field=new QLabel(section);
        field->setObjectName(id);
        field->setTextFormat(Qt::PlainText);
        field->setWordWrap(true);
        field->installEventFilter(this);
        field->setTextInteractionFlags(Qt::TextSelectableByMouse);
        field->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        section->addRow(field);
        return field;
    }
    QComboBox* combo(const QString& id,const QString& text) {
        auto* c=new QComboBox(section);
        c->setObjectName(id);
        makeComboCompactShrinkable(c,4);
        section->addRow(text,c);
        return c;
    }
    QWidget* line() {
        auto* w=new QWidget(section);
        auto* layout=new QHBoxLayout(w);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(4);
        w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        section->addRow(w);
        return w;
    }
    QPushButton* button(QWidget* w,const QString& id,const QString& text,const QString& tip) {
        auto* b=new QPushButton(text,w);
        b->setObjectName(id);
        b->setToolTip(tip);
        styleCableRowAction(b,3);
        if (w==section) section->addRow(b);
        else static_cast<QHBoxLayout*>(w->layout())->addWidget(b,1,Qt::AlignTop);
        return b;
    }

    void selectPart() {
        QSignalBlocker block(part);
        const auto old=part->currentData();
        const auto owner=carrier->currentData();
        const auto info=view();
        part->clear();
        partCount=0;
        const auto filter=partFilter->text().trimmed();
        if (info.parts && owner.isValid()) {
            QMap<QString,int> counts;
            for (const auto& p:info.parts->parts) if (p.bodyId==owner.toInt()) ++counts[p.name];
            for (size_t i=0;i<info.parts->parts.size();++i) {
                const auto& p=info.parts->parts[i];
                if (p.bodyId!=owner.toInt()) continue;
                ++partCount;
                if (!filter.isEmpty() && !p.name.contains(filter,Qt::CaseInsensitive) &&
                    filter!=QString::number(p.partId) && filter!="#"+QString::number(p.partId)) continue;
                const QString text=counts.value(p.name)>1?p.name+QString(" (%1)").arg(p.partId):p.name;
                part->addItem(text,int(i));
                const auto tip=p.name+QString("  (#%1)").arg(p.partId);
                part->setItemData(part->count()-1,tip,Qt::ToolTipRole);
            }
        }
        const int previous=part->findData(old);
        // 多个匹配项不能静默切换到第一项，避免沿用与搜索意图无关的网格。
        part->setCurrentIndex(previous>=0?previous:(filter.isEmpty() || part->count()==1?0:-1));
        part->setToolTip(part->currentData(Qt::ToolTipRole).toString());
    }
    void selectBodies() {
        QSignalBlocker block(carrier);
        const auto old=carrier->currentData();
        const auto info=view();
        carrier->clear();
        if (info.parts) {
            int last=-1;
            QMap<QString,QSet<int>> counts;
            for (const auto& p:info.parts->parts) counts[p.bodyName].insert(p.bodyId);
            for (const auto& p:info.parts->parts) {
                if (p.bodyId==last) continue;
                last=p.bodyId;
                carrier->addItem(counts.value(p.bodyName).size()>1?p.bodyName+QString(" (%1)").arg(last):p.bodyName,last);
                carrier->setItemData(carrier->count()-1,p.bodyName+QString("  (#%1)").arg(last),Qt::ToolTipRole);
            }
        }
        carrier->setCurrentIndex(std::max(0,carrier->findData(old)));
        selectPart();
    }
    static bool relationGroup(const QString& group) {
        return group=="Branch" || group=="Guide" || group=="Pair";
    }
    bool harnessMode() const {
        return mode->currentIndex()==0 && relationGroup(quantity->currentData().toString());
    }
    void selectHarnessField() {
        const auto info=view();
        const auto group=quantity->currentData().toString();
        const int index=harnessIndex->currentData().toInt();
        if (!info.result || !relationGroup(group)) return;
        const QSignalBlocker block(harnessField);
        const auto prior=harnessField->currentData().toString().section('_',0,0);
        harnessField->clear();
        int restore=-1,defaultField=-1;
        for (const auto& c:info.result->channels) {
            if (c.sourceType!="flexibleCables" || c.sourceId!=selected()) continue;
            const auto field=MotionOcc::CableStudy::harnessField(c.variable);
            if (field.group!=group || field.index!=index) continue;
            const auto base=c.variable.section('_',0,0);
            if (base==prior) restore=harnessField->count();
            if (base==(group=="Pair"?"PairGap":group+"Force")) defaultField=harnessField->count();
            harnessField->addItem(field.label,c.variable);
            harnessField->setItemData(harnessField->count()-1,field.label+" · "+field.unit,Qt::ToolTipRole);
        }
        harnessField->setCurrentIndex(restore>=0?restore:std::max(0,defaultField));
    }
    void selectHarnessIndex(const Solve& result,const QString& group) {
        const QSignalBlocker block(harnessIndex);
        const auto prior=harnessIndex->currentData();
        harnessIndex->clear();
        QMap<int,QString> objects;
        for (const auto& c:result.channels) {
            if (c.sourceType!="flexibleCables" || c.sourceId!=selected()) continue;
            const auto field=MotionOcc::CableStudy::harnessField(c.variable);
            if (field.group==group) objects.insert(field.index,field.object());
        }
        for (auto it=objects.cbegin();it!=objects.cend();++it) {
            const auto suffix=group=="Branch"?QString():"_"+QString::number(it.key());
            auto label=it.value();
            const auto id=[&](const QString& key) {
                const auto* c=MotionOcc::CableStudy::column(result,selected(),group+key+suffix);
                if (!c || c->values.empty() || c->components!=1 || c->unit!="1" ||
                    !std::isfinite(c->values.front())) return QString();
                return QString::number(c->values.front(),'g',15);
            };
            const auto target=id("Target"),node=id("Node");
            if (!target.isEmpty()) {
                if (group=="Guide") label+=target=="-1"?" · 大地":" · 支承 #"+target;
                else if (group=="Branch") label+=" · 主线 #"+target;
                else label+=target==QString::number(selected())?" · 自接触":" · 线缆 #"+target;
            }
            if (!node.isEmpty()) label+=" · 节点 "+node;
            harnessIndex->addItem(label,it.key());
            harnessIndex->setItemData(harnessIndex->count()-1,label,Qt::ToolTipRole);
        }
        harnessIndex->setCurrentIndex(std::max(0,harnessIndex->findData(prior)));
        selectHarnessField();
    }
    // 一个夹具载荷只占一项；下级列表只列出这条线实际保存了该通道的安装点。
    void selectMounts() {
        const auto q=quantity->currentData().toString();
        const auto info=view();
        if (relationGroup(q) && info.result) selectHarnessIndex(*info.result,q);
        if (!MotionOcc::CableStudy::clampQuantity(q).isEmpty() && info.result) {
            const QSignalBlocker block(mount);
            const auto prior=mount->currentData();
            mount->clear();
            QMap<int,QString> ordered;
            for (const auto& c:info.result->channels) {
                if (c.sourceType!="flexibleCables" || c.sourceId!=selected() || !c.variable.startsWith(q)) continue;
                const auto suffix=c.variable.mid(q.size());
                if (MotionOcc::CableStudy::clampLocation(suffix).isEmpty()) continue;
                ordered.insert(suffix=="I"?0:suffix=="J"?std::numeric_limits<int>::max():suffix.mid(1).toInt(),suffix);
            }
            for (const auto& suffix:ordered) mount->addItem(MotionOcc::CableStudy::clampLocation(suffix),suffix);
            mount->setCurrentIndex(std::max(0,mount->findData(prior)));
        }
        refresh();
    }
    void selectFields() {
        const auto info=view();
        if (!info.result) return;
        const int a=selected();
        QSignalBlocker chooseOther(other),chooseKey(quantity);
        const auto priorOther=other->currentData();
        const bool useSelf=secondChosen && other->currentIndex()==0;
        const auto priorKey=quantity->currentData();
        other->clear();quantity->clear();
        other->addItem("自身（非相邻段）",a);
        for (int i=0;i<cable->count();++i) if (cable->itemData(i).toInt()!=a)
            other->addItem(cable->itemText(i),cable->itemData(i));
        int k=useSelf?0:other->findData(priorOther);
        if (!useSelf && (!secondChosen || k<=0)) k=other->count()>1?1:0;
        other->setCurrentIndex(k);
        for (const auto& c:info.result->channels) {
            if (c.sourceType!="flexibleCables" || c.sourceId!=a) continue;
            const auto relation=MotionOcc::CableStudy::harnessField(c.variable);
            if (relation.index) {
                if (quantity->findData(relation.group)<0)
                    quantity->addItem(relation.group=="Branch"?"分支":relation.group=="Guide"?"导向夹":"线间接触",relation.group);
                continue;
            }
            const auto title=MotionOcc::CableStudy::variableTitle(c.variable);
            if (title.isEmpty()) continue;
            const auto family=MotionOcc::CableStudy::clampQuantity(c.variable);
            if (family.isEmpty()) {
                quantity->addItem(title,c.variable);
                const QString tip=c.variable=="CableContactNormal"?"各接触点法向力的大小之和，方向相反的力仍累加。":
                    c.variable=="CableContactForce"?"接触力按全局方向先相加，可查看模长和分量。":title;
                quantity->setItemData(quantity->count()-1,tip,Qt::ToolTipRole);
            }
            else if (quantity->findData(family)<0)
                quantity->addItem(family=="ClampForce"?"夹具受力":"夹具力矩",family);
        }
        k=quantity->findData(priorKey);
        if (k<0) k=quantity->findData("ClampForce");
        if (k<0) k=quantity->findData("PeakCurvature");
        quantity->setCurrentIndex(std::max(0,k));
        selectMounts();
    }
    void refresh() {
        const bool erase=focus!=None;
        const bool responseActive=responseMode();
        response->select(responseActive?mode->currentData().toString():QString(),selected());
        ++serial;
        report={};signal={};focus=None;
        const bool gaps=gapMode();
        section->setRowVisible(other,gaps && !partMode());
        const bool surface=optimizeMode() && withPart->isChecked();
        section->setRowVisible(withPart,optimizeMode());
        section->setRowVisible(carrier,partMode() || surface);
        section->setRowVisible(partFilter,(partMode() || surface) && (partCount>12 || !partFilter->text().isEmpty()));
        section->setRowVisible(part,partMode() || surface);
        section->setRowVisible(partGap,surface);
        gapLabel->setText(optimizeMode()?"线间净距":"净距阈值");
        calculate->setToolTip(partMode()
            ?"计算线缆外表面与所选零件三角面的最小距离。姿态按最短弧插值。只判断表面接近，无法判定初始包含。"
            :"沿全时程检查线缆折线，帧间按节点位置线性插值。圆形用外径，矩形用外接圆，直接刚度用检查外径。");
        section->setRowVisible(limit,gaps || (optimizeMode() && cable->count()>1));
        section->setRowVisible(calculate,gaps);
        auto key=quantity->currentData().toString();
        const bool loading=!responseActive && !gaps && !spanMode() && !dynamicMode() && !optimizeMode() && !MotionOcc::CableStudy::clampQuantity(key).isEmpty();
        const bool harness=harnessMode();
        if (harness) key=harnessField->currentData().toString();
        const auto relation=MotionOcc::CableStudy::harnessField(key);
        const bool surfaceLoad=mode->currentIndex()==0 && key=="CableContactForce";
        const bool vector=loading || surfaceLoad || (harness && relation.components==3);
        const int direction=vector?axis->currentData().toInt():-1;
        section->setRowVisible(harnessIndex,harness);
        section->setRowVisible(harnessField,harness);
        section->setRowVisible(harnessExport,harness);
        if (harness) {
            harnessIndex->setToolTip(harnessIndex->currentText());
            harnessField->setToolTip(relation.label+" · "+relation.unit+"\n定位参考为"+relation.pointLabel+"。线束关系量仅查看本次求解。");
        }
        axis->setToolTip(surfaceLoad?"各接触点施加在线缆上的合力。分量沿全局坐标轴。":harness?"分量采用全局坐标系。模长为三分量的欧氏范数。":"线缆作用在夹具上的力或力矩。合量取三分量的模，分量沿全局坐标轴，保留正负号。");
        axis->setItemText(0,(harness || surfaceLoad)?"模长":"合量");
        if (loading) key+=mount->currentData().toString();
        section->setRowVisible(quantity,!responseActive && !gaps && !spanMode() && !dynamicMode() && !optimizeMode());
        section->setRowVisible(field,dynamicMode());
        focusHarness->setVisible(cable->count()>1);
        section->setRowVisible(framing,(responseActive || dynamicMode() || gaps || mode->currentIndex()==0) && bool(frameView));
        section->setRowVisible(mount,loading);
        section->setRowVisible(axis,vector);
        section->setRowVisible(extreme,direction>=0 || (harness && relation.signedValue));
        section->setRowVisible(span,spanMode());
        const auto info=view();
        if (!info.result) return;
        section->setRowVisible(lineRef,!responseActive && !optimizeMode());
        section->setRowVisible(exports,!optimizeMode());
        if (optimizer) optimizer->select(optimizeMode(),info.result,selected(),cable->count()>1);
        if (optimizeMode()) {
            for (auto* row:QList<QWidget*>{jump,comparison,reading,issue}) section->setRowVisible(row,false);
            section->refreshLayout();
            if (erase && redraw) redraw();
            return;
        }
        QString message;
        if (responseActive) {
            if (response->bind(*info.result,*info.document,selected(),signal,message)) showContour();
        } else if (dynamicMode()) {
            dynamics.bind(*info.result,*info.document,selected(),field,signal,message);
            showContour();
        } else if (spanMode()) {
            QSignalBlocker guard(span);
            const auto key=span->currentData();
            span->clear();span->setToolTip({});
            MotionOcc::CableStudy::SpanChannels list;
            if (MotionOcc::CableStudy::readSpanChannels(*info.result,selected(),list,message)) {
                if (list.spans.size()>1) span->addItem("逐帧最小","all");
                for (const auto& s:list.spans) {
                    span->addItem(s.name(),s.key());
                    span->setItemData(span->count()-1,s.name()+"  原长 "+val(s.restMm())+" mm",Qt::ToolTipRole);
                }
                span->setCurrentIndex(std::max(0,span->findData(key)));
                span->setToolTip(span->currentText()+"\n区段原长减去同一帧两夹具的直线距离。全部区段每帧只保留余量最小的一段。");
                MotionOcc::CableStudy::captureSpan(*info.result,*info.document,selected(),list,span->currentData().toString(),signal,message);
            }
            span->setEnabled(span->count()>0);
        } else if (!gaps) {
            MotionOcc::CableStudy::capture(*info.result,*info.document,selected(),key,signal,message,direction,
                           (direction>=0 || (harness && relation.signedValue)) && extreme->currentIndex()==1);
        }
        if (partMode()) {
            carrier->setToolTip(carrier->currentData(Qt::ToolTipRole).toString());
            part->setToolTip(part->currentData(Qt::ToolTipRole).toString());
            if (part->currentIndex()<0 && !partFilter->text().isEmpty())
                message=part->count()?"请选择一个零件。":"未找到匹配的零件。";
            else if (!info.parts || part->currentIndex()<0) message="没有可检查的刚性零件表面，请确认装配绑定后重新求解。";
            else {
                const auto index=part->currentData().toInt();
                if (index>=0 && size_t(index)<info.parts->parts.size())
                    message=info.parts->parts[size_t(index)].problem;
            }
        }
        if (gaps && message.isEmpty()) {
            const auto checkSize=[&](int id) {
                MotionOcc::CableStudy::SectionSize size;
                const auto err=MotionOcc::CableStudy::sectionSize(*info.result,id,size);
                if (!err.isEmpty()) message=MotionOcc::CableStudy::name(*info.document,id)+"　"+err;
            };
            checkSize(selected());
            if (message.isEmpty() && !partMode() && other->currentIndex()>0) checkSize(other->currentData().toInt());
        }
        dimensioned=gaps && message.isEmpty();
        calculate->setEnabled(!job.valid() && dimensioned);
        updateReport();
        showError(message);
        if (erase && redraw) redraw();
    }
    void closeHistory() {
        if (!showingHistory) return;
        showingHistory=false;
        if (plot) plot(nullptr);
    }
    void syncHistory(bool ready) {
        const bool gaps=gapMode();
        const bool eligible=ready && plot && (gaps?report.sampled.frames.size():signal.trace.frames.size())>1;
        section->setRowVisible(gapControls,gaps && ready);
        gapPlot->setEnabled(gaps && eligible);
        gapSave->setEnabled(gaps && ready && !report.sampled.frames.empty());
        history->setVisible(!gapMode() && bool(plot));
        history->setEnabled(eligible);
        const auto* base=comparable && !baseline().gap?&baseline().signal:nullptr;
        const bool curvature=!gaps && eligible && (CableHistory::hasStraight(signal) || (base && CableHistory::hasStraight(*base)));
        if (!eligible) closeHistory();
        if (showingHistory) {
            const auto* previous=comparable && baseline().gap?&baseline().inspection:nullptr;
            const auto lines=gaps?CableHistory::clearances(report,previous):
                                  CableHistory::from(signal,base,dynamicMode()?dynamics.code:0);
            if (!lines.valid() || !plot(&lines)) {
                closeHistory();
                showError("无法显示本次时程，请检查曲线窗口与保存帧。");
            }
        }
        gapPlot->setText(showingHistory?"还原曲线":"查看时程");
        gapPlot->setToolTip(showingHistory?"结束净距时程查看，恢复原曲线。":
            "显示保存帧的最小净距和阈值，净距小于零表示包络重叠。帧间极值和首次达限请查事件。");
        history->setText(showingHistory?"还原曲线":curvature?"查看曲率":"查看时程");
        history->setToolTip(!eligible?"至少需要两个保存帧。":showingHistory?
            "结束线缆时程查看，恢复原曲线设置。":curvature?
            "存在直线帧，半径无有限值。按原始时刻绘制最大曲率，直线的曲率为零。":
            "在曲线窗口同步显示所选量的原始保存帧。可比时叠加基准。不会更改方案中的曲线设置。");
    }
    void updateReport() {
        const bool gaps=gapMode();
        const auto& r=report.result;
        const bool ready=gaps?r.minimum.valid:signal.peak>=0;
        const bool canLocate=ready && (gaps || !signal.radius() || signal.trace.frames[size_t(signal.peak)].value>1.e-12);
        const auto relation=MotionOcc::CableStudy::harnessField(signal.key);
        locate->setText((dynamicMode() || responseMode())?"定位峰值":gaps || relation.minimum?"定位最小净距":spanMode()?"定位最小余量":signal.radius()?"定位最小半径":signal.minimum?"定位最小值":"定位最大值");
        locate->setToolTip(spanMode()?"暂停在余量最小的保存帧，标记区段的两处安装点。":"暂停回放，定位极值时刻。金色标记表示所选极值点或两侧外表面。");
        if (relation.index) locate->setToolTip(relation.group=="Pair"?
            "定位所选量极值的保存帧。标记为最近表面中点，多点合力没有唯一作用点。":
            "定位所选量极值的保存帧，标记"+relation.pointLabel+"。");
        if (responseMode()) locate->setToolTip(vibrationMode()?"定位偏离均值最大的帧，按实际求解节点标记。":
            "定位该固定材料点的正应变绝对值最大帧。标记为所在单元端的中心线位置。");
        locate->setEnabled(canLocate);
        first->setVisible(gaps || (dynamicMode() && dynamics.checkBends()));
        first->setText(dynamicMode()?"首次超限":"首次达到");
        first->setToolTip(dynamicMode()?"定位所选线缆的弯曲半径首次小于下限的保存帧。":
            "定位净距首次小于或等于阈值的时刻。金色标记指示两侧表面，云图和曲线保留原物理量。");
        first->setEnabled(dynamicMode()?dynamics.hasFirst():gaps && r.first.valid && r.firstResolved);
        write->setText(dynamicMode()?"导出分段":"导出结果");
        write->setToolTip(dynamicMode()?"导出各帧每个单元的弧长、曲率峰值与位置、弯曲半径、轴力、弯矩及可用的扭矩和等效应力。":
            "导出当前检查结果。夹具载荷含全局三分量和作用位置。基准可比时同时导出两组原始数据。");
        if (responseMode()) {
            write->setText(cycleMode()?"导出时程":"导出响应");
            write->setToolTip(cycleMode()?"导出所选材料点逐帧的正应力和正应变。":
                "导出当前时段内所有节点的位移、峰峰值、均值、去均值有效值及指定频率的拟合幅值。");
        }
        if (gaps) {
            write->setText("导出事件");
            write->setToolTip("导出包含帧间检查的最小净距、首次达到阈值的位置、时刻与收敛信息。");
        }
        write->setEnabled(ready);
        harnessExport->setEnabled(harnessMode() && view().result);
        if (harnessMode()) {
            write->setText("导出时程");
            write->setToolTip("导出所选线束量的逐帧数值和定位参考点。向量含全局三分量。");
        }
        const bool end=gaps?report.complete:signal.trace.run.complete;
        keep->setEnabled(!responseMode() && !harnessMode() && ready && !run.isEmpty() && end && (gaps?r.minimumResolved:signal.trace.frames.size()>1));
        keep->setToolTip(!end && ready?"当前只保留了部分时段，无法作为全程基准。":
            "基准保留至软件退出。修改后重新求解，选择同一工况、线缆和检查量。");
        if (harnessMode()) keep->setToolTip("不同批次的连接编号可能改变，线束关系量不支持跨批次基准比较。");
        section->setRowVisible(jump,ready);
        if (!ready) {
            reading->clear();
            reading->setToolTip({});
        }
        section->setRowVisible(reading,ready);
        if (ready && responseMode()) {
            response->describe(reading,signal);
        } else if (ready && gaps) {
            const auto gap=r.minimum.gapMm;
            const auto distance=MotionOcc::CableStudy::gapText(gap);
            QString label=QString("%1  %2").arg(r.minimumResolved?(report.surface?"最小表面净距":"最小净距"):"已查最小值",distance);
            label+=r.minimumResolved?"\n最小时刻  ":"\n采样时刻  ";
            label+=val(r.minimum.seconds)+" s";
            if (r.first.valid && r.firstResolved) {
                const auto when=QString("首次达到  %1 s").arg(val(r.first.seconds));
                if (focus==First)
                    label=QString("定位净距  %1\n%2\n%3").arg(MotionOcc::CableStudy::gapText(r.first.gapMm),when,label);
                else label+="\n"+when;
            }
            else if (r.first.valid) label+="\n已达到阈值，首次时刻未确定";
            else label+="\n"+report.status();
            if (gap<0.) label+="\n最小处表面重叠";
            if (report.circumscribed) label+="\n矩形按外接圆估算";
            if (!report.sizeA.isEmpty() || !report.sizeB.isEmpty()) {
                const auto dia=[&](double radius){return val(2.*radius);};
                label+="\n检查外径  "+dia(r.minimum.radiusA);
                if (!report.self() && !report.surface) label+=" / "+dia(r.minimum.radiusB);
                label+=" mm";
            }
            if (!end) label+="\n仅检查已保存时段";
            reading->setText(label);
            auto tip=QString("按求解节点折线和帧间线性插值估算。相接为零，负值表示重叠。\n第 %1 段与第 %2 段，距离下界 %3 mm。")
                .arg(r.minimum.segmentA+1).arg(r.minimum.segmentB+1).arg(val(r.lowerMm));
            if (report.surface)
                tip=QString("第 %1 段与第 %2 个三角面，距离下界 %3 mm。%4 个三角面。\n按最短弧插值。负值表示与表面重叠，未判断实体内外。")
                    .arg(r.minimum.segmentA+1).arg(r.minimum.segmentB+1).arg(val(r.lowerMm)).arg(report.triangleCount);
            if (!report.sizeA.isEmpty()) tip+="\n"+report.firstName+"  "+report.sizeA;
            if (!report.sizeB.isEmpty()) tip+="\n"+report.secondName+"  "+report.sizeB;
            if (report.self()) tip+=QString("\n按首帧弧长排除 %1 mm 以内的局部相邻区。").arg(val(r.excludedMm));
            if (r.first.valid) tip+=QString("\n首次时刻下界 %1 s。").arg(val(r.firstLowerS));
            reading->setToolTip(tip);
        } else if (ready && spanMode()) {
            const auto& sample=signal.spanFrames[size_t(signal.peak)];
            const auto& s=signal.spans[size_t(sample.index)];
            const double spare=signal.trace.frames[size_t(signal.peak)].value;
            const double eps=std::max(1.e-9,1.e-12*s.restMm());
            QString text="最小余量  "+(std::abs(spare)<=eps?QStringLiteral("约 0 mm"):signal.peakText());
            if (span->currentData()=="all") text+="\n"+s.name();
            text+="\n区段原长  "+val(s.restMm())+" mm";
            text+="\n夹具直距  "+val(sample.directMm)+" mm";
            text+="\n第 "+QString::number(signal.peak+1)+" 帧  "+val(signal.time())+" s";
            if (spare< -eps) text+="\n直距已超过原长";
            if (!end) text+="\n仅统计已保存时段";
            reading->setText(text);
            reading->setToolTip(s.name()+"\n材料位置 "+val(s.fromMm)+" 至 "+val(s.toMm)+
                " mm，按无应力原长从首端量起。\n余量为区段原长减夹具直距，未扣除弯曲和绕行所需长度。请另查弯曲半径、载荷和净距。");
        } else if (ready && dynamicMode()) {
            dynamics.show(reading,signal,nearest,shownTime);
        } else if (ready) {
            const bool straight=signal.radius() && !canLocate;
            QString text=signal.radius()?"最小半径  ":signal.minimum?"最小值  ":"最大值  ";
            text+=signal.peakText();
            if (!straight) text+="\n第 "+QString::number(signal.peak+1)+" 帧  "+val(signal.time())+" s";
            if (relation.index) {
                const auto& p=signal.locations.at(size_t(signal.peak));
                text+="\n"+relation.pointLabel+" (mm)\n"+val(p[0])+"，"+val(p[1])+"，"+val(p[2]);
            }
            if (signal.limitMm>0.) {
                const bool exceeded=signal.trace.frames[size_t(signal.peak)].value*signal.limitMm>1.+1.e-9;
                text+=QString("\n下限 %1 mm，%2").arg(val(signal.limitMm),exceeded?"超限":"满足");
            }
            if (!end) text+="\n仅统计已保存时段";
            reading->setText(text);
            reading->setToolTip(signal.object+"  "+signal.title+"\n按保存帧统计，并列取首次。");
        }
        const auto& ref=baseline();
        forget->setEnabled(!ref.empty());
        comparable=false;
        section->setRowVisible(comparison,!ref.empty() && !harnessMode() && !responseMode());
        if (!ref.empty() && !harnessMode() && !responseMode()) {
            QString text="基准  ";
            if (ref.gap) text+=MotionOcc::CableStudy::gapText(ref.inspection.result.minimum.gapMm);
            else text+=ref.signal.peakText();
            const QString description=ref.gap?ref.inspection.firstName+" / "+ref.inspection.secondName+"  最小净距":
                ref.signal.object+"  "+ref.signal.title;
            QString reason,delta;
            if (ready && gaps==ref.gap) {
                if (gaps) {
                    if (MotionOcc::CableStudy::gapComparable(ref.inspection,report,reason))
                        delta=MotionOcc::CableStudy::gapDifference(ref.inspection,report);
                } else delta=MotionOcc::CableStudy::difference(ref.signal,signal,reason);
                comparable=!delta.isEmpty();
                if (comparable) text+="\n相对基准  "+delta;
                else if (reason.contains("已设为基准")) text="当前结果已设为基准";
                else if (!reason.isEmpty()) text="未比较  "+reason;
            } else text="已保留基准  "+description;
            comparison->setText(text);
            comparison->setToolTip(description+"\n变化量为当前值减基准值。两组按各自原始保存帧统计。");
        }
        syncHistory(ready);
        fitLabels();
    }

    void startInspection() {
        const auto info=view();
        if (!info.result || job.valid()) return;
        refresh();
        if (!dimensioned) return;
        double threshold=0.;
        QString error;
        const auto entered=limit->text().trimmed();
        if (entered.isEmpty() || !MotionOcc::parsePhysicalValue(entered,"mm",threshold,error) ||
            !std::isfinite(threshold) || threshold<0.) {
            showError(error.isEmpty()?QString("净距阈值应为非负长度。"):QString("净距阈值  ")+error);
            return;
        }
        QToolTip::hideText();
        bool plain=false;
        entered.toDouble(&plain);
        if (!plain) {
            const QSignalBlocker block(limit);
            const auto text=QString::number(threshold,'g',15);
            if (auto* calc=qobject_cast<MxFunctions::mCalcLineEdit*>(limit)) calc->setExpression(text);
            else limit->setText(text);
        }
        MotionOcc::CableStudy::Path a,b;
        const int id=selected(),second=other->currentData().toInt();
        MotionOcc::CableStudy::PartQuery query;
        if (partMode()) {
            query.source=info.parts;
            query.index=part->currentIndex()<0?-1:part->currentData().toInt();
            if (!MotionOcc::CableStudy::gatherPart(*info.result,query,error)) {showError(error);return;}
        }
        if (!MotionOcc::CableStudy::readPath(*info.result,*info.document,id,a,error) ||
            (!partMode() && second!=id && !MotionOcc::CableStudy::readPath(*info.result,*info.document,second,b,error))) {
            showError(error);return;
        }
        pending=serial;
        const bool complete=info.result->termination==MotionOcc::ResultTermination::EndTime;
        calculate->setEnabled(false);
        calculate->setText("检查中…");
        // 后台只使用已复制的中心线，切换选择或重新求解后作废旧任务。
        try {
            job=std::async(std::launch::async,[a=std::move(a),b=std::move(b),q=std::move(query),threshold,complete]() {
                if (q.source) return MotionOcc::CableStudy::inspectPart(a,q,threshold,complete);
                return MotionOcc::CableStudy::inspect(a,b.id<0?a:b,threshold,complete);
            });
            poll.start();
        } catch (const std::exception&) {
            calculate->setText("检查净距");
            calculate->setEnabled(true);
            showError("无法启动检查，请稍后再试。");
        }
    }
    void finishInspection() {
        if (!job.valid() || job.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
        poll.stop();
        calculate->setText("检查净距");
        calculate->setEnabled(dimensioned);
        try {
            auto value=job.get();
            if (pending!=serial || !view().result) return;
            report=std::move(value);
            updateReport();
            auto why=QString::fromUtf8(report.result.reason);
            if (report.result.minimum.valid && report.sampled.frames.empty())
                why+=QString::fromUtf8(report.sampled.reason);
            showError(why);
        } catch (const std::exception&) {
            if (pending==serial) showError("无法完成检查，请核对结果数据。");
        }
    }

    void exportFile(bool centerline,bool allRelations=false,int detail=0) {
        if (!view().result || (allRelations && !harnessMode())) return;
        const auto tag=detail==3?"逐帧净距":detail==1?"雨流循环谱":detail==2?"单元截面":
            !centerline && vibrationMode()?"线缆振动响应":!centerline && cycleMode()?"材料点时程":allRelations?"线束时程":centerline?"线缆中心线":dynamicMode()?"线缆分段":gapMode()?"线缆净距":spanMode()?"夹具间余量":"线缆时程";
        const int token=serial;
        QPointer<MotionCableStudyPanel> guard(this);
        auto file=QFileDialog::getSaveFileName(section,QString("导出%1").arg(tag),QString(tag)+".csv","CSV (*.csv)");
        if (!guard || file.isEmpty() || token!=serial) return;
        if (!file.endsWith(".csv",Qt::CaseInsensitive) && QFileInfo::exists(file+".csv")) {
            showError("同名文件已存在，请选择文件并确认覆盖。");
            return;
        }
        if (!file.endsWith(".csv",Qt::CaseInsensitive)) file+=".csv";
        QString error;
        const auto info=view();
        if (!info.result) {showError("结果已变化，请重新打开线缆检查。");return;}
        const bool saved=detail==3?saveGapFrames(file,error):detail?response->exportData(file,detail,error):allRelations?MotionOcc::Harness::exportCsv(file,*info.result,selected(),error):save(file,centerline,error);
        if (!saved) showError(error);
        else {
            showError("已保存 "+QFileInfo(file).fileName());
            issue->setToolTip(QDir::toNativeSeparators(QFileInfo(file).absoluteFilePath()));
        }
    }

public:
    MotionCableStudyPanel(Section* owner,QLineEdit* threshold,Source sourceFn,Seek seekFn,Plot plotFn)
        : QObject(owner),section(owner),current(std::move(sourceFn)),seek(std::move(seekFn)),plot(std::move(plotFn)),limit(threshold) {
        section->setObjectName("motionCableStudy");
        mode=combo("mxCableStudyMode","检查内容");
        mode->addItem("弯曲与载荷");mode->addItem("运动净距");mode->addItem("零件表面净距");mode->addItem("夹具间余量");
        mode->addItem("动态校核");
        mode->addItem("振动响应","vibration");
        mode->addItem("应变与疲劳","cycles");
        cable=combo("mxCableStudySource","线缆");
        response=new CableResponsePanel(section,[this]{if (active && responseMode()) refresh();},
                                        [this](int detail){if (cycleMode()) exportFile(false,false,detail);});
        field=combo("mxCableDynamicField","云图");
        field->setToolTip("截面取相邻单元的较大值。弯曲利用率为曲率乘半径下限，100% 以上按色标上限显示。时程和基准按最小半径或最大力矩统计。");
        quantity=combo("mxCableStudyQuantity","物理量");
        harnessIndex=combo("mxCableHarnessIndex","连接对象");
        harnessField=combo("mxCableHarnessField","结果量");
        mount=combo("mxCableStudyMount","夹具位置");
        mount->setToolTip("按从首端到末端的顺序列出有载荷结果的夹具。路径点编号与布线路径一致。");
        axis=combo("mxCableStudyAxis","分量");
        axis->addItem("合量",-1);
        for (int i=0;i<3;++i) axis->addItem("全局 "+QString("XYZ").mid(i,1),i);
        axis->setToolTip("线缆作用在夹具上的力或力矩。合量取三分量的模，分量沿全局坐标轴，保留正负号。");
        extreme=combo("mxCableStudyExtreme","统计");
        extreme->addItem("最大值");extreme->addItem("最小值");
        extreme->setToolTip("按分量的有符号值比较。查看负方向载荷时选最小值。");
        span=combo("mxCableStudySpan","区段");
        quantity->setToolTip("统计所选线缆的保存帧极值。夹具受力及力矩可进一步选择夹具位置和分量。");
        other=combo("mxCableStudyOther","检查对象");
        other->setToolTip("选择另一条线缆，或检查自身非相邻线段。自身检查会排除首帧弧长相近的局部区域。");
        withPart=new QCheckBox("检查指定零件",section);
        withPart->setObjectName("mxArchWithPart");
        withPart->setToolTip("对每条候选路径，检查线缆与一个刚性零件全行程的表面净距。");
        section->addRow(withPart);
        carrier=combo("mxCableStudyCarrier","运动体");
        partFilter=new QLineEdit(section);
        partFilter->setObjectName("mxCablePartFilter");
        partFilter->setPlaceholderText("名称或编号");
        partFilter->setToolTip("按当前运动体的零件名称片段或完整编号筛选。编号只在本次装配内有效。");
        partFilter->setClearButtonEnabled(true);
        partFilter->setMinimumWidth(0);
        partFilter->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        section->addRow("筛选零件",partFilter);
        part=combo("mxCableStudyPart","零件");
        partGap=cableLimitEdit(section,"mxArchPartGap",
            "零件表面与线缆的净距须大于此值。可输入 2 mm 或 0.002 m。只检查三角面，不判断初始包含。");
        partGap->setText("0 mm");
        section->addRow("零件净距",partGap);
        limit->setObjectName("mxCableGapLimit");
        // 检查命令必须读取当前输入，不能在失焦时悄悄使用上一次的阈值。
        limit->setProperty("mxKeepInvalidQuantity",true);
        limit->setMinimumWidth(0);
        limit->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        limit->setToolTip("表面净距小于或等于此值时提示。可输入 4 mm 或 0.004 m。零表示只查接触和重叠。");
        gapLabel=new PanelLabel("净距阈值",section);
        section->addRow(gapLabel,limit);
        calculate=button(owner,"mxCableGapRun","检查净距",
            "沿全时程检查求解节点之间的线段，帧间按节点位置线性插值。圆形用外径，矩形用外接圆，直接刚度用检查外径。");
        reading=label("mxCableStudyReading");
        comparison=label("mxCableStudyDelta");
        issue=label("mxCableStudyIssue");
        jump=line();
        locate=button(jump,"mxCableStudyLocate","定位最大值","暂停回放，定位极值时刻。金色标记表示所选极值点或两侧外表面。");
        history=button(jump,"mxCableStudyHistory","查看时程","按保存帧显示所选量。");
        first=button(jump,"mxCableGapFirst","首次达到","定位净距首次小于或等于阈值的时刻。金色标记指示两侧表面，云图和曲线保留原物理量。");
        gapControls=line();
        gapPlot=button(gapControls,"mxCableGapPlot","查看时程","显示每个保存帧的最小净距。");
        gapSave=button(gapControls,"mxCableGapSeries","导出时程","保存各帧的净距、阈值、最近位置和对应线段或三角面。");
        section->setRowVisible(gapControls,false);
        framing=line();
        auto* focusCable=button(framing,"mxCableFrameLine","聚焦线缆","按所选线缆所有保存帧的范围调整取景，保持观察方向。");
        focusHarness=button(framing,"mxCableFrameHarness","整束","按本次求解的全部柔性线缆调整视图，保持当前观察方向。");
        connect(focusHarness,&QPushButton::clicked,this,[this]{
            if (frameView && view().result) frameView(-2);
        });
        auto* scene=button(framing,"mxCableFrameScene","显示全景","恢复总成视图，保持观察方向。");
        connect(focusCable,&QPushButton::clicked,this,[this]{
            if (frameView && view().result) frameView(selected());
        });
        connect(scene,&QPushButton::clicked,this,[this]{
            if (frameView && view().result) frameView(-1);
        });
        lineRef=line();
        keep=button(lineRef,"mxCableStudyKeep","设为基准","保留当前选择的结果，用于下一次求解后的比较。");
        forget=button(lineRef,"mxCableStudyClear","清除基准","仅清除比较基准。");
        exports=line();
        write=button(exports,"mxCableStudyExport","导出结果","导出当前检查结果。夹具载荷含全局三分量和作用位置。基准可比时同时导出两组原始数据。");
        path=button(exports,"mxCableStudyPath","导出中心线","导出所有保存帧的节点序号、累计折线长和世界坐标，长度单位为 mm。");
        harnessExport=button(section,"mxCableHarnessExport","导出整组","导出所选线缆全部分支、导向夹和线间接触的时程及定位坐标。");
        const auto changed=qOverload<int>(&QComboBox::currentIndexChanged);
        connect(mode,changed,this,[this]{
            if (partMode() || (optimizeMode() && withPart->isChecked())) selectBodies();
            if (dynamicMode() && visiblePlot && visiblePlot()) showingHistory=true;
            refresh();
        });
        connect(field,changed,this,[this]{if (dynamicMode()) refresh();});
        connect(withPart,&QCheckBox::toggled,this,[this](bool enabled){
            if (!active || !optimizeMode()) return;
            if (enabled) selectBodies();
            refresh();
        });
        connect(partFilter,&QLineEdit::textChanged,this,[this]{
            if (active && (partMode() || optimizeMode())) {selectPart();refresh();}
        });
        connect(carrier,changed,this,[this]{
            const QSignalBlocker block(partFilter);
            partFilter->clear();selectPart();refresh();
        });
        connect(part,changed,this,[this]{refresh();});
        connect(cable,changed,this,[this]{selectFields();});
        connect(quantity,changed,this,[this]{selectMounts();});
        connect(harnessIndex,changed,this,[this]{selectHarnessField();refresh();});
        connect(harnessField,changed,this,[this]{refresh();});
        connect(harnessExport,&QPushButton::clicked,this,[this]{exportFile(false,true);});
        for (auto* c:{mount,axis,extreme}) connect(c,changed,this,[this]{refresh();});
        connect(span,changed,this,[this]{if (spanMode()) refresh();});
        connect(other,changed,this,[this]{secondChosen=true;refresh();});
        connect(limit,&QLineEdit::textChanged,this,[this]{if (active && gapMode())refresh();});
        poll.setInterval(25);
        connect(&poll,&QTimer::timeout,this,[this]{finishInspection();});
        connect(calculate,&QPushButton::clicked,this,[this]{startInspection();});
        connect(gapSave,&QPushButton::clicked,this,[this]{exportFile(false,false,3);});
        const auto togglePlot=[this]{
            if (!view().result) {closeHistory();return;}
            if (showingHistory) closeHistory();
            else showingHistory=true;
            updateReport();
        };
        connect(history,&QPushButton::clicked,this,togglePlot);
        connect(gapPlot,&QPushButton::clicked,this,togglePlot);
        connect(locate,&QPushButton::clicked,this,[this]{
            if (!view().result) return;
            focus=Peak;
            if (gapMode()) updateReport();
            seek(gapMode()?report.result.minimum.seconds:signal.time());
        });
        connect(first,&QPushButton::clicked,this,[this]{
            if (!view().result) return;
            if (dynamicMode()) {
                if (!dynamics.hasFirst()) return;
                focus=First;
                seek(dynamics.firstTime());
                return;
            }
            if (!report.result.first.valid) return;
            focus=First;
            updateReport();
            seek(report.result.first.seconds);
        });
        connect(keep,&QPushButton::clicked,this,[this]{
            if (!view().result) return;
            baseline()={gapMode(),signal,report};
            updateReport();
        });
        connect(forget,&QPushButton::clicked,this,[this]{baseline()={};updateReport();});
        connect(path,&QPushButton::clicked,this,[this]{exportFile(true);});
        connect(write,&QPushButton::clicked,this,[this]{exportFile(false);});
        section->hide();
    }

    void bindOptimization(QLineEdit* length,CableArchStudyPanel::Apply apply,std::function<bool()> plotVisible) {
        if (optimizer) return;
        visiblePlot=std::move(plotVisible);
        mode->insertItem(5,"余量优化","optimization");
        optimizer=new CableArchStudyPanel(section,length,limit,{withPart,carrier,part,partGap,partFilter},[this]{return view().result;},[this]{return view().input;},std::move(apply));
        optimizer->chart=[this](const CableHistory& lines) {
            if (!plot || !optimizeMode()) return;
            if (!lines.valid()) {closeHistory();return;}
            if (!showingHistory && lines.titles.size()<2 && (!visiblePlot || !visiblePlot())) return;
            if (plot(&lines)) showingHistory=true;
            else closeHistory();
        };
        if (auto* reportLabel=section->findChild<QLabel*>("mxArchReport"))
            reportLabel->installEventFilter(this);
    }
    void bindContour(QComboBox* values,QComboBox* groups,std::function<void(int)> fit) {
        frameView=std::move(fit);
        contour=values;category=groups;
        const auto matchField=[this]{
            if (!dynamicMode() || switching || !contour || !active) return;
            const auto i=field->findData(contour->currentData());
            if (i>=0) field->setCurrentIndex(i);
            else mode->setCurrentIndex(0);
        };
        if (values) connect(values,qOverload<int>(&QComboBox::currentIndexChanged),this,matchField);
        if (groups) connect(groups,qOverload<int>(&QComboBox::currentIndexChanged),this,matchField);
    }
    void onDeselect(std::function<void()> fn) {redraw=std::move(fn);}
    void resetFocus() {
        const bool wasFirst=focus==First;
        focus=None;
        if (wasFirst && active && gapMode()) updateReport();
    }

    bool saveGapFrames(const QString& file,QString& error) const {
        error.clear();
        if (!gapMode() || !view().result || report.sampled.frames.empty()) {
            error="请先完成当前对象的净距检查。";return false;
        }
        const auto& ref=baseline();
        return MotionOcc::CableStudy::exportClearanceFrames(file,report,error,comparable?&ref.inspection:nullptr);
    }
    bool save(const QString& file,bool centerline,QString& error) const {
        error.clear();
        const auto info=view();
        if (!info.result) {error="结果已变化，请重新打开线缆检查。";return false;}
        if (centerline) {
            MotionOcc::CableStudy::Path p;
            return MotionOcc::CableStudy::readPath(*info.result,*info.document,selected(),p,error,false) && MotionOcc::CableStudy::exportPath(file,p,error);
        }
        const auto& ref=baseline();
        if (responseMode()) return response->exportData(file,0,error);
        if (optimizeMode() && optimizer) return optimizer->exportComparison(file,error);
        if (dynamicMode()) return MotionOcc::CableField::exportCsv(*info.result,selected(),file,error);
        if (spanMode()) return MotionOcc::CableStudy::exportSpans(file,signal,comparable?&ref.signal:nullptr,error);
        if (partMode()) return MotionOcc::CableStudy::exportPartInspection(file,report,error,comparable?&ref.inspection:nullptr);
        return gapMode()?MotionOcc::CableStudy::exportInspection(file,report,error,comparable?&ref.inspection:nullptr):
                         MotionOcc::CableStudy::exportSignals(file,signal,comparable?&ref.signal:nullptr,error);
    }

    void clear() {
        closeHistory();
        if (!active) return;
        if (optimizer) optimizer->select(false,nullptr,-1);
        ++serial;
        section->hide();
        active=false;choices.clear();run.clear();
        source=nullptr;storage=nullptr;
        dynamics.reset();response->clear();nearest=-1;
        report={};signal={};focus=None;
    }
    void sync(const Solve* result,const MotionOcc::NativeMotionDocument& doc,
              const QSet<int>& ids,double seconds,QVector<QVector3D>& selectedPoints,int frame) {
        nearest=frame;shownTime=seconds;
        if (!result || ids.isEmpty()) {clear();return;}
        if (!active || source!=result || run!=result->runId || storage!=result->channels.data() || choices!=ids) {
            closeHistory();
            focus=None;
            // 线缆编号仅在工程内有效。刷新同一求解记录时保留选择，切换记录时重新选取。
            const bool sameRun=active && run==result->runId && (!run.isEmpty() || source==result);
            const int old=sameRun?selected():-1;
            if (!sameRun) {
                response->clear();
                secondChosen=false;
                const QSignalBlocker block(withPart);
                withPart->setChecked(false);
                const QSignalBlocker filtering(partFilter);
                partFilter->clear();
            }
            active=true;source=result;run=result->runId;storage=result->channels.data();choices=ids;
            section->show();
            QSignalBlocker guard(cable);
            cable->clear();
            auto order=ids.values();
            std::sort(order.begin(),order.end());
            for (int id:order) {
                const auto n=MotionOcc::CableStudy::name(doc,id);
                cable->addItem(n,id);
                cable->setItemData(cable->count()-1,QString("%1  (#%2)").arg(n).arg(id),Qt::ToolTipRole);
            }
            const int choice=cable->findData(old);
            cable->setCurrentIndex(std::max(0,choice));
            if (partMode() || (optimizeMode() && withPart->isChecked())) selectBodies();
            selectFields();
        }
        if (dynamicMode() && signal.peak>=0 && dynamics.show(reading,signal,frame,seconds)) fitLabels();
        if (focus==None) return;
        if (dynamicMode() && focus==First) {
            if (std::abs(seconds-dynamics.firstTime())>1.e-9) {resetFocus();return;}
            if (frame>=0 && size_t(frame)<signal.locations.size()) selectedPoints.append(point(signal.locations[size_t(frame)]));
            return;
        }
        const auto& hit=focus==First?report.result.first:report.result.minimum;
        const double t=gapMode()?hit.seconds:signal.time();
        if (std::abs(seconds-t)>1.e-9*std::max(1.,std::abs(t))) {resetFocus();return;}
        if (gapMode() && hit.valid) {
            MotionOcc::CableStudy::Gap::Vec a,b;
            MotionOcc::CableStudy::surfacePoints(hit,a,b);
            selectedPoints.append(point(a));
            selectedPoints.append(point(b));
        } else if (!gapMode() && signal.peak>=0) {
            const auto index=size_t(signal.peak);
            if (index<signal.locations.size()) selectedPoints.append(point(signal.locations[index]));
            if (index<signal.spanFrames.size()) selectedPoints.append(point(signal.spanFrames[index].end));
        }
    }
};
} // namespace MxMotionExt
