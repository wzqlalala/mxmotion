#include "MotionMigrationVisuals.h"
#include "MotionModalScene.h"
#include "Import/MotionSheave.h"
#include "Import/MotionMigration.h"
#include <QCryptographicHash>
#include <TopExp_Explorer.hxx>

#include "Advanced/MxMotionGeometry.h"
#include "MotionExtentFit.h"
#include "MotionModelStore.h"
#include "mGeoManager.h"
#include "mGeoPartManager.h"
#include "mGeoNeutralDataManager.h"
#include "mGlobalSignals.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mMeshData.h"
#include "mModelData.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <BRep_Builder.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Quaternion.hxx>
#include <gp_GTrsf.hxx>
#include <cmath>
#include <set>
#include <algorithm>

namespace MxMotionExt::Migration {
namespace {
using MotionOcc::NativeMotionDocument;

QJsonArray shapes(const NativeMotionDocument& doc)
{
    return doc.root["modelMigration"].toObject()["shapes"].toArray();
}

// 复原时仅在受控临时位置写入已校验的二进制内容，不使用工程中的原始路径。
TopoDS_Shape restoreStep(const QJsonArray& pieces,QTemporaryDir& work,qint64& available,int& count,QString& error)
{
    if (pieces.isEmpty() || count+qint64(pieces.size())>5000) {
        error=QStringLiteral("请为每个外形指定实体文件，文件总数不能超过 5000");return {};
    }
    BRep_Builder builder;
    TopoDS_Compound all;
    builder.MakeCompound(all);
    for (const auto& entry:pieces) {
        const auto piece=entry.toObject();
        const auto encoded=piece["step"].toString();
        if (encoded.isEmpty() || encoded.size()>4*((available+2)/3)) {
            error=QStringLiteral("嵌入几何缺失或超过 32 MB");return {};
        }
        const auto bytes=QByteArray::fromBase64(encoded.toLatin1());
        if (bytes.size()>available || bytes.toBase64()!=encoded.toLatin1() ||
            QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()!=piece["digest"].toString().toLatin1()) {
            error=QStringLiteral("嵌入几何内容已改变，请重新关联");return {};
        }
        available-=bytes.size();
        if (!validStepData(bytes,error)) return {};
        const auto path=work.filePath(QString("item%1.stp").arg(++count));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.flush()) {
            error=QStringLiteral("无法准备实体文件，请检查临时目录");return {};
        }
        file.close();
        TopoDS_Shape shape;
        if (!MxMotionCore::readMotionStep(path,shape,error,false) || shape.IsNull()) return {};
        TopExp_Explorer solids(shape,TopAbs_SOLID);
        if (!solids.More() || TopExp_Explorer(shape,TopAbs_FACE,TopAbs_SOLID).More()) {
            error=QStringLiteral("所选文件包含独立曲面或没有实体，请导出封闭实体");return {};
        }
        for (;solids.More();solids.Next()) builder.Add(all,solids.Current());
    }
    return all;
}

// 解析几何按自身局部轴构造，再一次性转换到建模坐标。禁止由外形反推用户显式给定的惯量。
TopoDS_Shape solid(const QJsonObject& item)
{
    const auto dim=item.value("dimensions").toArray();
    const auto c=item.value("center").toObject(),q=item.value("rotation").toObject();
    const auto kind=item.value("kind").toString();
    if (dim.size()!=3) return {};
    for (const auto& d:dim)
        if (!std::isfinite(d.toDouble()) || d.toDouble()<=1.e-6 || d.toDouble()>1.e10) return {};
    for (const auto* key:{"x","y","z"})
        if (!c[key].isDouble() || !q[key].isDouble() || std::abs(c[key].toDouble())>1.e12) return {};
    if (!q["w"].isDouble()) return {};
    gp_Quaternion rotation(q["x"].toDouble(),q["y"].toDouble(),q["z"].toDouble(),q["w"].toDouble());
    if (std::abs(rotation.Norm()-1.)>1.e-7) return {};
    const double x=dim.at(0).toDouble(),y=dim.at(1).toDouble(),z=dim.at(2).toDouble();
    TopoDS_Shape local;
    if (kind=="BOX") {
        local=BRepPrimAPI_MakeBox(gp_Pnt(-x/2,-y/2,-z/2),x,y,z).Shape();
    } else if (kind=="CYLINDER" && x==y) {
        local=BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0,0,-z/2),gp_Dir(0,0,1)),x,z).Shape();
    } else if (kind=="CYLINDER_SECTOR" && x==y) {
        const double sweep=item["sweepRad"].toDouble();
        if (!std::isfinite(sweep) || std::abs(sweep)<1.e-7 || std::abs(sweep)>=2.*std::acos(-1.)) return {};
        const double start=std::min(0.,sweep);
        const gp_Ax2 axis(gp_Pnt(0,0,-z/2),gp_Dir(0,0,1),gp_Dir(std::cos(start),std::sin(start),0));
        local=BRepPrimAPI_MakeCylinder(axis,x,z,std::abs(sweep)).Shape();
    } else if (kind=="PULLEY" && x==y && item["ringProfile"].toBool()) {
        const GroovedRim rim{x,z,item["depth"].toDouble(),item["rootRadius"].toDouble(),
                             item["grooveAngleRad"].toDouble()};
        if (!rim.valid()) return {};
        const auto profile=rim.section();
        BRepBuilderAPI_MakePolygon outline;
        outline.Add(gp_Pnt(rim.bore(),0,-z*.5));
        for (auto it=profile.rbegin();it!=profile.rend();++it)
            outline.Add(gp_Pnt(it->x,0,-it->y));
        for (const auto& p:profile) outline.Add(gp_Pnt(p.x,0,p.y));
        outline.Add(gp_Pnt(rim.bore(),0,z*.5));
        outline.Close();
        if (!outline.IsDone()) return {};
        BRepBuilderAPI_MakeFace radial(outline.Wire());
        if (!radial.IsDone()) return {};
        const auto annulus=BRepPrimAPI_MakeRevol(radial.Face(),gp_Ax1(gp_Pnt(),gp_Dir(0,0,1)),true).Shape();
        BRepBuilderAPI_MakePolygon marker;
        for (const auto& p:rim.indicator()) marker.Add(gp_Pnt(p.x,p.y,-.5*rim.flagWidth()));
        marker.Close();
        if (!marker.IsDone()) return {};
        BRepBuilderAPI_MakeFace plate(marker.Wire());
        if (!plate.IsDone()) return {};
        const auto flag=BRepPrimAPI_MakePrism(plate.Face(),gp_Vec(0,0,rim.flagWidth())).Shape();
        TopoDS_Compound wheel;
        BRep_Builder builder;
        builder.MakeCompound(wheel);
        builder.Add(wheel,annulus);
        builder.Add(wheel,flag);
        local=wheel;
    } else if (kind=="PULLEY" && x==y) {
        // 显式质量和旧工程保留原有轮廓，圆底槽与两侧直边相切。
        const double depth=item["depth"].toDouble(),r=item["rootRadius"].toDouble();
        const double angle=item["grooveAngleRad"].toDouble();
        if (!(depth>0 && depth<x && r>0 && angle>0 && angle<.5*std::acos(-1.))) return {};
        const double gap=r*std::cos(angle);
        const double web=depth-r*(1-std::sin(angle));
        const double side=gap+web*std::tan(angle);
        if (!(web>0 && side<.5*z)) return {};
        const gp_Pnt bottom(x-depth,0,0),a(x-web,0,-gap),b(x-web,0,gap);
        const gp_Pnt origin(0,0,-.5*z),left(x,0,-.5*z),start(x,0,-side);
        const gp_Pnt finish(x,0,side),right(x,0,.5*z),top(0,0,.5*z);
        BRepBuilderAPI_MakeWire section;
        auto edge=[&](const gp_Pnt& i,const gp_Pnt& j) {section.Add(BRepBuilderAPI_MakeEdge(i,j).Edge());};
        edge(origin,left);edge(left,start);edge(start,a);
        GC_MakeArcOfCircle root(a,bottom,b);
        if (!root.IsDone()) return {};
        section.Add(BRepBuilderAPI_MakeEdge(root.Value()).Edge());
        edge(b,finish);edge(finish,right);edge(right,top);edge(top,origin);
        if (!section.IsDone()) return {};
        BRepBuilderAPI_MakeFace face(section.Wire());
        if (!face.IsDone()) return {};
        local=BRepPrimAPI_MakeRevol(face.Face(),gp_Ax1(gp_Pnt(),gp_Dir(0,0,1)),true).Shape();
    } else if (kind=="SPHERE" && x==y && x==z) {
        local=BRepPrimAPI_MakeSphere(x).Shape();
    } else if (kind=="ELLIPSOID") {
        gp_GTrsf resize;
        resize.SetVectorialPart(gp_Mat(x,0,0,0,y,0,0,0,z));
        local=BRepBuilderAPI_GTransform(BRepPrimAPI_MakeSphere(1.).Shape(),resize,true).Shape();
    } else if (kind=="LINK") {
        // 与质量积分的二十段端部一致，边界经过两个标记点外缘。
        BRepBuilderAPI_MakePolygon section;
        for (int end:{1,-1}) for (int n=0;n<=10;++n) {
            const double angle=(18*n+(end>0?-90:90))*std::acos(-1.)/180.;
            section.Add(gp_Pnt(end*x/2+y/2*std::cos(angle),y/2*std::sin(angle),-z/2));
        }
        section.Close();
        if (!section.IsDone()) return {};
        const auto face=BRepBuilderAPI_MakeFace(section.Wire()).Face();
        local=BRepPrimAPI_MakePrism(face,gp_Vec(0,0,z)).Shape();
    } else return {};
    gp_Trsf pose;
    pose.SetRotation(rotation);
    pose.SetTranslationPart(gp_Vec(c["x"].toDouble(),c["y"].toDouble(),c["z"].toDouble()));
    return BRepBuilderAPI_Transform(local,pose,false).Shape();
}

