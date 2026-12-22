#include "MxMeasurementSurface.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "MxNextMotionBridge.h"
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <gp_Pln.hxx>
#include "Engine/NativePhysicalInput.h"
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <Poly_Triangulation.hxx>
#include <QCryptographicHash>
#include <QJsonArray>
#include <sstream>
#include <TopoDS_Iterator.hxx>

namespace MxMotionCore {
namespace {
TopoDS_Shape localShape(const MxGeo::MxAssemblyDocument& assembly,uint32_t nodeId,uint32_t index,bool edge) {
    const auto* node=assembly.node(nodeId);
    const auto* proto=node?assembly.prototype(node->protoId):nullptr;
    if(!proto || !index) return {};
    const auto& map=edge?proto->edgeMap:proto->faceMap;
    if(index>static_cast<uint32_t>(map.Extent())) return {};
    return BRepBuilderAPI_Copy(map(index),true,false).Shape();
}
// 几何检查状态会在读写或网格化后改变，不属于几何身份。只操作 localShape 的深拷贝。
void clearCheckState(TopoDS_Shape copy) {
    copy.Checked(false);
    for (TopoDS_Iterator it(copy); it.More(); it.Next()) clearCheckState(it.Value());
}
QString signature(const TopoDS_Shape& feature) {
    clearCheckState(feature);
    std::ostringstream data;
    data.imbue(std::locale::classic());
    BRepTools::Write(feature,data);
    return QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromStdString(data.str()),QCryptographicHash::Sha256).toHex());
}
}
QJsonObject measurementFeatureReference(const MxGeo::MxAssemblyDocument& assembly,const MxGeo::SmartPickHit& hit,bool edge) {
    if(!hit.isValid() || hit.topoKind!=(edge?MxGeo::TopoKind::Edge:MxGeo::TopoKind::Face)) return {};
    try {
        auto shape=localShape(assembly,hit.instanceNodeId,hit.subShapeIndex,edge);
        if(!shape.IsNull())
            return {{"nodeId",int(hit.instanceNodeId)},{edge?"edgeId":"faceId",int(hit.subShapeIndex)},{"signature",signature(shape)}};
    } catch(const Standard_Failure&) {}
    return {};
}
QJsonObject measurementSurfaceReference(const MxGeo::MxAssemblyDocument& assembly,const MxGeo::SmartPickHit& hit) {
    return measurementFeatureReference(assembly,hit,false);
}

