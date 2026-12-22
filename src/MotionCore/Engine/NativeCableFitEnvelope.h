#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableFitStudy.h"
#include "motion/fea/CableToleranceEnvelope.h"
#include <QtEndian>
#include <cstring>
#include <set>

namespace MotionOcc::CableFit {
namespace SpaceExport {
namespace Core=motion::fea::CableToleranceEnvelope;
using Vec=Core::Vec;

// 二进制 STL 用小端单精度。先检查转换后的坐标和面朝向，避免在大坐标下写出破面。
inline QByteArray triangulation(const Core::Result& result,int design,int samples,const std::atomic_bool* stop) {
    const int faces=int(result.triangles.size());
    QByteArray data(84+faces*50,'\0');
    const auto heading=QString("MxSim.Motion mm  design %1  samples %2  grid %3 mm")
        .arg(design+1).arg(samples).arg(result.cellMm,0,'g',10).toLatin1().left(80);
    std::memcpy(data.data(),heading.constData(),size_t(heading.size()));
    auto* dest=reinterpret_cast<uchar*>(data.data())+80;
    qToLittleEndian<quint32>(quint32(faces),dest);dest+=4;
    const auto record=[&](float v) {
        quint32 word;
        static_assert(sizeof(word)==sizeof(v),"STL float width");
        std::memcpy(&word,&v,sizeof(v));
        qToLittleEndian<quint32>(word,dest);dest+=4;
    };
    const auto& points=result.pointsMm;
    std::vector<Vec> rounded;rounded.reserve(points.size());
    std::set<Vec> unique;
    for (const auto& p:points) {
        if (stop && stop->load(std::memory_order_relaxed)) return {};
        const Vec q={{float(p[0]),float(p[1]),float(p[2])}};
        if (!unique.insert(q).second) return {};
        rounded.push_back(q);
    }
    double volume6=0.;
    using namespace CableRoute;
    for (const auto& face:result.triangles) {
        if (stop && stop->load(std::memory_order_relaxed)) return {};
        const int i=face[0],j=face[1],k=face[2];
        const auto n=cross(sub(rounded[j],rounded[i]),sub(rounded[k],rounded[i]));
        const auto exact=cross(sub(points[j],points[i]),sub(points[k],points[i]));
        if (!(dot(n,exact)>0.)) return {};
        volume6+=dot(n,sub(rounded[i],rounded.front()));
        const auto length=norm(n);
        for (double value:n) record(float(value/length));
        for (int index:face) for (double value:rounded[index]) record(float(value));
        dest+=2;
    }
    return std::abs(volume6/6.-result.volumeMm3)<=1.e-4*result.volumeMm3?data:QByteArray();
}

inline QByteArray nodeTable(const Input& in,const Design& design,int index,const Core::Result& result,
                            const std::vector<Core::Path>& paths,double radiusMm) {
    QByteArray csv="\xEF\xBB\xBF"
        "design,cable_id,feasible,rest_mm,control,axis,shift_mm,rest_tolerance_mm,position_tolerance_mm,"
        "sample,nominal,passed,rest_error_mm,position_error_mm,actual_rest_mm,"
        "gravity_source,scenario_id,gx_mm_s2,gy_mm_s2,gz_mm_s2,"
        "section,section_radius_mm,cell_mm,nominal_mm3,union_mm3,extra_mm3,node,x_mm,y_mm,z_mm\r\n";
    const auto num=[](double v) {return QString::number(v,'g',17);};
    const auto mode=in.row.value("sectionMode").toString("Circular");
    const auto section=mode=="Rectangular"?"rectangular_bound":mode=="DirectRigidity"?"inspection":"outer";
    for (int j=0;j<int(paths.size());++j) {
        const auto& s=design.samples[j];
        QStringList row;
        row<<num(index+1)<<num(in.row.value("id").toInt())<<num(design.feasible)<<num(design.lengthMm)
           <<(in.control<0?QString():num(in.control+1))<<(in.control<0?QString():QString("XYZ").mid(in.axis,1))
           <<num(design.shiftMm)<<num(in.lengthToleranceMm)<<num(in.positionToleranceMm)
           <<num(j+1)<<num(j==0)<<num(s.passed)<<num(s.lengthErrorMm)<<num(s.positionErrorMm)
           <<num(design.lengthMm+s.lengthErrorMm)
           <<(in.scenarioId<0?"standard":"scenario")<<(in.scenarioId<0?QString():num(in.scenarioId))
           <<num(in.gravity[0])<<num(in.gravity[1])<<num(in.gravity[2])
           <<section<<num(radiusMm)<<num(result.cellMm)<<num(result.nominalMm3)<<num(result.volumeMm3)
           <<num(result.volumeMm3-result.nominalMm3);
        const auto prefix=row.join(',').toUtf8()+',';
        int n=0;
        for (const auto& p:paths[j]) {
            csv+=prefix+QByteArray::number(++n);
            for (double value:p) {csv+=',';csv+=QByteArray::number(value,'g',17);}
            csv+="\r\n";
        }
    }
    return csv;
}
} // namespace SpaceExport

// 读取已计算的平衡节点。限值超出的收敛样本也占用空间，不得剔除。
inline Envelope makeEnvelope(const Input& in,const Design& design,int index,const std::atomic_bool* stop) {
    namespace Core=SpaceExport::Core;
    const auto fail=[&](const QString& reason) {
        Envelope r;
        r.cancelled=stop && stop->load();
        if (!r.cancelled) r.issue=reason;
        return r;
    };
    const double radius=CableRoute::sectionRadius(design.nominal);
    if (!(radius>0.)) return fail("请先设置有效的外径或检查直径。");
    const int count=(in.lengthToleranceMm>0.?3:1)*(in.positionToleranceMm>0.?3:1);
    if (index<0 || int(design.samples.size())!=count) return fail("当前方案的偏差样本不完整。");
    const int points=CableRoute::definition(design.nominal).elements+1;
    std::vector<Core::Path> paths;
    std::set<std::pair<double,double>> seen;
    for (const auto& s:design.samples) {
        if (stop && stop->load()) return fail({});
        const int number=int(paths.size())+1;
        if (!s.shape || int(s.shape->centerlinePoints.size())!=points)
            return fail(QString("第 %1 组没有完整受载形状，请检查该组结果。").arg(number));
        if ((paths.empty() && (s.lengthErrorMm!=0. || s.positionErrorMm!=0.)) ||
            (s.lengthErrorMm!=0. && std::abs(s.lengthErrorMm)!=in.lengthToleranceMm) ||
            (s.positionErrorMm!=0. && std::abs(s.positionErrorMm)!=in.positionToleranceMm) ||
            !seen.emplace(s.lengthErrorMm,s.positionErrorMm).second)
            return fail("当前方案的偏差组合不匹配，请重新计算。");
        paths.emplace_back();
        for (const auto& p:s.shape->centerlinePoints) paths.back().push_back(CableRoute::pack(p));
    }
    const auto mesh=Core::build(paths,radius,0.,stop);
    if (mesh.status==Core::Status::Limit) return fail("包络网格过大，请缩小分析范围或检查截面尺寸。");
    if (mesh.status==Core::Status::Precision) return fail("坐标范围超过网格精度，请检查模型的长度单位与位置。");
    if (!mesh.complete()) return fail("无法生成包络，请检查受载节点与截面。");
    Envelope out;
    out.designIndex=index;
    out.surface=SpaceExport::triangulation(mesh,index,count,stop);
    if (out.surface.isEmpty()) return fail("当前坐标下无法保持包络精度，请检查模型单位和原点。");
    out.nodes=SpaceExport::nodeTable(in,design,index,mesh,paths,radius);
    auto preview=std::make_shared<NativeCablePolylineSample>();
    preview->tubeRadiusMm=radius;
    preview->referenceNodes.reserve(mesh.pointsMm.size()*3);
    for (const auto& p:mesh.pointsMm) preview->referenceNodes.insert(preview->referenceNodes.end(),p.begin(),p.end());
    preview->vertexPositions=preview->referenceNodes;
    preview->surfaceTriangles.reserve(mesh.triangles.size()*3);
    for (const auto& f:mesh.triangles)
        preview->surfaceTriangles.insert(preview->surfaceTriangles.end(),f.begin(),f.end());
    if (stop && stop->load()) return fail({});
    out.shape=std::move(preview);
    out.cellMm=mesh.cellMm;
    out.nominalMm3=mesh.nominalMm3;
    out.volumeMm3=mesh.volumeMm3;
    out.rectangular=in.row.value("sectionMode")=="Rectangular";
    return out;
}
} // namespace MotionOcc::CableFit