void clearParts(ModelData::mModelData* model,const std::set<int>& created)
{
    if (created.empty() || !model || !model->getGeoManager()) return;
    auto* manager=model->getGeoManager();
    auto* parts=manager->getGeoPartMgr();
    auto* data=parts?parts->dataManager():nullptr;
    manager->deletePart(created);
    if (model->getMeshData()) model->getMeshData()->deleteGeoPart(created);
    MxFunctions::mGlobalSignals::getInstance()->deletePartSig(created);
    for (int id:created) {
        if (parts && parts->getPartList().contains(id)) parts->removePart(id);
        if (data && data->findPart(id)) data->removePart(id);
    }
}

bool empty(ModelData::mModelData* md)
{
    auto* manager=md && md->getGeoManager()?md->getGeoManager()->getGeoPartMgr():nullptr;
    return manager && manager->getPartList().empty() && md->getMeshData() &&
           md->getMeshData()->getAllPartIds().empty();
}

} // namespace

bool prepareImportedSolids(const NativeMotionDocument& doc,PreparedSolids& prepared,QString& error)
{
    prepared.paths.clear();
    if (!ModalScene::prepare(doc,error)) return false;
    const auto items=shapes(doc);
    if (items.isEmpty()) return true;
    auto fail=[&](const QString& message) {error=message;return false;};
    if (items.size()>5000) {
        error=QStringLiteral("外形超过一次装载上限，请按子系统分别导入");
        return false;
    }
    try {
        int count=0;
        qint64 available=32*1024*1024;
        // 先完成全部形状与交换文件检查，再写入空模型。每个运动体独立成件，不依赖第三方零件排序。
        auto& work=prepared.work;
        if (!work.isValid()) return fail(QStringLiteral("无法建立几何临时目录"));
        QMap<int,TopoDS_Compound> grouped;
        BRep_Builder builder;
        for (const auto& value:items) {
            const auto item=value.toObject();
            const int id=item.value("bodyId").toInt(-1);
            if (id<0 || doc.entity("bodies",id).isEmpty()) return fail(QStringLiteral("外形所属的运动体已不存在"));
            QString issue;
            auto shape=item["kind"]=="STEP"?restoreStep(item["pieces"].toArray(),work,available,count,issue):solid(item);
            if (!shape.IsNull() && item["kind"]=="STEP" && item.contains("initialTransform")) {
                const auto transform=item["initialTransform"].toObject();
                const auto c=transform["shift"].toObject(),q=transform["rotation"].toObject();
                for (const auto* key:{"x","y","z"})
                    if (!c[key].isDouble() || !q[key].isDouble() || std::abs(c[key].toDouble())>1.e12)
                        return fail(QStringLiteral("装配初态的位置或方向无效"));
                gp_Quaternion rot(q["x"].toDouble(),q["y"].toDouble(),q["z"].toDouble(),q["w"].toDouble());
                if (!q["w"].isDouble() || std::abs(rot.Norm()-1.)>1.e-7) return fail(QStringLiteral("装配初始旋转无效"));
                gp_Trsf pose;
                pose.SetRotation(rot);
                pose.SetTranslationPart(gp_Vec(c["x"].toDouble(),c["y"].toDouble(),c["z"].toDouble()));
                shape=BRepBuilderAPI_Transform(shape,pose,false).Shape();
            }
            if (!issue.isEmpty()) return fail(item["name"].toString()+QStringLiteral("　")+issue);
            if (shape.IsNull() || !BRepCheck_Analyzer(shape).IsValid())
                return fail(QStringLiteral("不能创建外形 %1，请检查尺寸和方向").arg(item.value("name").toString()));
            if (!grouped.contains(id)) builder.MakeCompound(grouped[id]);
            builder.Add(grouped[id],shape);
        }
        auto& parts=prepared.paths;
        for (auto it=grouped.cbegin();it!=grouped.cend();++it) {
            const auto path=work.filePath(QString::number(it.key())+".step");
            QString why;
            if (!MxMotionCore::writeMotionStep(it.value(),path,why)) return fail(why);
            parts.insert(it.key(),path);
        }
        return true;
    } catch (...) {
        return fail(QStringLiteral("无法读取实体，请检查外形、单位和文件完整性"));
    }
}

