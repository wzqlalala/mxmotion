#include "TrialAssemblyMap.h"
#include "TrialPlacementSelection.h"
#include "TrialMates.h"
#include "mMeshData.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"
#include "TrialAdvanced.h"
#include "MxMeasurementSurface.h"
#include "MxMotionGeometry.h"
#include "MxMotionCadLinks.h"
#include "MotionModelStore.h"
#include "NativeMotionGeometry.h"

#include <BRep_Tool.hxx>
#include <BRep_Builder.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Vertex.hxx>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QSet>
#include <QTemporaryDir>
#include <QUuid>

namespace MxGeo {
namespace {
// 按 STEP 中的出现次序遍历，保留父级姿态。实体内部的壳不能再次作为零件。
void collectShapes(const TopoDS_Shape& shape,QVector<TopoDS_Shape>& out) {
    if(shape.ShapeType()==TopAbs_COMPOUND || shape.ShapeType()==TopAbs_COMPSOLID){
        for(TopoDS_Iterator it(shape);it.More();it.Next())collectShapes(it.Value(),out);
    }else if(shape.ShapeType()==TopAbs_SOLID || shape.ShapeType()==TopAbs_SHELL || shape.ShapeType()==TopAbs_FACE)
        out.append(shape);
}
bool partShapes(const TopoDS_Shape& shape,const QJsonArray& parts,QVector<TopoDS_Shape>& out,QString& error,bool matchPrefix){
    // 旧工程的槽位按实体顺序保存。只有记录了完整叶件边界才启用混合几何映射。
    if(parts.isEmpty() || !parts.first().toObject().contains("topologyFaces")){
        for(TopExp_Explorer it(shape,TopAbs_SOLID);it.More();it.Next())out.append(it.Current());
        return true;
    }
    QVector<TopoDS_Shape> shapes;
    collectShapes(shape,shapes);
    int at=0;
    for(const auto& entry:parts){
        // 首次装配前可能已新建零件。只有读完完整叶件后才可把剩余行视为新增件。
        if(matchPrefix && at==shapes.size())break;
        const auto meta=entry.toObject();
        const int faces=meta["topologyFaces"].toInt(-1);
        const int solids=meta["topologySolids"].toInt(-1);
        TopTools_IndexedMapOfShape mapped;
        int bodies=0;
        const int start=at;
        // 一个曲面零件可能由多个壳组成，需要保持原面顺序和同一个移动坐标系。
        while(at<shapes.size() && mapped.Extent()<faces){
            const auto& piece=shapes.at(at++);
            if(piece.ShapeType()==TopAbs_SOLID)++bodies;
            TopExp::MapShapes(piece,TopAbs_FACE,mapped);
            if(bodies>solids)break;
        }
        if(faces<=0 || mapped.Extent()!=faces || bodies!=solids){
            error=QString("零件「%1」与源几何不匹配，应有 %2 个实体、%3 个面，读取到 %4 个实体、%5 个面。")
                .arg(meta["name"].toString("未命名")).arg(solids).arg(faces).arg(bodies).arg(mapped.Extent());
            return false;
        }
        if(at==start+1)out.append(shapes.at(start));
        else {
            BRep_Builder builder;TopoDS_Compound combined;
            builder.MakeCompound(combined);
            for(int i=start;i<at;++i)builder.Add(combined,shapes.at(i));
            out.append(combined);
        }
    }
    if(at!=shapes.size()){error="源几何含未对应的实体或曲面，请检查零件结构。";return false;}
    return true;
}
bool readInstances(const QString& path,const MotionOcc::NativeMotionDocument& doc,QString& error,bool checkAssembly,
                   std::map<uint32_t,MxAssemblyDocument::Instance>& instances,QString& digest,
                   const QJsonArray& candidates={}) {
    instances.clear();digest.clear();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    // STEP 为文本交换格式。忽略平台换行差异，避免仓库换行转换误判几何替换。
    QFile source(path);
    if (path.isEmpty() || !source.open(QIODevice::ReadOnly | QIODevice::Text) || !hash.addData(&source)) {
        error="找不到运动模型引用的 STEP 文件。请检查相对路径或重新导出当前几何。";return false;
    }
    digest=QString::fromLatin1(hash.result().toHex());
    const auto gx=doc.root.value("geometryExchange").toObject();
    const auto parts=candidates.isEmpty()?gx["parts"].toArray():candidates;
    const bool retained=gx["assemblySource"].toString()==digest;
    TopoDS_Shape shape;
    if (!MxMotionCore::readMotionStep(path,shape,error,checkAssembly)) return false;
    try {
        QVector<TopoDS_Shape> shapes;
        if(!partShapes(shape,parts,shapes,error,!candidates.isEmpty()))return false;
        int slot=0;
        for (const auto& part:shapes) {
            const auto meta=parts.at(slot).toObject();
            ++slot;
            const int pid=slot;
            auto& row=instances[pid];
            row.protoId=pid;
            if(retained)row.featureSource=meta["featureSource"].toString();
            row.name=meta["name"].toString(QString("实体 %1").arg(pid));
            row.shape=part;
            TopExp::MapShapes(row.shape,TopAbs_FACE,row.faceMap);
            TopExp::MapShapes(row.shape,TopAbs_EDGE,row.edgeMap);
            TopTools_IndexedMapOfShape verts;
            TopExp::MapShapes(row.shape,TopAbs_VERTEX,verts);
            row.topoVertexPoints.resize(verts.Extent()+1);
            for (int j=1;j<=verts.Extent();++j) {
                const auto p=BRep_Tool::Pnt(TopoDS::Vertex(verts(j)));
                row.topoVertexPoints[j]={float(p.X()),float(p.Y()),float(p.Z())};
            }
        }
        if (!slot) {error="STEP 文件未包含可用的实体或曲面。";return false;}
        Poses transforms;
        if(!solveMates(doc,slot,transforms,error)) return false;
        for(auto it=transforms.cbegin();it!=transforms.cend();++it)
            instances.at(uint32_t(it.key())).worldTransform=it.value();
        return true;
    } catch (const Standard_Failure& fail) {
        error=QString("解析装配失败。%1").arg(QString::fromUtf8(fail.GetMessageString()));return false;
    }
}
}
bool MxAssemblyDocument::load(const QString& path,const MotionOcc::NativeMotionDocument& doc,QString& error,bool checkAssembly) {
    return readInstances(path,doc,error,checkAssembly,instances,digest);
}
}

