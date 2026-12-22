#include "check_models.h"
#include "NativeKinematicStudy.h"
#include "NativeFlexInterfaces.h"

// 关注一项以上的运动学量时，单独保存测试快照并用结果归档逐帧核对。
// 主动构造与其他类型相同的整数编号，防止耦合副和独立驱动被错误映射。
R compareWatch(Doc d,const QString& kind,int id) {
    QStringList fields{"Position","Displacement","Velocity","Acceleration","Rotation","AngularVelocity","AngularAcceleration"};
    if(kind=="couplings"){
        const auto first=fields;
        for(const auto& s:first)fields.append(s+"J");
    }
    QJsonArray watched;
    for(const auto& s:fields)watched.append(kind+"/"+QString::number(id)+"/"+s+"/0");
    d.root["measurementView"]=QJsonObject{{"watched",watched},{"viewportLabels",true}};
    QMap<QString,std::vector<double>> captured;
    size_t count=0;
    SolverCallbacks callbacks;
    callbacks.measurementFrame=[&](MeasurementFrame&& frame) {
        ++count;
        for(auto& c:frame.readings)if(c.sourceType==kind && c.sourceId==id && fields.contains(c.variable)) {
            auto& series=captured[c.variable];
            series.insert(series.end(),c.values.begin(),c.values.end());
        }
    };
    auto r=solve(d,callbacks);
    require(count==r.frames.size() && captured.size()==fields.size(),"关注项或帧数不完整");
    for(const auto& field:fields)
        require(captured[field]==channel(r,kind,id,field),"求解进度与回放不一致 "+kind+" "+field);
    return r;
}

// 不建传感器，直接关注运动副。验证界面隔半秒刷新时仍能跨越整圈，且不同对象的同名通道不串值。
void continuousJointReadout() {
    auto d=read("sequence");
    auto data=d.root["motionData"].toObject();
    data["sensors"]=QJsonArray{};
    d.root["motionData"]=data;
    auto sc=d.entity("scenarios",0);
    sc["sequenceEnabled"]=false;
    sc.remove("actionSequence");
    sc["endTime"]=1.;
    sc["stepSize"]=.001;
    put(d,"scenarios",sc);
    auto slider=d.entity("drives",0);
    slider["expression"]="-10[mm/s]*t";
    put(d,"drives",slider);
    QJsonArray watched;
    for(const auto id:{0,1})for(const auto* variable:{"Coordinate","Rate"})
        watched.append(QString("joints/%1/%2/0").arg(id).arg(variable));
    watched.append("joints/1/Coordinate/0");
    watched.append("joints/99/Coordinate/0");
    watched.append("drives/1/ImposedValue/0");
    for(const int target:{960,-960})for(const int stride:{1,500}) {
        auto rotary=d.entity("drives",1);
        rotary["expression"]=QString("step(t,0[s],0[deg],1[s],%1[deg])").arg(target);
        put(d,"drives",rotary);
        d.root["measurementView"]=QJsonObject{{"watched",watched},{"viewportLabels",stride>1}};
        SolverCallbacks callbacks;
        int requests=0;
        std::vector<MeasurementFrame> samples;
        callbacks.requestMeasurementFrame=[&]{return requests++ % stride==0;};
        callbacks.measurementFrame=[&](MeasurementFrame&& frame){samples.emplace_back(std::move(frame));};
        const auto r=solve(d,callbacks);
        const auto count=1+1000/stride;
        require(requests==1001 && r.frames.size()==1001 && samples.size()==size_t(count),"监测帧数错误");
        double worst=0.;
        QFile output(QString("joint-%1-stride-%2.csv").arg(target).arg(stride));
        require(output.open(QIODevice::WriteOnly|QIODevice::Truncate),"转角表写出失败");
        QTextStream file(&output);
        file.setRealNumberPrecision(16);
        file<<"frame,time_s,angle_deg,archived_deg,rate_deg_s,travel_mm,velocity_mm_s\n";
        for(size_t j=0;j<samples.size();++j) {
            const auto& frame=samples[j];
            const auto i=j*stride;
            require(i+1==frame.count && std::abs(frame.time-r.frames[i].seconds)<1.e-10,"当前帧时刻无效");
            QMap<QString,double> values;
            for(const auto& c:frame.readings) {
                if(c.sourceType=="joints" && c.sourceId==99)require(false,"缺失副不得补零");
                if(c.sourceType!="joints" || (c.variable!="Coordinate" && c.variable!="Rate"))continue;
                const bool rate=c.variable=="Rate";
                const QString unit=c.sourceId==1?(rate?"°/s":"°"):(rate?"mm/s":"mm");
                auto key=QString::number(c.sourceId)+c.variable;
                require(!values.contains(key) && c.components==1 && c.values.size()==1 && c.unit==unit,
                        "重复通道或单位错误 "+key);
                const auto diff=std::abs(c.values[0]-channel(r,"joints",c.sourceId,c.variable).at(i));
                require(std::isfinite(diff),"非有限广义坐标或速度");
                worst=std::max(worst,diff);
                values.insert(key,c.values[0]);
            }
            require(values.size()==4,"直接关注的运动副坐标或速度缺失");
            file<<int(i+1)<<","<<frame.time<<","<<values["1Coordinate"]<<","
                <<channel(r,"joints",1,"Coordinate")[i]<<","<<values["1Rate"]<<","
                <<values["0Coordinate"]<<","<<values["0Rate"]<<"\n";
        }
        const auto angle=last(r,"joints",1,"Coordinate");
        const auto travel=last(r,"joints",0,"Coordinate");
        test("A14",std::abs(angle-target)<1.e-4 && std::abs(travel+10)<1.e-5 && worst<1.e-7,
             QString("运动副直接监测 %1/1001 帧，转角 %2°，移动 %3 mm，坐标与速度最大差 %4")
                 .arg(count).arg(angle,0,'g',12).arg(travel,0,'g',10).arg(worst,0,'g',8));
    }
}

