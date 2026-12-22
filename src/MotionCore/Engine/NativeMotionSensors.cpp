#include "NativeJointFriction.h"
#include "NativeMeasurements.h"
#include <stdexcept>

namespace MotionOcc {
QString measurementDiagnostic(const std::exception& error) {
    QString s=QString::fromUtf8(error.what());
    return s.replace("undefined measurement direction","方向无效，请指定非零方向或重新拾取轴线。")
        .replace("undefined measurement orientation","测量的参考姿态无效。")
        .replace("distance derivative at coincident points","两点重合，无法确定连线方向和距离变化率。")
        .replace("undefined axial twist","当前姿态下绕指定轴的转角无定义。")
        .replace("non-finite measurement","测量结果超出有效数值范围。")
        .replace("measurement component mismatch","测量类型与分量不匹配。")
        .replace("load does not record kinematics","该载荷没有记录所选运动量。")
        .replace("missing measurement surface","缺少测量面，请重新拾取。")
        .replace("missing finite geometry","缺少有限边或面，请重新拾取。")
        .replace("missing measurement body","测量引用的运动体不存在。")
        .replace("missing live body ","测量引用的运动体不可用，编号 ")
        .replace("missing recorded channel ","本次运行未记录通道 ")
        .replace("channel unit mismatch ","记录单位不一致，通道 ")
        .replace("channel time mismatch ","记录时刻不一致，通道 ");
}

namespace {
using Q = motion::measure::Quantity;
using V = motion::measure::Vector;
V vector(const QJsonValue& v) {
    if (v.isArray()) {
        const auto a = v.toArray();
        return {a[0].toDouble(), a[1].toDouble(), a[2].toDouble()};
    }
    const auto o = v.toObject();
    return {o["x"].toDouble(),o["y"].toDouble(),o["z"].toDouble()};
}
motion::measure::Point point(const QJsonObject& p) {
    return {p.value("bodyId").toInt(-1),vector(p.value("localPos"))};
}
}

NativeMeasure nativeMeasure(const QJsonObject& o, const NativeMotionDocument* doc) {
    NativeMeasure s;
    const auto type = o.value("sensorType").toString();
    QString v = o.value("variable").toString();
    s.variable=v;
    static const QMap<QString,Q> bodyVars{
        {"Position",Q::Position},{"Rotation",Q::EulerYXZ},{"Velocity",Q::Velocity},
        {"Acceleration",Q::Acceleration},{"AngularVelocity",Q::AngularVelocity},
        {"AngularAcceleration",Q::AngularAcceleration}};
    static const QMap<QString,Q> pairVars{
        {"Distance",Q::Distance},{"RelVelocity",Q::DistanceRate},{"RelAcceleration",Q::DistanceAcceleration},
        {"DeltaPosition",Q::RelativePosition},{"DeltaVelocity",Q::RelativeVelocity},
        {"DeltaAcceleration",Q::RelativeAcceleration},{"SignedPlaneDistance",Q::SignedPlaneDistance},
        {"SurfaceDistance",Q::SurfaceDistance},{"PointEdgeDistance",Q::FeatureDistance},
        {"EdgeEdgeDistance",Q::FeatureDistance},{"EdgeFaceDistance",Q::FeatureDistance},{"FaceFaceDistance",Q::FeatureDistance}};
    static const QMap<QString,Q> jointVars{
        {"ReactionForce",Q::JointForce},{"ReactionTorque",Q::JointTorque},
        {"JointReactionForce",Q::JointForceOnI},{"JointReactionTorque",Q::JointTorqueOnI},
        {"JointCoordinate",Q::JointCoordinate},{"JointRate",Q::JointRate}};
    static const QMap<QString,Q> driveVars{
        {"ReactionForce",Q::DriveReactionForce},{"ReactionTorque",Q::DriveReactionTorque},
        {"ActuationForce",Q::DriveForce},{"ActuationTorque",Q::DriveTorque},
        {"ImposedValue",Q::DriveInput},{"Coordinate",Q::DriveInput},{"Rate",Q::DriveSpeed},
        {"ImposedSpeed",Q::DriveSpeed},{"ImposedAcc",Q::DriveAcceleration},
        {"CoordinateAcceleration",Q::DriveAcceleration}};
    if (o.value("coordSystem").toString()=="BodyFixed") s.axes=o.value("referenceBodyId").toInt(-1);
    if(type=="Expression") {
        s.quantity=Q::ScalarChannel;
        s.expression=o.value("expression").toString().trimmed();
        s.source=o.value("id").toInt(-1);
        s.outputUnit=o.value("outputUnit").toString("1").toStdString();
        if(s.expression.isEmpty()) throw std::invalid_argument("请填写测量函数。");
    } else if(type=="Output" && doc) {
        auto def=outputMeasure(*doc,o.value("sourceType").toString(),o.value("sourceId").toInt(-1),v);
        def.axes=s.axes;
        return def;
    } else if (type.startsWith("Body") && bodyVars.contains(v)) {
        s.quantity=bodyVars.value(v);
        s.a={o.value("targetBodyId").toInt(-1), vector(o.value("referencePoint"))};
        if (s.a.body<0) throw std::invalid_argument("请为体测量指定被测运动体。");
    } else if (type=="Distance" && (v.isEmpty() || pairVars.contains(v))) {
        s.quantity=pairVars.value(v,Q::Distance);
        s.a=point(o.value("pointA").toObject());
        s.b=point(o.value("pointB").toObject());
        if (s.quantity==Q::SignedPlaneDistance)
            s.axis=motion::measure::normalized(vector(o.value("planeNormal")));
        if(s.quantity==Q::SurfaceDistance || s.quantity==Q::FeatureDistance) {
            using namespace motion::measure;
            auto triangles=[&](const QString& data,const QString& ref) {
                std::vector<Triangle> mesh;
                const auto array=o.value(data).toArray();
                mesh.reserve(array.size());
                for(const auto& tri:array) {
                    const auto t=tri.toArray();
                    if(t.size()!=3) throw std::invalid_argument("测量离散几何缺少三个顶点。");
                    for(const auto& item:t) {
                        const auto xyz=item.toArray();
                        if(xyz.size()!=3 || !xyz[0].isDouble() || !xyz[1].isDouble() || !xyz[2].isDouble())
                            throw std::invalid_argument("测量离散几何的顶点坐标不完整。");
                    }
                    mesh.push_back({vector(t[0]),vector(t[1]),vector(t[2])});
                }
                if(mesh.empty() && o.value(ref).toObject().isEmpty()) throw std::invalid_argument("请在三维模型中拾取测量所需的边或面。");
                return mesh;
            };
            auto b=triangles("surfaceTriangles","surfaceRef");
            if(s.quantity==Q::SurfaceDistance) s.surface_mm=std::make_shared<std::vector<Triangle>>(std::move(b));
            else {
                std::vector<Triangle> a;
                if(v=="PointEdgeDistance") a.push_back({s.a.local_mm,s.a.local_mm,s.a.local_mm});
                else a=triangles("featureTrianglesA","featureRefA");
                if(!a.empty()) s.geometryA_mm=std::make_shared<FeatureGeometry>(std::move(a));
                if(!b.empty()) s.geometryB_mm=std::make_shared<FeatureGeometry>(std::move(b));
            }
        }
    } else if (type=="Angle") {
        s.quantity=v=="SwingAngle"?Q::SwingAngle:Q::Twist;
        s.a.body=o.value("bodyAId").toInt(-1);
        s.b.body=o.value("bodyBId").toInt(-1);
        s.axisBody=o.value("axisBodyId").toInt(-1);
        s.axis=motion::measure::normalized(vector(o.value("axisDirection")));
        if (s.quantity==Q::SwingAngle) s.axisB=motion::measure::normalized(vector(o.value("axisDirectionB")));
    } else if (type=="JointReaction" && doc && v=="SwingAngle") {
        const auto joint=doc->entity("joints",o.value("targetJointId").toInt(-1));
        if(joint.value("jointType")!="Spherical") throw std::invalid_argument("摆角测量需要选择球副。");
        s.quantity=Q::SwingAngle;
        s.a.body=joint.value("actionBodyId").toInt(-1);
        s.b.body=joint.value("baseBodyId").toInt(-1);
        s.axis=s.axisB=joint.contains("axis")?motion::measure::normalized(vector(joint.value("axis"))):V(0,0,1);
    } else if (type=="JointReaction" && doc && (v=="FrictionForceZ" || v=="FrictionTorqueZ" || v=="RadialLoad")) {
        return outputMeasure(*doc,"joints",o.value("targetJointId").toInt(-1),v);
    } else if (type=="JointReaction" && jointVars.contains(v)) {
        s.quantity=jointVars.value(v);
        s.source=o.value("targetJointId").toInt(-1);
        s.shiftMoment=o.value("useMomentPoint").toBool();
        if (s.shiftMoment) s.momentPoint=point(o.value("momentPoint").toObject());
        if (doc) {
            const auto jt=doc->entity("joints",s.source).value("jointType").toString();
            s.rotational=jt=="Revolute" || jt=="Cylindrical" || jt=="Screw";
        }
    } else if (type=="DriveActuation" && driveVars.contains(v)) {
        s.quantity=driveVars.value(v);
        s.source=o.value("targetDriveId").toInt(-1);
        s.rotational=doc && doc->entity("drives",s.source).value("motionType").toString()=="Rotation";
    } else {
        throw std::invalid_argument(QStringLiteral("测量 %1 的类型与变量不匹配（%2 / %3）。")
                    .arg(o.value("id").toInt()).arg(type,v).toStdString());
    }
    return s;
}

motion::measure::Component nativeComponent(const NativeMeasure& s, const QString& key) {
    using C = motion::measure::Component;
    if (!motion::measure::isVector(s.quantity)) return C::Scalar;
    if (key=="X") return C::X;
    if (key=="Y") return C::Y;
    if (key=="Z") return C::Z;
    if (key=="Magnitude" || key=="Mag") return C::Magnitude;
    throw std::invalid_argument("矢量测量须选定分量或模值才能用于标量函数。");
}

QString nativeMeasureUnit(const NativeMeasure& s) {
    auto u = QString::fromUtf8(motion::measure::unit(s));
    if(s.quantity==Q::ScalarChannel) return u;
    return u.replace("mN","N").replace("rad","°").replace("*","·").replace("^2","²");
}

double nativeMeasureScale(const NativeMeasure& s) {
    if(s.quantity==Q::ScalarChannel) return 1.;
    const char* u = motion::measure::unit(s);
    if (*u=='r') return 57.295779513082320876;
    if (u[0]=='m' && u[1]=='N') return s.reverseEffort?-.001:.001;
    return 1;
}

std::vector<double> nativeSensorSample(const NativeMeasure& s, const motion::measure::View& view) {
    const auto sample=motion::measure::evaluate(s,view);
    const auto v=sample.value*nativeMeasureScale(s);
    if (sample.vector) return {v.x(),v.y(),v.z()};
    return {v.x()};
}

std::vector<double> evaluateNativeSensor(const QJsonObject& row,const std::map<int,motion::state_kinematic>& bodies,
                                        const std::map<int,motion::joint_result>& joints,
                                        const std::map<int,motion::motion_result>& drives) {
    // 兼容静态和线性化调用，其驱动广义坐标已换为工程单位。
    motion::measure::View view;
    view.body=[&](int id){return bodies.at(id);};
    view.joint=[&](int id)->const motion::joint_result& {return joints.at(id);};
    view.drive=[&](int id)->const motion::motion_result& {return drives.at(id);};
    return nativeSensorSample(nativeMeasure(row),view);
}

std::string nativeChannelName(int id, int axis) {
    return "Sensor."+std::to_string(id)+"."+std::to_string(axis);
}

void registerNativeMeasurements(NativeMotionSystem& system, const NativeMotionDocument& doc) {
    using namespace motion::measure;
    const auto rows=doc.collection("sensors");
    if (rows.isEmpty()) return;
    auto view=std::make_shared<View>(live(system.nativeBodies));
    for (const auto& rv : rows) {
        const auto row=rv.toObject();
        if (!row.value("enabled").toBool(true)) continue;
        const auto spec=nativeMeasure(row,&doc);
        if(!spec.expression.isEmpty()) {
            // 编译阶段即校核量纲、引用和循环依赖，防止计算结束才发现错误。
            physicalSensorProgram(doc,spec,{});
        }
        if (availability(spec.quantity)==Availability::Recorded) continue;
        const int id=row.value("id").toInt();
        const bool vectorValue=isVector(spec.quantity);
        const Component axes[]={Component::X,Component::Y,Component::Z};
        for (int i=0;i<(vectorValue?3:1);++i)
            registerChannel(system,nativeChannelName(id,i),spec,vectorValue?axes[i]:Component::Scalar,
                            view,row.value("name").toString().toStdString());
    }
}

std::function<double(double)> nativeFeedbackReader(NativeMotionSystem& system, const QJsonObject& row) {
    using namespace motion::measure;
    if(!system.sourceInput) throw std::invalid_argument("反馈测量缺少模型上下文。");
    const auto spec=nativeMeasure(row,&system.sourceInput->document);
    if(!spec.expression.isEmpty()) return liveFeedbackFormula(system,row);
    const auto axis=nativeComponent(spec,row.value("componentMode").toString("Magnitude"));
    if (availability(spec.quantity)==Availability::Recorded)
        throw std::invalid_argument("反馈输入须为步内可用的测量。");
    return [spec,axis,view=live(system.nativeBodies)](double) {
        return evaluate(spec,view).select(axis)*nativeMeasureScale(spec);
    };
}
} // namespace MotionOcc
