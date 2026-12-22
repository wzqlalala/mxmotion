#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableArchStudy.h"
#include "NativePhysicalInput.h"
#include "MotionCableControls.h"
#include "MotionCableHistory.h"
#include "mFoldSection.h"
#include <QDir>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QTimer>
#include <QFileDialog>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <chrono>
#include <future>
#include <functional>

namespace MxMotionExt {

class CableArchStudyPanel final : public QObject {
    using Job=MotionOcc::CableArchStudy::Job;
    using Goal=MotionOcc::CableArchStudy::Goal;
    using Run=MotionOcc::RigidResult;
    using Input=MotionOcc::NativeMotionInput;
    using Fold=MechMainWindow::FoldSection;
public:
    using Apply=std::function<bool(const QJsonObject&,const QJsonObject&)>;
    using Query=std::function<const Input*()>;
    using Current=std::function<const Run*()>;
    using Chart=std::function<void(const CableHistory&)>;
    Chart chart;
    struct SurfaceFields {
        QCheckBox* enabled;
        QComboBox* carrier;
        QComboBox* part;
        QLineEdit* gap;
        QLineEdit* filter;
    };
private:
    Fold* section;
    QLineEdit* increase;
    QLineEdit* gap;
    QLineEdit* forceLimit;
    SurfaceFields surface;
    bool checkGap=false;
    QComboBox *goal,*choice,*resultField;
    QPushButton *run,*apply,*save;
    QLabel* text;
    QWidget* actions;
    Current current;
    Query snapshot;
    Apply modify;
    std::shared_ptr<Job> job;
    std::future<void> worker;
    QTimer check;
    const Run* source=nullptr;
    QString key;
    int id=-1;
    bool shown=false,expired=false;

