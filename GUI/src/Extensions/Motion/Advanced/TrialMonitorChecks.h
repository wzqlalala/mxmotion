#pragma once

#include "MotionTrial.h"
#include "TrialDesktopActions.h"
#include "MotionPanelHub.h"
#include "mMotionAnimationPanel.h"
#include "MotionPostSignalAnalyzer.h"
#include "mMotionCurvePanel.h"
#include "mCurveWindow.h"
#include "mPlotView.h"
#include "mPlotLegendItem.h"
#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_text.h>
#include "mMotionScenario.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QKeyEvent>
#include <QPushButton>
#include <QSlider>
#include <QTableView>
#include <QScrollArea>
#include <QScrollBar>
#include <functional>

namespace MxMotionExt {
bool exportTrialSelection(const QString&,QString&);
bool exportTrialAnchors(const QString&,QString&);
bool exportTrialSelectedFrame(const QString&,QString&);

namespace Trial {
inline void checkActionPlot(MechMotionData::mMotionScenario* scene,int sid,QWidget* main,const QDir& out,
    const std::function<void(int)>& wait,const std::function<void(bool,QString,QString)>& test) {
    auto* hub=MotionPanelHub::instance();
    if(!scene || !scene->hasResult()) {test(false,"02 动作曲线场景",{});return;}
    scene->clearCurveRequests();
    MechMotionData::mMotionCurveRequest req;
    req.m_sourceType=MechMotionData::CurveSourceType::NativeChannel;
    req.m_sourceId=1;req.m_sourceName="退锁";
    req.m_variable=MechMotionData::CurveVariable::NativeChannel;
    req.m_nativeSource="actions";req.m_nativeVariable="ActionState";req.m_nativeComponent=0;
    req.m_requestName="退锁 · 动作状态";req.m_visible=true;
    scene->addCurveRequest(req);
    hub->openCurvePanel(sid);wait(180);
    auto* panel=hub->activeCurvePanel();
    auto* view=MechMainWindow::mCurveWindow::getInstance()->getPlotView();
    auto* plot=view?view->getQwtPlot():nullptr;
    if(!panel || !plot){test(false,"02 动作曲线面板",{});hub->uneditAll(true);return;}
    auto* fft=panel->findChild<QPushButton*>("motionCurveFftBtn");
    auto* stats=panel->findChild<QTableWidget*>("motionCurveStatsTable");
    bool stepped=false,edge=false;
    QString note;
    for(auto* item:plot->itemList(QwtPlotItem::Rtti_PlotCurve)){
        auto* line=static_cast<QwtPlotCurve*>(item);
        stepped=line->style()==QwtPlotCurve::Steps &&
            line->testCurveAttribute(QwtPlotCurve::Inverted)==(line->orientation()==Qt::Vertical);
        note+=QString("%1，%2 点，阶梯 %3。").arg(item->title().text()).arg(line->dataSize()).arg(stepped);
        for(int i=1;i<int(line->dataSize());++i)if(line->sample(i-1).y()==1. && line->sample(i).y()==2.)
            edge=std::abs(line->sample(i).x()-.5)<1.e-9 && line->sample(i-1).x()<.5;
    }
    test(stepped && edge && plot->property("mxActionOrdinate").toBool(),"02 退锁完成阶梯落在 0.5 s",note);
    QString why;
    FftVibroAcousticResult spectrum;
    test(stats && stats->rowCount()==2 && stats->item(0,1) && stats->item(1,1) &&
        stats->item(0,1)->text().contains("执行") && stats->item(1,1)->text().contains("完成") &&
        fft && !fft->isEnabled() && !panel->plotActiveCurveFftSpectrum(0,&spectrum,&why) &&
        why.contains("离散编号"),"02 动作不统计编号均值或主频",why);
    auto file=out.filePath("action.csv");
    QFile data(file);
    const bool ok=panel->exportVisibleSeriesToCsv(file) && data.open(QIODevice::ReadOnly);
    auto content=ok?data.readAll():QByteArray();
    test(ok && content.contains("退锁") && content.contains("动作状态") &&
        content.count('\n')==int(scene->getResult()->getFrameCount())+1,
        "02 动作曲线按原始帧导出，无额外插值行",QString::fromUtf8(content.left(103)).simplified());
    trialWindowImage(main).save(out.filePath("action-curve.png"));
    plot->grab().save(out.filePath("action-step.png"));
    panel->grab().save(out.filePath("action-settings.png"));
    panel->exportVisibleSeriesToImage(out.filePath("action-export.png"),QSize(900,440),&why);
    hub->uneditAll(true);
    scene->clearCurveRequests();
    req.m_nativeSource="drives";req.m_nativeVariable="ImposedValue";req.m_sourceName="主铰";req.m_requestName="主铰指令";
    scene->addCurveRequest(req);
    hub->openCurvePanel(sid);wait(100);
    panel=hub->activeCurvePanel();
    bool normal=!plot->property("mxActionOrdinate").toBool() && !plot->itemList(QwtPlotItem::Rtti_PlotCurve).isEmpty();
    for(auto* item:plot->itemList(QwtPlotItem::Rtti_PlotCurve))
        if(static_cast<QwtPlotCurve*>(item)->style()==QwtPlotCurve::Steps)normal=false;
    test(normal,"02 重开主铰指令恢复连续坐标与折线",{});
    plot->grab().save(out.filePath("after-step.png"));
    hub->uneditAll(true);
}

inline void checkSignalExport(MechMotionData::mMotionScenario* scenario,int sid,QWidget* main,const QDir& out,
    const std::function<void(int)>& wait,const std::function<void(bool,QString,QString)>& test) {
    const auto bytes=[](const QString& path){
        QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    const auto write=[&](const QString& name,const QString& contents){
        auto path=out.filePath(name);QFile file(path);
        if(file.open(QIODevice::WriteOnly))file.write("\xEF\xBB\xBF"+contents.toUtf8());
        return path;
    };
    QString why;
    using Analyzer=MotionPostSignalAnalyzer;
    const auto single=write("sample.csv","帧,时间 [s],\"位移, \"\"端点\"\" [cm] (bodies/1/Position/0)\"\n31,0,10\n32,.05,9.5\n33,.1,9\n");
    const auto multi=write("multi.csv","帧,时间 [s],\"力 [N] (joints/7/ReactionForce/2)\",\"位移 [mm] (bodies/1/Position/0)\"\n31,0,23,100\n32,.05,24,95\n33,.1,25,90\n");
    const auto compare=[&](const QString& src,int col){return Analyzer::compareWithExternalCsv({0.,.05,.1},{100.,95.,90.},src,col,&why,"mm");};
    auto cmp=compare(single,1);
    test(cmp.valid && cmp.expT.size()==3 && cmp.expT.front()==0 && cmp.expY.last()==90 && cmp.rmse<1.e-9,
        "监测表回读按时间列对齐，处理带逗号的标题并将 cm 换算为 mm",why);
    cmp=compare(multi,1);
    test(!cmp.valid && !why.isEmpty(),"多通道文件禁止默认猜列",why);
    cmp=compare(multi,2);
    test(!cmp.valid && why.contains("N") && why.contains("mm"),"力与长度不能对比",why);
    cmp=compare(multi,3);
    test(cmp.valid && cmp.rmse<1.e-9,"多通道显式指定数值列",why);
    auto ordinary=write("time-ms.csv","时间 (ms),测量 [cm]\n0,10\n50,9.5\n100,9\n");
    cmp=compare(ordinary,1);
    test(cmp.valid && cmp.rmse<1e-10 && std::abs(cmp.expT.back()-.1)<1e-12 &&
        cmp.seriesName.contains("[mm]"),"试验表的时间和数值分别做单位换算",why+cmp.seriesName);
    cmp=compare(write("wrong-table.csv","频率 (Hz),位移 (mm)\n0,10\n.1,20\n"),1);
    test(!cmp.valid && why.contains("Hz"),"不能把频谱列当作秒数",why);
    cmp=compare(write("wrong-dimension.csv","t [s],拉力 (N)\n0,10\n.1,20\n"),1);
    test(!cmp.valid && why.contains("mm") && why.contains("N"),"普通试验表中的力不能当作长度",why);
    QVector<double> times,wave;
    for(int i=0;i<256;++i){times.append(i/256.);wave.append(std::sin(2.*3.141592653589793*16.*i/256.));}
    for(const auto& unit:QStringList{"mm/s²","m/s","rad/s","°/s²","mm","N","N·mm",""}){
        auto info=Analyzer::computeFftAndVibroAcoustics(times,wave,"加速度",.04,.65,&why,unit);
        auto linear=unit=="mm/s²" || unit=="m/s";
        AnalysisReportPayload payload;
        payload.fftResult=info;
        auto html=Analyzer::buildAnalysisReportHtml(payload);
        test(info.valid && !info.dominantPeaks.isEmpty() && std::abs(info.dominantPeaks.front().freqHz-16.)<.1 &&
            std::isfinite(info.soundPressureDba)==linear && std::isfinite(info.vibLevelDb)==(linear || unit=="N") &&
            html.contains("dB(A)")==linear && !html.contains(">nan<"),"频谱量纲与报告 "+unit,info.summaryLine());
    }
    const auto shift=Analyzer::computeCurveStatistics({0.,.01,.02},{1.e9,1.e9+1.,1.e9+2.},"坐标");
    test(std::abs(shift.stdDev-std::sqrt(2./3.))<1e-10 && shift.peakToPeak==2.,
        "大坐标上小行程的标准差",QString::number(shift.stdDev,'g',12));
    QVector<double> pulseTimes,pulse;
    QString flat="t,测量\n";
    for(int i=0;i<=32;++i){
        pulseTimes.append(i/32.);pulse.append(i==1?100.:0.);
        if(i%2==0)flat+=QString::number(i/32.,'g',16)+",0\n";
    }
    const auto constant=write("sparse.csv",flat);
    auto check=Analyzer::compareWithExternalCsv(pulseTimes,pulse,constant,1,&why);
    test(check.valid && check.simPeakAbs==100. && check.maxAbsError==100. &&
        std::abs(check.maxAbsErrorTime-.03125)<1.e-10 && check.peakRelErrorPct==100.,
        "稀疏试验样本保留两采样间的仿真峰值",QString("峰 %1，偏差 %2，时刻 %3").arg(check.simPeakAbs).arg(check.maxAbsError).arg(check.maxAbsErrorTime));
    check=Analyzer::compareWithExternalCsv(pulseTimes,pulseTimes,constant,1,&why);
    test(check.valid && !std::isfinite(check.correlationR) && check.summaryLine().contains("未定义"),
        "恒定序列的相关系数不定义",check.summaryLine());
    QVector<double> denseTimes,tone;
    for(int i=0;i<32767;++i){denseTimes.append(i/32766.);tone.append(std::sin(2.*3.141592653589793*12000.*i/32766.));}
    auto high=Analyzer::computeFftAndVibroAcoustics(denseTimes,tone,"长时程",.04,.65,&why,"mm");
    test(high.valid && high.resampledCount==tone.size() && !high.dominantPeaks.isEmpty() &&
        std::abs(high.dominantPeaks.first().freqHz-12000.)<1., "长时程保留采样率与 12 kHz 峰值",high.summaryLine());
    const auto badTimes=write("repeated-v.csv","t,v\n0,0\n0.1,10\n0.1,20\n0.2,30\n");
    const auto duplicate=compare(badTimes,1);
    test(!duplicate.valid && !why.isEmpty(),"同一时刻多个试验值提示冲突",why);
    if(!scenario || !scenario->hasResult()){test(false,"曲线场景",{});return;}
    scenario->clearCurveRequests();
    MechMotionData::mMotionCurveRequest q;
    q.m_sourceType=MechMotionData::CurveSourceType::Body;
    q.m_sourceId=1;
    q.m_variable=MechMotionData::CurveVariable::Position;
    q.m_component=MechMotionData::CurveComponent::X;
    q.m_requestName="测量端位置 X";
    q.m_visible=true;
    scenario->addCurveRequest(q);
    auto* hub=MotionPanelHub::instance();
    hub->openCurvePanel(sid);wait(140);
    auto* curve=hub->activeCurvePanel();
    if(!curve){test(false,"结果曲线面板",{});return;}
    const auto normal=out.filePath("position.csv");
    bool ok=curve->exportVisibleSeriesToCsv(normal);
    auto raw=bytes(normal);
    test(ok && raw.contains("时间(s)") && raw.count('\n')==52,"时程曲线全精度导出",QString::fromUtf8(raw.left(85)));
    FftVibroAcousticResult fft;
    const auto spectrum=out.filePath("frequency.csv");
    const auto png=out.filePath("frequency.png");
    ok=curve->plotActiveCurveFftSpectrum(0,&fft,&why);wait(90);
    ok=ok && curve->exportVisibleSeriesToCsv(spectrum) && curve->exportVisibleSeriesToImage(png,QSize(1050,650),&why);
    auto data=bytes(spectrum);
    test(ok && data.contains("频率 (Hz)") && data.contains("FFT") && data.count('\n')==fft.freqHz.size()+1 &&
        !std::isfinite(fft.soundPressureDba) && !QImage(png).isNull(),"频谱显示、数据及图片同步",why+QString::fromUtf8(data.left(87)));
    const auto paired=out.filePath("comparison.csv");
    ok=curve->importTestCsvAndOverlay(single,0,1,&cmp,&why);wait(90);
    ok=ok && curve->exportVisibleSeriesToCsv(paired) && curve->exportVisibleSeriesToImage(out.filePath("comparison.png"),QSize(1050,650),&why);
    data=bytes(paired);
    test(ok && cmp.valid && cmp.rmse<1.e-6 && data.contains("试验时间(s)") && data.contains("[试验]") &&
        data.count('\n')==52 && data.trimmed().endsWith(",,"),"同图对比导出独立试验时刻，短列留空",why+QString::fromUtf8(data.left(126)));
    auto* back=curve->findChild<QPushButton*>("motionCurveRestoreTimeBtn");
    if(back)back->click();
    wait(80);
    test(back && curve->exportVisibleSeriesToCsv(out.filePath("restored.csv")) && bytes(out.filePath("restored.csv"))==raw,
         "返回时域后恢复原始曲线及导出",{});
    trialWindowImage(main).save(out.filePath("curve-return.png"));
    auto* stats=curve->findChild<QTableWidget*>("motionCurveStatsTable");
    auto* target=curve->findChild<QComboBox*>("motionSignalTargetCombo");
    auto* left=curve->findChild<QLineEdit*>("motionCurveTimeStart");
    auto* right=curve->findChild<QLineEdit*>("motionCurveTimeEnd");
    auto* issue=curve->findChild<QLabel*>("motionCurveRangeIssue");
    auto* save=curve->findChild<QPushButton*>("motionExportCurveCsvBtn");
    auto* spectrumBtn=curve->findChild<QPushButton*>("motionCurveFftBtn");
    auto* compareBtn=curve->findChild<QPushButton*>("motionCurveTestCsvBtn");
    if(!left||!right||!issue||!stats||!target||!save||!spectrumBtn||!compareBtn||!back){
        test(false,"时域统计与区间控件",{});hub->uneditAll(true);return;
    }
    auto reveal=[&](QWidget* widget) {
        for(auto* p=widget->parentWidget();p;p=p->parentWidget())
            if(auto* scroll=qobject_cast<QScrollArea*>(p))scroll->ensureWidgetVisible(widget,2,12);
        wait(100);
    };
    auto window=[&](const QString& lo,const QString& hi) {
        auto enter=[](QLineEdit* field,const QString& text) {
            field->setFocus();field->selectAll();
            if(text.isEmpty())field->backspace();else field->insert(text);
            QKeyEvent key(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier,"\r");
            QApplication::sendEvent(field,&key);
        };
        enter(left,lo);enter(right,hi);wait(100);
    };
    reveal(stats);
    trialWindowImage(main).save(out.filePath("statistics.png"));
    if(auto* section=curve->findChild<QWidget*>("motionSignalAnalysisSection"))
        section->grab().save(out.filePath("statistics-panel.png"));
    auto cell=[&](int r,int c){auto* i=stats->item(r,c);return i?i->text():QString();};
    test(stats->columnCount()==3 && stats->rowCount()==6 && stats->horizontalScrollBar()->maximum()==0 &&
         stats->verticalScrollBar()->maximum()==0 && stats->horizontalHeaderItem(1)->text().contains("mm") &&
         cell(0,1).toDouble()==90. && cell(0,2).toDouble()==.1 && cell(1,1).toDouble()==100. && !back->isEnabled(),
         "统计表无需横向滚动，极值显示数值、单位与原始时刻",QString("%1 x %2，滚动范围 %3 / %4，最小 %5 @ %6")
          .arg(stats->width()).arg(stats->height()).arg(stats->horizontalScrollBar()->maximum())
          .arg(stats->verticalScrollBar()->maximum()).arg(cell(0,1),cell(0,2)));
    window("20 ms","60 ms");
    auto st=curve->currentVisibleStatistics();
    test(st.size()==1 && st[0].sampleCount==21 && cell(0,1).toDouble()==94. && cell(1,1).toDouble()==98. &&
        cell(0,2).toDouble()==.06 && cell(1,2).toDouble()==.02 && save->isEnabled(),
        "带单位的时间区间双端包含，统计与表格同步",issue->text()+QString(" %1 - %2").arg(cell(0,1),cell(1,1)));
    auto invalid=[&](QString a,QString b,QString whyText) {
        window(a,b);
        test(!issue->isHidden() && !issue->text().isEmpty() && !save->isEnabled() && !spectrumBtn->isEnabled()
             && !compareBtn->isEnabled() && !curve->exportVisibleSeriesToCsv(out.filePath("invalid-range.csv"))
             && curve->currentVisibleStatistics().isEmpty() && !QFile::exists(out.filePath("invalid-range.csv")),
             whyText,issue->text());
    };
    invalid("12 mm","0.1","起始值量纲错误时不按全程导出");
    invalid("0.08","0.04","起止时间倒置时停止分析并提示");
    invalid("0.015","0.0151","区间无帧时停止分析并提示");
    window("0.05","0.05");
    test(stats->rowCount()==6 && cell(0,1).toDouble()==95 && cell(1,1).toDouble()==95 &&
        !spectrumBtn->isEnabled() && !compareBtn->isEnabled() && save->isEnabled() &&
        curve->exportVisibleSeriesToCsv(out.filePath("one-point.csv")) && bytes(out.filePath("one-point.csv")).count('\n')==2,
        "单帧允许导出和统计，禁用频谱与试验对比",issue->text());
    window("","");
    st=curve->currentVisibleStatistics();
    test(st.size()==1 && st.first().sampleCount==51 && issue->isHidden() && spectrumBtn->isEnabled() && compareBtn->isEnabled(),
        "清空边界恢复全程及可用操作",issue->text());
    test(!curve->plotActiveCurveFftSpectrum(42,&fft,&why) && !why.isEmpty() && !fft.valid &&
        !curve->importTestCsvAndOverlay(single,42,1,&cmp,&why) && !cmp.valid && !why.isEmpty(),"目标失效不得退回首条曲线",why);
    window(".02",".06");
    if(stats->rowCount()>0) {
        stats->setCurrentCell(0,2);
        QMetaObject::invokeMethod(stats,"cellActivated",Qt::DirectConnection,Q_ARG(int,0),Q_ARG(int,2));
        wait(160);
    }
    auto* animation=hub->activeAnimationPanel();
    auto* monitorClock=main->findChild<QLabel*>("mxReadoutClock");
    test(animation && animation->displayedFrameFor(sid)==30 && monitorClock && monitorClock->text().contains("0.06 s"),
         "从区间极小值定位原始第 31 帧并联动监测",monitorClock?monitorClock->text():QString());
    trialWindowImage(main).save(out.filePath("statistics-locate.png"));
    hub->uneditAll(true);wait(80);
    scenario->clearCurveRequests();
    scenario->addCurveRequest(q);
    auto speed=q;
    speed.m_variable=MechMotionData::CurveVariable::Velocity;
    speed.m_requestName="测量端速度 X";
    scenario->addCurveRequest(speed);
    hub->openCurvePanel(sid);wait(120);
    curve=hub->activeCurvePanel();
    if(!curve || scenario->getCurveRequests().size()!=2){
        test(false,"两条可见曲线",{});hub->uneditAll(true);return;
    }
    target=curve->findChild<QComboBox*>("motionSignalTargetCombo");
    stats=curve->findChild<QTableWidget*>("motionCurveStatsTable");
    back=curve->findChild<QPushButton*>("motionCurveRestoreTimeBtn");
    auto* diag=curve->findChild<QLabel*>("motionSignalDiagnosticsLabel");
    if(!stats || !target || target->count()!=2 || !diag || !back) {
        test(false,"目标曲线、统计及分析摘要",{});hub->uneditAll(true);return;
    }
    const int firstId=scenario->getCurveRequests().front().m_requestId;
    const int secondId=scenario->getCurveRequests().back().m_requestId;
    auto saved=[&](QString name){
        auto file=out.filePath(name);
        return curve->exportVisibleSeriesToCsv(file)?bytes(file):QByteArray();
    };
    ok=curve->plotActiveCurveFftSpectrum(1,&fft,&why);wait(120);
    test(ok && fft.sourceUnit=="mm/s" && target->currentData().toInt()==secondId &&
        stats->horizontalHeaderItem(1)->text().contains("mm/s") && !diag->isHidden() && back->isEnabled(),
        "显式指定第二条曲线时分析、单位、统计目标一致",why+target->currentText());
    auto* windowKind=curve->findChild<QComboBox*>("motionFftWindow");
    auto* regular=curve->findChild<QCheckBox*>("motionRegularGridOnly");
    auto* radiation=curve->findChild<QCheckBox*>("motionSoundEstimate");
    auto* area=curve->findChild<QDoubleSpinBox*>("motionRadiatingArea");
    auto* efficiency=curve->findChild<QDoubleSpinBox*>("motionRadiationEfficiency");
    bool controls=windowKind && windowKind->count()==4 && regular && regular->isEnabled() && radiation &&
        !radiation->isHidden() && !radiation->isChecked() && area && efficiency && !fft.hasSoundEstimate;
    if(controls) {
        windowKind->setCurrentIndex(3);regular->setChecked(true);
        radiation->setChecked(true);area->setValue(.135);efficiency->setValue(.715);
        wait(80);
        ok=curve->plotActiveCurveFftSpectrum(-1,&fft,&why);
        const auto data=saved("velocity-grid.csv");
        AnalysisReportPayload report;
        bool synced=ok && fft.windowName=="矩形" && fft.resampledCount==51 &&
            fft.samplingNote.contains("51") && data.contains("矩形") &&
            curve->buildAnalysisReportPayload(report,&why) && report.fftResult.windowName==fft.windowName &&
            report.fftResult.amplitude==fft.amplitude && report.fftResult.samplingNote==fft.samplingNote &&
            std::abs(report.stepSizeSec-.002)<1.e-12;
        test(synced,"频谱窗口、常规输出和报告来源一致",why+fft.summaryLine());
        if(fft.hasSoundEstimate) test(std::abs(fft.radiatingAreaM2-.135)<1.e-9 &&
            std::abs(fft.radiationEfficiency-.715)<1.e-9,"声压估算采用输入面积和效率",fft.summaryLine());
        curve->grab().save(out.filePath("velocity-spectrum-panel.png"));
        windowKind->setCurrentIndex(0);regular->setChecked(false);
    }
    test(controls,"频谱窗可选，声压需指定线量并主动开启",why);
    target->setCurrentIndex(0);wait(80);
    test(target->currentData().toInt()==firstId && diag->isHidden() && !back->isEnabled() &&
        !saved("time-both.csv").contains("FFT") && cell(0,1).toDouble()==90.,
        "切换目标恢复时域并清除前次频谱",cell(0,1));
    ok=curve->setXAxisCurveRequestId(firstId);wait(100);
    auto xy=saved("position-speed.csv");
    test(ok && xy.startsWith("测量端位置 X (mm),测量端速度 X (mm/s)") && xy.count('\n')==52 &&
        target->count()==1 && target->currentData().toInt()==secondId && cell(0,2).toDouble()<=.1,
        "变横轴图按原采样顺序导出并显示物理单位",QString::fromUtf8(xy.left(104)));
    ok=curve->plotActiveCurveFftSpectrum(-1,&fft,&why);
    auto hz=saved("position-speed-hz.csv");
    test(ok && hz.startsWith("频率 (Hz),") && hz.contains("mm/s") && !hz.contains("测量端位置") &&
        fft.resampledCount==51 && std::abs(fft.sampleRateHz-500.)<1.e-6 && back->isEnabled(),
        "变横轴图频谱使用时刻且导出频率列",why+QString::fromUtf8(hz.left(94)));
    back->click();wait(100);
    test(saved("position-speed-back.csv")==xy && !back->isEnabled(),"返回原图完整保留横轴、分量和数据",back->text());
    curve->setXAxisCurveRequestId(-1);wait(80);
    ok=curve->importTestCsvAndOverlay(single,0,1,&cmp,&why);wait(70);
    reveal(diag);
    auto pair=saved("selected-pair.csv");
    test(ok && !cmp.seriesName.contains("bodies/") && pair.contains("bodies/1/Position/0") &&
        pair.contains("测量端位置 X (mm)") && !pair.contains("mm/s") && !diag->text().contains("bodies/"),
        "试验叠图只含目标对，图例精简且导出保留原通道标识",cmp.seriesName);
    wait(120);
    trialWindowImage(main).save(out.filePath("inline-comparison.png"));
    auto* view=MechMainWindow::mCurveWindow::getInstance()->getPlotView();
    if(view && view->getPlotLegendItem() && view->getQwtPlot()){
        auto* leg=view->getPlotLegendItem();
        auto* widget=view->externalLegendWidget();
        const bool ext=PlotView::mPlotLegendItem::isExternalPosition(leg->position());
        const auto box=leg->legendRect();
        const auto size=ext&&widget?widget->size():view->getQwtPlot()->canvas()->size();
        test(box.isValid() && (!ext || (widget && widget->isVisible())) && QRect(QPoint(),size).adjusted(-1,-1,1,1).contains(box),
             "试验图例完整显示在绘图区域",QString("图例 %1,%2 %3 × %4，区域 %5 × %6，外置 %7")
              .arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height()).arg(size.width()).arg(size.height()).arg(ext));
    }else test(false,"图例对象可用",{});

    AnalysisReportPayload payload;
    ok=ok && curve->buildAnalysisReportPayload(payload,&why);
    test(ok && payload.testComparison.valid && payload.curveStats.size()==2 &&
        payload.fftResult.sourceUnit=="mm" && payload.curveStats.first().seriesTitle.contains("(mm)") &&
        !payload.spectrumChartImage.isNull() && !payload.curveChartImage.isNull(),
        "报告按当前目标取数，并保留所有可见曲线统计",why+payload.fftResult.sourceSeriesTitle);
    if(ok){
        write("report-source.html",Analyzer::buildAnalysisReportHtml(payload));
        const auto& vp=payload.viewportSnapshot;
        test(vp.width()>160 && vp.height()>60 && vp.width()<=1600 && vp.save(out.filePath("report-viewport.png")),
            "带测量标注的三维视口截图，保留原长宽比",QString("%1 × %2").arg(vp.width()).arg(vp.height()));
        payload.curveChartImage.save(out.filePath("report-curve.png"));
        payload.spectrumChartImage.save(out.filePath("report-fft.png"));
    }
    target->setCurrentIndex(1);wait(100);
    AnalysisReportPayload nextPayload;
    ok=curve->buildAnalysisReportPayload(nextPayload,&why);
    test(ok && !nextPayload.testComparison.valid && nextPayload.fftResult.sourceUnit=="mm/s",
        "换目标后的报告不沿用上一条曲线的试验对比",why);
    hub->uneditAll(true);
}

// 单独启动本组，不预先创建停靠窗。第一次定位必须先于监测窗的信号连接。
inline void checkMonitorTransitions(QWidget* main,int sid,const MotionOcc::RigidResult& result,
    const QDir& out,const QString& id,int aircraftCase,const std::function<void(int)>& wait,
    const std::function<void(bool,QString,QString)>& test) {
    auto* hub=MotionPanelHub::instance();
    const int count=int(result.frames.size());
    if(count<5){test(false,id+" 监测切换需要至少五帧",{});return;}
    const bool aircraft=aircraftCase!=0;
    const int target=aircraft?930:count/2;
    if(target>=count-1){test(false,id+" 不足目标帧数",{});return;}
    hub->openAnimation(sid);
    wait(90);
    auto* animation=hub->activeAnimationPanel();
    auto* slider=animation?animation->findChild<QSlider*>("mxAnimationTimeline"):nullptr;
    if(!animation || !slider){test(false,id+" 动画面板",{});return;}
    animation->setCurrentTime(result.frames[target].seconds);
    wait(60);
    const bool firstOpen=!main->findChild<QDockWidget*>("mxMeasurementDock");
    showTrialMonitor(main);
    wait(120);
    auto* dock=main->findChild<QDockWidget*>("mxMeasurementDock");
    auto* table=main->findChild<QTableView*>("mxReadoutTable");
    auto* clock=main->findChild<QLabel*>("mxReadoutClock");
    auto* start=main->findChild<QLineEdit*>("mxReadoutStart");
    auto* end=main->findChild<QLineEdit*>("mxReadoutEnd");
    auto* units=main->findChild<QComboBox*>("mxMonitorUnits");
    auto* inlinePlot=main->findChild<QCheckBox*>("mxInlineCurve");
    auto* only=main->findChild<QCheckBox*>("mxOnlyWatched");
    if(!dock || !clock || !table || !table->model() || !units || !start || !end || !inlinePlot || !only){
        test(false,id+" 监测控件完整",{});return;
    }
    auto* model=table->model();
    const auto readClock=[&](int frame){
        return slider->value()==frame && clock->text().contains(QString("第 %1 / %2 帧").arg(frame+1).arg(count));
    };
    const auto rowFor=[&](const QString& key){
        for(int i=0;i<model->rowCount();++i)if(model->index(i,0).data(Qt::UserRole).toString()==key)return i;
        return -1;
    };
    const QString key=aircraft?"joints/7/ReactionForce/2":"sensors/12/SensorValue/0";
    auto valueMatches=[&]{
        if(!aircraft && id!="01")return true;
        const auto cell=model->index(rowFor(key),3);
        bool ok=false;
        const auto value=cell.data().toDouble(&ok);
        const double expected=aircraft?(aircraftCase==1?-17557.50430979:-17413.67998005):95.;
        return ok && std::abs(value-expected)<0.00501;
    };
    test(readClock(target) && valueMatches(),id+(firstOpen?" 定位后首次打开":"切换工程后打开")+QString("，时间轴与监测读数一致"),
         clock->text()+"  "+model->index(rowFor(key),3).data().toString());
    if(aircraft)only->setChecked(true);
    inlinePlot->setChecked(true);
    if(rowFor(key)>=0)table->selectRow(rowFor(key));
    wait(80);
    trialWindowImage(main).save(out.filePath(id+"-after-seek.png"));
    if(id=="01") dock->grab().save(out.filePath("monitor-panel.png"));
    dock->close();
    animation->setCurrentTime(result.frames.back().seconds);
    showTrialMonitor(main,sid);
    wait(120);
    test(readClock(count-1),id+" 关闭后定位末帧再打开",clock->text());
    animation->setCurrentTime(result.frames[target].seconds);
    wait(90);
    test(readClock(target) && valueMatches(),id+" 打开后定位",clock->text());
    if(model->rowCount()<2){test(false,id+" 检查时程所需通道数",{});return;}
    auto* sel=table->selectionModel();
    const auto choosePair=[&]{
        table->selectRow(0);
        const auto pos=model->index(1,1);
        sel->setCurrentIndex(pos,QItemSelectionModel::Select|QItemSelectionModel::Rows);
    };
    choosePair();
    const auto selectedKey=table->currentIndex().data(Qt::UserRole).toString();
    auto stillSelected=[&]{
        return !selectedKey.isEmpty() && table->currentIndex().data(Qt::UserRole)==selectedKey && sel->selectedRows().size()==2;
    };
    QPushButton *apply=nullptr,*reset=nullptr;
    for(auto* b:dock->findChildren<QPushButton*>()){
        if(b->text()=="应用区间")apply=b;
        if(b->text()=="全程")reset=b;
    }
    if(!apply || !reset){test(false,id+" 时间区间操作",{});return;}
    auto stamp=[&](int i){return QString::number(result.frames[i].seconds,'g',12);};
    start->setText(stamp(target-1));end->setText(stamp(target+1));
    apply->click();wait(80);
    test(stillSelected() && readClock(target),id+" 应用区间保留当前通道和多选",table->currentIndex().data(Qt::UserRole).toString());
    choosePair();
    units->setCurrentIndex(1);wait(75);
    test(stillSelected() && readClock(target),id+" 切换单位保留选中行及同屏曲线",clock->text());
    units->setCurrentIndex(0);choosePair();
    QString why;
    const auto readAll=[](QString file){
        QFile f(file);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    const auto path=out.filePath(id+"-range.csv");
    auto ok=exportTrialSelection(path,why);
    auto bytes=readAll(path);
    test(ok && bytes.count('\n')==4 && bytes.contains(selectedKey.toUtf8()),id+" 选中行导出包含区间两端",why);
    start->setText(stamp(target));end->setText(stamp(target));
    ok=exportTrialSelection(path,why);
    bytes=readAll(path);
    test(ok && bytes.count('\n')==2 && bytes.contains("\n"+QByteArray::number(target+1)+","),id+" 导出前落实输入的单帧区间",why);
    const auto unchanged=bytes;
    start->setText("5 N");end->setText(stamp(target));
    apply->click();animation->setCurrentTime(result.frames[target+1].seconds);wait(65);
    const bool wrongUnit=!exportTrialSelection(path,why) && !why.isEmpty() && readAll(path)==unchanged;
    test(wrongUnit,id+" 量纲无效时阻止导出并保留文件",why);
    start->setText(stamp(target+1));end->setText(stamp(target-1));
    const bool reverse=!exportTrialMonitor(path,&why) && why.contains("晚于") && readAll(path)==unchanged;
    test(reverse,id+" 反向区间阻止旧范围导出",why);
    const auto mid=(result.frames[target].seconds+result.frames[target+1].seconds)*.5;
    start->setText(QString::number(mid,'g',14));end->setText(start->text());
    const bool empty=!exportTrialAnchors(path,why) && why.contains("有效帧") && readAll(path)==unchanged;
    test(empty,id+" 无有效帧时不导出标注",why);
    reset->click();wait(50);
    test(start->text()==stamp(0) && end->text()==stamp(count-1) && readClock(target+1),id+" 恢复全程不改变当前帧",clock->text());
    const auto snapshot=out.filePath(id+"-snapshot.csv");
    if(rowFor(key)>=0)table->selectRow(rowFor(key));
    ok=exportTrialSelectedFrame(snapshot,why);bytes=readAll(snapshot);
    test(ok && bytes.count('\n')==2 && bytes.contains(key.toUtf8()) && bytes.contains("\n"+QByteArray::number(target+2)+","),
        id+" 单独导出当前帧使用原始帧号",why);
    units->setCurrentIndex(1);
    const auto nativeCsv=out.filePath(id+"-units.csv");
    ok=exportTrialSelection(nativeCsv,why);
    const auto reimport=MotionPostSignalAnalyzer::compareWithExternalCsv(
        {result.frames.front().seconds,result.frames.back().seconds}, {100.,90.},nativeCsv,1,&why,aircraft?"N":"mm");
    test(ok && reimport.valid && reimport.expT.size()==count &&
        (id!="01" || reimport.rmse<1.e-6) && (aircraft || std::abs(reimport.expY.front()-100.)<1.e-7),
        id+" 选中通道单位换算后全时程导出回读",why);
    units->setCurrentIndex(0);
    if(id=="01"){
        QPushButton *play=nullptr,*stop=nullptr;
        for(auto* b:animation->findChildren<QPushButton*>()){
            if(b->text()=="播放")play=b;
            if(b->text()=="停止")stop=b;
        }
        for(auto* c:animation->findChildren<QCheckBox*>())if(c->text()=="循环播放")c->setChecked(false);
        animation->setPlaySpeedMultiplier(1.);
        if(play)play->click();
        wait(550);
        test(play && play->isEnabled() && readClock(count-1),"自然播放结束停在物理末帧",clock->text());
        if(stop)stop->click();
        wait(90);
        test(stop && readClock(0),"手动停止回到首帧",clock->text());
        animation->setCurrentTime(result.frames[target+1].seconds);
    }
    // 显式查看没有结果的方案，不能挪用另一方案的读数、提示或文件。
    showTrialMonitor(main,sid+100000);
    wait(300);
    test(model->rowCount()==0 && !exportTrialMonitor(path,&why) && clock->toolTip().isEmpty(),id+" 无结果方案保持空表",clock->text());
    showTrialMonitor(main,sid);
    wait(120);
    test(readClock(target+1),id+" 回到已求解方案沿用原时间轴",clock->text());
    trialWindowImage(main).save(out.filePath(id+"-return.png"));
    hub->uneditAll(true);wait(70);
}
} // namespace Trial
} // namespace MxMotionExt
