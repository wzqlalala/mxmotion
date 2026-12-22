#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableClearance.h"
#include "NativeCableComparison.h"
#include "NativeCableReview.h"
#include <QJsonDocument>
#include <QSaveFile>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MotionOcc::CableStudy {
namespace Gap = CableClearance;
namespace Compare = CableComparison;

inline const ResultChannel* column(const RigidResult& r,int id,const QString& key) {
    const ResultChannel* found=nullptr;
    for (const auto& c:r.channels) {
        if (c.sourceType!="flexibleCables" || c.sourceId!=id || c.variable!=key) continue;
        if (found || c.components<1 || c.values.size()!=r.frames.size()*size_t(c.components)) return nullptr;
        found=&c;
    }
    return found;
}
inline QString name(const NativeMotionDocument& doc,int id) {
    auto n=doc.entity("flexibleCables",id)["name"].toString().trimmed();
    return n.isEmpty()?QString("线缆 %1").arg(id):n;
}
inline QString number(double n) { return QString::number(n,'g',17); }
inline QString quoted(QString s) {
    s.replace('\r',' ').replace('\n',' ');
    if (!s.trimmed().isEmpty() && QStringLiteral("=+-@").contains(s.trimmed().at(0))) s.prepend('\'');
    return '"'+s.replace('"',QStringLiteral("\"\""))+'"';
}
inline QStringList xyz(const Gap::Vec& v) {return {number(v[0]),number(v[1]),number(v[2])};}

// 只读结果通道。用户重新编辑过模型后，旧批次仍使用求解时的检查尺寸。
struct SectionSize {
    const ResultChannel* dimension=nullptr;
    const ResultChannel* visual=nullptr;
    bool flat=false;
    double mm() const {return dimension?dimension->values.front():0.;}
    double display() const {return visual?visual->values.front():mm();}
};
inline QString sectionSize(const RigidResult& r,int id,SectionSize& size,bool required=true) {
    size={};
    bool direct=false;
    for (const auto& c:r.channels) {
        if (c.sourceType!="flexibleCables" || c.sourceId!=id) continue;
        const bool vis=c.variable=="VisualDiameter";
        const bool specified=c.variable=="InspectionDiameter";
        const bool flat=c.variable=="SectionDiagonal";
        if (!vis && !specified && !flat && c.variable!="OuterDiameter") continue;
        auto& slot=vis?size.visual:size.dimension;
        if (slot || c.components!=1 || c.unit!="mm" || c.values.empty() || c.values.size()!=r.frames.size() ||
            !(c.values.front()>0.) || !std::isfinite(c.values.front()))
            return "截面尺寸重复、缺帧或单位无效，请重新求解。";
        slot=&c;
        if (!vis) {direct=specified;size.flat=flat;}
    }
    if (size.dimension && direct!=(size.visual!=nullptr))
        return "截面尺寸与显示直径记录不匹配，请重新求解。";
    if (required && !size.dimension)
        return size.visual?"请在截面与材料中填写检查外径后重新求解。":
            "旧结果缺少截面尺寸。请确认截面或检查外径后重新求解。";
    return {};
}

struct Path {
    int id=-1;
    QString name,run;
    bool circumscribed=false;
    Gap::Series frames;
    QByteArray identity;
    double visualMm=0.;
    bool specified() const {return visualMm>0. && diameter()>0.;}
    QString sizeNote() const {
        if (!specified()) return {};
        return QString("检查外径 %1 mm，显示直径 %2 mm").arg(diameter(),0,'g',8).arg(visualMm,0,'g',8);
    }
    double diameter() const {return frames.empty()?0.:2.*frames.front().radiusMm;}
};

// 优化与无图形环境直接使用求解节点。三轴任一项损坏时禁止改用外观网格补齐。
inline bool solverPath(const RigidResult& r,int id,Gap::Series& output,QString& error,bool requireDiameter=true) {
    output.clear();
    const auto fail=[&](const QString& s){error=s;return false;};
    if (id<0 || id>=10000 || r.frames.empty()) return fail("没有可用的线缆结果。");
    SectionSize size;
    error=sectionSize(r,id,size,requireDiameter);
    if (!error.isEmpty()) return false;
    std::array<const ResultChannel*,3> axes{};
    int count=0;
    for (const auto& c:r.channels) {
        if (c.sourceId!=id || c.sourceType!="cableNodes") continue;
        const int k=c.variable=="NodeX"?0:c.variable=="NodeY"?1:c.variable=="NodeZ"?2:-1;
        if (k<0) continue;
        if (axes[k] || c.unit!="mm" || c.components<2 || (count && c.components!=count) ||
            r.frames.size()>12000000/size_t(c.components) ||
            c.values.size()!=r.frames.size()*size_t(c.components))
            return fail("线缆节点坐标重复、缺帧或单位无效。");
        axes[k]=&c;
        count=c.components;
    }
    if (!axes[0] || !axes[1] || !axes[2]) return fail("缺少求解节点坐标，请重新求解。");
    Gap::Series frames;
    frames.reserve(r.frames.size());
    for (size_t f=0;f<r.frames.size();++f) {
        const double t=r.frames[f].seconds;
        if (!std::isfinite(t) || (f && t<=frames.back().seconds) ||
            (size.dimension && size.dimension->values[f]!=size.mm()) ||
            (size.visual && size.visual->values[f]!=size.display()))
            return fail(QString("第 %1 帧的时间或截面尺寸不一致。").arg(f+1));
        Gap::Frame frame{t,{},size.mm()*.5};
        frame.points.resize(size_t(count));
        for (int i=0;i<count;++i) for (int k=0;k<3;++k) {
            const double value=axes[k]->values[f*count+i];
            if (!std::isfinite(value)) return fail("求解节点坐标无效。");
            frame.points[i][k]=value;
        }
        frames.push_back(std::move(frame));
    }
    output=std::move(frames);
    return true;
}

