#pragma once
#pragma execution_character_set("utf-8")
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include <QApplication>
#include <QJsonArray>
#include "MotionWorkbench/MotionTimeSeries.h"
#include <QFile>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QLabel>
#include <QDir>
#include <cmath>

namespace MxTests {
template<class Report>
inline void checkPlotTrial(const QDir& out,Report report)
{
    using namespace MxMotionUi;
    {
        MxScientificPlotCanvas view;
        view.setAttribute(Qt::WA_DontShowOnScreen);
        view.resize(860,340);
        PlotSeriesData micro;
        micro.x={1.e-14,2.e-14,3.e-14};
        micro.y={5.e-13,5.e-13,5.e-13};
        micro.title="微量位移";
        view.setSeries({micro},"时间 / s","位移 / mm");
        view.setTimeCursor(2.e-14,true);
        view.show();
        QApplication::processEvents();
        double at=0.;
        QObject::connect(&view,&MxScientificPlotCanvas::cursorScrubRequested,
                         &view,[&](double x){ at=x; });
        auto locate=[&](int px) {
            QMouseEvent e(QEvent::MouseButtonPress,QPointF(px,130),Qt::LeftButton,
                          Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(&view,&e);
            return at;
        };
        auto wheel=[&](int dy) {
            QWheelEvent e(QPointF(420,130),QPointF(420,130),QPoint(),QPoint(0,dy),Qt::NoButton,
                          Qt::NoModifier,Qt::NoScrollPhase,false);
            QApplication::sendEvent(&view,&e);
        };
        const double a=locate(240),b=locate(680),anchor=locate(420);
        wheel(0);
        const bool stable=!view.isZoomed();
        wheel(120);
        const double left=locate(240),right=locate(680);
        report("曲线微小量级滚轮锚点与跨度",stable && b>a && view.isZoomed() &&
               std::abs(locate(420)-anchor)<1.e-28 && std::abs((right-left)/(b-a)-.82)<1.e-12,
               QString::number(right-left,'g',14));
        view.grab().save(out.filePath("curve-micro.png"));
        const bool drawn=std::abs(locate(420)-anchor)<1.e-28;
        wheel(-120);
        view.grab();
        report("曲线反向滚轮恢复原跨度",drawn && std::abs(locate(240)-a)<1.e-28 &&
               std::abs(locate(680)-b)<1.e-28,QString::number(locate(680),'g',14));
        view.resetZoomView();
        micro.y={std::numeric_limits<double>::lowest(),0.,std::numeric_limits<double>::max()};
        view.setSeries({micro},"时间 / s","幅值");
        report("曲线极值跨度有限绘制",!view.isZoomed() && !view.grab().isNull() && std::isfinite(locate(420)),QString());
    }
    {
        // 非平面力臂、重合两端和纵向进给。保留通道乱序，避免误取其他副的位置。
        MotionOcc::RigidResult rr;
        for (const double t:{0.,.3,.6}) {MotionOcc::RigidFrame f;f.seconds=t;rr.frames.push_back(f);}
        rr.channels={
            {"joints",3,"ReactionTorque","N·mm",3,{7.,8.,9.,7.,8.,9.,0.,-3883679.2514,0.}},
            {"joints",1,"Position","mm",3,{0.,0.,0.,0.,0.,0.,0.,0.,0.}},
            {"joints",3,"Position","mm",3,{101.,4.,-3.,100.,2.,-6.,1135.,2.,-6.}},
            {"joints",3,"ReactionForce","N",3,{4.,5.,6.,4.,5.,6.,0.,0.,3898.4522}},
            {"joints",3,"PositionJ","mm",3,{100.,2.,-6.,100.,2.,-6.,100.,2.,-6.}}
        };
        MxMotionPlotDockWidget jointPlot;
        const auto values=[&](const QString& key) -> QVector<double> {
            for(const auto& x:jointPlot.discoveredChannels())
                if(x.sourceType=="joints" && x.entityId==3 && x.variableKey==key)return x.y;
            return {};
        };
        jointPlot.setResultData(rr);
        const auto x=values("ReactionTorque_J.X"),y=values("ReactionTorque_J.Y");
        const auto z=values("ReactionTorque_J.Z"),norm=values("ReactionTorque_J.Mag");
        report("曲线在动作端取矩并保留基本端原值",
            x.size()==3 && y.size()==3 && z.size()==3 && norm.size()==3 &&
            x[0]==-10. && y[0]==-2. && z[0]==-12. && std::abs(norm[0]-std::sqrt(248.))<1.e-10 &&
            x[1]==-7. && y[1]==-8. && z[1]==-9. && std::abs(y[2]-(3883679.2514-1035.*3898.4522))<1.e-8 &&
            values("ReactionForce_J.Z").value(0)==-6. && values("ReactionTorque.Y").value(0)==8.,
            QString("My %1 N·mm").arg(y.value(2),0,'g',12));
        rr.channels.back().unit="m";
        jointPlot.setResultData(rr);
        const bool mismatch=values("ReactionTorque_J.Y").isEmpty();
        rr.channels.pop_back();
        jointPlot.setResultData(rr);
        report("缺少基本端坐标或单位不符时停用动作端换点",
            mismatch && values("ReactionTorque_J.Y").isEmpty() && !values("ReactionForce_J.X").isEmpty()
            && !values("ReactionTorque.X").isEmpty(),QString());
    }
    MxMotionPlotDockWidget plot;
    plot.setAttribute(Qt::WA_DontShowOnScreen);
    plot.resize(1340,460);
    plot.show();
    QApplication::processEvents();
    const auto path=out.filePath("experiment.csv");
    QString error;
    auto sample=[&](const char* data) {
        QFile f(path);
        const QByteArray csv(data);
        if (!f.open(QIODevice::WriteOnly) || f.write(csv)!=csv.size()) return false;
        f.close();
        return plot.importAndCompareExternalCsv(path,1,&error);
    };
    auto* readout=plot.findChild<QLabel*>("mxCurveReadout");
    plot.addCustomOverlaySeries("仿真位移","mm",{0.,1.},{0.,0.});
    bool ok=sample("时间 / ms,位移 [cm]\n0,0\n500,10\n1000,0\n");
    auto c=plot.currentTestComparison();
    report("曲线面板换算单位，三次实测保留尖峰",ok && c.valid &&
        c.expPeakAbs==100 && c.maxAbsErrorTime==.5 && c.overlapSamples==3 &&
        c.valueUnit=="mm" && c.seriesName.contains("[mm]") && !std::isfinite(c.correlationR) &&
        readout && readout->text().contains("未定义") && readout->toolTip().contains("100 mm"),
        error+(readout?readout->toolTip():QString()));
    if (!ok) return;
    QApplication::processEvents();
    plot.grab().save(out.filePath("curve-sparse.png"));
    const auto raw=out.filePath("curve-sparse.csv");
    ok=plot.exportCurrentCsv(raw,&error);
    QFile file(raw);
    const bool opened=file.open(QIODevice::ReadOnly);
    const auto bytes=opened?file.readAll():QByteArray();
    report("仿真与实测独立时标，导出单位可回读",ok && opened &&
        bytes.count('\n')==4 && bytes.contains("仿真位移 [mm]") && bytes.contains("0.5,100") &&
        plot.importAndCompareExternalCsv(raw,3,&error) && plot.currentTestComparison().overlapSamples==3 &&
        plot.currentTestComparison().expPeakAbs==100,error);
    ok=sample("t(s),支座 [N]\n0,2\n1,3\n");
    report("力与位移不能比较，导入失败保留当前曲线",!ok && error.contains("不兼容") &&
        plot.currentTestComparison().expPeakAbs==100,error);
    plot.setOverlayCurveVisible(1,false);
    report("隐藏实测曲线后不显示旧的误差",readout && !readout->text().contains("RMSE") &&
        !readout->toolTip().contains("实测"),readout?readout->text():QString());
    for (int phase=0;phase<2;++phase) {
        plot.clearOverlayCurves();
        plot.addCustomOverlaySeries("仿真压力","Pa",{0.,1.,2.,3.,4.},{10.,10.,100.,10.,10.});
        ok=sample(phase?"t,压力 [Pa]\n0,10\n1,10\n,NaN\n3,10\n4,10\n":
                        "t,压力 [Pa]\n0,10\n1,10\n2,\n3,10\n4,10\n");
        const auto series=plot.buildPublicationSeries();
        c=plot.currentTestComparison();
        const auto mode=phase?QStringLiteral("无时标"):QStringLiteral("有时标");
        report(mode+"缺测中断折线，统计不跨空行",ok && c.maxAbsError==0. && c.overlapSamples==4 &&
            c.gapBefore.size()==4 && c.gapBefore[2] && c.rawT.size()==5 && series.ys.size()==2 &&
            series.ys[1].size()==5 && !std::isfinite(series.ys[1][2]),error);
        if (!ok) continue;
        QApplication::processEvents();
        plot.grab().save(out.filePath(QString("curve-gap%1.png").arg(phase)));
        const auto saved=out.filePath(QString("curve-gap%1.csv").arg(phase));
        ok=plot.exportCurrentCsv(saved,&error);
        if (ok) ok=plot.importAndCompareExternalCsv(saved,3,&error);
        c=plot.currentTestComparison();
        report(mode+"试验回读仍缺测，保留四个样本",ok && c.rawT.size()==5 &&
            std::isfinite(c.rawT[2])==(phase==0) && c.expY.size()==4 && c.maxAbsError==0.,error);
        const auto uniform=out.filePath(QString("curve-gap%1-grid.csv").arg(phase));
        ok=plot.exportCurrentCsv(uniform,&error,.5);
        if (ok) ok=plot.importAndCompareExternalCsv(uniform,3,&error);
        c=plot.currentTestComparison();
        report(mode+"缺测时重采样不跨空行",ok && c.overlapSamples==4 && c.maxAbsError==0.,error);
        plot.setSignalProcessMode(SignalProcessMode::MovingAverage);
        report(mode+"不跨缺测做移动平均",plot.buildPublicationSeries().ys.size()==1 &&
            readout && readout->text().contains("缺测"),readout?readout->text():QString());
        plot.setSignalProcessMode(SignalProcessMode::TimeDomain);
    }
    // 直接检查显示序列、导出文件和诊断的一致性，覆盖此前截断高频和窗口末点的问题。
    using Mode=SignalProcessMode;
    using V=QVector<double>;
    const auto evaluate=[&](Mode mode,const V& t,const V& y,const QString& unit=QStringLiteral("mm")) {
        plot.setSignalProcessMode(Mode::TimeDomain);
        plot.clearOverlayCurves();
        plot.setTimeWindow(false,0.,1.);
        plot.setRegularFramesOnly(false);
        plot.addCustomOverlaySeries(QStringLiteral("试件"),unit,t,y);
        plot.setSignalProcessMode(mode);
        return plot.buildPublicationSeries();
    };
    const auto closeReading=[](double a,double b,double e=1.e-8) {
        return std::isfinite(a) && std::isfinite(b) && std::abs(a-b)<=e;
    };
    const V tTiny{0.,1.e-10,3.e-10,6.e-10,10.e-10};
    V parabola;
    for(double t:tTiny)parabola.push_back(t*t);
    auto data=evaluate(Mode::FirstDerivative,tTiny,parabola,QStringLiteral("mm/s"));
    auto one=[&]{return data.ys.size()==1 && data.xs.size()==1 && !data.ys.first().isEmpty();};
    bool first=one() && data.ys.first().size()==tTiny.size() && data.yAxisTitle=="mm/s²";
    for(int i=0;first && i<tTiny.size();++i)first=closeReading(data.ys[0][i],2.*tTiny[i],1.e-22);
    report("非等距微小时标一阶导数含首尾",first,plot.processingIssue());
    data=evaluate(Mode::SecondDerivative,tTiny,parabola,"mm");
    report("非等距二阶导数不使用人为最短步长",one() && data.yAxisTitle=="mm/s²" &&
           std::all_of(data.ys[0].begin(),data.ys[0].end(),[&](double v){return closeReading(v,2.);}),plot.processingIssue());
    data=evaluate(Mode::CumulativeIntegral,{0.,1.,1.,2.},{0.,0.,10.,10.},"mm/s");
    report("积分保留同一时刻事件两侧数值",one() && data.yAxisTitle=="mm" && data.ys[0]==V{0.,0.,0.,10.},plot.processingIssue());
    data=evaluate(Mode::FirstDerivative,{0.,1.,1.,2.},{0.,0.,10.,10.});
    report("同一时刻双值不能求导或原样导出",data.ys.isEmpty() && plot.processingIssue().contains("同一时刻") &&
           !plot.exportCurrentCsv(out.filePath("derivative-invalid.csv"),&error),plot.processingIssue());
    data=evaluate(Mode::SecondDerivative,{0.,.1},{1.,2.});
    report("两个点不能求二阶导数",data.ys.isEmpty() && !plot.processingIssue().isEmpty(),plot.processingIssue());
    plot.setFilterParameters(25.,4);
    data=evaluate(Mode::MovingAverage,{0.,1.,2.,3.,4.},{0.,1.,2.,3.,4.});
    report("四点移动平均首尾缩窗，标题与实际点数一致",one() && data.ys[0]==V{.5,1.,1.5,2.5,3.} &&
           data.titles[0].contains("4 点"),plot.processingIssue());
    V t,y;
    for(int i=0;i<128;++i){t<<i*.001;y<<double(i)/127.;}
    data=evaluate(Mode::LowPassButterworth,t.mid(0,8),{0.,0.,0.,0.,0.,0.,1.,0.});
    report("低通拒绝延拓不足的八点正脉冲",data.ys.isEmpty() && plot.processingIssue().contains("127") &&
           readout && readout->text().contains("127"),plot.processingIssue());
    data=evaluate(Mode::LowPassButterworth,t,y);
    bool ramp=one() && data.ys[0].size()==128;
    for(int i=0;ramp && i<128;++i)ramp=closeReading(data.ys[0][i],y[i],.00005);
    V alias=y;
    const auto aliasStatus=MotionTimeSeries::lowPass(t,alias,25.,alias);
    report("低通斜坡端部与原位计算",ramp && aliasStatus==MotionTimeSeries::Status::Ok && alias==data.ys[0],plot.processingIssue());
    data=evaluate(Mode::LowPassButterworth,t,V(128,7.));
    report("常值经低通保持不变",one() && data.ys[0]==V(128,7.),plot.processingIssue());
    plot.setFilterParameters(500.,4);
    report("截止频率达到采样率一半时不返回原曲线",plot.buildPublicationSeries().ys.isEmpty() &&
           plot.processingIssue().contains("截止频率"),plot.processingIssue());
    plot.setFilterParameters(25.,5);
    auto noisy=t;noisy[30]+=.0002;
    data=evaluate(Mode::LowPassButterworth,noisy,y);
    report("低通拒绝事件附加时刻",data.ys.isEmpty() && plot.processingIssue().contains("等间隔"),plot.processingIssue());
    plot.setFftWindowKind(FftWindowKind::Rectangular);
    V alt(16);
    for(int i=0;i<alt.size();++i)alt[i]=(i%2)?-1.:1.;
    data=evaluate(Mode::FftAmplitude,t.mid(0,16),alt,"N");
    const auto alternating=plot.currentFftResult();
    report("交替样本的最高频格幅值不加倍",one() && alternating.valid &&
           data.xs[0]==alternating.freqHz && data.ys[0]==alternating.amplitude &&
           closeReading(data.xs[0].last(),500.) && closeReading(data.ys[0].last(),1.) &&
           !alternating.hasSoundEstimate && readout && !readout->text().contains("声压"),plot.processingIssue());
    plot.setSignalProcessMode(Mode::FftDb);
    data=plot.buildPublicationSeries();
    report("分贝谱使用一个牛顿有效值作为基准",one() && data.yAxisTitle=="dB" &&
           data.titles[0].contains("1 N") && closeReading(data.ys[0].last(),0.) && data.ys[0]==alternating.levelDb,plot.processingIssue());
    for(const int n:{4096,32768}) {
        const int k=n*3/8;
        V time(n),input(n);
        for(int i=0;i<n;++i) {
            time[i]=double(i)/n;
            input[i]=3.*std::sin(2.*std::acos(-1.)*k*i/n);
        }
        data=evaluate(Mode::FftAmplitude,time,input,"mm/s");
        const auto fft=plot.currentFftResult();
        const auto path=out.filePath(QString("fft-%1.csv").arg(n));
        QFile saved(path);
        const bool written=plot.exportCurrentCsv(path,&error) && saved.open(QIODevice::ReadOnly);
        const auto content=written?saved.readAll():QByteArray();
        report(QString("高频峰、显示和 CSV 完整保留 %1 点时标").arg(n),one() &&
               !fft.dominantPeaks.isEmpty() && closeReading(fft.dominantPeaks[0].freqHz,k) &&
               fft.resampledCount==n && data.ys[0].size()==n/2+1 && closeReading(data.ys[0][k],3.) &&
               written && content.count('\n')==n/2+2,plot.processingIssue()+" "+error);
        if(n==4096)plot.grab().save(out.filePath("curve-spectrum.png"));
        plot.setSignalProcessMode(Mode::Psd);
        data=plot.buildPublicationSeries();
        double energy=0.;
        if(one())for(double v:data.ys[0])energy+=v*fft.freqResolutionHz;
        report(QString("功率谱密度积分与单位 %1 点").arg(n),one() && data.yAxisTitle=="(mm/s)²/Hz" &&
               closeReading(energy,4.5),QString::number(energy,'g',16));
    }
    plot.setRegularFramesOnly(true);
    report("自定义横轴不能借用当前求解步长",!plot.currentFftResult().valid && plot.buildPublicationSeries().ys.isEmpty() &&
           plot.processingIssue().contains("步长"),plot.processingIssue());
    plot.setRegularFramesOnly(false);
    plot.setSignalProcessMode(Mode::TimeDomain);
    report("返回时域后不沿用频域结果",!plot.currentFftResult().valid && plot.processingIssue().isEmpty(),plot.processingIssue());
    MotionOcc::NativeMotionDocument snapshot;
    snapshot.root["motionData"]=QJsonObject{{"scenarios",QJsonArray{QJsonObject{{"id",9},{"stepSize",.01}}}}};
    MotionOcc::RigidResult result;
    result.scenarioId=9;
    MotionOcc::ResultChannel signal{"sensors",21,"Value","N",1,{}};
    MotionOcc::ResultChannel state{"actions",1,"ActionState","",1,{}};
    const auto add=[&](double sec,double value) {
        MotionOcc::RigidFrame frame;
        frame.seconds=sec;
        frame.bodies.push_back({});
        frame.bodies.back().bodyId=15;
        frame.bodies.back().velocityMmS[0]=sec*sec;
        result.frames.push_back(frame);
        signal.values.push_back(value);
        state.values.push_back(sec>=.08?2.:1.);
    };
    for(int i=0;i<16;++i){
        add(.01*i,std::sin(i*std::acos(-1.)*.25));
        if (i==4)add(.0425,18.);
    }
    result.channels.push_back(signal);
    result.channels.push_back(state);
    plot.setNamedDocument(&snapshot);
    plot.setResultData(result);
    auto findChannel=[&](const QString& key) {
        for(const auto& ch:plot.discoveredChannels()) if(ch.variableKey==key)return ch.flatIndex;
        return -1;
    };
    const int accel=findChannel("Acc.X"),force=findChannel("Value"),action=findChannel("ActionState");
    bool measured=accel>=0;
    for(int i=0;measured && i<int(result.frames.size());++i)
        measured=closeReading(plot.discoveredChannels()[accel].y.at(i),2.*result.frames[i].seconds);
    report("附加事件帧的质心线加速度采用真实时标",measured,QString::number(accel));
    plot.selectChannelByIndex(force);
    plot.setSignalProcessMode(Mode::FftAmplitude,true);
    report("非等距记录默认不自动重采样",force>=0 && !plot.currentFftResult().valid &&
           !plot.processingIssue().isEmpty() && plot.buildPublicationSeries().xs.isEmpty(),plot.processingIssue());
    plot.setRegularFramesOnly(true);
    const auto grid=plot.currentFftResult();
    report("本次求解快照中常规帧与附加事件帧明确区分",grid.valid && !grid.dominantPeaks.isEmpty() &&
           closeReading(grid.dominantPeaks[0].freqHz,12.5) && grid.resampledCount==16 &&
           grid.samplingNote.contains("极值范围缩小") && closeReading(plot.recordedStepSizeSec(),.01),plot.processingIssue()+grid.samplingNote);
    plot.grab().save(out.filePath("curve-regular.png"));
    plot.setSignalProcessMode(Mode::TimeDomain);
    plot.selectChannelByIndex(action);
    data=plot.buildPublicationSeries();
    report("动作保留事件帧，隐藏状态编码的均值和均方根",action>=0 && one() &&
           !data.actionStates.isEmpty() && data.actionStates.first() && plot.allVisibleCurveStats().isEmpty() &&
           plot.targetStateText().contains("完成") && readout && !readout->text().contains("RMS"),plot.targetStateText());
    plot.grab().save(out.filePath("curve-discrete.png"));
    plot.setSignalProcessMode(Mode::Psd);
    report("动作编码不能生成频谱",plot.targetIsState() && !plot.currentFftResult().valid &&
           plot.buildPublicationSeries().ys.isEmpty() && plot.processingIssue().contains("动作状态"),plot.processingIssue());
    plot.setRegularFramesOnly(false);
    plot.setSignalProcessMode(Mode::TimeDomain);
    result.frames[4].bodies.clear();
    plot.setResultData(result);
    report("运动体缺帧时不生成拼接的速度与加速度",findChannel("Acc.X")==-1 && findChannel("Vel.X")==-1,QString());
    plot.setNamedDocument(nullptr);
    plot.hide();
}
} // namespace MxTests