    static QString num(double v) {return QString::number(v,'g',6);}
    static QString radius(double k) {return k>1.e-12?num(1./k)+" mm":QStringLiteral("直线");}
    void note(const QString& label,const QString& tip={}) {
        text->setText(label);
        text->setToolTip(tip.isEmpty()?label:tip);
        section->setRowVisible(text,!label.isEmpty());
        section->refreshLayout();
    }
    void results(bool show) {
        if (!show) apply->setEnabled(false);
        section->setRowVisible(actions,show);
        section->setRowVisible(choice,show);
        section->setRowVisible(resultField,show);
    }
    bool same() const {
        const auto* r=current();
        return shown && source && source==r && r->runId==key && !expired;
    }
    void edit(bool on) {
        increase->setEnabled(on);goal->setEnabled(on);forceLimit->setEnabled(on);
        surface.enabled->setEnabled(on);surface.filter->setEnabled(on);
        surface.carrier->setEnabled(on);surface.part->setEnabled(on);surface.gap->setEnabled(on);
        if (shown && checkGap) gap->setEnabled(on);
        run->setText(on?"计算候选路径":"停止计算");
        run->setToolTip(on?"保留端点和切向，复算六条拱形路径，按弯曲、载荷及已选的净距条件筛选。":
                        "停止本轮搜索，不改动工程。");
        run->setEnabled(!on || (source && snapshot() && modify));
    }
    void invalidate() {
        if (worker.valid()) {
            expired=true;
            if (job) job->cancel.store(true);
            return;
        }
        job.reset();
        results(false);
    }
    using Evaluation=MotionOcc::CableArchStudy::Evaluation;
    void compare(const Evaluation& initial,int selected=0,const Evaluation* other=nullptr) {
        if (!chart) return;
        CableHistory lines;
        const bool forces=resultField->currentIndex()==1;
        const auto quantity=forces?QStringLiteral("两端较大合力"):QStringLiteral("弯曲利用率");
        lines.unit=forces?"N":"%";
        auto add=[&](const Evaluation& v,const QString& label,const QColor& color) {
            QVector<double> time,values;
            time.reserve(int(v.samples.size()));
            values.reserve(int(v.samples.size()));
            for (const auto& sample:v.samples) {
                time.append(sample.timeS);
                values.append(forces?sample.mountForceN:sample.bendPercent);
            }
            lines.titles<<label+" · "+quantity;
            lines.colors<<color;
            lines.times.append(std::move(time));
            lines.values.append(std::move(values));
        };
        if (initial.valid()) add(initial,"原路径",QColor(202,105,20));
        if (selected>0 && other && other->valid()) add(*other,QString("方案 %1").arg(selected),QColor(18,103,193));
        if (other && other->valid() && (!forces || initial.forceLimitN>0.) && initial.samples.size()>1) {
            const double v=forces?initial.forceLimitN:100.;
            lines.titles<<(forces?QStringLiteral("夹具合力上限"):QStringLiteral("弯曲上限"));
            lines.colors<<QColor(175,61,65);
            lines.times.append(QVector<double>{initial.samples.front().timeS,initial.samples.back().timeS});
            lines.values.append(QVector<double>{v,v});
        }
        chart(lines);
    }
    void reset() {
        invalidate();
        if (!shown || worker.valid()) return;
        const auto* input=snapshot();
        const auto reason=input?MotionOcc::CableArchStudy::eligibility(input->document.entity("flexibleCables",id),
                                                                         input->document.collection("flexibleCables")):
            QStringLiteral("请在当前工程中重新求解。");
        edit(true);
        {
            const QSignalBlocker block(resultField);
            resultField->setCurrentIndex(goal->currentData().toInt()==int(Goal::MountForce)?1:0);
        }
        run->setEnabled(run->isEnabled() && reason.isEmpty());
        const bool missing=surface.enabled->isChecked() && surface.part->currentIndex()<0;
        if (missing) run->setEnabled(false);
        if (!reason.isEmpty()) note(reason);
        else if (missing) note(surface.part->count()?"请选择一个零件。":
            surface.filter->text().isEmpty()?"没有可检查的刚性零件。":"未找到匹配的零件。");
        else note({});
        Evaluation original;
        if (input && source && same() && reason.isEmpty())
            MotionOcc::CableArchStudy::measure(*source,id,original,input->document.entity("flexibleCables",id));
        compare(original);
    }
    void start() {
        if (worker.valid()) {
            job->cancel.store(true);
            run->setEnabled(false);
            note("正在停止计算…");
            return;
        }
        const auto* input=snapshot();
        if (!input || !same()) {note("工况已变化，请重新求解。");return;}
        QString error;
        double limit=0.;
        if (!MotionOcc::parsePhysicalValue(increase->text().trimmed(),"mm",limit,error) || !std::isfinite(limit) || limit<=0.) {
            note("请输入大于零的长度。",error);return;
        }
        MotionOcc::CableArchStudy::Conditions limits;
        const auto force=forceLimit->text().trimmed();
        if (!force.isEmpty() && (!MotionOcc::parsePhysicalValue(force,"N",limits.forceLimitN,error) ||
            !std::isfinite(limits.forceLimitN) || limits.forceLimitN<=0.)) {
            note("夹具力上限须为正的力，留空不限。",error);return;
        }
        if (surface.enabled->isChecked()) {
            if (!surface.part->currentData().isValid() || !surface.carrier->currentData().isValid()) {
                note("请选择有表面网格的刚性零件。");return;
            }
            limits.partIndex=surface.part->currentData().toInt();
            if (!MotionOcc::parsePhysicalValue(surface.gap->text().trimmed(),"mm",limits.partGapMm,error) ||
                !std::isfinite(limits.partGapMm) || limits.partGapMm<0.) {
                note("零件净距应为非负长度。",error);return;
            }
        }
        double minGap=0.;
        if (checkGap && (!MotionOcc::parsePhysicalValue(gap->text().trimmed(),"mm",minGap,error)
                         || !std::isfinite(minGap) || minGap<0.)) {
            note("净距阈值应为非负长度。",error);return;
        }
        invalidate();
        auto item=std::make_shared<Job>();
        try {
            error=item->prepare(*input,*source,id,limit,Goal(goal->currentData().toInt()),minGap,limits);
            if (!error.isEmpty()) {note(error);return;}
            compare(item->baseline);
            worker=std::async(std::launch::async,[item]{item->run();});
        } catch (const std::exception& e) {note(QString::fromUtf8(e.what()));return;}
        job=std::move(item);
        edit(false);
        note("正在求解  0%");
        check.start();
    }
    void update() {
        if (!worker.valid()) return;
        if (worker.wait_for(std::chrono::seconds(0))!=std::future_status::ready) {
            if (!same()) {job->cancel.store(true);return;}
            if (!job->cancel.load()) {
                const auto label=QString("正在求解  %1%").arg(job->progress.load()/10);
                if (text->text()!=label) note(label);
            }
            return;
        }
        worker.get();
        check.stop();
        const bool stale=!same();
        expired=false;
        if (stale) {reset();return;}
        edit(true);
        if (job->cancel.load()) {note("已停止，原路径保留。");return;}
        if (!job->message.isEmpty()) {note(job->message);return;}
        const auto& search=*job->search;
        {
            const QSignalBlocker blocker(choice);
            choice->clear();
            for (int i=0;i<int(search.trials.size());++i) {
                const auto& t=search.trials[i];
                auto name=i?QString("方案 %1").arg(i):QStringLiteral("原路径");
                if (i==search.best) name+=i?" · 推荐":" · 保留";
                else if (!t.response.valid()) name+=" · 未完成";
                else if (!t.eligible) name+=" · "+job->reason(i).section("、",0,0);
                choice->addItem(name,i);
                const auto msg=job->reason(i);
                choice->setItemData(i,msg.isEmpty()?name:msg,Qt::ToolTipRole);
            }
            choice->setCurrentIndex(std::max(0,search.best));
        }
        results(true);
        showChoice();
    }
    void showChoice() {
        if (!job || worker.valid() || !same()) return;
        const auto& search=*job->search;
        const int i=choice->currentIndex();
        if (i<0 || i>=int(search.trials.size())) return;
        const auto& t=search.trials[i];
        apply->setEnabled(i>0 && t.eligible);
        const auto& a=search.trials.front().response;
        const auto& b=t.response;
        compare(a,i,&b);
        if (!b.valid()) {note("这条路径未完成求解。",job->reason(i));return;}
        const auto both=[i](const QString& x,const QString& y){return i?x+" → "+y:x;};
        auto label=QString("长度  %1 mm\n最小半径  %2\n夹具力峰值  %3 N")
            .arg(both(num(a.lengthMm),num(b.lengthMm)),
                 both(radius(a.bends.peakPerMm),radius(b.bends.peakPerMm)),both(num(a.forceN),num(b.forceN)));
        if (b.bends.overFrames) label+=QString("\n超限 %1 帧").arg(b.bends.overFrames);
        if (const auto* over=b.firstOverload())
            label+=QString("\n%1端首次过载  %2 s").arg(over->end?"末":"首",num(over->timeS));
        if (!b.spacing.neighbors.empty()) {
            const auto gapText=[](const auto& v) {return v.resolved && v.minimum.valid ? num(v.minimum.gapMm) : QStringLiteral("未定");};
            label+=QString("\n线间净距  %1 mm").arg(both(gapText(a.spacing),gapText(b.spacing)));

        }
        if (b.surface.enabled()) {
            const auto distance=[](const auto& v){return v.resolved()?num(v.result.minimum.gapMm):QStringLiteral("未定");};
            label+=QString("\n零件净距  %1 mm").arg(both(distance(a.surface),distance(b.surface)));
            if (b.surface.resolved()) {
                const auto& r=b.surface.result;
                label+=QString("\n最近处  第 %1 段，%2 s").arg(qulonglong(r.minimum.segment+1)).arg(num(r.minimum.seconds));
                if (r.first.valid) label+=QString("\n首次触限  %1 s").arg(num(r.first.seconds));
            }
        }
        if (!t.eligible) label+="\n"+job->reason(i);
        if (search.best<0) label+="\n无满足条件的候选路径";
        auto tip=QString("按原路径与所选方案的顺序显示。弯曲峰值时刻 %1 s，夹具力峰值在%2，时刻 %3 s。\n线间净距按节点直弦及帧间线性插值计算。请另查未选零件和自身重叠。")
            .arg(num(b.bends.peakTimeS),b.forceEnd?"末端":"首端",num(b.forceTimeS));
        if (b.spacing.resolved && b.spacing.minimum.valid)
            tip+=QString("\n最近线缆  %1，时刻 %2 s。").arg(MotionOcc::CableStudy::name(job->input.document,b.spacing.nearest),num(b.spacing.minimum.seconds));
        if (const auto* p=job->surface.part()) {
            tip+="\n"+p->bodyName+" / "+p->name;
            const auto& r=b.surface.result;
            if (b.surface.resolved())
                tip+=QString("\n三角面 %1，表面位置 (%2, %3, %4) mm。").arg(qulonglong(r.minimum.triangle+1))
                    .arg(num(r.minimum.pointB[0]),num(r.minimum.pointB[1]),num(r.minimum.pointB[2]));
            else if (r.reason) tip+="\n"+QString::fromUtf8(r.reason);
        }
        note(label,tip);
    }
    void accept() {
        if (!job || !same() || worker.valid()) return;
        const int i=choice->currentIndex();
        if (i<1 || i>=int(job->search->trials.size())) return;
        const auto& t=job->search->trials[i];
        if (!t.eligible) return;
        const auto before=job->original;
        const auto after=MotionOcc::CableArchStudy::modify(before,t.shape);
        const auto change=modify;
        QPointer<CableArchStudyPanel> guard(this);
        const bool ok=change && change(before,after);
        if (!guard) return;
        if (ok) {
            invalidate();run->setEnabled(false);
            note("已应用，请重新求解并检查运动净距。");
        } else note("线缆或工况已变化，请重新求解。");
    }
    void write() {
        const auto item=job;
        if (!item || !same() || worker.valid()) return;
        QPointer<CableArchStudyPanel> guard(this);
        const auto f=QFileDialog::getSaveFileName(section,"导出候选路径对比","余量优化.csv","CSV (*.csv)");
        if (!guard || f.isEmpty() || item!=job || !same()) return;
        QString error;
        if (!item->save(f,error)) note(error);
    }

public:
    CableArchStudyPanel(Fold* s,QLineEdit* length,QLineEdit* threshold,SurfaceFields fields,Current get,Query query,Apply change)
        : QObject(s),section(s),increase(length),gap(threshold),surface(fields),current(std::move(get)),snapshot(std::move(query)),modify(std::move(change)) {
        const auto combo=[&](const char* name,const char* title) {
            auto* c=new QComboBox(s);
            c->setObjectName(name);makeComboCompactShrinkable(c,4);
            s->addRow(title,c);return c;
        };
        goal=combo("mxArchGoal","优化目标");
        goal->addItem("增大最小半径",int(Goal::Bend));
        goal->addItem("减小夹具峰值力",int(Goal::MountForce));
        goal->addItem("减少新增线长",int(Goal::Length));
        goal->setToolTip("按原工况复算，检查弯曲半径、初始线长和与其他柔性线缆的净距。");
        increase->setObjectName("mxArchAllowance");
        increase->setToolTip("允许增加的初始中心线长度。可输入 10 mm 或 0.01 m。");
        s->addRow("增量上限",increase);
        forceLimit=cableLimitEdit(s,"mxArchForceLimit",
            "每个保存帧分别检查两端夹具的三分量合力。可输入 150 N 或 0.15 kN，等于上限时合格。","不限 (N)");
        s->addRow("夹具力上限",forceLimit);
        run=new QPushButton("计算候选路径",s);
        run->setObjectName("mxArchRun");styleCableRowAction(run,3,true);s->addRow(run);
        choice=combo("mxArchChoice","候选路径");
        resultField=combo("mxArchCurve","对比曲线");
        resultField->addItems({"弯曲利用率","夹具合力"});
        resultField->setToolTip("切换已解曲线。夹具合力取当前帧两端的较大值。");
        text=new QLabel(s);
        text->setObjectName("mxArchReport");
        text->setWordWrap(true);text->setTextFormat(Qt::PlainText);
        text->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);s->addRow(text);
        actions=new QWidget(s);
        auto* row=new QHBoxLayout(actions);
        row->setContentsMargins(0,0,0,0);row->setSpacing(4);
        apply=new QPushButton("应用路径",actions);save=new QPushButton("导出对比",actions);
        apply->setObjectName("mxArchApply");save->setObjectName("mxArchSave");
        apply->setToolTip("将所选预成形写入线缆。可以撤销。应用后请复算，另查其余零件和自身重叠。");
        save->setToolTip("导出原路径与所有候选的长度、半径、净距、夹具载荷、超限时刻与最近位置。");
        for (auto* b:{apply,save}) {styleCableRowAction(b,3);row->addWidget(b,1,Qt::AlignTop);}
        s->addRow(actions);
        check.setInterval(110);
        connect(&check,&QTimer::timeout,this,[this]{update();});
        connect(run,&QPushButton::clicked,this,[this]{start();});
        connect(choice,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{showChoice();});
        connect(resultField,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{showChoice();});
        connect(forceLimit,&QLineEdit::textChanged,this,[this]{if (shown) reset();});
        connect(surface.gap,&QLineEdit::textChanged,this,[this]{if (shown && surface.enabled->isChecked()) reset();});
        connect(goal,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{reset();});
        connect(increase,&QLineEdit::textChanged,this,[this]{reset();});
        connect(gap,&QLineEdit::textChanged,this,[this]{if (shown && checkGap) reset();});
        connect(apply,&QPushButton::clicked,this,[this]{accept();});
        connect(save,&QPushButton::clicked,this,[this]{write();});
        select(false,nullptr,-1);
    }
    void select(bool on,const Run* result,int cable,bool neighbors=false) {
        if (shown && !on) {
            gap->setEnabled(true);
            surface.enabled->setEnabled(true);surface.filter->setEnabled(true);
            surface.carrier->setEnabled(true);surface.part->setEnabled(true);surface.gap->setEnabled(true);
        }
        shown=on;
        checkGap=on && neighbors;
        source=on?result:nullptr;
        id=cable;
        key=source?source->runId:QString();
        for (auto* row:QList<QWidget*>{goal,increase,forceLimit,run}) section->setRowVisible(row,on);
        results(false);
        section->setRowVisible(text,false);
        reset();
    }
    bool exportComparison(const QString& path,QString& issue) const {
        return job && !worker.valid() && same() && job->save(path,issue);
    }
    ~CableArchStudyPanel() override {
        if (job) job->cancel.store(true);
        if (worker.valid()) worker.wait();
    }
};
} // namespace MxMotionExt