// 旧结果按中心线节点存储截面环。显示直径仅用于验证网格，不参与净距计算。
inline bool readPath(const RigidResult& r,const NativeMotionDocument& doc,int id,
                     Path& path,QString& error,bool requireDiameter=true) {
    path={};
    error.clear();
    const auto fail=[&](const QString& s){error=s;return false;};
    if (id<0 || id>=10000 || r.frames.empty()) return fail("没有可用的线缆结果。");
    const bool hasNodes=std::any_of(r.channels.begin(),r.channels.end(),[id](const auto& c) {
        return c.sourceId==id && c.sourceType=="cableNodes";
    });
    Gap::Series native;
    if (hasNodes && !solverPath(r,id,native,error,requireDiameter)) return false;
    const RigidFlexResult* mesh=nullptr;
    for (const auto& m:r.flexBodies) if (m.bodyId==-10000-id) {
        if (mesh) return fail("同一线缆有多份截面网格。");
        mesh=&m;
    }
    if (!mesh && hasNodes) {
        SectionSize info;
        error=sectionSize(r,id,info,requireDiameter);
        if (!error.isEmpty()) return false;
        path={id,name(doc,id),r.runId,info.flat,std::move(native)};
        if (info.visual) path.visualMm=info.display();
        const auto cable=doc.entity("flexibleCables",id);
        const auto scenario=doc.entity("scenarios",r.scenarioId);
        path.identity=QJsonDocument(QJsonArray{doc.baseDirectory,r.scenarioId,scenario["name"],scenario["analysisType"],
            scenario["gravity"],id,path.name,cable["bodyIId"],cable["bodyJId"]}).toJson(QJsonDocument::Compact);
        return true;
    }
    if (!mesh || mesh->nodePositions.size()!=r.frames.size() || mesh->surfaceTriangles.size()<6)
        return fail("结果缺少逐帧截面位置，请重新求解。");
    const auto& tri=mesh->surfaceTriangles;
    const int sides=tri[5];
    const size_t size=mesh->referenceNodes.size();
    if ((sides!=4 && sides!=8 && sides!=16) || size<6+6*size_t(sides) ||
        (size-6)%(3*sides)!=0 || tri.size()!=2*(size-6))
        return fail("截面网格不完整或不支持。");
    const size_t count=(size-6)/(3*sides);
    if (count>size_t(std::numeric_limits<int>::max()/sides) || r.frames.size()>12000000/count)
        return fail("中心线数据过大，请缩短计算区间或减小输出密度。");
    for (size_t i=0;i<count-1;++i) for (int j=0;j<sides;++j) {
        const int a=int(i)*sides+j, b=int(i)*sides+(j+1)%sides;
        const int expected[]={a,b,b+sides,a,b+sides,a+sides};
        if (!std::equal(expected,expected+6,tri.begin()+6*size_t(a)))
            return fail("截面节点顺序不一致，无法还原中心线。");
    }
    const bool flat=sides==4;
    SectionSize sizeInfo;
    const QString problem=sectionSize(r,id,sizeInfo,requireDiameter);
    if (!problem.isEmpty()) return fail(problem);
    if ((sizeInfo.dimension || sizeInfo.visual) && sizeInfo.flat!=flat)
        return fail("求解截面类型与网格不匹配。");
    const double d=sizeInfo.mm();
    const double visible=sizeInfo.display();
    Path result{id,name(doc,id),r.runId,flat,{}};
    if (sizeInfo.visual) result.visualMm=visible;
    const auto cable=doc.entity("flexibleCables",id);
    const auto scenario=doc.entity("scenarios",r.scenarioId);
    result.identity=QJsonDocument(QJsonArray{doc.baseDirectory,r.scenarioId,scenario["name"],scenario["analysisType"],
        scenario["gravity"],id,result.name,cable["bodyIId"],cable["bodyJId"]}).toJson(QJsonDocument::Compact);
    result.frames.reserve(r.frames.size());
    double prev=-std::numeric_limits<double>::infinity();
    for (size_t f=0;f<r.frames.size();++f) {
        const auto& row=mesh->nodePositions[f];
        const double t=r.frames[f].seconds;
        if (!std::isfinite(t) || t<=prev || row.size()!=size || (sizeInfo.dimension && sizeInfo.dimension->values[f]!=d) ||
            (sizeInfo.visual && sizeInfo.visual->values[f]!=visible))
            return fail(QString("第 %1 帧的时间、节点数或截面尺寸不一致。").arg(f+1));
        prev=t;
        Gap::Frame frame{t,{},d*.5};
        frame.points.reserve(count);
        const auto get=[&](size_t i)->Gap::Vec {return {row[3*i],row[3*i+1],row[3*i+2]};};
        for (size_t i=0;i<count;++i) {
            const auto a=get(i*sides);
            const auto b=get(i*sides+sides/2);
            const auto center=Gap::detail::mix(a,b,.5);
            const auto mag=std::max({1.,std::abs(center[0]),std::abs(center[1]),std::abs(center[2])});
            const auto tol=std::max(1.e-7*std::max(1.,visible),64.*std::numeric_limits<double>::epsilon()*mag);
            const double radius=visible>0.?visible*.5:Gap::detail::norm(Gap::detail::sub(center,a));
            for (int j=0;j<sides/2;++j) {
                const auto v=get(i*sides+j);
                const auto w=get(i*sides+j+sides/2);
                const double dr=std::abs(Gap::detail::norm(Gap::detail::sub(v,center))-radius);
                const double dc=Gap::detail::norm(Gap::detail::sub(Gap::detail::mix(v,w,.5),center));
                if (!(dr<=tol && dc<=tol) || !std::isfinite(radius) || !(radius>0.))
                    return fail(QString("第 %1 帧的第 %2 个截面与求解尺寸不符。").arg(f+1).arg(i+1));
            }
            if (i==0 || i+1==count) {
                const auto cap=get(count*sides+(i==0?0:1));
                if (!(Gap::detail::norm(Gap::detail::sub(cap,center))<=tol)) return fail("端部位置与截面中心不一致。");
            }
            if (hasNodes && (native[f].points.size()!=count ||
                Gap::detail::norm(Gap::detail::sub(native[f].points[i],center))>tol))
                return fail("线缆求解节点与截面网格不一致。");
            frame.points.push_back(hasNodes?native[f].points[i]:center);
        }
        result.frames.push_back(std::move(frame));
    }
    path=std::move(result);
    return true;
}

