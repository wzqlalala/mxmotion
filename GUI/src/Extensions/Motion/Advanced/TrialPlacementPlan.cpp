#pragma execution_character_set("utf-8")
#include "TrialPlacementPlan.h"
#include "MxMotionCadLinks.h"
#include "TrialAssemblyMap.h"
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <cmath>

namespace MxMotionExt::Trial {
using namespace MxGeo;
namespace {
bool differs(const QMatrix4x4& a,const QMatrix4x4& b) {
    for(int c=0;c<4;++c)if((a.column(c)-b.column(c)).length()>1.e-4)return true;
    return false;
}
QString instanceName(const MxAssemblyDocument& a,int id) {
    const auto* item=a.node(id);
    return item?item->name:QString("零件");
}
}
bool loadPlacementShape(const QString& path,const MotionOcc::NativeMotionDocument& doc,
                        PlacementSource& source,QString& error) {
    // 定位仅依赖叶件边界、包围盒和所选几何，无需对整套装配做实体闭合性检查。
    if(!source.assembly.load(path,doc,error,false))return false;
    try {
        // 只计算一次初始包围盒。预览过程中使用同一批几何与相对初始模型的位姿。
        for (const auto& p : source.assembly.instances) {
            Bnd_Box box;
            BRepBndLib::AddOptimal(p.second.shape,box,false,false);
            if(box.IsVoid() || box.IsOpen())continue;
            const auto lo=box.CornerMin(),hi=box.CornerMax();
            source.centers[int(p.first)]=QVector3D(float((hi.X()+lo.X())*.5),float((hi.Y()+lo.Y())*.5),float((hi.Z()+lo.Z())*.5));
        }
    } catch(const Standard_Failure&) {error="无法计算所选零件的包围盒。";return false;}
    return true;
}
bool placementFrame(const PlacementSource& src,const MotionOcc::NativeMotionDocument& doc,
                    const QVector<int>& ids,int frame,PlacementFrame& result,QString& issue) {
    result={};issue.clear();
    if(ids.isEmpty()){issue="选择要移动的零件。多选时保持零件之间的相对位置。";return false;}
    for(int id:ids) {
        if(!src.centers.contains(id)){issue="所选零件已失效，请重新选择。";return false;}
        result.center+=src.assembly.effectiveWorldMatrix(id).map(src.centers[id]);
    }
    result.center/=float(ids.size());
    if(frame==-1) {
        const int first=ids.front();
        const auto transform=src.assembly.effectiveWorldMatrix(first)*sourcePose(doc,first);
        result.origin=transform.map(QVector3D());
        for(int i=0;i<3;++i)result.axes.setColumn(i,QVector4D(transform.column(i).toVector3D().normalized(),0));
    } else if(frame>0) {
        bool found=false;
        for(const auto& v:doc.root["assemblyDatums"].toArray()) {
            const auto d=v.toObject();
            if(d["id"].toInt()!=frame || d["type"].toInt()!=2)continue;
            result.origin=readPoint(d["origin"]);
            const auto z=readPoint(d["z"]).normalized();
            const auto y=QVector3D::crossProduct(z,readPoint(d["x"])).normalized();
            result.axes.setColumn(0,QVector4D(QVector3D::crossProduct(y,z),0));
            result.axes.setColumn(1,QVector4D(y,0));result.axes.setColumn(2,QVector4D(z,0));
            found=true;break;
        }
        if(!found){issue="所选基准坐标系已删除。";return false;}
    }
    if(!std::isfinite(result.axes.determinant()) || std::abs(result.axes.determinant()-1)>1.e-4){
        issue="参考坐标系的方向无效，请检查 X 和 Z 轴。";return false;
    }
    return true;
}

bool placedDocument(const PlacementSource& src,const MotionOcc::NativeMotionDocument& doc,
                    const QVector<int>& ids,const QMatrix4x4& delta,PlacementDraft& result,QString& issue,bool constrainedDrag) {
    result={};issue.clear();
    const auto chosen=ids.toList().toSet();
    if(chosen.isEmpty() || chosen.size()!=ids.size()){issue="请选择有效且不重复的零件。";return false;}
    if(!differs(delta,QMatrix4x4()))return false;
    for(const auto item:doc.root["assemblyOffsets"].toArray()){
        const auto mate=item.toObject();
        const auto id=mate["moving"].toInt();
        if(chosen.contains(id) && !mate.value("suppressed").toBool() && mate["type"].toInt()==Fixed){
            issue=instanceName(src.assembly,id)+" 已固定。请先在装配配合中解除固定。";return false;
        }
    }
    for(const auto& item:doc.root["geometryExchange"].toObject()["jointPlacements"].toArray())
        for(const auto part:item.toObject()["partIds"].toArray())
            if(chosen.contains(part.toInt())){
                issue=instanceName(src.assembly,part.toInt())+" 由铰点定位，请调整铰点坐标。";return false;
            }
    Poses targets;
    QJsonArray positions;
    for(const auto& item:doc.root["assemblyPositions"].toArray())
        if(!chosen.contains(item.toObject()["instance"].toInt()))positions.append(item);
    for(int id:ids) {
        if(!src.assembly.node(id)){issue="所选零件已失效。";return false;}
        const auto next=delta*src.assembly.effectiveWorldMatrix(id);
        targets[id]=next;
        // 保留单位矩阵作为配合投影的原始自由度，避免跨过初始位置时跳转到旧位姿。
        positions.append(QJsonObject{{"instance",id},{"transform",matrixArray(next)}});
    }
    auto copy=doc;copy.root["assemblyPositions"]=positions;
    Poses calculated;
    if(!solveDrivenMates(copy,int(src.assembly.instances.size()),targets,constrainedDrag,calculated,issue))return false;
    for(auto it=targets.cbegin();it!=targets.cend();++it)
        if(!constrainedDrag && differs(it.value(),calculated.value(it.key()))) {
            issue=instanceName(src.assembly,it.key())+" 的目标位置与配合冲突。请调整自由方向或修改配合。";return false;
        }
    for(const auto& pair:src.assembly.instances) {
        int id=int(pair.first);
        const auto old=pair.second.worldTransform;
        const auto after=calculated.value(id);
        if(!differs(old,after))continue;
        bool valid=false;
        const auto change=after*old.inverted(&valid);
        if(!valid){issue=instanceName(src.assembly,id)+" 的初始位置无效。";return false;}
        result.deltas[id]=change;
        if(!chosen.contains(id))++result.followers;
    }
    if(result.deltas.isEmpty()) {
        if(constrainedDrag) issue="该方向已受配合限制。请沿允许方向拖动。";
        return false;
    }
    // 保存可行位姿，不把投影前的鼠标目标写回。闭环的从件也保留分支初值。
    if(constrainedDrag || result.followers>0) {
        QSet<int> controlled;
        for (const auto& rule:doc.root["geometryExchange"].toObject()["jointPlacements"].toArray())
            for(const auto& id:rule.toObject()["partIds"].toArray())controlled.insert(id.toInt());
        QJsonArray saved;
        for (const auto& pos:positions) {
            const int id=pos.toObject()["instance"].toInt();
            if (!result.deltas.contains(id)) saved.append(pos);
        }
        for(auto it=result.deltas.cbegin();it!=result.deltas.cend();++it) if (!controlled.contains(it.key()))
            saved.append(QJsonObject{{"instance",it.key()},{"transform",matrixArray(calculated.value(it.key()))}});
        copy.root["assemblyPositions"]=saved;
    }
    result.document=std::move(copy);result.final=std::move(calculated);
    return true;
}

bool relinkPlacement(ModelData::mModelData* model,PlacementSource& source,PlacementDraft& draft,QString& issue){
    auto updated=source.assembly;
    for(auto& pair:updated.instances)pair.second.worldTransform=draft.final.value(int(pair.first));
    auto copy=draft.document;
    if(!sourceBindings(model,copy,updated,issue))return false;
    const auto problems=MxMotionCore::refreshMotionCadLinks(updated,copy);
    if(!problems.isEmpty()){issue=problems.join("\n");return false;}
    copy.bodyPartBindings=draft.document.bodyPartBindings;
    draft.document=std::move(copy);
    return true;
}
}
