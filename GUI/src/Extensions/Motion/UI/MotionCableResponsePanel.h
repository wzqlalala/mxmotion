#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCableResponse.h"
#include "MotionCableControls.h"
#include "NativePhysicalInput.h"
#include "mFoldSection.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QSignalBlocker>
#include <QTimer>
#include <functional>

namespace MxMotionExt {

// 沿用线缆检查面板的结果选择、时程、场景定位和文件保存流程。
class CableResponsePanel final : public QObject {
    using Section=MechMainWindow::FoldSection;
    using Signal=MotionOcc::CableStudy::Snapshot;
    using Study=MotionOcc::CableResponse::Study;
    using Curve=MotionOcc::CableResponse::Curve;
    Section* section;
    std::function<void()> update;
    std::function<void(int)> save;
    QComboBox *axis,*reference,*station,*location,*segment,*side,*fiber,*field;
    QLineEdit *from,*to,*frequency,*range,*blocks;
    QCheckBox *repeat,*confirmed;
    QWidget *calibration,*details;
    QPushButton *load,*reset,*exportCycles,*exportSections;
    QTimer delay;
    Curve curve;
    QString curveName,problem,currentMode;
    int boundId=-1;
    bool binding=false;
    Study data;
    static QString val(double n) {return QString::number(n,'g',6);}
    static QString pct(double n) {return val(n*100.)+" %";}
    static QString mm(double n) {return val(n)+" mm";}

