#pragma once
#pragma execution_character_set("utf-8")
#include "MotionCore/Engine/NativeMotionLoadExport.h"
#include "MotionCore/Engine/NativeMotionSolver.h"

#include "MotionCore/Engine/NativeSurfaceIndex.h"
#include <QFile>
#include <QDir>
#include "MotionCore/Engine/NativeChannelCsv.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>

// 两版共用手算基准。只构造结果通道，避免把求解器的误差当作导出误差。
namespace MxLoadRegression {
using namespace MotionOcc;
using V3=MotionOcc::Vector3d;
using Frames=std::array<V3,3>;

inline QByteArray bytes(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly)?file.readAll():QByteArray();
}
inline bool close(double a,double b) { return std::abs(a-b)<1.e-9; }

struct Sample {
    NativeMotionInput in;
    RigidResult r;
    Sample() {
        in.scenario.id=7;
        in.scenario.name=QStringLiteral("载荷, \"校核\"");
        r.scenarioId=7;
        r.runId="loads-3";
        row("bodies",{{"id",1},{"name","连接件"}});
        row("bodies",{{"id",2},{"name","机架"}});
        row("joints",{{"id",0},{"name","载荷, \"主\""},{"actionBodyId",1},{"baseBodyId",2}});
        row("joints",{{"id",1},{"name","支承 B"},{"actionBodyId",2},{"baseBodyId",1}});
        PreparedBody b;
        b.body.id=1;
        b.properties.centerMm={100.,50.,0.};
        in.bodies.push_back(b);
        const double h=std::sqrt(.5);
        for (int i=0;i<3;++i) {
            RigidFrame frame;
            frame.seconds=.125*i;
            BodyState state;
            state.bodyId=1;
            state.positionMm=i?V3{300,50,0}:V3{100,50,0};
            state.rotation=i?Quaterniond{h,0,0,h}:Quaterniond{1,0,0,0};
            frame.bodies.push_back(state);
            r.frames.push_back(frame);
        }
        for (int k:{0,1}) {
            for (const auto name:{"Position","PositionJ"})
                add("joints",k,name,"mm",{V3{120,50,0},V3{300,70,0},V3{300,70,0}});
        }
        add("joints",0,"ReactionForce","N",{V3{-10,0,0},V3{-7,0,0},V3{}});
        add("joints",0,"ReactionTorque","N·mm",{V3{},V3{0,0,-3500},V3{0,0,-5000}});
        add("joints",1,"ReactionForce","N",{V3{},V3{1,0,0},V3{11,0,0}});
        add("joints",1,"ReactionTorque","N·mm",{});
    }
    void row(const QString& collection,const QJsonObject& value) {
        auto data=in.document.root.value("motionData").toObject();
        auto list=data[collection].toArray();
        list.push_back(value);
        data[collection]=list;
        in.document.root["motionData"]=data;
    }
    void add(const QString& c,int id,const QString& name,const QString& unit,const Frames& f) {
        ResultChannel ch{c,id,name,unit,3,{}};
        for(const auto& v:f) ch.values.insert(ch.values.end(),v.begin(),v.end());
        r.channels.push_back(std::move(ch));
    }
    void change(int id,QString variable,const Frames& f) {
        for(auto& ch:r.channels) if(ch.sourceType=="joints" && ch.sourceId==id && ch.variable==variable) {
            ch.values.clear();
            for (const auto& v:f) ch.values.insert(ch.values.end(),v.begin(),v.end());
        }
    }
};