struct Inspection {
    int a=-1,b=-1;
    QString firstName,secondName,run;
    bool circumscribed=false,complete=false;
    QString sizeA,sizeB;
    QString modelDescription() const {
        if (sizeA.isEmpty() && sizeB.isEmpty()) return {};
        QStringList labels;
        if (!sizeA.isEmpty()) labels<<"A "+sizeA;
        if (!sizeB.isEmpty()) labels<<"B "+sizeB;
        return labels.join(" / ");
    }
    Gap::Options options;
    Gap::SavedClearances<Gap::Witness> sampled;
    QByteArray keyA,keyB;
    double from=0.,to=0.;
    Gap::Result result;
    bool surface=false;
    int targetBody=-1,targetPart=-1;
    size_t triangleCount=0;
    QString targetBodyName;
    Gap::Vec baryMin{},baryFirst{};
    bool self() const {return !surface && a==b;}
    QString status() const {
        switch (result.status) {
        case Gap::Status::Clear: return "未达到阈值";
        case Gap::Status::Hit: return "达到阈值";
        case Gap::Status::NoPairs: return "无可比线段";
        case Gap::Status::Invalid: return "输入无效";
        default: return "未判定";
        }
    }
};
inline Inspection inspect(const Path& a,const Path& b,double threshold,bool complete) {
    const bool self=a.id==b.id;
    Inspection report;
    report.a=a.id;report.b=b.id;report.firstName=a.name;report.secondName=b.name;
    report.run=a.run;report.circumscribed=a.circumscribed || b.circumscribed;
    report.sizeA=a.sizeNote();
    if (!self) report.sizeB=b.sizeNote();
    report.complete=complete;
    report.keyA=a.identity;report.keyB=b.identity;
    if (!a.frames.empty()) {report.from=a.frames.front().seconds;report.to=a.frames.back().seconds;}
    if (a.run!=b.run) {report.result.reason="请选择同一次求解的线缆。";return report;}
    report.options.thresholdMm=threshold;
    report.options.gapToleranceMm=1.e-5;
    report.options.timeToleranceS=1.e-6;
    report.result=self?Gap::checkSelfAndSampleByStation(a.frames,report.sampled,report.options):
                       Gap::checkAndSample(a.frames,b.frames,report.sampled,report.options);
    return report;
}

// 两个点在截面外表面。轴线重合时法向不唯一，保留轴线点并在表中明确标记。
inline bool surfacePoints(const Gap::Witness& q,Gap::Vec& a,Gap::Vec& b) {
    a=q.pointA;b=q.pointB;
    const double d=Gap::detail::norm(Gap::detail::sub(a,b));
    if (!(d>1.e-12)) return false;
    a=Gap::detail::mix(q.pointA,q.pointB,q.radiusA/d);
    b=Gap::detail::mix(q.pointB,q.pointA,q.radiusB/d);
    return true;
}

class TableWriter {
    QSaveFile file;
    QString& problem;
public:
    explicit TableWriter(const QString& path,QString& error):file(path),problem(error){problem.clear();}
    bool start(const QString& titles) {
        if (!file.open(QIODevice::WriteOnly)) {problem=file.errorString();return false;}
        return write(QByteArray("\xEF\xBB\xBF",3)+titles.toUtf8()+"\r\n");
    }
    bool write(const QByteArray& row) {
        if (file.write(row)==row.size()) return true;
        problem=file.errorString();
        file.cancelWriting();
        return false;
    }
    bool row(const QStringList& cells) {return write(cells.join(',').toUtf8()+"\r\n");}
    bool finish() {
        if (file.commit()) return true;
        problem=file.errorString();
        return false;
    }
};