bool applyPlanarPressure(const MxGeo::MxAssemblyDocument& assembly,const MotionOcc::NativeMotionDocument& doc,
                         QJsonObject& force,QString& error) {
    error.clear();
    auto fail=[&](const QString& message) {error=message;return false;};
    const auto ref=force.value("pressureFace").toObject();
    const int node=ref.value("nodeId").toInt(-1),index=ref.value("faceId").toInt(-1);
    if(node<=0 || index<=0) return fail("请选择一个已归入刚性运动体的平面。");
    if(!assembly.node(node)) return fail("受压面的实例已删除，请重新选面。");
    const int body=force.value("bodyId").toInt(-1);
    if(body<0 || !doc.bodyPartBindings.value(body).contains(node))
        return fail("受压面所属运动体已改变或尚未指定，请先绑定刚性运动体，再重新选面。");
    for(auto it=doc.bodyPartBindings.cbegin();it!=doc.bodyPartBindings.cend();++it)
        if(it.key()!=body && it.value().contains(node)) return fail("受压面同时属于多个运动体，请先消除重复绑定。");
    for(const auto* group:{"autoFlexBodies","importedMnfBodies"})
        for(const auto& obj:doc.collection(group)) {
            const auto flex=obj.toObject();
            if(flex.value("enabled").toBool(true) && flex.value("targetBodyId").toInt(-1)==body)
                return fail("平面压力按刚体等效合力计算。柔性体的面分布载荷需用结构模型求解。");
        }
    try {
        auto copy=localShape(assembly,uint32_t(node),uint32_t(index),false);
        if(copy.IsNull() || ref.value("signature").toString()!=signature(copy))
            return fail("受压面已删除或改变，请重新拾取。");
        const auto face=TopoDS::Face(copy);
        const BRepAdaptor_Surface surface(face);
        if(surface.GetType()!=GeomAbs_Plane)
            return fail("所选面为曲面。均布压力需要一个平面。");
        if(face.Orientation()!=TopAbs_FORWARD && face.Orientation()!=TopAbs_REVERSED)
            return fail("受压面朝向不确定，请改选有明确法向的边界面。");

        // 在原有修剪边界上积分，孔洞不计入面积。两个单位切向在装配坐标中的叉积给出面积倍率。
        GProp_GProps props;
        BRepGProp::SurfaceProperties(face,props);
        const auto matrix=assembly.effectiveWorldMatrix(uint32_t(node));
        const auto point=props.CentreOfMass();
        const auto center=matrix.map(QVector3D(float(point.X()),float(point.Y()),float(point.Z())));
        const auto plane=surface.Plane();
        auto tangent=[&](const gp_Dir& dir) {
            return matrix.mapVector(QVector3D(float(dir.X()),float(dir.Y()),float(dir.Z())));
        };
        const auto u=tangent(plane.XAxis().Direction()),v=tangent(plane.YAxis().Direction());
        auto normal=QVector3D::crossProduct(u,v);
        if(QVector3D::dotProduct(normal,tangent(plane.Axis().Direction()))<0) normal=-normal;
        if(face.Orientation()==TopAbs_REVERSED) normal=-normal;
        const bool aero=force.value("loadType")=="Aerodynamic";
        if(force.value("pressureReverse").toBool()==aero) normal=-normal;
        const double area=std::abs(props.Mass())*normal.length();
        if(!std::isfinite(area) || area<=1.e-12 || normal.lengthSquared()<=1.e-16f ||
           !std::isfinite(matrix.determinant()) || matrix.determinant()==0.f)
            return fail("受压面退化或装配变换无效。");
        normal.normalize();
        if(aero) {
            const auto vec=[](QVector3D p) {return QJsonObject{{"x",p.x()},{"y",p.y()},{"z",p.z()}};};
            force["pressureAreaMm2"]=area;
            force["actionBodyId"]=body;
            force["actionPoint"]=vec(center);
            force["origin"]=vec(center);
            force["direction"]=vec(normal);
            force["directionMode"]="BodyFixed";
            auto cfg=force["aerodynamics"].toObject();
            cfg["referenceAreaM2"]=area*1.e-6;
            force["aerodynamics"]=cfg;
            return true;
        }
        const bool formula=force.value("magnitudeMode")=="Expression";
        const auto input=force.value("pressureExpression").toString().trimmed();
        const double pressure=force.value("pressureMPa").toDouble();
        if(!formula && (!force.value("pressureMPa").isDouble() || !std::isfinite(pressure*area) || pressure<0.))
            return fail("请填写非负压力。改变施力方向时请使用反向开关。");
        if(formula && input.isEmpty()) return fail("请填写压力函数，目标单位为 MPa。");
        if(formula && MotionOcc::usesPhysicalInput(input) && !MotionOcc::checkPhysicalInput(input,"MPa",doc,&error))
            return false;
        // 1 MPa = 1 N/mm²。使用已有随体力，不再叠加第二份面载荷。
        const auto vec=[](QVector3D p) {return QJsonObject{{"x",p.x()},{"y",p.y()},{"z",p.z()}};};
        force["pressureAreaMm2"]=area;
        force["loadType"]="Force";
        force["actionBodyId"]=body;
        force["actionPoint"]=vec(center);
        force["origin"]=vec(center);
        force["direction"]=vec(normal);
        force["directionMode"]="BodyFixed";
        force["magnitude"]=formula?0.:pressure*area;
        force["expression"]=formula?"("+input+")*"+QString::number(area,'g',17)+
            (MotionOcc::usesPhysicalInput(input)?"[mm^2]":""):QString();
        return true;
    } catch(const Standard_Failure&) {
        return fail("无法读取平面的面积、形心或方向，请重新选面。");
    }
}