    QComboBox* choice(const QString& id,const QString& title,const QString& hint) {
        auto* w=new QComboBox(section);
        w->setObjectName("mxWire"+id);
        makeComboCompactShrinkable(w,4);
        w->setToolTip(hint);w->setMaxVisibleItems(12);
        section->addRow(title,w);
        return w;
    }
    QWidget* row() {
        auto* w=new QWidget(section);
        auto* layout=new QHBoxLayout(w);
        layout->setContentsMargins(0,0,0,0);layout->setSpacing(4);
        w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        section->addRow(w);
        return w;
    }
    QPushButton* button(QWidget* owner,const QString& key,const QString& title,const QString& tip) {
        auto* b=new QPushButton(title,owner);
        b->setObjectName("mxWire"+key);b->setToolTip(tip);
        styleCableRowAction(b,3);
        static_cast<QHBoxLayout*>(owner->layout())->addWidget(b,1,Qt::AlignTop);
        return b;
    }
    QLineEdit* quantity(const char* key,const QString& title,const QString& tip,const QString& placeholder) {
        auto* w=cableLimitEdit(section,key,tip,placeholder);
        section->addRow(title,w);
        connect(w,&QLineEdit::textChanged,this,[this]{
            if (binding || currentMode.isEmpty()) return;
            delay.start();update();
        });
        connect(w,&QLineEdit::editingFinished,this,[this]{
            if (!binding && delay.isActive()) {delay.stop();update();}
        });
        return w;
    }
    void dropCurve() {
        curve={};problem.clear();curveName.clear();
        const QSignalBlocker g(confirmed);
        confirmed->setChecked(false);
        load->setText("导入寿命曲线");
        load->setToolTip("选择具有来源、适用条件、平均应变范围及应变幅和破坏循环次数的 .mxlife.json 文件。");
        confirmed->setToolTip({});
    }
    void readCurve() {
        const int previous=boundId;
        QPointer<CableResponsePanel> guard(this);
        const auto name=QFileDialog::getOpenFileName(section,"导入应变幅寿命曲线",{},"应变幅寿命曲线 (*.mxlife.json)");
        if (!guard || name.isEmpty() || previous!=boundId || currentMode!="cycles") return;
        attachCurve(name);
    }
    bool value(QLineEdit* w,const QString& unit,double fallback,double& dst,QString& error) const {
        const auto t=w->text().trimmed();
        if (t.isEmpty()) {dst=fallback;return true;}
        if (!MotionOcc::parsePhysicalValue(t,unit,dst,error) || !std::isfinite(dst)) return false;
        return true;
    }
    bool window(double& a,double& b,QString& error) const {
        if (!value(from,"s",data.path.frames.front().seconds,a,error)) {error.prepend("起始时间　");return false;}
        if (!value(to,"s",data.path.frames.back().seconds,b,error)) {error.prepend("结束时间　");return false;}
        return true;
    }
    static void fillIndex(QComboBox* combo,int size,QString label,bool firstAuto) {
        QSignalBlocker guard(combo);
        const auto old=combo->currentData();
        combo->clear();
        if (firstAuto) combo->addItem("最大有效值",-1);
        for (int i=0;i<size;++i)
            combo->addItem(label+" "+QString::number(i+1),i);
        combo->setCurrentIndex(std::max(0,combo->findData(old)));
    }
    void positionChoices(int count,bool rect) {
        const auto total=rect?4:32;
        if (segment->count()!=count) fillIndex(segment,count,"单元",false);
        if (fiber->count()!=total) {
            QSignalBlocker signal(fiber);
            fiber->clear();
            for (int i=0;i<total;++i) {
                const QString title=rect?QString("Y%1   Z%2").arg(i==0||i==3?"+":"−").arg(i<2?"+":"−"):
                                      val(11.25*i)+"°";
                fiber->addItem(title,i);
            }
        }
        fiber->setToolTip(rect?"按截面局部 Y、Z 坐标正负指定四角。":"从截面局部 +Y 向 +Z 转动，间隔 11.25°，共 32 个位置。");
    }
    void adapt(bool vib,bool life) {
        const bool manual=life && location->currentIndex()==1;
        const bool present=!curve.points.empty();
        for (auto* w:QList<QWidget*>{axis,reference,station,frequency}) section->setRowVisible(w,vib);
        for (auto* w:QList<QWidget*>{location,field,range,repeat,calibration,details}) section->setRowVisible(w,life);
        for (auto* w:QList<QWidget*>{segment,side,fiber}) section->setRowVisible(w,manual);
        section->setRowVisible(confirmed,life && present);
        section->setRowVisible(blocks,life && repeat->isChecked() && present && confirmed->isChecked());
        section->setRowVisible(from,vib||life);section->setRowVisible(to,vib||life);
        reset->setEnabled(present || !problem.isEmpty());
        exportCycles->setEnabled(false);exportSections->setEnabled(false);
    }
public:
    explicit CableResponsePanel(Section* owner,std::function<void()> refresh,std::function<void(int)> write)
        : QObject(owner),section(owner),update(std::move(refresh)),save(std::move(write)) {
        axis=choice("Direction","方向","沿全局坐标轴计算位移，以求解首帧为零点。");
        axis->addItems({"X","Y","Z"});axis->setCurrentIndex(2);
        reference=choice("Reference","参考","逐帧扣除首端或末端在所选方向的位移。参考轴不随线缆旋转。");
        reference->addItems({"世界坐标","首端 I","末端 J"});
        station=choice("Station","测点","沿线选择一个求解节点。自动查找时选择去均值有效值最大的节点。");
        location=choice("Selection","材料位置","按整条线的最大应变幅搜索。有适用寿命曲线时按累计损伤搜索。也可指定单元、端和截面位置。");
        location->addItems({"全线搜索","指定位置"});
        segment=choice("Segment","单元","按线缆首端到末端的材料顺序编号。");
        side=choice("Side","单元端","共用节点的两侧内力可能不同。首端为 I，末端为 J。");
        side->addItems({"首端 I","末端 J"});
        fiber=choice("Fiber","截面位置","共旋局部截面的固定材料位置。");
        field=choice("Signal","时程","时程保留固定材料点的拉压符号。云图显示各段两端截面外缘的最大绝对值。");
        field->addItems({"正应变","正应力"});
        from=quantity("mxWireFrom","起始时间","可输入 500 ms 或 0.5 s。采用时段内的实际保存帧，包含边界。","首帧 (s)");
        to=quantity("mxWireTo","结束时间","输入结束时刻，留空取最后的保存帧。","末帧 (s)");
        frequency=quantity("mxWireFrequency","指定频率","按指定频率拟合常数、正弦和余弦，显示单边幅值。留空只计算时域统计。","可选 (Hz)");
        range=quantity("mxWireFloor","范围下限","按正应变范围（两倍应变幅）统计次数。输入应变比值，例如 0.00002 表示 20 微应变。原始谱与损伤仍使用全部循环。","全部循环 (1)");
        repeat=new QCheckBox("按重复载荷块计数",section);
        repeat->setObjectName("mxWireRepeat");
        repeat->setToolTip("请选择完整、可重复的往复时段。首尾应变差不得超过 0.000001，存在首尾漂移时还需有回程。开放时程保留残余半循环。");
        section->addRow(repeat);
        calibration=row();
        load=button(calibration,"Curve","导入寿命曲线",{});
        reset=button(calibration,"Detach","移除曲线","移除曲线，保留原始应变与循环统计。");
        confirmed=new QCheckBox("曲线适用于本线缆及工况",section);
        confirmed->setObjectName("mxWireConfirmed");section->addRow(confirmed);
        blocks=quantity("mxWireBlocks","重复块数","重复载荷块的次数。每块可有多个循环，不能等同于机构动作次数。","1");
        details=row();
        exportCycles=button(details,"Spectrum","导出循环谱","导出本材料点的全部循环、应变幅、均值和次数。曲线适用时包含损伤。");
        exportSections=button(details,"Sections","导出截面","导出所选时段各单元两端的轴向应变、双向曲率及截面参数。");
        connect(exportCycles,&QPushButton::clicked,this,[this]{save(1);});
        connect(exportSections,&QPushButton::clicked,this,[this]{save(2);});
        connect(load,&QPushButton::clicked,this,[this]{readCurve();});
        connect(reset,&QPushButton::clicked,this,[this]{dropCurve();update();});
        for (auto* c:{axis,reference,station,location,segment,side,fiber,field})
            connect(c,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{if (!binding) update();});
        for (auto* c:{repeat,confirmed}) connect(c,&QCheckBox::toggled,this,[this]{if (!binding) update();});
        delay.setSingleShot(true);delay.setInterval(180);
        connect(&delay,&QTimer::timeout,this,[this]{if (!currentMode.isEmpty()) update();});
        dropCurve();adapt(false,false);
    }
    bool usesStress() const {return field->currentIndex()==1;}
    void clear() {
        binding=true;delay.stop();boundId=-1;currentMode.clear();data.clear();dropCurve();
        for (auto* w:{from,to,frequency,blocks,range}) w->clear();
        for (auto* c:{location,side,field,reference}) c->setCurrentIndex(0);
        for (auto* c:{station,segment,fiber}) c->clear();
        repeat->setChecked(false);axis->setCurrentIndex(2);
        binding=false;
    }
    void select(const QString& mode,int id) {
        binding=true;
        if (boundId!=id) {
            dropCurve();boundId=id;
            for (auto* w:{station,segment,fiber}) w->clear();
            location->setCurrentIndex(0);side->setCurrentIndex(0);
        }
        currentMode=mode;
        data.clear();
        if (mode.isEmpty()) delay.stop();
        adapt(mode=="vibration",mode=="cycles");binding=false;
    }
    void attachCurve(const QString& name) {
        dropCurve();
        problem=MotionOcc::CableResponse::loadCurve(name,curve);
        if (problem.isEmpty()) {
            curveName=QFileInfo(name).fileName();
            const auto hint=curveName+"\n"+QString::fromStdString(curve.source)+"\n"+QString::fromStdString(curve.conditions)+
                "\n平均应变  "+pct(curve.minMeanStrain)+" 至 "+pct(curve.maxMeanStrain)+
                "\n应变幅  "+pct(curve.points.front().amplitudeStrain)+" 至 "+pct(curve.points.back().amplitudeStrain);
            load->setText("更换曲线");load->setToolTip(hint);confirmed->setToolTip(hint);
        }
        update();
    }
    bool bind(const MotionOcc::RigidResult& r,const MotionOcc::NativeMotionDocument& doc,int id,
              Signal& signal,QString& error) {
        if (delay.isActive() || !data.bind(r,doc,id,error)) return false;
        double a,b;
        if (!window(a,b,error)) return false;
        if (currentMode=="vibration") {
            namespace V=MotionOcc::CableResponse::Vibration;
            const auto count=int(data.path.frames.front().points.size());
            if (station->count()!=count+1) fillIndex(station,count,"节点",true);
            double hz=0.;
            if (!value(frequency,"Hz",0.,hz,error)) {error.prepend("指定频率　");return false;}
            if (hz<=0. && !frequency->text().trimmed().isEmpty()) {
                error="频率须为正数，或留空查看时域统计。";return false;
            }
            V::Options opt{axis->currentIndex(),static_cast<V::Reference>(reference->currentIndex()),a,b,hz};
            return data.vibration(r,opt,station->currentData().toInt(),signal,error);
        }
        if (currentMode!="cycles") return false;
        MotionOcc::CableResponse::CycleOptions opt;
        opt.repeatBlock=repeat->isChecked();
        if (!value(range,{},0.,opt.rangeFloorStrain,error) || opt.rangeFloorStrain<0.) {
            error="范围下限请填写非负应变比值。";return false;
        }
        if (location->currentIndex()==1) {
            const auto why=data.material.bind(r,id);
            if (!why.isEmpty()) {error=why;return false;}
            positionChoices(data.material.count,data.material.section.kind==motion::fea::CableSectionKind::Rectangular);
            opt.segment=segment->currentData().toInt();opt.end=side->currentIndex();opt.fiber=fiber->currentData().toInt();
        }
        if (!curve.points.empty() && confirmed->isChecked()) {
            opt.curve=curve;
            if (opt.repeatBlock && !blocks->text().trimmed().isEmpty()) {
                bool ok=false;const auto n=blocks->text().trimmed().toUInt(&ok);
                if (!ok || !n) {error="重复块数须为正整数。";return false;}
                opt.repetitions=n;
            }
        }
        if (!data.fatigue(r,a,b,opt,field->currentIndex()==1,signal,error)) return false;
        exportCycles->setEnabled(true);exportSections->setEnabled(true);
        error=problem.isEmpty()?data.note:problem;
        return true;
    }
    bool exportData(const QString& path,int kind,QString& error) const {
        if (kind==1) return data.saveCycles(path,error);
        if (kind==2) return data.saveSections(path,error);
        return data.cyclic?data.saveHistory(path,error):data.saveVibration(path,error);
    }
    const Study& study() const {return data;}
    void describe(QLabel* label,const Signal& signal) const {
        if (!data.valid) return;
        const auto window=QString("%1 至 %2 s，%3 帧").arg(val(data.path.frames[data.first].seconds),
                          val(data.path.frames[data.last].seconds)).arg(data.last-data.first+1);
        QString text,hint;
        if (!data.cyclic) {
            const auto& s=data.vib.nodes[std::size_t(data.selectedNode)];
            text=QString("节点 %1  ·  %2 向  ·  %3").arg(data.selectedNode+1).arg(data.direction(),reference->currentText());
            text+="\n峰峰值  "+mm(s.peakToPeakMm())+"\n去均值有效值  "+mm(s.rmsMm);
            if (data.vib.harmonic()) text+="\n同频幅值  "+mm(s.amplitudeMm);
            text+="\n均值  "+mm(s.meanMm);
            hint=signal.title+"\n"+window+"\n有效值按去均值后的位移计算，峰峰值取保存帧极差。云图为整体位移大小，时程按指定方向和参考计算。定位偏离均值最大的时刻。";
        } else {
            const auto& r=data.cycles;const auto& f=r.critical;
            const auto corner=data.fiberPosition();
            text=QString("单元 %1  ·  %2 端  ·  %3").arg(f.segment+1).arg(f.end?"J":"I").arg(corner);
            text+="\n应变幅  "+pct(f.peakAmplitudeStrain);
            if (field->currentIndex()==1) text+="\n正应力  "+val(f.minStressMPa)+" 至 "+val(f.maxStressMPa)+" MPa";
            else text+="\n正应变  "+val(100.*f.minStrain)+" 至 "+pct(f.maxStrain);
            text+=QString("\n%1  %2 次").arg(r.closed?"块内雨流循环":"开放时程雨流循环",val(f.cycleCount));
            if (data.settings.rangeFloorStrain>0.) text+="\n范围达标循环  "+val(f.cycleCountAtOrAboveFloor)+" 次";
            if (r.hasDamage) text+=(r.closed?QString("\n每块损伤  "):QString("\n时段损伤  "))+val(r.damagePerBlock);
            if (r.hasLife) text+=QString("\n%1 块累计损伤  %2\n估算寿命  %3 块")
                .arg(data.settings.repetitions).arg(val(r.damageAtRepetitions),val(r.blocksToFailure));
            if (!r.hasDamage) {
                if (curve.points.empty()) text+="\n未导入寿命曲线";
                else text+=confirmed->isChecked()?"\n仅统计循环":"\n待确认曲线适用性";
            }
            hint=QString("固定材料点 Y %1 mm，Z %2 mm\n%3\n首尾最大应变差 %4\n").arg(val(f.yMm),val(f.zMm),window,pct(r.closureErrorStrain));
            hint+="云图取各段外缘最大绝对值。时程保留固定点的拉压符号，不含扭转损伤。应变幅为最大循环半范围，次数可含半循环。一次收展可含多个雨流循环，微小循环对采样敏感。定位正应变绝对值最大的帧。";
            if (!curveName.isEmpty()) hint+="\n"+load->toolTip();
            if (r.hasDamage) hint+="\n按标定曲线和线性累积规则估算。未对接触磨损、温度变化或塑性另作修正。";
        }
        if (!signal.trace.run.complete) text+="\n仅统计已保存时段";
        label->setText(text);label->setToolTip(hint);
    }
};
} // namespace MxMotionExt
