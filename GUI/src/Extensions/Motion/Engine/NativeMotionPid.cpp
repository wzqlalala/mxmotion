#include "NativeMeasurements.h"
#include "NativeMeasurementSignals.h"
#include "NativePhysicalInput.h"
#include "NativeEvaluationError.h"
#include "motion/functions/Function_Expr.h"
#include "NativeMotionRuntime.h"

#include "motion/physics/LinkMotorLinear.h"
#include "motion/physics/LinkMotorRotation.h"

#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace MotionOcc {
namespace {
std::pair<double,double> targetAt(const NativePidRuntime& rt,double t)
{
    if(rt.trajectory.isEmpty())return {rt.definition.value("targetValue").toDouble(),0};
    const auto& o=rt.trajectory;
    if(o.value("inputType").toString()=="CustomCurve"){
        // 时间序列已在初始化时检查，按原表二分定位，避免长轨迹每一步重扫。
        const auto points=o.value("curvePoints").toArray();
        const auto time=[&](int i) {return points.at(i).toArray().at(0).toDouble();};
        const auto value=[&](int i) {return points.at(i).toArray().at(1).toDouble()*rt.targetScale;};
        int lo=0,hi=points.size()-1;
        if(hi<1) throw std::runtime_error("PID 自定义目标轨迹至少需要两个采样点。");
        if(t<=time(lo)) return {value(lo),0.};
        if(t>=time(hi)) return {value(hi),0.};
        while(hi-lo>1) {
            const int mid=lo+(hi-lo)/2;
            if(t<time(mid)) hi=mid;
            else lo=mid;
        }
        const double rate=(value(hi)-value(lo))/(time(hi)-time(lo));
        return {value(lo)+(t-time(lo))*rate,rate};
    }
    const double first=o.value("timeStart").toDouble(),last=o.value("timeEnd").toDouble(1);
    if(!std::isfinite(first)||!std::isfinite(last)||last<first)throw std::runtime_error("PID 轨迹时间窗无效。");
    const double x=std::clamp(t,first,last);double value=0,rate=0,power=1;
    if(rt.targetFunction) {
        // 直接对目标函数求值。在窗口外保持端值，前馈斜率只在窗口内计算。
        const auto eval=[&](double at) {
            try {
                const auto y=rt.targetFunction->Get_y(at)*rt.targetScale;
                if(!std::isfinite(y)) throw std::domain_error("目标值无效。");
                return y;
            } catch(const NativeEvaluationError&) {throw;}
              catch(const std::bad_alloc&) {throw;}
              catch(const std::exception&) {
                throw NativeEvaluationError("controlInputs",o.value("id").toInt(-1),
                    QString("%1 在 %2 s 无法求值，请检查函数定义域。").arg(o.value("name").toString()).arg(at,0,'g',12));
            }
        };
        value=eval(x);
        if(!rt.effort && t>first && t<last) {
            const double h=std::min(1.e-5*std::max(1.,std::abs(t)),.25*(last-first));
            const double a=std::max(t-h,first),b=std::min(t+h,last);
            if(b>a) rate=(eval(b)-eval(a))/(b-a);
        }
        return {value,rate};
    }
    const auto coefficients=o.value("polyCoeffs").toArray();
    for(int i=0;i<coefficients.size();++i){const double c=coefficients[i].toDouble();value+=c*power;if(i>0)rate+=i*c*std::pow(x,i-1);power*=x;}
    if(t<=first||t>=last)rate=0;return {value,rate};
}

double feedback(NativePidRuntime& rt,NativeMotionSystem& system,double t)
{
    double value=0;
    if(!rt.sensor.isEmpty()){
        value=rt.sensorValue(t);
        if(rt.sensor.value("sensorType").toString()=="Angle" && rt.sensor.value("variable")!="SwingAngle"){
            if(rt.hasAngle)value+=360*std::floor((rt.unwrappedAngle-value)/360+.5);
            rt.unwrappedAngle=value;rt.hasAngle=true;
            if(!rt.effort)if(const auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(rt.motor))motor->SetMotorRot(value*.017453292519943295*rt.definition.value("feedbackSign").toDouble(1));
        }
    }else if(const auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(rt.motor)){
        value=rt.definition.value("feedbackType").toString()=="Velocity"?motor->GetMotorRot_dt():motor->GetMotorRot();
        if(rt.effort)value*=57.2957795130823208768;
    }
    else if(const auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotorLinear>(rt.motor))
        value=rt.definition.value("feedbackType").toString()=="Velocity"?motor->GetMotorPos_dt():motor->GetMotorPos();
    else throw std::runtime_error("PID 目标驱动不是线性或旋转电机。");
    return value*rt.definition.value("feedbackSign").toDouble(1);
}

void update(NativePidRuntime& rt,NativeMotionSystem& system,double t)
{
    if(rt.hasSample&&t<=rt.lastTime)return;
    const auto target=targetAt(rt,t);const double fb=feedback(rt,system,t);
    if(rt.effort){
        // Effort servos work in user engineering units. The plant remains
        // dynamic: this applies F/T, never a hidden velocity prescription.
        const double error=target.first-fb,dt=rt.hasSample?t-rt.lastTime:0;
        const double kp=rt.definition.value("kp").toDouble(1),ki=rt.definition.value("ki").toDouble(),kd=rt.definition.value("kd").toDouble();
        const double derivative=dt>1e-12?-kd*(fb-rt.lastFeedback)/dt:0;
        const double limit=rt.definition.value("outputLimit").toDouble();
        const double sign=rt.definition.value("feedbackSign").toDouble(1);
        const auto command=[&](double integral){return kp*error+ki*integral+derivative;};
        const auto controllerLimit=[&](double value){return limit>0?std::clamp(value,-limit,limit):value;};
        const double candidate=rt.integral+error*dt;
        double raw=command(candidate);
        double requested=controllerLimit(raw)*sign;
        double applied=limitNativeEffort(*rt.effort,requested);
        // Conditional integration covers both the controller's output bound
        // and the physical motor effort/power/torque-speed saturation.
        if(std::abs(applied-raw*sign)>1e-12&&error*raw>0){
            raw=command(rt.integral);requested=controllerLimit(raw)*sign;
            applied=limitNativeEffort(*rt.effort,requested);
        }else rt.integral=candidate;
        if(!std::isfinite(raw)||!std::isfinite(applied))throw std::runtime_error("力/力矩 PID 输出为非有限值。");
        rt.setpoint->SetSetpointAndDerivatives(requested,0,0);
        rt.lastFeedback=fb;rt.lastTime=t;rt.hasSample=true;
        rt.history.push_back({t,target.first,fb,error,applied});
        return;
    }
    const double scale=rt.feedbackScale;
    const double error=(target.first-fb)*scale;
    const double dt=rt.hasSample?t-rt.lastTime:0;
    const double kp=rt.definition.value("kp").toDouble(1),ki=rt.definition.value("ki").toDouble(),kd=rt.definition.value("kd").toDouble();
    const double derivative=dt>1e-12?-kd*(fb*scale-rt.lastFeedback)/dt:0;
    const double candidate=rt.integral+error*dt;
    const double limit=rt.definition.value("outputLimit").toDouble();
    double output=target.second*scale+kp*error+ki*candidate+derivative;
    if(limit>0&&std::abs(output)>limit&&error*output>0)output=target.second*scale+kp*error+ki*rt.integral+derivative;
    else rt.integral=candidate;
    if(limit>0)output=std::clamp(output,-limit,limit);
    if(!rt.sensor.isEmpty())output*=rt.definition.value("feedbackSign").toDouble(1);
    if(!std::isfinite(output))throw std::runtime_error("PID 输出为非有限值。");
    rt.setpoint->SetSetpoint(output,t);
    if(rt.sensor.isEmpty())if(const auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotorRotation>(rt.motor))motor->SetMotorRot(fb*rt.definition.value("feedbackSign").toDouble(1));
    rt.lastFeedback=fb*scale;rt.lastTime=t;rt.hasSample=true;
    rt.history.push_back({t,target.first,fb,target.first-fb,output});
}
}