inline bool exportPath(const QString& file,const Path& data,QString& error) {
    if (data.frames.empty()) {error="没有中心线数据。";return false;}
    TableWriter out(file,error);
    if (!out.start("求解批次,线缆编号,线缆,帧,时间(s),节点,距首端折线长(mm),X(mm),Y(mm),Z(mm),截面尺寸来源,尺寸(mm)")) return false;
    const QString kind=data.diameter()<=0.?QStringLiteral("无"):
        data.specified()?QStringLiteral("指定检查外径"):data.circumscribed?QStringLiteral("截面对角线"):QStringLiteral("外径");
    const QString prefix=quoted(data.run)+","+QString::number(data.id)+","+quoted(data.name)+",";
    for (size_t i=0;i<data.frames.size();++i) {
        const auto& f=data.frames[i];
        const auto rowStart=prefix+QString::number(i+1)+","+number(f.seconds)+",";
        double station=0.;
        for (size_t j=0;j<f.points.size();++j) {
            if (j) station+=Gap::detail::norm(Gap::detail::sub(f.points[j],f.points[j-1]));
            if (!out.row({rowStart+QString::number(j+1),number(station),xyz(f.points[j]).join(','),kind,
                          f.radiusMm>0.?number(2*f.radiusMm):QString()})) return false;
        }
    }
    return out.finish();
}


inline bool gapComparable(const Inspection& a,const Inspection& b,QString& error) {
    error.clear();
    auto reject=[&](const QString& s){ error=s;return false; };
    if (a.run.isEmpty() || b.run.isEmpty()) return reject("缺少求解批次，请重新求解。");
    if (!a.complete || !b.complete || !a.result.minimumResolved || !b.result.minimumResolved ||
        !a.result.minimum.valid || !b.result.minimum.valid) return reject("只能比较完整求解且已收敛的最小净距。");
    if (a.surface!=b.surface) return reject("请选择与基准相同的检查内容。");
    if (a.surface && (a.keyB!=b.keyB || a.targetBody!=b.targetBody || a.targetPart!=b.targetPart))
        return reject("请选择与基准相同的运动体和零件。");
    if (a.keyA!=b.keyA || a.keyB!=b.keyB || a.a!=b.a || a.b!=b.b)
        return reject("请选择与基准相同的工况和线缆顺序。");
    if (a.from!=b.from || a.to!=b.to || a.options.thresholdMm!=b.options.thresholdMm ||
        a.circumscribed!=b.circumscribed || a.result.excludedMm!=b.result.excludedMm)
        return reject("时间、阈值或截面检查方式与基准不同。");
    if (a.run==b.run) return reject("当前批次已设为基准。");
    return true;
}

inline QString gapText(double gapMm) {
    if (gapMm != 0. && std::abs(gapMm)<.0005)
        return QString::number(gapMm*1000.,'g',7)+" μm";
    return QString::number(gapMm==0. ? 0. : gapMm,'f',3)+" mm";
}