namespace MxMotionExt {
namespace {
// 追加零件后，仅在原面、边的顺序和几何都一致时沿用已有运动副和测量的引用。
bool sameFeatures(const TopTools_IndexedMapOfShape& a,const TopTools_IndexedMapOfShape& b,bool faces){
    if(a.Extent()!=b.Extent())return false;
    for(int i=1;i<=a.Extent();++i){
        GProp_GProps x,y;
        if(faces){
            BRepGProp::SurfaceProperties(a(i),x);
            BRepGProp::SurfaceProperties(b(i),y);
        }else{
            BRepGProp::LinearProperties(a(i),x);
            BRepGProp::LinearProperties(b(i),y);
        }
        if(qAbs(x.Mass()-y.Mass())>1.e-6*qMax(1.,qAbs(x.Mass())) ||
           x.CentreOfMass().Distance(y.CentreOfMass())>1.e-5)return false;
    }
    return true;
}
}
bool prepareAssemblyGeometry(ModelData::mModelData* md,QString& error){
    if(!md || !md->getGeoEngineDataMgr() || !md->getMeshData()){
        error="请先新建或打开带实体零件的模型。";return false;
    }
    auto& rec=MotionModelStore::instance().ensure(md);
    const auto source=MotionModelStore::resolveSourceCadPath(rec);
    const auto& doc=rec.extDoc;
    auto gx=doc.root.value("geometryExchange").toObject();
    auto parts=gx.value("parts").toArray();
    const auto map=sourcePartMap(md,doc);
    const bool constrained=!doc.root.value("assemblyOffsets").toArray().isEmpty() ||
        !doc.root.value("assemblyPositions").toArray().isEmpty() || !gx.value("jointPlacements").toArray().isEmpty();
    auto& geometry=md->getGeoEngineDataMgr()->engine().geoCalculate();
    if(map.isEmpty() || (geometry.getAllGeoID(3).empty() && geometry.getAllGeoID(2).empty())){
        error="请先创建或导入含实体或曲面的零件。";return false;
    }
    // 旧版普通导出可能只列出了已绑定运动体的零件。该列表不代表 STEP 实体总数。
    if(!constrained && gx.value("instanceOrder")!="step" && !parts.isEmpty() &&
       !parts.first().toObject().contains("sourcePose"))parts=QJsonArray();
    if(!source.isEmpty() && parts.size()==map.size()){
        if(parts.first().toObject().contains("topologyFaces"))return true;
        // 已有的单实体工程无需补写叶件边界。仅打开装配面板不能改变其已求解输入快照。
        bool onlySolids=true;
        for(auto it=map.cbegin();it!=map.cend();++it){
            if(geometry.getAllGeoIDByPart(it.key(),3).size()!=1){onlySolids=false;break;}
        }
        if(onlySolids)return true;
    }
    if(source.isEmpty() && constrained){
        error="装配的原几何文件已丢失，请恢复配套的几何文件。";return false;
    }
    static QTemporaryDir cache(QDir::tempPath()+"/MxMotion-assembly-XXXXXX");
    if(!cache.isValid()){error="无法创建装配临时目录。";return false;}
    const auto stem=cache.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const auto path=stem+".step";
    const auto tree=Trial::assemblyStructure(md,doc);
    QMap<int,int> liveIds;
    for(auto i=map.cbegin();i!=map.cend();++i)liveIds.insert(i.value(),i.key());
    auto describe=[&](int slot,QJsonObject row){
        const int live=liveIds.value(slot,-1);
        if(row.value("name").toString().trimmed().isEmpty()){
            const auto name=md->getNameByPhyID(MxFunctions::Physical_Part,live).trimmed();
            row["name"]=name.isEmpty()?QString("零件"):name;
        }
        row["partId"]=slot;
        row["topologyFaces"]=int(geometry.getAllGeoIDByPart(live,2).size());
        row["topologySolids"]=int(geometry.getAllGeoIDByPart(live,3).size());
        QJsonArray path;
        QSet<int> seen;
        int group=tree.liveToGroup.value(live);
        while(group>0 && !seen.contains(group) && tree.branches.contains(group)){
            seen.insert(group);
            const auto& branch=tree.branches.constFind(group).value();
            path.prepend(QJsonObject{{"id",group},{"name",branch.title}});
            group=branch.parent;
        }
        if(!path.isEmpty())row["assemblyPath"]=path;
        return row;
    };
    const auto suffix=QFileInfo(source).suffix().toLower();
    QJsonArray candidates;
    if(!source.isEmpty() && (parts.size()==map.size() ||
       (parts.isEmpty() && !constrained && (suffix=="step" || suffix=="stp")))){
        for(int i=1;i<=map.size();++i)candidates.append(describe(i,parts.at(i-1).toObject()));
        // 原几何树下的全部叶件属于同一导入装配，可留到异步打开面板时回读。
        // 独立造形或追加导入的零件没有该共同父节点，先和源文件比对，不能直接纳入源件表。
        bool nestedAssembly=false;
        for(const auto& branch:tree.branches)
            if(tree.branches.size()>1 && !branch.parent && branch.leaves.size()==map.size()){nestedAssembly=true;break;}
        if(!parts.isEmpty() || nestedAssembly){
            gx["parts"]=candidates;gx["instanceOrder"]="step";
            rec.extDoc.root["geometryExchange"]=gx;
            return true;
        }
    }
    try{
        MxGeo::MxAssemblyDocument old;
        QString originalHash;
        if(!source.isEmpty()){
            auto original=doc;
            if(!parts.isEmpty() && !parts.first().toObject().contains("topologyFaces")){
                if(parts.size()>map.size()){error="原装配中的零件已删除或替换，请检查相关配合。";return false;}
                for(int i=0;i<parts.size();++i)parts[i]=describe(i+1,parts.at(i).toObject());
                gx["parts"]=parts;
                original.root["geometryExchange"]=gx;
            }
            if(!MxGeo::readInstances(source,original,error,false,old.instances,originalHash,candidates))return false;
            const int count=int(old.instances.size());
            if(count>map.size() || (!parts.isEmpty() && parts.size()!=count)){
                error="原装配中的零件已删除或替换，请检查相关配合。";return false;
            }
            if(parts.isEmpty())for(int i=1;i<=count;++i)
                parts.append(candidates.isEmpty()?describe(i,{}):candidates.at(i-1).toObject());
            if(count==map.size()){
                gx["parts"]=parts;gx["instanceOrder"]="step";
                rec.extDoc.root["geometryExchange"]=gx;
                return true;
            }
        }else parts=QJsonArray();
        const int previous=parts.size();
        // 只取旧 STEP 的初始实体。视口中已有的配合变换由求解器统一应用一次。
        BRep_Builder builder;
        TopoDS_Compound combined;
        builder.MakeCompound(combined);
        for(const auto& entry:old.instances)builder.Add(combined,entry.second.shape);
        for(int slot=previous+1;slot<=map.size();++slot){
            const int id=liveIds.value(slot,-1);
            parts.append(describe(slot,{}));
            if(!previous)continue;
            const auto extra=stem+"-part.step";
            if(!MotionModelStore::exportPartStepSync(md,extra,id,-1,30000)){
                error="无法读取新增零件，请完成当前几何操作后重试。";return false;
            }
            TopoDS_Shape part;
            const bool read=MxMotionCore::readMotionStep(extra,part,error,false);
            QFile::remove(extra);
            if(!read)return false;
            if(!TopExp_Explorer(part,TopAbs_FACE).More()){error="新增零件没有可用的面。";return false;}
            builder.Add(combined,part);
        }
        gx.remove("assemblySource");
        if(previous){
            if(!MxMotionCore::writeMotionStep(combined,path,error))return false;
            MxGeo::MxAssemblyDocument result;
            auto merged=doc;
            gx["parts"]=parts;
            merged.root["geometryExchange"]=gx;
            if(!result.load(path,merged,error,false))return false;
            if(int(result.instances.size())!=map.size()){error="新增几何读取不完整，请重新选择零件。";return false;}
            for(int i=1;i<=previous;++i){
                const auto* a=old.node(i);
                const auto* b=result.node(i);
                if(!sameFeatures(a->faceMap,b->faceMap,true) || !sameFeatures(a->edgeMap,b->edgeMap,false)){
                    error="追加零件时原几何发生变化，已保留原装配。请检查零件「"+a->name+"」。";return false;
                }
                auto item=parts.at(i-1).toObject();
                item["featureSource"]=a->featureSource.isEmpty()?originalHash:a->featureSource;
                parts[i-1]=item;
            }
            gx["assemblySource"]=result.sourceHash();
        }else if(!MotionModelStore::exportModelStepSync(md,path,-1,30000)){
            error="无法读取当前几何。请结束正在执行的造形操作后重试。";return false;
        }
    }catch(const Standard_Failure&){
        error="无法合并新增实体，原装配已保留。请检查新增零件的几何。";return false;
    }
    gx.remove("sourceCadHint");gx.remove("stepFile");
    gx.insert("parts",parts);gx.insert("instanceOrder","step");
    rec.extDoc.root["geometryExchange"]=gx;
    rec.sourceCadFilePath=path;
    return true;
}
bool prepareAddedAssemblyParts(ModelData::mModelData* md,QString& error){
    if(!md || !md->getMeshData() || !md->getGeoEngineDataMgr())return true;
    const auto& rec=MotionModelStore::instance().ensure(md);
    const auto gx=rec.extDoc.root.value("geometryExchange").toObject();
    const auto parts=gx.value("parts").toArray();
    const auto map=sourcePartMap(md,rec.extDoc);
    if(map.size()<=parts.size())return true;
    if(parts.isEmpty()){
        const auto ext=QFileInfo(MotionModelStore::resolveSourceCadPath(rec)).suffix().toLower();
        if(ext!="step" && ext!="stp")return true;
    }
    return prepareAssemblyGeometry(md,error);
}
QMap<int,int> sourcePartMap(ModelData::mModelData* md,const MotionOcc::NativeMotionDocument& doc) {
    QMap<int,int> map;
    // 与导入器使用同一组几何叶部件及其顺序。装配父节点不占用实体顺序。
    if(md && md->getMeshData() && md->getGeoEngineDataMgr()) {
        auto& geometry=md->getGeoEngineDataMgr()->engine().geoCalculate();
        int next=1;
        for(int id:md->getMeshData()->getAllPartIds())
            if(!geometry.getAllGeoIDByPart(id,3).empty() || !geometry.getAllGeoIDByPart(id,2).empty())
                map.insert(id,next++);
    }
    // 纯求解或独立读档时无工作台几何，以交换文件中的实例表为准。
    if(map.isEmpty()) {
        const auto parts=doc.root.value("geometryExchange").toObject()["parts"].toArray();
        for(int i=0;i<parts.size();++i)map.insert(parts.at(i).toObject()["partId"].toInt(i+1),i+1);
    }
    return map;
}
bool sourceBindings(ModelData::mModelData* md,MotionOcc::NativeMotionDocument& doc,
                    const MxGeo::MxAssemblyDocument& assembly,QString& error) {
    const auto map=sourcePartMap(md,doc);
    if(!map.isEmpty() && map.size()!=int(assembly.instances.size())){
        error="STEP 实体数与当前装配叶部件数不符。请检查装配或重新导出几何。";return false;
    }
    for(auto it=doc.bodyPartBindings.begin();it!=doc.bodyPartBindings.end();++it) {
        for(int& id:it.value()) {
            id=map.isEmpty()?id:map.value(id,-1);
            if(!assembly.node(id)) {
                error="运动体的几何实例已失效，请检查绑定。";return false;
            }
        }
    }
    return true;
}
bool prepareAdvanced(ModelData::mModelData* model,MotionOcc::NativeMotionInput& input,QString& error) {
    initAdvanced();
    auto& doc=input.document;
    // 访问缺省装配字段时不得向求解副本插入空值，否则回放会把原装配误判为已更改。
    bool needsGeometry=!doc.root.value("assemblyOffsets").toArray().isEmpty() || !doc.root.value("assemblyPositions").toArray().isEmpty();
    for (const auto& group:doc.root["motionData"].toObject()) {
        for (const auto& value:group.toArray()) {
            const auto row=value.toObject();
            if (row["enabled"].toBool(true) && (row.contains("pressureFace") || row.contains("surfaceRef") ||
                row.contains("featureRefA") || !row["cadReferences"].toObject().isEmpty())) {
                needsGeometry=true;break;
            }
        }
        if (needsGeometry) break;
    }
    if(!doc.root.value("geometryExchange").toObject()["jointPlacements"].toArray().isEmpty()){
        auto source=sourcePartMap(model,doc);
        const auto gx=doc.root.value("geometryExchange").toObject();
        MxGeo::Poses poses;
        if(!MxGeo::solveMates(doc,source.size(),poses,error))return false;
        QMap<int,int> original;
        for(auto value:gx["bindings"].toArray()){
            auto row=value.toObject();
            for(auto pid:row["partIds"].toArray())original[pid.toInt()]=row["bodyId"].toInt(-1);
        }
        for(auto id:poses.keys()){
            if(!original.contains(id))continue;
            const int part=doc.stepInstanceBindings?id:source.key(id,-1);
            if(!doc.bodyPartBindings.value(original[id]).contains(part)){
                error="可调零件的运动体归属已改变，请检查装配。";return false;
            }
        }
    }
    if (!needsGeometry) return true;
    MxGeo::MxAssemblyDocument assembly;
    const auto gx=doc.root.value("geometryExchange").toObject();
    QString file=gx["stepFile"].toString();
    if (!file.isEmpty() && QDir::isRelativePath(file)) file=QDir(doc.baseDirectory).filePath(file);
    if (!QFileInfo(file).isFile() && model)
        file=MotionModelStore::resolveSourceCadPath(MotionModelStore::instance().ensure(model));
    auto explain=[&] {
        // 即使实例数量改变、配合先失效，也要列出每一个需要修复的运动对象。
        auto copy=doc;
        auto reasons=MxMotionCore::refreshMotionCadLinks(assembly,copy,true);
        if(!reasons.isEmpty()) error+="\n"+reasons.join("\n");
        return false;
    };
    if (!assembly.load(file,doc,error)) return explain();
    auto work=doc;
    if(!sourceBindings(model,work,assembly,error))return explain();
    std::map<int,MotionOcc::Vector3d> centers;
    QMap<int,QVector3D> qtCenters;
    for (const auto& body:input.bodies) {
        const auto& p=body.properties.centerMm;
        centers[body.body.id]=p;
        qtCenters[body.body.id]=QVector3D(float(p[0]),float(p[1]),float(p[2]));
    }
    const auto problems=MxMotionCore::refreshMotionCadLinks(assembly,work,true,&qtCenters);
    if (!problems.isEmpty()) {error=problems.join('\n');return false;}
    if (!MxMotionCore::prepareMeasurementSurfaces(assembly,work,centers,error)) return false;
    std::shared_ptr<MotionOcc::NativeMotionGeometry> geo;
    for (const auto& item:work.collection("vectorForces")) {
        const auto row=item.toObject();
        if (!row.contains("pressureFace") || !row["enabled"].toBool(true)) continue;
        if (!geo) {
            geo=std::make_shared<MotionOcc::NativeMotionGeometry>();
            if (input.geometry) *geo=*input.geometry;
        }
        geo->preparedPressures[row["id"].toInt()]=row;
    }
    doc.root=work.root;
    if (geo) input.geometry=geo;
    return true;
}
}
