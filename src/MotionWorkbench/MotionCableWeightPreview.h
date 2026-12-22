#pragma once
#pragma execution_character_set("utf-8")

#include "MotionCableControls.h"
#include "NativeCableEquilibrium.h"
#include <QComboBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QPointer>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QThread>
#include <QTimer>
#include <functional>

namespace MxMotionExt::CableRouting {

class WeightJob final : public QThread {
  public:
    QJsonObject row;
    MotionOcc::CableRoute::Vec gravity{};
    int scenarioId=-1;
    std::shared_ptr<const MotionOcc::CableRoute::Space> space;
    std::atomic_bool stop{false};
    MotionOcc::CableWeightPreview result;
    qint64 elapsedMs=0;
    void run() override {
        QElapsedTimer timer;
        timer.start();
        try {result=MotionOcc::previewCableWeight(row,gravity,scenarioId,space.get(),&stop);}
        catch (...) {result={};result.issue="静平衡计算中断，请检查路径和材料。";}
        elapsedMs=timer.elapsed();
    }
    ~WeightJob() override {stop.store(true);wait();}
};

// 一次只运行一份任务。按住拖动时合并尚未处理的输入，不提交中间结果。
class WeightReadout final : public QWidget {
    using Preview=MotionOcc::CableWeightPreview;
    using Space=MotionOcc::CableRoute::Space;
    using Vec=MotionOcc::CableRoute::Vec;
    QPointer<QObject> editor;
    QComboBox* source;
    QLabel *accel,*shift,*reaction;
    QPushButton* write;
    QTimer settle;
    QJsonObject draft;
    QByteArray signature;
    std::shared_ptr<const Space> world;
    std::unique_ptr<WeightJob> job;
    Vec gravity{};
    int scenario=-1;
    bool queued=false,dragging=false;
    quint64 revision=0;
    Preview result;
    static QString value(double x) {return QString::number(std::abs(x)<1.e-10?0.:x,'g',6);}
    static QString acceleration(const Vec& g) {
        return QString("重力 (%1, %2, %3) m/s²").arg(value(g[0]*.001),value(g[1]*.001),value(g[2]*.001));
    }
    static bool parse(const QJsonValue& accel,Vec& out) {
        const auto o=accel.toObject();
        if (o.isEmpty()) return false;
        int i=0;
        for (const auto key:{"x","y","z"}) {
            const auto v=o.value(key);
            if (!v.isDouble() || !std::isfinite(v.toDouble())) return false;
            out[i++]=v.toDouble();
        }
        return true;
    }
    bool readGravity(Vec& g,int& id) const {
        if (source->currentIndex()==1) {g={0.,0.,-9806.65};id=-1;return true;}
        id=source->currentData().toInt();
        if (!scenarios) return false;
        for (const auto& v:scenarios()) {
            const auto s=v.toObject();
            if (s.value("id").toInt(-1)==id && id>=0 && s.value("enabled").toBool(true))
                return parse(s.value("gravity"),g);
        }
        return false;
    }
    void launch() {
        if (!editor || !queued || job || !active()) return;
        queued=false;
        job=std::make_unique<WeightJob>();
        job->row=draft;job->space=world;job->gravity=gravity;job->scenarioId=scenario;
        const QPointer<WeightJob> token(job.get());
        connect(job.get(),&QThread::finished,this,[this,token]{
            if (!token || job.get()!=token.data()) return;
            job->wait();
            const bool keep=!job->stop.load() && editor && active();
            if (keep) {
                result=std::move(job->result);
                setProperty("elapsedMs",job->elapsedMs);
            }
            job.reset();
            if (keep && changed) changed();
            if (queued && !settle.isActive()) launch();
        },Qt::QueuedConnection);
        job->start();
    }
    void showValues() {
        const auto ok=ready();
        write->setEnabled(ok && !dragging);
        shift->setText("最大位移  "+(ok?value(result.displacementMm)+" mm":QString("—")));
        reaction->setText("最大夹具力  "+(ok?value(result.supportN)+" N":QString("—")));
        shift->setProperty("mm",ok?QVariant(result.displacementMm):QVariant());
        reaction->setProperty("N",ok?QVariant(result.supportN):QVariant());
        reaction->setToolTip(ok?QString("各夹具中最大的合力。线缆总重 %1 N，合力偏差 %2 N。")
            .arg(value(result.weightN),value(result.imbalanceN)):QStringLiteral("静平衡时各夹具中最大的合力。"));
    }
  public:
    std::function<QJsonArray()> scenarios;
    std::function<void()> changed;
    std::function<bool()> current;
    std::function<void(const QString&)> report;
    WeightReadout(QWidget* fold,QComboBox* mode,QObject* owner):QWidget(fold),editor(owner),source(mode) {
        setObjectName("mxCableRouteWeight");
        auto* box=new QGridLayout(this);
        box->setContentsMargins(0,0,0,0);
        box->setHorizontalSpacing(MxFunctions::UiMetrics::rowGap());
        box->setVerticalSpacing(MxFunctions::UiMetrics::rowGap()/2);
        const auto label=[&](const char* name) {
            auto* l=new QLabel(this);l->setObjectName(name);
            l->setTextFormat(Qt::PlainText);l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            l->setTextInteractionFlags(Qt::TextSelectableByMouse);return l;
        };
        accel=label("mxCableRouteGravity");
        shift=label("mxCableRouteDisplacement");
        shift->setToolTip("平衡节点相对安装位置的最大位移模。视口按实际比例显示。");
        reaction=label("mxCableRouteReaction");
        write=new QPushButton("导出节点",this);
        write->setObjectName("mxCableRouteExport");
        styleCableRowAction(write,2);
        const auto buttonWidth=write->fontMetrics().horizontalAdvance(write->text())+16;
        write->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        write->setFixedWidth(buttonWidth);
        box->setColumnMinimumWidth(1,buttonWidth);
        write->setToolTip("导出安装与平衡坐标、位移、线缆对夹具的全局力和力矩、重力及平衡误差。");
        box->addWidget(accel,0,0,1,2);
        box->addWidget(shift,1,0);box->addWidget(reaction,2,0);
        box->addWidget(write,1,1,2,1);
        box->setColumnStretch(0,1);
        for (int i=0;i<3;++i) box->setRowMinimumHeight(i,fontMetrics().lineSpacing());
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setMinimumHeight(box->minimumSize().height());
        settle.setSingleShot(true);
        connect(&settle,&QTimer::timeout,this,[this]{launch();});
        connect(write,&QPushButton::clicked,this,[this]{
            if (!ready()) return;
            const auto id=revision;
            const QPointer<WeightReadout> guard(this);
            const auto file=QFileDialog::getSaveFileName(this,"导出静平衡节点","线缆静平衡.csv","CSV (*.csv)");
            if (!guard || !editor || file.isEmpty()) return;
            if (id!=revision) {report("预览已变化，请确认结果后重新导出。");return;}
            QString issue;
            if (!save(file,issue)) report(issue);
            else report("已导出静平衡节点。");
        });
        showValues();
    }
    void initialize() {
        QSignalBlocker guard(source);
        source->clear();
        source->addItem("安装路径");
        source->addItem("标准自重 (−Z)",-1);
        source->setItemData(1,"全局 −Z，9.80665 m/s²。仅用于本次预览。",Qt::ToolTipRole);
        const auto cases=scenarios?scenarios():QJsonArray{};
        for (const auto& v:cases) {
            const auto s=v.toObject();
            const int id=s.value("id").toInt(-1);
            if (id<0 || !s.value("enabled").toBool(true)) continue;
            auto name=s.value("name").toString().trimmed();
            if (name.isEmpty()) name="方案 "+QString::number(id);
            source->addItem(cases.size()==1?QString("工程重力"):QString("重力 · ")+name,id);
            Vec g{};
            const auto tip=parse(s.value("gravity"),g)?acceleration(g):QString("重力分量无效");
            source->setItemData(source->count()-1,name+"\n"+tip,Qt::ToolTipRole);
        }
        source->setCurrentIndex(0);
    }
    bool active() const {return source->currentIndex()>0;}
    bool caseGravity(Vec& g,int& id) const {return active() && readGravity(g,id);}
    bool ready() const {return active() && result.ready();}
    bool pending() const {return queued || (job && !job->stop.load());}
    const Preview& state() const {return result;}
    QString feedback() const {
        if (!result.issue.isEmpty()) return result.issue;
        return ready()?QString():QString("正在计算静平衡…");
    }
    void invalidate() {
        ++revision;settle.stop();queued=false;
        if (job) job->stop.store(true);
        draft={};signature.clear();world.reset();result={};
        setProperty("elapsedMs",QVariant());
        showValues();
    }
    void request(const QJsonObject& input,const QByteArray& digest,const std::shared_ptr<const Space>& space,
                 const QString& reason,bool held) {
        dragging=held;
        Vec g{};
        int id=-1;
        const bool valid=readGravity(g,id);
        const QString full=valid?acceleration(g):QString("重力未定义");
        accel->setText(accel->fontMetrics().elidedText(full,Qt::ElideRight,std::max(180,width())));
        accel->setToolTip(full+"\n安装体固定，未计算接触反力。");
        if (!reason.isEmpty() || !valid) {
            invalidate();
            result.issue=!reason.isEmpty()?reason:QString("请检查求解方案中的重力分量。");
            return;
        }
        if (input==draft && signature==digest && g==gravity && id==scenario) {showValues();return;}
        invalidate();
        draft=input;signature=digest;world=space;gravity=g;scenario=id;queued=true;
        if (held) launch();
        else settle.start(35);
    }
    bool save(const QString& path,QString& error) const {
        Vec g{};
        int id=-1;
        if (!editor || dragging || !ready() || !current || !current() || !readGravity(g,id) || g!=gravity ||
            id!=scenario || result.nodesCsv.isEmpty()) {
            error="预览已失效，请重新计算静平衡。";return false;
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(result.nodesCsv)!=result.nodesCsv.size() || !file.commit()) {
            error="无法写入文件，请检查保存位置及文件是否被占用。";return false;
        }
        error.clear();
        return true;
    }
};

} // namespace MxMotionExt::CableRouting