inline QString gapDifference(const Inspection& a,const Inspection& b) {
    const double delta=b.result.minimum.gapMm-a.result.minimum.gapMm;
    const double lower=b.result.lowerMm-a.result.minimum.gapMm;
    const double upper=b.result.minimum.gapMm-a.result.lowerMm;
    if (lower<=0. && upper>=0.) return QStringLiteral("精度内相同");
    return (delta>0.?"+":"")+gapText(delta);
}
// 事件表继续给出帧间极值和首次命中。本表按真实保存时刻输出，不能据此排除帧间接触。
inline bool exportClearanceFrames(const QString& file,const Inspection& current,QString& error,
                                  const Inspection* base=nullptr) {
    if (base && !gapComparable(*base,current,error)) return false;
    if (current.sampled.frames.empty() || (base && base->sampled.frames.empty())) {
        error="没有完整的逐帧净距，请重新检查。";return false;
    }
    TableWriter out(file,error);
    if (!out.start("方案,求解批次,结果范围,线缆编号,线缆,检查对象,对象编号,对象,运动体编号,帧,时间(s),保存帧净距(mm),阈值(mm),达到阈值,检查截面,半径A(mm),半径B(mm),线段A,线段B,三角面,段内参数A,段内参数B,中心A_X(mm),中心A_Y(mm),中心A_Z(mm),参考B_X(mm),参考B_Y(mm),参考B_Z(mm),表面A_X(mm),表面A_Y(mm),表面A_Z(mm),表面B_X(mm),表面B_Y(mm),表面B_Z(mm)")) return false;
    const auto append=[&](const Inspection& d,const QString& which) {
        const QString empty;
        const auto prefix=QStringList{which,quoted(d.run),d.complete?"全程":"仅保留时段",QString::number(d.a),
            quoted(d.firstName),d.surface?"零件表面":d.self()?"自身":"线缆",QString::number(d.surface?d.targetPart:d.b),
            quoted(d.secondName),d.surface?QString::number(d.targetBody):empty};
        for (const auto& w:d.sampled.frames) {
            Gap::Vec a{},b{};
            const bool defined=surfacePoints(w,a,b);
            auto row=prefix;
            const bool atLimit=Gap::detail::reaches(w.pointA,w.pointB,w.radiusA+w.radiusB,w.gapMm,d.options.thresholdMm);
            row<<QString::number(w.frame+1)<<number(w.seconds)<<number(w.gapMm)<<number(d.options.thresholdMm)
               <<(atLimit?"是":"否")<<(d.circumscribed?"外接圆":"圆形")<<number(w.radiusA)
               <<(d.surface?empty:number(w.radiusB))<<QString::number(w.segmentA+1)
               <<(d.surface?empty:QString::number(w.segmentB+1))<<(d.surface?QString::number(w.segmentB+1):empty)
               <<number(w.u)<<(d.surface?empty:number(w.v))<<xyz(w.pointA).join(',')<<xyz(w.pointB).join(',')
               <<(defined?xyz(a).join(','):",,")<<(d.surface?xyz(w.pointB).join(','):defined?xyz(b).join(','):",,");
            if (!out.row(row)) return false;
        }
        return true;
    };
    return append(current,"当前") && (!base || append(*base,"基准")) && out.finish();
}
inline bool exportInspection(const QString& file,const Inspection& current,QString& error,const Inspection* base=nullptr) {
    if (base && !gapComparable(*base,current,error)) return false;
    if (current.surface) {error="零件净距请使用表面检查表导出。";return false;}
    if (!current.result.minimum.valid) {error="未找到可导出的净距位置。";return false;}
    TableWriter out(file,error);
    if (!out.start("方案,起始(s),终止(s),求解批次,结果范围,线缆A编号,线缆A,线缆B编号,线缆B,检查模型,阈值(mm),邻域排除(mm),判定,事件,时间(s),左帧,净距(mm),净距下界(mm),首次时刻下界(s),截面A半径(mm),截面B半径(mm),线段A,线段B,段内参数A,段内参数B,中心A_X(mm),中心A_Y(mm),中心A_Z(mm),中心B_X(mm),中心B_Y(mm),中心B_Z(mm),表面A_X(mm),表面A_Y(mm),表面A_Z(mm),表面B_X(mm),表面B_Y(mm),表面B_Z(mm),最小值已收敛,首次时刻已收敛,说明")) return false;
    auto emitCase=[&](const Inspection& data,const QString& scenario) {
        const auto& r=data.result;
        auto row=[&](const QString& title,const Gap::Witness& q) {
            Gap::Vec a,b;
            const bool normal=surfacePoints(q,a,b);
            const auto fields=QStringList{
                scenario,number(data.from),number(data.to),quoted(data.run),data.complete?"全程":"仅保留时段",QString::number(data.a),quoted(data.firstName),
                QString::number(data.b),quoted(data.secondName),data.modelDescription().isEmpty() ?
                (data.circumscribed?QStringLiteral("外接圆折线，帧间线性"):QStringLiteral("圆截面折线，帧间线性")) :
                quoted((data.circumscribed?QStringLiteral("外接圆折线，帧间线性，"):QStringLiteral("圆截面折线，帧间线性，"))+data.modelDescription()),
                number(data.options.thresholdMm),data.self()?number(r.excludedMm):QString(),data.status(),title,
                number(q.seconds),QString::number(q.frame+1),number(q.gapMm),
                std::isfinite(r.lowerMm)?number(r.lowerMm):QString(),std::isfinite(r.firstLowerS)?number(r.firstLowerS):QString(),
                number(q.radiusA),number(q.radiusB),QString::number(q.segmentA+1),QString::number(q.segmentB+1),
                number(q.u),number(q.v),xyz(q.pointA).join(','),xyz(q.pointB).join(','),
                normal?xyz(a).join(','):",,",normal?xyz(b).join(','):",,",
                r.minimumResolved?"是":"否",r.firstResolved?"是":"否",quoted(QString::fromUtf8(r.reason))};
            return out.row(fields);
        };
        if (!row(r.minimumResolved?"最小净距":"已查最小值",r.minimum)) return false;
        if (r.first.valid && !row(r.firstResolved?"首次达到阈值":"已发现达到阈值",r.first)) return false;
        return true;
    };
    return (!base || emitCase(*base,"基准")) && emitCase(current,"当前") && out.finish();
}

inline QString clampQuantity(const QString& key) {
    if (key.startsWith("ClampForce")) return "ClampForce";
    if (key.startsWith("ClampTorque")) return "ClampTorque";
    return {};
}
inline QString clampLocation(const QString& suffix) {
    if (suffix=="I") return "首端";
    if (suffix=="J") return "末端";
    bool ok=false;
    const int number=suffix.mid(1).toInt(&ok);
    if (ok && number>0 && suffix=="_"+QString::number(number))
        return QString("路径点 %1").arg(number);
    return {};
}
// 每一项只从求解通道恢复。序号取实际后缀，不能用列表行号替代停用的接触对。
struct HarnessField {
    QString group,label,unit,position,pointLabel;
    int index=0,components=1;
    bool signedValue=false,minimum=false;
    QString object() const {
        return group=="Guide"?QString("导向夹 %1").arg(index):group=="Pair"?QString("接触对 %1").arg(index):QString("分支");
    }
};

