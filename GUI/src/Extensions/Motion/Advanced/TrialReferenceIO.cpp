#pragma execution_character_set("utf-8")
#include "TrialReferenceGeometry.h"
#include <QJsonDocument>
#include <QSaveFile>
#include <QTextStream>
#include <cmath>
#include <climits>

namespace MxMotionExt::Trial {
using namespace MxMotionCore;

QJsonObject ReferenceGeometry::summary()const {
    QJsonObject info{{"bodyId",body},{"referenceBodyId",reference},{"firstFrame",first+1},
        {"lastFrame",last+1},{"frameBase",1}};
    if(!envelope) {
        info["runId"]=path.runId;info["partial"]=path.partial;info["source"]=path.source;
        info["fitArcs"]=fit.fitArcs;info["tolerance_mm"]=fit.fitToleranceMm;
        info["arcs"]=path.arcs;info["segments"]=path.segments;info["maxFitError_mm"]=path.maxFitErrorMm;
        if(!path.points.empty()){
            info["firstTime_s"]=path.points.front().seconds;info["lastTime_s"]=path.points.back().seconds;
        }
        return info;
    }
    const auto& s=sweep;
    info["runId"]=s.runId;info["partial"]=s.partial;
    info["firstTime_s"]=s.firstTime;info["lastTime_s"]=s.lastTime;
    info["edgeContacts"]=int(s.edgeContacts);info["cornerContacts"]=int(s.cornerContacts);
    info["filledCells"]=int(s.filledCells);
    info["poses"]=int(s.poses);info["blocks"]=int(s.boxes);info["approximate"]=true;
    info["cell_mm"]=s.cellMm;info["safety_mm"]=s.safetyMm;info["chord_mm"]=s.chordMm;
    info["stepBound_mm"]=s.stepBoundMm;info["volume_mm3"]=s.volumeMm3;
    info["checked"]=s.checked;info["notes"]=s.notes;info["vertices"]=int(s.vertices.size());
    info["triangles"]=int(2*s.quads.size());info["mergedFrames"]=int(s.skippedFrames);
    info["sources"]=QJsonArray::fromStringList(s.included);info["skipped"]=QJsonArray::fromStringList(s.skipped);
    if(s.cableId>=0) {
        info["cableId"]=s.cableId;
        info["diameter_mm"]=s.cableDiameterMm;
        info["circumscribed"]=s.cableCircumscribed;
        if(s.cableVisualDiameterMm>0.) {
            info["diameter_source"]="InspectionDiameter";
            info["visual_diameter_mm"]=s.cableVisualDiameterMm;
        }
    }
    if(s.checked){info["possible"]=s.possible;info["intersection"]=s.intersection;}
    if(s.intersection){info["witnessTime_s"]=s.witnessTime;info["witnessBodyId"]=s.witnessBody;}
    return info;
}

QJsonObject ReferenceGeometry::pack()const {
    QJsonObject data=summary();
    data["version"]=1;data["name"]=label;data["visible"]=true;
    data["kind"]=envelope?"Sweep":"Path";data["origin_mm"]=QJsonArray{at[0],at[1],at[2]};
    QJsonArray samples;
    if(envelope){
        QJsonArray spans;
        for(const auto& block:sweep.blocks)spans.append(QJsonArray{block[0],block[1],block[2],block[3],block[4],block[5]});
        data["grid"]=spans;data["smooth"]=smooth;
        if(sweep.cableId>=0) for (const auto& sample:sweep.cableSamples) {
            QJsonArray row{int(sample.first),int(sample.last),sample.seconds,sample.paddingMm};
            for(const auto& v:sample.nodes)for(double q:v)row.append(q);
            samples.append(row);
        }
        else for(const auto& row:sweep.samples) {
            const auto& p=row.centerMm;const auto& q=row.rotationWxyz;
            samples.append(QJsonArray{row.body,int(row.first),int(row.last),row.seconds,p[0],p[1],p[2],
                q[0],q[1],q[2],q[3],row.interpolated});
        }
    }else for(size_t i=0;i<path.points.size();++i){
        const auto& p=path.points[i].positionMm;
        samples.append(QJsonArray{int(path.frames[i]),path.points[i].seconds,p[0],p[1],p[2]});
    }
    data["samples"]=samples;
    return data;
}

bool ReferenceGeometry::restore(const QJsonObject& data,bool makeSolid,QString& error) {
    ReferenceGeometry fresh;
    const bool ok=fresh.decode(data,makeSolid,error);
    // 校验完整份记录后再交给视口，错误记录不能沿用旧曲线或部分网格。
    if(ok)*this=std::move(fresh);
    else *this={};
    return ok;
}

bool ReferenceGeometry::decode(const QJsonObject& data,bool makeSolid,QString& error) {
    error="装配参考几何的数据不完整或格式无效。";
    if(data["version"].toInt()!=1 || (data["kind"]!="Sweep" && data["kind"]!="Path"))return false;
    label=data["name"].toString();envelope=data["kind"]=="Sweep";
    smooth=data["smooth"].toBool();
    reference=data["referenceBodyId"].toInt(-1);body=data["bodyId"].toInt(-1);
    first=data["firstFrame"].toInt();last=data["lastFrame"].toInt();
    if(first<=0 || last<=first)return false;
    --first;--last;
    const auto origin=data["origin_mm"].toArray();
    auto valid=[](const QJsonArray& values,int n) {
        for(int i=0;i<n;++i)if(!values.at(i).isDouble() || !std::isfinite(values.at(i).toDouble()) || std::abs(values.at(i).toDouble())>1.e12)return false;
        return true;
    };
    if(!valid(origin,3))return false;
    for(int i=0;i<3;++i)at[i]=origin.at(i).toDouble();
    auto rows=data["samples"].toArray();
    if(rows.isEmpty())return false;
    if(!envelope){
        path.runId=data["runId"].toString();path.partial=data["partial"].toBool();
        path.reference=reference<0?"World":QString("B%1").arg(reference);path.source=data["source"].toString();
        fit.fitArcs=data["fitArcs"].toBool();fit.fitToleranceMm=data["tolerance_mm"].toDouble();
        if(fit.fitToleranceMm<0 || rows.size()>100000)return false;
        for(const auto& value:rows) {
            const auto item=value.toArray();if(!valid(item,5))return false;
            const int frame=item.at(0).toInt(-1);
            if(frame<first || frame>last || (!path.frames.empty() && path.frames.back()>=size_t(frame)))return false;
            path.frames.push_back(size_t(frame));
            path.points.push_back({item.at(1).toDouble(),{item.at(2).toDouble(),item.at(3).toDouble(),item.at(4).toDouble()}});
        }
        if(makeSolid)return refitMotionPath(path,fit,error);
        error.clear();return true;
    }
    auto& s=sweep;
    s.cellMm=data["cell_mm"].toDouble();s.reference=reference;
    s.runId=data["runId"].toString();s.partial=data["partial"].toBool();
    s.safetyMm=data["safety_mm"].toDouble();s.firstTime=data["firstTime_s"].toDouble();s.lastTime=data["lastTime_s"].toDouble();
    s.chordMm=data["chord_mm"].toDouble();s.stepBoundMm=data["stepBound_mm"].toDouble();
    s.checked=data["checked"].toBool();s.possible=data["possible"].toBool();s.intersection=data["intersection"].toBool();
    s.witnessTime=data["witnessTime_s"].toDouble();s.witnessBody=data["witnessBodyId"].toInt(-1);
    s.skippedFrames=size_t(std::max(0,data["mergedFrames"].toInt()));s.notes=data["notes"].toString();
    for(auto v:data["sources"].toArray())s.included<<v.toString();
    for(auto v:data["skipped"].toArray())s.skipped<<v.toString();
    if(data["grid"].toArray().size()>6000 || rows.size()>150000 ||
       !data["firstTime_s"].isDouble() || !data["lastTime_s"].isDouble() || !(s.lastTime>s.firstTime) ||
       !(s.safetyMm>=0.) || !(s.chordMm>=0.) || !(s.stepBoundMm>=0.))return false;
    for(auto v:data["grid"].toArray()){
        auto b=v.toArray();if(b.size()!=6)return false;
        std::array<int,6> block{};
        for(int i=0;i<6;++i)block[i]=b.at(i).toInt(INT_MIN);
        s.blocks.push_back(block);
    }
    // 装配树直接显示和恢复后再导出采用相同的姿态校验。
    if(data.contains("cableId")) {
        s.cableId=data["cableId"].toInt(-1);
        s.cableDiameterMm=data["diameter_mm"].toDouble();
        s.cableCircumscribed=data["circumscribed"].toBool();
        if(data.contains("diameter_source") || data.contains("visual_diameter_mm")) {
            s.cableVisualDiameterMm=data["visual_diameter_mm"].toDouble();
            if(s.cableCircumscribed || data["diameter_source"].toString()!="InspectionDiameter" ||
               !(s.cableVisualDiameterMm>0.) || !std::isfinite(s.cableVisualDiameterMm)) return false;
        }
        if(s.cableId<0 || s.cableId>=10000 || !(s.cableDiameterMm>0.) ||
           !std::isfinite(s.cableDiameterMm) || !data["circumscribed"].isBool() || s.checked) return false;
        const int width=rows.first().toArray().size();
        if(width<10 || (width-4)%3 || size_t((width-4)/3)*size_t(rows.size())>1200000) return false;
        if(makeSolid)s.cableSamples.reserve(size_t(rows.size()));
        int previous=first;
        double time=s.firstTime;
        for(const auto& v:rows) {
            const auto a=v.toArray();
            if(a.size()!=width || !valid(a,width))return false;
            const int lo=a.at(0).toInt(-1),hi=a.at(1).toInt(-1);
            CableSweepSample p;
            p.seconds=a.at(2).toDouble();
            p.paddingMm=a.at(3).toDouble();
            if(lo<first || lo<previous || lo>=last || lo-previous>1 || hi!=lo+1 ||
               (time==s.firstTime && lo!=first) || p.seconds<=time || p.seconds>=s.lastTime ||
               p.paddingMm<0. || p.paddingMm>s.stepBoundMm*.5+1.e-9 ||
               p.paddingMm>s.cellMm*.25+1.e-9) return false;
            previous=lo;time=p.seconds;
            if(makeSolid) {
                p.first=size_t(lo);p.last=size_t(hi);
                p.nodes.reserve(size_t(width-4)/3);
                for(int k=4;k<width;k+=3)
                    p.nodes.push_back({a.at(k).toDouble(),a.at(k+1).toDouble(),a.at(k+2).toDouble()});
                s.cableSamples.emplace_back(std::move(p));
            }
        }
        if(previous!=last-1)return false;
    } else {
        if(makeSolid)s.samples.reserve(size_t(rows.size()));
        for(const auto& v:rows){
            const auto a=v.toArray();if(!valid(a,11))return false;
            const int lo=a.at(1).toInt(-1),hi=a.at(2).toInt(-1);
            if(lo<first || hi<lo || hi>last)return false;
            SweepPose p;p.body=a.at(0).toInt(-1);p.first=size_t(lo);p.last=size_t(hi);p.seconds=a.at(3).toDouble();
            if(p.body<0 || p.seconds<s.firstTime-1.e-9 || p.seconds>s.lastTime+1.e-9)return false;
            for(int k=0;k<3;++k)p.centerMm[k]=a.at(k+4).toDouble();
            for(int k=0;k<4;++k)p.rotationWxyz[k]=a.at(k+7).toDouble();
            double norm=0.;
            for(double q:p.rotationWxyz)norm+=q*q;
            if(std::abs(norm-1.)>1.e-5)return false;
            p.interpolated=a.at(11).toBool();if(makeSolid)s.samples.push_back(p);
        }
    }
    s.poses=size_t(rows.size());s.filledCells=size_t(std::max(0,data["filledCells"].toInt()));
    if(!restoreMotionSweep(s,makeSolid,error))return false;
    if((data.contains("poses") && data["poses"].toInt(-1)!=rows.size()) ||
       (data.contains("blocks") && data["blocks"].toInt(-1)!=int(s.blocks.size())) ||
       (data.contains("filledCells") && (data["filledCells"].toInt(-1)<0 || s.filledCells>s.voxels))) {
        error="包络网格或姿态数量与记录不符。";return false;
    }
    if(!data["volume_mm3"].isDouble() || !std::isfinite(data["volume_mm3"].toDouble()) ||
       std::abs(s.volumeMm3-data["volume_mm3"].toDouble())>1.e-9*s.volumeMm3) {
        error="包络体积校验失败。";return false;
    }
    return true;
}

bool ReferenceGeometry::save(GeometryFile format,const QString& file,QString& error,const GeometryProgress& progress)const {
    error.clear();
    if(progress && !progress(0)){error="已经取消导出。";return false;}
    if(format==GeometryFile::Step)return writeMotionStep(shape(),file,error);
    if(format==GeometryFile::Contacts)return exportSweepFile(sweep,file,SweepFile::ContactCsv,error,progress);
    if(format==GeometryFile::Table && !envelope)return exportPathCsv(path,file,error);
    if(format==GeometryFile::Faces || format==GeometryFile::Stl || format==GeometryFile::Poses)
        return exportSweepFile(sweep,file,format==GeometryFile::Faces?SweepFile::SurfaceCsv:
            format==GeometryFile::Poses?SweepFile::PoseCsv:SweepFile::Stl,error,progress);
    QSaveFile out(file);
    if(!out.open(QIODevice::WriteOnly)){error=out.errorString();return false;}
    if(format==GeometryFile::Info) {
        const auto bytes=QJsonDocument(summary()).toJson();
        if(out.write(bytes)!=bytes.size()){error=out.errorString();return false;}
    }else{
        const auto& s=sweep;
        QTextStream stream(&out);stream.setLocale(QLocale::c());stream.setRealNumberPrecision(17);
        stream<<"first_s,last_s,poses,voxels,volume_mm3,cell_mm,step_bound_mm,chord_mm,partial,checked,possible,intersection,witness_s,witness_body,reference_id,safety_mm,blocks,triangles,merged_frames,edge_contacts,corner_contacts,filled_cells\r\n";
        stream<<s.firstTime<<','<<s.lastTime<<','<<s.poses<<','<<s.voxels<<','<<s.volumeMm3<<','<<s.cellMm<<','
              <<s.stepBoundMm<<','<<s.chordMm<<','<<s.partial<<','<<s.checked<<',';
        if(s.checked)stream<<s.possible<<','<<s.intersection;else stream<<',';
        stream<<',';
        if(s.intersection)stream<<s.witnessTime<<','<<s.witnessBody;else stream<<',';
        stream<<','<<s.reference<<','<<s.safetyMm<<','<<s.boxes<<','<<2*s.quads.size()<<','<<s.skippedFrames
              <<','<<s.edgeContacts<<','<<s.cornerContacts<<','<<s.filledCells<<"\r\n";
        stream.flush();
        if(stream.status()!=QTextStream::Ok){error="导出包络检查表失败。";return false;}
    }
    if(out.commit())return true;
    error=out.errorString();return false;
}
}