void NativeMotionSystem::configureControllers(const NativeMotionInput& input)
{
    std::set<int> controlled;
    for(const auto& value:input.document.collection("controllers")){
        const auto o=value.toObject();if(!o.value("enabled").toBool(true))continue;
        if(o.value("controllerType").toString("PID")!="PID")throw std::runtime_error("未知控制器类型。");
        NativePidRuntime rt;rt.id=o.value("id").toInt();rt.driveId=o.value("targetDriveId").toInt(-1);rt.definition=o;
        if(!controlled.insert(rt.driveId).second)throw std::runtime_error("两个启用的 PID 控制器不能接管同一驱动。");
        const auto drive=input.document.entity("drives",rt.driveId);
        const auto mode=drive.value("controlMode").toString();
        if(drive.isEmpty()||(mode!="Velocity"&&mode!="Force"&&mode!="Torque"))throw std::runtime_error("PID 控制器需要速度驱动或真实的力/力矩执行器。");
        const auto effort=effortMotors.find(rt.driveId);if(effort!=effortMotors.end())rt.effort=effort->second;
        // Joint and drive IDs occupy different source collections and can be
        // numerically equal. SearchLink alone returns the first passive joint.
        for(const auto& link:Get_linklist()){
            const auto motor=std::dynamic_pointer_cast<motion::MotionLinkMotor>(link);
            if(motor&&motor->GetNameString()==std::to_string(rt.driveId)){
                if(rt.motor)throw std::runtime_error("同一驱动 ID 对应多个电机，无法安全接管。");
                rt.motor=motor;
            }
        }
        if(!rt.motor)throw std::runtime_error("无法按稳定驱动 ID 找到 PID 电机；未使用不确定的唯一体/名称兜底。");
        const int trajectory=o.value("targetInputId").toInt(-1);
        if(trajectory>=0){rt.trajectory=input.document.entity("controlInputs",trajectory);if(rt.trajectory.isEmpty())throw std::runtime_error("PID 目标控制输入不存在。");}
        if(o.value("feedbackSource").toString()=="Sensor"){
            rt.sensor=input.document.entity("sensors",o.value("feedbackSensorId").toInt(-1));
            const auto error=feedbackIssue(input.document,rt.sensor);
            if(!error.isEmpty()) throw std::invalid_argument(error.toStdString());
            rt.sensorValue=nativeFeedbackReader(*this,rt.sensor);
        }
        const bool angular=drive.value("motionType").toString()=="Rotation";
        const bool speed=o.value("feedbackType").toString()=="Velocity";
        rt.outputUnit=rt.effort?(angular?QStringLiteral("N·mm"):QStringLiteral("N")):(angular?QStringLiteral("rad/s"):QStringLiteral("mm/s"));
        if(rt.sensor.isEmpty()) {
            rt.feedbackUnit=angular?(rt.effort?QStringLiteral("°"):QStringLiteral("rad")):QStringLiteral("mm");
            if(speed) rt.feedbackUnit+="/s";
        } else {
            rt.feedbackUnit=nativeMeasureUnit(nativeMeasure(rt.sensor,&input.document));
            if(!rt.effort) {
                bool converted=false;
                const bool derived=rt.sensor.value("sensorType")=="Expression";
                for(const auto& unit:QStringList{"rad","rad/s","rad/s²","mm","mm/s","mm/s²"}) {
                    if(derived && unit.startsWith("rad")!=angular) continue;
                    if(convertPhysicalValue(1.,rt.feedbackUnit,unit,rt.feedbackScale)) {converted=true;break;}
                }
                if(!converted) throw std::invalid_argument("速度控制的反馈量须与驱动的平移或转动自由度相符。");
            }
        }
        const auto targetType=rt.trajectory.value("inputType").toString();
        if(targetType=="Expression" || targetType=="CustomCurve") {
            const auto problem=controlFunctionIssue(input.document,rt.trajectory);
            if(!problem.isEmpty()) throw std::invalid_argument(problem.toStdString());
            const QString unit=rt.trajectory.value("outputUnit").toString().trimmed();
            if(!unit.isEmpty() && !convertPhysicalValue(1.,unit,rt.feedbackUnit,rt.targetScale))
                throw std::invalid_argument(QString("目标单位 %1 与反馈单位 %2 不匹配。").arg(unit,rt.feedbackUnit).toStdString());
        }
        if(targetType=="Expression") {
            const QString unit=rt.trajectory.value("outputUnit").toString().trimmed();
            const auto expr=rt.trajectory.value("expression").toString().trimmed();
            if(usesPhysicalInput(expr)) rt.targetFunction=nativeTrajectoryFunction(input.document,rt.trajectory,{},expr,unit);
            else rt.targetFunction=std::make_shared<motion::MotionFunction_Expr>(expr.toStdString());
        }
        rt.setpoint=std::make_shared<motion::MotionFunction_Setpoint>();
        if(rt.effort)rt.effort->command=rt.setpoint;else rt.motor->SetMotorFunction(rt.setpoint);
        update(rt,*this,GetMotionTime());controllers.push_back(std::move(rt));
    }
}