inline HarnessField harnessField(const QString& key) {
    HarnessField f;
    const bool branch=key.startsWith("Branch"),guide=key.startsWith("Guide"),pair=key.startsWith("Pair");
    if (!branch && !guide && !pair) return {};
    f.group=branch?"Branch":guide?"Guide":"Pair";
    const int split=key.indexOf('_');
    if (branch && split>=0) return {};
    const auto suffix=split<0?QString():key.mid(split);
    f.index=branch?1:suffix.mid(1).toInt();
    if (!branch && (f.index<1 || suffix!="_"+QString::number(f.index))) return {};
    const auto what=key.left(key.size()-suffix.size()).mid(f.group.size());
    // 支承力矩关于支承原点。接触力可能由多点合成，最近表面中点只作定位参考。
    const bool origin=what=="Origin" || what=="Moment" || what=="Power" || (branch && what=="Force");
    f.position=f.group+(origin?"Origin":"Point")+suffix;
    f.pointLabel=pair?"最近表面中点":branch?(origin?"主线分支点":"支线端点"):(origin?"支承原点":"夹持点");
    const auto set=[&](const QString& label,const QString& unit,int count=1,bool signedValue=false) {
        f.label=label;f.unit=unit;f.components=count;f.signedValue=signedValue;
    };
    if (what=="Point" || (what=="Origin" && !pair)) set(f.pointLabel+"位置","mm",3);
    else if (what=="Force") set(pair?"本侧合力":branch?"传给主线的力":"支承受力","N",3);
    else if (pair) {
        if (what=="Gap") {set("最小净距","mm");f.minimum=true;}
        else if (what=="Depth") set("最大压入量","mm");
        else if (what=="Normal") set("法向载荷","N");
        else if (what=="Friction") set("摩擦力大小之和","N");
        else if (what=="OtherForce") set("对侧合力","N",3);
        else if (what=="Loss") set("耗散功率","W");
        else if (what=="Energy") set("弹性势能","J");
        else if (what=="Count") set("接触点数","1");
        else if (what=="SegmentA") set("本侧最近段","1");
        else if (what=="SegmentB") set("对侧最近段","1");
    } else if (what=="Moment") set(branch?"传给主线的力矩":"支承原点力矩","N·mm",3);
    else if (what=="Power") set(branch?"主线侧功率":"支承侧功率","W",1,true);
    else if (what=="CablePower") set(branch?"支线侧功率":"线缆侧功率","W",1,true);
    else if (what=="Error") set(branch?"共点误差":"位置偏差","mm");
    else if (guide && what=="Travel") set("轴向滑程","mm",1,true);
    else if (guide && what=="Speed") set("滑动速度","mm/s",1,true);
    else if (guide && what=="Axis") set("导向轴方向","1",3);
    return f.label.isEmpty()?HarnessField{}:f;
}

inline QString variableTitle(const QString& key) {
    const auto field=harnessField(key);
    if (field.index) return field.object()+" · "+field.label;
    if (key=="PeakCurvature") return "最小弯曲半径";
    if (key=="CenterlineLength") return "中心线长度";
    if (key=="MaxTension") return "最大轴力";
    if (key=="MaxBendingMoment") return "最大弯矩";
    if (key=="MaxTorsionalMoment") return "最大扭矩";
    if (key=="CableContactDepth") return "最大压入深度";
    if (key=="CableContactNormal") return "接触法向力总和";
    if (key=="CableContactForce") return "零件接触合力";
    if (key=="MaxEquivalentStress") return "最大等效应力";
    const bool moment=key.startsWith("ClampTorque");
    if (moment || key.startsWith("ClampForce")) {
        const auto side=key.mid(moment?11:10);
        const auto text=clampLocation(side);
        if (text.isEmpty()) return {};
        return text+(moment?"合力矩":"合力");
    }
    return {};
}

// 余量检查保留当帧选中的两处夹具及其材料位置，便于定位和复核。
struct LengthSpan {
    int left=0,right=0;
    double fromMm=0.,toMm=0.;
    static QString label(int index) {
        if (!index) return "首端";
        if (index<0) return "末端";
        return QString("路径点 %1").arg(index);
    }
    QString name() const {return label(left)+" → "+label(right);}
    QString key() const {return QString::number(left)+"/"+QString::number(right);}
    double restMm() const {return toMm-fromMm;}
};
struct SpanSample {
    int index=0;
    Gap::Vec end{};
    double directMm=0.;
};
struct Snapshot {
    Compare::Trace trace;
    std::vector<LengthSpan> spans;
    std::vector<SpanSample> spanFrames;
    QString spanSelection;
    bool allowance() const {return key=="SpanAllowance";}
    QString title,object,unit,key;
    bool minimum=false; // 有符号分量的下极值。弯曲半径与余量各按自身规则统计。
    std::vector<std::array<double,3>> components,locations;
    std::vector<double> stations;
    QString positionKey() const {
        if (radius()) return "BendPoint";
        const auto field=harnessField(key);
        if (field.index) return field.position;
        if (key.startsWith("ClampForce")) return "ClampPoint"+key.mid(10);
        if (key.startsWith("ClampTorque")) return "ClampPoint"+key.mid(11);
        return {};
    }
    int peak=-1;
    double maxSpacing=0.,limitMm=0.;
    bool radius() const {return key=="PeakCurvature";}
    QString displayed(double x,int digits=6) const {
        if (radius() && x<=1.e-12) return "直线";
        return QString::number(radius()?1./x:x,'g',digits)+" "+unit;
    }
    QString peakText() const {
        return peak>=0?displayed(trace.frames[size_t(peak)].value):QString();
    }
    double time() const {return peak>=0?trace.frames[size_t(peak)].seconds:0.;}
};

