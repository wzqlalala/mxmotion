#include "Physics/TireDynamics.h"

#include "../../tests/TireDirectionChecks.h"
#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QTextStream>
#include <cmath>

using namespace MxVehiclePlugin;
int main(int argc,char** argv) {
    QCoreApplication application(argc,argv);
    QDir out(application.arguments().value(1));out.mkpath(".");
    QFile report(out.filePath("wheel.txt"));
    if (!report.open(QIODevice::WriteOnly|QIODevice::Truncate)) return 2;
    QString error;
    int failures=0;
    auto test=[&](const QString& title,bool pass,const QString& detail=QString()) {
        const auto line=QString("%1 %2  %3\n").arg(pass?"PASS":"FAIL",title,pass?detail:error+" "+detail).toUtf8();
        if (!pass) ++failures;
        report.write(line);report.flush();fwrite(line.constData(),1,line.size(),stdout);
        error.clear();
    };
    auto near=[](double value,double expected,double tol=1.e-6){return std::abs(value-expected)<=tol;};
    auto put=[&](const QString& name,const QByteArray& content){
        QFile f(out.filePath(name));return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(content)==content.size();};
    MxVehiclePlugin::runTireDirectionChecks(test);
    VehicleModelStore store;
    auto a=store.buildDefaultEntity(1,VehicleEntityKind::TireModel,"Linear",{});
    a.id=1;a.primaryBodyId=1;
    {
        TireFootprint state;
        auto tire=a;
        test("图示 默认压缩、接地点和静载",tireFootprint(tire,{},state,error) &&
             near(state.clearanceMm,-10) && near(state.normalN,2350) && near(state.contact[2],0)
             && near(state.forward[0],1) && near(state.normal[2],1));
        tire.axisDir={0,-1,0};tire.params["unloadedRadiusMm"]=300.;
        test("图示 轴反向与离地",tireFootprint(tire,{},state,error) &&
             near(state.forwardCosine,-1) && near(state.clearanceMm,15) && near(state.normalN,0));
        auto road=store.buildDefaultEntity(1,VehicleEntityKind::RoadProfile,{},{});road.subType="Incline";
        road.id=20;road.axisDir={-.6f,0,.8f};tire.params["roadId"]=road.id;
        test("图示 斜面法向的投影",tireFootprint(tire,{road},state,error) &&
             near(state.normal[0],-.6) && near(state.clearanceMm,-48,1e-4));
        tire.params["roadId"]=0;tire.params["unloadedRadiusMm"]=325.;
        tire.params["verticalCurve"]=QJsonArray{QJsonArray{0.,0.},QJsonArray{20.,6000.}};
        test("图示 导入力值曲线",tireFootprint(tire,{},state,error) && near(state.normalN,3000));
        tire.axisDir={0,0,1};
        test("图示 拒绝无效轴向且清空旧值",!tireFootprint(tire,{},state,error) && !error.isEmpty() && !state.radiusMm);
    }
    TireTest input;
    input.from=0;input.to=20;input.samples=21;
    TireTestResult result;
    for (int rate:{100,200}) {
        a.params["verticalStiffnessNmm"]=rate;
        auto path=out.filePath(QString("tire-%1.json").arg(rate));
        VehicleEntity mapped=a;
        mapped.params["verticalStiffnessNmm"]=1;
        test(QString("T01 文件重读刚度 %1").arg(rate),writeTireFile(path,a,error) && readTireFile(path,mapped,error) &&
            runTireTest(mapped,{},input,result,error) && near(result.samples[10][2],rate*10.) && near(result.slope,rate));
    }
    auto unknown=QJsonDocument(QJsonObject{{"format","MxTire/1"},{"model","Linear"},{"parameters",QJsonObject{{"unsupported",2}}}}).toJson();
    put("unsupported.json",unknown);
    test("T01 参数未映射拒绝",!readTireFile(out.filePath("unsupported.json"),a,error) && error.contains("unsupported") &&
         a.params["verticalStiffnessNmm"].toInt()==200);
    input.output="Fy";test("T01 简化模型侧向限制",!runTireTest(a,{},input,result,error) && error.contains("简化"));
    input.output="Fz";
    a.params["verticalCurve"]=QJsonArray{QJsonArray{0.,0.},QJsonArray{10.,1500.},QJsonArray{20.,3600.}};
    test("T01 垂向曲线插值",runTireTest(a,{},input,result,error) && near(result.samples[15][2],2550.));
    input.to=21.;
    test("T01 试验区间越界",!runTireTest(a,{},input,result,error) && error.contains("超出"));
    input.to=20.;
    auto tire=store.buildDefaultEntity(1,VehicleEntityKind::TireModel,"Combined",{});
    tire.primaryBodyId=1;tire.id=3;tire.params["roadId"]=2;
    auto road=store.buildDefaultEntity(1,VehicleEntityKind::RoadProfile,"Incline",{});
    road.id=2;road.axisDir={0,.6f,.8f};
    test("T02 斜面方向与全局载荷",runTireTest(tire,{road},input,result,error) && near(result.samples[10][2],2350) &&
         near(result.samples[10][17],1410,1.e-3) && near(result.samples[10][18],1880,1.e-3) &&
         near(result.samples[10][26],.6) && near(result.samples[10][27],.8) && result.samples[0][8]==0);
    road.axisDir={0,0,1};road.subType="Sine";
    test("T02 正弦道面坡度",runTireTest(tire,{road},input,result,error) &&
         near(result.samples[10][25]/result.samples[10][27],-2*3.141592653589793*.01));
    road.subType="Grid";
    put("grid.csv","x_mm,y_mm,z_mm\n-10,-10,-3\n10,-10,-1\n-10,10,1\n10,10,3\n");
    test("T02 高程网格与坡度",readRoadFile(out.filePath("grid.csv"),road,error) && runTireTest(tire,{road},input,result,error) &&
         near(result.samples[10][25]/result.samples[10][27],-.1) && near(result.samples[10][26]/result.samples[10][27],-.2));
    input.stationMm=11;
    test("T02 网格外不回退",!runTireTest(tire,{road},input,result,error) && error.contains("超出"));
    put("grid-missing.csv","x_mm,y_mm,z_mm\n-10,-10,-3\n10,-10,-1\n-10,10,1\n");
    test("T02 缺少网格交点",!readRoadFile(out.filePath("grid-missing.csv"),road,error) && error.contains("交点"));
    input.stationMm=0;road.subType="Profile";
    put("profile.csv","station_mm,height_mm\n-10,-3\n0,0\n10,3\n");
    test("T02 纵向不平度",readRoadFile(out.filePath("profile.csv"),road,error) &&
         runTireTest(tire,{road},input,result,error) && near(result.samples[10][25]/result.samples[10][27],-.3));
    road.subType="Plane";
    input.sweep="SlipAngle";input.from=-.5;input.to=.5;input.output="Fy";input.fitFrom=-.5;input.fitTo=.5;
    input.normalLoadN=2350;
    const double rad=std::acos(-1.)/180.;
    test("T03 侧偏刚度",runTireTest(tire,{road},input,result,error) && near(result.slope,-62000.*rad) &&
         near(result.samples[10][2],2350) && near(result.samples[20][10],.5));
    input.speedKmh=-30.;
    test("T03 倒车侧向符号",runTireTest(tire,{road},input,result,error) && near(result.slope,-62000.*rad) &&
        result.samples[0][13]<0 && result.samples[0][15]<0);
    input.speedKmh=0.;
    test("T03 零速侧偏提示",!runTireTest(tire,{road},input,result,error) && error.contains("静止"));
    input.sweep="Twist";input.output="Mz";
    test("T03 静态扭转",runTireTest(tire,{road},input,result,error) && near(result.slope,-120000.*rad) && near(result.samples[0][13],0));
    input.sweep="Steering";input.output="Fy";input.speedKmh=30;
    test("T03 转向与滚动侧偏区分",runTireTest(tire,{road},input,result,error) && near(result.slope,62000.*rad));
    input.sweep="SlipRatio";input.output="Fx";input.from=-.01;input.to=.01;
    test("T03 纵向滑移",runTireTest(tire,{road},input,result,error) && near(result.slope,80000.) &&
         near(result.samples[0][0],-800.) && near(result.samples[20][0],800.));
    input.from=-.75;input.to=.75;input.camberDeg=4.;
    bool valid=runTireTest(tire,{road},input,result,error);
    for (const auto& row:result.samples)
        valid=valid && row[37]<=row[38]*row[2]+1.e-7 && row[39]<=1.+1.e-9 && row.size()==tireFields().size();
    test("T03 组合滑移摩擦上限",valid && result.samples.size()==21);
    input=TireTest{};input.samples=51;
    put("compression.csv","compression_mm,Fz_N\n0,0\n5,550\n10,1100\n20,2200\n");
    auto copy=tire;
    const bool loaded=readTireCurve(out.filePath("compression.csv"),input.sweep,input.output,input.reference,error);
    const bool before=loaded && runTireTest(tire,{road},input,result,error) && result.comparisonCount==41 && result.rmse>100.;
    const bool after=before && fitTireParameter(input,result,copy,error) && runTireTest(copy,{road},input,result,error) &&
        result.rmse<1.e-8 && near(copy.params["verticalStiffnessNmm"].toDouble(),110.);
    test("T04 参考曲线和线性标定",after && result.exportCsv(out.filePath("test.csv"),input,error));
    copy.params["attachToBody"]=true;
    store.upsertEntity(1,road);store.upsertEntity(1,copy);
    TireLoadProvider provider;
    QVector<MxPluginSdk::BodyLoadDefinition> loads;
    MxPluginSdk::BodyLoadFrame frame;
    frame.initialCenterMm=frame.centerMm={0,0,315};
    MxPluginSdk::BodyLoadResult value;
    bool shared=provider.prepare(store.exportModelJson(1),true,loads,error) && loads.size()==1 && loads[0].law &&
        loads[0].law->evaluate(frame,value,error) && near(value.forceN[2],1100) && near(value.outputs[2],result.samples[20][2]);
    test("T04 台架与整机同源",shared);
    frame.centerMm[2]=350;
    test("T02 离地后清零",shared && loads[0].law->evaluate(frame,value,error) &&
        value.pointMm==MxPluginSdk::Vec3{} && value.forceN==MxPluginSdk::Vec3{} && value.momentNmm==MxPluginSdk::Vec3{} &&
        value.outputs[8]==0 && value.outputs[36]==0);
    return failures?1:0;
}