template<class Test> void check(const QDir& out,Test report) {
    const auto test=[&](const QString& item,bool ok,const QString& info) {report(item,ok,info);};
    Sample s;
    QString e;
    NativeLoadPreview v;
    std::vector<NativeLoadRequest> sources{{{"joints",0},NativeLoadEnd::I,501},{{"joints",1},NativeLoadEnd::J,502}};
    NativeLoadExportOptions o;
    o.name=s.in.scenario.name;
    const auto preview=[&] {return previewNativeLoadBatch(s.in,s.r,sources,o,v,e);};
    test("提取合力峰，另一支承保持同时刻",preview() && v.frames==std::vector<std::size_t>{0} &&
         v.samples.size()==2 && v.samples[0].forceN[0]==10 && v.samples[1].forceN[0]==0,e);
    o.peak=NativeLoadPeak::Moment;
    test("提取合力矩峰，与合力峰分开",preview() && v.frameIndex==2 && v.samples[0].torqueNmm[2]==5000 &&
         v.samples[1].forceN[0]==11 && v.samples[1].seconds==.25,e);
    o.peak=NativeLoadPeak::Force;
    o.peakSource=1;
    test("更改参考源后所有载荷保持同步",preview() && v.frameIndex==2 &&
         v.samples[0].forceN[0]==0 && v.samples[1].forceN[0]==11,e);
    o.components={{false,false,false,false,false,true}};
    test("合力选峰须有力分量",!preview() && v.samples.empty() && !e.isEmpty(),e);
    o.peakSource=0;
    o.peak=NativeLoadPeak::Auto;
    o.scale=-.5;
    test("仅力矩自动选峰并保留缩放方向",preview() && v.frameIndex==2 &&
         v.peak==NativeLoadPeak::Moment && v.samples[0].torqueNmm[2]==-2500,e);
    o.components={{true,true,true,true,true,true}};
    o.scale=1.;
    o.frames=NativeLoadFrames::All;
    o.frameIndex=1;
    test("全部帧预览定位和实际时间",preview() && v.frameIndex==1 && v.frames.size()==3 &&
         v.samples[0].seconds==.125 && v.samples[0].torqueNmm[2]==3500,e);
    for (auto fmt:{NativeLoadFormat::Csv,NativeLoadFormat::AbaqusInp,NativeLoadFormat::AnsysCdb,
                   NativeLoadFormat::NastranBdf,NativeLoadFormat::BulkInclude,NativeLoadFormat::MxSimMx}) {
        o.format=fmt;
        QString ext;
        switch (fmt) {
        case NativeLoadFormat::Csv: ext="csv"; break;
        case NativeLoadFormat::AbaqusInp: ext="inp"; break;
        case NativeLoadFormat::NastranBdf: ext="bdf"; break;
        case NativeLoadFormat::BulkInclude: ext="pch"; break;
        case NativeLoadFormat::AnsysCdb: ext="cdb"; break;
        case NativeLoadFormat::MxSimMx: ext="mx"; break;
        }
        const auto file=out.filePath("load-transfer."+ext);
        bool ok=exportNativeLoadBatch(file,s.in,s.r,sources,o,e);
        auto text=bytes(file);
        ok=ok && !text.isEmpty();
        if (ext=="csv") ok=ok && text.count('\n')==7 && text.contains("\"载荷, \"\"主\"\"\"") &&
            text.contains("1,0.125,501,I,300,70,0,7,0,0,0,0,3500") && text.contains("2,0.25,502,J");
        if (ext=="inp") ok=ok && text.count("*STEP,")==3 && text.count("*END STEP")==3 &&
            text.count("*CLOAD, OP=NEW")==3 && text.count("501, 1, ")==3 && text.contains("502, 1, 11");
        if (ext=="cdb") ok=ok && text.count("LSWRITE,")==3 && text.count("F,501,FX,")==3 &&
            text.contains("F,502,FX,11") && text.contains("F,501,MZ,3500");
        if (ext=="bdf") ok=ok && text.contains("CEND") && text.count("SUBCASE ")==3 && text.contains("LOAD = 3") &&
            text.contains("BEGIN BULK") && text.contains("ENDDATA");
        if (ext=="pch") ok=ok && !text.contains("CEND") && !text.contains("BEGIN BULK") && !text.contains("ENDDATA");
        if (ext=="bdf" || ext=="pch") ok=ok && text.contains("FORCE,1,501,0,1.0,10.") &&
            text.contains("MOMENT,2,501,0,1.0,0.,0.,3500.") && text.contains("FORCE,3,502,0,1.0,11.") &&
            !text.contains("FORCE,3,501") && !text.contains("MOMENT,3,502");
        if (ext=="mx") ok=ok && text.count("*subcase,")==3 && text.count("*nodalload,")==6 &&
            text.contains("502, 1, 11") && text.contains("501, 6, 3500");
        test("同步两源三个时刻 "+ext,ok,e);
        auto bad=s.r;
        bad.channels.back().values.pop_back();
        test("缺一帧时保留原文件 "+ext,!exportNativeLoadBatch(file,s.in,bad,sources,o,e) &&
             !e.isEmpty() && bytes(file)==text,e);
    }
    {
        auto zero=o;
        zero.format=NativeLoadFormat::NastranBdf;
        zero.scale=0;
        const auto path=out.filePath("load-zero.bdf");
        test("全零载荷集保留有效非零方向及零倍率",exportNativeLoadBatch(path,s.in,s.r,sources,zero,e) &&
             bytes(path).count(",0,0.0,1.,0.,0.")==3,e);
    }
    sources.back().nodeId=501;
    test("多个载荷源禁止无意覆盖同一节点",!preview() && e.contains("重复"),e);
    sources.back().nodeId=502;
    sources.push_back(sources.front());
    test("同一源同一端禁止重复勾选",!preview() && e.contains("重复"),e);
    sources.pop_back();
    o.format=NativeLoadFormat::Csv;
    o.frames=NativeLoadFrames::Specified;
    o.frameIndex=3;
    test("拒绝超出末帧的编号",!preview() && v.samples.empty(),e);
    o.frameIndex=1;
    o.useTargetPoint=true;
    o.targetPointMm={103.,50.,0.};
    o.targetBodyId=1;
    o.components={{false,false,false,false,false,true}};
    test("随体换点后才筛选分量",preview() && close(v.samples[0].pointMm[0],300) &&
         close(v.samples[0].pointMm[1],53) && close(v.samples[0].torqueNmm[2],3381) &&
         close(v.samples[1].torqueNmm[2],-17) && v.samples[1].forceN[0]==0,e);
    o.targetBodyId=-1;
    test("固定目标点复核",preview() && close(v.samples[0].torqueNmm[2],3360) &&
         close(v.samples[1].torqueNmm[2],-20),e);
    s.r.frames[2].seconds=.125;
    test("重复时刻拒绝",!preview() && !e.isEmpty(),e);
    s.r.frames[2].seconds=.25;
    s.r.scenarioId=8;
    test("输入和结果方案不一致",!preview() && !e.isEmpty(),e);
    s.r.scenarioId=7;
    s.r.channels[0].unit="m";
    test("安装点单位不符",!preview() && !e.isEmpty(),e);
    s.r.channels[0].unit="mm";
    s.r.channels.push_back(s.r.channels.back());
    test("重复载荷通道拒绝",!preview() && !e.isEmpty(),e);
    s.r.channels.pop_back();

    {
        auto channelData=s.r;
        auto& ch=channelData.channels.front();
        ch.variable="含引号和,逗号\"";
        ch.values.pop_back();
        ch.values[0]=std::numeric_limits<double>::quiet_NaN();
        const auto path=out.filePath("all-channels.csv");
        std::size_t blanks=0;
        const bool written=exportChannelHistoryCsv(path,channelData,blanks,e);
        const auto text=bytes(path);
        const auto lines=text.split('\n');
        test("通道缺失值留空，零值如实保留",written && blanks==2 && lines.size()==5 &&
             lines[0].contains("逗号\"\"_X(mm)\"") && lines[1].startsWith("0,,50,0,") &&
             lines[3].startsWith("0.25,300,70,,"),e);
        channelData.channels.push_back(ch);
        test("同名通道不能覆盖原文件",!exportChannelHistoryCsv(path,channelData,blanks,e) && bytes(path)==text,e);
        channelData.channels.pop_back();
        channelData.frames[2].seconds=-1.;
        test("倒退的时刻禁止写出",!exportChannelHistoryCsv(path,channelData,blanks,e) && bytes(path)==text,e);
    }
    // 独立端部不能靠字符串包含或取反推导。故意令两端不共点，另给不同力偶。
    s.row("springs",{{"id",3},{"name","拉压弹簧"},{"bodyIId",1},{"bodyJId",2}});
    s.row("threePointForces",{{"id",4},{"name","侧推"},{"bodyIId",1}});
    s.row("vectorForces",{{"id",5},{"name","气动力"},{"bodyId",1},{"loadType","Aerodynamic"}});
    s.row("contacts",{{"id",6},{"name","碰撞"}});
    s.row("pulleyCables",{{"id",7},{"name","牵引索"},{"bodyIId",1},{"bodyJId",-1},
            {"pulleys",QJsonArray{QJsonObject{{"bodyId",1}}}}});
    s.row("flexibleCables",{{"id",8},{"name","线束"},{"endConditionI","Free"},{"endConditionJ","Clamped"},
            {"routeMode","Waypoints"},{"waypoints",QJsonArray{QJsonObject{{"clampMode","Free"}},
            QJsonObject{{"clampMode","Clamped"},{"bodyId",1}}}}});
    const auto vec=[&](QString collection,int id,QString key,QString unit,V3 x){
        s.add(collection,id,key,unit,{V3{},x,V3{}});
    };
    const auto field=[&](QString key,QString unit,V3 x){vec("springs",3,key,unit,x);};
    field("PointI","mm",{2,3,4});
    field("PointJ","mm",{4,5,6});
    field("ForceI","N",{7,8,9});
    field("ForceJ","N",{-7,-8,-9});
    field("TorqueI","N·mm",{0,0,123});
    field("TorqueJ","N·mm",{0,0,-125});
    vec("threePointForces",4,"PointJ","mm",{1,0,0});
    vec("threePointForces",4,"ForceJ","N",{0,10,0});
    vec("threePointForces",4,"TorqueJ","N·mm",{});
    vec("vectorForces",5,"PointI","mm",{300,70,0});
    vec("vectorForces",5,"ForceI","N",{-10,0,0});
    vec("vectorForces",5,"MomentCM","N·mm",{0,0,200});
    vec("contacts",6,"ContactForce","N",{1,2,3});
    vec("pulleyCables",7,"AnchorPointI","mm",{50,0,0});
    vec("pulleyCables",7,"AnchorForceI","N",{0,1,0});
    vec("pulleyCables",7,"PulleyCenter_1","mm",{12,13,14});
    vec("pulleyCables",7,"PulleyReaction_1","N",{4,6,0});
    vec("pulleyCables",7,"PulleyMoment_1","N·mm",{0,0,-1.5});
    vec("flexibleCables",8,"ClampForceI","N",{});
    vec("flexibleCables",8,"ClampForce_2","N",{4,5,7});
    vec("flexibleCables",8,"ClampTorque_2","N·mm",{0,6,0});
    vec("flexibleCables",8,"ClampPoint_2","mm",{72,65,0});
    o={};o.frames=NativeLoadFrames::Specified;o.frameIndex=1;
    sources={{{"springs",3},NativeLoadEnd::I,801},{{"springs",3},NativeLoadEnd::J,802},
            {{"threePointForces",4},NativeLoadEnd::J,803},{{"vectorForces",5},NativeLoadEnd::I,804},
            {{"pulleyCables",7},NativeLoadEnd::I,805},{{"pulleyCables",7,1},NativeLoadEnd::I,806},
            {{"flexibleCables",8,2},NativeLoadEnd::I,807}};
    test("端部点力和独立力偶逐帧读取",preview() && v.samples.size()==7 &&
         v.samples[0].pointMm[0]==2 && v.samples[1].pointMm[0]==4 && v.samples[0].forceN[2]==9 &&
         v.samples[0].torqueNmm[2]==123 && v.samples[1].torqueNmm[2]==-125 &&
         v.samples[2].forceN[1]==10 && v.samples[3].torqueNmm[2]==0,e);
    test("锚点、滑轮与线束夹具的实际位置",v.samples.size()==7 && v.samples[4].pointMm[0]==50 &&
         v.samples[5].pointMm[1]==13 && v.samples[5].torqueNmm[2]==-1.5 &&
         v.samples[6].pointMm[0]==72 && v.samples[6].forceN[2]==7,e);
    o.useTargetPoint=true;o.targetPointMm={300,50,0};
    test("气动力不重复计质心力臂",preview() && close(v.samples[3].torqueNmm[2],200),e);
    o.targetPointMm={0,0,0};
    test("中心矩与夹具矩换点",preview() && close(v.samples[5].torqueNmm[2],18.5) &&
         close(v.samples[6].torqueNmm[1],-498),e);
    test("保存含七个受载端的单帧",exportNativeLoadBatch(out.filePath("load-ends.csv"),s.in,s.r,sources,o,e),e);
    const auto choices=nativeLoadChoices(s.in,s.r);
    bool three=false,wheel=false,clamp=false;
    for (const auto& c:choices) if (c.unavailable.isEmpty()) {
        if (c.source.id==4) three=c.endI.isEmpty() && c.endJ.contains("连接件");
        if (c.source.id==7 && c.source.station==1) wheel=c.endI.contains("连接件");
        if (c.source.id==8 && c.source.station==2) clamp=c.endI.contains("连接件");
    }
    test("候选端与安装体一致",three && wheel && clamp,e);
    sources={{{"contacts",6},NativeLoadEnd::I,1}};
    test("接触区间峰值不能冒充同步六分量",!preview() && e.contains("接触"),e);
    sources={{{"threePointForces",4},NativeLoadEnd::I,1}};
    test("拒绝三点力空端",!preview(),e);
    sources={{{"vectorForces",5},NativeLoadEnd::J,1}};
    test("拒绝单体载荷虚构反力",!preview(),e);
    sources={{{"flexibleCables",8},NativeLoadEnd::I,1}};
    test("自由端不能当成夹具",!preview(),e);
    sources={{{"flexibleCables",8,2},NativeLoadEnd::I,1}};
    s.r.channels.pop_back();
    test("旧归档缺夹具作用点不猜测",!preview(),e);

    // 构件在第二帧逆时针旋转 90°。关于原点 Mz=120×10+7，关于初始质心 Mz=20×10+7。
    Sample c;
    c.change(0,"ReactionForce",{V3{},V3{10,0,0},V3{}});
    c.change(0,"ReactionTorque",{V3{},V3{0,0,-7},V3{}});
    NativeLoadCaseOptions cases;
    cases.analysisBodyId=1;cases.jointIds={0};cases.peaksPerSignal=1;
    QJsonObject document;
    const auto generate=[&] {return buildNativeLoadCases(c.in,c.r,cases,document,e);};
    const auto caseFrame=[&](int id) {return document["cases"].toArray().at(id).toObject().value("frameIndex").toInt(-1);};
    test("构件初始姿态选峰",generate() && document["cases"].toArray().size()==1 && caseFrame(0)==1,e);
    const auto file=out.filePath("load-initial.mx");
    bool ok=exportNativeLoadCasesMx(file,c.in,c.r,cases,9401,e);
    auto mx=bytes(file);
    const auto val=[&](int d,double expected){
        const QByteArray prefix="9401, "+QByteArray::number(d)+", ";
        for (const auto& line:mx.split('\n')) if (line.startsWith(prefix))
            return close(line.mid(prefix.size()).toDouble(),expected);
        return false;
    };
    test("结构参考节点保留非零铰点和力偶",ok && mx.contains("9401, 120, 50, 0") && val(2,10.) && val(6,7.),e);
    c.change(0,"Position",{V3{120,50,0},V3{300,72,0},V3{300,70,0}});
    c.change(0,"PositionJ",{V3{120,50,0},V3{300,72,0},V3{300,70,0}});
    ok=exportNativeLoadCasesMx(out.filePath("load-lever.mx"),c.in,c.r,cases,9401,e);
    mx=bytes(out.filePath("load-lever.mx"));
    test("铰点移动 2 mm，参考节点力矩补偿 20 N·mm",ok && val(6,27.),e);
    cases.jointIds={0,1};cases.synchronized=true;
    test("拒绝参考节点编号溢出",!exportNativeLoadCasesMx(file,c.in,c.r,cases,2147483647,e) &&
         bytes(file).contains("9401, 120, 50, 0"),e);
    // 构件工况往返。两个连接点在不同帧达峰，首个连接点在峰值时偏移 2 mm。
    cases.includeBoundaryPeaks=true;
    const auto ij=out.filePath("load-document.json"),iw=out.filePath("load-document.inp");
    test("构件首帧姿态附带单位和来源",generate() && validateNativeCaseDocument(document,e) &&
         saveNativeCaseDocument(ij,document,e),e);
    const auto saved=QJsonDocument::fromJson(bytes(ij)).object();
    NativeCaseMapping map;
    map.firstNode=9401;map.format=NativeLoadFormat::AbaqusInp;
    map.targets={{0,{"RING_A","RING_B"}},{1,{"PIN_C"}}};
    auto writeInp=[&] {return exportNativeCaseDocument(iw,saved,map,e);};
    const int n=saved["cases"].toArray().size();
    if (n<2 || saved["cases"].toArray().first().toObject()["loads"].toArray().size()!=2) {
        test("两时刻同步载荷源不足",false,e);return;
    }
    ok=writeInp();
    const auto ref=bytes(iw);
    test("参考节点分布耦合多面与同步载荷",ok && n>=2 &&
         ref.contains("*SURFACE, NAME=MX_LOAD_UNION_9401, COMBINE=UNION\nRING_A\nRING_B\n") &&
         ref.contains("REF NODE=9401, SURFACE=MX_LOAD_UNION_9401") && ref.contains("REF NODE=9402, SURFACE=PIN_C") &&
         ref.count("*DISTRIBUTING\n1, 6")==2 && ref.count("*CLOAD, OP=NEW")==n &&
         ref.count("9401, 6, ")==n && ref.count("9402, 6, ")==n && ref.contains("9401, 6, 27"),e);
    // 老结构工作台只读取铰点级位置。新版发送前已换矩，旧格式回读需要补一次，不得漏算或重复。
    {
        auto old=saved;
        auto oldInfo=old["info"].toObject();
        auto source=oldInfo["source"].toObject();
        source.remove("momentReference");
        oldInfo["source"]=source;old["info"]=oldInfo;
        auto frames=old["cases"].toArray();
        bool found=false;
        for (int k=0;k<frames.size();++k) {
            auto item=frames[k].toObject();
            if (item["frameIndex"].toInt()!=1) continue;
            auto values=item["loads"].toArray();
            auto load=values.first().toObject();auto vector=load["components"].toObject();
            auto point=load["sourceActionPoint"].toArray(),moment=load["sourceTorqueNmm"].toArray();
            found=point.size()==3 && moment.size()==3 && close(point.at(0).toDouble(),122.) &&
                close(moment.at(2).toDouble(),7.) && close(vector["TZ"].toDouble(),27.) &&
                load["actionPoint"]==saved["joints"].toArray().first().toObject()["actionPoint"];
            if (!found) break;
            load["actionPoint"]=point;
            for (int axis=0;axis<3;++axis) vector[QString("T")+QString("XYZ").at(axis)]=moment.at(axis);
            load["components"]=vector;
            load.remove("sourceActionPoint");load.remove("sourceTorqueNmm");
            values[0]=load;item["loads"]=values;frames[k]=item;
        }
        old["cases"]=frames;
        test("旧接收端仅按固定参考点读入时力矩已补偿",found,e);
        const auto prev=out.filePath("load-previous.inp");
        const bool oldOk=exportNativeCaseDocument(prev,old,map,e);
        test("旧文件移动作用点回读只补一次力臂",found && oldOk && bytes(prev)==ref,e);
        bool normalized=normalizeNativeCaseDocument(old,e);
        const auto once=old;
        test("接收端规范化后读写保留力矩，重复加载不变",
            normalized && old["cases"]==saved["cases"] && normalizeNativeCaseDocument(old,e) &&
            once==old && exportNativeCaseDocument(prev,old,map,e) && bytes(prev)==ref,e);
    }
    map.targets[0].surfaces.clear();
    test("不能凭空指定承载面",!writeInp() && bytes(iw)==ref,e);
    map.targets[0].surfaces=QStringList{"pin_c"};
    test("面名大小写不区分，不得重复承载",!writeInp() && bytes(iw)==ref,e);
    map.targets[0].surfaces=QStringList{"B\n*INCLUDE"};
    test("拒绝非法结构面名",!writeInp() && bytes(iw)==ref,e);
    map.targets.erase(map.targets.begin());
    map.firstNode=1000000000;
    test("分布耦合节点上限九位",!writeInp() && bytes(iw)==ref,e);
    map.firstNode=235;
    map.format=NativeLoadFormat::MxSimMx;
    const auto picked=out.filePath("load-picked.mx");
    test("节点工况不能丢弃面映射",!exportNativeCaseDocument(picked,saved,map,e),e);
    map.targets.front().surfaces.clear();
    test("仅导出文件中已选的第二个运动副",exportNativeCaseDocument(picked,saved,map,e) &&
         bytes(picked).contains("235, 120, 50, 0") && bytes(picked).contains("_J1_F") && !bytes(picked).contains("_J0_"),e);
    NativeSurfaceIndex catalog;
    const auto receiver=out.filePath("load-receiver.inp");
    const auto indexCase=[&](QByteArray rows) {
        QFile file(receiver);
        if (!file.open(QIODevice::WriteOnly|QIODevice::Truncate)) return false;
        if (file.write(rows)!=rows.size()) return false;
        file.close();
        return indexNativeSurfaceModel(receiver,catalog,e);
    };
    const QByteArray model="** mm\n*Node\n9050,0,0,0\n100,10,0,0\n9101,0,10,0\n450,0,0,10\n"
        "*Element, type=C3D4\n1,9050,100,9101,450\n*Surface, Name=RING_A\n1, S1\n"
        "*Surface, TYPE=ELEMENT,\n NAME=Ring_B\n1,S2\n*Surface,NAME=PIN_C\n1,S3\n"
        "*Surface, type=NODE, name=NodeSet\n9050,\n";
    test("接收模型只列出显式单元面",indexCase(model) && catalog.surfaces.size()==3 &&
        catalog.surfaces.contains("RING_B") && catalog.upToDate() && catalog.largestNode==9101 &&
        catalog.conflict(9050) && !catalog.conflict(900001),e);
    test("多级装配局部编号不冒充全局节点",!indexCase("*PART, NAME=PART_A\n"+model) && catalog.surfaces.isEmpty(),e);
    test("外部文件需先展开",!indexCase(model+"*INCLUDE, INPUT=foo.inp\n"),e);
    test("重复节点拦截",!indexCase(model+"*NODE\n9101,0,0,0\n"),e);
    test("重复面名拦截",!indexCase(model+"*SURFACE,NAME=pin_c\n1,S4\n"),e);
    test("重新读取完整结构网格",indexCase(model),e);
    auto checkFile=[&](QJsonObject bad){
        return !validateNativeCaseDocument(bad,e) && !exportNativeCaseDocument(iw,bad,map,e) && bytes(iw)==ref;};
    auto bad=saved;
    auto info=bad["info"].toObject();
    info["format"]="Other";bad["info"]=info;
    test("拒绝仅有 cases 的异种文件",checkFile(bad),e);
    info=saved["info"].toObject();
    info["unitSystem"]=QJsonObject{{"force","kN"}};bad["info"]=info;
    test("单位不明不按牛顿直接写入",checkFile(bad),e);
    bad=saved;
    auto steps=bad["cases"].toArray();
    auto step=steps.first().toObject();
    auto loads=step["loads"].toArray();
    auto first=loads.first().toObject();
    auto malformed=[&](QJsonObject load) {
        loads[0]=load;step["loads"]=loads;steps[0]=step;bad["cases"]=steps;return checkFile(bad);
    };
    auto alt=first;alt["end"]="J";
    test("拒绝受力端与构件冲突",malformed(alt),e);
    alt=first;alt["actionPoint"]=QJsonArray{1.,2.};
    test("作用点缺分量不补零",malformed(alt),e);
    alt=first;alt["actionPoint"]=QJsonArray{143.,0.,50.};
    test("固定参考点与工况作用点冲突时拒绝再次移矩",malformed(alt),e);
    const auto backup=bad;
    test("解析失败不覆盖原数据",!normalizeNativeCaseDocument(bad,e) && bad==backup,e);
    alt=first;
    auto comp=alt["components"].toObject();comp.remove("TZ");alt["components"]=comp;
    test("缺少扭矩不补零",malformed(alt),e);
    loads[0]=first;loads.removeAt(1);step["loads"]=loads;steps[0]=step;bad["cases"]=steps;
    test("拒绝缺少同步源的时刻",checkFile(bad),e);
    steps=saved["cases"].toArray();steps.append(steps.first());bad["cases"]=steps;
    test("拒绝工况时间回退",checkFile(bad),e);
    cases.includeBoundaryPeaks=false;
    cases.jointIds={1};
    test("严格内部极值不替换为其他运动副",!generate() && e.contains("极值"),e);
    cases.includeBoundaryPeaks=true;
    test("单调载荷选择末帧",generate() && caseFrame(0)==2,e);
    c.change(1,"ReactionForce",{V3{1,0,0},V3{0,8,0},V3{0,8,0}});
    test("平台峰选择首次达到时刻",generate() && caseFrame(0)==1,e);
    c.change(1,"ReactionForce",{V3{1,0,0},V3{0,1,0},V3{0,1,0}});
    test("恒载只保留首次出现",generate() && document["cases"].toArray().size()==1 && caseFrame(0)==0,e);
    c.change(1,"ReactionForce",{});
    test("全零通道不给出虚假峰值",!generate() && e.contains("零"),e);
    c.change(1,"ReactionForce",{V3{1,0,0},V3{1,0,0},V3{1,0,0}});
    c.r.frames[2].bodies.front().rotation={1,0,0,0};
    cases.includeBoundaryPeaks=false;
    test("世界力恒定仍能找到构件局部极值",generate() && caseFrame(0)==1,e);
    {
        Sample slide;
        for (int k=0;k<3;++k) {
            auto& pose=slide.r.frames[k].bodies.front();
            pose.rotation={1,0,0,0};
            pose.positionMm={100.-2.*k,50,0};
        }
        slide.change(0,"Position",{V3{100,50,0},V3{98,50,0},V3{96,50,0}});
        slide.change(0,"PositionJ",{V3{100,50,0},V3{100,50,0},V3{100,50,0}});
        slide.change(0,"ReactionForce",{V3{0,0,-2},V3{0,0,-2},V3{0,0,-2}});
        slide.change(0,"ReactionTorque",{V3{},V3{0,-4.+4.e-15,0},V3{0,-8.,0}});
        NativeLoadCaseOptions selection;
        selection.analysisBodyId=1;selection.jointIds={0};selection.includeBoundaryPeaks=true;
        const auto pick=[&] {return buildNativeLoadCases(slide.in,slide.r,selection,document,e);};
        test("恒力与力臂抵消的舍入尾差不参与选峰",pick() && document["cases"].toArray().size()==1 &&
             caseFrame(0)==0,e);
        std::vector<NativeLoadSample> raw;
        test("原始通道保留抵消后的微小残差",nativeLoadSeries(slide.in,slide.r,{"joints",0},NativeLoadEnd::I,raw,e)
             && raw.size()==3 && std::abs(raw[1].torqueNmm[1])>0. && std::abs(raw[1].torqueNmm[1])<1.e-13,e);
        slide.change(0,"ReactionTorque",{V3{},V3{0,-4.+1.e-8,0},V3{0,-8.,0}});
        test("抵消后仍能提取独立微小峰",pick() && document["cases"].toArray().size()==2 && caseFrame(1)==1,e);
        slide.change(0,"ReactionForce",{});
        slide.change(0,"ReactionTorque",{V3{},V3{0,-4.e-15,0},V3{}});
        test("独立微小纯力偶不按绝对阈值抹除",pick() && document["cases"].toArray().size()==1 && caseFrame(0)==1,e);
    }
}
} // namespace MxLoadRegression