void bodyMotions() {
    auto base=read("beam-0");
    auto data=base.root["motionData"].toObject();
    for(const QString key:{"drives","joints","autoFlexBodies","sensors"})data[key]=QJsonArray{};
    base.root["motionData"]=data;
    auto xyz=[](double x=0.,double y=0.,double z=0.){return QJsonObject{{"x",x},{"y",y},{"z",z}};};
    auto body=base.entity("bodies",1);
    body["centerOfMass"]=xyz();
    body["inertia"]=QJsonArray{30.,40.,50.,0.,0.,0.};
    put(base,"bodies",body);
    auto sc=base.entity("scenarios",0);
    sc["endTime"]=.02;
    sc["stepSize"]=.001;
    sc["integratorType"]="HHT";
    sc["gravity"]=xyz();
    put(base,"scenarios",sc);
    for(const QString mode:{"LinearPosition","LinearSpeed","RotationAngle","RotationSpeed","Pose"}) {
        auto d=base;
        const bool pose=mode=="Pose",angle=mode.startsWith("Rotation"),rate=mode.endsWith("Speed");
        const auto field=[](const QString& e){return QJsonObject{{"expression",e}};};
        const auto expression=angle?(rate?"12[rpm]":"500[deg/s^2]*t*t"):(rate?"0.003[m/s]":"P_a*t*t");
        QJsonObject inputs{{"X",field(expression)}};
        if(pose) {
            inputs["Y"]=field("7*t*t");inputs["Z"]=field("0mm");
            inputs["A"]=field("0");inputs["B"]=field("0");inputs["C"]=field("500[deg/s^2]*t*t");
        }
        int bad=-1;
        QJsonObject parameter{{"name","a"},{"unit","mm/s^2"},{"formula","15"}};
        require(applyGlobalParameters(d,QJsonArray{parameter},err,bad),err);
        put(d,"bodyDrives",{{"id",4},{"name","运动体驱动"},{"enabled",true},{"bodyDriveMode",mode},
              {"targetBodyId",1},{"referenceBodyId",0},{"frameAngles",xyz()},{"origin",xyz()},
              {"axis",angle?xyz(0,0,1):xyz(1)},{"guide",true},{"channels",inputs}});
        put(d,"sensors",{{"id",121},{"name","驱动力"},{"sensorType","Output"},{"enabled",true},{"sourceType","bodyDrives"},
             {"sourceId",4},{"variable","ActuationForce"},{"componentMode","All"}});
        put(d,"sensors",{{"id",122},{"name","驱动力矩"},{"sensorType","Expression"},{"enabled",true},
             {"variable","Expression"},{"expression","BD4_ActuationTorque_Z"},{"outputUnit","N·mm"}});
        if(!pose)put(d,"sensors",{{"id",123},{"name","驱动速度"},{"sensorType","Expression"},{"enabled",true},
             {"variable","Expression"},{"expression","BD4_ImposedSpeed"},{"outputUnit",angle?"°/s":"mm/s"}});
        parameter["name"]="acc";parameter["originalName"]="a";
        require(applyGlobalParameters(d,QJsonArray{parameter},err,bad),err);
        const auto r=compareWatch(d,"bodyDrives",4);
        const auto& pos=channel(r,"bodies",1,"Position");
        const double x=pos.at(pos.size()-3),y=pos.at(pos.size()-2),turn=last(r,"bodies",1,"Rotation");
        const double speed=pose?0.:last(r,"bodyDrives",4,"ImposedSpeed");
        ResultChannel replay;
        const auto& force=channel(r,"bodyDrives",4,"ActuationForce");
        const auto& m=channel(r,"bodyDrives",4,"ActuationTorque");
        const auto& z=channel(r,"sensors",122,"SensorValue");
        bool same=force==channel(r,"sensors",121,"SensorValue") && replayMeasurement(d,d.entity("sensors",121),r,replay,err)
             && force==replay.values && z.size()==r.frames.size() && m.size()==3*z.size();
        for(size_t i=0;same && i<z.size();++i)same=std::abs(m[3*i+2]-z[i])<1.e-8;
        test("A09 独立驱动测量、运动学快照和回放 "+mode,same && (pose || std::abs(speed-last(r,"sensors",123,"SensorValue"))<1.e-7),err);
        bool ok=r.complete() && r.frames.size()==21;
        if(pose)ok=ok && std::abs(y-.0028)<1.e-7;
        if(pose || !angle)ok=ok && std::abs(x-(rate?.06:.006))<1.e-6;
        if(pose || angle)ok=ok && std::abs(turn-(rate?1.44:.2))<1.e-6;
        if(rate)ok=ok && std::abs(speed-(angle?72.:3.))<1.e-7;
        test("A05 规定运动与单位 "+mode,ok,QString("X %1 mm Y %2 mm 角度 %3°").arg(x).arg(y).arg(turn));
    }
}