// 仅对同一工程、工况、安装体和物理量进行比较。线径、材料、夹点和布线路径允许变化。
// 不用运行时的当前设置替代存入结果的半径下限。
inline bool capture(const RigidResult& r,const NativeMotionDocument& doc,int id,const QString& key,
                    Snapshot& output,QString& error,int globalAxis=-1,bool minimum=false) {
    output={};error.clear();
    const auto* c=column(r,id,key);
    const auto quantity=clampQuantity(key);
    const bool clamp=!quantity.isEmpty();
    const auto field=harnessField(key);
    const bool surface=key=="CableContactForce";
    const bool vector=clamp || surface || field.components==3;
    if (globalAxis < -1 || globalAxis>2 || (globalAxis>=0 && !vector) ||
        (minimum && globalAxis<0 && !field.signedValue && !field.minimum)) {
        error="请检查物理量分量和极值类型。";return false;
    }
    if (field.minimum) minimum=true;
    const QString title=variableTitle(key);
    if (!c || title.isEmpty() || c->components!=(vector?3:1) || c->values.empty()) {
        error="缺少本次求解的完整通道。";return false;
    }
    const auto cable=doc.entity("flexibleCables",id);
    const auto scenario=doc.entity("scenarios",r.scenarioId);
    if (cable.isEmpty() || scenario.isEmpty()) {error="找不到原线缆或工况。";return false;}
    Snapshot s;
    s.key=key;s.unit=s.radius()?"mm":c->unit;s.title=title;s.object=name(doc,id);
    auto& t=s.trace;
    t.sourceType="flexibleCables";t.variable=key.toStdString();t.unit=c->unit.toStdString();t.components=1;
    t.globalAxis=globalAxis;s.minimum=minimum;
    if (surface || key=="CableContactNormal" || key=="MaxEquivalentStress" || key=="CableContactDepth") {
        const auto* unit=Compare::detail::nativeUnit(t);
        if (!unit || t.unit!=unit) {error="接触或应力通道的单位不符。";return false;}
        if (surface) s.title+=globalAxis<0?QString(" · 模长"):" · 全局 "+QString("XYZ").mid(globalAxis,1);
    }
    if (clamp) {
        const auto* unit=Compare::detail::nativeUnit(t);
        if (!unit || t.unit!=unit) {error="请检查夹具载荷的通道编号和单位。";return false;}
        if (globalAxis>=0) {
            s.title=clampLocation(key.mid(quantity.size()))+(quantity=="ClampForce"?" 受力":" 力矩")+
                " · 全局 "+QString("XYZ").mid(globalAxis,1)+(minimum?"（最小值）":"（最大值）");
        }
    }
    if (field.index) {
        if (c->unit!=field.unit) {error="线束结果单位错误，应为 "+field.unit+"。";return false;}
        if (vector) s.title+=globalAxis<0?QString(" · 模长"):" · 全局 "+QString("XYZ").mid(globalAxis,1);
    }
    auto& run=t.run;
    run.runId=r.runId.toStdString();run.sourceId=id;
    run.frameCount=r.frames.size();run.complete=r.termination==ResultTermination::EndTime;
    const auto encode=[](const QJsonArray& a){return QJsonDocument(a).toJson(QJsonDocument::Compact).toStdString();};
    run.studyKey=encode({doc.baseDirectory,r.scenarioId,scenario["name"],scenario["analysisType"],
                         scenario["startTime"],scenario["endTime"],scenario["gravity"]});
    run.cableKey=encode({id,s.object,cable["bodyIId"],cable["bodyJId"]});
    const auto* limit=column(r,id,"MinBendLimit");
    if (s.radius() && limit && limit->unit=="mm" && limit->components==1) s.limitMm=limit->values.front();
    // 夹具载荷按全局坐标系保存。旧结果缺少位置时留空，绝不填入原点。
    const auto positionKey=s.positionKey();
    const auto* position=positionKey.isEmpty()?nullptr:column(r,id,positionKey);
    const auto* station=s.radius()?column(r,id,"BendStation"):nullptr;
    const bool havePoint=position && position->components==3 && position->unit=="mm";
    const bool haveStation=station && station->components==1 && station->unit=="mm";
    if (field.index && !havePoint) {error="缺少有效的"+field.pointLabel+"坐标，请重新求解。";return false;}
    if (vector) s.components.reserve(r.frames.size());
    if (havePoint) s.locations.reserve(r.frames.size());
    if (haveStation) s.stations.reserve(r.frames.size());
    t.frames.reserve(r.frames.size());
    for (size_t i=0;i<r.frames.size();++i) {
        const auto time=r.frames[i].seconds;
        double value=c->values[i];
        if (vector) {
            const std::array<double,3> v{{c->values[i*3],c->values[i*3+1],c->values[i*3+2]}};
            if (!std::all_of(v.begin(),v.end(),[](double x){return std::isfinite(x);})) {
                error=QString("第 %1 帧的向量分量无效。").arg(i+1);return false;
            }
            value=globalAxis<0?std::hypot(v[0],v[1],v[2]):v[size_t(globalAxis)];
            s.components.push_back(v);
        }
        if (!std::isfinite(time) || !std::isfinite(value) || (s.radius() && value<0.) ||
            (i && time<=t.frames.back().seconds)) {
            error=QString("请检查第 %1 帧的时刻和数值。").arg(i+1);return false;
        }
        if (havePoint) {
            const auto& points=position->values;
            const std::array<double,3> v{{points[i*3],points[i*3+1],points[i*3+2]}};
            if (!std::all_of(v.begin(),v.end(),[](double x){return std::isfinite(x);})) {
                error=QString("第 %1 帧的定位坐标无效。").arg(i+1);return false;
            }
            s.locations.push_back(v);
        }
        if (haveStation) {
            const auto x=station->values[i];
            if (!std::isfinite(x) || x<0.) {error=QString("第 %1 帧的弧长无效。").arg(i+1);return false;}
            s.stations.push_back(x);
        }
        if (s.peak<0 || (minimum ? value<t.frames[size_t(s.peak)].value : value>t.frames[size_t(s.peak)].value))
            s.peak=int(i);
        if (i) s.maxSpacing=std::max(s.maxSpacing,time-t.frames.back().seconds);
        t.frames.push_back({time,value});
    }
    run.verified=true;
    output=std::move(s);
    return true;
}