bool prepareMeasurementSurfaces(const MxGeo::MxAssemblyDocument& assembly,MotionOcc::NativeMotionDocument& doc,
                                const std::map<int,MotionOcc::Vector3d>& centers,QString& error) {
    auto prepared=doc;
    for(const auto& item:doc.collection("sensors")) {
        auto sensor=item.toObject();
        const auto var=sensor.value("variable").toString();
        const bool edgeB=var=="PointEdgeDistance" || var=="EdgeEdgeDistance";
        const bool needA=var=="FaceFaceDistance" || var=="EdgeFaceDistance" || var=="EdgeEdgeDistance";
        if(!sensor.value("enabled").toBool(true) || sensor.value("sensorType")!="Distance" ||
           (!edgeB && !needA && var!="SurfaceDistance")) continue;
        const double chord=sensor.value("surfaceDeflectionMm").toDouble(.02);
        auto resolve=[&](bool sideA,bool edge) {
            const QString key=sideA?"featureTrianglesA":"surfaceTriangles";
            const auto ref=sensor.value(sideA?"featureRefA":"surfaceRef").toObject();
            if(ref.isEmpty() && !sensor.value(key).toArray().isEmpty()) return true;
            const int nodeId=ref.value("nodeId").toInt(-1);
            const int body=sensor.value(sideA?"pointA":"pointB").toObject().value("bodyId").toInt(-1);
            auto fail=[&](const QString& why){
                error=QStringLiteral("测量「%1」的 %2 端%3，请重新拾取%4。")
                    .arg(sensor.value("name").toString(),sideA?"A":"B",why,edge?"有限边":"有限面");
                return false;
            };
            if(nodeId<0 || !ref.contains(edge?"edgeId":"faceId")) return fail("缺少有效几何");
            int bound=-1;
            for(auto it=doc.bodyPartBindings.cbegin();it!=doc.bodyPartBindings.cend();++it)
                if(it.value().contains(nodeId)) {
                    if(bound!=-1) return fail("同时属于多个运动体");
                    bound=it.key();
                }
            if(body!=bound || (body>=0 && !centers.count(body))) return fail("所属体已改变");
            if(!(chord>0) || !std::isfinite(chord)) return fail("离散弦高无效");
            try {
                auto shape=localShape(assembly,nodeId,ref.value(edge?"edgeId":"faceId").toInt(),edge);
                if(shape.IsNull() || signature(shape)!=ref.value("signature").toString()) return fail("引用失效或几何已改变");
                const auto world=assembly.effectiveWorldMatrix(nodeId);
                const auto com=body<0?MotionOcc::Vector3d{}:centers.at(body);
                auto toBody=[&](const gp_Pnt& p){
                    QJsonArray xyz;
                    for(int k=0;k<3;++k)
                        xyz.append(world(k,0)*p.X()+world(k,1)*p.Y()+world(k,2)*p.Z()+world(k,3)-com[k]);
                    return xyz;
                };
                QJsonArray data;
                if(edge) {
                    BRepAdaptor_Curve curve(TopoDS::Edge(shape));
                    GCPnts_QuasiUniformDeflection polyline(curve,chord);
                    if(!polyline.IsDone() || polyline.NbPoints()<2) return fail("无法离散曲线");
                    for(int i=2;i<=polyline.NbPoints();++i) {
                        const auto p=polyline.Value(i-1),q=polyline.Value(i);
                        if(p.SquareDistance(q)<1.e-24) continue;
                        auto end=toBody(q);
                        data.append(QJsonArray{toBody(p),end,end});
                    }
                } else {
                    auto face=TopoDS::Face(shape);
                    BRepMesh_IncrementalMesh mesh(face,chord,false,.18,false);
                    TopLoc_Location location;
                    const auto triangles=BRep_Tool::Triangulation(face,location);
                    if(!mesh.IsDone() || triangles.IsNull()) return fail("无法离散曲面");
                    for(int i=1;i<=triangles->NbTriangles();++i) {
                        int a,b,c;triangles->Triangle(i).Get(a,b,c);
                        auto u=triangles->Node(a),v=triangles->Node(b),w=triangles->Node(c);
                        if(gp_Vec(u,v).Crossed(gp_Vec(u,w)).SquareMagnitude()<1e-24) continue;
                        data.append(QJsonArray{toBody(u.Transformed(location.Transformation())),
                            toBody(v.Transformed(location.Transformation())),toBody(w.Transformed(location.Transformation()))});
                    }
                }
                if(data.isEmpty()) return fail("离散后没有有效几何");
                sensor[key]=data;
            } catch(const Standard_Failure&) {return fail("无法读取几何");}
            return true;
        };
        if((needA && !resolve(true,var!="FaceFaceDistance")) || !resolve(false,edgeB)) return false;
        MxNextMotionBridge::upsertEntity(prepared,"sensors",sensor);
    }
    doc=std::move(prepared);
    return true;
}
} // namespace MxMotionCore