void mechanisms(const QDir& transmission) {
    try {
        auto d=read("beam-0");
        auto data=d.root["motionData"].toObject();data["drives"]=QJsonArray{};d.root["motionData"]=data;
        auto j=d.entity("joints",0);
        j["name"]="上铰"; j["jointType"]="Revolute";put(d,"joints",j);
        j["id"]=1;j["name"]="侧铰";j["axis"]=QJsonObject{{"x",1},{"y",0},{"z",0}};
        auto b=d.entity("bodies",0);b["id"]=2;b["name"]="另一铰座";put(d,"bodies",b);
        j["baseBodyId"]=2;put(d,"joints",j);
        auto f=d.entity("autoFlexBodies",1);f["interfaceMode"]="Independent";f.remove("attachGroups");
        auto plan=planFlexInterfaces(d,f);
        test("F01 同点异轴异构件须确认",plan.needsReview && plan.attachments.size()==2,plan.diagnostics.join(" "));
        f["interfaceJointGroups"]=QJsonArray{QJsonArray{0},QJsonArray{1}};
        plan=planFlexInterfaces(d,f);
        test("F01 同点分离须指定节点",plan.error.contains("重合"),plan.error);
        std::vector<double> nodes;
        for(auto v:f["mesh"].toObject()["nodes"].toArray()){auto p=pt(v);nodes.insert(nodes.end(),p.begin(),p.end());}
        auto patches=QJsonArray{QJsonArray{0,1,2,3},QJsonArray{3,4,5}};
        QString reason=validateInterfaceNodes(patches,nodes);
        test("F01 重复节点拒绝",reason.contains("重复"),reason);
        patches=QJsonArray{QJsonArray{0,1,2,3},QJsonArray{4,5,6,7}};
        f["attachGroups"]=patches;
        plan=planFlexInterfaces(d,f);reason=validateInterfaceNodes(patches,nodes);
        test("F01 不重叠双端口",plan.error.isEmpty() && reason.isEmpty() && plan.ports.size()==2,reason+plan.error);
    }catch(std::exception& e){test("F01",false,QString::fromUtf8(e.what())+err);}
    try {
        auto d=read("measurement-load");
        for(int i=0;i<2;++i){
            auto s=d.entity("sensors",12);s["id"]=20+i;s["name"]=i?"点到有限面":"点到有限边";
            s["variable"]=i?"SurfaceDistance":"PointEdgeDistance";
            auto z=QJsonObject{{"x",0},{"y",0},{"z",0}};
            s["pointA"]=QJsonObject{{"bodyId",1},{"localPos",z}};
            s["pointB"]=QJsonObject{{"bodyId",0},{"localPos",z}};
            QJsonArray p{-1.,-4.,0.},q{-1.,4.,0.};
            QJsonArray m;
            if(!i)m.append(QJsonArray{p,q,q});
            else m.append(QJsonArray{QJsonArray{-1.,3.,-1.},QJsonArray{-1.,3.,1.},QJsonArray{-1.,7.,0.}});
            s["surfaceTriangles"]=m;s["surfaceDeflectionMm"]=.02;put(d,"sensors",s);
        }
        auto r=solve(d);
        for(int i=0;i<2;++i){
            auto& v=channel(r,"sensors",20+i,"SensorValue");
            ResultChannel replay;
            bool ok=replayMeasurement(d,d.entity("sensors",20+i),r,replay,err) && replay.values==v;
            double worst=0;
            for(size_t k=0;k<v.size();k++)worst=std::max(worst,std::abs(v[k]-std::hypot(101.-100.*r.frames[k].seconds,i?3.:0.)));
            test(i?"A07 有限面投影在三角形之外":"A07 有限边",ok && worst<1.e-6 && v.size()==51,
                 QString("帧数 %1 起点 %2 mm 终点 %3 mm 独立几何最大差 %4 mm 回放一致 %5").arg(v.size()).arg(v.front(),0,'g',12).arg(v.back(),0,'g',12).arg(worst).arg(ok)+err);
        }
    }catch(std::exception& e){test("A07",false,QString::fromUtf8(e.what())+err);}
    try {
        auto d=read("support-moment");
        auto r=solve(d);
        ResultChannel replay;
        auto& a=channel(r,"sensors",2,"SensorValue");
        auto& b=channel(r,"sensors",3,"SensorValue");
        bool ok=replayMeasurement(d,d.entity("sensors",2),r,replay,err) && replay.values==a;
        test("支座固定副反力矩",ok && std::abs(a.back())>0 && std::abs(b.back())<1.e-7,
             QString("末帧支座 %1 加载点 %2 N·mm 回放一致 %3").arg(a.back()).arg(b.back()).arg(ok)+err);
    }catch(std::exception& e){test("支座固定副",false,QString::fromUtf8(e.what())+err);}
    try {
        library=transmission;
        auto d=read("gear-rack-hydraulic-motor");
        for(int id:{1,2,3}) {
            put(d,"sensors",{{"id",100+id},{"name",QString("传动副%1约束力").arg(id)},{"sensorType","Output"},
                {"enabled",true},{"sourceType","couplings"},{"sourceId",id},{"variable","ReactionForce"},{"componentMode","All"}});
            put(d,"sensors",{{"id",110+id},{"name",QString("传动副%1力矩").arg(id)},{"sensorType","Expression"},
                {"expression",QString("CP%1_ReactionTorque_Z").arg(id)},{"outputUnit","N·mm"},{"enabled",true},{"variable","Expression"}});
        }
        auto r=compareWatch(d,"couplings",1);
        bool ok=r.complete();double peak=0.,diff=0.;
        for(int id:{1,2,3}) {
            const auto& force=channel(r,"couplings",id,"ReactionForce");
            const auto& torque=channel(r,"couplings",id,"ReactionTorque");
            const auto& sense=channel(r,"sensors",100+id,"SensorValue");
            const auto& algebra=channel(r,"sensors",110+id,"SensorValue");
            ResultChannel replay;
            if(force!=sense || !replayMeasurement(d,d.entity("sensors",100+id),r,replay,err) || replay.values!=sense ||
               torque.size()!=r.frames.size()*3 || algebra.size()!=r.frames.size()) {ok=false;break;}
            for(size_t i=0;i<r.frames.size();++i){
                diff=std::max(diff,std::abs(torque[3*i+2]-algebra[i]));
                for(size_t k=0;k<3;++k)peak=std::max(peak,std::abs(force[3*i+k]));
            }
        }
        test("A09 两级齿轮齿条反力、力矩、表达式与回放",ok && peak>0. && diff<1.e-8,
             QString("帧数 %1 最大反力分量 %2 N 最大力矩差 %3 N·mm").arg(r.frames.size()).arg(peak).arg(diff)+err);
    }catch(std::exception& e){test("A09",false,QString::fromUtf8(e.what())+err);}

}

