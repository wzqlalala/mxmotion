#include "check_models.h"
#include "sequence_regression.h"
#include "sequence_edges.h"
#include "actuator_regression.h"
#include "joint_slip.h"
#include "LoadTransferChecks.h"
#include "CurveSamplerChecks.h"
#include "AeroEvaluationChecks.h"


// 保持同一径向力和试件惯量。各运动副只启用其实际存在的轴向自由度。
void checkFriction() {
    for(const QString& type:QStringList{"Translational","Revolute","Cylindrical","Spherical"}) {
        Doc d=read("joint-friction");
        const bool linear=type=="Translational" || type=="Cylindrical";
        const bool angular=type=="Revolute" || type=="Cylindrical";
        auto joint=d.entity("joints",0);
        joint["jointType"]=type;
        put(d,"joints",joint);
        auto b=d.entity("bodies",1);
        b["initialVelocity"]=QJsonObject{{"x",0},{"y",0},{"z",linear?200.:0.}};
        b["initialAngularVelocity"]=QJsonObject{{"x",0},{"y",0},{"z",angular?-180.:0.}};
        put(d,"bodies",b);
        auto data=d.root["motionData"].toObject();
        QJsonArray requested;
        for(const auto& value:d.collection("sensors")){
            auto s=value.toObject();
            int i=s["id"].toInt();
            if((i==2 && !linear) || (i==3 && !angular))continue;
            if(i==5 && !linear)s["expression"]="J0_FrictionTorqueZ / 5mm - S3 / 5mm";
            if(linear || angular)requested.append(s);
        }
        data["sensors"]=requested;d.root["motionData"]=data;
        if(!linear && !angular) {
            const auto accepted=validateNativeMotionDocument(d,err);
            bool refused=!accepted;
            if(accepted){
                try {auto r=solve(d);refused=!r.complete();}
                catch(const std::exception& ex){err=QString::fromUtf8(ex.what());refused=true;}
            }
            test("A09 球面副独立摩擦项拒绝",refused && err.contains("摩擦"),err);
            continue;
        }
        auto r=solve(d);
        const auto contains=[](const R& result,const QString& key) {
            return std::any_of(result.channels.cbegin(),result.channels.cend(),[&](const auto& c){
                return c.sourceType=="joints" && c.sourceId==0 && c.variable==key;
            });
        };
        const double normal=last(r,"sensors",4,"SensorValue");
        double v=last(r,"bodies",1,"Velocity");
        double w=last(r,"bodies",1,"AngularVelocity")*std::acos(-1.)/180.;
        const auto force=linear?last(r,"sensors",2,"SensorValue"):0.;
        const auto torque=angular?last(r,"sensors",3,"SensorValue"):0.;
        ResultChannel replay;
        bool ok=r.complete() && contains(r,"FrictionForceZ")==linear && contains(r,"FrictionTorqueZ")==angular &&
            nearValue(normal,20.) && (!linear || (v>0 && nearValue(force,-4.-.01*v))) &&
            (!angular || (w<0 && nearValue(torque,20.-2.*w))) &&
            replayMeasurement(d,d.entity("sensors",5),r,replay,err) && replay.values.size()==r.frames.size();
        if(ok)for(double k:replay.values)ok=ok && nearValue(k,0.);
        test("A09 "+type,ok,QString("径向 %1 N，轴向 %2 N，轴矩 %3 N·mm，速度 %4 mm/s，角速度 %5 rad/s ")
             .arg(normal).arg(force,0,'g',10).arg(torque,0,'g',10).arg(v).arg(w)+err);
        if(type=="Cylindrical"){
            const auto prev=checkPhysicalInput("prev(J0_FrictionForceZ,0[N])","N",d,&err) &&
                            !checkPhysicalInput("J0_FrictionForceZ","N",d,&err);
            test("A09 摩擦反馈需声明上一步",prev,err);
        }
        auto friction=joint["friction"].toObject();friction["enabled"]=false;
        joint["friction"]=friction;put(d,"joints",joint);
        data=d.root["motionData"].toObject();
        data["sensors"]=QJsonArray{};d.root["motionData"]=data;
        auto off=solve(d);
        const auto zero=[&](const QString& name) {
            if(!contains(off,name))return true;
            const auto& items=channel(off,"joints",0,name);
            return std::all_of(items.begin(),items.end(),[](double f){return nearValue(f,0.);});
        };
        test("A09 "+type+" 关闭摩擦，速度保持",off.complete() && zero("FrictionTorqueZ") &&
            zero("FrictionForceZ") && (!linear || nearValue(last(off,"bodies",1,"Velocity"),200.)) &&
            (!angular || nearValue(last(off,"bodies",1,"AngularVelocity"),-180.)),err);
    }
}

