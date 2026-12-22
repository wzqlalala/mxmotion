#include "MxMotionGeometry.h"

#include <QDataStream>
#include <QSaveFile>
#include <QTextStream>
#include <algorithm>
#include <cmath>

namespace MxMotionCore {
namespace {
using Point=MotionOcc::Vector3d;
bool normal(const Point& a,const Point& b,const Point& c,Point& n) {
    for(int i=0;i<3;++i) {
        const auto j=(i+1)%3,k=(i+2)%3;
        n[i]=(b[j]-a[j])*(c[k]-a[k])-(b[k]-a[k])*(c[j]-a[j]);
    }
    const auto length=std::hypot(n[0],n[1],n[2]);
    if(!(length>0.) || !std::isfinite(length))return false;
    for(auto& v:n)v/=length;
    return true;
}
}

bool exportSweepFile(const SweepResult& sweep,const QString& path,SweepFile format,QString& error,
                     const GeometryProgress& progress) {
    error.clear();
    auto check=[&](size_t i,size_t total){
        if(!progress || progress(int(100.*i/std::max<size_t>(1,total))))return true;
        error="已取消导出包络。";return false;
    };
    if(sweep.quads.empty() || sweep.vertices.empty() || (sweep.cableId>=0?sweep.cableSamples.empty():sweep.samples.empty())) {
        error="没有可导出的包络数据。";return false;
    }
    if(!check(0,1))return false;
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)){error=file.errorString();return false;}
    if(format==SweepFile::ContactCsv) {
        QTextStream s(&file);
        s.setCodec("UTF-8");s.setGenerateByteOrderMark(true);s.setRealNumberPrecision(17);
        s<<"id,reference_id,kind,axis,from_x_mm,from_y_mm,from_z_mm,to_x_mm,to_y_mm,to_z_mm,cell_mm,partial,run_id\n";
        QString run=sweep.runId;run.replace('"',"\"\"");
        size_t n=0;
        for(const auto& contact:sweep.contacts) {
            if(n%1024==0 && !check(n,sweep.contacts.size()))return false;
            if(contact.vertex>=sweep.vertices.size() || contact.axis< -1 || contact.axis>2) {
                error="边角接触位置无效，请重新生成包络。";return false;
            }
            const auto& start=sweep.vertices[contact.vertex];
            auto end=start;
            const bool edge=contact.axis>=0;
            if(edge)end[contact.axis]+=sweep.cellMm;
            s<<qulonglong(++n)<<','<<sweep.reference<<','<<(edge?"edge":"corner")<<',';
            if(edge)s<<"XYZ"[contact.axis];
            for(const double v:start)s<<','<<v;
            for(const double v:end)s<<','<<v;
            s<<','<<sweep.cellMm<<','<<int(sweep.partial)<<",\""<<run<<"\"\n";
        }
        s.flush();
        if(s.status()!=QTextStream::Ok){error=file.errorString();return false;}
    } else if(format==SweepFile::PoseCsv) {
        QTextStream s(&file);
        s.setCodec("UTF-8");s.setGenerateByteOrderMark(true);s.setRealNumberPrecision(17);
        if(sweep.cableId>=0) {
            s<<"cable_id,reference_id,from_frame,to_frame,sample,time_s,node,x_mm,y_mm,z_mm,"
               "diameter_mm,circumscribed,safety_mm,interpolation_margin_mm,cell_mm,partial,run_id";
            if(sweep.cableVisualDiameterMm>0.) s<<",diameter_source,visual_diameter_mm";
            s<<"\n";
            QString run=sweep.runId;run.replace('"',"\"\"");
            size_t count=0;
            for(const auto& sample:sweep.cableSamples) {
                const auto instance=++count;
                size_t j=0;
                for(const auto& x:sample.nodes) {
                    if(!(j%1024) && !check(count-1,sweep.cableSamples.size()))return false;
                    s<<sweep.cableId<<","<<sweep.reference<<","<<sample.first+1<<","<<sample.last+1
                     <<","<<instance<<","<<sample.seconds<<","<<++j;
                    for(double v:x)s<<","<<v;
                    s<<","<<sweep.cableDiameterMm<<","<<int(sweep.cableCircumscribed)
                     <<","<<sweep.safetyMm<<","<<sample.paddingMm<<","<<sweep.cellMm
                     <<","<<int(sweep.partial)<<",\""<<run<<"\"";
                    if(sweep.cableVisualDiameterMm>0.) s<<",InspectionDiameter,"<<sweep.cableVisualDiameterMm;
                    s<<"\n";
                }
            }
        } else {
            s<<"body_id,reference_id,from_frame,to_frame,time_s,interpolated,center_x_mm,center_y_mm,center_z_mm,"
               "qw,qx,qy,qz,cell_mm,safety_mm,step_bound_mm,partial,run_id\n";
            QString run=sweep.runId;run.replace('"',"\"\"");
            size_t count=0;
            for(const auto& p:sweep.samples) {
                if(!(count++%1024) && !check(count,sweep.samples.size()))return false;
                s<<p.body<<","<<sweep.reference<<","<<p.first+1<<","<<p.last+1<<","<<p.seconds<<","<<int(p.interpolated);
                for(double v:p.centerMm)s<<","<<v;
                for(double v:p.rotationWxyz)s<<","<<v;
                s<<","<<sweep.cellMm<<","<<sweep.safetyMm<<","<<sweep.stepBoundMm<<","<<int(sweep.partial)<<",\""<<run<<"\"\n";
            }
        }
        s.flush();
        if(s.status()!=QTextStream::Ok){error=file.errorString();return false;}
    } else {
        // 二进制 STL 用同一组朝外三角面。CSV 的点号从 1 起，包含坐标，单表即可复建。
        QDataStream binary(&file);binary.setByteOrder(QDataStream::LittleEndian);
        binary.setFloatingPointPrecision(QDataStream::SinglePrecision);
        QTextStream csv(&file);csv.setCodec("UTF-8");csv.setRealNumberPrecision(17);
        const bool stl=format==SweepFile::Stl;
        if(stl) {
            QByteArray title=QByteArray("MxSim.Motion swept volume / mm, reference=")+QByteArray::number(sweep.reference);
            binary.writeRawData(title.leftJustified(80,' ',true).constData(),80);
            binary<<quint32(sweep.quads.size()*2);
        } else {
            csv<<"triangle_id,reference_id,a_id,b_id,c_id,ax_mm,ay_mm,az_mm,bx_mm,by_mm,bz_mm,cx_mm,cy_mm,cz_mm,"
                 "nx,ny,nz,cell_mm,safety_mm,volume_mm3,partial\n";
        }
        size_t count=0;
        for(const auto& face:sweep.quads) {
            if(!(count%2048) && !check(count/2,sweep.quads.size()))return false;
            for(int i=1;i<=2;++i) {
                const std::array<uint32_t,3> idx{face[0],face[i],face[i+1]};
                Point tri[3];
                for(int j=0;j<3;++j) {
                    if(idx[j]>=sweep.vertices.size()){error="外表面索引超出范围。";return false;}
                    tri[j]=sweep.vertices[idx[j]];
                    if(stl)for(auto& v:tri[j])v=double(float(v));
                }
                Point n;
                if(!normal(tri[0],tri[1],tri[2],n)){
                    error=stl?"单精度坐标不足以表示这组顶点，请改用 CSV 或选择附近的参考系。":"外表面有退化三角形。";
                    return false;
                }
                ++count;
                if(stl) {
                    for(double v:n)binary<<float(v);
                    for(const auto& p:tri)for(double v:p)binary<<float(v);
                    binary<<quint16(0);
                } else {
                    csv<<qulonglong(count)<<","<<sweep.reference;
                    for(auto i:idx)csv<<","<<i+1;
                    for(const auto& p:tri)for(double v:p)csv<<","<<v;
                    for(double v:n)csv<<","<<v;
                    csv<<","<<sweep.cellMm<<","<<sweep.safetyMm<<","<<sweep.volumeMm3<<","<<int(sweep.partial)<<"\n";
                }
            }
        }
        if(!stl)csv.flush();
        if(binary.status()!=QDataStream::Ok || csv.status()!=QTextStream::Ok) {
            error=file.errorString();return false;
        }
    }
    if(!check(1,1))return false;
    if(!file.commit()){error=file.errorString();return false;}
    return true;
}
} // namespace MxMotionCore
