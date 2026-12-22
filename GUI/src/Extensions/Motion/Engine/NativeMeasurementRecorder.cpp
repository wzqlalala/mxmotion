#include "NativeMeasurementRecorder.h"
#include "NativeEvaluationError.h"

namespace MotionOcc {
using Q=motion::measure::Quantity;

NativeMeasurementRecorder::NativeMeasurementRecorder(const NativeMotionDocument& doc) {
    for (const auto& value:doc.collection("sensors")) {
        const auto row=value.toObject();
        if (!row.value("enabled").toBool(true)) continue;
        const int id=row.value("id").toInt();
        Source source;
        source.name=QString("S%1 · %2").arg(id).arg(row.value("name").toString());
        source.spec=nativeMeasure(row,&doc);
        if(row["sensorType"]=="DriveActuation") source.spec.kind="drives";
        const auto& spec=source.spec;
        source.angle=spec.quantity==Q::Twist || (spec.quantity==Q::JointCoordinate && spec.rotational);
        int n=motion::measure::isVector(spec.quantity)?3:1;
        if (motion::measure::availability(spec.quantity)!=motion::measure::Availability::Recorded) {
            for (int k=0;k<n;++k) source.live.push_back(nativeChannelName(id,k));
        } else if (!spec.expression.isEmpty()) {
            source.formula=physicalSensorProgram(doc,spec,[this](const NativeMeasure& s,motion::measure::Component axis,double){
                return motion::measure::evaluate(s,recorded).select(axis)*nativeMeasureScale(s);
            });
        }
        channels.push_back({"sensors",id,"SensorValue",nativeMeasureUnit(spec),n,{}});
        if(motion::measure::hasDistanceSegment(spec.quantity)) {
            source.ruler=int(rulers.size());
            for(const auto* key:{"RulerPointA","RulerPointB"}) rulers.push_back({"sensors",id,key,"mm",3,{}});
        }
        sources.push_back(std::move(source));
    }
    QSet<QString> seen;
    for(const auto& v:doc.root["measurementView"].toObject()["watched"].toArray()) {
        const auto key=v.toString();
        const auto parts=key.split('/');
        const auto base=key.section('/',0,2);
        if(parts.size()!=4 || parts[0]=="sensors" || seen.contains(base)) continue;
        seen.insert(base);
        bool valid=false;
        const int id=parts[1].toInt(&valid);
        if(!valid || id<0 || trackKinematic(parts[0],id,parts[2])) continue;
        try {
            if(parts[0]=="joints" || parts[0]=="drives") {
                const bool joint=parts[0]=="joints";
                // 广义坐标在归档中与驱动同名，只有运动副需换成测量定义名。
                QString variable=parts[2];
                if(joint && variable=="Coordinate") variable="JointCoordinate";
                else if(joint && variable=="Rate") variable="JointRate";
                QJsonObject row{{"sensorType",joint?"JointReaction":"DriveActuation"},{"variable",variable},
                                {joint?"targetJointId":"targetDriveId",id}};
                auto spec=nativeMeasure(row,&doc);
                spec.kind=parts[0];
                spec.variable=parts[2];
                watched.push_back(spec);
            } else if(parts[0]=="vectorForces" && doc.entity(parts[0],id)["loadType"]=="Aerodynamic" &&
                      (parts[2]=="ForceI" || parts[2]=="PointI" || parts[2]=="MomentCM")) {
                // 合成通道与回放从同一个有效帧的三个标量组成。
                auto spec=outputMeasure(doc,parts[0],id,"Magnitude");
                spec.variable=parts[2];
                watched.push_back(spec);
            } else watched.push_back(outputMeasure(doc,parts[0],id,parts[2]));
        } catch(const std::bad_alloc&) {throw;}
          catch(const std::exception&) {
              if(parts[0]=="joints") {
                  try {watched.push_back(outputMeasure(doc,parts[0],id,parts[2]));}
                  catch(const std::bad_alloc&) {throw;}
                  catch(const std::exception&) { /* 部分通道只保存在结果归档中。 */ }
              }
          }
    }
}

void NativeMeasurementRecorder::append(NativeMotionSystem& system) {
    const double time=system.GetMotionTime();
    if (!sources.empty() || !watched.empty() || !motionFields.empty()) recorded=recordedView(system,time);
    for (size_t i=0;i<sources.size();++i) {
        auto& src=sources[i];
        auto& out=channels[i];
        try {
            auto& values=src.staged;
            if (!src.live.empty()) {
                values.clear();
                for(const auto& key:src.live) {
                    const auto& sample=motion::measure::lastAt(system.channel_results,key,time);
                    values.push_back(sample.value*nativeMeasureScale(src.spec));
                }
            } else if (src.formula) values={src.formula(time)};
            else values=nativeSensorSample(src.spec,recorded);
            if (values.size()!=size_t(out.components) ||
                !std::all_of(values.begin(),values.end(),[](double x){return std::isfinite(x);}))
                throw std::runtime_error("测量分量缺失或超出有效数值范围。");
            if(src.ruler>=0) {
                src.segment=motion::measure::distanceSegment(src.spec,recorded);
                const auto distance=src.segment.value_mm;
                if(!std::isfinite(distance) || std::abs(distance-values[0])>1.e-7*std::max(1.,std::abs(distance)))
                    throw std::runtime_error("测量与标尺来自不同状态。");
            }
            if (src.angle && !out.values.empty())
                values[0]+=360.*std::floor((out.values.back()-values[0])/360.+.5);
        } catch (const std::bad_alloc&) {throw;}
          catch (const std::exception& e) {
            throw NativeEvaluationError("sensors",out.sourceId,src.name+" · "+measurementDiagnostic(e));
        }
    }
    acceptMeasurementInputs(system,time);
    for(size_t i=0;i<sources.size();++i) {
        auto& values=channels[i].values;
        const auto& data=sources[i].staged;
        values.insert(values.end(),data.begin(),data.end());
        const auto& src=sources[i];
        if(src.ruler>=0) {
            auto index=src.ruler;
            for(const auto& point:{src.segment.a_mm,src.segment.b_mm}) {
                auto& out=rulers[index++].values;
                out.insert(out.end(),{point.x(),point.y(),point.z()});
            }
        }
    }
    // 界面刷新可能间隔多圈。只按已接受的输出帧展开转角，不能用上一次刷新值判圈。
    for(const auto& spec:watched) {
        if(spec.quantity!=Q::JointCoordinate || !spec.rotational) continue;
        try {
            auto angle=motion::measure::evaluate(spec,recorded).value.x()*nativeMeasureScale(spec);
            const auto previous=acceptedAngles.find(spec.source);
            if(previous!=acceptedAngles.end()) angle+=360.*std::floor((previous->second-angle)/360.+.5);
            if(std::isfinite(angle)) acceptedAngles[spec.source]=angle;
            else acceptedAngles.erase(spec.source);
        } catch(const std::bad_alloc&) {throw;}
          catch(const std::exception&) {acceptedAngles.erase(spec.source);}
    }
    ++count;
}

MeasurementFrame NativeMeasurementRecorder::snapshot(const NativeMotionInput& input,const NativeMotionSystem& system,double time) const {
    MeasurementFrame frame;
    frame.count=count;frame.time=time;
    auto add=[&](const ResultChannel& channel) {
        if(channel.values.size()<size_t(channel.components)) return;
        frame.readings.push_back({channel.sourceType,channel.sourceId,channel.variable,channel.unit,channel.components,
            std::vector<double>(channel.values.end()-channel.components,channel.values.end())});
    };
    for(const auto& channel:channels) add(channel);
    for(const auto& channel:rulers) add(channel);
    auto airVector=[&](int id,const QString& key,const QString& unit) {
        const auto base="vectorForces."+std::to_string(id)+"."+key.toStdString();
        const auto u=unit.toStdString();
        const bool lower=key=="F" || key=="M";
        return std::vector<double>{recorded.scalar(base+(lower?"x":"X"),u),
                                   recorded.scalar(base+(lower?"y":"Y"),u),
                                   recorded.scalar(base+(lower?"z":"Z"),u)};
    };
    for(const auto& spec:watched) {
        try {
            if(spec.kind=="vectorForces" && spec.quantity==Q::ScalarChannel &&
               (spec.variable=="ForceI" || spec.variable=="PointI" || spec.variable=="MomentCM")) {
                const QString unit=spec.variable=="ForceI"?"N":spec.variable=="PointI"?"mm":"N·mm";
                const auto key=spec.variable=="ForceI"?"F":spec.variable=="PointI"?"Point":"M";
                frame.readings.push_back({spec.kind,spec.source,spec.variable,unit,3,airVector(spec.source,key,unit)});
                continue;
            }
            if(spec.quantity==Q::JointCoordinate && spec.rotational) {
                const auto angle=acceptedAngles.find(spec.source);
                if(angle!=acceptedAngles.end())
                    frame.readings.push_back({spec.kind,spec.source,spec.variable,nativeMeasureUnit(spec),1,{angle->second}});
                continue;
            }
            auto values=nativeSensorSample(spec,recorded);
            if(!std::all_of(values.begin(),values.end(),[](double n){return std::isfinite(n);})) continue;
            frame.readings.push_back({spec.kind,spec.source,spec.variable,nativeMeasureUnit(spec),int(values.size()),std::move(values)});
        } catch(const std::bad_alloc&) {throw;}
          catch(const std::exception&) { /* 缺失的测量不得填零。 */ }
    }
    const bool anchors=input.document.root["measurementView"].toObject()["viewportLabels"].toBool();
    if(!motionFields.empty())appendKinematics(system,frame,anchors);
    if(frame.readings.empty() || !anchors) return frame;
    // 只在刷新视口时取得作用点与矢量。与数值取自同一已接受帧，不在迭代期间重算载荷。
    QSet<QString> keys;
    auto key=[](const QString& type,int id,const QString& var){return type+"/"+QString::number(id)+"/"+var;};
    for(const auto& c:frame.readings) keys.insert(key(c.sourceType,c.sourceId,c.variable));
    auto append=[&](const QString& type,int id,const QString& variable,const QString& unit,std::vector<double> values) {
        const auto k=key(type,id,variable);
        if(keys.contains(k) || !std::all_of(values.begin(),values.end(),[](double n){return std::isfinite(n);}))return;
        keys.insert(k);
        frame.readings.push_back({type,id,variable,unit,int(values.size()),std::move(values)});
    };
    QSet<int> joints;
    QSet<QString> ready;
    auto supplement=[&](const NativeMeasure& spec) {
        const int id=spec.source;
        const auto& type=spec.kind;
        try {
            if(spec.quantity==Q::JointForce || spec.quantity==Q::JointForceOnI ||
               spec.quantity==Q::JointTorque || spec.quantity==Q::JointTorqueOnI ||
               spec.quantity==Q::JointCoordinate || spec.quantity==Q::JointRate) {
                if(spec.outputKey.empty()) joints.insert(id);
            } else if(type=="hydraulicCylinders" || type=="emaActuators" || type=="ehaActuators" || type=="drives") {
                const auto d=input.document.entity(type,id);
                if(type=="drives" || d["mountMode"]=="Joint")joints.insert(d.value("targetJointId").toInt(-1));
            } else if(type=="tires" && !ready.contains(key(type,id,"Tire"))) {
                auto take=[&](const QString& name,const QString& unit) {
                    auto v=recorded.scalar("tires."+std::to_string(id)+"."+name.toStdString(),unit.toStdString());
                    append(type,id,name,unit,{v});
                    return v;
                };
                if(take("Contact","1")>.5) {
                    for(auto letter:{"X","Y","Z"}) {
                        take(QString("Point")+letter,"mm");
                        for(auto axis:{"Forward","Lateral","Normal"})take(QString(axis)+letter,"1");
                    }
                    take("Fx","N");take("Fy","N");
                }
                ready.insert(key(type,id,"Tire"));
            } else if(type=="vectorForces" && spec.quantity==Q::ScalarChannel && !ready.contains(key(type,id,"Air"))) {
                append(type,id,"PointI","mm",airVector(id,"Point","mm"));
                append(type,id,"ForceI","N",airVector(id,"F","N"));
                append(type,id,"Drag","N",{recorded.scalar("vectorForces."+std::to_string(id)+".Drag","N")});
                for(const auto& a:{"AirX","AirY","AirZ"})
                    append(type,id,a,"m/s",{recorded.scalar("vectorForces."+std::to_string(id)+"."+a,"m/s")});
                ready.insert(key(type,id,"Air"));
            } else if(spec.quantity>=Q::LoadSigned && spec.quantity<=Q::LoadRate && !ready.contains(key(type,id,"Load"))) {
                const auto& v=recorded.load(spec.outputKey);
                append(type,id,"PointI","mm",{v.point_I.x,v.point_I.y,v.point_I.z});
                append(type,id,"PointJ","mm",{v.point_J.x,v.point_J.y,v.point_J.z});
                append(type,id,"ForceI","N",{v.force_I.x*.001,v.force_I.y*.001,v.force_I.z*.001});
                append(type,id,"ForceJ","N",{v.force_J.x*.001,v.force_J.y*.001,v.force_J.z*.001});
                ready.insert(key(type,id,"Load"));
            }
        } catch(const std::bad_alloc&) {throw;}
          catch(const std::exception&) { /* 缺少参考几何时仍保留原始读数。 */ }
    };
    for(const auto& src:sources) supplement(src.spec);
    for(const auto& spec:watched) supplement(spec);
    for(int id:joints) if(id>=0) {
        try {
            const auto& j=recorded.joint(id);
            const auto& a=j.node_I.pos;
            const auto& b=j.node_J.pos;
            const auto& q=j.node_J.rpos;
            append("joints",id,"Position","mm",{a.x,a.y,a.z});
            append("joints",id,"PositionJ","mm",{b.x,b.y,b.z});
            append("joints",id,"OrientationJ","1",{q.e0(),q.e1(),q.e2(),q.e3()});
        } catch(const std::bad_alloc&) {throw;}
          catch(const std::exception&) { /* 不用零替代缺失的位置。 */ }
    }
    frame.poses.reserve(input.bodies.size());
    for(const auto& body:input.bodies) {
        BodyState state;
        state.bodyId=body.body.id;
        try {
            const auto value=recorded.at(state.bodyId);
            state.positionMm={value.pos.x,value.pos.y,value.pos.z};
            state.rotation={value.rpos.e0(),value.rpos.e1(),value.rpos.e2(),value.rpos.e3()};
            frame.poses.push_back(state);
        } catch(const std::out_of_range&) {frame.poses.clear();break;}
    }
    return frame;
}
}
