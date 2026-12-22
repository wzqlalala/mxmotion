#pragma once
#pragma execution_character_set("utf-8")

#include "RigidMotion.h"
#include "NativeMotionSolver.h"
#include "mMotionResultQueryService.h"
#include "NativeMotionDocument.h"
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <algorithm>
#include <cmath>

// 两个装配练习都以转动副整周驱动。按时间逐帧核对连续角度、行程和回到起点的误差。
namespace MxMotionExt::Trial {
// 装配完成后模型中还可能留有散件坐标。用求解准备产物独立检验各帧间刚体变换。
inline bool verifyMechanismPlayback(const MotionOcc::NativeMotionInput& input,
    const MechMotionData::mMotionResultData* result,QString& detail) {
    using Query=MechMainWindow::mMotionResultQueryService;
    if(!result || result->m_frames.size()<3 || input.bodies.empty())return false;
    double worst=0;
    size_t checks=0;
    for(const auto& body:input.bodies){
        const int id=body.body.id;
        const auto& c=body.properties.centerMm;
        const QVector3D center(c[0],c[1],c[2]);
        // 特意让调用方质心不同于装配质心，含非平面偏移，能稳定复现帧间脱离。
        const auto stale=center+QVector3D(123,-82,65);
        if((Query::bodyReferenceCenter(result,id,stale)-center).length()>.001f)return false;
        const auto& frames=result->m_frames;
        for(size_t i=1;i<frames.size();++i) {
            const auto &left=frames[i-1],&right=frames[i];
            auto x=left.m_bodyFrames.find(id),y=right.m_bodyFrames.find(id);
            if(x==left.m_bodyFrames.end() || y==right.m_bodyFrames.end())return false;
            const auto &a=x->second,&b=y->second;
            for(float u:{0.f,.25f,.5f,.75f,1.f}) {
                QMatrix4x4 matrix;
                const double t=left.m_time+(right.m_time-left.m_time)*u;
                if(!Query::getBodyMatrix(result,id,stale,t,matrix))return false;
                if((u==0 || u==1) && matrix!=(u==0?left:right).m_bodyTransforms.at(id))return false;
                const auto pos=a.m_position+(b.m_position-a.m_position)*u;
                const auto rot=QQuaternion::slerp(a.m_rotation,b.m_rotation,u);
                for(auto v:{QVector3D(),QVector3D(70,-18,21),QVector3D(25,38,-91)}) {
                    const double delta=double((matrix.map(center+v)-(pos+rot.rotatedVector(v))).length());
                    if(!std::isfinite(delta))return false;
                    worst=std::max(worst,delta);++checks;
                }
            }
        }
    }
    detail=QString("整帧与四分之一帧间隔，共 %1 个点位，最大偏差 %2 mm").arg(qulonglong(checks)).arg(worst,0,'g',8);
    return worst<.001;
}
inline bool verifyMechanismCycle(const MotionOcc::NativeMotionDocument& doc,const MotionOcc::RigidResult& result,
                                 const QString& path,QString& detail){
    const auto joints=doc.collection("joints"),drives=doc.collection("drives");
    const auto& frames=result.frames;
    if(!result.complete() || frames.size()<3 || joints.size()!=4 || drives.size()!=1){
        detail="运动副、驱动或求解帧数不符合整周练习。";return false;
    }
    const int driven=drives.first().toObject()["targetJointId"].toInt(-1);
    QSet<int> hinges;
    int slider=-1;
    for(const auto& entry:joints){
        const auto j=entry.toObject();
        if(j["jointType"]=="Translational")slider=j["id"].toInt(-1);
        if(j["jointType"]=="Revolute")hinges.insert(j["id"].toInt(-1));
    }
    if(!hinges.contains(driven) || hinges.size()!=(slider>=0?3:4)){detail="运动副类型或驱动对象错误。";return false;}
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate)){detail="复算数据写入失败。";return false;}
    QTextStream csv(&file);csv.setRealNumberPrecision(15);
    csv<<"time_s";
    for(const auto& joint:frames.front().joints){
        const bool linear=joint.jointId==slider;
        csv<<",joint_"<<joint.jointId<<(linear?"_mm":"_deg")<<",speed_"<<joint.jointId<<(linear?"_mm_s":"_deg_s");
    }
    for(const auto& b:frames.front().bodies)
        for(const auto axis:{"x","y","z"})csv<<",body_"<<b.bodyId<<'_'<<axis<<"_mm";
    csv<<'\n';
    QMap<int,double> start,previous,travel;
    double priorTime=-1.,maxPositionError=0.,maxAngleError=0.,lo=1.e20,hi=-1.e20;
    for(const auto& frame:frames){
        if(!std::isfinite(frame.seconds) || frame.seconds<=priorTime || frame.joints.size()!=4 ||
           frame.bodies.empty() || frame.bodies.size()!=frames.front().bodies.size()){
            detail="时间或结果通道不连续。";return false;
        }
        priorTime=frame.seconds;csv<<frame.seconds;
        for(size_t k=0;k<frame.joints.size();++k){
            const auto& j=frame.joints[k];const int id=j.jointId;
            if(id!=frames.front().joints[k].jointId || !std::isfinite(j.position) || !std::isfinite(j.speed)){
                detail="运动副读数缺失。";return false;
            }
            csv<<','<<j.position<<','<<j.speed;
            if(!start.contains(id))start.insert(id,j.position);
            if(previous.contains(id))travel[id]+=std::abs(j.position-previous.value(id));
            previous[id]=j.position;
            if(id==slider){lo=std::min(lo,j.position);hi=std::max(hi,j.position);}
        }
        for(size_t k=0;k<frame.bodies.size();++k){
            const auto& b=frame.bodies[k];const auto& original=frames.front().bodies[k];
            if(b.bodyId!=original.bodyId){detail="运动体次序改变。";return false;}
            double d=0.,dot=0.,norm=0.;
            for(int i=0;i<3;++i){
                const double x=b.positionMm[i];csv<<','<<x;
                d+=(x-original.positionMm[i])*(x-original.positionMm[i]);
            }
            for(int i=0;i<4;++i){const double v=b.rotation[i];dot+=v*original.rotation[i];norm+=v*v;}
            if(!std::isfinite(d+norm) || std::abs(norm-1.)>1.e-5){detail="位姿无效。";return false;}
            if(&frame==&frames.back()){
                maxPositionError=std::max(maxPositionError,std::sqrt(d));
                maxAngleError=std::max(maxAngleError,360./std::acos(-1.)*std::acos(std::min(1.,std::abs(dot))));
            }
        }
        csv<<'\n';
    }
    csv.flush();
    const auto delta=previous.value(driven)-start.value(driven);
    detail=QString("帧数 %1，末帧 %2 s，驱动转角 %3°，首尾质心最大误差 %4 mm，转角误差 %5°")
        .arg(frames.size()).arg(priorTime).arg(delta,0,'g',10).arg(maxPositionError,0,'g',7).arg(maxAngleError,0,'g',7);
    bool valid=csv.status()==QTextStream::Ok && std::abs(frames.front().seconds)<1.e-8 &&
        start.size()==4 && std::abs(std::abs(delta)-360.)<.02 && std::abs(travel.value(driven)-360.)<.02 &&
        maxPositionError<.05 && maxAngleError<.05;
    if(slider>=0){
        detail+=QString("，活塞行程 %1 mm").arg(hi-lo,0,'g',10);
        valid=valid && std::abs(hi-lo-60.)<.02 && std::abs(travel.value(slider)-120.)<.05;
    }else{
        for(int id:hinges){
            const double rotation=std::abs(previous.value(id)-start.value(id));
            detail+=QString("，转动副 %1°").arg(rotation);
            valid=valid && std::abs(rotation-360.)<.05 && std::abs(travel.value(id)-360.)<.05;
        }
    }
    return valid;
}
}
