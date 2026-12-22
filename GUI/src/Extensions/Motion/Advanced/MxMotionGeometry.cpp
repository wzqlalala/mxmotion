#include "MxMotionGeometry.h"
#include "TrialAssembly.h"
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRep_Builder.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <Geom_Circle.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <gp_Circ.hxx>
#include <TopoDS_Wire.hxx>
#include <TopoDS_Compound.hxx>
#include <QSaveFile>
#include <QFile>
#include <QTextStream>
#include <QLocale>
#include <cmath>
#include <sstream>

namespace MxMotionCore {
namespace {
[[noreturn]] void reject(const QString& s) { throw std::runtime_error(s.toStdString()); }
template<class F> bool attempt(QString& error,F fn) {
    error.clear();
    try {fn();return true;}
    catch(const Standard_Failure& ex) {error=QStringLiteral("几何处理失败。")+QString::fromUtf8(ex.GetMessageString());}
    catch(const std::exception& ex) {error=QString::fromUtf8(ex.what());}
    return false;
}
gp_Pnt point(const MotionOcc::PathSample& s) {const auto& p=s.positionMm;return {p[0],p[1],p[2]};}
bool arcThrough(const std::vector<gp_Pnt>& p,size_t i,size_t j,double tol,TopoDS_Edge& edge,double& error) {
    if(j-i<3 || p[i].Distance(p[j])<1.e-7) return false;
    try {
        GC_MakeArcOfCircle fit(p[i],p[i+(j-i)/2],p[j]);
        if(!fit.IsDone()) return false;
        const auto arc=fit.Value();
        auto circle=Handle(Geom_Circle)::DownCast(arc->BasisCurve());
        if(circle.IsNull() || circle->Radius()>1.e10) return false;
        auto c=circle->Circ();
        const auto origin=c.Location();
        const gp_Vec normal(c.Axis().Direction());
        gp_Vec previous(origin,p[i]);
        double arcLength=0.;
        error=0.;
        for(size_t k=i+1;k<=j;++k) {
            const gp_Vec v(origin,p[k]);
            const double height=normal.Dot(v);
            const gp_Vec radial=v-normal*height;
            const double delta=std::hypot(height,radial.Magnitude()-c.Radius());
            if(delta>tol || radial.SquareMagnitude()<1.e-16) return false;
            error=std::max(error,delta);
            const double step=std::atan2(normal.Dot(previous.Crossed(radial)),previous.Dot(radial));
            // 拒绝反向、尖角与超出半圆的段。反转点及不确定的段留作折线。
            if(!(step>0 && step<.40)) return false;
            arcLength+=step;
            if(arcLength>3.141592654) return false;
            previous=radial;
        }
        BRepBuilderAPI_MakeEdge built(arc);
        if(!built.IsDone()) return false;
        edge=built.Edge();
        return true;
    } catch(const Standard_Failure&) {return false;}
}
}
bool buildMotionPath(const MotionOcc::RigidResult& r,const MotionOcc::PointTrack& track,
                     const PathOptions& opt,PathGeometry& out,QString& error) {
    out={};
    std::vector<MotionOcc::PathSample> all;
    if(!samplePointPath(r,track,all,error)) return false;
    const size_t last=std::min(opt.last,all.size()-1);
    if(opt.first>=last || opt.stride<1 || !(opt.fitToleranceMm>=0) || !std::isfinite(opt.fitToleranceMm)) {
        error="请指定至少两帧、正采样间隔和非负拟合容差。";return false;
    }
    out.runId=r.runId;out.partial=!r.complete();
    out.source=track.marker>=0?QString("M%1").arg(track.marker):
        track.joint>=0?QString("J%1").arg(track.joint):
        QString("B%1 (%2 %3 %4) mm").arg(track.body).arg(track.localMm[0],0,'g',16)
                    .arg(track.localMm[1],0,'g',16).arg(track.localMm[2],0,'g',16);
    out.reference=track.relativeTo>=0?QString("B%1").arg(track.relativeTo):"World";
    for(size_t i=opt.first;;i=std::min(i+size_t(opt.stride),last)) {
        out.frames.push_back(i);
        out.points.push_back(all[i]);
        if(i==last) break;
    }
    return refitMotionPath(out,opt,error);
}
bool refitMotionPath(PathGeometry& out,const PathOptions& opt,QString& error) {
    error.clear();out.shape.Nullify();out.arcs=out.segments=0;out.maxFitErrorMm=0;
    std::vector<gp_Pnt> p;
    for(const auto& row:out.points) {
        const auto pt=point(row);
        if(p.empty() || pt.Distance(p.back())>1.e-7)p.push_back(pt);
    }
    if(p.size()<2) return true; // 静止点仍能导出完整时间序列。
    return attempt(error,[&]{
        if(p.size()>100000) reject("轨迹超过 100000 个几何采样点，请增大间隔或缩短时间范围。");
        BRepBuilderAPI_MakeWire wire;
        for(size_t i=0;i+1<p.size();) {
            TopoDS_Edge edge;
            size_t end=i+1;
            double worst=0;
            if(opt.fitArcs) {
                size_t hi=std::min(p.size()-1,i+512);
                size_t lo=i+3;
                while(lo<=hi) {
                    const size_t mid=lo+(hi-lo)/2;
                    double e=0;TopoDS_Edge candidate;
                    if(arcThrough(p,i,mid,opt.fitToleranceMm,candidate,e)) {
                        edge=candidate;end=mid;worst=e;lo=mid+1;
                    } else hi=mid-1;
                }
            }
            if(edge.IsNull()) {edge=BRepBuilderAPI_MakeEdge(p[i],p[end]);++out.segments;}
            else {++out.arcs;out.maxFitErrorMm=std::max(out.maxFitErrorMm,worst);}
            wire.Add(edge);
            if(!wire.IsDone()) reject("轨迹未能连接，请减小拟合容差或改用折线。");
            i=end;
        }
        auto shape=wire.Wire();
        if(!BRepCheck_Analyzer(shape).IsValid()) reject("轨迹曲线校验失败。");
        out.shape=shape;
    });
}
bool exportPathCsv(const PathGeometry& path,const QString& file,QString& error) {
    return attempt(error,[&]{
        if(path.points.empty() || path.points.size()!=path.frames.size()) reject("没有可导出的轨迹。");
        QSaveFile f(file);
        if(!f.open(QIODevice::WriteOnly)) reject(f.errorString());
        QTextStream s(&f);s.setCodec("UTF-8");s.setGenerateByteOrderMark(true);
        s.setLocale(QLocale::c());s.setRealNumberPrecision(17);
        s<<"time_s,x_mm,y_mm,z_mm,frame,source,reference,run_id,partial\r\n";
        for(size_t i=0;i<path.points.size();++i) {
            const auto& p=path.points[i];
            QString run=path.runId;run.replace("\"","\"\"");
            s<<p.seconds<<','<<p.positionMm[0]<<','<<p.positionMm[1]<<','<<p.positionMm[2]<<','<<path.frames[i]
             <<','<<path.source<<','<<path.reference<<",\""<<run<<"\","<<(path.partial?1:0)<<"\r\n";
        }
        s.flush();
        if(s.status()!=QTextStream::Ok || !f.commit()) reject("轨迹 CSV 保存失败。"+f.errorString());
    });
}
bool writeMotionStep(const TopoDS_Shape& shape,const QString& file,QString& error) {
    return attempt(error,[&]{
        if(shape.IsNull()) reject("测点静止或没有可导出的几何。");
        STEPControl_Writer writer;
        if(writer.Transfer(shape,STEPControl_AsIs)!=IFSelect_RetDone) reject("轨迹或包络转换失败。");
        std::ostringstream bytes;
        bytes.imbue(std::locale::classic());
        if(writer.WriteStream(bytes)!=IFSelect_RetDone || !bytes) reject("无法写出 STEP 数据。");
        const auto stream=bytes.str();
        QSaveFile f(file);
        if(!f.open(QIODevice::WriteOnly) || f.write(stream.data(),qint64(stream.size()))!=qint64(stream.size()) || !f.commit())
            reject("STEP 保存失败。"+f.errorString());
    });
}
bool readMotionStep(const QString& file,TopoDS_Shape& shape,QString& error,bool checkAssembly) {
    shape.Nullify();
    return attempt(error,[&]{
        QFile f(file);
        if(!f.open(QIODevice::ReadOnly)) reject(f.errorString());
        std::istringstream input(f.readAll().toStdString());
        input.imbue(std::locale::classic());
        STEPControl_Reader reader;
        if(reader.ReadStream("motion.stp",input)!=IFSelect_RetDone || reader.TransferRoots()<1) reject("无法回读 STEP 几何。");
        auto restored=reader.OneShape();
        if(restored.IsNull() || (checkAssembly && !BRepCheck_Analyzer(restored).IsValid())) reject("STEP 回读几何无效。");
        shape=restored;
    });
}

bool bodyLocalShape(const MxGeo::MxAssemblyDocument& assembly,const MotionOcc::NativeMotionDocument& doc,
                    int body,MotionOcc::Vector3d centerMm,TopoDS_Shape& local,QString& error) {
    local.Nullify();
    return attempt(error,[&]{
        const auto nodes=doc.bodyPartBindings.value(body);
        if(nodes.isEmpty()) reject("该体没有可用的几何零件。");
        BRep_Builder build;
        TopoDS_Compound compound;build.MakeCompound(compound);
        for(const auto nodeId:nodes) {
            const auto* node=assembly.node(nodeId);
            const auto* proto=node?assembly.prototype(node->protoId):nullptr;
            if(!proto || proto->shape.IsNull()) reject(QString("零件 #%1 的几何引用已失效。").arg(nodeId));
            if(!BRepCheck_Analyzer(proto->shape).IsValid())
                reject(QString("零件 %1  #%2 实体校验失败，请修复该零件或修改包络范围。").arg(node->name).arg(nodeId));
            const auto& w=node->worldTransform;
            gp_Trsf t;
            t.SetValues(w(0,0),w(0,1),w(0,2),w(0,3)-centerMm[0],
                        w(1,0),w(1,1),w(1,2),w(1,3)-centerMm[1],
                        w(2,0),w(2,1),w(2,2),w(2,3)-centerMm[2]);
            for(int i=0;i<3;++i) for(int k=0;k<3;++k)
                if(std::abs(t.Value(i+1,k+1)-w(i,k))>1.e-5) reject("零件含非刚性变换，请先固化几何。");
            build.Add(compound,BRepBuilderAPI_Transform(proto->shape,t,true).Shape());
        }
        local=compound;
    });
}
}