void fourbar(){
    try {
        auto d = read("backhoe-bucket-4bar-opt");
        put(d, "sensors", {{"id", 31}, {"name", "测点 X"}, {"sensorType", "Expression"}, {"enabled", true},
                           {"expression", "M1_P_X"}, {"variable", "Expression"}, {"outputUnit", "mm"}});
        auto r = solve(d);
        require(r.complete() && r.frames.size() == 221, "应求解 221 帧");
        StudyRequest req;
        req.transmission = true;
        req.jointA = 2;
        req.jointB = 4;
        req.jointO4 = 3;
        req.minAngleDeg = 55.;
        req.track = true;
        req.tracked.marker = 1;
        req.actuators.push_back({"drives", 1});
        StudyMetrics m;
        require(analyzeKinematicStudy(d, r, req, m, err), err);
        require(m.path.size() == 221 && m.transmissionDeg.size() == 221 && m.actuators.size() == 1,
                "传动角或轨迹数量不一致");
        const auto &mx = channel(r, "sensors", 31, "SensorValue");
        ResultChannel replay;
        require(replayMeasurement(d, d.entity("sensors", 31), r, replay, err), err);
        require(replay.values.size() == 221 && mx.size() == 221, "回放采样数量不一致");
        const double pi = std::acos(-1.);
        const auto p = [&](int j) { return pt(d.entity("joints", j).value("origin")); };
        const auto o2 = p(1), a0 = p(2), b0 = p(4), o4 = p(3);
        const double l3 = std::hypot(b0[0]-a0[0], b0[1]-a0[1]);
        const double l4 = std::hypot(b0[0]-o4[0], b0[1]-o4[1]);
        const double dx = a0[0]-o2[0], dy = a0[1]-o2[1];
        const auto ramp = [&](double f) { return .5*(1.-std::cos(pi*std::clamp(f,0.,1.))); };
        double maxError = 0., replayError = 0., referenceMin = 90., timeMin = 0.;
        int below = 0, mismatch = 0;
        QFile f("C02.csv");
        require(f.open(QIODevice::WriteOnly | QIODevice::Truncate), "CSV 写入失败");
        QTextStream csv(&f);
        csv.setCodec("UTF-8");
        csv.setGenerateByteOrderMark(true);
        csv.setRealNumberPrecision(16);
        csv << "帧索引,时间_s,主动摇臂解析转角_deg,传动角_求解_deg,传动角_几何独立解_deg,绝对误差_deg,低于55度,标记点X_mm,传感器X_mm,回放X_mm\n";
        for(size_t i=0;i<r.frames.size();++i) {
            const double t = r.frames[i].seconds;
            const double alpha = -32.*pi/180.*(ramp(t/3.)-ramp((t-3.2)/2.3));
            const double ax = o2[0]+dx*std::cos(alpha)-dy*std::sin(alpha);
            const double ay = o2[1]+dy*std::cos(alpha)+dx*std::sin(alpha);
            const double distance = std::hypot(ax-o4[0], ay-o4[1]);
            const double gamma = std::acos(std::abs((l3*l3+l4*l4-distance*distance)/(2.*l3*l4)))*180./pi;
            const double measured = m.transmissionDeg[i];
            require(std::isfinite(gamma) && std::isfinite(measured), "传动角非有限数");
            if (gamma < referenceMin) {referenceMin=gamma;timeMin=t;}
            below += measured<55.;
            mismatch += (measured<55.)!=(gamma<55.);
            const auto e = std::abs(gamma-measured);
            maxError=std::max(maxError,e);
            const auto x=m.path[i].positionMm[0];
            replayError=std::max({replayError,std::abs(x-mx[i]),std::abs(x-replay.values[i])});
            csv << int(i) << "," << t << "," << alpha*180./pi << "," << measured << "," << gamma << "," << e
                << "," << int(measured<55.) << "," << x << "," << mx[i] << "," << replay.values[i] << "\n";
        }
        csv.flush(); f.close();
        test("C02", maxError<.001 && !m.feasible() && std::abs(m.minTransmissionDeg-48.30557)<.001 &&
              std::abs(m.actuators[0].range-32)<.001 && mismatch==0,
              QString("帧数=221 初值=%1° 最小=%2° 时刻=%3 s 独立解=%4° 独立解首次最小时刻=%5 s 最大误差=%6° 行程=%7° 低于55°=%8帧 分类差异=%9帧")
              .arg(m.transmissionDeg.front(),0,'g',14).arg(m.minTransmissionDeg,0,'g',14).arg(m.minTime,0,'g',14)
              .arg(referenceMin,0,'g',14).arg(timeMin,0,'g',14).arg(maxError,0,'g',14).arg(m.actuators[0].range,0,'g',14)
              .arg(below).arg(mismatch));
        test("C01",replayError<1.e-6 && std::abs(m.path.front().positionMm[0]-3862.6)<.001,
            QString("首帧X=%1 mm 最大差=%2 mm").arg(m.path.front().positionMm[0],0,'g',12).arg(replayError,0,'g',12));
        for (double angle : {.01, 0.}) {
            auto edge=r;
            for(auto& c:edge.channels) {
                if(c.sourceType!="joints" || c.variable!="Position") continue;
                if(c.sourceId!=2 && c.sourceId!=3 && c.sourceId!=4)continue;
                size_t idx=3*101;
                const double a=angle*pi/180.;
                c.values[idx]=c.sourceId==2?10.:c.sourceId==3?-10.*std::cos(a):0.;
                c.values[idx+1]=c.sourceId==3?10.*std::sin(a):0.;
                c.values[idx+2]=0.;
            }
            auto check=req; check.minAngleDeg=angle>0.?.02:0.;check.minSigma=0.;
            StudyMetrics limit;
            const bool valid=analyzeKinematicStudy(d,edge,check,limit,err);
            test("C02 评价器边界",valid && !limit.feasible() && std::abs(limit.minTransmissionDeg-angle)<1.e-10 &&
                 std::abs(limit.minTime-r.frames[101].seconds)<1.e-10,
                 QString("注入角度 %1° 最小奇异值 %2").arg(angle).arg(limit.minSigma));
        }
    } catch (const std::exception& e) {
        test("C02",false,QString::fromUtf8(e.what())+err);
    }
}

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    if(argc!=4)return 2;
    library=QDir(app.arguments().at(1));
    try {continuousJointReadout();} catch(const std::exception& e){test("A14",false,QString::fromUtf8(e.what())+err);}
    try {bodyMotions();} catch(const std::exception& e){test("A05",false,QString::fromUtf8(e.what())+err);}
    mechanisms(QDir(app.arguments().at(3)));
    library=QDir(app.arguments().at(2));
    fourbar();
    return failures ? 1 : 0;
}
