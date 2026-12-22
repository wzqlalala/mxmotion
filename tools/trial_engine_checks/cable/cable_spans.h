#pragma once
#include "flexible_regression.h"
#include "NativeCableSpanStudy.h"
#include <QTemporaryDir>

namespace cable_span_tests {
namespace Study=MotionOcc::CableStudy;
using flexible_regression::point;
using flexible_regression::fixture;
inline void run() {
    auto doc=fixture(point(1.));
    auto row=doc.entity("flexibleCables",1);
    // 自由路径点不分割原长。两个安装点之间的移动夹具将原长按 40 和 60 mm 分配。
    row["routeMode"]="Waypoints";row["elementCount"]=10;
    row["waypoints"]=QJsonArray{
        QJsonObject{{"point",point(20.)},{"clampMode","Free"},{"bodyId",-1}},
        QJsonObject{{"point",point(40.)},{"clampMode","Clamped"},{"bodyId",1}}};
    row["name"]="=需转义,试件";
    row["stretchMode"]="Length";row["referenceLength"]=100.;
    put(doc,"flexibleCables",row);
    auto r=solve(doc);
    r.scenarioId=0;r.runId="动态试验";
    QString error;
    Study::SpanChannels links;
    const bool valid=Study::readSpanChannels(r,1,links,error);
    require(valid && links.spans.size()==2,"夹具分段 "+error);
    test("按材料位置识别非连续路径点",links.spans.front().key()=="0/2" && links.spans.back().key()=="2/-1" &&
         std::abs(links.spans.front().restMm()-40.)<1.e-9 && std::abs(links.spans.back().restMm()-60.)<1.e-9);
    Study::Snapshot worst,a,b;
    const auto trace=[&](const QString& key,Study::Snapshot& s) {
        const bool ok=Study::captureSpan(r,doc,1,links,key,s,error);
        require(ok && s.peak>=0,key+" "+error);
    };
    trace("all",worst);trace("0/2",a);trace("2/-1",b);
    const auto last=r.frames.size()-1;
    const auto peak=worst.spanFrames.at(size_t(worst.peak));
    test("随动夹具逐帧最小余量",worst.peak>=0 && peak.index==0 &&
        std::abs(peak.directMm-40.1)<.0002 && std::abs(a.trace.frames.back().value+.1)<.0002 &&
        std::abs(b.trace.frames.back().value)<.0002 && std::abs(worst.trace.frames[last].value+.1)<.0002,
        QString("峰值 %1，首段末帧 %2，末段末帧 %3").arg(worst.peakText()).arg(a.trace.frames.back().value).arg(b.trace.frames.back().value));
    row["referenceLength"]=80.;
    put(doc,"flexibleCables",row);
    Study::Snapshot retained;
    trace("all",retained);
    test("改线后仍读原批次的材料位置",retained.peakText()==worst.peakText() &&
         retained.spans[0].restMm()==worst.spans[0].restMm() && retained.spans[1].restMm()==worst.spans[1].restMm());
    auto edited=r;edited.runId="增加原长";
    for (auto& c:edited.channels) {
        if (c.variable=="ReferenceLength") c.values.assign(r.frames.size(),105.);
        if (c.variable=="MaterialStation_2") c.values.assign(r.frames.size(),42.);
    }
    Study::SpanChannels more;
    Study::Snapshot after;
    const bool ok=Study::readSpanChannels(edited,1,more,error) && Study::captureSpan(edited,doc,1,more,"all",after,error);
    require(ok,error);
    const auto delta=Study::difference(worst,after,error);
    test("区段余量用最小值作差",delta=="+2 mm",delta+error);
    const auto mixed=Study::difference(a,after,error);
    test("单段不能和自动选择混比",mixed.isEmpty() && error.contains("区段"),error);
    QTemporaryDir dir;
    QFile f(dir.filePath("spans.csv"));
    const bool wrote=dir.isValid() && Study::exportSpans(f.fileName(),after,&worst,error) && f.open(QIODevice::ReadOnly);
    const auto bytes=wrote?f.readAll():QByteArray{};
    test("余量导出含两组、原长、端点、转义",wrote && bytes.count('\n')==int(2*r.frames.size()+1) &&
        bytes.contains("区段原长(mm)") && bytes.contains("终点Z(mm)") && bytes.contains("\"'=需转义,试件\""),error);
    // 改成一组先后由两段控制的解析坐标，含并列、负余量与零直距。
    auto fake=r;
    for (auto& c:fake.channels) if (c.variable=="ClampPoint_2") {
        const double starts[]={40.,38.,42.,42.,0.};
        for (size_t i=0;i<r.frames.size();++i) c.values[3*i]=i<5?starts[i]:40.;
    }
    Study::SpanChannels series;
    Study::Snapshot switching;
    const bool changes=Study::readSpanChannels(fake,1,series,error) && Study::captureSpan(fake,doc,1,series,"all",switching,error);
    test("识别逐帧控制段变化",changes && switching.spanFrames[1].index==1 && switching.spanFrames[2].index==0 &&
        switching.peak==4 && switching.spanFrames[4].index==1 && switching.spanFrames[4].directMm>99.,error);
    const auto negative=[&](RigidResult bad,const QString& label) {
        Study::SpanChannels damaged;
        const bool accepted=Study::readSpanChannels(bad,1,damaged,error);
        test(label,!accepted && !error.isEmpty() && damaged.spans.empty(),error);
    };
    for (int i=0;i<12;++i) {
        auto bad=r;
        for (auto& c:bad.channels) {
            if (c.variable=="ReferenceLength") {
                if (i==0) c.variable="Absent";
                if (i==1) c.values.back()+=3.;
                if (i==2) c.unit="m";
                if (i==3) c.values.pop_back();
            }
            if (c.variable=="MaterialStation_2") {
                if (i==4) c.variable="Absent2";
                if (i==5) c.values.assign(r.frames.size(),100.);
                if (i==6) c.values[0]=std::numeric_limits<double>::quiet_NaN();
                if (i==7) c.variable="MaterialStation_02";
            }
            if (c.variable=="ClampPoint_2") {
                if (i==8) c.values.pop_back();
                if (i==9) c.variable="Absent3";
                if (i==10) c.components=1;
                if (i==11) c.values[2]=std::numeric_limits<double>::infinity();
            }
        }
        negative(std::move(bad),"拒绝损坏的区段快照 "+QString::number(i+1));
    }
    auto bad=r;
    const auto* duplicate=Study::column(r,1,"ClampPoint_2");
    require(duplicate!=nullptr,"缺少中夹记录");
    bad.channels.push_back(*duplicate);
    negative(std::move(bad),"拒绝重复的中夹位置");
    auto free=r;
    auto& list=free.channels;
    list.erase(std::remove_if(list.begin(),list.end(),[](const auto& c) {
        return c.variable=="ClampPointI" || c.variable=="ClampPointJ";
    }),list.end());
    negative(std::move(free),"只有一个固定材料点不虚设区段");
}
} // namespace cable_span_tests