bool buildImportedSolids(ModelData::mModelData* md,NativeMotionDocument& doc,QString& error,const PreparedSolids* prepared)
{
    const auto items=shapes(doc);
    if (items.isEmpty()) return true;
    if (!empty(md) || !md->getGeoEngineDataMgr()) {
        error=QStringLiteral("目标模型已有零件，不能自动更改几何关联");
        return false;
    }
    std::set<int> inserted;
    auto& engine=md->getGeoEngineDataMgr()->engine();
    auto* manager=md->getGeoManager();
    auto fail=[&](const QString& message){
        clearParts(md,inserted);
        error=message;
        return false;
    };
    try {
        PreparedSolids work;
        if (!prepared) {
            if (!prepareImportedSolids(doc,work,error)) return false;
            prepared=&work;
        }
        const auto& parts=prepared->paths;
        if (parts.isEmpty()) return fail(QStringLiteral("缺少已检查的外形"));
        QMap<int,QVector<int>> bindings;
        for (auto it=parts.cbegin();it!=parts.cend();++it) {
            const auto name=doc.entity("bodies",it.key())["name"].toString();
            const auto label=manager->getGeoPartMgr()->uniquePartName(name.isEmpty()?QStringLiteral("运动体外形"):name);
            const auto result=engine.importStepShapeAsPart(it.value().toUtf8().toStdString(),label);
            const auto pid=result.primaryObject.id.id;
            if (!result.succeeded() || !result.primaryObject.isValid() || !inserted.insert(pid).second)
                return fail(QStringLiteral("无法写入部件 %1，请检查几何及临时目录").arg(label));
            bindings[it.key()]={pid};
        }
        manager->showImportedParts(inserted);
        const auto actual=md->getMeshData()->getAllPartIds();
        for (const int id:inserted) {
            if (std::find(actual.begin(),actual.end(),id)==actual.end() || engine.calcGetAllGeoIDByPart(id,3).empty())
                return fail(QStringLiteral("外形未形成完整实体，已撤回本次几何"));
        }
        // 撤销重做时，几何引擎可分配新的部件号。只认当前调用返回的确定绑定。
        auto data=doc.root["motionData"].toObject();
        auto bodies=data.value("bodies").toArray();
        for (int i=0;i<bodies.size();++i) {
            auto body=bodies.at(i).toObject();
            body.remove("geoEntityNames");
            body.remove("geoEntityIds");
            bodies[i]=body;
        }
        data["bodies"]=bodies;
        doc.root["motionData"]=data;
        doc.bodyPartBindings=bindings;
        doc.ownsTopologyCad=true;
        return true;
    } catch (...) {
        return fail(QStringLiteral("几何构造未完成，请检查外形尺寸和本机几何组件"));
    }
}

bool restoreImportEdit(ModelData::mModelData* md,const NativeMotionDocument& current,
                       NativeMotionDocument& target,bool redo,QString& error)
{
    const auto expected=shapes(redo?target:current);
    if (expected.isEmpty()) return true;
    if (redo) return buildImportedSolids(md,target,error);
    std::set<int> owned;
    for (const auto& item:expected) {
        const auto ids=current.bodyPartBindings.value(item.toObject().value("bodyId").toInt(-1));
        if (ids.size()!=1) {
            error=QStringLiteral("几何关联已经变化，无法撤销原始导入");
            return false;
        }
        owned.insert(ids.first());
    }
    if (!md || !md->getMeshData() || !md->getGeoManager()) return false;
    const auto all=md->getMeshData()->getAllPartIds();
    if (owned!=std::set<int>(all.begin(),all.end())) {
        error=QStringLiteral("模型内的部件已经变化，请先撤销几何编辑");
        return false;
    }
    clearParts(md,owned);
    if (!empty(md)) {
        error=QStringLiteral("未能移除本次导入的所有部件");
        return false;
    }
    return true;
}
} // namespace MxMotionExt::Migration