void run() {
    auto load = read("measurement-load");
    for (int k : {20, 25})
        for (double len : {150., 250.}) {
            auto d = load;
            auto force = d.entity("scalarForces", 4);
            force["forceFunction"] = QString("%1[N/mm] * max(0mm, 100mm - S12)").arg(k);
            put(d, "scalarForces", force);
            auto c = d.entity("bodies", 2);
            c["centerOfMass"] = QJsonObject{{"x", 0}, {"y", len}, {"z", 0}};
            put(d, "bodies", c);
            auto sensor = d.entity("sensors", 12);
            sensor["name"] = "AB 距离";
            put(d, "sensors", sensor);
            auto f = QString("AC_%1_%2.motion.json").arg(k).arg(len);
            require(writeNativeMotionDocument(f, d, err, true), err);
            Doc loaded;
            require(readNativeMotionDocument(f, loaded, err), err);
            auto r = solve(loaded);
            const auto &m = channel(r, "sensors", 12, "SensorValue");
            const auto &forceValues = channel(r, "scalarForces", 4, "SignedForce");
            double worst = 0;
            for (size_t j = 0; j < m.size(); ++j)
                worst = std::max(worst, std::abs(forceValues[j] - k * std::max(0., 100. - m[j])));
            test("01 载荷",
                 r.complete() && m.size() == 51 && nearValue(m.back(), 90.) &&
                     nearValue(forceValues.back(), 10. * k) && worst < 1.e-6,
                 QString("AC=%1 mm k=%2 N/mm AB=%3 mm F=%4 N 误差=%5")
                     .arg(len)
                     .arg(k)
                     .arg(m.back())
                     .arg(forceValues.back())
                     .arg(worst));
        }
    // 终点 0.700 s 不在 17 ms 的输出网格上。判定读取锁销实测行程，
    // 同时校核 0.697 s 尚未到位，避免通过放宽比较容差提前启动。
    {
        auto d = read("sequence");
        auto sc = d.entity("scenarios", 0);
        sc["stepSize"] = .017;
        auto actions = sc["actionSequence"].toArray();
        auto pin = actions.at(0).toObject();
        pin["duration"] = .7;
        actions[0] = pin;
        sc["actionSequence"] = actions;
        put(d, "scenarios", sc);
        const auto r = solve(d);
        const auto &m = channel(r, "sensors", 12, "SensorValue");
        const auto stride = m.size() / r.frames.size();
        require(stride > 0, "缺少锁销行程采样");
        bool before = false, endpoint = false;
        double started = -1., finished = -1.;
        for (size_t i = 0; i < r.frames.size(); ++i) {
            const double t = r.frames[i].seconds;
            if (nearValue(t, .697)) before = m.at(i * stride) < 10.;
            if (nearValue(t, .700)) endpoint = std::abs(m.at(i * stride) - 10.) < 1.e-9;
        }
        for (const auto &v : r.events) {
            auto e = v.toObject();
            if (e["actionId"].toInt() != 2) continue;
            if (e["event"] == "启动") started = e["time"].toDouble();
            if (e["event"] == "完成") finished = e["time"].toDouble();
        }
        test("02 非整步到位", r.complete() && before && endpoint && nearValue(started, .7) && nearValue(finished, 1.7),
             QString("主铰启动 %1 s，完成 %2 s").arg(started).arg(finished));
    }
    for (auto file : {"sequence", "timeout", "interlock", "unlock"}) {
        auto d = read(QString(file) == "unlock" ? "interlock" : file);
        if (QString(file) == "unlock") {
            auto j = d.entity("joints", 2);
            j["enabled"] = false;
            put(d, "joints", j);
        }
        auto r = solve(d);
        auto end = r.frames.back().seconds;
        const double angle = last(r, "drives", 1, "ImposedValue");
        require(!r.events.isEmpty(), "动作事件缺失");
        auto event = r.events.last().toObject();
        auto detail = QString("帧=%1 t=%2 s 主铰=%3° 终止=%4 末事件=%5")
                          .arg(r.frames.size())
                          .arg(end)
                          .arg(angle)
                          .arg(terminationText(r.termination),
                               QString::fromUtf8(QJsonDocument(event).toJson(QJsonDocument::Compact)));
        bool ok;
        if (QString(file) == "timeout")
            ok = r.termination == Term::SequenceTimeout && nearValue(end, .8);
        else if (QString(file) == "interlock")
            ok = r.termination == Term::ConstraintConflict && r.frames.size() == 51 && nearValue(end, .5) &&
                 nearValue(angle, 0.) && event["sourceId"] == 2;
        else if (QString(file) == "unlock")
            ok = r.complete() && r.frames.size() == 201 && nearValue(angle, 30.);
        else
            ok = r.complete();
        test(file, ok, detail);
    }
    for (const auto &input :
         {"prev(SF4_SignedForce,1mm)", "SF4_SignedForce", "J0_ReactionForce_X", "prev(SF4_SignedForce)"}) {
        auto ok = checkPhysicalInput(input, "N", load, &err);
        test(QString("拒绝 ") + input, !ok, err);
    }
    {
        auto d = load;
        auto row = d.entity("scalarForces", 4);
        row["forceFunction"] = "prev(SF4_SignedForce,1[N])+2[N]";
        put(d, "scalarForces", row);
        auto r = solve(d);
        const auto &values = channel(r, "scalarForces", 4, "SignedForce");
        double worst = 0;
        for (size_t i = 0; i < values.size(); ++i)
            worst = std::max(worst, std::abs(values[i] - (3. + 2 * i)));
        test("显式历史量", r.complete() && values.size() == 51 && worst < 1.e-7, QString("误差=%1").arg(worst));
    }
    {
        SolverCallbacks cb;
        bool stop = false;
        cb.progress = [&](double value) {
            if (value > .35)
                stop = true;
        };
        cb.stopRequested = [&] { return stop; };
        auto r = solve(load, cb);
        test("用户中止",
             r.termination == Term::UserStopped && r.frames.size() > 1 && r.frames.size() < 51 &&
                 !r.runId.isEmpty(),
             QString("保留 %1 帧").arg(r.frames.size()));
    }
    for (auto type : {"Dynamic", "Kinematic"})
        for (double dt : {.017, .013, .004}) {
            auto d = read("sequence");
            auto s = d.entity("scenarios", 0);
            s["stepSize"] = dt;
            s["eventSampleStep"] = .005;
            s["analysisType"] = type;
            auto actions = s["actionSequence"].toArray();
            auto row = actions.at(1).toObject();
            row["trigger"] = "Formula";
            row["conditionUnit"] = "N";
            row["threshold"] = 20.;
            row["hysteresis"] = .2;
            row["dwell"] = .03;
            row["condition"] =
                "table_hold(t,[s],[N],0,18,0.40,20,0.41,20,0.415,19,0.44,19,0.45,20,0.46,19.9,0.47,20,1,22)";
            actions[1] = row;
            s["actionSequence"] = actions;
            put(d, "scenarios", s);
            auto r = solve(d);
            int times = 0;
            double actual = -1.;
            for (const auto &v : r.events) {
                auto e = v.toObject();
                if (e["actionId"] == 2 && e["event"] == "启动") {
                    times++;
                    actual = e["time"].toDouble();
                }
            }
            auto has = [&](double t) {
                return std::any_of(r.frames.begin(), r.frames.end(),
                                   [&](auto &f) { return std::abs(f.seconds - t) < 1.e-9; });
            };
            bool intact = has(.5) && has(1.48);
            for (int i = 0; i <= 96; ++i)
                intact = intact && has(i * .005);
            for (int i = 0; i * dt <= 2.; ++i)
                intact = intact && has(i * dt);
            for (size_t i = 1; i < r.frames.size(); ++i)
                intact = intact && r.frames[i].seconds > r.frames[i - 1].seconds + 1.e-9;
            test("动作采样", r.complete() && intact && times == 1 && std::abs(actual - .48) < 1.e-8,
                 QString("%1 间隔=%2 ms 触发=%3 s 次数=%4 原步长及补采网格齐全=%5")
                     .arg(type)
                     .arg(dt * 1000)
                     .arg(actual)
                     .arg(times)
                     .arg(intact));
        }
    for (auto file : {"joint-friction", "pid-measurement", "support-moment", "actuator-feedback", "spatial-rod"}) {
        auto d = read(file);
        auto r = solve(d);
        auto ok = r.complete();
        if (QString(file) == "actuator-feedback")
            ok = ok &&
                 nearValue(last(r, "sensors", 81, "SensorValue"), last(r, "emaActuators", 1, "ControlSignal")) &&
                 last(r, "sensors", 80, "SensorValue") > 1400.;
        if (QString(file) == "spatial-rod")
            ok = ok && r.frames.size() == 201;
        test(file, ok, QString("帧=%1 t=%2 s").arg(r.frames.size()).arg(r.frames.back().seconds));
    }
}
void runFlex() {
    double baseTail = 0;
    for (int i = 0; i < 5; ++i) {
        auto d = read(QString("beam-%1").arg(i % 4));
        auto row = d.entity("autoFlexBodies", 1);
        if (i == 4) {
            // 默认瑞利阻尼参数，对应节点应力峰值检验。沿用同一阶数与频率上限。
            NativeFlexSettings defaults;
            defaults.cutoff = 1200.;
            defaults.write(row);
            put(d, "autoFlexBodies", row);
        }
        auto settings = NativeFlexSettings::read(row);
        auto r = solve(d);
        require(r.complete() && !r.flexBodies.empty(), r.diagnostics.join(" "));
        auto &body = r.flexBodies.at(0);
        const auto &hz = body.modalBasis.frequenciesHz;
        const auto &modes = body.modalCoordinates;
        double peak = 0, tail = 0;
        QFile trace(QString("beam-%1.csv").arg(i));
        require(trace.open(QIODevice::WriteOnly | QIODevice::Truncate), "无法写入模态坐标");
        for (size_t k = 0; k < modes.size(); ++k) {
            const auto t = r.frames.at(k).seconds;
            trace.write(QByteArray::number(t, 'g', 14));
            for (const auto q : modes[k]) {
                trace.write("," + QByteArray::number(q, 'g', 14));
                peak = std::max(peak, std::abs(q));
                if (t > .12)
                    tail = std::max(tail, std::abs(q));
            }
            trace.write("\n");
        }
        if (i == 0)
            baseTail = tail;
        double relative = 1.;
        if (!hz.empty() && !modes.empty() && !modes.front().empty()) {
            const double h = r.frames.at(1).seconds - r.frames.at(0).seconds;
            const double w = 6.2831853071795864769 * hz.front(), dh = 2 * w * h * settings.dampingRatio(hz.front());
            double sum = 0, norm = 0;
            for (size_t k = 100; k + 1 < modes.size() && k <= 400; ++k) {
                double q = modes.at(k).at(0), diff = (1 + dh + w * w * h * h) * modes.at(k + 1).at(0) -
                                                     (2 + dh) * q + modes.at(k - 1).at(0);
                sum += diff * diff;
                norm += q * q;
            }
            if (norm > 0.)
                relative = std::sqrt(sum / norm);
        }
        auto valid = relative < 1.e-6 && peak > 1.e-14 && !hz.empty() && modes.size() == r.frames.size() &&
                     r.frames.size() == 1601 && body.modalBasis.cutoffHz == 1200 && hz.back() <= 1200. &&
                     body.modalBasis.diagnostics.contains(settings.description()) && (!i || tail < .92 * baseTail);
        test(QString("F02 beam-%1").arg(i), valid,
             QString("帧数=%1 f1=%2 Hz 峰值=%3 末段=%4 残差=%5 %6")
                 .arg(modes.size())
                 .arg(hz.empty() ? -1. : hz[0])
                 .arg(peak)
                 .arg(tail)
                 .arg(relative)
                 .arg(settings.description()));
    }
    // 单独验证结构导出，取消截断以比较四阶频率，使用非连续源节点号。
    auto d = read("beam-0");
    auto row = d.entity("autoFlexBodies", 1);
    row.remove("freqCutoff");
    auto mesh = row.value("mesh").toObject();
    QJsonArray ids;
    for (int j = 0; j < 28; ++j)
        ids.append(12345 + 2 * j);
    mesh["nodeIds"] = ids;
    row["mesh"] = mesh;
    put(d, "autoFlexBodies", row);
    auto in = prepare(d);
    RigidFlexResult inspected;
    auto state = inspectNativeFlexModes(in, 1, inspected, err);
    require(state == SolveStatus::Completed && !inspected.modalBasis.frequenciesHz.empty(), err);
    QStringList hz;
    for (double v : inspected.modalBasis.frequenciesHz)
        hz << QString::number(v, 'g', 16);
    QFile reference("beam-modes.txt");
    require(reference.open(QIODevice::WriteOnly | QIODevice::Truncate), "无法写入频率");
    reference.write(hz.join('\n').toUtf8());
    reference.close();
    for (QString ext : {"bdf", "inp"}) {
        FlexDeckSummary s;
        auto ok = exportFlexModalDeck(in.geometry->flexBodies.at(0), "beam-modes." + ext, s, err);
        if (ok && ext == "bdf") {
            QFile bdf("beam-modes.bdf");
            ok=bdf.open(QIODevice::ReadOnly | QIODevice::Text) &&
               bdf.readAll().contains("DISPLACEMENT(PLOT) = ALL\nBEGIN BULK\nPARAM,POST,-1\nPARAM,COUPMASS,-1\n");
        }
        test("F04 " + ext,
             ok && std::abs(s.massKg - .05652) < 1.e-10 && s.nodes == 28 && s.cells == 36 && s.fixed == 4 &&
                 s.modes == 4 && inspected.sourceNodeIds.size() == 28,
             s.description() + err + " " + hz.join(", "));
    }
}
// v1 工程没有 nativeMotion。旧版嵌套工程则将曲线单独保存，按方案 ID 关联。
void checkLegacyLoad(const QDir &examples) {
    for (const QString &name : {QString("rigid_results"), QString("native-forces")}) {
        Doc d;
        const bool readOk = readNativeMotionDocument(examples.filePath(name + ".mxmotion"), d, err);
        require(readOk, err);
        const auto sc = d.collection("scenarios");
        require(!sc.isEmpty(), name + " 缺少方案");
        const auto requests = sc.at(0).toObject()["curveRequests"].toArray();
        bool ok = false;
        if (name == "rigid_results") {
            const auto drive = d.entity("drives", 109);
            ok = requests.size() == 3 && d.bodyPartBindings.value(41) == QVector<int>{2} &&
                 drive["controlMode"].toString() == "Velocity" && nearValue(drive["constantValue"].toDouble(), 105.);
        } else {
            ok = requests.size() == 4 && sc.at(0).toObject()["id"].toInt(-1) == 0;
        }
        test("旧工程解析 " + name, ok, QString("曲线=%1").arg(requests.size()));
    }
}

