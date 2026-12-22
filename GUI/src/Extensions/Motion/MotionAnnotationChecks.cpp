#pragma execution_character_set("utf-8")
#include "MxReadoutGeometry.h"
#include "MotionMeasureGlyphs.h"
#include "NativeMeasurementRecorder.h"
#include "MxMotionResultLabels.h"
#include <QJsonArray>
#include <Eigen/Geometry>
#include <QDir>

namespace MxMotionExt {
using namespace MotionOcc;

// 求解快照按四元数传输，持久化的姿态使用 Z-X-Y 欧拉角。比较三个基向量，
// 不直接比较角度，避免符号翻转、周期跨越与万向锁引起假差异。
double liveOrientationError(const ResultChannel& sample,const RigidResult& result,size_t frame) {
    for (const auto& c : result.channels) {
        if (c.sourceType!=sample.sourceType || c.sourceId!=sample.sourceId || c.variable!="RotationJ")continue;
        if (sample.values.size()!=4 || c.components!=3 || c.values.size()<(frame+1)*3)break;
        const auto& v=sample.values;
        const auto degrees=c.values.data()+3*frame;
        const Eigen::Quaterniond q(v[0],v[1],v[2],v[3]);
        if (!q.coeffs().allFinite() || std::abs(q.norm()-1.)>1.e-8)break;
        auto m=Eigen::Matrix3d::Identity().eval();
        for (int k : {2,0,1})
            m=Eigen::AngleAxisd(degrees[k]*std::acos(-1.)/180.,Eigen::Vector3d::Unit(k)).toRotationMatrix()*m;
        return (m-q.toRotationMatrix()).cwiseAbs().maxCoeff();
    }
    return std::numeric_limits<double>::infinity();
}

bool checkJointAnnotations(const NativeMotionInput& input,const RigidResult& result,QString& detail) {
    ReadoutGeometryIndex index(&input.document,result.channels);
    int compared=0;
    double error=0.,peak=0.;
    for (const auto& local : result.channels) {
        if (local.sourceType!="joints" || local.variable!="JointReactionForce")continue;
        for (const auto& global : result.channels) {
            if(global.sourceType!="joints" || global.sourceId!=local.sourceId || global.variable!="ReactionForce")continue;
            for (size_t i=0;i<result.frames.size();++i) {
                const auto& poses=result.frames.at(i).bodies;
                const auto a=index.resolve(poses,int(i),local,-1);
                const auto b=index.resolve(poses,int(i),global,-1);
                if(!a.anchored || !b.anchored || !a.force || !b.force){detail="缺少反力标注。";return false;}
                Vector3d sum{};
                for(int k=0;k<3;++k) {
                    const auto g=index.resolve(poses,int(i),local,k);
                    if(!g.force)return false;
                    for(int axis=0;axis<3;++axis)sum[axis]+=g.globalForceN[axis];
                }
                for(int k=0;k<3;++k) {
                    const double f=a.globalForceN[k];
                    const auto delta=std::max(std::abs(f+b.globalForceN[k]),std::abs(f-sum[k]));
                    if(!std::isfinite(delta))return false;
                    error=std::max(error,delta);peak=std::max(peak,std::abs(f));++compared;
                }
            }
        }
    }
    detail=QString("全局反力及局部分量合成 %1 项，峰值 %2 N，最大差 %3 N").arg(compared).arg(peak,0,'g',9).arg(error,0,'g',9);
    return compared>0 && peak>1.e-6 && error<=1.e-8*std::max(1.,peak);
}

// 空间四杆包含标记点、运动体、驱动与两端独立运动的万向副。检查关注全部
// 运动学量时每一帧读数和锚点，缺少任意分量或误用同编号的对象均判作失败。
bool checkKinematicReadout(const NativeMotionInput& input,const RigidResult& result,QString& detail) {
    auto copy=input;
    QJsonArray watched;
    QMap<QString,const ResultChannel*> expected;
    const auto key=[](const ResultChannel& c) {
        return c.sourceType+"/"+QString::number(c.sourceId)+"/"+c.variable;
    };
    for(const auto& c:result.channels) {
        if(c.sourceType!="joints" && c.sourceType!="bodies" && c.sourceType!="drives" && c.sourceType!="markers")continue;
        if(c.sourceId!=(c.sourceType=="drives"?0:1) || c.components!=3 ||
           MxMotionUi::kinematicLabel(c.sourceType,c.variable).isEmpty())continue;
        expected.insert(key(c),&c);
        watched.append(key(c)+"/0");
    }
    if(expected.size()!=35 || MxMotionUi::resultVariableLabel("couplings","AngularAccelerationJ")!="J 端角加速度" ||
       MxMotionUi::resultVariableLabel("bodyDrives","Displacement")!="驱动点位移"){
        detail="运动学分量不完整或来源名称有误。";return false;
    }
    // 主轴使用广义坐标和速度，按作用端确定标注锚点。无需新建传感器。
    for(const auto& c:result.channels) {
        if(c.sourceType!="joints" || c.sourceId!=0)continue;
        if(c.variable=="Position" || c.variable=="Coordinate" || c.variable=="Rate")expected.insert(key(c),&c);
    }
    if(expected.size()!=38){detail="主轴缺少位置、广义坐标或速度。";return false;}
    watched.append("joints/0/Coordinate/0");
    watched.append("joints/0/Rate/0");
    watched.append("couplings/1/VelocityJ/0");
    watched.append("bodyDrives/0/Position/0");
    copy.document.root["measurementView"]=QJsonObject{{"watched",watched},{"viewportLabels",true}};
    SolverCallbacks callbacks;
    size_t frames=0,values=0,points=0;
    double peak=0.,distance=0.;
    bool ok=true;
    callbacks.measurementFrame=[&](MeasurementFrame&& frame){
        const auto i=frames++;
        if(i>=result.frames.size() || frame.count!=frames || std::abs(result.frames[i].seconds-frame.time)>1.e-10){ok=false;return;}
        ReadoutGeometryIndex positions(&copy.document,frame.readings);
        QSet<QString> seen;
        for(const auto& c:frame.readings) {
            if(c.sourceType=="couplings" || c.sourceType=="bodyDrives"){ok=false;continue;}
            auto reference=expected.value(key(c));
            if(!reference)continue;
            if(seen.contains(key(c)) || c.components!=reference->components || c.values.size()!=size_t(c.components) ||
               c.unit!=reference->unit){ok=false;continue;}
            seen.insert(key(c));
            const auto anchor=c.sourceType+"/"+QString::number(c.sourceId)+(c.variable.endsWith('J')?"/PositionJ":"/Position");
            auto world=expected.value(anchor);
            const auto g=positions.resolve(frame.poses,0,c,0);
            if(!world || !g.anchored){ok=false;continue;}
            for(int k=0;k<c.components;++k) {
                const auto requested=reference->values.at(c.components*i+k);
                const auto diff=std::abs(c.values[k]-requested);
                if(!std::isfinite(diff) || diff>1.e-8*std::max(1.,std::abs(requested)))ok=false;
                peak=std::max(peak,diff);++values;
            }
            for(int k=0;k<3;++k) {
                const auto gap=std::abs(g.a[k]-world->values.at(3*i+k));
                if(!std::isfinite(gap) || gap>1.e-7)ok=false;
                distance=std::max(distance,gap);
            }
            ++points;
        }
        if(seen.size()!=expected.size())ok=false;
    };
    RigidResult again;
    if(solveNativeMotion(copy,again,detail,callbacks)!=SolveStatus::Completed)return false;
    detail=QString("%1 帧，%2 个读数，分量最大差 %3，%4 个锚点，坐标最大差 %5 mm")
            .arg(frames).arg(values).arg(peak,0,'g',8).arg(points).arg(distance,0,'g',8);
    return ok && frames==result.frames.size() && values==frames*110 && points==frames*38;
}

// 输出时刻不变，显式指定线性化积分的内部细分数，复核几何标注的离散误差。
bool checkTrialSubsteps(const NativeMotionInput& input,const QDir& folder,QString& detail) {
    double y[2]{};
    int k=0;
    for(int steps:{1,4}) {
        auto copy=input;
        auto data=copy.document.root["motionData"].toObject();
        auto rows=data["scenarios"].toArray();
        auto row=rows[0].toObject();
        row["linearizedSubsteps"]=steps;
        rows[0]=row;data["scenarios"]=rows;copy.document.root["motionData"]=data;
        QString error;
        RigidResult result;
        if(solveNativeMotion(copy,result,error)!=SolveStatus::Completed || result.frames.size()!=51){detail=error;return false;}
        QVector<MeasureMark> marks;
        for(size_t j=0;j<result.channels.size();++j) {
            const auto& c=result.channels[j];
            if(c.sourceType=="scalarForces" && c.sourceId==4 && c.variable=="PointI" && c.components==3)
                y[k]=c.values.at((result.frames.size()-1)*3+1);
            if((c.sourceType=="sensors" && c.sourceId==12 && c.variable=="SensorValue") ||
               (c.sourceType=="scalarForces" && c.sourceId==4 && c.variable=="SignedForce")) {
                const auto key=c.sourceType+"/"+QString::number(c.sourceId)+"/"+c.variable+"/0";
                const auto title=copy.document.entity(c.sourceType,c.sourceId)["name"].toString();
                marks.push_back({MeasureMark::Point,key,title,c.unit,c.sourceType=="sensors"?"两点距离":"有符号力",int(j),0});
            }
        }
        if(marks.size()!=2 || !MeasureGlyphs::writeCsv(folder.filePath(QString("marks-01-%1.csv").arg(steps)),
            copy,result,0,50,marks,error)){detail=error;return false;}
        ++k;
    }
    const double exact=150.-1./3.;
    detail=QString("1 次 %1 mm，4 次 %2 mm，解析值 %3 mm").arg(y[0],0,'g',15).arg(y[1],0,'g',15).arg(exact,0,'g',15);
    return std::abs(y[0]-exact)<.00014 && std::abs(y[1]-exact)<.00001 &&
           std::abs(y[0]-exact)>15.*std::abs(y[1]-exact);
}
}
