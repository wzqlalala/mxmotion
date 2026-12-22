#pragma execution_character_set("utf-8")
#include "TrialMateModel.h"
#include <cmath>

namespace MxMotionExt::Trial {
using namespace MxGeo;

bool mateAnchor(const PlacementSource& src,const MotionOcc::NativeMotionDocument& doc,MateAnchor& f,QString& error) {
    f.kind=FeatureKind::Unknown;
    if(f.slot<0){
        for(auto entry:doc.root["assemblyDatums"].toArray()){
            const auto row=entry.toObject();
            if(row["id"].toInt()!=-f.slot)continue;
            f.dimension=-1;f.index=0;
            f.point=readPoint(row["origin"]);f.axis=readPoint(row["z"],{0,0,1}).normalized();
            f.kind=row["type"].toInt()==0?FeatureKind::Plane:FeatureKind::Axis;
            f.label=row["name"].toString();return true;
        }
        error="所选基准已删除，请重新选择。";return false;
    }
    if(!src.assembly.node(f.slot)){error="请先选择零件。";return false;}
    if(f.dimension<0){
        const auto t=sourcePose(doc,f.slot);
        f.kind=FeatureKind::Origin;f.point=t.map(QVector3D());f.axis=t.mapVector({0,0,1}).normalized();
        f.label="原点与 Z 轴";f.index=0;
        return true;
    }
    return mateGeometry(src.assembly,f,error);
}

int inferMate(const MateAnchor& a,const MateAnchor& b) {
    if(!a.valid() || !b.valid())return AutoMate;
    if(a.kind==FeatureKind::Center || b.kind==FeatureKind::Center) {
        if(a.kind==FeatureKind::Plane || b.kind==FeatureKind::Plane)return AutoMate;
        return PointMate;
    }
    if(a.kind==FeatureKind::Plane || b.kind==FeatureKind::Plane)
        return a.kind==b.kind ? int(Coincident):AutoMate;
    return Coaxial;
}
QString mateTitle(int type){
    static const QStringList labels{"同轴","贴合","距离","平行","垂直","夹角","固定","沿轴平移","点重合",
        "居中（宽度）","对称","相切","点在线上","点在面上","线在面上","刚性组合",
        "距离范围","角度范围","槽配合","坐标系对齐","等间距"};
    return labels.value(type,"自动识别");
}
bool fixedInstance(const QJsonArray& mates,int id){
    for(const auto& entry:mates){
        const auto row=entry.toObject();
        if(row["moving"].toInt()==id && row["type"].toInt(-1)==Fixed && !row["suppressed"].toBool())return true;
    }
    return false;
}

bool detachedPose(const PlacementSource& source,const MotionOcc::NativeMotionDocument& doc,
                  PlacementDraft& draft,QString& issue) {
    if(draft.deltas.isEmpty()){issue="零件已在目标位置，无需吸附。";return false;}
    auto saved=doc;
    QJsonArray positions;
    for(const auto entry:doc.root["assemblyPositions"].toArray())
        if(!draft.deltas.contains(entry.toObject()["instance"].toInt()))positions.append(entry);
    for(auto it=draft.deltas.cbegin();it!=draft.deltas.cend();++it)
        positions.append(QJsonObject{{"instance",it.key()},{"transform",matrixArray(draft.final.value(it.key()))}});
    saved.root["assemblyPositions"]=positions;
    Poses verified;
    if(!solveMates(saved,int(source.assembly.instances.size()),verified,issue))return false;
    for(const auto& instance:source.assembly.instances){
        const int id=int(instance.first);
        for(int i=0;i<4;++i)
            if((verified.value(id).column(i)-draft.final.value(id).column(i)).length()>1.e-4f){
                issue="零件受现有配合限制，无法保持吸附位置。";
                return false;
            }
    }
    draft.document=std::move(saved);
    draft.final=std::move(verified);
    return true;
}

bool matePreview(const PlacementSource& src,const MotionOcc::NativeMotionDocument& doc,const QJsonArray& mates,
                 PlacementDraft& draft,QString& issue){
    draft={};
    draft.document=doc;
    draft.document.root["assemblyOffsets"]=mates;
    if(!solveMates(draft.document,int(src.assembly.instances.size()),draft.final,issue))return false;
    for(const auto& p:src.assembly.instances) {
        const int id=int(p.first);
        const auto& before=p.second.worldTransform;
        const auto after=draft.final.value(id);
        bool changed=false;
        for(int j=0;j<4;++j)
            if((after.column(j)-before.column(j)).length()>1.e-5f){changed=true;break;}
        if(!changed)continue;
        bool ok=false;
        const auto delta=after*before.inverted(&ok);
        if(!ok){issue="零件的初始位置无效。";return false;}
        draft.deltas.insert(id,delta);
    }
    return true;
}
}