// 有限面限于正方形边界。有向平面延伸到无穷远，翻转法向时只改变代数符号。
void checkRuler() {
    using namespace motion::measure;
    using V = motion::measure::Vector;
    Definition d;
    d.a.body=1;d.b.body=2;
    d.surface_mm=std::make_shared<std::vector<Triangle>>(std::initializer_list<Triangle>{
        {V(-10,-10,0), V(10,-10,0), V(10,10,0)},
        {V(-10,-10,0), V(10,10,0), V(-10,10,0)}});
    d.geometryB_mm=std::make_shared<FeatureGeometry>(*d.surface_mm);
    motion::state_kinematic pose{};
    pose.pos={17.,-30.,5.};
    View view;
    view.body=[&](int){return pose;};
    double error=0.;
    int count=0;
    for(double theta:{0.,.41,1.5707963267948966}) {
        pose.rpos=motion::Quaternion(std::cos(theta/2),0.,std::sin(theta/2),0.);
        auto world=[&](double x,double y,double z){
            return V(17.+x*std::cos(theta)+z*std::sin(theta),-30.+y,5.-x*std::sin(theta)+z*std::cos(theta));
        };
        for(double x:{-13.,-10.,0.,10.,13.}) for(double y:{-14.,0.,10.,14.}) for(double z:{-4.,0.,4.}) {
            d.a.local_mm=V(x,y,z);
            d.geometryA_mm=std::make_shared<FeatureGeometry>(std::vector<Triangle>{{d.a.local_mm,d.a.local_mm,d.a.local_mm}});
            const auto x1=std::clamp(x,-10.,10.),y1=std::clamp(y,-10.,10.);
            auto point=world(x,y,z);
            auto check=[&](Quantity kind, V end,double expected) {
                d.quantity=kind;
                const auto s=distanceSegment(d,view);
                auto scalar=evaluate(d,view).value.x();
                for(double err:{(s.a_mm-point).Length(),(s.b_mm-end).Length(),
                                std::abs(s.value_mm-expected),std::abs(scalar-expected)}){
                    require(std::isfinite(err),"有限距离或端点出现非有限数");
                    error=std::max(error,err);
                }
                ++count;
            };
            const double distance=std::hypot(std::hypot(x-x1,y-y1),z);
            for(auto kind:{Quantity::SurfaceDistance,Quantity::FeatureDistance})
                check(kind,world(x1,y1,0.),distance);
            for(double sign:{-1.,1.}){
                d.axis=V(0.,0.,sign);
                check(Quantity::SignedPlaneDistance,world(x,y,0.),sign*z);
            }
        }
    }
    test("A07 有限面边界、角点、法向正负和世界坐标",count==720 && error<1.e-10,
         QString("%1 项，最大误差 %2 mm").arg(count).arg(error,0,'g',9));
    auto line=[](V a,V b){return std::make_shared<FeatureGeometry>(std::vector<Triangle>{{a,b,b}});};
    const auto normal=line({0.,0.,-2.},{0.,0.,2.});
    const auto edge=line({1.,-4.,0.},{1.,4.,0.});
    const motion::Quaternion identity(1.,0.,0.,0.);
    test("A07 线段贯穿、错开与平行面", normal->nearest(*d.geometryB_mm,V(0,0,0),identity).distance_mm()<1.e-10 &&
         std::abs(normal->nearest(*edge,V(4,0,0),identity).distance_mm()-3.)<1.e-10 &&
         std::abs(d.geometryB_mm->nearest(*d.geometryB_mm,V(0,0,4),identity).distance_mm()-4.)<1.e-10);
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc != 3)
        return 2;
    library = QDir(app.arguments().at(1));
    try {
        MxLoadRegression::check(QDir::current(),test);
        QString ticks;
        const bool ticksOk=MxCurveRegression::run(&ticks);
        test("大偏置力轴与毫秒时间标尺",ticksOk,ticks);
        runAeroEvaluationChecks([](const Doc& d,R& result){
            auto in=prepare(d);
            return solveNativeMotion(in,result,err,{})==SolveStatus::Completed;
        },test);
        checkSequenceRegression();
        checkSequenceEdges();
        checkActuatorRegression();
        checkRuler();
        checkFriction();
        checkJointReversal();
        checkFreeJointDecay();
        run();
        runFlex();
        checkLegacyLoad(QDir(app.arguments().at(2)));
    } catch (const std::exception &e) {
        std::cout << "ERROR " << e.what() << " " << err.toStdString() << std::endl;
        return 2;
    }
    return failures ? 1 : 0;
}