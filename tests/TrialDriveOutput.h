#pragma once
#pragma execution_character_set("utf-8")
#include "MotionCore/Engine/NativeMotionLoadExport.h"
#include "MotionCore/Engine/NativeMotionSolver.h"
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QJsonArray>
#include <algorithm>
#include <cmath>

namespace MxMotionExt {
// 04 沿 X，05 绕 Z；23 滑台沿 X、车轮绕 Y。各轴在全局系中方向不变，
// 可用广义力乘相对速度校核两端合功率，无需复用生产代码中的空间移矩算法。
inline bool verifyTrialDrive(const MotionOcc::NativeMotionInput& input,
    const MotionOcc::RigidResult& result,const QDir& out,const QString& file,QString& detail)
{
    using namespace MotionOcc;
    const int exercise=file.startsWith("pid-")?4:file.startsWith("actuator-")?5:23;
    const auto n=result.frames.size();
    int count=0;
    if(!n)return false;
    auto find=[&](QString group,int id,QString key,size_t width)->const ResultChannel* {
        const ResultChannel* found=nullptr;
        for(const auto& c:result.channels)if(c.sourceType==group && c.sourceId==id && c.variable==key) {
            if(found || c.values.size()!=n*width)return nullptr;
            found=&c;
        }
        return found;
    };
    const auto close=[](double x,double y){
        return std::isfinite(x) && std::isfinite(y) && std::abs(x-y)<2.e-7+1.e-9*std::max(std::abs(x),std::abs(y));
    };
    for(const auto& item:input.document.collection("drives")) {
        const auto d=item.toObject();
        if(!d.value("enabled").toBool(true))continue;
        const int id=d.value("id").toInt(-1);
        const bool rot=d.value("motionType")=="Rotation";
        const int axis=rot?(exercise==5?2:1):0;
        const auto* force=find("drives",id,"ActuationForce",3);
        const auto* torque=find("drives",id,"ActuationTorque",3);
        const auto* power=find("drives",id,"MechanicalPower",1);
        const auto* rate=find("joints",d.value("targetJointId").toInt(-1),"Rate",1);
        const auto* applied=find("drives",id,"EffortApplied",1);
        detail+=QString(" %1-%2").arg(exercise).arg(id);
        if(!force || !torque || !power || !rate || (exercise!=23 && !applied)){
            detail+=" 缺失或重复的驱动通道";return false;
        }
        NativeLoadSource source{"drives",id};
        std::vector<NativeLoadSample> ends[2];
        for(int k=0;k<2;++k) {
            const QString end=k?"J":"I";
            NativeLoadExportOptions opt;
            opt.end=k?NativeLoadEnd::J:NativeLoadEnd::I;
            opt.frames=NativeLoadFrames::All;
            const QString path=out.filePath(QString("drive-%1-%2-%3.csv").arg(exercise).arg(id).arg(end));
            QString error;
            if(!nativeLoadSeries(input,result,source,opt.end,ends[k],error) || ends[k].size()!=n ||
               !exportNativeLoads(path,input,result,source,opt,error)) {detail+=" "+error;return false;}
            QFile csv(path);
            if(!csv.open(QIODevice::ReadOnly) || !csv.readLine().contains("Fx_N,Fy_N,Fz_N,Mx_Nmm,My_Nmm,Mz_Nmm"))return false;
            for(const auto& expected:ends[k]) {
                const auto row=csv.readLine().trimmed().split(',');
                const int start=row.size()-9;
                if(start<7 || QString::fromUtf8(row.at(start-1))!=end)return false;
                for(int j=0;j<9;++j) {
                    bool ok=false;
                    const double x=row.at(start+j).toDouble(&ok);
                    const auto& v=j<3?expected.pointMm:j<6?expected.forceN:expected.torqueNmm;
                    if(!ok || !close(x,v[j%3])){detail+=" CSV 分量不符";return false;}
                }
            }
            if(!csv.atEnd())return false;
        }
        double peak=0.,at=0.,load=0.,error=0.;
        for(size_t i=0;i<n;++i) {
            const auto& a=ends[0][i];const auto& b=ends[1][i];
            const auto fail=[&](QString why) {detail+=QString(" %1 s %2").arg(a.seconds,0,'g',9).arg(why);return false;};
            for(int j=0;j<3;++j) {
                const int l=(j+1)%3,m=(j+2)%3;
                const double shift=(a.pointMm[l]-b.pointMm[l])*b.forceN[m]-(a.pointMm[m]-b.pointMm[m])*b.forceN[l];
                if(!close(b.forceN[j],force->values[3*i+j]) || !close(a.forceN[j],-b.forceN[j]) ||
                   !close(a.torqueNmm[j]+b.torqueNmm[j],shift) ||
                   !close(b.torqueNmm[j],torque->values[3*i+j]+(applied?shift:0.)))return fail("端点力或力矩不符");
            }
            const double q=rot?a.torqueNmm[axis]:a.forceN[axis];
            const double ref=q*rate->values[i]*(rot?std::acos(-1.)/180.:1.)*.001;
            if(applied && !close(q,applied->values[i]))return fail(QString("施加值 %1 / %2").arg(q).arg(applied->values[i]));
            const double p=power->values[i];
            if(!close(p,ref))return fail(QString("功率 %1 / %2 W").arg(p,0,'g',10).arg(ref,0,'g',10));
            error=std::max(error,std::abs(p-ref));
            if(std::abs(p)>std::abs(peak)){peak=p;at=a.seconds;load=q;}
        }
        detail+=QString("  %1 帧，%2 s  %3 %4，%5 W，最大误差 %6 W")
            .arg(qulonglong(n)).arg(at).arg(load,0,'g',10).arg(rot?"N·mm":"N").arg(peak,0,'g',10).arg(error,0,'g',4);
        const double target=exercise==4?.004646701591:exercise==5?.09418900145:rot?-4055.578052:4719.169907;
        if(std::abs(peak-target)>1.e-6*std::abs(target))return false;
        ++count;
    }
    if (exercise==23) {
        // 本练习规定每个输出间隔一次隐式欧拉，滚动轮组始终绕全局 Y 旋转。
        const auto* w=find("bodies",2,"AngularVelocity",3);
        const auto* acc=find("bodies",2,"AngularAcceleration",3);
        if (!w || !acc || w->unit!="°/s" || acc->unit!="°/s²" || n!=601) return false;
        double maxError=0.;
        for(size_t f=1;f<n;++f) {
            const auto dt=result.frames[f].seconds-result.frames[f-1].seconds;
            if (!(dt>0.)) return false;
            const double ref=(w->values[3*f+1]-w->values[3*(f-1)+1])/dt;
            const double err=std::abs(acc->values[3*f+1]-ref);
            if (!std::isfinite(err)) return false;
            maxError=std::max(maxError,err);
        }
        detail+=QString(" 轮组角加速度最大偏差 %1 °/s²").arg(maxError,0,'g',8);
        if (maxError>1.e-5) return false;
        const auto* ax=find("bodies",2,"Acceleration",3);
        const auto* fx=find("tires",1,"WorldFx",1);
        const auto* my=find("tires",1,"CenterMy",1);
        const auto* jf=find("drives",0,"ActuationForce",3);
        const auto* jt=find("drives",1,"ActuationTorque",3);
        if (!ax || !fx || !my || !jf || !jt) return false;
        // 轮组与滑台沿 X 合算，内力抵消。滚转只取轮心处的 Y 向外矩和轮组的主惯量。
        double maxN=0.,maxNmm=0.;
        for(size_t f=1;f<n;++f) {
            const auto resF=fx->values[f]-jf->values[3*f]-.107*ax->values[3*f];
            const auto resM=my->values[f]-jt->values[3*f+1]-2300.*acc->values[3*f+1]*std::acos(-1.)/180.;
            if (!std::isfinite(resF) || !std::isfinite(resM))return false;
            maxN=std::max(maxN,std::abs(resF));maxNmm=std::max(maxNmm,std::abs(resM));
        }
        detail+=QString(" 净残差 %1 N、%2 N·mm").arg(maxN,0,'g',5).arg(maxNmm,0,'g',5);
        if (maxN>1.e-6 || maxNmm>1.e-5)return false;
    }
    return count==(exercise==23?2:1);
}

// 第 23 项的步长研究只改变积分和输出设置。所有工况均通过工作台已注册的车辆扩展计算。
inline bool verifyTrialRoadSteps(const MotionOcc::NativeMotionInput& original,const QDir& out,QString& detail)
{
    using namespace MotionOcc;
    bool success=true;
    auto sample=[&](QString name,QString method,double step,int divisions) {
        auto input=original;
        auto data=input.document.root.value("motionData").toObject();
        auto list=data.value("scenarios").toArray();
        if (list.size()!=1) return false;
        auto plan=list[0].toObject();
        plan["linearizedSubsteps"]=divisions;
        plan["stepSize"]=step;
        plan["integratorType"]=method;
        list[0]=plan;
        data["scenarios"]=list;
        input.document.root["motionData"]=data;
        input.scenario.step=step;
        RigidResult r;
        QString error;
        const auto result=solveNativeMotion(input,r,error);
        const size_t frames=r.frames.size();
        if(result!=SolveStatus::Completed || !r.complete() || frames!=size_t(std::lround(1.2/step))+1) {
            detail+=name+" "+error+QString("  %1 帧 ").arg(qulonglong(frames));return false;
        }
        struct Field {QString type;int id;QString key;int index;QString label;};
        const Field fields[]={
            {"bodies",2,"Position",0,"x_mm"},{"bodies",2,"Velocity",0,"vx_mm_s"},
            {"bodies",2,"Acceleration",0,"ax_mm_s2"},{"bodies",2,"AngularVelocity",1,"wy_deg_s"},
            {"bodies",2,"AngularAcceleration",1,"ay_deg_s2"},{"tires",1,"Fz",0,"fz_N"},
            {"tires",1,"WorldFx",0,"fx_N"},{"tires",1,"CenterMy",0,"my_Nmm"},
            {"drives",0,"ActuationForce",0,"fxJ_N"},{"drives",1,"ActuationTorque",1,"myJ_Nmm"},
            {"drives",0,"MechanicalPower",0,"p0_W"},{"drives",1,"MechanicalPower",0,"p1_W"}
        };
        QByteArray csv="time_s";
        std::vector<const ResultChannel*> columns;
        for (const auto& field:fields) {
            const ResultChannel* item=nullptr;
            for (const auto& c:r.channels)
                if (c.sourceType==field.type && c.sourceId==field.id && c.variable==field.key) {
                    if (item || c.components<=field.index || c.values.size()!=frames*size_t(c.components))return false;
                    item=&c;
                }
            if (!item) {detail+=" 缺少 "+field.key;return false;}
            columns.push_back(item);csv+=","+field.label.toUtf8();
        }
        csv+='\n';
        for (size_t f=0;f<frames;++f) {
            csv+=QByteArray::number(r.frames[f].seconds,'g',17);
            for (size_t j=0;j<columns.size();++j) {
                const auto* c=columns[j];
                const double value=c->values[f*size_t(c->components)+size_t(fields[j].index)];
                if(!std::isfinite(value))return false;
                csv+=','+QByteArray::number(value,'g',17);
            }
            csv+='\n';
        }
        QSaveFile file(out.filePath("road-steps-"+name+".csv"));
        return file.open(QIODevice::WriteOnly) && file.write(csv)==csv.size() && file.commit();
    };
    for (int us:{2000,1000,500,250})
        for (bool linear:{true,false}) {
            const auto tag=(linear?"lin":"impl")+QString::number(us);
            if (!sample(tag,linear?"EULER_IMPLICIT_LINEARIZED":"EULER_IMPLICIT",us*1.e-6,1))success=false;
        }
    for (int steps:{2,4,8,16})if (!sample("sub"+QString::number(steps),"EULER_IMPLICIT_LINEARIZED",.002,steps))success=false;
    if(success)detail="两种积分方法各四档步长，固定输出间隔另测四档细分。";
    return success;
}
}

