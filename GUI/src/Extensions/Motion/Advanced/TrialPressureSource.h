#pragma once
#include "TrialAssembly.h"
#include "MxMeasurementSurface.h"
#include <BRepAdaptor_Surface.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <QCryptographicHash>
#include <QFile>
#include <memory>

namespace MxMotionExt::Trial {
// 装配和拓扑只读。实体顺序与工作台部件编号的换算在界面线程完成。
struct PressureSource {
    MxGeo::MxAssemblyDocument assembly;
    QMap<int,QVector<int>> planes;
    QString error;

    static std::shared_ptr<PressureSource> read(const QString& path,const MotionOcc::NativeMotionDocument& doc) {
        auto out=std::make_shared<PressureSource>();
        try {
            if(!out->assembly.load(path,doc,out->error)){
                if(out->error.isEmpty())out->error="请检查工程引用的 STEP 文件。";
                return out;
            }
            // 枚举时只检查曲面类型，净面积和法向按需交给原有面压算法计算。
            for(const auto& item:out->assembly.instances){
                const auto& faces=item.second.faceMap;
                for(int i=1;i<=faces.Extent();++i){
                    if(BRepAdaptor_Surface(TopoDS::Face(faces(i))).GetType()==GeomAbs_Plane)
                        out->planes[int(item.first)].append(i);
                }
            }
        }catch(...){out->error="无法读取装配平面，请检查几何文件。";}
        return out;
    }
    bool matches(const QString& path) const {
        QFile file(path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        return file.open(QIODevice::ReadOnly|QIODevice::Text) && hash.addData(&file) &&
               QString::fromLatin1(hash.result().toHex())==assembly.sourceHash();
    }
    QJsonObject reference(int slot,int index) const {
        return {{"nodeId",slot},{"faceId",index},{"signature",assembly.featureSignature(slot,index,false)}};
    }
    bool resolve(const MotionOcc::NativeMotionDocument& bound,int body,const QJsonObject& ref,
                 bool reverse,QJsonObject& draft,QString& error) const {
        const auto target=bound.entity("bodies",body);
        if(body<0 || target.isEmpty() || !target["enabled"].toBool(true)){
            error="请选取已绑定到有效刚性运动体的平面。";return false;
        }
        draft["pressureFace"]=ref;draft["bodyId"]=body;draft["pressureReverse"]=reverse;
        return MxMotionCore::applyPlanarPressure(assembly,bound,draft,error);
    }
};
}