void NativeMotionSystem::CustomEndOfStep()
{
    if (inInternalSubstep) {
        // 内部加密子步：仅执行柔性体发散监测与轻量位置流形投影，防止大转角装配分支翻转；
        // 不推进外部输出帧计数、不重复采集柔体帧、不干扰离散 PID/协同通信周期。
        const double time = GetMotionTime();
        if (validateFlexState) validateFlexState(time);
        if (projectPositions) projectAcceptedPositions(false);
        return;
    }
    // The native fixed-output-step loop adds dt repeatedly. Thousands of steps
    // can accumulate a larger error than its end tolerance and trigger an
    // artificial ~1e-12 s final dynamics step. Normalize accepted times before
    // PID, position projection, and recording, never after simulating that step.
    bool timeAdjusted = true;
    if(acceptedStepSize>0){
        ++acceptedStepIndex;
        const double exact=scheduledFrameTime>=0?scheduledFrameTime:std::min(acceptedEndTime,acceptedStepIndex*acceptedStepSize);
        const double current=GetMotionTime();
        const double tolerance=256*std::numeric_limits<double>::epsilon()*std::max({1.0,std::abs(current),std::abs(exact)});
        if(!std::isfinite(current)||std::abs(current-exact)>tolerance)
            throw std::runtime_error("积分器没有推进到请求的输出时刻，已中止以免记录错误时间轴。");
        timeAdjusted = current != exact;
        SetMotionTime(exact);
        GetTimestepper()->SetTime(exact);
    }
    const double time=GetMotionTime();
    if(validateFlexState)validateFlexState(time);
    if(projectPositions)projectAcceptedPositions(timeAdjusted);
    if(acceptedStepSize>0)rejectNativeGeometryBoundary(*this);
    validateNativeAcceptedConstraints(*this);
    if(captureFlexState)captureFlexState(time);
    for(auto& controller:controllers)update(controller,*this,time);
    if(onAcceptedStepCosim)onAcceptedStepCosim(*this,time);
}

} // namespace MotionOcc
