#pragma once
#pragma execution_character_set("utf-8")

#include "TrialMateModel.h"
#include "TrialMateAdvancedFeatures.h"
#include <QSet>

namespace MxMotionExt::Trial {
struct RecognizedMate {
    MateAnchor moving,reference;
    int type=MxGeo::Coaxial;
    double value=0.,clearance=0.,overlap=0.,measuredGap=0.;
    bool flip=false;
    QVector<MateAnchor> extra;
    QJsonObject fields;
};

// 旧配合可能以零件局部坐标保存，也可能没有面号。反向选取、分裂面和已抑制的相同记录都不重复推荐。
inline bool alreadyMated(const MotionOcc::NativeMotionDocument& doc,
                         const RecognizedMate& mate,const QJsonArray& records) {
    using namespace MxGeo;
    for(const auto& entry:records){
        const auto r=entry.toObject();
        const int type=r["type"].toInt(-1),a=r["moving"].toInt(),b=r["reference"].toInt();
        if(!((a==mate.moving.slot && b==mate.reference.slot) || (b==mate.moving.slot && a==mate.reference.slot)))continue;
        if(type==RigidGroup && !r["suppressed"].toBool())return true;
        const auto& left=a==mate.moving.slot?mate.moving:mate.reference;
        const auto& right=a==mate.moving.slot?mate.reference:mate.moving;
        if(mate.type>=Width){
            if(type!=mate.type)continue;
            if(type==Symmetry){
                const auto& third=mate.extra.first();
                if(r["third"].toInt()==std::max(0,third.slot) && r["thirdDatum"].toInt()==std::max(0,-third.slot) &&
                   r["thirdIndex"].toInt()==third.index)return true;
                continue;
            }
            if(type==Width){
                // 同一槽宽的两个面可以交换选取。已改为偏置、比例或自由的配合也不能重新建议居中。
                if(a==mate.moving.slot && r["widthTarget"].toString("faces")==mate.fields["widthTarget"].toString() &&
                   QVector3D::crossProduct(readPoint(r["referenceAxis"]),right.axis).length()<1.e-5f)return true;
                continue;
            }
            // 相切可由平面或圆柱面作移动件，分片柱面、共面台阶按实际几何去重。
            const auto sameSurface=[&](const QString& key,const MateAnchor& f,double radius){
                if(r[key+"Dimension"].toInt(2)==2 && r[key+"Index"].toInt()==f.index)return true;
                if(std::abs(r[key+"Radius"].toDouble()-radius)>1.e-5)return false;
                const auto d=readPoint(r[key+"Point"])-f.point;
                if(f.kind==FeatureKind::Center)return d.length()<=1.e-4f;
                if(QVector3D::crossProduct(readPoint(r[key+"Axis"]),f.axis).length()>1.e-5f)return false;
                return f.kind==FeatureKind::Plane?std::abs(QVector3D::dotProduct(d,f.axis))<=1.e-4f:
                                                QVector3D::crossProduct(d,f.axis).length()<=1.e-4f;
            };
            if(r["tangentKind"]==mate.fields["tangentKind"] &&
               sameSurface("moving",left,mate.fields[a==mate.moving.slot?"movingRadius":"referenceRadius"].toDouble()) &&
               sameSurface("reference",right,mate.fields[b==mate.reference.slot?"referenceRadius":"movingRadius"].toDouble()))
                return true;
            continue;
        }
        const bool axis=mate.type==Coaxial;
        const bool axialStop=type==Coaxial && r["axial"].toBool() && !r["suppressed"].toBool();
        const bool planar=(type==Coincident || type==Gap) && !r["pointMatch"].toBool();
        if(axis ? type!=Coaxial : !planar && !axialStop)continue;
        if(r["movingDimension"].toInt(2)==2 && r["referenceDimension"].toInt(2)==2 &&
           r["movingIndex"].toInt()==left.index && r["referenceIndex"].toInt()==right.index)return true;
        const auto same=[&](const QString& side,const MateAnchor& f){
            const auto pose=r["stepCoordinates"].toBool()?QMatrix4x4():sourcePose(doc,f.slot);
            const auto u=pose.mapVector(readPoint(r[side+"Axis"],{0,0,1})).normalized();
            if(QVector3D::crossProduct(u,f.axis).length()>1.e-5f)return false;
            if(!axis)return true; // 同一对零件、相同法向的其他平行台阶不会再消除自由度。
            const auto d=pose.map(readPoint(r[side+"Point"]))-f.point;
            return QVector3D::crossProduct(u,d).length()<=1.e-3f;
        };
        if(same("moving",left) && same("reference",right))return true;
    }
    return false;
}

inline QVector<RecognizedMate> recognizeMates(const PlacementSource& source,const MotionOcc::NativeMotionDocument& doc,
                                             double maxGap=1.,int onlySlot=0,int otherSlot=0) {
    using namespace MxGeo;
    if(!std::isfinite(maxGap) || maxGap<0. || (onlySlot && onlySlot==otherSlot))return {};
    const auto& assembly=source.assembly;
    const auto records=doc.root.value("assemblyOffsets").toArray();
    QSet<int> locked;
    for(const auto& row:doc.root.value("geometryExchange").toObject()["jointPlacements"].toArray())
        for(const auto& part:row.toObject()["partIds"].toArray())locked.insert(part.toInt());
    for(const auto& entry:records){
        const auto row=entry.toObject();
        if(!row["suppressed"].toBool() && (row["type"].toInt()==Fixed || row["type"].toInt()==MxGeo::Translation))
            locked.insert(row["moving"].toInt());
    }
    MxMateFeatures::Scanner scanner;
    MxMateAdvanced::Scanner advanced;
    for(const auto& value:doc.root.value("assemblyDatums").toArray()){
        const auto row=value.toObject();
        if(row["type"].toInt()==0)
            advanced.appendDatum(row["id"].toInt(),readPoint(row["origin"]),readPoint(row["z"],{0,0,1}));
    }
    for(const auto& entry:assembly.instances){
        const int slot=int(entry.first);
        const auto& instance=entry.second;
        if(instance.shape.IsNull())continue;
        // 限定两个零件时仍允许对称面来自第三件。
        advanced.appendShapes(slot,instance.faceMap,instance.worldTransform,instance.shape);
        if(onlySlot && otherSlot && slot!=onlySlot && slot!=otherSlot)continue;
        scanner.appendShapes(slot,instance.faceMap,instance.worldTransform,instance.shape);
    }
    QVector<RecognizedMate> result;
    for(const auto& pair:scanner.pairs(maxGap,onlySlot,otherSlot)){
        int a=pair.first.slot,b=pair.second.slot;
        if(locked.contains(a) && locked.contains(b))continue;
        // 同一零件对上的端面和轴线保持一致的主从方向，避免人为制造闭环。
        bool swap=a<b;
        if(onlySlot)swap=b==onlySlot;
        if(locked.contains(a) || locked.contains(b))swap=locked.contains(a);
        if(swap)std::swap(a,b);
        RecognizedMate mate;
        mate.moving={a,2,swap?pair.second.index:pair.first.index};
        mate.reference={b,2,swap?pair.first.index:pair.second.index};
        QString issue;
        if(!mateGeometry(assembly,mate.moving,issue) || !mateGeometry(assembly,mate.reference,issue))continue;
        mate.type=pair.coaxial?Coaxial:pair.value==0.?Coincident:Gap;
        mate.clearance=pair.clearance;
        mate.overlap=pair.overlap;
        const auto ma=assembly.effectiveWorldMatrix(a),mb=assembly.effectiveWorldMatrix(b);
        const auto u=ma.mapVector(mate.moving.axis).normalized(),v=mb.mapVector(mate.reference.axis).normalized();
        mate.flip=pair.coaxial && QVector3D::dotProduct(u,v)<0;
        // 在公共投影处取锚点。两段柱面形心沿轴通常不同，远离原点时浮点投影会额外产生微小平移。
        const auto base=pair.worldPoint;
        const auto top=base+assembly.effectiveWorldMatrix(pair.second.slot).mapVector(pair.second.axis).normalized()*float(pair.value);
        mate.moving.point=ma.inverted().map(swap?base:top);
        mate.reference.point=mb.inverted().map(swap?top:base);
        const auto d=ma.map(mate.moving.point)-mb.map(mate.reference.point);
        if(mate.type==Gap){
            mate.measuredGap=pair.value;
            mate.value=QVector3D::dotProduct(d,v);
            if(mate.value<=0. || std::abs(mate.value-pair.value)>1.e-3)continue;
        }
        if(!alreadyMated(doc,mate,records))result.append(mate);
    }
    for(const auto& match:advanced.matches(onlySlot,otherSlot)){
        using Kind=MxMateAdvanced::Kind;
        using Shape=MxMateAdvanced::Shape;
        const auto a=match.moving.slot,b=match.reference.slot;
        if(locked.contains(a) && (locked.contains(b) || match.kind==Kind::Width))continue;
        const bool swap=match.kind!=Kind::Width && (locked.contains(a) ||
            (!locked.contains(b) && (onlySlot?b==onlySlot:a<b)));
        RecognizedMate mate;
        const auto make=[&](const MxMateAdvanced::Feature& f,MateAnchor& out){
            out={f.slot?f.slot:-f.index,2,f.slot?f.index:0};
            QString issue;
            if(!mateAnchor(source,doc,out,issue))return false;
            out.point=f.point;out.axis=f.axis;
            return true;
        };
        const auto& first=swap?match.reference:match.moving;
        const auto& second=swap?match.moving:match.reference;
        if(!make(first,mate.moving) || !make(second,mate.reference))continue;
        mate.flip=match.flip;
        if(match.kind==Kind::Width){
            mate.type=Width;
            MateAnchor extra;
            if(match.movingSecond.slot){
                if(!make(match.movingSecond,extra))continue;
                mate.extra.append(extra);
            }
            if(!make(match.referenceSecond,extra))continue;
            mate.extra.append(extra);
            mate.fields={{"widthMode","center"},{"widthTarget",first.shape==Shape::Plane?"faces":
                              first.shape==Shape::Cylinder?"axis":"point"},
                         {"movingWidth",match.movingWidth},{"referenceWidth",match.referenceWidth}};
            mate.clearance=(match.referenceWidth-match.movingWidth)*.5;
        }else if(match.kind==Kind::Symmetry){
            mate.type=Symmetry;
            MateAnchor third;
            if(!make(match.third,third))continue;
            mate.extra.append(third);
        }else{
            mate.type=Tangent;
            mate.fields={{"tangentKind",match.reference.shape==Shape::Cylinder?"cylinderCylinder":
                                match.moving.shape==Shape::Sphere?"spherePlane":"cylinderPlane"},
                         {"movingRadius",first.radius},{"referenceRadius",second.radius},
                         {"reverseRoles",first.shape==Shape::Plane},{"internal",match.internal}};
        }
        if(!alreadyMated(doc,mate,records))result.append(mate);
    }
    return result;
}

inline QJsonObject recognizedMateRow(const RecognizedMate& mate,const QJsonArray& records) {
    using namespace MxGeo;
    int id=1;
    QSet<QString> names;
    for(const auto& entry:records){
        const auto row=entry.toObject();
        id=std::max(id,row["id"].toInt()+1);
        names.insert(row["name"].toString());
    }
    const auto stem=mateTitle(mate.type)+"配合";
    auto name=stem;
    for(int n=2;names.contains(name);++n)name=stem+" "+QString::number(n);
    QJsonObject row{{"id",id},{"name",name},{"type",mate.type},{"value",mate.value},
                    {"stepCoordinates",true},{"flip",mate.flip},{"axial",false},{"suppressed",false},{"datum",0}};
    for(auto i=mate.fields.constBegin();i!=mate.fields.constEnd();++i)row[i.key()]=i.value();
    const auto write=[&](const QString& side,const MateAnchor& f){
        row[side]=std::max(0,f.slot);
        if(f.slot<0)row[side+"Datum"]=-f.slot;
        row[side+"Dimension"]=f.dimension;
        row[side+"Index"]=f.index;
        row[side+"Point"]=pointArray(f.point);
        row[side+"Axis"]=pointArray(f.axis.normalized());
    };
    write("moving",mate.moving);
    write("reference",mate.reference);
    if(mate.type==Width && !mate.extra.isEmpty()){
        if(mate.extra.size()==2)write("movingSecond",mate.extra.first());
        write("referenceSecond",mate.extra.last());
    }else if(mate.type==Symmetry && !mate.extra.isEmpty())write("third",mate.extra.first());
    return row;
}
}