inline QString difference(const Snapshot& a,const Snapshot& b,QString& error) {
    error.clear();
    auto fail=[&](const QString& s){error=s;return QString();};
    if (a.trace.frames.empty() || b.trace.frames.empty()) return fail("请先选择比较量和基准。");
    if (harnessField(a.key).index || harnessField(b.key).index) return fail("线束关系量不支持跨批次基准比较。");
    if (a.key==b.key && a.trace.globalAxis!=b.trace.globalAxis)
        return fail("请选择与基准相同的分量。");
    if (a.key==b.key && a.minimum!=b.minimum)
        return fail("请使用相同的极值类型。");
    if (!clampQuantity(a.key).isEmpty() && clampQuantity(a.key)==clampQuantity(b.key) && a.key!=b.key)
        return fail("请选择与基准相同的夹具。");
    if (a.allowance() && b.allowance() && a.spanSelection!=b.spanSelection)
        return fail("请选择与基准相同的夹具区段。");
    if (a.trace.run.runId==b.trace.run.runId && !a.trace.run.runId.empty()) {
        if (a.trace.run.studyKey!=b.trace.run.studyKey) return fail("基准和当前结果的工程或工况不同。");
        if (a.trace.run.cableKey!=b.trace.run.cableKey) return fail("请选择与基准相同的线缆。");
        if (a.key!=b.key) return fail("请选择与基准相同的量。");
        return fail("当前结果已设为基准。");
    }
    Compare::Request request;
    request.fromS=a.trace.frames.front().seconds;
    request.toS=a.trace.frames.back().seconds;
    if (request.fromS!=b.trace.frames.front().seconds || request.toS!=b.trace.frames.back().seconds)
        return fail("两次求解的时间范围不同。");
    request.maxGapS=std::max(a.maxSpacing,b.maxSpacing);
    if (request.maxGapS<=0.) return fail("需要至少两个保存帧。");
    if (a.radius() && a.limitMm>0. && a.limitMm==b.limitMm)
        request.limit=Compare::Limit{Compare::Direction::Above,(1.+1.e-9)/a.limitMm,"1/mm"};
    const auto result=Compare::compare(a.trace,b.trace,request);
    if (!result.data) {
        switch (result.status) {
        case Compare::Status::DifferentQuantity: return fail("请选择与基准相同的量。");
        case Compare::Status::Incomplete: return fail("仅能比较完整的求解结果。");
        case Compare::Status::DifferentCable: return fail("请选择与基准相同的线缆。");
        case Compare::Status::DifferentStudy: return fail("基准和当前结果的工程或工况不同。");
        case Compare::Status::MissingIdentity: return fail("结果缺少批次信息，请重新求解。");
        default: return fail("无法比较，请核对数据、时间和单位。");
        }
    }
    double delta=(b.allowance() || b.minimum)?result.data->delta.low:result.data->delta.high;
    if (b.radius()) {
        if (result.data->a.high.value<=1.e-12 || result.data->b.high.value<=1.e-12)
            return fail("有一条线在所有帧均为直线，没有有限半径差。");
        delta=1./result.data->b.high.value-1./result.data->a.high.value;
    }
    return (delta>0.?"+":"")+QString::number(delta,'g',6)+" "+b.unit;
}

inline bool exportSignals(const QString& file,const Snapshot& now,const Snapshot* base,QString& error) {
    if (now.peak<0 || now.allowance()) {error="没有可导出的时程。";return false;}
    if (base) {
        difference(*base,now,error);
        if (!error.isEmpty()) return false;
    }
    TableWriter out(file,error);
    const auto harness=harnessField(now.key);
    QString header="方案,求解批次,线缆编号,线缆,物理量,单位,帧,时间(s),数值,本帧直线,本组极值,最大曲率(1/mm),半径下限(mm),最大帧间隔(s),全局X分量,全局Y分量,全局Z分量,定位X(mm),定位Y(mm),定位Z(mm),距首端(mm)";
    if (harness.index) header+=",定位参考,统计";
    if (!out.start(header)) return false;
    const auto write=[&](const Snapshot& s,const QString& tag) {
        const auto& t=s.trace;
        for (size_t i=0;i<t.frames.size();++i) {
            const auto& p=t.frames[i];
            const bool straight=s.radius() && p.value<=1.e-12;
            QStringList row{tag,quoted(QString::fromStdString(t.run.runId)),QString::number(t.run.sourceId),
                          quoted(s.object),s.title,s.unit,QString::number(i+1),number(p.seconds),
                          straight?QString():number(s.radius()?1./p.value:p.value),
                          s.radius()?(straight?"是":"否"):"",!straight && int(i)==s.peak?"是":"",
                          s.radius()?number(p.value):QString(),s.limitMm>0.?number(s.limitMm):QString(),
                          number(s.maxSpacing)};
            for (size_t j=0;j<3;++j) row << (i<s.components.size()?number(s.components[i][j]):QString());
            for (size_t j=0;j<3;++j) row << (!straight && i<s.locations.size()?number(s.locations[i][j]):QString());
            row << (!straight && i<s.stations.size()?number(s.stations[i]):QString());
            if (harness.index) row << harness.pointLabel << (s.minimum?"最小值":"最大值");
            if (!out.row(row)) return false;
        }
        return true;
    };
    return (!base || write(*base,"基准")) && write(now,"当前") && out.finish();
}
} // namespace MotionOcc::CableStudy
