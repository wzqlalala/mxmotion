#pragma once
#pragma execution_character_set("utf-8")

#include "MotionCableControls.h"
#include "NativeCableFitStudy.h"
#include "NativePhysicalInput.h"
#include "mFoldSection.h"
#include <QComboBox>
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QSignalBlocker>
#include <QThread>
#include <QTimer>
#include <functional>

namespace MxMotionExt::CableRouting {
namespace Fit=MotionOcc::CableFit;

class FitJob final : public QThread {
public:
    Fit::Input input;
    std::shared_ptr<const MotionOcc::CableRoute::Space> space;
    std::atomic_bool stop{false};
    std::atomic<int> finishedCount{0};
    Fit::Report result;
    void run() override {
        try {result=Fit::run(input,space.get(),&stop,&finishedCount);}
        catch (...) {result={};result.issue="安装计算中断，请检查夹具与材料设置。";}
    }
    ~FitJob() override {stop.store(true);wait();}
};

class FitEnvelopeJob final : public QThread {
public:
    Fit::Input input;
    Fit::Design design;
    int index=-1;
    std::atomic_bool stop{false};
    Fit::Envelope result;
    void run() override {
        try {result=Fit::envelope(input,design,index,&stop);}
        catch (...) {result={};result.issue="公差包络生成中断，请检查模型范围。";}
    }
    ~FitEnvelopeJob() override {stop.store(true);wait();}
};

class FitReadings final : public QWidget {
    QLabel *labels,*numbers;
public:
    FitReadings(QWidget* parent,const char* name):QWidget(parent) {
        setObjectName(name);
        auto* row=new QHBoxLayout(this);
        row->setContentsMargins(0,0,0,0);row->setSpacing(MxFunctions::UiMetrics::rowGap());
        labels=new QLabel(this);numbers=new QLabel(this);
        for (auto* w:{labels,numbers}) {
            w->setTextFormat(Qt::PlainText);
            w->setTextInteractionFlags(Qt::TextSelectableByMouse);
            w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        }
        numbers->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        row->addWidget(labels,4);row->addWidget(numbers,6);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    }
    void showValues(const QStringList& titles,const QStringList& values) {
        labels->setText(titles.join('\n'));numbers->setText(values.join('\n'));
        QStringList info;
        for (int i=0;i<titles.size();++i) info<<titles.at(i)+"  "+values.value(i);
        setAccessibleDescription(info.join("  "));
        setMinimumHeight(std::max(labels->sizeHint().height(),numbers->sizeHint().height()));
        updateGeometry();
    }
    void clear() {showValues({},{});setToolTip({});}
};

// 方案行表示名义设计。偏差行只控制查看的物理状态，不改变将要应用的参数。
class FitPanel final : public QObject {
    using Fold=MechMainWindow::FoldSection;
    Fold* fold;
    QList<QWidget*> setup,location,output;
    QComboBox *mount=nullptr,*axis=nullptr,*goal=nullptr,*design=nullptr,*sample=nullptr;
    QLineEdit *rangeL=nullptr,*tolL=nullptr,*rangeP=nullptr,*tolP=nullptr,*maxForce=nullptr;
    QLabel* rest=nullptr;
    FitReadings *summary=nullptr,*sampleInfo=nullptr;
    QPushButton *compute=nullptr,*modify=nullptr,*write=nullptr;
    QTimer* clock=nullptr;
    std::unique_ptr<FitJob> job;
    Fit::Report result;
    QCheckBox* viewSpace=nullptr;
    FitReadings* spaceInfo=nullptr;
    Fit::Envelope space;
    std::unique_ptr<FitEnvelopeJob> spaceJob;
    quint64 envelopeSerial=0;
    Fit::Input captured;
    QByteArray digest;
    bool visible=false;
    quint64 generation=0;
    static QString fmt(double x) {return QString::number(x,'g',6);}
    static QString signedMm(double v) {return (v>0.?"+":"")+fmt(v);}
    static QString radius(double k) {return k>0.?fmt(1./k)+" mm":QStringLiteral("直线");}
    QComboBox* combo(const QString& title,const char* name,const QStringList& options,const QString& hint) {
        auto* w=new QComboBox(fold);
        w->setObjectName(name);w->addItems(options);w->setToolTip(hint);
        makeComboCompactShrinkable(w);
        fold->addRow(title,w);
        return w;
    }
    QLineEdit* entry(const QString& title,const char* name,const QString& hint,const QString& placeholder="0 mm") {
        auto* w=cableLimitEdit(fold,name,hint,placeholder);
        fold->addRow(title,w);
        connect(w,&QLineEdit::textChanged,this,[this] {settingsChanged();});
        return w;
    }
    QLabel* text(const char* name,const QString& title={}) {
        auto* w=new QLabel(fold);
        w->setObjectName(name);w->setTextFormat(Qt::PlainText);w->setWordWrap(true);
        w->setTextInteractionFlags(Qt::TextSelectableByMouse);
        w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        if (title.isEmpty()) fold->addRow(w);else fold->addRow(title,w);
        return w;
    }
    static QPushButton* button(QWidget* parent,const QString& title,const char* name,const QString& tip) {
        auto* b=new QPushButton(title,parent);
        b->setObjectName(name);b->setToolTip(tip);
        styleCableRowAction(b);
        return b;
    }
    void settingsChanged() {
        if (!visible) return;
        if (job || result.complete()) clear();
        if (changed) changed({});
    }
    void discardEnvelope() {
        ++envelopeSerial;
        if (spaceJob) {spaceJob->stop.store(true);spaceJob.reset();}
        space={};
        spaceInfo->clear();
        for (const auto* key:{"cellMm","nominalMm3","volumeMm3","faces"}) spaceInfo->setProperty(key,QVariant());
    }
    void finishEnvelope(quint64 serial) {
        if (!spaceJob || serial!=envelopeSerial) return;
        const bool cancelled=spaceJob->stop.load() || spaceJob->result.cancelled;
        auto output=std::move(spaceJob->result);
        spaceJob.reset();
        if (!visible || !viewingEnvelope()) return;
        if (!fresh || !fresh()) {clear();changed("计算条件已变化，请重新计算。");return;}
        if (cancelled || !output.complete() || design->currentIndex()!=output.designIndex) {
            const auto reason=cancelled?QStringLiteral("已停止生成包络。"):output.issue;
            viewSpace->setChecked(false);
            if (notify) notify(reason.isEmpty()?QStringLiteral("当前方案没有可用的包络。"):reason);
            return;
        }
        space=std::move(output);
        const double extra=space.volumeMm3-space.nominalMm3;
        spaceInfo->showValues({"标称体积","包络体积","增加体积","网格边长"},
            {fmt(space.nominalMm3)+" mm³",fmt(space.volumeMm3)+" mm³",fmt(extra)+" mm³",fmt(space.cellMm)+" mm"});
        spaceInfo->setProperty("cellMm",space.cellMm);
        spaceInfo->setProperty("nominalMm3",space.nominalMm3);
        spaceInfo->setProperty("volumeMm3",space.volumeMm3);
        spaceInfo->setProperty("faces",int(space.shape->surfaceTriangles.size()/3));
        spaceInfo->setToolTip(QString("同一网格下的近似占用体积。包含全部 %1 组受载形状，重合部分只计一次。\n%2未计入样本之间的连续变化。")
            .arg(int(selectedDesign()->samples.size())).arg(space.rectangular?"矩形截面按外接圆估算。":""));
        changed({});
    }
    void toggleEnvelope() {
        discardEnvelope();
        if (!viewingEnvelope()) {selectSample();return;}
        const auto* d=selectedDesign();
        if (!d || !fresh || !fresh()) {clear();changed("计算条件已变化，请重新计算。");return;}
        sampleInfo->clear();
        sampleInfo->setProperty("mm",QVariant());sampleInfo->setProperty("forceN",QVariant());
        spaceJob=std::make_unique<FitEnvelopeJob>();
        spaceJob->input=captured;
        spaceJob->design=*d;
        spaceJob->index=design->currentIndex();
        const auto serial=envelopeSerial;
        connect(spaceJob.get(),&QThread::finished,this,[this,serial] {finishEnvelope(serial);},Qt::QueuedConnection);
        spaceJob->start();
        changed({});
    }
    void exportEnvelope() {
        if (!envelopeReady()) return;
        const auto ticket=envelopeSerial;
        QPointer<FitPanel> guard(this);
        const QString stl="包络表面 (*.stl)",nodes="受载节点 (*.csv)";
        QString filter=stl;
        auto path=QFileDialog::getSaveFileName(fold,"导出公差包络",
            QString("方案%1-公差包络").arg(design->currentIndex()+1),stl+";;"+nodes,&filter);
        if (!guard || path.isEmpty() || ticket!=envelopeSerial || !envelopeReady()) return;
        if (QFileInfo(path).suffix().isEmpty()) path+=filter==nodes?".csv":".stl";
        QString err;
        if (!saveEnvelope(path,err)) {if (guard) notify(err);}
        else if (guard) notify(path.endsWith(".csv",Qt::CaseInsensitive)?"已导出各偏差组合的受载节点。":"已导出包络表面，坐标单位为 mm。");
    }
    void selectSample() {
        if (viewingEnvelope()) return;
        const auto* s=selectedSample();
        if (!s) return;
        sampleInfo->setProperty("forceN",s->shape?QVariant(s->forceN):QVariant());
        sampleInfo->setProperty("mm",s->shape?QVariant(s->displacementMm):QVariant());
        if (!s->shape) {
            sampleInfo->showValues({"受载结果"},{"不可用"});sampleInfo->setToolTip({});
        } else {
            const auto gap=std::isfinite(s->loaded.lowerGapMm)?fmt(s->loaded.lowerGapMm)+" mm":QStringLiteral("未检查");
            sampleInfo->showValues({"最大夹具力","最大位移","最小半径","最小净距"},
                {fmt(s->forceN)+" N",fmt(s->displacementMm)+" mm",radius(s->loaded.bend.maxCurvature),gap});
            sampleInfo->setToolTip(QString("当前样本的自重平衡结果。最大受力在节点 %1。").arg(s->criticalNode+1));
        }
        if (changed) changed({});
    }
    void selectDesign() {
        const auto* d=selectedDesign();
        if (!d) return;
        QSignalBlocker b(sample);
        sample->clear();
        const auto axisName=QString("XYZ").mid(captured.axis,1);
        QStringList labels{"名义原长"},values{fmt(d->lengthMm)+" mm"};
        if (captured.control>=0) {
            labels<<"夹点调整";
            values<<axisName+"  "+signedMm(d->shiftMm)+" mm";
        }
        labels<<"样本通过数";values<<QString("%1 / %2").arg(d->passed).arg(int(d->samples.size()));
        if (d->feasible) {
            if (captured.goal==Fit::Goal::Bend) {
                labels<<"最不利半径";values<<radius(d->worstCurvature);
            } else {
                labels<<"夹具力峰值";values<<fmt(d->worstForceN)+" N";
            }
        }
        summary->showValues(labels,values);
        summary->setToolTip(QString("仅检查列出的离散组合。\n原长调整 ±%1 mm，公差 ±%2 mm\n夹点调整 ±%3 mm，公差 ±%4 mm\n%5")
            .arg(fmt(captured.lengthRangeMm),fmt(captured.lengthToleranceMm),fmt(captured.positionRangeMm),
                 fmt(captured.positionToleranceMm),captured.forceLimitN>0.?"夹具力上限 "+fmt(captured.forceLimitN)+" N":QString("不限制夹具力")));
        const auto& limits=captured.limits;
        summary->setToolTip(summary->toolTip()+QString("\n净距下限 %1 mm，半径下限 %2 mm\n%3")
            .arg(fmt(limits.gapMm),fmt(limits.minRadiusMm),
                 limits.maximumLengthMm>0.?"线长上限 "+fmt(limits.maximumLengthMm)+" mm":QString("不限制安装线长")));
        for (const auto& s:d->samples) {
            const auto full=QString("原长偏差 %1 mm，夹点偏差 %2 mm").arg(signedMm(s.lengthErrorMm),signedMm(s.positionErrorMm));
            auto title=QStringLiteral("标称");
            if (sample->count()) {
                if (captured.positionToleranceMm==0.) title="原长 "+signedMm(s.lengthErrorMm)+" mm";
                else if (captured.lengthToleranceMm==0.) title=axisName+" "+signedMm(s.positionErrorMm)+" mm";
                else title=QString("长%1  %2%3").arg(signedMm(s.lengthErrorMm),axisName,signedMm(s.positionErrorMm));
            }
            if (!s.passed) title.prepend("×  ");
            sample->addItem(title);
            sample->setItemData(sample->count()-1,full+"\n"+(s.passed?QString("通过"):s.issue),Qt::ToolTipRole);
        }
        sample->setCurrentIndex(0);
        if (viewingEnvelope()) toggleEnvelope();else selectSample();
    }
    void present() {
        QSignalBlocker b(design);
        design->clear();
        for (const auto& d:result.designs) {
            const int i=design->count();
            auto title=i==0?QStringLiteral("原方案"):QString("方案 %1").arg(i+1);
            if (i==result.recommended) title+="  推荐";
            else if (!d.feasible) title+=QString("  %1/%2 通过").arg(d.passed).arg(int(d.samples.size()));
            else title+="  通过";
            design->addItem(title);
            design->setItemData(i,QString("原长 %1 mm，夹点调整 %2 mm").arg(fmt(d.lengthMm),signedMm(d.shiftMm)),Qt::ToolTipRole);
        }
        design->setCurrentIndex(std::max(0,result.recommended));
        selectDesign();
    }
    void finish(quint64 ticket) {
        if (generation!=ticket || !job) return;
        clock->stop();
        const bool cancelled=job->stop.load() || job->result.cancelled;
        auto output=std::move(job->result);
        job.reset();
        if (!visible) return;
        if (cancelled) {changed("已停止计算。");return;}
        if (!output.complete()) {changed(output.issue.isEmpty()?QString("没有完整样本。"):output.issue);return;}
        if (!fresh || !fresh()) {changed("计算条件已变化，请重新计算。");return;}
        result=std::move(output);
        present();
    }
public:
    std::function<void()> calculate;
    std::function<bool()> fresh;
    std::function<void(const QString&)> changed;
    std::function<void(const QString&)> notify;
    FitPanel(Fold* parent,QObject* owner):QObject(owner),fold(parent) {
        setObjectName("mxCableFit");
        rest=text("mxCableFitRest","当前原长");
        rest->setToolTip("根据当前原长、原长比或预张力换算的无应力线长。");
        rangeL=entry("原长调整 ±","mxCableFitLength","给定可调整量，取正负极限、半程和原长。留空只检查当前原长。");
        tolL=entry("原长公差 ±","mxCableFitLengthTol","对每个设计计算标称原长、下偏差和上偏差。此值不写入工程。");
        mount=combo("夹持位置","mxCableFitMount",{},"只列已夹持的端点和中夹。选一个支承进行平移，其余夹具不动。");
        axis=combo("移动方向","mxCableFitAxis",{"全局 X 轴","全局 Y 轴","全局 Z 轴"},"设计调整与安装误差共用这个全局方向。");
        rangeP=entry("夹点调整 ±","mxCableFitPosition","在全局轴向改变夹具设计位置，重新确定安装路径与夹持方向。");
        tolP=entry("位置公差 ±","mxCableFitPositionTol","在安装完成后平移选中支承，保持夹持方向与材料位置。与原长公差交叉组合。");
        maxForce=entry("夹具力上限","mxCableFitForce","仅检查自重平衡下各夹具的最大合力。留空不限，可输入 30 N 或 0.03 kN。动力学从安装姿态释放时，峰值可能更大。","不限 (N)");
        goal=combo("优化目标","mxCableFitGoal",{"减小夹具力","增大最小半径","缩短原长"},
            "仅比较全部样本通过的设计。按最大夹具力、最小弯曲半径或名义原长排列，并列时优先较小的调整。");
        compute=button(fold,"计算方案","mxCableFitRun","按当前范围逐项求静平衡并检查。计算不改变线缆定义，按 Esc 停止。");
        fold->addRow(compute);
        setup<<rest<<rangeL<<tolL<<mount<<maxForce<<goal<<compute;
        location<<axis<<rangeP<<tolP;
        design=combo("名义设计","mxCableFitDesign",{},"选择要查看的设计。推荐只针对已计算的离散样本。");
        summary=new FitReadings(fold,"mxCableFitSummary");fold->addRow(summary);
        viewSpace=new QCheckBox("显示公差包络",fold);
        viewSpace->setObjectName("mxCableFitEnvelope");
        viewSpace->setToolTip("合并当前设计所有偏差样本的受载空间。含已求解的超限样本，矩形截面按外接圆估算。取消勾选可返回单个样本。");
        fold->addRow(viewSpace);
        spaceInfo=new FitReadings(fold,"mxCableFitVolume");fold->addRow(spaceInfo);
        sample=combo("偏差组合","mxCableFitSample",{},"长为原长偏差，轴字母表示夹点位置偏差，单位 mm。× 标记未通过的样本。");
        sampleInfo=new FitReadings(fold,"mxCableFitInfo");fold->addRow(sampleInfo);
        auto* actions=new QWidget(fold);
        auto* line=new QHBoxLayout(actions);
        line->setContentsMargins(0,0,0,0);line->setSpacing(MxFunctions::UiMetrics::rowGap());
        modify=button(actions,"修改条件","mxCableFitModify","返回参数，保留输入并清除当前比较结果。");
        write=button(actions,"导出对比","mxCableFitExport","保存全部设计和偏差组合，包括未通过样本的原因。");
        line->addWidget(modify,1,Qt::AlignTop);line->addWidget(write,1,Qt::AlignTop);
        actions->setMinimumHeight(std::max(modify->minimumHeight(),write->minimumHeight()));
        actions->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        fold->addRow(actions);
        output<<design<<summary<<viewSpace<<actions;
        connect(viewSpace,&QCheckBox::toggled,this,[this]{toggleEnvelope();});
        for (auto* w:{mount,axis,goal})
            connect(w,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{settingsChanged();});
        connect(compute,&QPushButton::clicked,this,[this] {if (job) stop();else if (calculate) calculate();});
        connect(modify,&QPushButton::clicked,this,[this] {clear();changed({});});
        connect(design,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{selectDesign();});
        connect(sample,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{selectSample();});
        connect(write,&QPushButton::clicked,this,[this] {
            if (viewingEnvelope()) {exportEnvelope();return;}
            QPointer<FitPanel> guard(this);
            const auto ticket=generation;
            const auto path=QFileDialog::getSaveFileName(fold,"导出安装方案","安装方案.csv","CSV (*.csv)");
            if (!guard || path.isEmpty() || ticket!=generation || !complete()) return;
            QString error;
            if (save(path,error)) notify("已导出所有设计与偏差组合。");
            else if (guard) notify(error);
        });
        clock=new QTimer(this);
        connect(clock,&QTimer::timeout,this,[this] {
            if (job && !job->stop.load()) compute->setText(QString("停止计算  %1/%2").arg(job->finishedCount.load()).arg(Fit::sampleCount(captured)));
        });
    }
    void initialize(const QJsonObject& row) {
        clear();visible=false;
        for (auto* w:{rangeL,tolL,rangeP,tolP,maxForce}) w->clear();
        goal->setCurrentIndex(0);axis->setCurrentIndex(0);
        mount->clear();mount->addItem("不调整夹点",-1);
        const auto points=MotionOcc::CableRoute::controls(row);
        for (int i=0;i<int(points.size());++i) {
            const bool start=i==0,end=i==int(points.size())-1;
            const auto type=start || end?row.value(start?"endConditionI":"endConditionJ").toString("Clamped"):
                points[i].record.value("clampMode").toString("Free");
            if (type=="Free") continue;
            const auto label=start?QString("首端 I"):end?QString("末端 J"):QString("路径点 %1").arg(i);
            mount->addItem(label+(type=="Clamped"?" · 固接":" · 铰接"),i);
        }
        MotionOcc::FlexibleCableLengths lengths;
        const auto err=MotionOcc::flexibleCableLengths(row,lengths);
        rest->setText(err.isEmpty()?fmt(lengths.restMm)+" mm":QStringLiteral("无法换算"));
        rest->setProperty("mm",err.isEmpty()?QVariant(lengths.restMm):QVariant());
    }
    void setActive(bool on) {
        visible=on;
        const bool edit=on && !complete();
        const bool shift=edit && mount->currentData().toInt()>=0;
        for (auto* w:setup) {fold->setRowVisible(w,edit);w->setEnabled(!job);}
        for (auto* w:location) {fold->setRowVisible(w,shift);w->setEnabled(!job);}
        for (auto* w:output) fold->setRowVisible(w,on && complete());
        const bool inspect=on && complete();
        const bool occupied=inspect && viewingEnvelope();
        fold->setRowVisible(sample,inspect && !occupied);
        fold->setRowVisible(sampleInfo,inspect && !occupied);
        fold->setRowVisible(spaceInfo,occupied && envelopeReady());
        write->setEnabled(!occupied || envelopeReady());
        write->setText(occupied?"导出包络":"导出对比");
        write->setToolTip(occupied?"保存当前包络的 STL 表面或全部偏差组合的受载节点 CSV，坐标单位 mm。":
            "保存全部设计和偏差组合，包括未通过样本的原因。");
        if (!job) compute->setText("计算方案");
        else compute->setEnabled(!job->stop.load());
    }
    bool viewingEnvelope() const {return complete() && viewSpace->isChecked();}
    bool envelopeReady() const {
        return viewingEnvelope() && space.complete() && space.designIndex==design->currentIndex();
    }
    const Fit::Envelope& occupied() const {return space;}
    bool saveEnvelope(const QString& path,QString& error) {
        if (!visible || !envelopeReady()) {error="请选择已生成的公差包络。";return false;}
        if (!fresh || !fresh()) {
            error="计算条件已变化，请重新计算。";clear();changed(error);return false;
        }
        const auto suffix=QFileInfo(path).suffix().toLower();
        if (suffix!="stl" && suffix!="csv") {error="请选择 STL 或 CSV 文件。";return false;}
        return space.save(path,suffix=="csv",error);
    }
    bool busy() const {return bool(job) || bool(spaceJob);}
    bool complete() const {return result.complete();}
    bool hasChoice() const {return result.recommended>=0;}
    const Fit::Design* selectedDesign() const {
        const int i=design->currentIndex();
        return i>=0 && i<int(result.designs.size())?&result.designs[i]:nullptr;
    }
    const Fit::Sample* selectedSample() const {
        const auto* d=selectedDesign();
        const int i=sample->currentIndex();
        return d && i>=0 && i<int(d->samples.size())?&d->samples[i]:nullptr;
    }
    bool canApply() const {
        const auto* d=selectedDesign();
        return !busy() && d && d->feasible && design->currentIndex()>0 && d->nominal!=captured.row;
    }
    QString parse(Fit::Input& in) const {
        in.control=mount->currentData().toInt();
        in.axis=axis->currentIndex();
        in.goal=goal->currentIndex()==1?Fit::Goal::Bend:goal->currentIndex()==2?Fit::Goal::Shortest:Fit::Goal::Force;
        QString error;
        const auto length=[&](QLineEdit* w,double& v,const QString& name) {
            const auto text=w->text().trimmed();
            if (text.isEmpty()) {v=0.;return true;}
            if (MotionOcc::parsePhysicalValue(text,"mm",v,error) && std::isfinite(v) && v>=0.) return true;
            error=name+"须为非负长度。";return false;
        };
        if (!length(rangeL,in.lengthRangeMm,"原长调整量") || !length(tolL,in.lengthToleranceMm,"原长公差"))
            return error;
        if (in.control>=0 && (!length(rangeP,in.positionRangeMm,"夹点调整量") ||
                               !length(tolP,in.positionToleranceMm,"位置公差"))) return error;
        const auto limit=maxForce->text().trimmed();
        if (!limit.isEmpty() && (!MotionOcc::parsePhysicalValue(limit,"N",in.forceLimitN,error) ||
            !std::isfinite(in.forceLimitN) || in.forceLimitN<=0.)) return "夹具力上限须为正的力，留空不限。";
        if (!rest->property("mm").isValid()) return "请检查无应力原长。";
        if (!(rest->property("mm").toDouble()>in.lengthRangeMm+in.lengthToleranceMm))
            return "调整量与公差之和须小于当前原长。";
        return {};
    }
    void availability(const Fit::Input& in,const QString& issue) {
        if (job || complete()) return;
        compute->setEnabled(issue.isEmpty());
        compute->setText(issue.isEmpty()?QString("计算方案  (%1 个样本)").arg(Fit::sampleCount(in)):QString("计算方案"));
    }
    bool matches(const Fit::Input& in,const QByteArray& signature) const {
        const auto& a=captured;
        return signature==digest && a.row==in.row && a.scenarioId==in.scenarioId && a.gravity==in.gravity &&
            a.control==in.control && a.axis==in.axis && a.goal==in.goal && a.forceLimitN==in.forceLimitN &&
            a.lengthRangeMm==in.lengthRangeMm && a.positionRangeMm==in.positionRangeMm &&
            a.lengthToleranceMm==in.lengthToleranceMm && a.positionToleranceMm==in.positionToleranceMm &&
            a.limits.gapMm==in.limits.gapMm && a.limits.minRadiusMm==in.limits.minRadiusMm &&
            a.limits.maximumLengthMm==in.limits.maximumLengthMm;
    }
    void run(const Fit::Input& in,const QByteArray& signature,
             const std::shared_ptr<const MotionOcc::CableRoute::Space>& world) {
        clear();captured=in;digest=signature;
        job=std::make_unique<FitJob>();
        job->input=captured;job->space=world;
        const auto ticket=generation;
        connect(job.get(),&QThread::finished,this,[this,ticket]{finish(ticket);},Qt::QueuedConnection);
        compute->setText("停止计算");
        clock->start(125);job->start();
    }
    void stop() {
        if (spaceJob) {viewSpace->setChecked(false);if (notify) notify("已停止生成包络。");return;}
        if (!job) return;
        job->stop.store(true);compute->setEnabled(false);
        compute->setText("正在停止…");
    }
    void clear() {
        ++generation;
        discardEnvelope();
        QSignalBlocker spaceBlock(viewSpace);
        viewSpace->setChecked(false);
        clock->stop();
        if (job) {job->stop.store(true);job.reset();}
        result={};captured={};digest.clear();
        QSignalBlocker a(design),b(sample);
        design->clear();sample->clear();
        summary->clear();sampleInfo->clear();
        sampleInfo->setProperty("mm",QVariant());sampleInfo->setProperty("forceN",QVariant());
    }
    bool save(const QString& path,QString& error) {
        if (!visible || !complete() || !fresh || !fresh()) {
            error="计算条件已变化，请重新计算。";
            if (visible && complete()) {clear();changed(error);}
            return false;
        }
        return result.save(path,error);
    }
};
} // namespace MxMotionExt::CableRouting
