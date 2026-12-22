#include "MotionWorkbench/MxParameterDeck.h"
#include "MotionCore/MxNativeParameterBinding.h"
#include "MotionCore/Engine/MxParameterMatch.h"
#include "TrialParameterChecks.h"
#include "TrialPressHistory.h"
#include "TrialDriveOutput.h"
#include "TrialCableDynamics.h"
#include "UiShell/MxCaseLibraryDialog.h"
#include <QTextEdit>
#include <QAction>
#include <QTextStream>
#include <QMenu>
#include "MeasurementSmokeRunner.h"
#include "InputUiChecks.h"
#include "AssemblyInteractionChecks.h"
#include "MateRecognitionChecks.h"
#include "AdvancedMateChecks.h"
#include "MeasurementFixtures.h"
#include "MotionCore/UI/MotionCurveTable.h"
#include "MotionWorkbench/MxMotionLiveReadout.h"
#include "MotionWorkbench/MxReadoutGeometry.h"
#include "PluginBridge/MxPluginHostImpl.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshEngine.h"
#include "UiShell/MxMainWindow.h"
#include "MotionCore/Engine/NativePhysicalInput.h"
#include "MotionCore/Engine/NativeMotionDiagnostics.h"
#include "MotionCore/Engine/NativeKinematicStudy.h"
#include "MotionCore/MxMotionGeometry.h"
#include "MotionCore/MxMotionPackage.h"
#include "MotionCore/MxMotionCadLinks.h"
#include "MotionCore/MxMateJointChecks.h"
#include "MotionCore/MxMateJointAdapter.h"
#include "GeometryWorkbench/MxComponentPlacement.h"
#include "MotionCore/MxMeasurementSurface.h"
#include "UiShell/MxFeatureModelingPanel.h"
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <QTemporaryDir>
#include "Foundation/MxUndoStack.h"
#include <BRepAdaptor_Curve.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Circ.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepGProp.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <GProp_GProps.hxx>
#include "MotionCore/Engine/NativeInitialPose.h"
#include "MotionCore/Engine/NativeFlexSettings.h"
#include "MotionCore/Engine/NativeFlexInterfaces.h"
#include "MotionCore/Engine/NativeFlexExchange.h"
#include "MotionCore/Engine/NativeMotionLoadExport.h"
#include "MotionWorkbench/MxMotionFlexInterfaceDialog.h"
#include "MotionCore/Engine/NativeMeasurementReplay.h"
#include "MotionCore/Engine/NativeMeasurementSignals.h"
#include "MotionCore/Engine/NativeActionSequence.h"
#include "MotionCore/Engine/NativeAerodynamics.h"
#include "MotionCore/Engine/NativeMotionSolver.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "MotionWorkbench/MxMotionOptimizationResult.h"
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QSaveFile>
#include <QTextBrowser>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QCryptographicHash>
#include <QJsonDocument>
#include "UiShell/MxParamWidgets.h"
#include "mCalcLineEdit.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QToolButton>
#include <QTabWidget>
#include <QLabel>
#include <QSpinBox>
#include <QSlider>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QTableWidget>
#include <QTableView>
#include <QCheckBox>
#include <QAbstractButton>
#include <QTimer>
#include <cmath>
#include <set>

#include "ScenarioIsolationChecks.h"
#include "LoadTransferChecks.h"
#include "CurveSamplerChecks.h"
#include "AeroEvaluationChecks.h"
#include "PlotImportChecks.h"
#include "ActionParityChecks.h"
#include "ActionCurveChecks.h"
#include "MotionCore/Engine/MotionPostSignalAnalyzer.h"

namespace MxTests {
namespace {
using namespace MotionOcc;
using Bridge=MxMotionCore::MxNextMotionBridge;
QJsonObject xyz(double x=0,double y=0,double z=0) { return {{"x",x},{"y",y},{"z",z}}; }
const QString abLaw=QStringLiteral("20[N/mm] * max(0mm, 100mm - S12)");
NativeMotionDocument slider(double ac=150.0) {
    NativeMotionDocument doc;
    Bridge::ensureInitializedDocument(doc);
    auto put=[&](QString kind,QJsonObject row){row["enabled"]=true;Bridge::upsertEntity(doc,kind,row);};
    auto body=[&](int id,QString name,QJsonObject p){
        put("bodies",{{"id",id},{"name",name},{"isFixed",id==0},{"isCustomMassProps",true},
            {"mass",id==2?1000.:2.},{"centerOfMass",p},{"inertiaConvention","tensor"},
            {"inertia",QJsonArray{12000.,12000.,12000.,0.,0.,0.}}});
    };
    body(0,"机架 A",xyz()); body(1,"测量端 B",xyz(100)); body(2,"受力端 C",xyz(0,ac));
    put("joints",{{"id",0},{"name","锁销导轨"},{"jointType","Translational"},{"actionBodyId",1},{"baseBodyId",0},
                   {"origin",xyz(100)},{"axis",xyz(1)}});
    put("drives",{{"id",0},{"name","锁销位移"},{"targetType","Joint"},{"targetJointId",0},
                   {"motionType","Translation"},{"controlMode","Position"},{"expression","-100[mm/s]*t"}});
    put("sensors",{{"id",12},{"name","AB 长度"},{"sensorType","Distance"},{"variable","Distance"},
                   {"pointA",QJsonObject{{"bodyId",0},{"localPos",xyz()}}},
                   {"pointB",QJsonObject{{"bodyId",1},{"localPos",xyz()}}}});
    put("scalarForces",{{"id",4},{"name","AC 载荷"},{"bodyIId",2},{"bodyJId",0},{"localI",xyz(0,ac)},
                        {"localJ",xyz()},{"directionMode",0},{"forceFunction",abLaw}});
    put("scenarios",{{"id",0},{"name","测量与载荷"},{"analysisType","Dynamic"},{"endTime",0.1},{"stepSize",0.002},
                     {"presetMode","AUTO"},{"usePreset",true},{"gravity",xyz()}});
    return doc;
}
// 可手算阻尼的均质悬臂。四点刚接根部，六段共形四面体，基座平滑位移结束后观察自由衰减。
NativeMotionDocument flexBeam() {
    NativeMotionDocument d;
    Bridge::ensureInitializedDocument(d);
    QJsonArray nodes,tets;
    for(int i=0;i<=6;++i) {
        for(int y : {-5,5}) for(int z : {-4,4}) nodes.append(xyz(15*i,y,z));
        if(i==6) continue;
        const int b=i*4;
        for(const auto& ids : {QJsonArray{0,4,6,7},QJsonArray{0,5,4,7},QJsonArray{0,6,2,7},
                               QJsonArray{0,2,3,7},QJsonArray{0,1,5,7},QJsonArray{0,3,1,7}}) {
            QJsonArray tet;
            for(const auto& n : ids) tet.append(b+n.toInt());
            tets.append(tet);
        }
    }
    auto add=[&](QString group,QJsonObject record){record["enabled"]=true;Bridge::upsertEntity(d,group,record);};
    add("bodies",{{"id",0},{"name","台架"},{"isFixed",true},{"mass",3.}});
    add("bodies",{{"id",1},{"name","试件"},{"isFixed",false},{"mass",.05652},{"centerOfMass",xyz(45)},
        {"inertia",QJsonArray{.77244,38.46,38.62,0.,0.,0.}},{"isCustomMassProps",true},{"inertiaConvention","tensor"}});
    add("joints",{{"id",0},{"name","根部滑座"},{"jointType","Translational"},{"actionBodyId",1},{"baseBodyId",0},
        {"origin",xyz()},{"axis",xyz(0,0,1)}});
    add("drives",{{"id",0},{"name","基座脉冲"},{"targetType","Joint"},{"targetJointId",0},{"motionType","Translation"},
        {"controlMode","Position"},{"expression","step(t,0[s],0[mm],0.008[s],0.1[mm])"}});
    add("autoFlexBodies",{{"id",1},{"name","悬臂试件"},{"targetBodyId",1},{"modeCount",4},{"dampingType",2},
        {"interfaceMode","SharedBody"},{"connectionRadius",0.},{"attachGroups",QJsonArray{QJsonValue(QJsonArray{0,1,2,3})}},
        {"material",QJsonObject{{"youngModulus",206.},{"poissonRatio",.3},{"density",7.85e-6}}},
        {"mesh",QJsonObject{{"nodes",nodes},{"tetrahedra",tets}}}});
    add("scenarios",{{"id",0},{"name","悬臂衰减"},{"analysisType","Dynamic"},{"endTime",.16},{"stepSize",.0001},
        {"gravity",xyz()},{"usePreset",false},{"solverType","SPARSE_QR"},{"integratorType","EULER_IMPLICIT_LINEARIZED"},
        {"integratorMaxIters",50},{"integratorTol",1.e-7}});
    return d;
}
QString trialData(QString path) {
    // 综合验收也核对文件菜单与练习说明。与菜单一起从隔离软件副本读取，
    // 保持启动器生成的目录别名一致，避免同一工程被识别为普通外部文件。
    const QDir bin(QCoreApplication::applicationDirPath());
    auto deployed=bin.absoluteFilePath("../"+path);
    return QFileInfo::exists(deployed)?deployed:bin.absoluteFilePath("../../"+path);
}
// 曲柄、空间双球副拉杆和直线滑块。杆的轴向自转保持自由，摆角必须与该自转无关。
NativeMotionDocument spatialTieRod() {
    NativeMotionDocument d;
    Bridge::ensureInitializedDocument(d);
    auto put=[&](QString kind,QJsonObject row){row["enabled"]=true;Bridge::upsertEntity(d,kind,row);};
    auto body=[&](int id,QString name,QJsonObject center){
        put("bodies",{{"id",id},{"name",name},{"isFixed",id==0},{"isCustomMassProps",true},
            {"mass",2.},{"centerOfMass",center},{"inertiaConvention","tensor"},
            {"inertia",QJsonArray{6000.,6000.,6000.,0.,0.,0.}}});
    };
    body(0,"机架",xyz());body(1,"曲柄",xyz(30));body(2,"拉杆",xyz(120,20,30));body(3,"滑块",xyz(180,40,60));
    const auto axis=xyz(120,40,60);
    auto joint=[&](int id,QString name,QString type,int i,int j,QJsonObject pos,QJsonObject dir) {
        put("joints",{{"id",id},{"name",name},{"jointType",type},{"actionBodyId",i},{"baseBodyId",j},
                      {"origin",pos},{"axis",dir}});
    };
    joint(0,"曲柄轴","Revolute",1,0,xyz(),xyz(0,0,1));
    joint(1,"球铰 A","Spherical",2,1,xyz(60),axis);
    joint(2,"球铰 B","Spherical",2,3,xyz(180,40,60),axis);
    joint(3,"导轨","Translational",3,0,xyz(180,40,60),xyz(1));
    put("drives",{{"id",0},{"name","曲柄转角"},{"targetType","Joint"},{"targetJointId",0},
                   {"motionType","Rotation"},{"controlMode","Position"},{"expression","step(t,0[s],0[deg],0.4[s],80[deg])"}});
    put("sensors",{{"id",1},{"name","滑块端摆角"},{"sensorType","JointReaction"},{"variable","SwingAngle"},{"targetJointId",2}});
    put("sensors",{{"id",2},{"name","两轴夹角"},{"sensorType","Angle"},{"variable","SwingAngle"},{"bodyAId",2},{"bodyBId",3},
                   {"axisDirection",axis},{"axisDirectionB",axis},{"axisBodyId",-1}});
    put("sensors",{{"id",3},{"name","三种测法偏差和"},{"sensorType","Expression"},{"variable","Expression"},
                   {"expression","abs(S1-S2)+abs(S2-J2_SwingAngle)"},{"outputUnit","deg"}});
    put("scenarios",{{"id",0},{"name","空间拉杆全行程"},{"analysisType","Dynamic"},{"endTime",.4},{"stepSize",.002},
        {"gravity",xyz()},{"usePreset",false},{"solverType","SPARSE_QR"},{"integratorType","EULER_IMPLICIT_PROJECTED"},
        {"integratorMaxIters",50},{"integratorTol",1.e-7}});
    auto data=d.root.value("motionData").toObject();
    data["designOptimization"]=QJsonObject{{"config",QJsonObject{{"scenarioId",0},{"objectiveIndex",6},
        {"enableTransmissionCheck",false},{"boundSensor",true},{"sensorId",1},{"sensorMin",0.},{"sensorMax",20.},
        {"algorithm","Coordinate"},{"maxIterations",12},{"enableTrajectoryFit",false},{"enableActuatorCapability",false}}},
        {"variables",QJsonArray{QJsonObject{{"id",1},{"name","曲柄端球铰 X"},{"enabled",true},{"collection","joints"},{"entityId",1},
            {"fieldPath","origin.x"},{"unit","mm"},{"initialValue",60.},{"lowerBound",42.},{"upperBound",65.}}}}};
    d.root["motionData"]=data;
    return d;
}
NativeMotionDocument wheelTestModel(double rate,bool fixedTravel) {
    auto d=flexBeam();
    Bridge::removeEntity(d,"autoFlexBodies",1);
    auto body=d.entity("bodies",1);
    body["name"]="轮毂";body["centerOfMass"]=xyz(0,0,315);body["mass"]=100.;
    body["inertia"]=QJsonArray{2.e6,4.e6,2.e6,0.,0.,0.};
    Bridge::upsertEntity(d,"bodies",body);
    auto joint=d.entity("joints",0);
    joint["name"]="垂向导轨";joint["origin"]=xyz(0,0,315);
    Bridge::upsertEntity(d,"joints",joint);
    auto scenario=d.entity("scenarios",0);
    scenario["name"]="轮胎压缩与离地";scenario["endTime"]=.025;scenario["stepSize"]=.0001;
    Bridge::upsertEntity(d,"scenarios",scenario);
    if (fixedTravel) {
        auto drive=d.entity("drives",0);drive["name"]="轮心上移";
        drive["expression"]="step(t,0[s],0[mm],0.02[s],12[mm])";
        Bridge::upsertEntity(d,"drives",drive);
    } else Bridge::removeEntity(d,"drives",0);
    const QJsonObject params{{"attachToBody",true},{"roadId",2},{"unloadedRadiusMm",325.},{"verticalStiffnessNmm",rate},
        {"verticalDampingNsmm",0.},{"frictionScale",1.},{"regularizationMmS",100.},{"steeringAxis",QJsonArray{0.,0.,1.}}};
    const QJsonObject tire{{"kind",1},{"id",1},{"subType","Linear"},{"name","试验胎"},{"enabled",true},
        {"primaryBodyId",1},{"axisDir",xyz(0,1)},{"hardpointOrigin",xyz(0,0,315)},{"params",params}};
    const QJsonObject road{{"kind",2},{"id",2},{"subType","Plane"},{"name","台架平面"},{"enabled",true},
        {"axisDir",xyz(0,0,1)},{"hardpointOrigin",xyz()},{"params",QJsonObject{{"frictionMu",.85}}}};
    d.root["pluginExtensions"]=QJsonObject{{"vehicle",QJsonObject{{"schemaVersion",2},{"requiresBodyLoads",true},
        {"nextId",3},{"entities",QJsonArray{tire,road}}}}};
    Bridge::upsertEntity(d,"sensors",{{"id",20},{"name","轮胎法向力"},{"enabled",true},{"sensorType","Output"},
        {"sourceType","tires"},{"sourceId",1},{"variable","Fz"}});
    Bridge::upsertEntity(d,"sensors",{{"id",21},{"name","合力"},{"enabled",true},{"sensorType","Expression"},
        {"variable","Expression"},{"expression","sqrt(TY1_Fx^2 + TY1_Fy^2 + TY1_Fz^2)"},{"outputUnit","N"}});
    return d;
}

NativeMotionDocument sequenced(double travel,double duration,double initial=15.,bool relative=true,double dt=.01) {
    auto doc=slider();
    Bridge::removeEntity(doc,"scalarForces",4);
    auto drive=doc.entity("drives",0);
    drive["expression"]="0";
    Bridge::upsertEntity(doc,"drives",drive);
    auto measure=doc.entity("sensors",12);
    measure["pointA"]=QJsonObject{{"bodyId",0},{"localPos",xyz(100)}};
    measure["variable"]="DeltaPosition";measure["componentMode"]="X";measure["name"]="锁销行程";
    Bridge::upsertEntity(doc,"sensors",measure);
    Bridge::upsertEntity(doc,"joints",QJsonObject{{"id",1},{"name","主铰"},{"jointType","Revolute"},
        {"enabled",true},{"actionBodyId",2},{"baseBodyId",0},{"origin",xyz(0,150)},{"axis",xyz(0,0,1)}});
    Bridge::upsertEntity(doc,"drives",QJsonObject{{"id",1},{"name","主铰转角"},{"enabled",true},
        {"targetType","Joint"},{"targetJointId",1},{"motionType","Rotation"},{"controlMode","Position"},
        {"expression",QString::number(initial)+"deg"}});
    auto sc=doc.entity("scenarios",0);
    sc["endTime"]=2.;sc["stepSize"]=dt;sc["sequenceEnabled"]=true;
    sc["actionSequence"]=QJsonArray{
        QJsonObject{{"id",1},{"name","退锁"},{"driveId",0},{"trigger","Time"},{"start",0.},
                    {"duration",duration},{"target",travel},{"relative",true}},
        QJsonObject{{"id",2},{"name","主铰展开"},{"driveId",1},{"trigger","AtLeast"},{"start",0.},
                    {"duration",1.},{"sensorId",12},{"threshold",10.},{"timeout",.8},{"target",30.},{"relative",relative}}
    };
    Bridge::upsertEntity(doc,"scenarios",sc);
    return doc;
}
const ResultChannel* channel(const RigidResult& result,QString source,int id,QString key) {
    for(const auto& c:result.channels)
        if(c.sourceType==source && c.sourceId==id && c.variable==key) return &c;
    return nullptr;
}
} // namespace

#ifdef MX_ENABLE_TRIAL_CAPTURE
int runTrialCapture(MxUi::MxMainWindow&,const QString&);
#endif
int runMeasurementSmokeSuite(MxUi::MxMainWindow& window,const QString& outputDirPath) {
    if(qEnvironmentVariableIsSet("MX_INPUT_CHECK"))return MxInputChecks::run(&window,outputDirPath,"measurement.txt");
#ifdef MX_ENABLE_TRIAL_CAPTURE
    if(qEnvironmentVariableIsSet("MX_TRIAL_TAKE"))return runTrialCapture(window,outputDirPath);
#endif
    QDir out(outputDirPath); out.mkpath(".");
    QFile report(out.filePath("measurement.txt"));
    if(!report.open(QIODevice::WriteOnly|QIODevice::Truncate)) return 2;
    int failures=0;
    auto test=[&](QString label,bool ok,const QString& detail={}){
        if(!ok) ++failures;
        report.write(QString("%1 %2  %3\n").arg(ok?"PASS":"FAIL",label,detail).toUtf8());
        report.flush();
    };
    auto finishLayout=[]{
        QEventLoop loop;
        QTimer::singleShot(35,&loop,&QEventLoop::quit);
        loop.exec();
    };
    auto acceptSaveDialog=[](QObject* dialog,QString file){
        QTimer::singleShot(65,dialog,[file]{
            auto* picker=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(!picker)return;
            picker->setDirectory(QFileInfo(file).absolutePath());
            if(auto* field=picker->findChild<QLineEdit*>("fileNameEdit"))
                field->setText(QFileInfo(file).fileName());
            else picker->selectFile(file);
            QMetaObject::invokeMethod(picker,"accept",Qt::DirectConnection);
        });
    };
    QTimer guard;
    QObject::connect(&guard,&QTimer::timeout,&window,[] {
        if(auto* dlg=QApplication::activeModalWidget())
            if(!dlg->property("mxAsyncProgressDialog").toBool() && !dlg->property("mxMeasurementTest").toBool() &&
               !dlg->findChild<QTableWidget*>("mxParameterDetails")) dlg->close();
    });
    guard.start(350);
    if(qEnvironmentVariableIsSet("MX_ADVANCED_MATES")) {
        MxAdvancedMateChecks::run(window,out,test);
        return failures?1:0;
    }
    if(qEnvironmentVariableIsSet("MX_RECOGNIZE_STEP") || qEnvironmentVariableIsSet("MX_RECOGNIZE_LARGE")) {
        guard.stop();
        MxRecognitionChecks::run(window,out,test);
        return failures?1:0;
    }
    if(qEnvironmentVariableIsSet("MX_ASSEMBLY_CHECK")) {
        QString err;
        const bool rules=MxMateJoints::checkRules(err);
        test("配合转副的有符号偏置、端面、侧面、球心、重复及绑定保护",rules,err);
        auto* motion=window.motionWorkbench();
        auto& assembly=window.assemblyDocument();
        motion->clearModel(1);
        assembly.resetToEmptyAssembly("配合转副");
        QMatrix4x4 at;at.translate(10,15,20);
        const auto shape=BRepPrimAPI_MakeCylinder(5.,25.).Shape();
        const auto base=assembly.addCustomShapePart(0,"轴承",shape,at,QColor("#568aa0"));
        at.translate(0,0,40);
        const auto moving=assembly.addCustomShapePart(0,"转轴",shape,at,QColor("#df9a50"));
        MxGeo::AssemblyMateConstraint mate;
        mate.name="导向轴";mate.movingNodeId=moving;mate.referenceNodeId=base;
        const auto relation=assembly.addAssemblyMate(mate,err);
        const auto source=assembly.node(moving)->worldTransform;
        auto target=source;target.translate(0,0,12);
        const auto drag=MxUi::commitGizmoPlacement(&window,moving,source,target);
        const auto world=assembly.node(moving)->worldTransform.map(QVector3D());
        auto model=MxMateJoints::fixture(int(moving),int(base));
        motion->commitMotionDocument(model,"建立轴承和转轴的运动体");
        bool accepted=false;
        QTimer::singleShot(60,&window,[&] {
            auto* dlg=window.findChild<QDialog*>("mxMateJoints");
            if(!dlg)return;
            auto* tree=dlg->findChild<QTreeWidget*>("mxMateJointList");
            auto* create=dlg->findChild<QPushButton*>("mxCreateMateJoints");
            if(!tree || !create || create->isEnabled() || tree->topLevelItemCount()!=1){
                dlg->reject();return;
            }
            tree->topLevelItem(0)->setCheckState(0,Qt::Checked);
            dlg->grab().save(out.filePath("mate-joints.png"));
            accepted=create->isEnabled();
            if(accepted)create->click();else dlg->reject();
        });
        motion->openMateJointRecommendations();
        const auto jd=motion->motionDocument().collection("joints");
        const auto joint=jd.at(0).toObject();
        const auto point=joint.value("origin").toObject();
        bool built=relation && accepted && jd.size()==1 && joint["jointType"]=="Cylindrical" &&
            (world-QVector3D(10,15,72)).length()<1.e-4f &&
            (world-QVector3D(point["x"].toDouble(),point["y"].toDouble(),point["z"].toDouble())).length()<1.e-4f &&
            !MxMateJoints::fromAssembly(assembly,motion->motionDocument()).first().allowed();
        if(built){
            window.undoStack().undo();
            built=motion->motionDocument().collection("joints").isEmpty() && assembly.assemblyMates().size()==1;
            window.undoStack().redo();
            built=built && motion->motionDocument().collection("joints")==jd;
        }
        test("配合转副，拖动后坐标与确认创建、撤销重做",built,err+" "+drag+" "+MxMateJoints::xyz(world));
        motion->clearModel(1);
        MxAssemblyChecks::run(window,out,test);
        return failures==0?0:1;
    }
    if (!qEnvironmentVariableIsSet("MX_INPUT_CHECK"))
    {
        MxLoadRegression::check(out,test);
        QString issue;
        bool ok=MxCurveRegression::run(&issue);
        test("试验与仿真分列、插值和标尺精度",ok,issue);
        issue.clear();
        ok=MxCurveRegression::checkImport<MxMotionExt::MotionPostSignalAnalyzer>(&issue);
        test("同一时刻的实测样本按文件顺序保留",ok,issue);
    }
    if (qEnvironmentVariableIsSet("MX_ISOLATION_CHECK")) {
        checkPlotTrial(out,test);
        checkScenarioIsolation(window,slider(),out,test,finishLayout,acceptSaveDialog,guard);
        return failures==0?0:1;
    }
    auto doc=slider();
    QString error;
    test("试用算例导出",writeNativeMotionDocument(out.filePath("measurement-load.motion.json"),doc,error,true) &&
        writeNativeMotionDocument(out.filePath("sequence.motion.json"),sequenced(10,.5),error,true) &&
        writeNativeMotionDocument(out.filePath("timeout.motion.json"),sequenced(8,.5),error,true),error);
    double value=0;
    test("A05",parsePhysicalValue("0.01 m","mm",value,error) && value==10 && parsePhysicalValue("10mm","mm",value,error) && value==10,error);
    test("A06",parsePhysicalValue("1 N·m","N·mm",value,error) && value==1000 &&
         !parsePhysicalValue("1 N·m","N",value,error) && !parsePhysicalValue("10mm+5N","N",value,error),error);
    test("A06 扭矩误填力带力臂建议",!parsePhysicalValue("2 N·m","N",value,error) &&
         error.contains("力臂") && error.contains("力矩"),error);
    test("A06 速度、液阻、电容、密度与比例",parsePhysicalValue("72 km/h","m/s",value,error) &&
         std::abs(value-20.)<1.e-12 && parsePhysicalValue("1 kg/(m*s)","Pa*s",value,error) &&
         parsePhysicalValue("100 µF","F",value,error) && std::abs(value-1.e-4)<1.e-12 &&
         parsePhysicalValue("1.2 kg/m³","kg/mm^3",value,error) && std::abs(value-1.2e-9)<1.e-17 &&
         parsePhysicalValue("25%","1",value,error) && value==.25,error);
    test("A06 电压电流相加定位量纲",!checkPhysicalInput("1[V]+2[A]","W",doc,&error) &&
         error.contains("电压") && error.contains("电流"),error);
    for(double x:{90.,100.,110.}) {
        bool ok=previewPhysicalInput(abLaw,"N",doc,{{"S12",x}},0,value,error);
        test(QString("A10 试算 %1 mm").arg(x),ok && std::abs(value-20*std::max(0.,100.-x))<1e-10,error);
    }
    test("A10 缺失引用",!checkPhysicalInput("S404 * 2[N/mm]","N",doc,&error) && error.contains("S404"),error);
    auto last=[](const RigidResult& result,QString kind,int id,QString key,int offset=0) {
        auto* c=channel(result,kind,id,key);
        return c && c->values.size()>size_t(offset)?c->values[c->values.size()-1-offset]:-1.e12;
    };
    auto prepare=[&](const NativeMotionDocument& d,NativeMotionInput& input){
        error.clear(); std::unordered_map<uint32_t,MxMesh::PartMeshData> meshes;
        return Bridge::prepareMotionInput(window.assemblyDocument(),meshes,d,0,input,error);
    };
    auto solve=[&](const NativeMotionDocument& d,RigidResult& r){
        NativeMotionInput input;
        return prepare(d,input) && solveNativeMotion(input,r,error)==SolveStatus::Completed;
    };
    if (qEnvironmentVariableIsSet("MX_ACTION_CHECKS")) {
        actionParity<Bridge>(window,out,guard,sequenced(10,.5),slider().entity("scalarForces",4),solve,test);
        checkActionCurves<Bridge>(window,sequenced(10,.5),out,test,finishLayout,guard);
        return failures==0?0:1;
    }
    {
        runAeroEvaluationChecks(solve,test);
        // 不创建传感器，只直接关注端点、标记点、运动体和驱动通道。
        auto d=sequenced(12.,.1,0.,false,.001);
        Bridge::removeEntity(d,"sensors",12);
        auto scenario=d.entity("scenarios",0);
        scenario["sequenceEnabled"]=false;
        scenario.remove("actionSequence");
        scenario["endTime"]=1.;
        Bridge::upsertEntity(d,"scenarios",scenario);
        for(int j:{0,1}) {
            auto drive=d.entity("drives",j);
            drive["expression"]=j?"step(t,0[s],0[deg],1[s],960[deg])":"-10[mm/s]*t";
            Bridge::upsertEntity(d,"drives",drive);
        }
        Bridge::upsertEntity(d,"markers",{{"id",9},{"name","转盘外缘"},{"enabled",true},{"bodyId",2},
            {"localPosition",xyz(10,150)},{"localRotation",QJsonObject{{"w",1},{"x",0},{"y",0},{"z",0}}}});
        const QJsonArray watched{"joints/0/Position/0","joints/0/Displacement/0","joints/0/PositionJ/0",
            "joints/0/DisplacementJ/0","joints/0/VelocityJ/0","joints/0/Acceleration/0","joints/1/AngularVelocity/2",
            "joints/1/AngularAccelerationJ/2","joints/1/Rotation/2","joints/1/Coordinate/0","joints/1/Rate/0",
            "bodies/1/Displacement/0","drives/0/Position/0","markers/9/Velocity/0","markers/9/Displacement/1"};
        for(bool sparse:{false,true}) {
            d.root["measurementView"]=QJsonObject{{"watched",watched},{"viewportLabels",sparse}};
            NativeMotionInput input;
            RigidResult r;
            SolverCallbacks cb;
            int requested=0;
            std::vector<MeasurementFrame> samples;
            cb.requestMeasurementFrame=[&](){return (++requested-1)%(sparse?500:1)==0;};
            cb.measurementFrame=[&](MeasurementFrame&& f){samples.push_back(std::move(f));};
            bool ok=prepare(d,input) && solveNativeMotion(input,r,error,cb)==SolveStatus::Completed &&
                requested==1001 && samples.size()==size_t(sparse?3:1001) && r.frames.size()==1001;
            QString failure;
            double worst=0.;
            for(const auto& f:samples) {
                if(!ok)break;
                const auto index=f.count-1;
                if(index>=r.frames.size() || std::abs(f.time-r.frames[index].seconds)>1.e-10){ok=false;break;}
                MxMotionUi::ReadoutGeometryIndex live(&d,f.readings);
                for(const auto& item:watched) {
                    const auto k=item.toString().split('/');
                    const auto* final=channel(r,k[0],k[1].toInt(),k[2]);
                    const auto current=std::find_if(f.readings.begin(),f.readings.end(),[&](const ResultChannel& c) {
                        return c.sourceType==k[0] && c.sourceId==k[1].toInt() && c.variable==k[2];
                    });
                    if(!final || current==f.readings.end() || current->unit!=final->unit ||
                       current->components!=final->components || current->values.size()!=size_t(final->components) ||
                       (sparse && !live.resolve(f.poses,0,*current,k[3].toInt()).anchored)) {
                        failure=item.toString();ok=false;break;
                    }
                    for(int i=0;i<final->components;++i) {
                        const auto err=std::abs(current->values[i]-final->values[index*final->components+i]);
                        if(!std::isfinite(err))ok=false;
                        if(err>worst){worst=err;failure=item.toString();}
                    }
                }
            }
            const auto angle=last(r,"joints",1,"Coordinate");
            const auto dx=last(r,"joints",0,"Displacement",2);
            const auto dxJ=last(r,"joints",0,"DisplacementJ",2);
            const auto* marker=channel(r,"markers",9,"Displacement");
            const auto* position=channel(r,"markers",9,"Position");
            if(!marker || !position || marker->values.size()!=3003 || position->values.size()!=3003)ok=false;
            for(int i=0;ok && i<3003;++i) {
                const auto err=std::abs(marker->values[i]-position->values[i]+position->values[i%3]);
                if(err>worst){worst=err;failure="标记点位移";}
            }
            test("A14 直接关注运动副两端、运动体、驱动与标记点，连续转角跨越两圈",
                 ok && worst<1.e-7 && std::abs(dx+10.)<1.e-5 && std::abs(dxJ)<1.e-9 && std::abs(angle-960.)<.01,
                 QString("刷新 %1/%2 帧，I / J %3 / %4 mm，角度 %5°，最大差 %6 %7 ")
                     .arg(samples.size()).arg(requested).arg(dx).arg(dxJ).arg(angle,0,'g',10).arg(worst).arg(failure)+error);
        }
    }
    {
        // 活动质量 2 t，F(t)=36000*(3u²-2u³) N，u=t/0.18，x 以 mm 计。
        // 独立积分 2*x''+20*x'+200*x=F，检验两种阻尼分配及叠加，不以某一次求解作为基准。
        const auto reference=[]() {
            double x=0.,v=0.;
            const double h=.00001;
            const auto acceleration=[](double t,double x,double v) {
                const double u=t/.18;
                return (36000.*u*u*(3.-2.*u)-200.*x-20.*v)/2.;
            };
            for(int i=0;i<18000;++i) {
                const double t=i*h;
                const double a=acceleration(t,x,v),u=v+.5*h*a;
                const double b=acceleration(t+h*.5,x+.5*h*v,u),w=v+.5*h*b;
                const double c=acceleration(t+h*.5,x+.5*h*u,w),z=v+h*c;
                const double d=acceleration(t+h,x+h*w,z);
                x+=h*(v+2.*u+2.*w+z)/6.;
                v+=h*(a+2.*b+2.*c+d)/6.;
            }
            return std::make_pair(x,v);
        }();
        for(const auto integrator:{"EULER_IMPLICIT_PROJECTED","EULER_IMPLICIT_LINEARIZED"}) {
            for(const double springDamping:{0.,10.,20.}) {
                double previous=1.e9,position=0,effort=0;
                bool valid=true;
                for(const double step:{.001,.0005,.00025,.000125}) {
                    auto d=slider();
                    Bridge::removeEntity(d,"drives",0);
                    Bridge::removeEntity(d,"scalarForces",4);
                    Bridge::removeEntity(d,"bodies",2);
                    auto sliderBody=d.entity("bodies",1);sliderBody["mass"]=2000.;
                    Bridge::upsertEntity(d,"bodies",sliderBody);
                    auto joint=d.entity("joints",0);
                    joint["friction"]=QJsonObject{{"enabled",springDamping<20.},{"translationDamping",20.-springDamping}};
                    Bridge::upsertEntity(d,"joints",joint);
                    Bridge::upsertEntity(d,"springs",{{"id",1},{"name","缓冲支柱"},{"enabled",true},
                        {"springType","Translational"},{"jointId",0},{"bodyIId",1},{"bodyJId",0},
                        {"freeValue",800.},{"installValue",800.},{"stiffness",200.},{"dampingEnabled",springDamping>0.},
                        {"damping",springDamping},{"preload",0.}});
                    Bridge::upsertEntity(d,"vectorForces",{{"id",1},{"name","加载合力"},{"enabled",true},
                        {"bodyId",1},{"actionPoint",xyz(100)},{"direction",xyz(1)},{"directionMode","GlobalFixed"},
                        {"loadType","Force"},{"magnitudeMode","Expression"},{"expression","step(t,0s,0N,0.18s,36000N)"}});
                    auto sc=d.entity("scenarios",0);
                    sc["endTime"]=.18;sc["stepSize"]=step;sc["integratorType"]=integrator;
                    sc["solverType"]="SPARSE_QR";sc["usePreset"]=false;
                    Bridge::upsertEntity(d,"scenarios",sc);
                    RigidResult r;
                    if(!solve(d,r) || !r.complete()) {valid=false;break;}
                    position=last(r,"joints",0,"Coordinate");
                    const auto speed=last(r,"joints",0,"Rate");
                    const auto load=last(r,"springs",1,"SignedForce");
                    effort=load+(20.-springDamping)*speed;
                    const double delta=std::abs(position-reference.first)+.1*std::abs(speed-reference.second);
                    valid=valid && delta<previous*.6 && std::abs(load-200.*position-springDamping*speed)<1.e-5;
                    previous=delta;
                    if(step==.00025 && springDamping==10.) {
                        const bool linear=QString(integrator)=="EULER_IMPLICIT_LINEARIZED";
                        sc["linearizedSubsteps"]=4;
                        if(linear)sc["stepSize"]=.001;
                        Bridge::upsertEntity(d,"scenarios",sc);
                        RigidResult coarse;
                        bool same=solve(d,coarse) && coarse.complete() && coarse.frames.size()==size_t(linear?181:721);
                        const auto* f=channel(r,"joints",0,"Coordinate");
                        const auto* g=channel(coarse,"joints",0,"Coordinate");
                        double worst=0.;
                        if(same && f && g && f->values.size()==721 && g->values.size()==coarse.frames.size()){
                            for(size_t j=0;j<g->values.size();++j)worst=std::max(worst,std::abs(g->values[j]-f->values[j*(linear?4:1)]));
                        } else same=false;
                        test(linear?"H03 每毫秒显式细分四次与直接 0.25 ms 位移一致":"H03 欧拉细分选项不改变投影积分器",
                             same && worst<1.e-6,QString("%1 帧 最大差 %2 mm ").arg(coarse.frames.size()).arg(worst)+error);
                        if(linear)for(double invalid:{-.5,1.5,65.}) {
                            sc["linearizedSubsteps"]=invalid;Bridge::upsertEntity(d,"scenarios",sc);
                            RigidResult bad;
                            const bool rejected=!solve(d,bad) && error.contains("细分数");
                            test(QString("H03 拒绝细分数 %1").arg(invalid),rejected,error);
                        }
                    }
                }
                test(QString("H03 拉压弹簧与运动副分配阻尼 %1  %2 + %3 N·s/mm")
                     .arg(integrator).arg(springDamping).arg(20.-springDamping),
                     valid && std::abs(position-reference.first)<.1 && std::abs(effort-(200.*reference.first+20.*reference.second))<55.,
                     QString("0.18 s 位移 %1 mm、传力 %2 N，独立积分 %3 mm").arg(position,0,'g',9)
                        .arg(effort,0,'g',9).arg(reference.first,0,'g',9)+error);
            }
        }
    }
    {
        auto bad=spatialTieRod();
        auto joint=bad.entity("joints",2);
        joint["axis"]=xyz();
        Bridge::upsertEntity(bad,"joints",joint);
        const auto variables=physicalInputVariables(bad);
        const bool invalid=std::any_of(variables.begin(),variables.end(),[](const PhysicalInputVariable& entry){
            return entry.key=="J2_SwingAngle" && entry.unavailable.contains("方向");
        });
        test("A12 不完整球副只禁用受影响的变量",invalid && checkPhysicalInput("B1_P_X","mm",bad,&error),error);
    }
    {
        auto d=slider();
        const QJsonObject obj{{"requiresBodyLoads",true},{"id",77}};
        d.root["pluginExtensions"]=QJsonObject{{"missingTrialExtension",obj}};
        RigidResult r;
        const bool rejected=!solve(d,r) && r.frames.empty() && error.contains("missingTrialExtension");
        test("B10 缺载荷插件禁止漏算且保留配置",rejected && d.root["pluginExtensions"].toObject()["missingTrialExtension"]==obj,error);
    }
    {
        auto model=slider();
        auto sensor=model.entity("sensors",12);
        const auto a=sensor["pointA"].toObject(),b=sensor["pointB"].toObject();
        sensor["pointA"]=b;
        sensor["pointB"]=a;
        sensor["variable"]="SignedPlaneDistance";
        for (int k:{1,-1}) {
            sensor["id"]=14+k;
            sensor["planeNormal"]=xyz(k);
            Bridge::upsertEntity(model,"sensors",sensor);
        }
        RigidResult r;
        bool valid=solve(model,r);
        auto *distance=channel(r,"sensors",12,"SensorValue"), *direct=channel(r,"sensors",15,"SensorValue"),
             *reverse=channel(r,"sensors",13,"SensorValue");
        valid=valid && distance && direct && reverse && r.frames.size()==51 && distance->values.size()==r.frames.size() &&
            direct->values.size()==r.frames.size() && reverse->values.size()==r.frames.size();
        for (size_t i=0;valid && i<r.frames.size();++i)
            valid=std::abs(distance->values[i]-direct->values[i])<1.e-8 && std::abs(distance->values[i]+reverse->values[i])<1.e-8;
        test("A05 投影轴反向、无符号长度不变",valid && std::abs(direct->values.back()-90.)<1.e-6,error);
        double force=0;
        test("A06 以力臂换算切向力",parsePhysicalValue("1[N*m] / 100[mm]","N",force,error) && std::abs(force-10.)<1.e-8,error);
    }
    {
        auto d=flexBeam();
        Bridge::removeEntity(d,"autoFlexBodies",1);
        Bridge::removeEntity(d,"drives",0);
        auto b=d.entity("bodies",1);
        b["name"]="支座试件";
        b["mass"]=2.;
        b["inertia"]=QJsonArray{12000.,12000.,12000.,0.,0.,0.};
        b["centerOfMass"]=xyz();
        Bridge::upsertEntity(d,"bodies",b);
        auto j=d.entity("joints",0);
        j["jointType"]="Fixed";j["name"]="支座";
        Bridge::upsertEntity(d,"joints",j);
        auto sc=d.entity("scenarios",0);
        sc["name"]="支座力矩平衡";sc["endTime"]=.004;
        Bridge::upsertEntity(d,"scenarios",sc);
        const auto fixture=d;
        Bridge::upsertEntity(d,"vectorForces",{{"id",1},{"enabled",true},{"name","偏心载荷"},{"bodyId",1},
            {"actionPoint",xyz(100)},{"direction",xyz(0,1)},{"loadType","Force"},{"magnitudeMode","Constant"},{"magnitude",10.}});
        auto sensor=[&](NativeMotionDocument& model,int id,const QString& var,bool shift=false) {
            QJsonObject s{{"id",id},{"name",var+(shift?" · 加载点":"")},{"sensorType","JointReaction"},{"targetJointId",0},
                          {"variable",var},{"enabled",true},{"componentMode","Z"}};
            if (shift) {
                s["useMomentPoint"]=true;
                s["momentPoint"]=QJsonObject{{"bodyId",0},{"localPos",xyz(100)}};
            }
            Bridge::upsertEntity(model,"sensors",s);
        };
        sensor(d,2,"JointReactionTorque");sensor(d,3,"JointReactionTorque",true);sensor(d,4,"ReactionTorque",true);
        RigidResult r;
        bool ok=solve(d,r);
        double fy=last(r,"joints",0,"JointReactionForce",1);
        double f0=last(r,"joints",0,"ReactionForce",1);
        double torque=last(r,"sensors",2,"SensorValue");
        double moved=last(r,"sensors",3,"SensorValue");
        double opposite=last(r,"sensors",4,"SensorValue");
        ResultChannel ch;
        bool replay=ok && replayMeasurement(d,d.entity("sensors",3),r,ch,error) &&
             !ch.values.empty() && std::abs(ch.values.back())<1.e-7;
        test("A08 支座作用端、对端及取矩点变换",replay && std::abs(fy+10.)<1.e-8 && std::abs(f0+fy)<1.e-8 &&
             std::abs(torque+1000.)<1.e-7 && std::abs(moved)<1.e-7 && std::abs(opposite)<1.e-7,
             QString("I %1 N  J %2 N  T %3 N·mm  加载点 I %4 J %5  ").arg(fy).arg(f0).arg(torque).arg(moved).arg(opposite)+error);
        if (ok) writeNativeMotionDocument(out.filePath("support-moment.motion.json"),d,error,true);
        for (const auto& type:QStringList{"Translational","Revolute","Cylindrical","Spherical"}) {
            auto model=fixture;
            const bool linear=type=="Translational" || type=="Cylindrical";
            const bool rotation=type=="Revolute" || type=="Cylindrical";
            j["name"]="试验副";j["jointType"]=type;
            j["friction"]=QJsonObject{{"enabled",true},{"staticCoefficient",.3},{"kineticCoefficient",.2},
                {"effectiveRadius",5.},{"translationDamping",.01},{"rotationDamping",2.}};
            Bridge::upsertEntity(model,"joints",j);
            if(type=="Spherical") {
                NativeMotionInput bad;
                bool rejected=!prepare(model,bad) && error.contains("摩擦");
                test("A09 球面副独立摩擦不可用",rejected,error);
                continue;
            }
            b["initialVelocity"]=xyz(0,0,linear?200.:0.);
            b["initialAngularVelocity"]=xyz(0,0,rotation?-180.:0.);
            Bridge::upsertEntity(model,"bodies",b);
            sc["name"]=type+" 轴向摩擦";sc["gravity"]=xyz(-10000); // 工程重力字段为 mm/s²，2 kg 试件提供 20 N 径向载荷。
            Bridge::upsertEntity(model,"scenarios",sc);
            if (linear) sensor(model,2,"FrictionForceZ");
            if (rotation) sensor(model,3,"FrictionTorqueZ");
            sensor(model,4,"RadialLoad");
            Bridge::upsertEntity(model,"sensors",{{"id",5},{"enabled",true},{"name","摩擦校核"},{"sensorType","Expression"},
                {"variable","Expression"},{"expression",linear?"J0_FrictionForceZ - S2":"J0_FrictionTorqueZ / 5mm - S3 / 5mm"},
                {"outputUnit","N"}});
            RigidResult results;
            ok=solve(model,results);
            double normal=last(results,"sensors",4,"SensorValue");
            double vel=last(results,"bodies",1,"Velocity");
            double w=last(results,"bodies",1,"AngularVelocity")*3.14159265358979323846/180.;
            double f=linear?last(results,"sensors",2,"SensorValue"):0.;
            double m=rotation?last(results,"sensors",3,"SensorValue"):0.;
            bool flags=!!channel(results,"joints",0,"FrictionForceZ")==linear &&
                       !!channel(results,"joints",0,"FrictionTorqueZ")==rotation;
            QString details=QString("径向 %1 N  Fz %2 N  Mz %3 N·mm  v %4 mm/s  w %5 rad/s  ").arg(normal).arg(f).arg(m).arg(vel).arg(w)+error;
            test("A09 "+type,ok && flags && std::abs(normal-20.)<1.e-6 &&
                 (!linear || (vel>0 && std::abs(f+4.+vel*.01)<1.e-6)) &&
                 (!rotation || (w<0 && std::abs(m-20.+w*2.)<1.e-6)) &&
                 std::abs(last(results,"sensors",5,"SensorValue"))<1.e-9,details);
            if(ok && type=="Cylindrical") {
                writeNativeMotionDocument(out.filePath("joint-friction.motion.json"),model,error,true);
                test("A09 摩擦历史再计算和反馈初值",replayMeasurement(model,model.entity("sensors",5),results,ch,error) &&
                     !ch.values.empty() && std::abs(ch.values.back())<1.e-9 &&
                     checkPhysicalInput("prev(J0_FrictionForceZ,0[N])","N",model,&error) &&
                     !checkPhysicalInput("J0_FrictionForceZ","N",model,&error),error);
            }
        }
    }
    {
        auto d=slider();
        int bad=-1;
        QJsonArray rows{QJsonObject{{"name","k"},{"formula","2"},{"unit","kN/m"}},
                        QJsonObject{{"name","k10"},{"formula","10*k"},{"unit","N/mm"}}};
        bool ok=applyGlobalParameters(d,rows,error,bad);
        auto f=d.entity("scalarForces",4);
        f["forceFunction"]="P_k10 * (100mm-S12) + P_k*0mm";
        Bridge::upsertEntity(d,"scalarForces",f);
        rows[0]=QJsonObject{{"name","gain"},{"originalName","k"},{"formula","2"},{"unit","kN/m"}};
        ok=ok && applyGlobalParameters(d,rows,error,bad);
        RigidResult result;
        ok=ok && d.entity("scalarForces",4).value("forceFunction")=="P_k10 * (100mm-S12) + P_gain*0mm" && solve(d,result);
        auto load=channel(result,"scalarForces",4,"SignedForce");
        test("A10 参数换算、改名及同步引用求解",ok && load && !load->values.empty() && std::abs(load->values.back()-200)<1.e-5,error);
        const auto original=d.root;
        test("A12 拒绝删除被引用参数",!applyGlobalParameters(d,QJsonArray{},error,bad) && d.root==original,error);
        rows[1]=QJsonObject{{"name","k10"},{"formula","gain+2mm"},{"unit","N/mm"}};
        test("A12 参数量纲错误整批拒绝",!applyGlobalParameters(d,rows,error,bad) && bad==1 && d.root==original,error);
    }
    {
        auto d=slider();
        auto addFormula=[&](int id,QString expr,QString unit) {
            Bridge::upsertEntity(d,"sensors",{{"id",id},{"name","合成测量"+QString::number(id)},{"enabled",true},
                {"sensorType","Expression"},{"variable","Expression"},{"expression",expr},{"outputUnit",unit}});
        };
        addFormula(13,"max(0mm,100mm-S12)","mm");
        addFormula(14,"S13*20[N/mm]","N");
        Bridge::upsertEntity(d,"sensors",{{"id",15},{"name","有符号力"},{"enabled",true},{"sensorType","Output"},
            {"sourceType","scalarForces"},{"sourceId",4},{"variable","SignedForce"}});
        addFormula(16,"S15-S14","N");
        auto load=d.entity("scalarForces",4);
        load["forceFunction"]="S14";
        Bridge::upsertEntity(d,"scalarForces",load);
        RigidResult r;
        bool ok=solve(d,r);
        const auto* force=channel(r,"scalarForces",4,"SignedForce");
        const auto* measured=channel(r,"sensors",15,"SensorValue");
        const auto* residual=channel(r,"sensors",16,"SensorValue");
        ok=ok && force && measured && residual && !force->values.empty() &&
           measured->values==force->values && std::abs(measured->values.back()-200)<1.e-5;
        if(residual) for(double v:residual->values) ok=ok && std::abs(v)<1.e-6;
        test("A10 合成测量驱动力、力元通道和差值",ok,error);
        ResultChannel ch;
        ok=ok && replayMeasurement(d,d.entity("sensors",16),r,ch,error) && ch.values==residual->values;
        test("A10 逐帧复算合成测量",ok,error);
        test("A12 拒绝本步反力和间接反馈",!checkPhysicalInput("SF4_SignedForce","N",d,&error) &&
             !checkPhysicalInput("S16","N",d,&error) && !checkPhysicalInput("J0_ReactionForce_X","N",d,&error));
        ok=checkAcceptedCondition("J0_ReactionForce_X+SF4_SignedForce","N",d,&error);
        test("A12 允许已提交值",ok,error);
        test("A12 历史初值量纲",!checkPhysicalInput("prev(S15,1mm)","N",d,&error) &&
            !checkPhysicalInput("prev(S15)","N",d,&error));
        addFormula(13,"S14 / 20[N/mm]","mm");
        test("A12 循环引用",signalIssue(d,d.entity("sensors",13)).contains("循环引用"));
    }
    {
        auto d=slider();
        QJsonObject load=d.entity("scalarForces",4);
        load["forceFunction"]="prev(SF4_SignedForce,1[N])+2[N]";
        Bridge::upsertEntity(d,"scalarForces",load);
        RigidResult r;
        bool ok=solve(d,r);
        const auto* f=channel(r,"scalarForces",4,"SignedForce");
        ok=ok && r.complete() && f && f->values.size()==51;
        double worst=0.;
        if(f) for(size_t i=0;i<f->values.size();++i) worst=std::max(worst,std::abs(f->values[i]-(3.+2*i)));
        test("A12 历史载荷每个已接受帧仅前进一次",ok && worst<1.e-7,error+QString(" 误差 %1").arg(worst));
        QString expr;
        ok=measuredCurveExpression("长度[cm],推力[kN]\n8,0.4\n10,0\n","S12","mm",true,expr,error);
        load["forceFunction"]=expr;
        Bridge::upsertEntity(d,"scalarForces",load);
        RigidResult table;
        ok=ok && solve(d,table);
        f=channel(table,"scalarForces",4,"SignedForce");
        test("A11 CSV 工程曲线进入动力学",ok && f && !f->values.empty() && std::abs(f->values.back()-200.)<1.e-5,error+" "+expr);
        test("A11 曲线拒绝缺列、未知单位和逆序",
            !measuredCurveExpression("x[mm],y[N]\n0,1\n1\n","S12","mm",true,expr,error) && error.contains("第 3 行") &&
            !measuredCurveExpression("x[mm],y[unknown]\n0,1\n1,2\n","S12","mm",true,expr,error) &&
            !measuredCurveExpression("x[m],y[N]\n2,1\n1,3\n","S12","mm",true,expr,error) && error.contains("逆序"),error);
        test("A11 曲线拒绝重复横坐标和错误单位",!measuredCurveExpression("x[s],y[N]\n0,1\n1,3\n","S12","mm",true,expr,error) &&
            !measuredCurveExpression("x[m],y[N]\n0,1\n0,3\n","S12","mm",true,expr,error));
    }
    {
        auto strict=slider();
        Bridge::upsertEntity(strict,"sensors",{{"id",17},{"enabled",true},{"name","严格区间"},
            {"sensorType","Expression"},{"variable","Expression"},{"outputUnit","N"},
            {"expression","table_strict(S12,[mm],[N],95.1,98,101,-20)"}});
        NativeMotionInput input;
        RigidResult result;
        size_t delivered=0;
        double end=-1.,value=0.;
        SolverCallbacks cb;
        bool matched=true;
        cb.measurements=[&](double t,const auto& channels) {
            ++delivered;
            matched=matched && t>end && channels.size()==2 && channels[0].values.size()==delivered &&
                channels[1].values.size()==delivered && channels[1].sourceId==17 &&
                std::abs(channels[0].values.back()-(100.-100.*t))<1.e-6;
            end=t;value=channels.back().values.back();
        };
        bool ok=prepare(strict,input) && solveNativeMotion(input,result,error,cb)==SolveStatus::Completed;
        auto* accepted=channel(result,"sensors",17,"SensorValue");
        test("A11 越界测量仅保留此前有效帧",ok && matched && accepted && delivered==25 && result.frames.size()==delivered &&
            !result.events.isEmpty() && result.events.last().toObject().value("sourceId").toInt()==17 &&
            result.diagnostics.join(" ").contains("超出试验曲线范围") &&
            accepted->values.size()==delivered && value==accepted->values.back() && std::abs(end-.048)<1.e-9 &&
            std::abs(result.attemptedTime-.05)<1.e-9 && result.termination==ResultTermination::NumericalTermination &&
            result.diagnostics.join(" ").contains("S17"),QString("%1 帧，截止 %2 s，尝试 %3 s  ").arg(delivered).arg(end).arg(result.attemptedTime)
                +error+result.diagnostics.join(" "));
        auto load=strict.entity("scalarForces",4);
        load["forceFunction"]="table_strict(S12,[mm],[N],95.1,98,101,-20)";
        Bridge::upsertEntity(strict,"scalarForces",load);
        Bridge::removeEntity(strict,"sensors",17);
        RigidResult stopped;
        ok=solve(strict,stopped);
        test("A11 实际力函数越界不丢历史",ok && !stopped.complete() && stopped.frames.size()==25 &&
             std::abs(stopped.frames.back().seconds-.048)<1.e-8 && !stopped.events.isEmpty() &&
             stopped.events.last().toObject().value("sourceType")=="scalarForces" &&
             stopped.diagnostics.join(" ").contains("超出试验曲线范围"),error+stopped.diagnostics.join(" "));
        for (const auto& analysis:{QString("Kinematic"),QString("QuasiStatic")}) {
            auto model=strict;
            auto scheme=model.entity("scenarios",0);
            scheme["analysisType"]=analysis;
            Bridge::upsertEntity(model,"scenarios",scheme);
            if(analysis=="QuasiStatic") {
                // 自由的受力端不能静力平衡。只在单独检查曲线有效范围时才添加实际支承。
                RigidResult unbalanced;
                const bool ran=solve(model,unbalanced);
                test("B08 准静态自由端无平衡解保留初始帧",ran && unbalanced.termination==ResultTermination::NumericalTermination &&
                    unbalanced.frames.size()==1 && unbalanced.frames.front().seconds==0. &&
                    std::abs(unbalanced.attemptedTime-.002)<1.e-9 && unbalanced.diagnostics.join(" ").contains("未平衡载荷"),
                    error+unbalanced.diagnostics.join(" ").right(128));
                Bridge::upsertEntity(model,"joints",QJsonObject{{"id",1},{"name","受力端支承"},{"jointType","Fixed"},
                    {"enabled",true},{"actionBodyId",2},{"baseBodyId",0},{"origin",xyz(0,150)},{"axis",xyz(0,0,1)}});
            }
            RigidResult prior;
            const bool ran=solve(model,prior);
            test("A11 B08 "+analysis+" 函数越界保留已提交帧",ran && !prior.complete() && prior.frames.size()==25 &&
                std::abs(prior.frames.back().seconds-.048)<1.e-9 && std::abs(prior.attemptedTime-.05)<1.e-9 &&
                !prior.events.isEmpty() && prior.events.last().toObject().value("sourceType")=="scalarForces" &&
                prior.diagnostics.join(" ").contains("超出试验曲线范围"),QString("%1 帧，尝试 %2 s ").arg(prior.frames.size()).arg(prior.attemptedTime)+error+prior.diagnostics.join(" ").right(140));
        }
        load["forceFunction"]="table_strict(S12,[mm],[N],90,100,92,0)";
        Bridge::upsertEntity(strict,"scalarForces",load);
        RigidResult none;
        ok=solve(strict,none);
        test("B08 初始力无定义不返回虚假结果",!ok && none.frames.empty(),error);
    }
    {
        auto d=slider();
        auto sc=d.entity("scenarios",0);sc["endTime"]=1.;sc["stepSize"]=.0001;
        Bridge::upsertEntity(d,"scenarios",sc);
        d.root["measurementView"]=QJsonObject{{"watched",QJsonArray{"sensors/12/SensorValue/0"}},
            {"rowFormats",QJsonObject{{"sensors/12/SensorValue/0",QJsonObject{{"unit","cm"},{"decimals",5}}}}}};
        RigidResult result;
        NativeMotionInput input;
        MxUi::AsyncTaskOptions opts;
        opts.title="多体动力学求解";opts.initialStage="求解锁销位移与关联载荷";opts.forceShowDialog=true;
        opts.showDialogDelayMs=0;opts.parent=&window;opts.cancellable=true;
        SolverCallbacks cb;
        auto cfg=d.root["measurementView"].toObject();
        cfg["viewportLabels"]=true;
        cfg["watched"]=QJsonArray{"sensors/12/SensorValue/0","scalarForces/4/SignedForce/0"};
        d.root["measurementView"]=cfg;
        bool liveGeometry=false;
        MxMotionUi::bindLiveMeasurementTable(d,opts,cb,[&](const MeasurementFrame& sample,const auto& labels) {
            const double length=100.-100.*sample.time;
            liveGeometry=labels.size()==2 && sample.poses.size()>=2 && labels[0].span &&
                labels[0].text.contains("cm") && std::abs((labels[0].b-labels[0].a).length()-length)<1.e-4 &&
                labels[1].text.contains("有符号载荷") && labels[1].anchored &&
                (length>99.999999 || (labels[1].force && labels[1].directionOnly)) &&
                std::abs(labels[1].forceN.length()-20.*(100.-length))<2.e-4;
        });
        bool cancelled=false,visible=false;
        auto status=SolveStatus::Failed;
        auto ready=prepare(d,input);
        QTimer inspect;
        QObject::connect(&inspect,&QTimer::timeout,&window,[&] {
            auto* dialog=window.findChild<QDialog*>("mxAsyncProgressDialog");
            if(!dialog || !dialog->isVisible()) return;
            auto* grid=dialog->findChild<QTableWidget*>("mxSolvingMeasurements");
            auto* stop=dialog->findChild<QPushButton*>("mxAsyncCancelBtn");
            if(!stop || !grid || grid->rowCount()!=2 || !grid->item(0,1)) return;
            const double readout=grid->item(0,1)->text().toDouble();
            visible=grid->item(0,0)->text().contains("AB 长度") && grid->item(0,2)->text()=="cm" && readout>0. && readout<=10.;
            dialog->grab().save(out.filePath("live-monitor.png"));
            inspect.stop();
            stop->click();
        });
        inspect.start(25);
        if (ready) MxUi::runAsyncWithProgress(opts,[&](MxUi::AsyncTaskContext& ctx) {
            cb.stopRequested=[&]{return ctx.isCancelRequested();};
            cb.progress=[&](double x){ctx.setProgress(int(100*x));};
            status=solveNativeMotion(input,result,error,cb);
            return status==SolveStatus::Completed;
        },&cancelled);
        test("A13 求解时同帧位姿、标尺端点和自定义力",liveGeometry,error);
        inspect.stop();
        auto* c=channel(result,"sensors",12,"SensorValue");
        test("B08 后台求解实时表格与安全停止",visible && cancelled && status==SolveStatus::Completed &&
             result.termination==ResultTermination::UserStopped && c && c->values.size()==result.frames.size() &&
             !c->values.empty() && std::abs(c->values.back()-(100.-100.*result.frames.back().seconds))<1.e-5,
             QString("显示 %1 停止 %2 帧数 %3 ").arg(visible).arg(cancelled).arg(result.frames.size())+error);
    }
    {
        auto d=slider();
        QJsonArray point{-1.,-4.,0.},end{-1.,4.,0.};
        auto edge=d.entity("sensors",12);
        edge["id"]=20;edge["name"]="运动点到边";edge["variable"]="PointEdgeDistance";
        edge["pointA"]=QJsonObject{{"bodyId",1},{"localPos",xyz()}};
        edge["pointB"]=QJsonObject{{"bodyId",0},{"localPos",xyz()}};
        QJsonArray mesh;mesh.append(QJsonArray{point,end,end});edge["surfaceTriangles"]=mesh;
        edge["surfaceDeflectionMm"]=.02;
        Bridge::upsertEntity(d,"sensors",edge);
        RigidResult r;bool ok=solve(d,r);
        const auto* distance=channel(r,"sensors",20,"SensorValue");
        ResultChannel replay;
        ok=ok && distance && !distance->values.empty() && std::abs(distance->values.front()-101)<1.e-6 &&
            std::abs(distance->values.back()-91)<1.e-6 && replayMeasurement(d,edge,r,replay,error) && replay.values==distance->values;
        test("A07 有限边最近距随体求解和回放",ok,error);
    }
    {
        auto d=slider();
        auto put=[&](const QString& kind,QJsonObject row){
            row["name"]=kind;row["enabled"]=true;Bridge::upsertEntity(d,kind,row);
        };
        QJsonObject three{{"bodyIId",1},{"originBodyId",0},{"targetBodyId",0},{"localI",xyz(100)},
                          {"localOrigin",xyz()},{"localTarget",xyz(0,0,10)}};
        three["forceFunction"]="0.5[N/mm] * S12";
        put("threePointForces",three);
        three.remove("forceFunction");
        three["torqueFunction"]="2[N] * S12";
        put("threePointTorques",three);
        put("scalarTorques",{{"bodyIId",1},{"bodyJId",0},{"localI",xyz(100)},{"localJ",xyz()},
            {"axisMode",0},{"fixedAxis",xyz(0,0,1)},{"torqueFunction","3[N] * S12"}});
        put("vectorForces",{{"bodyId",1},{"actionPoint",xyz(100)},{"direction",xyz(0,1)},
            {"loadType","Force"},{"magnitudeMode","Expression"},{"expression","1[N/mm]*S12"}});
        put("springs",{{"springType","BodyPoint"},{"bodyIId",1},{"bodyJId",0},{"localI",xyz(100)},{"localJ",xyz()},
            {"freeValue",100.},{"installValue",100.},{"stiffness",2.},{"forceFunction","-2[N/mm]*x + S12 * 0.1[N/mm]"}});
        Bridge::upsertEntity(d,"sensors",{{"id",15},{"name","三点合成"},{"enabled",true},{"sensorType","Expression"},
            {"variable","Expression"},{"expression","TF5_SignedForce + TM6_SignedForce / 2mm"},{"outputUnit","N"}});
        RigidResult r;
        const bool ok=solve(d,r);
        test("A10 六类载荷分配编号及联合求解",ok,error+" "+r.diagnostics.join(" "));
        auto verify=[&](QString key,double expected,QString var="SignedForce",int id=-1){
            if(id<0) id=d.collection(key).at(0).toObject().value("id").toInt(-1);
            const auto c=channel(r,key,id,var);
            const double v=c && !c->values.empty()?c->values.back():-100000;
            test("A10 "+key+" "+var,ok && std::abs(v-expected)<1.e-5,QString::number(v,'g',12));
        };
        if(ok) {
            verify("scalarForces",200);
            verify("threePointForces",45);
            verify("scalarTorques",270);
            verify("threePointTorques",180);
            verify("vectorForces",90,"Magnitude");
            verify("springs",29);
            verify("sensors",135,"SensorValue",15);
        }
    }
    {
        std::vector<PathSample> samples;
        auto ok=parseStudyTargets("progress,x_mm,y_mm,z_mm\n0,1,2,3\n.25,4,5,6\n1,7,8,9\n",samples,error);
        test("C01 进度列与坐标列分离",ok && samples.size()==3 && samples[1].seconds==.25 && samples[1].positionMm[0]==4,error);
        test("C01 目标单位和次序",!parseStudyTargets("x_m,y_m,z_m\n1,2,3\n4,5,6",samples,error) &&
             !parseStudyTargets("0,1,2,3\n0,4,5,6",samples,error));
        RigidResult r;
        ok=solve(slider(),r);
        StudyRequest req;
        req.track=true;req.tracked.body=1;req.tracked.localMm={0,2,0};
        req.avoidSphere=true;req.obstacleCenterMm={95.1,2,0};req.exclusionRadiusMm=.02;
        req.actuators.push_back({"drives",0});
        req.sensor=12;req.boundSensor=true;req.sensorMin=90.-1.e-6;req.sensorMax=100.1;
        StudyMetrics m;
        ok=ok && analyzeKinematicStudy(slider(),r,req,m,error);
        test("C03 执行器行程、跨帧禁入区和测量约束",ok && std::abs(m.actuators[0].range-10)<1.e-5 && m.minClearanceMm<0 &&
             m.violations.size()==1 && std::abs(m.sensorMin-90)<1.e-6,error+" "+m.violations.join(","));
        if(ok) {
            r.frames.back().bodies.clear();
            BodyState b;b.bodyId=1;b.positionMm={10,20,30};b.rotation={std::sqrt(.5),0,0,std::sqrt(.5)};
            r.frames.back().bodies.push_back(b);
            ok=samplePointPath(r,req.tracked,samples,error) && std::abs(samples.back().positionMm[0]-8.)<1.e-8;
            req.tracked.relativeTo=1;
            test("C01 旋转偏心点及随动参考系",ok && samplePointPath(r,req.tracked,samples,error) && std::abs(samples.back().positionMm[1]-2.)<1.e-8,error);
        }
    }
    {
        const auto d=spatialTieRod();
        NativeMotionDocument model;
        const auto path=out.filePath("spatial-rod.motion.json");
        RigidResult result;
        bool ok=writeNativeMotionDocument(path,d,error,true) && readNativeMotionDocument(path,model,error) && solve(model,result);
        StudyRequest req;
        req.track=true;req.tracked.joint=2;
        req.sensor=1;req.boundSensor=true;req.sensorMin=0;req.sensorMax=20.;
        StudyMetrics m;
        ok=ok && analyzeKinematicStudy(model,result,req,m,error);
        const auto* angle=channel(result,"sensors",1,"SensorValue");
        const auto* difference=channel(result,"sensors",3,"SensorValue");
        ResultChannel replay;
        ok=ok && angle && difference && replayMeasurement(model,model.entity("sensors",1),result,replay,error)
            && m.path.size()==201 && replay.values.size()==201 && difference->values.size()==201;
        double posError=0,angError=0,same=0;
        if(ok) for(size_t i=0;i<m.path.size();++i) {
            const double u=m.path[i].seconds/.4,pi=std::acos(-1.);
            const double a=80.*(pi/180.)*u*u*(3.-2.*u);
            const double dy=40.-60.*std::sin(a);
            const double dx=std::sqrt(140.*140.-dy*dy-60.*60.);
            const double x=60.*std::cos(a)+dx;
            const double deg=std::acos(std::clamp((dx*120.+dy*40.+60.*60.)/19600.,-1.,1.))*180./pi;
            posError=std::max(posError,std::abs(x-m.path[i].positionMm[0]));
            angError=std::max(angError,std::abs(deg-angle->values[i]));
            same=std::max(same,std::max(std::abs(difference->values[i]),std::abs(replay.values[i]-angle->values[i])));
        }
        test("C03 空间双球铰拉杆全行程",ok && posError<.001 && angError<.001 && same<1.e-7 &&
             m.sensorUnit=="°" && m.violations.size()==1,
             QString("%1 帧，行程坐标误差 %2 mm，摆角误差 %3°，通道差 %4°，峰值 %5° ").arg(m.path.size()).arg(posError).arg(angError)
                .arg(same).arg(m.sensorMax)+error+" "+result.diagnostics.join(" "));
        if(ok) {
            auto j=model.entity("joints",1);j["origin"]=xyz(42);
            Bridge::upsertEntity(model,"joints",j);
            RigidResult trial;
            StudyMetrics adjusted;
            bool within=solve(model,trial) && analyzeKinematicStudy(model,trial,req,adjusted,error) && adjusted.feasible();
            test("C03 空间拉杆更改铰点后重算摆角界限",within && adjusted.sensorMax>1 && adjusted.sensorMax<m.sensorMax,
                 QString("原值 %1°，修改后 %2° ").arg(m.sensorMax).arg(adjusted.sensorMax)+error);
            trial.termination=ResultTermination::UserStopped;
            test("C03 中止候选不得参加寻优",!analyzeKinematicStudy(model,trial,req,adjusted,error));
        }
    }
    {
        const auto path=trialData("案例库/04_机电液多物理场协同/01_比例阀控液压马达回路/gear-rack-hydraulic-motor.motion.json");
        NativeMotionDocument d;
        NativeMotionInput in;
        RigidResult r;
        std::unordered_map<uint32_t,MxMesh::PartMeshData> meshes;
        bool ok=readNativeMotionDocument(path,d,error);
        for(int id:{1,2,3}) {
            Bridge::upsertEntity(d,"sensors",{{"id",100+id},{"name",QString("传动副%1约束力").arg(id)},{"sensorType","Output"},
                {"enabled",true},{"sourceType","couplings"},{"sourceId",id},{"variable","ReactionForce"},{"componentMode","All"}});
            Bridge::upsertEntity(d,"sensors",{{"id",110+id},{"name",QString("传动副%1力矩").arg(id)},{"sensorType","Expression"},
                {"expression",QString("CP%1_ReactionTorque_Z").arg(id)},{"outputUnit","N·mm"},{"enabled",true},{"variable","Expression"}});
        }
        ok=ok && Bridge::prepareMotionInput(window.assemblyDocument(),meshes,d,1,in,error) &&
           solveNativeMotion(in,r,error)==SolveStatus::Completed && r.complete() && r.frames.size()>1;
        double total=0.,diff=0.;
        if(ok) for(int id:{1,2,3}) {
            const auto* force=channel(r,"couplings",id,"ReactionForce");
            const auto* torque=channel(r,"couplings",id,"ReactionTorque");
            const auto* sense=channel(r,"sensors",100+id,"SensorValue");
            const auto* algebra=channel(r,"sensors",110+id,"SensorValue");
            ResultChannel replay;
            if(!force || !torque || !sense || !algebra || force->values!=sense->values ||
               !replayMeasurement(d,d.entity("sensors",100+id),r,replay,error) || replay.values!=sense->values ||
               torque->values.size()!=r.frames.size()*3 || algebra->values.size()!=r.frames.size()) {ok=false;break;}
            for(size_t i=0;i<r.frames.size();++i) {
                diff=std::max(diff,std::abs(torque->values[3*i+2]-algebra->values[i]));
                for(size_t k=0;k<3;++k) total=std::max(total,std::abs(force->values[3*i+k]));
            }
        }
        test("A09 两级齿轮和齿条耦合副反力、力矩、表达式与回放",ok && total>0. && diff<1.e-8,
             QString("帧 %1 反力最大分量 %2 N 最大差 %3 ").arg(r.frames.size()).arg(total).arg(diff)+error+r.diagnostics.join(" ").right(130));
    }
    {
        auto path=trialData("案例库/01_基础机构与精密传动/04_挖掘装载机铲斗反转四杆防死点寻优/backhoe-bucket-4bar-opt.motion.json");
        NativeMotionDocument d;
        NativeMotionInput in;
        RigidResult r;
        std::unordered_map<uint32_t,MxMesh::PartMeshData> meshes;
        bool ok=readNativeMotionDocument(path,d,error);
        if(ok) Bridge::upsertEntity(d,"sensors",{{"id",31},{"name","测点 X"},{"sensorType","Expression"},{"enabled",true},
            {"expression","M1_P_X"},{"variable","Expression"},{"outputUnit","mm"}});
        ok=ok && Bridge::prepareMotionInput(window.assemblyDocument(),meshes,d,1,in,error) &&
                solveNativeMotion(in,r,error)==SolveStatus::Completed;
        StudyRequest req;req.transmission=true;req.jointA=2;req.jointB=4;req.jointO4=3;req.minAngleDeg=55;
        req.track=true;req.tracked.marker=1;req.actuators.push_back({"drives",1});
        StudyMetrics m;
        ok=ok && analyzeKinematicStudy(d,r,req,m,error);
        test("C02 四杆正式求解",ok,error+" "+r.diagnostics.join(" "));
        if(ok) {
            // 用主动摇臂的解析驱动角与三角形余弦定理独立计算每个采样点。
            const double pi=std::acos(-1.);
            auto pt=[&](int j){return d.entity("joints",j).value("origin").toObject();};
            auto x=[&](int j){return pt(j).value("x").toDouble();};
            auto y=[&](int j){return pt(j).value("y").toDouble();};
            const double l3=std::hypot(x(4)-x(2),y(4)-y(2)),l4=std::hypot(x(4)-x(3),y(4)-y(3));
            double maxError=0;
            for(size_t i=0;i<r.frames.size();++i) {
                const double t=r.frames[i].seconds;
                const auto ramp=[&](double f){return .5*(1-std::cos(pi*std::clamp(f,0.,1.)));};
                const auto alpha=-32*pi/180*(ramp(t/3.)-ramp((t-3.2)/2.3));
                const double dx=x(2)-x(1),dy=y(2)-y(1);
                double ax=x(1)+dx*std::cos(alpha)-dy*std::sin(alpha);
                double ay=y(1)+dy*std::cos(alpha)+dx*std::sin(alpha);
                const double distance=std::hypot(ax-x(3),ay-y(3));
                const double gamma=std::acos(std::abs((l3*l3+l4*l4-distance*distance)/(2*l3*l4)))*180/pi;
                maxError=std::max(maxError,std::abs(gamma-m.transmissionDeg[i]));
            }
            test("C02 221 帧与独立几何解对照",r.frames.size()==221 && maxError<.001 && !m.feasible() &&
                 std::abs(m.minTransmissionDeg-48.30557)<.001 && std::abs(m.actuators[0].range-32)<.001,
                 QString("%1 帧 初始 %2 最小 %3 时刻 %4 最大误差 %5 行程 %6").arg(r.frames.size())
                 .arg(m.transmissionDeg[0],0,'f',6).arg(m.minTransmissionDeg,0,'f',6).arg(m.minTime).arg(maxError).arg(m.actuators[0].range));
            const auto* ch=channel(r,"sensors",31,"SensorValue");
            ResultChannel replay;
            bool same=ch && replayMeasurement(d,d.entity("sensors",31),r,replay,error) && replay.values.size()==m.path.size();
            double worst=0;
            if(same) for(size_t i=0;i<m.path.size();++i) worst=std::max(worst,std::max(std::abs(m.path[i].positionMm[0]-ch->values[i]),
                                                               std::abs(m.path[i].positionMm[0]-replay.values[i])));
            test("C01 随体点、变量、回放一致",same && worst<1.e-6,QString::number(worst,'g',12)+" "+error);
            test("C01 标记点首帧",std::abs(m.path.front().positionMm[0]-3862.6)<.001,QString::number(m.path.front().positionMm[0]));
            // 只替换同一帧的铰点读数，单独核对寻优评价器的数值边界。
            for(double angle:{.01,0.}) {
                auto boundary=r;
                for(auto& c:boundary.channels) {
                    if(c.sourceType!="joints" || c.variable!="Position") continue;
                    if(c.sourceId!=2 && c.sourceId!=3 && c.sourceId!=4)continue;
                    const auto idx=3*size_t(101);
                    if(c.values.size()<idx+3) continue;
                    const double radians=angle*pi/180.;
                    c.values[idx]=c.sourceId==2?10.:c.sourceId==3?-10.*std::cos(radians):0.;
                    c.values[idx+1]=c.sourceId==3?10.*std::sin(radians):0.;
                    c.values[idx+2]=0.;
                }
                auto check=req;check.minAngleDeg=angle>0.?.02:0.;check.minSigma=0.;
                StudyMetrics limit;
                const bool valid=analyzeKinematicStudy(d,boundary,check,limit,error);
                test("C02 近共线与正好共线的传动角",valid && r.frames.size()>101 && !limit.feasible() &&
                     std::abs(limit.minTransmissionDeg-angle)<1.e-10 && std::abs(limit.minTime-r.frames[101].seconds)<1.e-10,
                     QString("角度 %1° 最小奇异值 %2 ").arg(limit.minTransmissionDeg).arg(limit.minSigma)+error);
            }
        }
    }
    {
        using namespace MxMotionCore;
        RigidResult r;r.termination=ResultTermination::EndTime;r.runId="C01";
        for(int i=0;i<=90;++i) {
            RigidFrame f;f.seconds=.01*i;BodyState b;b.bodyId=1;
            const double h=i*std::acos(-1.)/360.;
            b.rotation={std::cos(h),0,0,std::sin(h)};
            f.bodies.push_back(b);r.frames.push_back(f);
        }
        PointTrack p;p.body=1;p.localMm={100,0,0};
        PathOptions opts;opts.stride=4;
        PathGeometry path;
        const auto csv=out.filePath("随体点 四分之一圆.csv"),step=out.filePath("随体点 四分之一圆.stp");
        TopoDS_Shape restored;
        bool ok=buildMotionPath(r,p,opts,path,error) && path.points.size()==24 && path.frames.back()==90 &&
            exportPathCsv(path,csv,error) && writeMotionStep(path.shape,step,error) && readMotionStep(step,restored,error);
        int edges=0;
        if(ok) for(TopExp_Explorer it(restored,TopAbs_EDGE);it.More();it.Next()) {
            BRepAdaptor_Curve curve(TopoDS::Edge(it.Current()));
            gp_Pnt a=curve.Value(curve.FirstParameter()),b=curve.Value(curve.LastParameter());
            ok=ok && curve.GetType()==GeomAbs_Circle && std::abs(curve.Circle().Radius()-100.)<1.e-6 &&
               a.Distance(gp_Pnt(100,0,0))<1.e-6 && b.Distance(gp_Pnt(0,100,0))<1.e-6;
            ++edges;
        }
        test("C01 中文 STEP 回读圆弧半径和两端",ok && edges==1,error+QString(" 弧 %1 边 %2").arg(path.arcs).arg(edges));
        p.relativeTo=1;
        test("C01 随动参考无伪轨迹",buildMotionPath(r,p,opts,path,error) && path.shape.IsNull() && path.points.size()==24,error);
    }
    {
        using namespace MxMotionCore;
        RigidResult r;r.termination=ResultTermination::EndTime;
        for(int i=0;i<=1;++i) {
            RigidFrame f;f.seconds=i;BodyState b;b.bodyId=1;
            const double h=i*std::acos(-1.)/4.;
            b.rotation={std::cos(h),0,0,std::sin(h)};
            f.bodies.push_back(b);r.frames.push_back(f);
        }
        const auto local=BRepPrimAPI_MakeBox(gp_Pnt(17,-1,-1),gp_Pnt(21,1,1)).Shape();
        SweepOptions opts;opts.body=1;opts.cellMm=2.;
        opts.obstacle=BRepPrimAPI_MakeBox(gp_Pnt(12.9,12.9,-.5),gp_Pnt(14.1,14.1,.5)).Shape();
        SweepResult swept;
        bool ok=buildMotionSweep(local,r,opts,swept,error);
        test("C04 仅中间碰撞补采",ok && swept.poses>2 && swept.intersection && swept.possible &&
             swept.witnessTime>.4 && swept.witnessTime<.6,error+swept.notes);
        if(ok) {
            const auto step=out.filePath("转动凸起 近似包络.stp");
            TopoDS_Shape restored;
            ok=writeMotionStep(swept.shape,step,error) && readMotionStep(step,restored,error);
            GProp_GProps props;
            if(ok) BRepGProp::VolumeProperties(restored,props,true);
            for(int i=0;ok && i<=90;++i) {
                const double alpha=i*std::acos(-1.)/180.;
                gp_Pnt pt(19*std::cos(alpha),19*std::sin(alpha),.1);
                bool contained=false;
                for(TopExp_Explorer ex(restored,TopAbs_SOLID);ex.More() && !contained;ex.Next()) {
                    BRepClass3d_SolidClassifier classifier(ex.Current(),pt,1.e-6);
                    contained=classifier.State()==TopAbs_IN || classifier.State()==TopAbs_ON;
                }
                ok=contained;
            }
            test("C04 回读体积及 91 个中间点包含",ok && std::abs(props.Mass()-swept.volumeMm3)<1.e-5,error);
            const auto surface=out.filePath("envelope-surface.csv"),mesh=out.filePath("envelope.stl"),positions=out.filePath("envelope-poses.csv");
            bool exported=exportSweepFile(swept,surface,SweepFile::SurfaceCsv,error) &&
                    exportSweepFile(swept,mesh,SweepFile::Stl,error) && exportSweepFile(swept,positions,SweepFile::PoseCsv,error);
            QFile scsv(surface),pcsv(positions);
            exported=exported && scsv.open(QIODevice::ReadOnly) && pcsv.open(QIODevice::ReadOnly) &&
                    scsv.readAll().count('\n')==int(2*swept.quads.size()+1) && pcsv.readAll().count('\n')==int(swept.poses+1) &&
                    QFileInfo(mesh).size()==qint64(84+100*swept.quads.size());
            test("C04 仅外部三角面和自适应姿态的 CSV、二进制 STL",exported,
                 QString("%1 个独立顶点、%2 个三角片、%3 个姿态").arg(swept.vertices.size()).arg(2*swept.quads.size()).arg(swept.poses)+error);
            const auto bytes=QFileInfo(mesh).size();
            test("C04 中断导出保护已有数据",!exportSweepFile(swept,mesh,SweepFile::Stl,error,[](int p){return p<100;}) &&
                 QFileInfo(mesh).size()==bytes,error);
            auto loop=r;loop.frames.clear();
            for(int i=0;i<=20;++i) {
                RigidFrame f;f.seconds=.05*i;
                for(int b:{1,2,3}) {
                    BodyState state;state.bodyId=b;state.rotation={1,0,0,0};
                    state.positionMm={b==3?0.:.3*std::min(i,20-i),b==1?0.:b==2?20.:40.,0};
                    f.bodies.push_back(state);
                }
                loop.frames.push_back(f);
            }
            SweepOptions combined;combined.cellMm=1;combined.maxStride=20;combined.skipStationary=true;
            const std::vector<SweepSource> sources{{1,local,"往返 A"},{2,local,"往返 B"},{3,local,"机架"}};
            SweepResult solution;
            bool valid=buildMotionSweep(sources,loop,combined,solution,error) && solution.included.size()==2 &&
                solution.skipped.size()==1 && solution.skippedFrames>0 && solution.stepBoundMm<=1.000001;
            double hi=-1;
            for(const auto& vertex:solution.vertices) hi=std::max(hi,vertex[0]);
            test("C04 组合包络折返不丢失、静止机架单列",valid && hi>=24 && solution.samples.back().seconds==1.,
                 QString("最大 X=%1 mm，合并 %2 帧，%3").arg(hi).arg(solution.skippedFrames).arg(solution.notes)+error);
            auto coincident=loop;
            for(auto& f:coincident.frames)f.bodies[1].positionMm=f.bodies[0].positionMm;
            SweepResult duplicate,solo;
            test("C04 两个重叠源的体积只计一次",
                buildMotionSweep(sources,coincident,combined,duplicate,error) &&
                buildMotionSweep(std::vector<SweepSource>{sources.front()},coincident,combined,solo,error) &&
                duplicate.volumeMm3==solo.volumeMm3 && solution.volumeMm3==2*solo.volumeMm3,error);
            combined.reference=1;combined.first=5;combined.last=14;
            test("C04 随动参考与起止帧",buildMotionSweep(std::vector<SweepSource>{{3,local,"机架"}},loop,combined,solution,error) &&
                solution.firstTime==loop.frames[5].seconds && solution.lastTime==loop.frames[14].seconds &&
                solution.reference==1 && std::abs(solution.samples.front().centerMm[0]+1.5)<1.e-9,error);
            opts.obstacle.Nullify();opts.safetyMm=4;
            SweepResult padded;
            test("C04 间隙增大扩大包络",buildMotionSweep(local,r,opts,padded,error) && padded.volumeMm3>swept.volumeMm3,error);
            test("C04 取消不留下半成品",!buildMotionSweep(local,r,opts,padded,error,[](int i){return i<20;}) && padded.shape.IsNull(),error);
        }
    }
    for(double ac:{150.,250.}) {
        RigidResult r;
        const bool ok=solve(slider(ac),r);
        test(QString("A10 动力学求解 AC=%1").arg(ac),ok,error+" "+r.diagnostics.join(" "));
        if(!ok) continue;
        auto ab=channel(r,"sensors",12,"SensorValue"), force=channel(r,"scalarForces",4,"SignedForce");
        bool valid=ab && force && r.frames.size()>10 && ab->values.size()==r.frames.size() && force->values.size()==r.frames.size();
        double worst=0;
        if(valid) for(size_t i=0;i<r.frames.size();++i) {
            const auto& frame=r.frames[i];
            worst=std::max(worst,std::abs(force->values[i]-20*std::max(0.,100.-ab->values[i])));
            for(const auto& b:frame.bodies) if(b.bodyId==1) worst=std::max(worst,std::abs(ab->values[i]-b.positionMm[0]));
        }
        const auto* pt=channel(r,"scalarForces",4,"PointI");
        const auto* forceI=channel(r,"scalarForces",4,"ForceI");
        const double fy=last(r,"scalarForces",4,"ForceI",1),y=last(r,"scalarForces",4,"PointI",1);
        test("A10 连线力落在 C 端且指向 A",pt && pt->values.size()>1 && forceI &&
                std::abs(pt->values[1]-ac)<1.e-7 && std::abs(fy+200.)<1.e-6 && y<ac && y>ac-1.,
                QString("y %1 → %2，Fy %3 N").arg(ac).arg(y).arg(fy));
        test("A10 每帧对照",valid && worst<1e-6 && std::abs(force->values.back()-200.)<1e-5,
             QString("frames=%1 AB=%2 F=%3 worst=%4").arg(r.frames.size()).arg(ab?ab->values.back():-1)
             .arg(force?force->values.back():-1).arg(worst));
    }
    {
        NativeMotionInput input;
        if(prepare(doc,input)) {
            RigidResult partial;
            SolverCallbacks stop;
            bool request=false;
            stop.progress=[&](double progress){if(progress>.35) request=true;};
            stop.stopRequested=[&]{return request;};
            const auto state=solveNativeMotion(input,partial,error,stop);
            bool ok=state==SolveStatus::Completed && partial.termination==ResultTermination::UserStopped &&
                partial.frames.size()>1 && partial.frames.size()<51 && !partial.runId.isEmpty();
            for(const auto& ch:partial.channels) ok=ok && ch.values.size()==partial.frames.size()*ch.components;
            test("B08 人工停止保留有效帧",ok,QString("%1 帧  %2").arg(partial.frames.size()).arg(error));
            RigidResult empty;
            test("B08 初始化前停止",solveNativeMotion(input,empty,error,stop)==SolveStatus::Stopped && empty.frames.empty(),error);
        } else test("B08 准备",false,error);
    }
    {
        auto model=slider();RigidResult old,next;
        bool ok=solve(model,old);
        QJsonObject sc;
        ok=ok && scenarioFromFrame(model,old,25,true,false,sc,error);
        if(ok) {
            sc["id"]=1;
            Bridge::upsertEntity(model,"scenarios",sc);
            NativeMotionInput input;
            std::unordered_map<uint32_t,MxMesh::PartMeshData> meshes;
            ok=Bridge::prepareMotionInput(window.assemblyDocument(),meshes,model,1,input,error) &&
                solveNativeMotion(input,next,error)==SolveStatus::Completed && next.complete();
        }
        const auto* length=channel(next,"sensors",12,"SensorValue");
        auto src=channel(old,"sensors",12,"SensorValue");
        test("B09 随动刚体继承位姿并重置时间",ok && length && src && !next.frames.empty() &&
             next.frames.front().seconds==0. && std::abs(length->values.front()-95)<1.e-5 &&
             std::abs(length->values.back()-85)<1.e-5 && std::abs(src->values.front()-100)<1.e-5,error);
        if(ok && length) {
            const auto& f=next.frames.front();
            double gap=0.;
            for(const auto& b:f.bodies) for(const auto& r:old.frames[25].bodies)
                if(b.bodyId==r.bodyId) for(int k=0;k<3;++k) gap=std::max(gap,std::abs(b.velocityMmS[k]-r.velocityMmS[k]));
            test("B09 自由体与驱动速度兼容",gap<1.e-4,QString("最大速度差 %1").arg(gap));
        }
    }
    {
        auto model=slider();
        test("A12 查询引用",expressionDependents(model,"sensors",12).join("").contains("AC 载荷"));
        Bridge::removeEntity(model,"sensors",12);
        test("A12 删除对象不复用旧编号",Bridge::allocateEntityId(model,"sensors")>12);
    }
    {
        // 行程到位并不意味着额外的机械锁已解除。包含普通驱动、刚性链和无法用刚性链证明的闭环。
        const auto fixed=[&](double initial) {
            auto m=sequenced(10,.5,initial);
            auto j=m.entity("joints",1);
            j["id"]=2;j["name"]="未释放的保险销";j["jointType"]="Fixed";
            Bridge::upsertEntity(m,"joints",j);
            return m;
        };
        for (const auto& analysis : {QString("Dynamic"), QString("Kinematic")})
        for(const auto& kind:QStringList{"未解除保险","保持不动","经固定支架","改用普通驱动","错轴双铰","锁住滑座","停用保险"}) {
            auto m=fixed(0.);
            auto j=m.entity("joints",2);
            auto sc=m.entity("scenarios",0);
            sc["analysisType"]=analysis;
            if(kind=="经固定支架") {
                auto frame=m.entity("bodies",0);frame["id"]=3;frame["name"]="另一固定支架";
                Bridge::upsertEntity(m,"bodies",frame);
                j["baseBodyId"]=3;
            }
            if(kind=="保持不动") {
                auto a=sc["actionSequence"].toArray();
                auto target=a[1].toObject();target["target"]=0.;a[1]=target;
                sc["actionSequence"]=a;
            }
            if(kind=="改用普通驱动") {
                sc["sequenceEnabled"]=false;
                auto d=m.entity("drives",1);d["expression"]="step(t,0.5[s],0[deg],1.5[s],30[deg])";
                Bridge::upsertEntity(m,"drives",d);
            }
            if(kind=="错轴双铰") {j["jointType"]="Revolute";j["origin"]=xyz(10,150);}
            if(kind=="锁住滑座") {j["actionBodyId"]=1;j["origin"]=xyz(100);}
            if(kind=="停用保险") j["enabled"]=false;
            Bridge::upsertEntity(m,"joints",j);
            Bridge::upsertEntity(m,"scenarios",sc);
            RigidResult r;
            bool ok=solve(m,r);
            const bool full=kind=="保持不动" || kind=="停用保险";
            const bool slide=kind=="锁住滑座";
            const size_t count=full?201:slide?1:51;
            const double t=r.frames.empty()?-1:r.frames.back().seconds;
            ok=ok && r.frames.size()==count && std::abs(t-(full?2.:slide?0.:.5))<1.e-10 &&
                r.termination==(full?ResultTermination::EndTime:ResultTermination::ConstraintConflict);
            double maxAngle=0.,finalAngle=-999.,travel=-999.;
            for(const auto& frame:r.frames) for(const auto& j:frame.joints) {
                if(j.jointId==1) {finalAngle=j.position;maxAngle=std::max(maxAngle,std::abs(j.position));}
                if(j.jointId==0) travel=j.position;
                if(j.jointId==2 && kind=="停用保险") ok=false;
            }
            if(kind=="停用保险") ok=ok && std::abs(finalAngle-30.)<1.e-4;
            else ok=ok && finalAngle!=-999. && maxAngle<1.e-6;
            ok=ok && std::abs(travel-(slide || kind=="改用普通驱动"?0.:10.))<1.e-6;
            for(const auto& channel:r.channels) if(channel.values.size()!=count*channel.components) ok=false;
            if(!full) {
                auto event=r.events.isEmpty()?QJsonObject():r.events.last().toObject();
                const int sourceId=event["sourceId"].toInt(-1);
                if(kind=="错轴双铰") {
                    // 不相容的运动学方程可在铰点闭合或驱动残差上先超过阈值。必须定位到对应方程。
                    const bool joint=event["sourceType"]=="joints" && (sourceId==1 || sourceId==2);
                    const bool drive=event["sourceType"]=="drives" && sourceId==1;
                    ok=ok && (joint || drive) && std::abs(r.attemptedTime-.51)<1.e-9 &&
                        r.diagnostics.join(" ").contains(m.entity(joint?"joints":"drives",sourceId)["name"].toString());
                }
                else ok=ok && event["sourceType"]=="joints" && sourceId==2 && r.diagnostics.join(" ").contains("未释放的保险销");
                if(kind=="未解除保险") {
                    const auto* stage=channel(r,"actions",2,"ActionState");
                    ok=ok && stage && !stage->values.empty() && stage->values.back()==4. && event["event"]=="机构锁止" &&
                        std::abs(event["target"].toDouble()-30.)<1.e-8 && std::abs(event["measured"].toDouble()-10.)<1.e-8;
                }
            }
            test("B07 B08 "+kind+" "+analysis,ok,QString("%1 帧，t=%2 s，主铰 %3°，行程 %4 mm，%5 ")
                .arg(r.frames.size()).arg(t).arg(finalAngle).arg(travel).arg(terminationText(r.termination))+error+
                (kind=="错轴双铰"?r.diagnostics.join(" ").right(161):QString()));
        }
        RigidResult rejected;
        test("B08 首帧位置驱动与保险矛盾，不提供无效初态",!solve(fixed(15.),rejected) &&
            rejected.frames.empty() && error.contains("保险销") && error.contains("15"),error);
        auto m=fixed(0.);
        auto j=m.entity("joints",1);j["enabled"]=false;
        Bridge::upsertEntity(m,"joints",j);
        NativeMotionInput in;
        test("B07 活动驱动引用已停用的目标副时指出双方",!prepare(m,in) && error.contains("主铰转角") &&
            error.contains("停用") && error.contains("主铰"),error);
        auto d=m.entity("drives",1);d["enabled"]=false;
        Bridge::upsertEntity(m,"drives",d);
        auto s=m.entity("scenarios",0);s["sequenceEnabled"]=false;
        Bridge::upsertEntity(m,"scenarios",s);
        RigidResult disabled;
        test("B07 同时停用驱动和目标副，不再装配或输出",solve(m,disabled) && disabled.complete() &&
            !channel(disabled,"drives",1,"ImposedValue") && !channel(disabled,"joints",1,"Position") &&
            m.collection("joints").size()==3,error);
    }
    {
        NativeMotionDocument gear;
        const auto file=trialData("docs/examples/measurement/landing-gear.motion.json");
        const bool opened=readNativeMotionDocument(file,gear,error);
        test("B10 起落架时序读取",opened,error);
        auto scenario=gear.entity("scenarios",0);
        const auto seq=scenario["actionSequence"].toArray();
        auto altered=[&](int index,QJsonObject edits) {
            auto sc=scenario;
            auto rows=seq;
            auto row=rows.at(index).toObject();
            for(auto key:edits.keys()) row[key]=edits[key];
            rows[index]=row;sc["actionSequence"]=rows;return sc;
        };
        auto event=[](const RigidResult& r,int id,QString what="启动"){
            for(const auto& row:r.events) {
                auto ev=row.toObject();
                if(ev["actionId"].toInt()==id && ev["event"]==what) return ev;
            }
            return QJsonObject();
        };
        const auto runGear=[&](const QString& name,QJsonObject sc,double begin,double rightValue) {
            auto copy=gear;
            Bridge::upsertEntity(copy,"scenarios",sc);
            RigidResult r;
            const bool solved=solve(copy,r);
            exportActionEvents(r.events,out.filePath("landing-gear-"+name+".csv"),error);
            const auto gearStart=event(r,4)["time"].toDouble(-1.);
            const auto time=event(r,5)["time"].toDouble(-1.);
            const auto right=event(r,3,"完成");
            auto heights=channel(r,"sensors",7,"SensorValue");
            double bottom=0.;
            if(heights && heights->components==3) for(size_t k=2;k<heights->values.size();k+=3)
                bottom=std::min(bottom,heights->values[k]);
            bool ok=solved && r.complete() && r.events.size()==16 && std::abs(gearStart-begin)<1.e-8 &&
                std::abs(time-begin-1.45)<1.e-8 && std::abs(event(r,5)["localTime"].toDouble(-1)-.45)<1.e-8 &&
                std::abs(event(r,8,"完成")["time"].toDouble(-1)-begin-3.14)<1.e-8 &&
                std::abs(right["actual"].toDouble(-1)-rightValue)<.05 && std::abs(bottom+800)<.1;
            for(int i=1;i<=8;++i) {
                auto ev=event(r,i,"完成");
                ok=ok && ev.contains("actual") && std::abs(ev["residual"].toDouble())<=ev["tolerance"].toDouble();
            }
            test("B10 起落架 "+name,ok,QString("事件 %1 放下 %2 s 收回 %3 s 锁定 %4 s 右门 %5° 轮轴最低 %6 mm ")
                .arg(r.events.size()).arg(gearStart).arg(time).arg(event(r,8,"完成")["time"].toDouble(-1))
                .arg(right["actual"].toDouble(-1)).arg(bottom)+error+r.diagnostics.join(" ").right(240));
        };
        if(opened && seq.size()==8) {
            runGear("baseline",scenario,.75,92.);
            runGear("edit-duration",altered(2,{{"duration",.52}}),.85,92.);
            runGear("edit-target",altered(2,{{"target",88.}}),.75,88.);
            auto either=altered(3,{{"join","Any"}});
            auto rows=either["actionSequence"].toArray();
            for(int i:{5,6}) {
                auto close=rows[i].toObject();
                close["afterIds"]=QJsonArray{5,i-3};
                rows[i]=close;
            }
            either["actionSequence"]=rows;
            runGear("either",either,.71,92.);
            auto k=scenario;k["analysisType"]="Kinematic";k["stepSize"]=.01;
            runGear("kinematic",k,.75,92.);
            test("B10 多前置绕行冲突",!validateActionSequence(gear,altered(5,{{"afterIds",QJsonArray{1,5}},{"join","Any"}}),error)
                 && error.contains("同一自由度"),error);
            test("B10 多前置循环",!validateActionSequence(gear,altered(3,{{"afterIds",QJsonArray{2,3,8}}}),error)
                 && error.contains("循环"),error);
            test("B10 到位公差与等待上限",!validateActionSequence(gear,altered(3,{{"settleTime",.3}}),error)
                 && error.contains("稳定时间"),error);
            test("B10 局部秒不能与力相加",!checkAcceptedCondition("tau+1N","s",gear,&error) &&
                 checkAcceptedCondition("tau+t","s",gear,&error) && !checkPhysicalInput("tau","s",gear,&error),error);
        }
    }
    {
        auto file=trialData("docs/examples/measurement/aero-panel.motion.json");
        NativeMotionDocument model;
        const bool opened=readNativeMotionDocument(file,model,error);
        test("P02 翼段测力台载入",opened,error);
        if(opened) {
            {
                auto d=model;
                auto settings=d.root["measurementView"].toObject();
                settings["watched"]=QJsonArray{"vectorForces/6/ForceI/-1","joints/0/JointReactionForce/-1",
                    "joints/0/JointReactionTorque/1","joints/0/ReactionForce/-1"};
                settings["viewportLabels"]=true;d.root["measurementView"]=settings;
                NativeMotionInput input;RigidResult r;
                SolverCallbacks cb;
                std::vector<MeasurementFrame> frames;
                cb.measurementFrame=[&](MeasurementFrame&& frame){frames.push_back(std::move(frame));};
                bool good=prepare(d,input) && solveNativeMotion(input,r,error,cb)==SolveStatus::Completed &&
                    frames.size()==r.frames.size() && frames.size()==201;
                const MxMotionUi::ReadoutGeometryIndex archive(&d,r.channels);
                double worst=0.;
                for(int i=0;good && i<int(frames.size());++i) {
                    const auto& frame=frames.at(i);
                    const MxMotionUi::ReadoutGeometryIndex live(&d,frame.readings);
                    auto compare=[&](const QString& group,int id,const QString& variable,bool arrow) {
                        const auto c=channel(r,group,id,variable);
                        const auto it=std::find_if(frame.readings.begin(),frame.readings.end(),[&](const ResultChannel& s){
                            return s.sourceType==group && s.sourceId==id && s.variable==variable;});
                        if(!c || it==frame.readings.end() || it->components!=c->components) {good=false;return; }
                        for(int k=0;k<it->components;++k)
                            worst=std::max(worst,std::abs(it->values[k]-c->values[i*c->components+k]));
                        if(!arrow)return;
                        for(int a=-1;a<(c->components==3?3:0);++a) {
                            const auto now=live.resolve(frame.poses,0,*it,a);
                            const auto after=archive.resolve(r.frames[i].bodies,i,*c,a);
                            if(!now.force || !after.force || !now.anchored || !after.anchored){good=false;break;}
                            for(int k=0;k<3;++k) {
                                worst=std::max(worst,std::abs(now.a[k]-after.a[k]));
                                worst=std::max(worst,std::abs(now.globalForceN[k]-after.globalForceN[k]));
                                if(group=="joints" && a==-1 && variable=="JointReactionForce")
                                    worst=std::max(worst,std::abs(now.globalForceN[k]+channel(r,"joints",0,"ReactionForce")->values[3*i+k]));
                            }
                        }
                    };
                    compare("joints",0,"ReactionForce",true);
                    compare("joints",0,"JointReactionForce",true);
                    compare("joints",0,"JointReactionTorque",false);
                    compare("vectorForces",6,"ForceI",true);
                    compare("sensors",1,"SensorValue",true);
                    compare("sensors",2,"SensorValue",true);
                }
                test("A14 求解中与回放的局部反力、作用点、反力矩、升阻力和全局矢量",
                     good && worst<1.e-7,QString("%1 帧，最大差 %2 ").arg(frames.size()).arg(worst,0,'g',10)+error);
            }
            for(const double speed:{40.,20.,-40.}) {
                auto d=model;
                auto load=d.entity("vectorForces",6);
                auto cfg=load["aerodynamics"].toObject();
                cfg["windMS"]=xyz(speed,0,0);
                load["aerodynamics"]=cfg;
                Bridge::upsertEntity(d,"vectorForces",load);
                RigidResult r;
                const bool solved=solve(d,r);
                auto first=[&](QString key) {
                    auto f=channel(r,"vectorForces",6,key);
                    return f && !f->values.empty()?f->values.front():-1.e12;
                };
                const double ratio=speed*speed/1600.;
                const auto* force=channel(r,"vectorForces",6,"ForceI");
                const auto* sensor=channel(r,"sensors",1,"SensorValue");
                // 铰链局部 Z 是全局 Y。此处比较全局 Z 向，基本体端受力与加载方向一致。
                const auto* reaction=channel(r,"joints",0,"ReactionForce");
                const bool valid=solved && r.complete() && r.frames.size()==201 && force && sensor && reaction &&
                    std::abs(first("DynamicPressure")-980.*ratio)<1.e-7 && std::abs(first("Lift")-52.92*ratio)<1.e-7 &&
                    std::abs(first("Drag")-3.528*ratio)<1.e-7 && std::abs(first("My")-2116.8*ratio)<1.e-7 &&
                    std::abs(sensor->values.front()-first("Lift"))<1.e-7 &&
                    std::abs(reaction->values.at(5)-first("Lift"))<1.e-5 &&
                    std::abs(force->values.at(0)-std::copysign(first("Drag"),speed))<1.e-7 &&
                    std::abs(last(r,"vectorForces",6,"Incidence")-std::copysign(12.,speed))<.001 &&
                    std::abs(last(r,"vectorForces",6,"Lift")-ratio*(speed>0?105.84:-51.744))<.002;
                test("P02 气动系数、支承反力和攻角 "+QString::number(speed),valid,
                     QString("%1 帧，动压 %2 Pa，升力 %3 N，阻力 %4 N，力矩 %5 N·mm，末角 %6° 升力 %7 N，反力 %8 N ")
                     .arg(r.frames.size()).arg(first("DynamicPressure")).arg(first("Lift")).arg(first("Drag")).arg(first("My"))
                     .arg(last(r,"vectorForces",6,"Incidence")).arg(last(r,"vectorForces",6,"Lift"))
                     .arg(reaction && reaction->values.size()>5?reaction->values.at(5):-1)+error+r.diagnostics.join(" ").right(170));
                if(valid && speed==40.) {
                    QFile csv(out.filePath("aero-panel.csv"));csv.open(QIODevice::WriteOnly);
                    QTextStream stream(&csv);stream.setRealNumberPrecision(14);
                    stream<<"t[s],V[m/s],q[Pa],alpha[deg],L[N],D[N],Fx[N],Fz[N],My[N*mm]\n";
                    for(size_t i=0;i<r.frames.size();++i) {
                        stream<<r.frames[i].seconds;
                        for(auto name:{"AirSpeed","DynamicPressure","Incidence","Lift","Drag","Fx","Fz","My"})
                            stream<<','<<channel(r,"vectorForces",6,name)->values.at(i);
                        stream<<'\n';
                    }
                }
            }
            auto o=model.entity("vectorForces",6);
            auto a=o["aerodynamics"].toObject();
            a.remove("polar");a["cl"]=.5;a["cd"]=.12;a["windScale"]="step(t,0s,0,1s,1)";
            o["aerodynamics"]=a;
            try {
                auto law=aerodynamicDefinition(model,o,true).law;
                MxPluginSdk::BodyLoadFrame frame;
                frame.initialCenterMm=frame.centerMm={90,0,0};
                frame.velocityMmS={10000,0,0};
                frame.omegaRadS={0,0,10};
                frame.seconds=.5;
                MxPluginSdk::BodyLoadResult result;
                const bool ok=law->evaluate(frame,result,error);
                test("P02 作用点速度含随体角速度与阵风",ok && std::abs(result.outputs[0]-std::hypot(10.,.4))<1.e-10 &&
                     std::abs(result.outputs[1]-.5*1.225*(100.+.16))<1.e-9,error);
                frame.omegaRadS={};frame.velocityMmS={20000,0,0};
                test("P02 同速时升阻力均为零",law->evaluate(frame,result,error) && result.outputs[7]==0.,error);
                a["windScale"]="1m/s";o["aerodynamics"]=a;
                test("P02 来流倍率量纲检查",aerodynamicIssue(model,o).contains("无量纲"));
                a["windScale"]="1";a["cd"]=-.01;o["aerodynamics"]=a;
                test("P02 拒绝负阻力系数",aerodynamicIssue(model,o).contains("负"));
                a["polar"]=QJsonArray{QJsonArray{-2.,.1,.01},QJsonArray{4.,.4,.08}};
                o["aerodynamics"]=a;Bridge::upsertEntity(model,"vectorForces",o);
                RigidResult r;const bool solved=solve(model,r);
                test("P02 攻角越界保留已完成时程",solved && !r.complete() && !r.frames.empty() && r.frames.back().seconds<.9 &&
                     r.diagnostics.join(" ").contains("攻角"),error+r.diagnostics.join(" ").right(210));
            } catch(const std::exception& ex) {test("P02 拟定常载荷",false,QString::fromUtf8(ex.what()));}
        }
    }
    {
        NativeMotionDocument d;
        bool opened=readNativeMotionDocument(trialData("docs/examples/measurement/cylinder-direction.motion.json"),d,error);
        RigidResult r;
        const bool solved=opened && solve(d,r);
        {
            NativeMotionInput in;
            auto copy=d;
            auto entry=d.entity("electroImports",1);
            auto pkg=entry.value("oneDimPackage").toObject();
            pkg["autoSyncToSolver"]=true;
            auto params=pkg["parameters"].toArray();
            auto set=[&](int i,QString field,QString val) {
                auto p=params.at(i).toObject();p[field]=val;params[i]=p;
                pkg["parameters"]=params;entry["oneDimPackage"]=pkg;
                Bridge::upsertEntity(copy,"electroImports",entry);
            };
            if(params.size()==6) {
                test("H02 缸径自动匹配排除重名、多义、占用及量纲冲突",checkParameterMatching(d));
                {
                namespace Deck=MxMotionUi::ParameterDeck;
                QString exchangeError;
                const bool exchangeOk=checkParameterFiles(out,[&](const QString& file,QJsonObject& data,QString& err){
                    const auto target=out.filePath("ports-exchange.json");
                    return Deck::readFile(file,data,err) && Deck::writeFile(target,data,err);
                },exchangeError);
                test("H02 过滤内部状态与计算量，保留端口、显式解绑及同步开关",exchangeOk,exchangeError);
                auto xmlData=pkg;
                xmlData["modelName"]="验证 & 液压缸";
                auto xmlParams=params;
                auto first=xmlParams.at(0).toObject();
                first["currentValue"]="40 mm";
                first["minValue"]="30 mm";first["maxValue"]="0.05";
                first["description"]="缸径 < 60 mm & 标记 \"A\"";
                xmlParams[0]=first;xmlData["parameters"]=xmlParams;
                xmlData["inputPorts"]=QJsonArray{QJsonObject{{"name","指令"},{"unit","%"}}};
                xmlData["outputPorts"]=QJsonArray{QJsonObject{{"name","行程"},{"unit","m"}}};
                QJsonObject round;
                const auto card=out.filePath("parameter-21.xml");
                QString why;
                bool xmlOk=Deck::writeFile(card,xmlData,why) && Deck::readFile(card,round,why);
                auto restored=round.value("parameters").toArray();
                xmlOk=xmlOk && restored.size()==6 && round.value("modelName")==xmlData.value("modelName")
                    && round.value("inputPorts").toArray().at(0).toObject()["unit"]=="%"
                    && round.value("outputPorts").toArray().at(0).toObject()["unit"]=="m";
                if (xmlOk) {
                    for(int i=0;i<6;++i) {
                        auto row=restored.at(i).toObject();
                        xmlOk=xmlOk && row["unit"]==params.at(i).toObject()["unit"] &&
                            row.value("targetBinding").toString().isEmpty() && row["name"]==params.at(i).toObject()["name"];
                        row["targetBinding"]=params.at(i).toObject()["targetBinding"];
                        restored[i]=row;
                    }
                    auto saved=restored.at(0).toObject();
                    xmlOk=xmlOk && saved["description"]==first["description"] &&
                        std::abs(saved["minValue"].toString().toDouble()-.03)<1.e-11 &&
                        std::abs(saved["maxValue"].toString().toDouble()-.05)<1.e-11;
                    auto document=d;round["parameters"]=restored;round["autoSyncToSolver"]=true;
                    int n=0;
                    xmlOk=xmlOk && applyParameterImports(document,QJsonArray{QJsonObject{{"oneDimPackage",round}}},why,&n) && n==6;
                    const auto result=document.entity("hydraulicCylinders",1);
                    xmlOk=xmlOk && std::abs(result["pistonDiameter"].toDouble()-40.)<1.e-10 &&
                        std::abs(result["rodDiameter"].toDouble()-18.)<1.e-10 && std::abs(result["initialStroke"].toDouble()-80.)<1.e-10 &&
                        std::abs(result["viscousFriction"].toDouble()-1.25)<1.e-10 &&
                        std::abs(result["initialPressureA"].toDouble()-.7975)<1.e-10 &&
                        std::abs(result["ratedFlowLpm"].toDouble()-12.)<1.e-10;
                }
                test("H02 机电液参数 XML 往返、转义、端口、源单位及六个目标值",xmlOk,why);
                auto invalid=restored.at(0).toObject();
                invalid["maxValue"]="45 N";
                if(!restored.isEmpty())restored[0]=invalid;round["parameters"]=restored;round["autoSyncToSolver"]=true;
                auto protectedDoc=d;
                bool rejected=!applyParameterImports(protectedDoc,QJsonArray{QJsonObject{{"oneDimPackage",round}}},why) &&
                    protectedDoc.root==d.root && why.contains("上限") && !Deck::writeFile(card,round,why);
                QJsonObject retained;
                test("H02 错误范围不改模型及已保存的 XML",rejected && Deck::readFile(card,retained,why) &&
                    retained.value("parameters").toArray().size()==6,why);
                }
                set(0,"currentValue","0.048");set(1,"currentValue","1000 kPa");
                const bool ok=prepare(copy,in);
                auto cylinder=in.document.entity("hydraulicCylinders",1);
                test("H02 一维参数按源单位应用到求解副本",ok && cylinder["pistonDiameter"].toDouble()==48. &&
                    std::abs(cylinder["initialPressureA"].toDouble()-1.)<1.e-10 &&
                    std::abs(cylinder["ratedFlowLpm"].toDouble()-12.)<1.e-10 &&
                    std::abs(cylinder["viscousFriction"].toDouble()-1.25)<1.e-10 &&
                    copy.entity("hydraulicCylinders",1)["pistonDiameter"].toDouble()==40.,
                    error+QString("  %1 mm %2 MPa %3 L/min %4 N·s/mm").arg(cylinder["pistonDiameter"].toDouble())
                        .arg(cylinder["initialPressureA"].toDouble()).arg(cylinder["ratedFlowLpm"].toDouble()).arg(cylinder["viscousFriction"].toDouble()));
                set(2,"unit","N·m");
                auto orig=copy.root;
                test("H02 量纲不符整批拒绝且定位",!applyParameterImports(copy,copy.collection("electroImports"),error)
                    && orig==copy.root && !prepare(copy,in) && error.contains("额定流量") && error.contains("L/min"),error);
                set(2,"unit","m³/s");
                pkg["autoSyncToSolver"]=false;set(2,"currentValue","错值");
                test("H02 取消求解覆盖",prepare(copy,in) && in.document.entity("hydraulicCylinders",1)["pistonDiameter"].toDouble()==40.,error);
                pkg["autoSyncToSolver"]=true;set(2,"currentValue","0.0002");
                set(4,"targetBinding","hydraulicCylinders:1:pistonDiameter");
                test("H02 同一目标重复绑定",!prepare(copy,in) && error.contains("同时写入"),error);
                set(4,"targetBinding","hydraulicCylinders:1:rodDiameter");
                pkg["parameterOverrides"]=QJsonObject{{"缸径",.05}};set(4,"currentValue","1.8");
                test("H02 覆盖值优先且仍按源单位",prepare(copy,in) && in.document.entity("hydraulicCylinders",1)["pistonDiameter"].toDouble()==50.,error);
            } else test("H02 完整参数卡",false);
            QJsonObject port{{"name","rod"},{"unit","m"},{"binding","sensors:10:Value"},{"scale",-2.0},{"offset",4.}};
            const bool outOk=convertPlantPort(d,port,false,error);
            test("H02 输出 mm 到 m，负缩放和偏移独立",outOk && port["effectiveScale"].toDouble()==-.002 && port["offset"]==4.,error);
            port["unit"]="N";test("H02 位移和力不可互换",!convertPlantPort(d,port,false,error) && error.contains("mm"),error);
            auto angular=d;
            Bridge::upsertEntity(angular,"drives",QJsonObject{{"id",1},{"controlMode","Velocity"},{"motionType","Rotation"}});
            port=QJsonObject{{"name","input"},{"unit","rpm"},{"binding","drives:1:Command"}};
            test("H02 旋转输入 rpm 到 °/s",convertPlantPort(angular,port,true,error) &&
                  std::abs(port["effectiveScale"].toDouble()-6.)<1.e-10,error);
            port["unit"]="m/s";
            test("H02 转速与平动速度分开",!convertPlantPort(angular,port,true,error),error);
        }
        auto hydraulic=[&](int id,QString key){return channel(r,"hydraulicCylinders",id,key);};
        const auto* q1=hydraulic(1,"AxisDisplacement"),*q2=hydraulic(2,"AxisDisplacement");
        const auto* v1=hydraulic(1,"AxisVelocity"),*v2=hydraulic(2,"AxisVelocity");
        const auto* f1=hydraulic(1,"AxisForce"),*f2=hydraulic(2,"AxisForce");
        const auto* s1=hydraulic(1,"StrokeChange"),*s2=hydraulic(2,"StrokeChange");
        const auto* j1=channel(r,"joints",1,"Coordinate"),*j2=channel(r,"joints",2,"Coordinate");
        const auto* m2=channel(r,"sensors",20,"SensorValue");
        bool ok=solved && r.complete() && q1 && q2 && v1 && v2 && f1 && f2 && s1 && s2 && j1 && j2 && m2;
        double maxTravel=0.,minV=0.,maxV=0.,ePos=0.,eVel=0.,eForce=0.;
        if(ok) {
            QFile csv(out.filePath("cylinder-direction.csv"));csv.open(QIODevice::WriteOnly);
            QTextStream stream(&csv);stream.setRealNumberPrecision(15);
            stream<<"t[s],rod1[mm],rod2[mm],axis1[mm],axis2[mm],vel1[mm/s],vel2[mm/s],effort1[N],effort2[N],pA1[MPa],pB1[MPa]\n";
            for(size_t i=0;i<r.frames.size();++i) {
                minV=std::min(minV,v1->values[i]);maxV=std::max(maxV,v1->values[i]);
                maxTravel=std::max(maxTravel,s1->values[i]);
                ePos=std::max({ePos,std::abs(q1->values[i]-j1->values[i]),std::abs(q2->values[i]-j2->values[i]),
                    std::abs(m2->values[i]-q2->values[i]),std::abs(q1->values[i]+q2->values[i]),
                    std::abs(s1->values[i]-s2->values[i]),std::abs(s1->values[i]-q1->values[i])});
                eVel=std::max(eVel,std::abs(v1->values[i]+v2->values[i]));
                eForce=std::max(eForce,std::abs(f1->values[i]+f2->values[i]));
                stream<<r.frames[i].seconds;
                for(auto* c:{s1,s2,q1,q2,v1,v2,f1,f2,hydraulic(1,"PressureA"),hydraulic(1,"PressureB")}) stream<<','<<c->values[i];
                stream<<'\n';
            }
        }
        test("H01 双缸正反安装位移、推力、伸缩全程",ok && r.frames.size()==361 && maxTravel>1. && minV< -1. && maxV>1. &&
             ePos<1.e-6 && eVel<1.e-5 && eForce<1.e-4,
             QString("帧 %1 最大伸出 %2 速度 %3 / %4 误差 %5 mm %6 mm/s %7 N ").arg(r.frames.size()).arg(maxTravel)
             .arg(minV).arg(maxV).arg(ePos).arg(eVel).arg(eForce)+error+r.diagnostics.join(" ").right(160));
        if(ok) {
            NativeMotionDocument byPoints=d;
            auto row=byPoints.entity("hydraulicCylinders",2);
            row["mountMode"]="Points";row["localI"]=xyz(-120,68);row["localJ"]=xyz(120,68);
            row["bodyIId"]=2;row["bodyJId"]=0;
            Bridge::upsertEntity(byPoints,"hydraulicCylinders",row);
            for(int key:{20,22,23}) Bridge::removeEntity(byPoints,"sensors",key);
            RigidResult points;
            bool run=solve(byPoints,points);
            const auto* change=channel(points,"hydraulicCylinders",2,"StrokeChange");
            double diff=0.;
            if(change && change->values.size()==s2->values.size())
                for(size_t i=0;i<s2->values.size();++i) diff=std::max(diff,std::abs(s2->values[i]-change->values[i]));
            else run=false;
            test("H01 缸底至杆端两点安装和反装关节一致",run && diff<1.e-6 &&
                 !channel(points,"hydraulicCylinders",2,"AxisDisplacement"),QString("最大行程差 %1 mm ").arg(diff)+error);
        }
    }
    auto checkSequence=[&](QString key,double travel,double duration,double start,bool relative,double dt) {
        const auto d=sequenced(travel,duration,start,relative,dt);
        RigidResult result;
        const bool solved=solve(d,result);
        auto* angle=channel(result,"drives",1,"ImposedValue");
        auto* position=channel(result,"sensors",12,"SensorValue");
        bool valid=solved && angle && position && !result.frames.empty();
        double worst=0,trigger=-1,end=-1;
        int starts=0;
        for(const auto& v:result.events) {
            const auto ev=v.toObject();
            if(ev.value("actionId").toInt()!=2) continue;
            if(ev.value("event")=="启动") {trigger=ev.value("time").toDouble();++starts;}
            if(ev.value("event")=="完成") end=ev.value("time").toDouble();
        }
        const bool timeout=travel<10;
        if(valid) {
            for(size_t f=0;f<result.frames.size();++f) {
                const auto& frame=result.frames[f];
                if(timeout || frame.seconds<=duration+1.e-9) worst=std::max(worst,std::abs(angle->values[f]-start));
                for(const auto& j:frame.joints) if(j.jointId==1)
                    worst=std::max(worst,std::abs(j.position-angle->values[f]));
            }
            valid=worst<1.e-4 && position->components==3 && std::abs(position->values.at((result.frames.size()-1)*3)-travel)<1.e-5;
            if(timeout) valid=valid && starts==0 && result.termination==ResultTermination::SequenceTimeout &&
                std::abs(result.frames.back().seconds-.8)<1.e-9;
            else valid=valid && starts==1 && result.complete() && std::abs(trigger-duration)<1.e-8 &&
                std::abs(end-duration-1.)<1.e-8 && std::abs(angle->values.back()-(relative?start+30.:30.))<1.e-6;
        }
        test(key,valid,QString("t0=%1 end=%2 angle=%3 x=%4 worst=%5 %6 %7").arg(trigger).arg(end)
            .arg(angle?angle->values.back():-1).arg(position?position->values.at((result.frames.size()-1)*3):-1).arg(worst)
            .arg(error,result.diagnostics.isEmpty()?QString():result.diagnostics.last()));
    };
    checkSequence("B01 到位触发",10,.5,15,true,.01);
    checkSequence("B02 改变退锁时长",10,.7,15,true,.01);
    checkSequence("B03 行程不足超时",8,.5,15,true,.01);
    checkSequence("B04 同刻到位优先",10,.8,15,true,.01);
    checkSequence("B05 增量行程",10,.5,20,true,.015);
    checkSequence("B05 绝对终值",10,.5,20,false,.015);
    checkSequence("B06 时间轴不能整除",10,.5,15,true,.017);
    {
        const auto s=sequenced(10,.5);
        auto sc=s.entity("scenarios",0);auto actions=sc.value("actionSequence").toArray();
        auto first=actions[0].toObject(),second=actions[1].toObject();
        first["afterId"]=2;second["afterId"]=1;
        sc["actionSequence"]=QJsonArray{first,second};
        test("B07 环形依赖",!validateActionSequence(s,sc,error) && error.contains("循环"),error);
        first.remove("afterId");second.remove("afterId");second["driveId"]=0;
        sc["actionSequence"]=QJsonArray{first,second};
        test("B07 同一驱动冲突",!validateActionSequence(s,sc,error) && error.contains("自由度"),error);
        auto pid=s;
        Bridge::upsertEntity(pid,"controllers",{{"id",4},{"enabled",true},{"name","控制器接管试验"},{"targetDriveId",0}});
        test("B07 控制器与时序争用",!validateActionSequence(pid,s.entity("scenarios",0),error)
            && error.contains("控制器接管试验"),error);
        auto conflict=s;
        second["driveId"]=1; second["expectedStart"]=21.;
        sc["actionSequence"]=QJsonArray{first,second};
        Bridge::upsertEntity(conflict,"scenarios",sc);
        RigidResult partial;
        const bool interrupted=solve(conflict,partial);
        bool marked=false;
        for(const auto& event:partial.events) if(event.toObject()["event"]=="起点冲突") marked=true;
        test("B05 起点冲突不跳角度，保留已接受状态",interrupted && !partial.complete() && marked &&
            !partial.frames.empty() && std::abs(last(partial,"drives",1,"ImposedValue")-15)<1.e-7,
            QString("已保留 %1 帧 ").arg(partial.frames.size())+error+partial.diagnostics.join(" ").right(130));
    }
    {
        auto duplicate=slider();
        auto second=duplicate.entity("joints",0);
        second["id"]=3;second["name"]="平行重复导轨";
        Bridge::upsertEntity(duplicate,"joints",second);
        const auto report=diagnoseNativeMotion(duplicate,0,[&](int,NativeMotionInput& in,QString& message) {
            const bool prepared=prepare(duplicate,in);
            message=error;
            return prepared;
        });
        const auto flagged=std::any_of(report.items.begin(),report.items.end(),[](const MotionDiagnosticItem& item) {
            return item.severity==MotionDiagnosticItem::Severity::Warning && item.message.contains("反力");
        });
        test("A09 双重导轨反力静不定警示",report.hasJacobianAnalysis && report.redundantEquations>0 && flagged,
             QString("方程 %1 秩 %2 冗余 %3 ").arg(report.constraintEquations).arg(report.jacobianRank).arg(report.redundantEquations)+error);

    }
    {
        auto make=[&](bool cross,bool formula){
            auto d=sequenced(10,.5,15,true,.017);
            auto sc=d.entity("scenarios",0);auto actions=sc.value("actionSequence").toArray();
            auto row=actions.at(1).toObject();
            row["crossing"]=cross;row["threshold"]=0.;
            if(formula) {
                row["trigger"]="Formula";row["condition"]="S12_X * 2[N/mm]";row["conditionUnit"]="N";row["threshold"]=20.;
                row["dwell"]=.03;row["hysteresis"]=.2;
            }
            actions[1]=row;sc["actionSequence"]=actions;
            Bridge::upsertEntity(d,"scenarios",sc);
            return d;
        };
        for(bool cross:{true,false}) {
            RigidResult r;
            const auto success=solve(make(cross,false),r);
            bool immediate=false;
            for(const auto& e:r.events) if(e.toObject()["actionId"].toInt()==2 && e.toObject()["event"]=="启动" && e.toObject()["time"].toDouble()==0) immediate=true;
            test(QString("B04 初始满足与跨越 %1").arg(cross),success && immediate!=cross && r.complete()!=cross,error);
        }
        RigidResult r;
        bool success=solve(make(false,true),r);
        double begin=-1;
        for(const auto& e:r.events) if(e.toObject()["actionId"].toInt()==2 && e.toObject()["event"]=="启动") begin=e.toObject()["time"].toDouble();
        test("B06 表达式和持续判据",success && r.complete() && std::abs(begin-.53)<1.e-8,error+" "+QString::number(begin));
        for(bool validRange:{true,false}) {
            auto delayed=make(false,true);
            auto s=delayed.entity("scenarios",0);
            s["eventSampleStep"]=.005;
            auto actions=s["actionSequence"].toArray();
            auto row=actions[1].toObject();
            row["afterId"]=1;row["start"]=.003;
            row["condition"]=validRange?"table_strict(t,[s],[N],0.503,19,0.508,20,0.6,22)":
                "table_strict(t,[s],[N],0.503,19,0.509,19.1)";
            actions[1]=row;s["actionSequence"]=actions;
            Bridge::upsertEntity(delayed,"scenarios",s);
            RigidResult trial;
            bool ok=solve(delayed,trial);
            double eventTime=-1.;
            for(const auto& v:trial.events) {
                const auto event=v.toObject();
                if(event["actionId"]==2 && event["event"]==(validRange?"启动":"条件无效")) eventTime=event["time"].toDouble();
            }
            ok=ok && trial.complete()==validRange && std::abs(eventTime-(validRange?.538:.51))<1.e-9;
            if(!validRange) ok=ok && !trial.frames.empty() && std::abs(trial.frames.back().seconds-.51)<1.e-8 &&
                !trial.events.last().toObject().contains("measured") && trial.diagnostics.join(" ").contains("主铰展开");
            test("B06 前序后 3 ms 生效的条件曲线",ok,QString("有效范围 %1，事件时刻 %2 s ").arg(validRange).arg(eventTime)+error+trial.diagnostics.join(" ").right(110));
        }
        // 先到位 10 ms 随后跌出回差带，第二次到位仅在回差带内抖动。
        for (const auto& analysis : {QString("Dynamic"), QString("Kinematic")}) for (double dt:{.017,.013,.004}) {
            auto jitter=make(false,true);
            auto s=jitter.entity("scenarios",0);
            s["eventSampleStep"]=.005;s["stepSize"]=dt;s["analysisType"]=analysis;
            auto actions=s.value("actionSequence").toArray();
            auto row=actions[1].toObject();
            row["condition"]="table_hold(t,[s],[N],0,18,0.40,20,0.41,20,0.415,19,0.44,19,0.45,20,0.46,19.9,0.47,20,1,22)";
            actions[1]=row;s["actionSequence"]=actions;
            Bridge::upsertEntity(jitter,"scenarios",s);
            RigidResult noisy;
            const bool valid=solve(jitter,noisy);
            int times=0;double actual=-1.;
            for(const auto& entry:noisy.events) {
                const auto event=entry.toObject();
                if(event["actionId"]==2 && event["event"]=="启动") {++times;actual=event["time"].toDouble();}
            }
            bool intact=true;
            auto has=[&](double t) {
                return std::any_of(noisy.frames.begin(),noisy.frames.end(),[&](const auto& f){return std::abs(f.seconds-t)<1.e-9;});
            };
            for(int i=0;i<=96;++i) intact= intact && has(i*.005);
            for(int i=0;i*dt<=2.;++i) intact= intact && has(i*dt);
            for(size_t i=1;i<noisy.frames.size();++i)
                intact=intact && noisy.frames[i].seconds>noisy.frames[i-1].seconds+1.e-9;
            test("B06 阈值抖动、回差和连续满足时长",valid && noisy.complete() && intact && has(.5) && has(1.48) &&
                 times==1 && std::abs(actual-.48)<1.e-8,
                 QString("%1 %2 ms 触发 %3 次，t=%4 s 原步长与补采网格齐全 %5 ").arg(analysis).arg(1000*dt).arg(times).arg(actual).arg(intact)+error);
        }
    }
    auto* wb=window.motionWorkbench();
    if(!wb) return 2;
    {
        auto loop=slider();
        Bridge::removeEntity(loop,"scalarForces",4);
        Bridge::removeEntity(loop,"bodies",2);
        auto drive=loop.entity("drives",0);
        drive["name"]="直线力驱动";
        drive["controlMode"]="Force";drive["expression"]="0";
        Bridge::upsertEntity(loop,"drives",drive);
        auto sc=loop.entity("scenarios",0);
        sc["name"]="闭环行程跟踪";
        Bridge::upsertEntity(loop,"scenarios",sc);
        QJsonObject signal{{"id",13},{"enabled",true},{"name","实际伸长量"},{"sensorType","Expression"},
             {"variable","Expression"},{"expression","S12-100[mm]"},{"outputUnit","mm"}};
        Bridge::upsertEntity(loop,"sensors",signal);
        QJsonObject target{{"id",1},{"enabled",true},{"name","目标行程"},{"inputType","Expression"},
            {"expression","0.001[m]+0.02[m/s]*t"},{"timeStart",0.},{"timeEnd",.06},{"outputUnit","m"}};
        Bridge::upsertEntity(loop,"controlInputs",target);
        Bridge::upsertEntity(loop,"controllers",{{"id",1},{"enabled",true},{"name","行程控制"},{"controllerType","PID"},
            {"targetDriveId",0},{"targetInputId",1},{"feedbackSource","Sensor"},{"feedbackSensorId",13},
            {"feedbackType","Position"},{"feedbackSign",1.},{"kp",.2},{"ki",0.},{"kd",0.},{"outputLimit",10.}});
        wb->applyMotionDocumentDirect(loop);
        wb->openControlInputEditorPanel(1);
        QApplication::processEvents();
        auto* page=window.mainWidget();
        auto* selector=page?page->findChild<QComboBox*>("mxControlInputType"):nullptr;
        auto* unit=page?page->findChild<QComboBox*>("mxControlInputUnit"):nullptr;
        auto* editor=page?page->findChild<MxUi::MxExprBuilderWidget*>("mxControlTargetFunction"):nullptr;
        bool ready=selector && selector->currentData()=="Expression" && unit && unit->currentText()=="m" && editor && editor->isValidSyntax();
        if(ready) {
            editor->applyEditedExpression("0.001[m] + 0.02[m/s]*t");
            QApplication::processEvents();
            page->grab().save(out.filePath("pid-command.png"));
            const auto fits=[page](QWidget* field) {
                const int left=field->mapTo(page,QPoint()).x();
                return left>=0 && field->width()>0 && left+field->width()<=page->width();
            };
            test("PID 目标公式适配窄属性栏",fits(unit) && fits(editor),
                QString("面板 %1，公式宽 %2").arg(page->width()).arg(editor->width()));
            const auto row=wb->motionDocument().entity("controlInputs",1);
            ready=row["inputType"]=="Expression" && row["expression"]=="0.001[m] + 0.02[m/s]*t" && !row.contains("curvePoints");
        }
        test("PID 控制输入保留原公式",ready);
        auto typedCurve=loop;
        auto* table=page?page->findChild<QTableWidget*>("mxControlCurveTable"):nullptr;
        auto* curveUnit=page?page->findChild<QComboBox*>("mxControlCurveUnit"):nullptr;
        bool reviewed=false;
        if(selector && table && curveUnit) {
            selector->setCurrentIndex(selector->findData("CustomCurve"));
            curveUnit->setCurrentText("m");
            QApplication::processEvents();
            const auto initial=wb->motionDocument().entity("controlInputs",1);
            const auto initialRows=table->rowCount();
            const auto initialValue=table->item(0,1)->text();
            bool safe=true;
            for(const auto& bad:QStringList{"0,0\n0.01,,4\n0.02,1","0,6\n2,4\n2,3","0,4\n2,5\n1,6","0,0\n4,","0,0\n1,abc"}) {
                safe&=MxMotionExt::importCurveText(table,bad,true,error)==0 && error.contains("行") &&
                    table->rowCount()==initialRows && table->item(0,1)->text()==initialValue;
            }
            test("A11 导入缺列、多列、重复与逆序时原表不动",safe,error);
            auto confirmCurve=[&](const QString& text,int mode) {
                bool examined=false;
                guard.stop();
                QTimer visit;
                visit.setSingleShot(true);
                QObject::connect(&visit,&QTimer::timeout,&window,[&] {
                    auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(!d || d->objectName()!="mxCurveImportReview") return;
                    auto* button=d->findChild<QPushButton*>("mxCurveApply");
                    auto* x=d->findChild<QLineEdit*>("mxCurveUnit0");
                    auto* y=d->findChild<QLineEdit*>("mxCurveUnit1");
                    if(mode==0) examined=button && !button->isEnabled();
                    if(mode==1 && button && !button->isEnabled() && x && y) {
                        x->setText("ms");y->setText("cm");
                        examined=button->isEnabled();
                    }
                    if(mode==2) {
                        examined=button && button->isEnabled() && x && x->isReadOnly() && y && y->isReadOnly();
                        d->grab().save(out.filePath("curve-import.png"));
                        if(examined) {button->click();return;}
                    }
                    d->reject();
                });
                visit.start(90);
                guard.start(3000);
                const int n=MxMotionExt::importCurveText(table,text,true,error);
                visit.stop();
                guard.start(350);
                return examined && (mode==2?n==3:n==0);
            };
            const QString samples="0,0.1\n30,0.16\n60,0.22";
            const bool mismatch=confirmCurve("时间[ms],位移[N]\n"+samples,0);
            const bool cancel=confirmCurve(samples,1);
            test("A11 不相容单位阻止写入、未注明单位须填入、取消保留原表",mismatch && cancel &&
                table->item(0,1)->text()==initialValue && wb->motionDocument().entity("controlInputs",1)==initial);
            reviewed=confirmCurve("时间[ms],行程[cm]\n"+samples,2);
            if(reviewed) {
                // 模拟导入工具成功后触发一次提交，并检查混合单位手输与撤销无效编辑。
                table->item(2,1)->setText("2.2 mm");
                QApplication::processEvents();
                page->grab().save(out.filePath("pid-table.png"));
                const auto saved=wb->motionDocument().entity("controlInputs",1);
                const auto points=saved.value("curvePoints").toArray();
                reviewed=saved.value("outputUnit")=="m" && points.size()==3 &&
                    std::abs(points.at(1).toArray().at(0).toDouble()-.03)<1.e-14 &&
                    std::abs(points.at(2).toArray().at(1).toDouble()-.0022)<1.e-14;
                typedCurve=wb->motionDocument();
                const auto path=out.filePath("pid-curve.csv");
                const bool exported=MxMotionExt::saveCurveText(table,path,error);
                QFile csv(path);
                test("A11 CSV 导出带目标单位与完整精度",exported && csv.open(QIODevice::ReadOnly)
                    && csv.readLine().contains("[s]") && csv.readAll().contains("0.0022"),error);
                csv.close();
                table->item(1,0)->setText("80ms");
                QApplication::processEvents();
                auto* warn=page->findChild<QLabel*>("mxCurveTableIssue");
                test("A11 手输逆序阻止写入，不静默排序",warn && !warn->isHidden() &&
                    warn->text().contains("逆序") && saved==wb->motionDocument().entity("controlInputs",1) &&
                    !MxMotionExt::saveCurveText(table,path,error) && csv.open(QIODevice::ReadOnly) && csv.readAll().contains("0.0022"),error);
                table->item(1,0)->setText("30ms");
                selector->setCurrentIndex(selector->findData("Expression"));
            }
        }
        test("A11 复核两列单位，ms 和 cm 导入 s 和 m",reviewed,reviewed?QString():error);
        window.unEditInfoWindow();
        wb->openControllerEditorPanel(1);
        QApplication::processEvents();
        page=window.mainWidget();
        auto* list=page?page->findChild<QComboBox*>("mxControllerFeedbackSensor"):nullptr;
        test("PID 选择步内可用的组合测量",list && list->currentData().toInt()==13 && feedbackIssue(loop,signal).isEmpty());
        window.unEditInfoWindow();
        RigidResult measured;
        bool ok=solve(loop,measured) && measured.complete() && measured.frames.size()==51;
        const auto *ref=channel(measured,"controllers",1,"PidTarget"),*read=channel(measured,"controllers",1,"PidFeedback"),
            *u=channel(measured,"controllers",1,"PidOutput"),*sense=channel(measured,"sensors",13,"SensorValue");
        ok=ok && ref && read && u && sense && ref->unit=="mm" && read->unit=="mm" && u->unit=="N";
        double largest=0.,motion=0.;
        if(ok) for(size_t i=0;i<measured.frames.size();++i) {
            const double target=1.+20.*std::min(.06,measured.frames[i].seconds);
            const double actual=sense->values[i];
            motion=std::max(motion,std::abs(actual));
            largest=std::max({largest,std::abs(ref->values[i]-target),std::abs(read->values[i]-actual),
                             std::abs(u->values[i]-.2*(target-actual))});
        }
        test("PID 目标 m、反馈 mm、力驱动 N 逐帧核对",ok && largest<1.e-8 && motion>.001,
             QString("伸长 %1 mm 最大数值差 %2 ").arg(motion).arg(largest)+error);
        if(ok && largest<1.e-8) writeNativeMotionDocument(out.filePath("pid-measurement.motion.json"),loop,error,true);
        RigidResult sampled;
        bool same=reviewed && ok && solve(typedCurve,sampled) && sampled.complete() && sampled.frames.size()==measured.frames.size();
        double discrepancy=0.;
        if(same) for(const auto* source:{ref,read,u}) {
            const auto* c=channel(sampled,"controllers",1,source==ref?"PidTarget":source==read?"PidFeedback":"PidOutput");
            if(!c || c->values.size()!=source->values.size()) {same=false;break;}
            for(size_t i=0;i<c->values.size();++i)
                discrepancy=std::max(discrepancy,std::abs(c->values[i]-source->values[i]));
        }
        test("PID 换算表格与目标函数的 51 帧目标、反馈、输出一致",same && discrepancy<1.e-8,
             QString("最大差 %1 ").arg(discrepancy)+error);

        auto broken=loop;
        signal["expression"]="J0_ReactionForce_X / 1[N/mm]";
        Bridge::upsertEntity(broken,"sensors",signal);
        RigidResult refused;
        const bool noLoop=!solve(broken,refused) && refused.frames.empty();
        test("PID 拒绝通过组合测量读取本步反力",noLoop && error.contains("反馈"),error);
        broken=loop;
        target["expression"]="5[N]";
        target["outputUnit"]="N";
        Bridge::upsertEntity(broken,"controlInputs",target);
        const bool noUnits=!solve(broken,refused) && refused.frames.empty();
        test("PID 拒绝目标与反馈单位不匹配",noUnits && error.contains("反馈单位"),error);
        target["expression"]="table_strict(t,[s],[mm],0,0,0.049,1)";
        target["outputUnit"]="mm";
        Bridge::upsertEntity(broken,"controlInputs",target);
        RigidResult truncated;
        const bool cut=solve(broken,truncated) && !truncated.complete() && !truncated.frames.empty() &&
                truncated.diagnostics.join(" ").contains("超出") && std::abs(truncated.frames.back().seconds-.048)<1.e-10;
        test("PID 函数越界保留此前帧且不补零",cut,QString("有效帧 %1 ").arg(truncated.frames.size())+error+truncated.diagnostics.join(" ").right(135));
    }
    {
        auto bodyTest=flexBeam();
        for(const auto& kind:QStringList{"drives","joints","autoFlexBodies"})
            Bridge::removeEntity(bodyTest,kind,kind=="autoFlexBodies"?1:0);
        auto b=bodyTest.entity("bodies",1);
        b["centerOfMass"]=xyz(); b["inertia"]=QJsonArray{30.,40.,50.,0.,0.,0.};
        Bridge::upsertEntity(bodyTest,"bodies",b);
        auto scenario=bodyTest.entity("scenarios",0);
        scenario["endTime"]=.02;scenario["stepSize"]=.001;
        scenario["integratorType"]="HHT";
        Bridge::upsertEntity(bodyTest,"scenarios",scenario);
        const auto channelDef=[](const QString& e){return QJsonObject{{"expression",e}};};
        for(const auto& mode:QStringList{"LinearPosition","LinearSpeed","RotationAngle","RotationSpeed","Pose"}) {
            auto d=bodyTest;
            const bool angle=mode.startsWith("Rotation"),pose=mode=="Pose",speed=mode.endsWith("Speed");
            int bad=-1;
            QJsonArray parameters{QJsonObject{{"name","a"},{"formula","15"},{"unit","mm/s^2"}}};
            bool ok=applyGlobalParameters(d,parameters,error,bad);
            const QString expr=angle?(speed?"12[rpm]":"500[deg/s^2]*t*t"):(speed?"0.003[m/s]":"P_a*t*t");
            QJsonObject inputs{{"X",channelDef(expr)}};
            if(pose) {
                inputs["Y"]=channelDef("7*t*t");
                inputs["Z"]=channelDef("0mm");
                inputs["A"]=channelDef("0");
                inputs["B"]=channelDef("0");
                inputs["C"]=channelDef("500[deg/s^2]*t*t");
            }
            QJsonObject drive{{"id",4},{"name","规定位姿"},{"enabled",true},{"bodyDriveMode",mode},
                 {"targetBodyId",1},{"referenceBodyId",0},{"frameAngles",xyz()},{"origin",xyz()},
                 {"axis",angle?xyz(0,0,1):xyz(1)},{"guide",true},{"channels",inputs}};
            Bridge::upsertEntity(d,"bodyDrives",drive);
            Bridge::upsertEntity(d,"sensors",{{"id",121},{"name","独立驱动力"},{"sensorType","Output"},
                {"enabled",true},{"sourceType","bodyDrives"},{"sourceId",4},{"variable","ActuationForce"},{"componentMode","All"}});
            Bridge::upsertEntity(d,"sensors",{{"id",122},{"name","独立驱动力矩"},{"sensorType","Expression"},
                {"enabled",true},{"variable","Expression"},{"expression","BD4_ActuationTorque_Z"},{"outputUnit","N·mm"}});
            if(!pose) Bridge::upsertEntity(d,"sensors",{{"id",123},{"name","独立驱动速度"},{"sensorType","Expression"},
                {"enabled",true},{"variable","Expression"},{"expression","BD4_ImposedSpeed"},{"outputUnit",angle?"°/s":"mm/s"}});
            parameters[0]=QJsonObject{{"name","acc"},{"originalName","a"},{"formula","15"},{"unit","mm/s^2"}};
            ok=ok && applyGlobalParameters(d,parameters,error,bad);
            RigidResult run;
            ok=ok && solve(d,run) && run.complete();
            double x=last(run,"bodies",1,"Position",2),y=last(run,"bodies",1,"Position",1),r=last(run,"bodies",1,"Rotation");
            const double u=last(run,"bodyDrives",4,"ImposedSpeed");
            const auto* force=channel(run,"bodyDrives",4,"ActuationForce");
            const auto* actual=channel(run,"sensors",121,"SensorValue");
            ResultChannel replay;
            const bool equal=ok && force && actual && actual->values==force->values &&
                std::abs(last(run,"bodyDrives",4,"ActuationTorque")-last(run,"sensors",122,"SensorValue"))<1.e-8 &&
                (pose || std::abs(u-last(run,"sensors",123,"SensorValue"))<1.e-7) &&
                replayMeasurement(d,d.entity("sensors",121),run,replay,error) && replay.values==actual->values;
            test("A09 独立驱动测量与动作端记录一致 "+mode,equal,error);
            if(pose) ok=ok && std::abs(y-.0028)<1.e-7;
            if(pose || !angle) ok=ok && std::abs(x-(speed?.06:.006))<1.e-6;
            if(pose || angle) ok=ok && std::abs(r-(speed?1.44:.2))<1.e-6;
            if(speed) ok=ok && std::abs(u-(angle?72.:3.))<1.e-7;
            test("A05 规定运动与单位 "+mode,ok,QString("X %1 mm Y %2 mm 角度 %3° ").arg(x).arg(y).arg(r)+error);
            if(mode=="RotationSpeed") {
                wb->applyMotionDocumentDirect(d);
                wb->openBodyDriveEditorPanel(4);
                QApplication::processEvents();
                auto* view=window.mainWidget();
                auto* fn=view?view->findChild<QToolButton*>("mxBodyDriveChannelFnBtn_X"):nullptr;
                bool unitOk=false;
                if(fn) {
                    // 暂停通用的意外弹窗保护，防止它先于本次检查关闭目标窗口。
                    guard.stop();
                    QTimer inspectUnit;
                    inspectUnit.setSingleShot(true);
                    QObject::connect(&inspectUnit,&QTimer::timeout,&window,[&] {
                        auto* dlg=window.findChild<QDialog*>("mxBodyTrajectory");
                        if(!dlg) dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        if(dlg) {
                            unitOk=dlg->windowTitle().contains("°/s") && dlg->findChild<QPushButton*>("mxModelFunctionEditor");
                            dlg->grab().save(out.filePath("body-drive-unit.png"));
                            dlg->reject();
                        }
                    });
                    inspectUnit.start(130);
                    guard.start(4000);
                    fn->click();
                    inspectUnit.stop();
                    guard.start(350);
                }
                test("A05 角速度窗口单位和函数入口",unitOk);
                window.unEditInfoWindow();
            }
            if(mode=="LinearPosition") {
                drive["channels"]=QJsonObject{{"X",channelDef("B1_P_X")}};
                Bridge::upsertEntity(d,"bodyDrives",drive);
                RigidResult invalid;
                const bool refused=!solve(d,invalid) && invalid.frames.empty() && error.contains("当前状态");
                test("A12 规定运动不得自反馈",refused,error);
            }
        }
    }
    if(auto* vp=wb->hostBindings().primaryViewport) {
        const auto mode=vp->navigationPreset();const auto camera=vp->camera();
        std::unique_ptr<QDialog> prefs(window.createPreferencesDialog(0));
        auto* combo=prefs->findChild<QComboBox*>("mxPrefNavPresetCombo");
        auto* apply=prefs->findChild<QPushButton*>("mxPrefApply");
        if(combo && apply) {
            combo->setCurrentIndex(combo->findData(int(MxRender::ViewportNavigationPreset::MiddleChordStyle)));
            apply->click();
        }
        test("A01 首选项切换中键组合",combo && apply && !window.findChild<QToolButton*>("mxNavMenuButton") &&
            vp->navigationPreset()==MxRender::ViewportNavigationPreset::MiddleChordStyle &&
            (!wb->hostBindings().secondaryViewport ||
             wb->hostBindings().secondaryViewport->navigationPreset()==vp->navigationPreset()));
        auto sendKey=[vp](int code, Qt::KeyboardModifiers mods) {
            QKeyEvent event(QEvent::KeyPress,code,mods); QApplication::sendEvent(vp,&event);
            return vp->captureCameraPose().orientation;
        };
        auto iso=sendKey(Qt::Key_Home,Qt::NoModifier),zUp=sendKey(Qt::Key_Home,Qt::ControlModifier);
        auto front=sendKey(Qt::Key_1,Qt::ControlModifier),right=sendKey(Qt::Key_2,Qt::ControlModifier);
        auto top=sendKey(Qt::Key_3,Qt::ControlModifier);
        test("A01 前右俯视和两种等轴测快捷键",front!=right && top!=front && right!=top && iso!=zUp && iso!=top);
        vp->camera()=camera;
        const QPointF center=vp->rect().center();
        int confirmations=0;
        auto hook=QObject::connect(vp,&MxRender::MxBgfxViewport::middleClickConfirmRequested,&window,[&]{++confirmations;});
        auto send=[&](QEvent::Type kind,Qt::MouseButton trigger,Qt::MouseButtons down,double dx,double dy) {
            QMouseEvent e(kind,center+QPointF(dx,dy),trigger,down,Qt::NoModifier);
            QApplication::sendEvent(vp,&e);
        };
        const auto m=Qt::MiddleButton,l=Qt::LeftButton,r=Qt::RightButton;
        auto p0=vp->captureCameraPose();
        send(QEvent::MouseButtonPress,m,m,0,0);
        send(QEvent::MouseMove,Qt::NoButton,m,20,20);
        auto p1=vp->captureCameraPose();
        send(QEvent::MouseButtonPress,r,m|r,20,20);
        send(QEvent::MouseMove,Qt::NoButton,m|r,60,25);
        auto p2=vp->captureCameraPose();
        send(QEvent::MouseButtonRelease,r,m,60,25);
        send(QEvent::MouseButtonPress,l,m|l,60,25);
        send(QEvent::MouseButtonRelease,l,m,60,25);
        send(QEvent::MouseMove,Qt::NoButton,m,60,-15);
        auto p3=vp->captureCameraPose();
        send(QEvent::MouseButtonRelease,m,Qt::NoButton,60,-15);
        send(QEvent::MouseButtonPress,m,m,0,0);
        send(QEvent::MouseButtonPress,l,m|l,0,0);
        send(QEvent::MouseButtonRelease,m,l,0,0);
        send(QEvent::MouseButtonRelease,l,Qt::NoButton,0,0);
        QObject::disconnect(hook);
        test("A01 中键平移、组合旋转、轻点后缩放",p0.target!=p1.target && p1.orientation!=p2.orientation &&
            (p2.distance!=p3.distance || p2.orthoHalfHeight!=p3.orthoHalfHeight) && p2.orientation==p3.orientation && confirmations==0);
        window.setNavigationPreset(mode,false);vp->camera()=camera;
    }
    wb->applyMotionDocumentDirect(doc);
    {
        auto* create=window.findChild<QToolButton*>("mxCreateCustomForce");
        const int next=Bridge::allocateEntityId(doc,"scalarForces");
        if(create) create->click();
        QApplication::processEvents();
        auto* panel=window.mainWidget();
        auto* fn=panel ? panel->findChild<MxUi::MxExprBuilderWidget*>("mxCustomForceExpression") : nullptr;
        auto* launch=fn ? fn->findChild<QPushButton*>("mxModelFunctionEditor") : nullptr;
        bool direct=fn && launch && launch->isVisibleTo(panel) && fn->isVisibleTo(panel) && fn->isValidSyntax();
        const auto& expected=abLaw;
        auto* group=fn?fn->findChild<QComboBox*>("mxFormulaGroup"):nullptr;
        auto* choice=fn?fn->findChild<QComboBox*>("mxFormulaChoice"):nullptr;
        auto* paste=fn?fn->findChild<QPushButton*>("mxFormulaInsert"):nullptr;
        auto* field=fn?fn->findChild<QPlainTextEdit*>("mxMotionExprEdit"):nullptr;
        bool inlineOk=false,fontsOk=false;
        QString info;
        if(group && choice && paste && field){
            QFontInfo inputFont(field->font()),comboFont(group->font());
            fontsOk=inputFont.family()==comboFont.family() && inputFont.pixelSize()==comboFont.pixelSize();
            info=QString("编辑 %1 %2，列表 %3 %4").arg(inputFont.family()).arg(inputFont.pixelSize()).arg(comboFont.family()).arg(comboFont.pixelSize());
            auto* search=fn->findChild<QLineEdit*>("mxFormulaSearch");
            auto* object=fn->findChild<QComboBox*>("mxFormulaObject");
            auto* component=fn->findChild<QComboBox*>("mxFormulaComponent");
            auto* seed=fn->findChild<QLineEdit*>("mxFormulaSeed");
            auto* issue=fn->findChild<QLabel*>("mxFormulaMessage");
            if(search && object && component && seed && issue) {
                group->setCurrentIndex(group->findText("运动副"));
                search->setText("无结果 xyz987");
                bool hidden=choice->count()==0 && !paste->isEnabled();
                search->setText("锁销 反力 Z (N)");
                const bool reaction=object->currentData()=="J0" && component->currentText()=="Z" &&
                    choice->count()==1 && component->count()==4 && !seed->isHidden();
                field->clear();seed->setText("5mm");paste->click();
                const bool blocked=field->toPlainText().isEmpty() && !issue->text().isEmpty();
                seed->setText("0.2kN");paste->click();
                const bool pasted=field->toPlainText()=="prev(J0_ReactionForce_Z, 200[N])";
                const auto report=QString("无匹配 %1 对象 %2 分量 %3 初值 %4 文本 %5").arg(hidden).arg(object->currentText())
                    .arg(component->currentText()).arg(blocked).arg(field->toPlainText());
                test("A12 运动副分量筛选与反馈初值",hidden && reaction && blocked && pasted,report);
                finishLayout();panel->grab().save(out.filePath("formula-feedback.png"));
                group->setCurrentIndex(0);
                const int sample=choice->findText("max(a, b)");
                field->setPlainText("S12");field->selectAll();choice->setCurrentIndex(sample);paste->click();
                const bool wrapped=field->toPlainText()=="max(S12, )" && field->textCursor().position()==7;
                field->setPlainText("1+t");
                const bool plain=choice->findText("pow(a, b)")>=0 && choice->findText("if_pos(x, a, b)")<0;
                field->setPlainText("1[N]");
                const bool typed=choice->findText("pow(a, b)")<0 && choice->findText("if_pos(x, a, b)")>=0;
                test("A12 模板包裹选区并按求解器切换函数",wrapped && plain && typed,QString("选区 %1 普通 %2 量纲 %3").arg(wrapped).arg(plain).arg(typed));
            }
            group->setCurrentIndex(group->findText("测量"));
            choice->setCurrentIndex(choice->findData("S12",Qt::UserRole+62));
            QString formText=expected;
            const int slot=formText.indexOf("S12");
            info+=" · "+group->currentText()+" / "+choice->currentText();
            if(slot>=0 && paste->isEnabled() && choice->currentText().contains("mm")){
                formText.remove(slot,3);
                field->setPlainText(formText);
                auto cur=field->textCursor();cur.setPosition(slot);field->setTextCursor(cur);
                paste->click();
                inlineOk=field->toPlainText()==expected;
            }
        }
        test("A12 函数按光标插入测量并统一字体",inlineOk && fontsOk,info);
        if(fn && !inlineOk)fn->applyEditedExpression(abLaw);
        if(panel){
            finishLayout();
            panel->grab().save(out.filePath("formula-custom.png"));
            bool inside=paste && choice && field;
            QString layout;
            if(inside) {
                for(auto* widget : {static_cast<QWidget*>(paste),static_cast<QWidget*>(choice),static_cast<QWidget*>(field)}) {
                    int left=widget->mapTo(fn,QPoint()).x();
                    int right=left+widget->width();
                    inside=inside && left>=0 && right<=fn->width() && widget->width()>32;
                    layout+=QString(" %1 [%2, %3] / %4").arg(widget->objectName()).arg(left).arg(right).arg(fn->width());
                }
            }
            test("A12 函数控件位于属性栏内",inside,layout);
        }
        QApplication::processEvents();
        auto row=wb->motionDocument().entity("scalarForces",next);
        test("A12 自定义力工具直接编辑测量函数",create && direct && row["forceFunction"]==abLaw &&
             row["name"].toString().contains("自定义力") && row["magnitudeMode"]=="Expression",
             QString("按钮 %1 直达 %2 函数 %3").arg(bool(create)).arg(direct).arg(row["forceFunction"].toString()));
        window.unEditInfoWindow();
        wb->applyMotionDocumentDirect(doc);
    }
    {
        int sid=wb->createDefaultEntity("sensors","Expression");
        QApplication::processEvents();
        auto* form=window.mainWidget();
        auto* formula=form?form->findChild<QLineEdit*>("mxMeasurementExpression"):nullptr;
        auto* unit=form?form->findChild<QComboBox*>("mxMeasurementUnit"):nullptr;
        auto* type=form?form->findChild<QComboBox*>("mxMeasurementType"):nullptr;
        bool ready=formula && type && unit && type->currentData()=="Expression" && formula->text()=="t";
        if(ready) {
            unit->setCurrentText("mm");
            formula->setText("100mm - S12");
            QMetaObject::invokeMethod(formula,"editingFinished",Qt::DirectConnection);
            QApplication::processEvents();
            form->grab().save(out.filePath("custom-measurement.png"));
        }
        const int oid=wb->createDefaultEntity("sensors","Output");
        QApplication::processEvents();
        auto* output=window.mainWidget();
        auto* selected=output?output->findChild<QComboBox*>("mxMeasurementVariable"):nullptr;
        auto* source=output?output->findChild<QComboBox*>("mxMeasurementSource"):nullptr;
        ready=ready && source && selected && source->findData("scalarForces:4")>=0;
        if(ready) {
            source->setCurrentIndex(source->findData("scalarForces:4"));
            selected->setCurrentIndex(selected->findData("SignedForce"));
            output->grab().save(out.filePath("output-measurement.png"));
        }
        window.unEditInfoWindow();
        RigidResult measured;
        ready=ready && solve(wb->motionDocument(),measured);
        test("A10 直接创建自定义测量和元件输出",ready && std::abs(last(measured,"sensors",sid,"SensorValue")-10)<1.e-5 &&
            std::abs(last(measured,"sensors",oid,"SensorValue")-200)<1.e-5,error);
        wb->applyMotionDocumentDirect(doc);
    }
    {
        const QMap<QString,QString> loads{{"ScalarForce","scalarForces"},{"ScalarTorque","scalarTorques"},
            {"TriForce","threePointForces"},{"TriTorque","threePointTorques"}};
        std::set<int> seen{4};
        bool valid=true;
        QString details;
        for(auto it=loads.cbegin();it!=loads.cend();++it) {
            int id=wb->createDefaultEntity("vectorForces",it.key(),false);
            auto row=wb->motionDocument().entity(it.value(),id);
            valid=valid && !row.isEmpty() && seen.insert(id).second;
            details+=QString(" %1 %2").arg(it.key()).arg(id);
        }
        RigidResult combined;
        valid=valid && solve(wb->motionDocument(),combined);
        test("A10 四类标量载荷首次创建即可保存并求解",valid,details+" "+error);
        wb->applyMotionDocumentDirect(doc);
        wb->openVectorForceOrBushingPanel(4,"scalarForces");
        QApplication::processEvents();
        auto* kind=window.mainWidget()?window.mainWidget()->findChild<QComboBox*>("mxLoadKind"):nullptr;
        auto before=wb->motionDocument().entity("scalarForces",4);
        if(kind) kind->setCurrentIndex(kind->findData("TriForce"));
        bool migrated=kind && !wb->motionDocument().entity("threePointForces",4).isEmpty() &&
            wb->motionDocument().entity("scalarForces",4).isEmpty();
        window.unEditInfoWindow();
        if(migrated) {
            window.undoStack().undo();
            migrated=wb->motionDocument().entity("scalarForces",4)==before && wb->motionDocument().entity("threePointForces",4).isEmpty();
        }
        test("A12 切换力类型保留编号且可一次撤销",migrated);
        auto referenced=doc;
        Bridge::upsertEntity(referenced,"sensors",{{"id",13},{"name","AC 力"},{"sensorType","Output"},
            {"sourceType","scalarForces"},{"sourceId",4},{"variable","SignedForce"},{"enabled",true}});
        wb->applyMotionDocumentDirect(referenced);wb->openVectorForceOrBushingPanel(4,"scalarForces");
        QApplication::processEvents();
        kind=window.mainWidget()?window.mainWidget()->findChild<QComboBox*>("mxLoadKind"):nullptr;
        if(kind) kind->setCurrentIndex(kind->findData("TriForce"));
        test("A12 已引用的载荷类型保护",kind && kind->currentData()=="ScalarForce" &&
             wb->motionDocument().entity("scalarForces",4)==before);
        window.unEditInfoWindow();
        wb->applyMotionDocumentDirect(doc);
    }
    wb->openVectorForceOrBushingPanel(4,"scalarForces");
    QApplication::processEvents();
    QWidget* panel=window.mainWidget();
    if(panel) panel->grab().save(out.filePath("force-panel.png"));
    MxUi::MxExprBuilderWidget* editor=nullptr;
    if(panel) for(auto* item:panel->findChildren<MxUi::MxExprBuilderWidget*>())
        if(item->expression()==abLaw && item->isVisibleTo(panel)) {editor=item;break;}
    auto* open=editor?editor->findChild<QPushButton*>("mxModelFunctionEditor"):nullptr;
    test("函数入口",open && editor->isValidSyntax() && open->isEnabled());
    if(open) {
        bool inspected=false;
        guard.stop();
        // 在真实临时拾取会话中导航，Esc 返回后保留未提交的表达式。取消编辑不污染对象。
        if(auto* vp=wb->hostBindings().primaryViewport) {
            auto& hub=MxUi::MxPickTargetHub::instance();
            const auto docBefore=wb->motionDocument().root;
            const auto mode=vp->navigationPreset();
            const auto camera=vp->camera();
            vp->setNavigationPreset(MxRender::ViewportNavigationPreset::MiddleChordStyle);
            QPointer<QObject> owner=hub.activeOwner();
            const auto initialFilter=hub.activeFilter();
            bool moved=false,restored=false;
            int phase=0,ticks=0;
            QTimer resume;
            const QString draft="50[N/mm] * (100mm-S12)";
            QObject::connect(&resume,&QTimer::timeout,&window,[&] {
                auto* dlg=window.findChild<QDialog*>("mxMeasurementFunction");
                ++ticks;
                if(ticks>=30) {
                    if(dlg && dlg->isVisible()) dlg->reject();
                    else if(hub.hasActiveReceiver() && hub.activeOwner()!=owner.data()) hub.clearActiveReceiver();
                    return;
                }
                if(phase==1 && hub.hasActiveReceiver() && hub.activeOwner()!=owner.data()) {
                    auto pose=vp->captureCameraPose();
                    const QPointF center=vp->rect().center();
                    auto send=[&](QEvent::Type kind,Qt::MouseButton trigger,Qt::MouseButtons down,double dx,double dy) {
                        QMouseEvent e(kind,center+QPointF(dx,dy),trigger,down,Qt::NoModifier);
                        QApplication::sendEvent(vp,&e);
                    };
                    send(QEvent::MouseButtonPress,Qt::MiddleButton,Qt::MiddleButton,0.,0.);
                    send(QEvent::MouseMove,Qt::NoButton,Qt::MiddleButton,18.,21.);
                    send(QEvent::MouseButtonRelease,Qt::MiddleButton,Qt::NoButton,18.,21.);
                    moved=vp->captureCameraPose().target!=pose.target && hub.activeFilter()==MxRender::PickFilterMode::PartOnly;
                    phase=2;
                    QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
                    QApplication::sendEvent(vp,&esc);
                    return;
                }
                if(!dlg || !dlg->isVisible()) return;
                auto* pick=dlg->findChild<QPushButton*>("mxPickFunctionBody");
                auto* formula=dlg->findChild<QPlainTextEdit*>("mxFunctionExpression");
                if(phase==0 && pick && pick->isVisible() && formula) {
                    phase=1;
                    formula->setPlainText(draft);
                    pick->click();
                } else {
                    restored=phase==2 && formula && formula->toPlainText()==draft && hub.activeOwner()==owner.data() &&
                        hub.activeFilter()==initialFilter;
                    dlg->reject();
                }
            });
            resume.start(70);
            open->click();
            resume.stop();
            vp->setNavigationPreset(mode);
            vp->camera()=camera;
            test("A04 拾取中导航和 Esc 返回原草稿，取消不改模型",moved && restored && wb->motionDocument().root==docBefore,
                 QString("阶段 %1 导航 %2 恢复 %3").arg(phase).arg(moved).arg(restored));
        }
        QTimer inspect;
        inspect.setSingleShot(true);
        QObject::connect(&inspect,&QTimer::timeout,&window,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog) dialog=window.findChild<QDialog*>("mxMeasurementFunction");
            if(!dialog) {test("未检测到活动窗口",false);return;}
            test("窗口已打开",dialog->objectName()=="mxMeasurementFunction",dialog->objectName());
            auto* insert=dialog->findChild<QPushButton*>("mxInsertFunctionVariable");
            auto* filter=dialog->findChild<QLineEdit*>("mxVariableFilter");
            auto* vars=dialog->findChild<QTreeWidget*>("mxFunctionVariables");
            auto* formula=dialog->findChild<QPlainTextEdit*>("mxFunctionExpression");
            auto* table=dialog->findChild<QTableWidget*>("mxFunctionInputs");
            auto* result=dialog->findChild<QLabel*>("mxFunctionOutput");
            auto* confirm=dialog->findChild<QPushButton*>("mxAcceptFunction");
            if(!insert || !vars || !formula || !filter || !table || !result || !confirm) {
                test("窗口控件不完整",false);
                dialog->grab().save(out.filePath("function-invalid.png"));dialog->reject();return;
            }
            {
                auto* editor=dialog->findChild<QPlainTextEdit*>("mxFunctionExpression");
                auto* cells=dialog->findChild<QTableWidget*>("mxFunctionInputs");
                auto* attempt=dialog->findChild<QPushButton*>("mxTryFunction");
                auto* answer=dialog->findChild<QLabel*>("mxFunctionOutput");
                auto* submit=dialog->findChild<QPushButton*>("mxAcceptFunction");
                auto* query=dialog->findChild<QLineEdit*>("mxVariableFilter");
                auto* pasteVar=dialog->findChild<QPushButton*>("mxInsertFunctionVariable");
                auto* prev=dialog->findChild<QPushButton*>("mxInsertPreviousVariable");
                auto* init=dialog->findChild<QLineEdit*>("mxPreviousSeed");
                bool good=editor && cells && attempt && answer && submit && query && pasteVar && prev && init;
                QString details;
                if(good) {
                    editor->setPlainText("t+10*x+v");
                    for(int i=0;i<cells->rowCount();++i) {
                        const auto key=cells->item(i,1)->text();
                        cells->item(i,3)->setText(key=="t"?"2s":key=="x"?"0.003m":"4mm/s");
                    }
                    attempt->click();
                    details=answer->text();
                    good=submit->isEnabled() && cells->rowCount()==3 && details.contains("36 N");
                    editor->setPlainText("if_pos(t, 1, 2)");
                    good=good && !submit->isEnabled();
                    editor->setPlainText("sqrt(-1)");
                    attempt->click();
                    good=good && answer->text().contains("定义域");
                    query->setText("S12 mm");
                    const bool matching=pasteVar->isEnabled();
                    query->setText("S12 不存在");
                    good=good && matching && !pasteVar->isEnabled() && !prev->isEnabled();
                    editor->clear();query->setText("J0 ReactionForce Z");
                    init->setText("10mm");prev->click();
                    good=good && editor->toPlainText().isEmpty();
                    init->setText("0.1kN");prev->click();
                    details+=" / "+editor->toPlainText();
                    good=good && editor->toPlainText()=="prev(J0_ReactionForce_Z, 100[N])" && submit->isEnabled();
                    query->clear();
                }
                test("A12 单点试算分离时间与状态、拦截错误输入",good,details);
            }
            formula->setPlainText("10mm + 5N");
            test("错误量纲阻止确认",!confirm->isEnabled());
            filter->setText("AB");
            auto found=vars->findItems("S12",Qt::MatchExactly|Qt::MatchRecursive,1);
            if(found.isEmpty()) {dialog->reject();return;}
            vars->setCurrentItem(found.front());
            formula->setPlainText("25[N/mm] * max(0mm, 100mm - )");
            auto cursor=formula->textCursor();
            cursor.movePosition(QTextCursor::End);cursor.movePosition(QTextCursor::PreviousCharacter);
            formula->setTextCursor(cursor);
            insert->click();
            test("插入实测变量",confirm->isEnabled() && formula->toPlainText().contains("S12"),formula->toPlainText());
            if(table->rowCount()<2) {dialog->reject();return;}
            table->item(1,3)->setText("0.09m");
            dialog->findChild<QPushButton*>("mxTryFunction")->click();
            test("试算输入换算",result->text().contains("250 N"),result->text());
            dialog->findChild<QLineEdit*>("mxScanMinimum")->setText("80mm");
            dialog->findChild<QLineEdit*>("mxScanMaximum")->setText("120mm");
            dialog->findChild<QPushButton*>("mxScanFunction")->click();
            test("扫参曲线",result->text().contains("500") && result->text().contains("201"),result->text());
            dialog->grab().save(out.filePath("function.png"));
            dialog->findChild<QLineEdit*>("mxScanMinimum")->setText("100mm");
            const bool minCleared=result->text().isEmpty();
            dialog->findChild<QPushButton*>("mxScanFunction")->click();
            test("修改下限后清除原极值，重算载荷上限",minCleared && result->text().contains("最大 0 N"),result->text());
            dialog->findChild<QLineEdit*>("mxScanMaximum")->setText("140mm");
            test("修改上限后清除原极值",result->text().isEmpty());
            inspected=true;
            if(confirm->isEnabled()) confirm->click(); else dialog->reject();
        });
        inspect.start(120);
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout,&QTimer::timeout,&window,[]{if(auto* dlg=QApplication::activeModalWidget()) dlg->close();});
        timeout.start(4000);
        open->click();
        guard.start(350);
        test("函数窗口",inspected);
        RigidResult changed;
        const auto edited=wb->motionDocument();
        const auto expr=edited.entity("scalarForces",4).value("forceFunction").toString();
        bool solved=solve(edited,changed);
        const auto* force=channel(changed,"scalarForces",4,"SignedForce");
        test("从界面修改刚度并求解",solved && force && std::abs(force->values.back()-250)<1.e-5,error+" "+expr);
    }
    wb->applyMotionDocumentDirect(doc);
    guard.stop();
    const bool run=wb->runSolveScenario(0,&error);
    test("工作台求解",run,error);
    guard.start(350);
    if(run) {
        wb->showMeasurementMonitor();
        QApplication::processEvents();
        auto* monitor=window.findChild<QWidget*>("mxMeasurementMonitor");
        test("P01 数值监测首次打开时显示表格",monitor && monitor->isVisible() && monitor->height()>30);
        auto* view=window.findChild<QTableView*>("mxReadoutTable");
        auto* search=window.findChild<QLineEdit*>("mxMonitorSearch");
        auto* units=window.findChild<QComboBox*>("mxMonitorUnits");
        test("数值面板",view && monitor && units && search);
        if(monitor && view && search && units) {
            auto* model=view->model();
            wb->seekAnimationFrame(25);
            auto val=[&](int col){return model->index(0,col).data().toDouble();};
            test("原始帧与极值",model->rowCount()>1 && std::abs(val(3)-95)<1.e-6 && std::abs(val(5)-90)<1.e-6 &&
                 std::abs(val(7)-100)<1.e-6,QString("%1 %2 %3").arg(val(3)).arg(val(5)).arg(val(7)));
            view->doubleClicked(model->index(0,5));
            test("最小值跳转",wb->currentAnimationFrameIndex()==50);
            units->setCurrentIndex(1);
            test("单位切换",model->index(0,4).data()=="m" && std::abs(val(3)-.09)<1.e-8);
            units->setCurrentIndex(0);
            monitor->grab().save(out.filePath("monitor.png"));
            auto* inlineCurve=monitor->findChild<QCheckBox*>("mxInlineCurve");
            auto* chart=monitor->findChild<QWidget*>("mxReadoutTrend");
            if (chart && inlineCurve) {
                inlineCurve->setChecked(true);
                view->selectRow(0);
                QApplication::processEvents();
                monitor->grab().save(out.filePath("monitor-curve.png"));
                auto* compact=monitor->findChild<QCheckBox*>("mxCurrentOnly");
                if(compact) compact->click();
                QApplication::processEvents();
                test("A13 仅当前值保留同屏曲线与完整数字",compact && chart->isVisible() &&
                       inlineCurve->isChecked() && view->isColumnHidden(5) && !view->isColumnHidden(4) &&
                       view->columnWidth(3)>=view->fontMetrics().horizontalAdvance("-1.23456789e-108"));
                if(compact) compact->click();
                QApplication::processEvents();
                test("A13 展开极值",!view->isColumnHidden(7) && inlineCurve->isChecked());
                QMouseEvent press(QEvent::MouseButtonPress,QPointF(chart->width()-15,chart->height()/2),
                    Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                wb->seekAnimationFrame(0);
                QApplication::sendEvent(chart,&press);
                test("A13 同屏曲线与数值跳到同一帧",chart->isVisible() && wb->currentAnimationFrameIndex()==50 &&
                     std::abs(val(3)-90.)<1.e-6,QString::number(wb->currentAnimationFrameIndex()));
                inlineCurve->setChecked(false);
            } else test("A13 同屏曲线",false);
            search->setText("AB 长度");
            auto path=out.filePath("极值 结果.csv");
            bool write=wb->exportMeasurementCsv(path,&error);
            QFile f(path); const bool opened=f.open(QIODevice::ReadOnly);
            auto lines=opened?f.readAll().trimmed().split('\n'):QList<QByteArray>();
            test("原始帧 CSV",write && opened && lines.size()==52 && lines.front().contains("帧,时间 [s]") && lines.front().contains("[mm]") &&
               std::abs(lines.last().split(',').last().toDouble()-90)<1.e-7,error);
            search->clear();
            auto* labels=monitor->findChild<QCheckBox*>("mxMonitorHud");
            auto* post=wb->hostBindings().postRenderState;
            if(labels && post) {
                labels->setChecked(true);
                wb->seekAnimationFrame(25);
                QApplication::processEvents();
                bool hud=!post->measurementLabels.empty() && post->measurementLabels.front().text.contains("95 mm") &&
                    post->measurementLabels.front().span;
                if(hud && wb->hostBindings().primaryViewport) {
                    auto image=wb->hostBindings().primaryViewport->grabFramebufferImage();
                    if(!image.isNull()) image.save(out.filePath("viewport_labels.png"));
                }
                QTimer format;format.setSingleShot(true);
                QObject::connect(&format,&QTimer::timeout,&window,[&]{
                    auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(!dlg) return;
                    auto* unit=dlg->findChild<QComboBox*>("mxFormatUnit");
                    auto* digits=dlg->findChild<QSpinBox*>("mxFormatDigits");
                    auto* ok=dlg->findChild<QPushButton*>("mxSaveFormat");
                    if(!unit || !digits || !ok) {dlg->reject();return;}
                    unit->setCurrentText("cm");digits->setValue(3);ok->click();
                });
                guard.stop();
                format.start(100);
                view->doubleClicked(model->index(0,4));
                guard.start(350);
                wb->seekAnimationFrame(50);
                test("A13 视口实时标签与单行精度",hud && model->index(0,3).data().toString()=="9.000" &&
                    !post->measurementLabels.empty() && post->measurementLabels.front().text.contains("9.000 cm") &&
                    !wb->isHistoricalResult(),post->measurementLabels.empty()?"无标注":post->measurementLabels.front().text);
                labels->setChecked(false);
                test("A13 关闭标签",post->measurementLabels.empty());
            } else test("A13 视口设置",false);
            const auto runId=wb->lastSolvedResult()->runId;
            auto more=wb->motionDocument();
            auto extra=more.entity("sensors",12); extra["id"]=13;extra["name"]="后处理相对位置";extra["variable"]="DeltaPosition";
            Bridge::upsertEntity(more,"sensors",extra);
            Bridge::upsertEntity(more,"sensors",{{"id",14},{"name","负载重复峰"},{"sensorType","Expression"},
                {"variable","Expression"},{"expression","-2[N]"},{"outputUnit","N"},{"enabled",true}});
            wb->commitMotionDocument(more,"新增测量");
            auto* derived=channel(*wb->lastSolvedResult(),"sensors",13,"SensorValue");
            test("A14 追加测量无需重算",!wb->isHistoricalResult() && derived && derived->components==3 &&
                wb->lastSolvedResult()->runId==runId && std::abs(derived->values[150]-90)<1.e-6);
            search->setText("负载重复峰");
            QApplication::processEvents();
            const bool negative=model->rowCount()==1 && std::abs(val(5)+2)<1.e-12 && std::abs(val(7)+2)<1.e-12;
            view->doubleClicked(model->index(0,5));
            const auto firstPeak=wb->currentAnimationFrameIndex();
            view->doubleClicked(model->index(0,5));
            const auto secondPeak=wb->currentAnimationFrameIndex();
            test("A13 负重复峰依次跳帧并同步极值时刻",negative && firstPeak==0 && secondPeak==1 &&
                std::abs(val(6)-.002)<1.e-12,QString("%1 %2 t=%3").arg(firstPeak).arg(secondPeak).arg(val(6)));
            search->clear();
            auto changed=more;
            auto input=changed.entity("sensors",12);
            input["pointA"]=QJsonObject{{"bodyId",0},{"localPos",xyz(20)}};
            Bridge::upsertEntity(changed,"sensors",input);
            wb->commitMotionDocument(changed,"修改载荷输入测点");
            test("A14 反馈变更标记历史",wb->isHistoricalResult() && wb->lastSolvedResult()->runId==runId);
            wb->commitMotionDocument(more,"恢复载荷输入");
            test("A14 恢复原输入",!wb->isHistoricalResult());
            const auto archive=out.filePath("测量工况.mxmres");
            const QString id=wb->lastSolvedResult()->runId;
            const auto diagnostics=wb->lastSolvedResult()->diagnostics;
            const bool saved=wb->exportMotionResultArchive(archive,0,&error);
            const bool openedArchive=saved && wb->importMotionResultArchive(archive,&error);
            const auto* restored=wb->lastSolvedResult();
            test("B09 归档往返",openedArchive && restored && restored->runId==id && restored->diagnostics==diagnostics &&
                restored->frames.size()==51 && restored->complete() && wb->lastPreparedInput()->bodies.size()==3,error);
        }
    }
    const auto renameOnTree=[&](const QString& type,int id,const QString& original,const QString& label,bool accept=true){
        finishLayout();
        auto* tree=window.assemblyTreeWidget();if(!tree)return false;
        auto trace=[&](const QString& s){
            QFile sink(out.filePath("tree-checks.txt"));
            if(sink.open(QIODevice::WriteOnly|QIODevice::Append))sink.write((s+"\n").toUtf8());
        };
        trace(QString("tree %1 / %2 / %3 top=%4 visible=%5 %6×%7").arg(type).arg(id).arg(original).arg(tree->topLevelItemCount()).arg(tree->isVisible()).arg(tree->width()).arg(tree->height()));
        for(QTreeWidgetItemIterator it(tree);*it;++it){
            auto* item=*it;
            if(item->data(0,MxMotionUi::kMotionTreeCollectionRole).toString()!=type ||
               item->data(0,MxMotionUi::kMotionTreeEntityIdRole).toInt()!=id ||
               !item->text(0).contains(original))continue;
            for(auto* p=item->parent();p;p=p->parent())p->setExpanded(true);
            tree->scrollToItem(item);tree->setCurrentItem(item);tree->setFocus();
            const auto rect=tree->currentItem()?tree->visualItemRect(tree->currentItem()):QRect();
            trace(QString("current %1 at %2 %3,%4,%5").arg(tree->currentItem()?tree->currentItem()->text(0):"null")
                  .arg(rect.left()).arg(rect.top()).arg(rect.width()).arg(rect.height()));
            QKeyEvent key(QEvent::KeyPress,Qt::Key_F2,Qt::NoModifier);QApplication::sendEvent(tree,&key);
            auto all=tree->findChildren<QLineEdit*>("mxModelTreeLabelEditor");
            trace(QString("editors %1").arg(all.size()));
            for(auto* field:all)if(!field->isHidden()){
                if(field->text()!=original){trace("mismatch "+field->text());return false;}
                if(accept)tree->grab().save(out.filePath("tree-"+type+".png"));
                field->setText(label);
                QKeyEvent done(QEvent::KeyPress,accept?Qt::Key_Return:Qt::Key_Escape,Qt::NoModifier);
                QApplication::sendEvent(field,&done);QApplication::processEvents();
                return true;
            }
            return false;
        }
        trace("unmatched");
        return false;
    };
    {
        auto measure=wb->motionDocument().entity("sensors",12);
        const auto title=measure.value("name").toString();
        const bool escaped=renameOnTree("sensors",12,title,"未保存",false) &&
                           wb->motionDocument().entity("sensors",12)==measure;
        const bool applied=renameOnTree("sensors",12,title,"试验行程");
        measure["name"]="试验行程";
        test("树上 F2 修改测量名称，Esc 保留原值",escaped && applied && wb->motionDocument().entity("sensors",12)==measure,
             QString("取消 %1 确认 %2").arg(escaped).arg(applied));
    }
    wb->openSensorEditorPanel(12);
    QApplication::processEvents();
    auto* quantity=window.mainWidget()?window.mainWidget()->findChild<QComboBox*>("mxDistanceQuantity"):nullptr;
    if(quantity) {
        quantity->setCurrentIndex(quantity->findData("SignedPlaneDistance"));
        window.mainWidget()->grab().save(out.filePath("sensor-panel.png"));
        const auto s=wb->motionDocument().entity("sensors",12);
        test("修改测量属性不覆盖树名称",s.value("name")=="试验行程" && !window.mainWidget()->findChild<QLineEdit*>("mxMeasurementName"));
        test("点面测量编辑",s.value("variable")=="SignedPlaneDistance" && !s.value("planeNormal").toObject().isEmpty());
    } else test("点面测量编辑",false);
    MxFunctions::mCalcLineEdit length;
    length.setUnit("mm");length.setValue(12);length.setText("0.01 m");length.setModified(true);
    test("数值框自动换算",length.isValid() && length.value()==10 && length.property("mxPhysicalHint").toString().contains("10 mm"));
    length.setText("4 N");length.setModified(true);
    test("错误输入保留原值",!length.isValid() && length.value()==12);
    wb->applyMotionDocumentDirect(sequenced(10,.5));
    {
        auto actions=wb->motionDocument().entity("scenarios",0)["actionSequence"].toArray();
        const bool ok=renameOnTree("__scenario_action__",0,"主铰展开","起落架展开");
        auto step=actions[1].toObject();step["name"]="起落架展开";actions[1]=step;
        test("时序动作在树上改名保留目标与依赖",ok && wb->motionDocument().entity("scenarios",0)["actionSequence"].toArray()==actions);
    }
    guard.stop();
    QTimer actionInspect;actionInspect.setSingleShot(true);
    QObject::connect(&actionInspect,&QTimer::timeout,&window,[&]{
        auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dlg) return;
        auto* table=dlg->findChild<QTableWidget*>("mxActionTable");
        auto* threshold=dlg->findChild<MxFunctions::mCalcLineEdit*>("mxActionThreshold");
        auto* apply=dlg->findChild<QPushButton*>("mxSaveSequence");
        if(!table || !threshold || !apply || table->rowCount()!=2) {test("动作表",false);dlg->reject();return;}
        test("编辑时序定位子项",table->currentRow()==1 && !dlg->findChild<QLineEdit*>("mxActionName"));
        table->setCurrentCell(1,0);
        test("从模型读取阈值",std::abs(threshold->value()-10)<1.e-9);
        dlg->grab().save(out.filePath("actions-baseline.png"));
        threshold->setValue(12.);
        dlg->grab().save(out.filePath("actions.png"));
        apply->click();
    });
    QTimer closeDialog;
    QObject::connect(&closeDialog,&QTimer::timeout,&window,[]{if(auto* dlg=QApplication::activeModalWidget()) dlg->close();});
    actionInspect.start(140);closeDialog.start(4000);
    wb->openActionSequence(0,2);
    closeDialog.stop();
    const auto rows=wb->motionDocument().entity("scenarios",0)["actionSequence"].toArray();
    test("保存时序阈值",rows.size()==2 && rows[1].toObject()["threshold"].toDouble()==12 && rows[1].toObject()["name"]=="起落架展开");
    const bool timeout=wb->runSolveScenario(0,&error);
    auto* partial=wb->lastSolvedResult();
    test("时序超时回放",timeout && partial && partial->termination==ResultTermination::SequenceTimeout,error);
    if(partial) {
        const auto runId=partial->runId;
        const auto events=partial->events;
        const auto stamp=partial->frames.back().seconds;
        const auto file=out.filePath("中止结果.mxmres");
        bool archived=wb->exportMotionResultArchive(file,0,&error);
        QString refused;
        const bool blocked=archived && !wb->exportMotionResultArchive(file+"/覆盖.mxmres",0,&refused) && !refused.isEmpty();
        archived=archived && wb->importMotionResultArchive(file,&error);
        test("B09 写入目标不可用时保留上一份归档",blocked && archived,refused);
        const auto* restored=wb->lastSolvedResult();
        test("B09 部分结果与事件重开",archived && restored && restored->runId==runId && restored->events==events &&
             restored->termination==ResultTermination::SequenceTimeout && !restored->complete() &&
             std::abs(stamp-.8)<1.e-9 && restored->frames.back().seconds==stamp,error);
    }
    if(wb->lastSolvedResult()) {
        auto original=wb->lastSolvedResult()->runId;
        auto solved=wb->runSolveScenario(0,&error);
        auto* current=wb->lastSolvedResult();
        const auto rerun=current?current->runId:QString();
        test("B09 重新计算保留上一次运行",solved && !rerun.isEmpty() && original!=rerun &&
             wb->savedRunCount()>1 && wb->activateResultRun(original) && wb->lastSolvedResult()->runId==original,error);
        QTimer showHistory;showHistory.setSingleShot(true);
        bool visited=false;
        QObject::connect(&showHistory,&QTimer::timeout,&window,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog) return;
            auto* table=dialog->findChild<QTableWidget*>("mxResultHistoryTable");
            auto* frame=dialog->findChild<QSpinBox*>("mxRunFrame");
            auto* create=dialog->findChild<QPushButton*>("mxCreatePoseScenario");
            if(!frame || !table || !create) {dialog->reject();return;}
            frame->setValue(frame->maximum());
            dialog->grab().save(out.filePath("history.png"));
            auto* locate=dialog->findChild<QPushButton*>("mxLocateRunFailure");
            visited=table->rowCount()>=2 && create->isEnabled() && locate && locate->isEnabled();
            if (visited) locate->click();
            else dialog->reject();
        });
        closeDialog.start(4000);showHistory.start(200);
        wb->openResultHistory();closeDialog.stop();
        QApplication::processEvents();
        bool openedDrive=false;
        if (auto* panel=window.mainWidget()) {
            panel->grab().save(out.filePath("located-drive.png"));
            for (auto* label:panel->findChildren<QLabel*>())
                if (label->text().contains("驱动")) openedDrive=true;
        }
        test("B09 记录窗口与超时驱动定位",visited && openedDrive);
        window.unEditInfoWindow();
        const auto* r=wb->lastSolvedResult();
        int index=r?int(r->frames.size())-1:-1;
        int newId=wb->createScenarioFromFrame(index,true,false,&error);
        const auto branch=wb->motionDocument().entity("scenarios",newId);
        test("B09 从中断帧新建工况",newId>0 && branch.value("initialPose").toObject().value("runId").toString()==original &&
            !branch.value("sequenceEnabled").toBool(true) && wb->lastSolvedResult()->runId==original,error);
        if(newId>0) {
            bool solvedBranch=wb->runSolveScenario(newId,&error);
            const auto* first=wb->lastSolvedResult();
            const auto* actual=first?channel(*first,"sensors",12,"SensorValue"):nullptr;
            test("B09 中断姿态重装配",solvedBranch && first && first->complete() && actual &&
                 std::abs(actual->values.front()-10)<1.e-5,error+(actual?QString(" 行程 %1").arg(actual->values.front()):QString()));
            test("B09 返回旧工况",wb->activateResultRun(original) && !wb->lastSolvedResult()->complete());
        }
    }
    {
        guard.start(350);
        wb->applyMotionDocumentDirect(slider());
        const bool ran=wb->runSolveScenario(0,&error);
        if(ran) {
            wb->openMotionGeometryPanel();QApplication::processEvents();
            auto* g=window.mainWidget();auto* button=g?g->findChild<QPushButton*>("mxBuildMotionGeometry"):nullptr;
            auto* desc=g?g->findChild<QLabel*>("mxGeometryDetails"):nullptr;
            auto* into=g?g->findChild<QPushButton*>("mxInsertMotionGeometry"):nullptr;
            if(button) button->click();
            QApplication::processEvents();
            if(g)g->grab().save(out.filePath("geometry.png"));
            test("C01 轨迹面板",button && into && desc && desc->text().contains("51 个点") && into->isEnabled(),desc?desc->text():"");
            if(into && into->isEnabled()) {
                auto& a=window.assemblyDocument();
                auto count=[&]{return a.collectSubtreeNodeIds(a.rootNodeId()).size();};
                const auto before=count();
                into->click();
                const auto after=count();
                window.undoStack().undo();
                test("C01 添加至装配与撤销",after>before && count()==before,QString("%1 / %2 / %3").arg(before).arg(after).arg(count()));
            }
        } else test("C01 轨迹面板预求解",false,error);
    }
    {
        guard.start(350);
        auto path=trialData("案例库/01_基础机构与精密传动/04_挖掘装载机铲斗反转四杆防死点寻优/backhoe-bucket-4bar-opt.motion.json");
        NativeMotionDocument d;bool loaded=readNativeMotionDocument(path,d,error);
        if(loaded) {
            wb->applyMotionDocumentDirect(d);wb->openOptimizationPanel(2);
            QApplication::processEvents();
            auto* panel=window.mainWidget();
            auto* inspect=panel?panel->findChild<QPushButton*>("mxStudyEvaluate"):nullptr;
            auto* angle=panel?panel->findChild<QDoubleSpinBox*>("mxStudyMinAngle"):nullptr;
            auto* save=panel?panel->findChild<QPushButton*>("mxSaveStudy"):nullptr;
            auto* summary=panel?panel->findChild<QLabel*>("mxOptBestSummaryLbl"):nullptr;
            auto* apply=panel?panel->findChild<QPushButton*>("mxOptApplyOptimalBtn"):nullptr;
            const bool ready=inspect && angle && summary && save && apply;
            test("C02 寻优面板还原工程设置",ready && angle->value()==38);
            if(ready) {
                angle->setValue(55);inspect->click();QApplication::processEvents();
                panel->grab().save(out.filePath("study.png"));
                test("C02 55° 不许写回",summary->text().contains("48.3056") && !apply->isEnabled(),summary->text());
                save->click();
                const auto block=wb->motionDocument().root.value("motionData").toObject().value("designOptimization").toObject();
                test("C03 保存寻优设置",block.value("config").toObject().value("minAllowedTransmissionDeg").toDouble()==55 &&
                    block.value("config").toObject().value("targetTrajectory").toArray().size()==31 && block.value("variables").toArray().size()==4);
            }
        } else test("C02 载入四杆寻优工程",false,error);
    }
    {
        window.unEditInfoWindow();
        wb->applyMotionDocumentDirect(spatialTieRod());
        wb->openOptimizationPanel(4);
        QApplication::processEvents();
        auto* opt=window.mainWidget();
        auto* run=opt?opt->findChild<QPushButton*>("mxOptExecuteBtn"):nullptr;
        auto* apply=opt?opt->findChild<QPushButton*>("mxOptApplyOptimalBtn"):nullptr;
        auto* info=opt?opt->findChild<QLabel*>("mxOptBestSummaryLbl"):nullptr;
        auto* sel=opt?opt->findChild<QComboBox*>("mxStudySensor"):nullptr;
        bool ready=run && apply && info && sel && sel->currentData().toInt()==1;
        QString message;
        if(ready) {
            run->click();QApplication::processEvents();
            opt->grab().save(out.filePath("rod-optimization.png"));
            message=info->text();
            ready=apply->isEnabled();
            if(ready) apply->click();
        }
        auto x=[&]{return wb->motionDocument().entity("joints",1).value("origin").toObject().value("x").toDouble();};
        const auto optimized=x();
        RigidResult result;
        auto modified=wb->motionDocument();
        StudyRequest req;req.sensor=1;req.boundSensor=true;req.sensorMax=20.;
        StudyMetrics metrics;
        ready=ready && optimized>=42 && optimized<60 && solve(modified,result) &&
            analyzeKinematicStudy(modified,result,req,metrics,error) && metrics.feasible();
        if(ready) {
            window.undoStack().undo();ready=x()==60;
            window.undoStack().redo();ready=ready && x()==optimized;
        }
        test("C03 空间拉杆实际寻优、复算、写回及撤销重做",ready,
             QString("铰点 %1 mm，最大摆角 %2° ").arg(optimized).arg(metrics.sensorMax)+message+" "+error);
        window.unEditInfoWindow();
    }
    {
        bool covered=true;
        for(int count=2;count<=256 && covered;++count) {
            for(int col=0;col<16 && covered;++col)for(int offset:{7,11}) {
                QVector<bool> seen(count,false);
                for(int row=0;row<count;++row) {
                    const int bin=MxMotionUi::latinHypercubeBin(row,col,count,2026,offset);
                    if(bin<0 || bin>=count || seen[bin]) {covered=false;break;}
                    seen[bin]=true;
                }
            }
        }
        test("C05 分层采样 2 至 256 组，每列覆盖各区间且无重复",covered);
    }
    for(const auto& stem:QStringList{"spatial-rod","spatial-fourbar"}) {
        window.unEditInfoWindow();
        const auto src=trialData("docs/examples/measurement/"+stem+".motion.json");
        QString issue;
        auto findBlock=[&]{return wb->motionDocument().root["motionData"].toObject()["designOptimization"].toObject();};
        const bool imported=wb->importMotionModelFile(src,&issue);
        auto* button=window.findChild<QToolButton*>("mxOptResultsRibbon");
        bool ready=imported && button;
        const bool rod=stem=="spatial-rod";
        auto inspect=[&](const QString& suffix,bool allowWrite){
            if(!button || !button->isEnabled())return false;
            button->click();
            for(int i=0;i<3;++i)QApplication::processEvents();
            auto* panel=window.mainWidget();
            auto* dlg=window.findChild<QDialog*>("mxOptReportDialog");
            auto* apply=panel?panel->findChild<QPushButton*>("mxOptApplyOptimalBtn"):nullptr;
            auto* summary=panel?panel->findChild<QLabel*>("mxOptimizationResultSummary"):nullptr;
            auto* tab=dlg?dlg->findChild<QWidget*>("mxOptimizationComparison"):nullptr;
            if(summary) issue+=" "+summary->text();
            issue+=QString(" / %1 %2 %3 %4 %5").arg(!!dlg).arg(!!apply).arg(tab && tab->isVisibleTo(dlg))
                .arg(apply && apply->isEnabled()).arg(!!summary);
            const bool valid=dlg && apply && tab && tab->isVisibleTo(dlg) && allowWrite==apply->isEnabled() && summary &&
                summary->text().contains("已改变")!=allowWrite;
            if(dlg) {
                dlg->grab().save(out.filePath(stem+suffix+".png"));
                if(suffix=="-comparison") {
                    auto* tabs=dlg->findChild<QTabWidget*>("mxOptReportTabs");
                    auto* trial=dlg->findChild<QTableWidget*>("mxOptTrials");
                    test("C05 "+stem+" 逐次评估清单",tabs && trial && trial->rowCount()>0 &&
                        dlg->findChild<QPushButton*>("mxOptReportCsv"));
                    if(tabs)for(int i=1;i<tabs->count();++i) {
                        if(!tabs->isTabVisible(i))continue;
                        tabs->setCurrentIndex(i);QApplication::processEvents();
                        dlg->grab().save(out.filePath(stem+QString("-report-%1.png").arg(i)));
                    }
                }
                dlg->close();
                QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            }
            return valid;
        };
        if(imported && findBlock().contains("result")) {
            ready=ready && inspect("-bundled",true);
            window.unEditInfoWindow();
        }
        if(imported)wb->openOptimizationPanel(4);
        QApplication::processEvents();
        auto* panel=window.mainWidget();
        auto* run=panel?panel->findChild<QPushButton*>("mxOptExecuteBtn"):nullptr;
        if(run)run->click();
        const auto block=findBlock();
        MxMotionUi::OptimizationResult result;
        const auto stored=result.load(block["result"].toObject());
        auto check=stored && result.values.size()==(rod?1:2) && result.evaluations==result.trials.size() &&
            result.baseline.calculated && result.candidate.feasible && result.candidate.objective<result.baseline.objective &&
            result.candidate.samples.size()==201 && result.baseline.samples.size()==201;
        // 不依赖旧文件的兼容读法，直接校验本次写入的末次记录和十二组初值。
        const auto history=block["result"].toObject()["history"].toArray();
        const auto config=block["config"].toObject();
        const auto tail=history.isEmpty()?QJsonObject():history.last().toObject();
        bool trace=check && !history.isEmpty() && tail["evaluations"].toInt()==result.evaluations &&
            tail["iteration"].toInt()<=config["maxIterations"].toInt() &&
            qAbs(tail["objective"].toDouble()-result.candidate.objective)<1.e-12 &&
            qAbs(tail["minTransmissionDeg"].toDouble()-result.candidate.minTransmissionDeg)<1.e-9 &&
            qAbs(tail["trajectoryRmseMm"].toDouble()-result.candidate.trajectoryRmseMm)<1.e-12;
        const int warm=std::clamp(config["doeSampleCount"].toInt(),2,12);
        for(int col=0;col<result.variables.size() && trace;++col) {
            const auto var=result.variables[col].toObject();
            const double lo=var["lowerBound"].toDouble(),hi=var["upperBound"].toDouble();
            QSet<int> used;
            for(int j=0;j<warm;++j) {
                const int index=1+result.variables.size()+j;
                if(index>=result.trials.size()) {trace=false;break;}
                const auto xs=result.trials[index].toObject()["values"].toArray();
                if(xs.size()!=result.variables.size() || !(hi>lo)) {trace=false;break;}
                const int bin=int(std::floor((xs[col].toDouble()-lo)*warm/(hi-lo)));
                if(bin<0 || bin>=warm) {trace=false;break;}
                used.insert(bin);
            }
            trace=trace && used.size()==warm;
        }
        test("C05 "+stem+" 热启动分层、收敛末值与候选方案相符",trace,
             QString("%1 组，末次评估 %2，目标 %3").arg(warm).arg(tail["evaluations"].toInt())
                  .arg(tail["objective"].toDouble(),0,'g',11));
        if(!rod && trace && history.size()>2) {
            auto previous=block["result"].toObject();
            auto earlier=history;
            earlier.removeLast();
            previous["history"]=earlier;
            MxMotionUi::OptimizationResult recovered;
            test("C05 旧工程末轮记录与最终解对齐",recovered.load(previous) &&
                 recovered.history.last().evalCount==result.evaluations &&
                 qAbs(recovered.history.last().objectiveValue-result.candidate.objective)<1.e-12);
        }
        if(rod)check=check && qAbs(result.candidate.sensorMax-15.3366)<.001 && qAbs(result.values[0]-42)<1.e-7;
        if(!rod)check=check && result.candidate.trajectoryRmseMm<.5 && result.candidate.minTransmissionDeg>45 &&
            std::abs(result.values[0]-48)<.5 && std::abs(result.values[1]-72)<.5;
        if(stored) {
            QFile json(out.filePath(stem+"-study.json"));
            const auto bytes=QJsonDocument(block).toJson();
            check=json.open(QIODevice::WriteOnly) && json.write(bytes)==bytes.size() &&
                result.writeCsv(out.filePath(stem+"-study.csv"),issue) && check;
        }
        QFile csvFile(out.filePath(stem+"-study.csv"));
        if(!csvFile.open(QIODevice::ReadOnly))check=false;
        const auto content=QString::fromUtf8(csvFile.readAll());
        check=check && content.contains("项目,单位,原方案,候选方案,差值") &&
            content.contains("序号,计算完成,满足约束,目标值,说明") &&
            (rod || (content.contains("候选方案进度,时间 [s]") && result.candidate.matchedPath.size()==201));
        test("C05 "+stem+" 实算两套响应、保存评估记录与目标",ready && run && check,
            QString("%1 / %2 / %3   ").arg(result.evaluations).arg(result.trials.size()).arg(result.candidate.samples.size())+
            result.summary()+" "+issue);
        window.unEditInfoWindow();
        if(!stored)continue;
        issue.clear();
        const bool review=inspect("-comparison",true);
        test("C05 "+stem+" 关闭后从功能区查看结果并允许复算",review,issue);
        if(review) {
            auto* apply=window.mainWidget()->findChild<QPushButton*>("mxOptApplyOptimalBtn");
            const auto pick=[&](QString name,QVector3D at){
                for(const auto& n:window.assemblyDocument().nodes())if(n.name==name)return n.worldTransform.map(at);
                return QVector3D(-1000,2000,-1);
            };
            const auto positioned=[&](bool changed) {
                const float x=rod?60.f:55.f;
                const QVector3D p(changed?float(result.values.value(0)):x,0,0);
                const QVector3D q(180,40,changed && !rod?float(result.values.value(1)):60.f);
                const auto pin=pick(rod?"球头 A":"十字轴 竖销",{x,0,0});
                const auto socket=pick(rod?"球头 B":"摇臂球头",{180,40,60});
                const auto axis=pick(rod?"空间拉杆 调节杆":"调节杆",{180,40,60})-p;
                return (pin-p).length()<1.e-4 && (socket-q).length()<1.e-4 &&
                    (axis.normalized()-(q-p).normalized()).length()<1.e-5;
            };
            const bool original=positioned(false);
            if(apply)apply->click();
            const bool saved=apply && findBlock()["result"].toObject()["applied"].toBool();
            test("C05 "+stem+" 从保存的结果复算并写回",saved);
            if(saved) {
                auto path=out.filePath(stem+"-applied.zip");
                const bool moved=positioned(true);
                const bool wrote=wb->exportMotionModelFile(path,&issue);
                if(auto* v=wb->hostBindings().primaryViewport) {
                    v->fitAll();QApplication::processEvents();
                    v->grabFramebufferImage().save(out.filePath(stem+"-adjusted.png"));
                }
                window.undoStack().undo();
                const bool reset=positioned(false) && !findBlock()["result"].toObject()["applied"].toBool();
                window.undoStack().redo();
                const bool redone=positioned(true);
                window.undoStack().undo();
                test("C05 "+stem+" 销轴、球头和分段连杆与参数同一次撤销重做",original && moved && reset && redone && positioned(false),
                     QString("原始 %1 写回 %2 撤销 %3 重做 %4").arg(original).arg(moved).arg(reset).arg(redone));
                window.unEditInfoWindow();
                const bool opened=wrote && wb->importMotionModelFile(path,&issue);
                const bool replay=opened && positioned(true) && findBlock()["result"].toObject()["applied"].toBool();
                if(opened)window.undoStack().undo();
                test("C05 "+stem+" 重开调整后装配不重复移动",replay && positioned(false),issue);
            }
        }
        window.unEditInfoWindow();
        auto changed=wb->motionDocument();
        auto data=changed.root["motionData"].toObject();
        auto sensorArray=data["sensors"].toArray();
        auto se=sensorArray.first().toObject();se["name"]="变更测量";
        sensorArray[0]=se;data["sensors"]=sensorArray;changed.root["motionData"]=data;
        wb->applyMotionDocumentDirect(changed);
        issue.clear();
        test("C05 "+stem+" 模型已变只允许查看历史结果",inspect("-history",false),issue);
        window.unEditInfoWindow();
    }
    {
        const auto path=trialData("docs/examples/json_templates/02_contact_nonlinear_curves.motion.json");
        bool loaded=wb->importMotionModelFile(path,&error);
        auto d=wb->motionDocument();
        if(loaded) {
            auto sc=d.entity("scenarios",1);
            sc["endTime"]=.04;
            Bridge::upsertEntity(d,"scenarios",sc);
            Bridge::upsertEntity(d,"sensors",{{"id",82},{"enabled",true},{"name","触地法向力"},{"sensorType","Output"},
                {"sourceType","contacts"},{"sourceId",1},{"variable","NormalForce"}});
            Bridge::upsertEntity(d,"sensors",{{"id",83},{"enabled",true},{"name","接触载荷校核"},{"sensorType","Expression"},
                {"variable","Expression"},{"expression","CT1_NormalForce - S82"},{"outputUnit","N"}});
            wb->applyMotionDocumentDirect(d);
            bool valid=wb->runSolveScenario(1,&error);
            const auto* result=wb->lastSolvedResult();
            const auto* n=valid && result?channel(*result,"contacts",1,"NormalForce"):nullptr;
            const auto* s=n?channel(*result,"sensors",82,"SensorValue"):nullptr;
            const auto* delta=s?channel(*result,"sensors",83,"SensorValue"):nullptr;
            double peak=n && !n->values.empty()?*std::max_element(n->values.begin(),n->values.end()):0.;
            test("A09 真实接触与公式同一记录",valid && n && s && delta && result->complete() &&
                n->values==s->values && peak>0. && std::all_of(delta->values.begin(),delta->values.end(),[](double x){return std::abs(x)<1.e-8;}) &&
                checkPhysicalInput("prev(CT1_NormalForce,0[N])","N",d,&error),QString("接触峰 %1 N ").arg(peak)+error);
        } else test("A09 接触工况加载",false,error);
    }
    {
        guard.start(350);
        auto file=trialData("docs/examples/json_templates/04_mechatronics_hydraulics_pid.motion.json");
        bool loaded=wb->importMotionModelFile(file,&error);
        if(loaded) {
            auto d=wb->motionDocument();
            auto sc=d.entity("scenarios",1);
            sc["endTime"]=.02;
            Bridge::upsertEntity(d,"scenarios",sc);
            Bridge::upsertEntity(d,"sensors",{{"id",76},{"name","A 腔压力"},{"enabled",true},{"sensorType","Output"},
                {"sourceType","hydraulicCylinders"},{"sourceId",1},{"variable","PressureA"}});
            Bridge::upsertEntity(d,"sensors",{{"id",77},{"name","电机输入功率"},{"enabled",true},{"sensorType","Expression"},
                {"variable","Expression"},{"expression","EM1_Current*EM1_Voltage"},{"outputUnit","W"}});
            Bridge::upsertEntity(d,"sensors",{{"id",78},{"name","液压功率"},{"enabled",true},{"sensorType","Expression"},
                {"variable","Expression"},{"expression","S76*HC1_FlowA"},{"outputUnit","W"}});
            wb->applyMotionDocumentDirect(d);
            const bool ran=wb->runSolveScenario(1,&error);
            const auto* r=wb->lastSolvedResult();
            bool valid=ran && r && r->complete() && r->frames.size()>4;
            double worst=0.;
            if(valid) {
                const auto* p=channel(*r,"hydraulicCylinders",1,"PressureA");
                const auto* q=channel(*r,"hydraulicCylinders",1,"FlowA");
                const auto* current=channel(*r,"electricMotors",1,"Current");
                const auto* volts=channel(*r,"electricMotors",1,"Voltage");
                const auto* a=channel(*r,"sensors",76,"SensorValue");
                const auto* b=channel(*r,"sensors",77,"SensorValue");
                const auto* c=channel(*r,"sensors",78,"SensorValue");
                valid=p && q && current && volts && a && b && c && a->values==p->values;
                if(valid) for(size_t k=0;k<r->frames.size();++k) {
                    worst=std::max(worst,std::abs(p->values[k]*q->values[k]*1000/60.-c->values[k]));
                    worst=std::max(worst,std::abs(current->values[k]*volts->values[k]-b->values[k]));
                }
                ResultChannel replay;
                valid=valid && replayMeasurement(d,d.entity("sensors",78),*r,replay,error) && c->values==replay.values;
            }
            test("机电液实算读数与回放",valid && worst<1.e-6,error+QString(" 最大误差 %1 W").arg(worst));
            // 用滑台的当前坐标定义推杆行程，用上一步压力控制泵转速。积分过程中不得推进反馈历史。
            Bridge::upsertEntity(d,"sensors",{{"id",79},{"name","滑台位置"},{"enabled",true},
                {"sensorType","BodyDisplacement"},{"variable","Position"},{"componentMode","Y"},{"targetBodyId",2}});
            const QString command="0.13[m] + 0.5 * (S79_Y - 200[mm])";
            const QString rpm="1440[rpm] + prev(S76,2[MPa]) * 2[rpm/MPa]";
            auto set=[&](const QString& kind,const QString& field,const QString& expr) {
                auto row=d.entity(kind,1); row[field]=expr;
                Bridge::upsertEntity(d,kind,row);
            };
            set("hydraulicComponents","speedExpression",rpm);
            set("powerSupplies","voltageExpression","270000[mV]");
            set("inverters","commandExpression","300[rpm]");
            Bridge::upsertEntity(d,"sensors",{{"id",80},{"name","指令转速"},{"enabled",true},{"sensorType","Output"},
                {"sourceType","hydraulicComponents"},{"sourceId",1},{"variable","ControlSignal"}});
            Bridge::upsertEntity(d,"sensors",{{"id",81},{"name","推杆指令"},{"enabled",true},{"sensorType","Expression"},
                {"variable","Expression"},{"expression","EMA1_ControlSignal"},{"outputUnit","mm"}});
            wb->applyMotionDocumentDirect(d);
            wb->openMultiphysicsEntityPanel("emaActuators",1);
            QApplication::processEvents();
            auto* panel=window.mainWidget();
            auto* start=panel?panel->findChild<QToolButton*>("mxMpFunction_commandExpression"):nullptr;
            bool viewed=false,edited=false;
            if(start && start->isEnabled()) {
                guard.stop();
                QTimer outer,inner;
                outer.setSingleShot(true);inner.setSingleShot(true);
                QObject::connect(&inner,&QTimer::timeout,&window,[&] {
                    auto* dlg=window.findChild<QDialog*>("mxMeasurementFunction");
                    if(!dlg) dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    auto* formula=dlg?dlg->findChild<QPlainTextEdit*>("mxFunctionExpression"):nullptr;
                    auto* ok=dlg?dlg->findChild<QPushButton*>("mxAcceptFunction"):nullptr;
                    if(!ok || !formula) {if(dlg) dlg->reject();return;}
                    formula->setPlainText("7[N]");
                    const bool rejected=!ok->isEnabled();
                    formula->setPlainText(command);
                    viewed=rejected && ok->isEnabled();
                    if(viewed) ok->click();else dlg->reject();
                });
                QObject::connect(&outer,&QTimer::timeout,&window,[&] {
                    auto* box=window.findChild<QDialog*>("mxCommandFunctionDialog");
                    if(!box) box=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    auto* fn=box?box->findChild<QPushButton*>("mxModelFunctionEditor"):nullptr;
                    auto* buttons=box?box->findChild<QDialogButtonBox*>():nullptr;
                    auto* ok=buttons?buttons->button(QDialogButtonBox::Ok):nullptr;
                    if(!fn || !ok) {if(box) box->reject();return;}
                    inner.start(120);
                    fn->click();
                    QApplication::processEvents();
                    box->grab().save(out.filePath("actuator-input.png"));
                    if(viewed) ok->click();else box->reject();
                });
                outer.start(120);closeDialog.start(4000);start->click();
                closeDialog.stop();guard.start(350);
                edited=wb->motionDocument().entity("emaActuators",1)["commandExpression"]==command;
            }
            test("机电液指令函数编辑与量纲拦截",viewed && edited,
                 QString("面板 %1 函数 %2 写入 %3").arg(start!=nullptr).arg(viewed).arg(edited));
            window.unEditInfoWindow();
            set("emaActuators","commandExpression",command);
            test("机电液反馈依赖与删除保护",measurementIsInput(d,76) && measurementIsInput(d,79) &&
                 !expressionDependents(d,"sensors",79).isEmpty() && !expressionDependents(d,"sensors",76).isEmpty());
            wb->applyMotionDocumentDirect(d);
            error.clear();
            const bool coupled=wb->runSolveScenario(1,&error);
            auto* rec=coupled?wb->lastSolvedResult():nullptr;
            bool consistent=rec && rec->complete() && rec->frames.size()>=5;
            double distanceErr=0,historyErr=0,delta=0;
            if(consistent) {
                auto get=[&](int id){return channel(*rec,"sensors",id,"SensorValue");};
                const auto *p=get(76),*y=get(79),*pump=get(80),*stroke=get(81);
                const auto *inv=channel(*rec,"inverters",1,"ControlSignal"),*act=channel(*rec,"emaActuators",1,"ControlSignal");
                consistent=p && y && pump && stroke && inv && act && y->components==3 && pump->unit=="rpm" && act->unit=="mm" &&
                    act->values==stroke->values && inv->unit=="rpm" && pump->values.size()==rec->frames.size();
                if(consistent) for(size_t i=0;i<rec->frames.size();++i) {
                    const double expected=130.+.5*(y->values[3*i+1]-200.);
                    delta=std::max(delta,std::abs(expected-130.));
                    distanceErr=std::max(distanceErr,std::abs(stroke->values[i]-expected));
                    historyErr=std::max(historyErr,std::abs(pump->values[i]-1440.-2.*(i?p->values[i-1]:2.)));
                }
                ResultChannel replay;
                consistent=consistent && replayMeasurement(d,d.entity("sensors",81),*rec,replay,error) &&
                    replay.values==stroke->values && delta>1.e-9;
            }
            test("机电液双向指令与前一压力采样",consistent && distanceErr<1.e-6 && historyErr<1.e-6,
                 QString("行程变化 %1 mm 坐标误差 %2 mm 上一步误差 %3 rpm ").arg(delta).arg(distanceErr).arg(historyErr)+error);
            if(consistent) writeNativeMotionDocument(out.filePath("actuator-feedback.motion.json"),d,error,true);
            set("emaActuators","commandExpression","5[N]");
            NativeMotionInput wrong;
            RigidResult failed;
            std::unordered_map<uint32_t,MxMesh::PartMeshData> noMeshes;
            error.clear();
            bool rejected=!Bridge::prepareMotionInput(window.assemblyDocument(),noMeshes,d,1,wrong,error) ||
                solveNativeMotion(wrong,failed,error)!=SolveStatus::Completed;
            test("机电液错误行程单位在计算前被拒绝",rejected && error.contains("量纲") && failed.frames.empty(),error);
        } else test("导入机电液试验模型",false,error);
    }
    {
        // 从有界边或面中点以 10 mm/s 滑行，0.5 s 正好到达实体端点。
        window.unEditInfoWindow();
        wb->clearModel(1);
        auto& a=window.assemblyDocument();
        a.resetToEmptyAssembly("有限滑道");
        const auto block=BRepPrimAPI_MakeBox(gp_Pnt(0,0,-10),gp_Pnt(10,10,0)).Shape();
        const auto support=a.addCustomShapePart(0,"滑道",block,QMatrix4x4(),QColor("#829aae"));
        const auto* node=a.node(support);
        const auto* proto=node?a.prototype(node->protoId):nullptr;
        int edge=-1,face=-1;
        if(proto) {
            for(int i=1;i<=proto->faceMap.Extent();++i) {
                GProp_GProps p;
                BRepGProp::SurfaceProperties(proto->faceMap(i),p);
                if(p.CentreOfMass().Distance(gp_Pnt(5,5,0))<1.e-8) face=i;
            }
            for(int i=1;i<=proto->edgeMap.Extent();++i) {
                GProp_GProps p;
                BRepGProp::LinearProperties(proto->edgeMap(i),p);
                if(p.CentreOfMass().Distance(gp_Pnt(5,0,0))<1.e-8) edge=i;
            }
        }
        for(bool onFace:{false,true}) {
            auto d=slider();
            Bridge::removeEntity(d,"drives",0);
            Bridge::removeEntity(d,"scalarForces",4);
            Bridge::removeEntity(d,"bodies",2);
            auto b=d.entity("bodies",1);
            b["centerOfMass"]=xyz(5,5,5);b["initialVelocity"]=xyz(10,0,0);
            Bridge::upsertEntity(d,"bodies",b);
            auto j=d.entity("joints",0);
            j["name"]="滑道末端";
            j["jointType"]=onFace?"PointOnSurface":"PointOnCurve";
            j["origin"]=xyz(5,onFace?5:0,0);
            j[onFace?"surfaceFaceIds":"curveEdgeIds"]=QJsonArray{onFace?face:edge};
            Bridge::upsertEntity(d,"joints",j);
            auto sc=d.entity("scenarios",0);
            sc["endTime"]=1.;sc["stepSize"]=.01;
            Bridge::upsertEntity(d,"scenarios",sc);
            d.bodyPartBindings[0]={int(support)};
            RigidResult r;
            bool ok=face>0 && edge>0 && solve(d,r);
            const double last=r.frames.empty()?-1.:r.frames.back().seconds;
            const auto event=r.events.isEmpty()?QJsonObject():r.events.last().toObject();
            ok=ok && r.termination==ResultTermination::GeometryBoundary && r.frames.size()==51 &&
                std::abs(last-.5)<1.e-9 && std::abs(r.attemptedTime-.51)<1.e-9 &&
                event["sourceType"]=="joints" && event["sourceId"].toInt(-1)==0 && event["event"]=="几何越界";
            for(const auto& c:r.channels) ok=ok && c.values.size()==r.frames.size()*c.components;
            double x=-1.;
            for(const auto& f:r.frames) for(const auto& state:f.bodies) if(state.bodyId==1) {
                x=state.positionMm[0];
                ok=ok && std::abs(x-(5.+10.*f.seconds))<1.e-7;
            }
            test(onFace?"B08 有限面终点":"B08 有限边终点",ok && std::abs(x-10.)<1.e-7,
                QString("%1 帧，截止 %2 s，尝试 %3 s，末帧位置 %4 mm ").arg(r.frames.size()).arg(last)
                    .arg(r.attemptedTime).arg(x)+error+r.diagnostics.join(" ").right(135));
        }
    }
    {
        // 右侧偏置 100 mm 的平面，面积 50 × 40 mm²，外法向 +Z。
        window.unEditInfoWindow();
        wb->clearModel(1);
        auto& a=window.assemblyDocument();
        a.resetToEmptyAssembly("压力试件");
        QMatrix4x4 xf;
        xf.translate(100,0,0);
        const auto part=BRepPrimAPI_MakeBox(gp_Pnt(-25,-20,0),gp_Pnt(25,20,2)).Shape();
        const auto plate=a.addCustomShapePart(0,"平板",part,xf,QColor("#4B96B0"));
        MeasurementFixture fixture{a};
        fixture.balance();
        const auto* node=a.node(plate);
        const auto* proto=node?a.prototype(node->protoId):nullptr;
        MxGeo::SmartPickHit hit;
        if(proto) {
            hit.instanceNodeId=plate;hit.protoId=node->protoId;hit.topoKind=MxGeo::TopoKind::Face;
            for(int k=1;k<=proto->faceMap.Extent();++k) {
                GProp_GProps g;
                BRepGProp::SurfaceProperties(proto->faceMap(k),g);
                if(std::abs(g.CentreOfMass().Z()-2.)<1.e-8) hit.subShapeIndex=k;
            }
            hit.worldHitPoint=QVector3D(119,3,2);
        }
        auto d=flexBeam();
        Bridge::removeEntity(d,"autoFlexBodies",1);
        Bridge::removeEntity(d,"drives",0);
        auto body=d.entity("bodies",1);
        body["mass"]=2.;body["name"]="偏心平板";body["centerOfMass"]=xyz(100,0,1);
        body["inertia"]=QJsonArray{500.,650.,1000.,0.,0.,0.};
        Bridge::upsertEntity(d,"bodies",body);
        auto joint=d.entity("joints",0);
        joint["jointType"]="Fixed";joint["name"]="平板支座";
        Bridge::upsertEntity(d,"joints",joint);
        auto sc=d.entity("scenarios",0);
        sc["name"]="平面均布压力";sc["endTime"]=.005;sc["stepSize"]=.0001;
        sc["usePreset"]=true;sc["presetMode"]="AUTO";
        Bridge::upsertEntity(d,"scenarios",sc);
        Bridge::upsertEntity(d,"vectorForces",{{"id",5},{"enabled",true},{"name","平板压力"},{"bodyId",1},
            {"actionPoint",xyz(100)},{"direction",xyz(0,0,1)},{"loadType","Force"},{"magnitudeMode","Constant"},{"magnitude",10.}});
        Bridge::upsertEntity(d,"sensors",{{"id",41},{"name","法向合力 Z"},{"enabled",true},{"sensorType","Expression"},
            {"expression","VF5_ForceI_Z"},{"variable","Expression"},{"outputUnit","N"}});
        d.bodyPartBindings[0]=fixture.fixed;
        d.bodyPartBindings[1]={int(plate)};
        d.root["measurementView"]=QJsonObject{{"viewportLabels",true},{"watched",QJsonArray{"sensors/41/SensorValue/0","joints/0/JointReactionTorque/1"}}};
        wb->applyMotionDocumentDirect(d);
        wb->openVectorForceOrBushingPanel(5);
        QApplication::processEvents();
        auto* panel=window.mainWidget();
        auto* type=panel?panel->findChild<QComboBox*>("mxLoadKind"):nullptr;
        auto* pick=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mxPressureFace"):nullptr;
        auto* press=panel?panel->findChild<MxFunctions::mCalcLineEdit*>("mxPressureValue"):nullptr;
        auto* flip=panel?panel->findChild<QCheckBox*>("mxPressureReverse"):nullptr;
        auto* mode=panel?panel->findChild<QComboBox*>("mxPressureMode"):nullptr;
        auto* fn=panel?panel->findChild<MxUi::MxExprBuilderWidget*>("mxPressureExpression"):nullptr;
        auto* summary=panel?panel->findChild<QLabel*>("mxPressureSummary"):nullptr;
        const bool ready=hit.isValid() && type && type->findData("Pressure")>=0 && pick && press && flip && mode && fn && summary;
        test("P01 平面压力拾取入口",ready);
        if(ready) {
            type->setCurrentIndex(type->findData("Pressure"));
            pick->setHits({hit},&a,true);
            press->setValue(.01);
            QMetaObject::invokeMethod(press,"editingFinished",Qt::DirectConnection);
            QApplication::processEvents();
            panel->grab().save(out.filePath("pressure.png"));
            const auto check=[&](const QString& name,double expected) {
                const auto current=wb->motionDocument();
                const auto load=current.entity("vectorForces",5);
                const auto point=load.value("actionPoint").toObject();
                RigidResult result;
                const bool run=solve(current,result);
                const double force=last(result,"sensors",41,"SensorValue");
                const double support=last(result,"joints",0,"JointReactionForce");
                const double moment=last(result,"joints",0,"JointReactionTorque",1);
                const bool pass=run && result.complete() && std::abs(load["pressureAreaMm2"].toDouble()-2000)<1.e-8 &&
                    std::abs(point["x"].toDouble()-100.)<1.e-8 && std::abs(point["y"].toDouble())<1.e-8 &&
                    std::abs(point["z"].toDouble()-2.)<1.e-8 && load["directionMode"]=="BodyFixed" &&
                    std::abs(force-expected)<1.e-7 && std::abs(support+expected)<1.e-7 &&
                    std::abs(moment-expected*100.)<1.e-6;
                test("P01 "+name,pass,QString("合力 %1 N 支座 %2 N 反力矩 %3 N·mm ").arg(force).arg(support).arg(moment)+
                     error+summary->text().replace('\n'," "));
                return pass;
            };
            const auto base=wb->motionDocument();
            if(check("0.01 MPa × 2000 mm²，随体形心和取矩点",-20.)) {
                const auto package=out.filePath("平面压力.zip");
                test("P01 面压力工程打包",wb->exportMotionModelFile(package,&error),error);
                test("P01 测力臂 STEP",a.exportStepFile(out.filePath("pressure-balance.step"),a.rootNodeId(),error),error);
            }
            flip->setChecked(true);
            check("压力反向",20.);
            mode->setCurrentIndex(1);
            fn->applyEditedExpression("10[kPa]+2[MPa/s]*t");
            check("压力函数换算与随时间加载",40.);
            const auto ramp=wb->motionDocument();
            // 线性化欧拉用步中点载荷推进，算法反力按该时间层校核。智能推荐按收敛的步末平衡校核。
            for(double h:{0.,.0001,.00005}) {
                auto m=ramp;
                auto cfg=m.entity("scenarios",0);
                if(h>0.) {cfg["stepSize"]=h;cfg["usePreset"]=false;cfg["integratorType"]="EULER_IMPLICIT_LINEARIZED";}
                Bridge::upsertEntity(m,"scenarios",cfg);
                RigidResult r;
                const bool ok=solve(m,r);
                auto f=channel(r,"sensors",41,"SensorValue"),j=channel(r,"joints",0,"JointReactionForce");
                auto tau=channel(r,"joints",0,"JointReactionTorque");
                const auto count=r.frames.size();
                bool valid=ok && r.complete() && count==(h>0. && h<.0001?101:51) && f && j && tau &&
                    f->values.size()==count && j->values.size()==count*3 && tau->values.size()==count*3;
                double err=0.,shift=0.;
                if(valid) for(size_t i=0;i<count;++i) {
                    const double t=r.frames[i].seconds,end=20.+4000.*t,step=end-(i?4000.*h*.5:0.);
                    err=std::max({err,std::abs(f->values[i]-end),std::abs(j->values[i*3+2]+step),
                        std::abs(tau->values[i*3+1]/100.-step)});
                    shift=std::max(shift,std::abs(j->values[i*3+2]+end));
                }
                test("P01 变压力全程载荷、支反力及力矩时间层",valid && err<1.e-7 && std::abs(shift-4000.*h*.5)<1.e-7,
                     QString("%1 帧 %2 算法误差 %3 N 同时刻差 %4 N ").arg(h>0.?QString::number(h):"自动").arg(count).arg(err).arg(shift)+error);
            }
            fn->applyEditedExpression("10[N]");
            NativeMotionInput in;
            test("P01 压力量纲不相容时阻止求解",!prepare(wb->motionDocument(),in),error);
            {
                auto wing=base;
                auto load=base.entity("vectorForces",5);
                for(auto key:{"pressureMPa","pressureExpression","velocityCurve","velocityCurveLaw"})load.remove(key);
                load["loadType"]="Aerodynamic";load["magnitudeMode"]="Constant";
                load["aerodynamics"]=QJsonObject{{"cl",.5},{"cd",.1},{"windMS",xyz(100)},{"densityKgM3",1.2},{"referenceAreaM2",.002}};
                Bridge::upsertEntity(wing,"vectorForces",load);
                auto measure=wing.entity("sensors",41);measure["expression"]="VF5_Fz";
                Bridge::upsertEntity(wing,"sensors",measure);
                RigidResult r;
                const bool valid=solve(wing,r);
                test("P02 直接拾取平面施加升阻力",valid && r.complete() &&
                     std::abs(last(r,"sensors",41,"SensorValue")-6.)<1.e-7 &&
                     std::abs(last(r,"vectorForces",5,"Drag")-1.2)<1.e-7 &&
                     std::abs(last(r,"joints",0,"JointReactionForce")+6.)<1.e-6,
                     QString("升力 %1 N 阻力 %2 N ").arg(last(r,"sensors",41,"SensorValue")).arg(last(r,"vectorForces",5,"Drag"))+error);
            }
            auto missing=base;
            auto force=missing.entity("vectorForces",5);
            auto ref=force.value("pressureFace").toObject();ref["signature"]="lost";force["pressureFace"]=ref;
            Bridge::upsertEntity(missing,"vectorForces",force);
            test("P01 面变更禁止复用旧面积",!prepare(missing,in) && error.contains("受压面"),error);
            force.remove("pressureFace");
            Bridge::upsertEntity(missing,"vectorForces",force);
            test("P01 拒绝缺少受压面的残留压力输入",!prepare(missing,in) && error.contains("受压面"),error);
            const bool prepared=prepare(base,in);
            if(prepared) {
                force=in.document.entity("vectorForces",5);
                force["pressureMPa"]=.02;
                Bridge::upsertEntity(in.document,"vectorForces",force);
            }
            RigidResult altered;
            test("P01 求解快照与受压面不一致时阻止直接复用",prepared &&
                 solveNativeMotion(in,altered,error)!=SolveStatus::Completed && error.contains("平面压力"),error);
            window.unEditInfoWindow();
            wb->applyMotionDocumentDirect(base);
            wb->openVectorForceOrBushingPanel(5);
            QApplication::processEvents();
            panel=window.mainWidget();
            type=panel?panel->findChild<QComboBox*>("mxLoadKind"):nullptr;
            pick=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mxPressureFace"):nullptr;
            test("P01 已选面和压力模式重编辑",type && type->currentData()=="Pressure" && pick && pick->hits().size()==1);
            window.unEditInfoWindow();
            // 非对称孔洞偏置 10 mm，绕 Y 轴 90°，原 +Z 外法向转为 +X。
            {
                auto sample=d;
                auto userLoad=sample.entity("vectorForces",5);
                userLoad["bodyId"]=0;userLoad["actionBodyId"]=0;
                userLoad["loadType"]="Aerodynamic";
                userLoad["directionMode"]="BodyFixed";
                userLoad["actionPoint"]=xyz(8.,21.,37.);
                userLoad["direction"]=xyz(0.,1.,0.);
                userLoad["aerodynamics"]=QJsonObject{{"referenceAreaM2",.23},{"densityKgM3",1.2},{"cl",.45},{"cd",.05},{"windMS",xyz(40)}};
                Bridge::upsertEntity(sample,"vectorForces",userLoad);
                wb->applyMotionDocumentDirect(sample);wb->openVectorForceOrBushingPanel(5);finishLayout();
                auto* form=window.mainWidget();
                auto* src=form?form->findChild<QComboBox*>("mxAeroAreaMode"):nullptr;
                auto* inputArea=form?form->findChild<MxFunctions::mCalcLineEdit*>("mxAeroArea"):nullptr;
                auto* surface=form?form->findChild<MxUi::MxTopoPickRowWidget*>("mxPressureFace"):nullptr;
                bool restored=src && inputArea && surface && src->currentIndex()==0;
                QString detail;
                if(restored){
                    src->setCurrentIndex(1);surface->setHits({hit},&a,true);finishLayout();
                    const auto picked=wb->motionDocument().entity("vectorForces",5);
                    form->grab().save(out.filePath("aero-picked.png"));
                    src->setCurrentIndex(0);finishLayout();
                    const auto back=wb->motionDocument().entity("vectorForces",5);
                    restored=picked["bodyId"]==1 && picked.contains("pressureFace") &&
                        back["bodyId"]==0 && !back.contains("pressureFace") && back["actionPoint"]==userLoad["actionPoint"] &&
                        back["direction"]==userLoad["direction"] && std::abs(inputArea->value()-.23)<1.e-9 &&
                        std::abs(back["aerodynamics"].toObject()["referenceAreaM2"].toDouble()-.23)<1.e-9;
                    detail=QString("选面 %1 恢复 %2 面积 %3").arg(picked["bodyId"].toInt(-1)).arg(back["bodyId"].toInt(-1)).arg(inputArea->text());
                    form->grab().save(out.filePath("aero-manual.png"));
                }
                test("P02 改拾另一运动体受力面后恢复手动作用体、作用点、法向和面积",restored,detail);
                window.unEditInfoWindow();wb->applyMotionDocumentDirect(base);
            }
            const auto hole=BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(10,0,-1),gp_Dir(0,0,1)),5.,4.).Shape();
            const auto thin=BRepAlgoAPI_Cut(part,hole).Shape();
            QMatrix4x4 spin;
            spin.translate(20,40,60);
            spin.rotate(90,0,1,0);
            const auto newId=a.addCustomShapePart(0,"带孔板",thin,spin,QColor("#737dac"));
            const auto* it=a.node(newId);
            const auto* geom=it?a.prototype(it->protoId):nullptr;
            MxGeo::SmartPickHit top,wall;
            if(geom) for(int i=1;i<=geom->faceMap.Extent();++i) {
                const auto f=TopoDS::Face(geom->faceMap(i));
                auto choice=hit;
                choice.instanceNodeId=newId;choice.protoId=it->protoId;choice.subShapeIndex=i;
                GProp_GProps props;
                BRepGProp::SurfaceProperties(f,props);
                if(BRepAdaptor_Surface(f).GetType()==GeomAbs_Cylinder) wall=choice;
                if(std::abs(props.CentreOfMass().Z()-2.)<1.e-8) top=choice;
            }
            auto bound=base;
            bound.bodyPartBindings[1]={int(newId)};
            auto net=bound.entity("vectorForces",5);
            net["pressureFace"]=MxMotionCore::measurementSurfaceReference(a,top);
            const bool projected=MxMotionCore::applyPlanarPressure(a,bound,net,error);
            const double removed=25.*std::acos(-1.),area=2000.-removed;
            const auto p=net.value("actionPoint").toObject();
            test("P01 带孔面扣除偏置圆孔后按装配位姿变换形心与法向",projected &&
                std::abs(net.value("pressureAreaMm2").toDouble()-area)<1.e-6 &&
                std::abs(net.value("magnitude").toDouble()-.01*area)<1.e-7 &&
                std::abs(p["x"].toDouble()-22.)<1.e-5 && std::abs(p["y"].toDouble()-40.)<1.e-5 &&
                std::abs(p["z"].toDouble()-60.-10.*removed/area)<1.e-5 &&
                std::abs(net.value("direction").toObject()["x"].toDouble()+1.)<1.e-6,
                QString("净面积 %1 mm²，形心 Z %2 mm ").arg(net.value("pressureAreaMm2").toDouble()).arg(p["z"].toDouble())+error);
            net["pressureFace"]=MxMotionCore::measurementSurfaceReference(a,wall);
            test("P01 孔壁为曲面时拒绝等效为平面压力",!MxMotionCore::applyPlanarPressure(a,bound,net,error) && error.contains("曲面"),error);
            net["pressureFace"]=MxMotionCore::measurementSurfaceReference(a,top);
            Bridge::upsertEntity(bound,"autoFlexBodies",flexBeam().entity("autoFlexBodies",1));
            test("P01 拒绝向柔性体套用刚体合力",!MxMotionCore::applyPlanarPressure(a,bound,net,error) && error.contains("柔性体"),error);
        }
    }
    {
        guard.start(350);
        window.unEditInfoWindow();
        auto& a=window.assemblyDocument();
        wb->clearModel(1);
        a.resetToEmptyAssembly("导向销间隙试验台");
        QMatrix4x4 first,second;
        first.translate(100,0,0);second.translate(35,20,40);
        const auto pin=MeasurementFixture::guidePin();
        const auto ref=a.addCustomShapePart(0,"销轴",MeasurementFixture::cyl(0,0,-16,3.,16.),first,QColor("#5993AB"));
        const auto mov=a.addCustomShapePart(0,"销轴",pin,second,QColor("#D99B51"));
        MeasurementFixture fixture{a};fixture.guide();
        MxGeo::DatumObject datum;datum.name="轴端测量系";datum.kind=MxGeo::DatumKind::Csys;datum.originWorld={100,0,6};datum.visible=false;datum.halfWidthMm=10.f;datum.halfHeightMm=10.f;
        const auto did=a.addDatumObject(datum);
        MxGeo::AssemblyMateConstraint m;
        m.kind=MxGeo::AssemblyMateKind::Concentric;
        m.movingNodeId=mov; m.referenceNodeId=ref;
        m.name="轴向偏置"; m.axialOffsetEnabled=true; m.offsetOrAngle=6;
        {
            using F=MxGeo::AnalyticFeatureMeta::FeatureKind;
            auto hitFor=[&](uint32_t id,F kind) {
                MxGeo::SmartPickHit hit;
                hit.instanceNodeId=id;hit.protoId=a.node(id)->protoId;hit.topoKind=MxGeo::TopoKind::Face;
                const auto* proto=a.prototype(hit.protoId);
                for(int i=1;proto && i<int(proto->faceMeta.size());++i) {
                    const auto& f=proto->faceMeta[i];
                    if(f.kind!=kind || (kind==F::Cylinder && std::abs(f.radius-3.)>.01))continue;
                    hit.worldHitPoint=a.node(id)->worldTransform.map(f.origin+QVector3D(id==mov?3.f:-3.f,0,0));
                    hit.subShapeIndex=i;break;
                }
                return hit;
            };
            const auto cylinderA=hitFor(mov,F::Cylinder),cylinderB=hitFor(ref,F::Cylinder);
            const auto planeA=hitFor(mov,F::Plane),planeB=hitFor(ref,F::Plane);
            auto position=[&](uint32_t id){return a.node(id)->worldTransform.map(QVector3D());};
            const auto originA=position(mov),originB=position(ref);
            auto* panel=MxUi::openAdvancedCadModelingPanel(&window,MxUi::ModelingCommandKind::AssemblyMate);
            QApplication::processEvents();
            auto* left=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mate_moving"):nullptr;
            auto* right=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mate_reference"):nullptr;
            auto* swap=panel?panel->findChild<QPushButton*>("mate_swap"):nullptr;
            auto* hint=panel?panel->findChild<QLabel*>("mate_diagnosis"):nullptr;
            bool ok=left && right && swap && hint && cylinderA.subShapeIndex && cylinderB.subShapeIndex;
            if(ok) {
                left->setHits({cylinderA},&a,true);right->setHits({cylinderA},&a,true);
                ok=!panel->okButton()->isEnabled() && hint->text().contains("同一零件");
                right->setHits({cylinderB},&a,true);
                ok=ok && panel->okButton()->isEnabled() && hint->text().contains("同轴") &&
                    std::abs(position(mov).x()-100.)<1.e-5f && a.assemblyMates().empty();
                finishLayout();panel->grab().save(out.filePath("mate-auto.png"));
                swap->click();ok=ok && position(mov)==originA && std::abs(position(ref).x()-35.)<1.e-5f;
                swap->click();
                left->setHits({planeA},&a,true);right->setHits({planeB},&a,true);
                ok=ok && hint->text().contains("贴合") && panel->okButton()->isEnabled();
            }
            const auto details=hint?hint->text():QString();
            window.unEditInfoWindow();QApplication::processEvents();
            test("A02 选面自动配合、交换组件、同件保护和取消恢复",ok && originA==position(mov) && originB==position(ref)
                 && a.assemblyMates().empty(),details);
        }
        const auto mid=a.addAssemblyMate(m,error);
        auto position=[&](uint32_t node) {return a.node(node)?a.node(node)->worldTransform.map(QVector3D()):QVector3D(-1,-1,-1);};
        auto located=[&](float offset){return (position(mov)-QVector3D(100,0,offset)).length()<1.e-5f &&
            (position(ref)-QVector3D(100,0,0)).length()<1.e-5f;};
        test("A02 同名销轴同轴偏置",mid && located(6),error);
        {
            QString issue;
            const bool ruleOk=MxMateJoints::checkRules(issue);
            test("A02 配合转副的轴向、端面、点重合、重复及绑定保护",ruleOk,issue);
            auto sample=MxMateJoints::fixture(int(mov),int(ref));
            const auto list=MxMateJoints::fromAssembly(a,sample);
            const bool built=list.size()==1 && list.first().type=="Revolute" &&
                (list.first().origin-QVector3D(100,0,6)).length()<1.e-5f &&
                MxMateJoints::appendSelected(sample,list,{0},issue) &&
                sample.entity("joints",0)["axis"].toObject()["z"].toDouble()==1. &&
                !MxMateJoints::fromAssembly(a,sample).first().allowed();
            test("A02 同名销轴按当前安装位置建副并禁止重复",built,issue);
        }
        {
            MxUi::openComponentPlacement(&window);
            auto* panel=dynamic_cast<MxUi::MxActionPanelFrame*>(window.mainWidget());
            auto* pick=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mxMoveParts"):nullptr;
            auto* x=panel?panel->findChild<QLineEdit*>("mxMoveDX"):nullptr;
            auto* rz=panel?panel->findChild<QLineEdit*>("mxMoveRZ"):nullptr;
            auto* origin=panel?panel->findChild<QComboBox*>("mxMoveCenterMode"):nullptr;
            auto* preview=panel?panel->findChild<QCheckBox*>("mxMovePreview"):nullptr;
            auto* reset=panel?panel->findChild<QPushButton*>("mxMoveReset"):nullptr;
            auto* label=panel?panel->findChild<QLabel*>("mxMoveStatus"):nullptr;
            bool good=pick && x && rz && origin && preview && reset && label;
            QString info;
            if(good) {
                auto item=[&](uint32_t node) {
                    MxGeo::SmartPickHit hit;hit.instanceNodeId=node;hit.protoId=a.node(node)->protoId;
                    hit.topoKind=MxGeo::TopoKind::Part;hit.subShapeIndex=1;return hit;
                };
                auto shifted=[&](float dx) {
                    return (position(mov)-QVector3D(100+dx,0,6)).length()<1.e-4 &&
                           (position(ref)-QVector3D(100+dx,0,0)).length()<1.e-4;
                };
                auto edited=[](QLineEdit* edit,QString text){
                    edit->setText(text);QMetaObject::invokeMethod(edit,"editingFinished");QApplication::processEvents();
                };
                pick->setHits({item(mov)},&a,true);
                edited(x,"5 N");
                good=!panel->okButton()->isEnabled() && located(6);
                edited(x,"3 mm");
                good=good && !panel->okButton()->isEnabled() && located(6) && label->text().contains("配合");
                info+=label->text();
                pick->setHits({item(ref)},&a,true);
                edited(x,"1.2 cm");
                good=good && panel->okButton()->isEnabled() && shifted(12) && label->text().contains("随配合");
                finishLayout();panel->grab().save(out.filePath("mate-follower.png"));
                info+=" / "+label->text();
                preview->click();good=good && located(6);
                preview->click();good=good && shifted(12);
                reset->click();good=good && located(6);
                pick->setHits({item(ref),item(mov)},&a,true);
                origin->setCurrentIndex(1);
                edited(rz,"90 deg");
                auto rotated=[&]{return (position(ref)-QVector3D(0,100,0)).length()<1.e-4 &&
                        (position(mov)-QVector3D(0,100,6)).length()<1.e-4;};
                info+=" / "+label->text();
                finishLayout();panel->grab().save(out.filePath("mate-rotation.png"));
                const bool ready=rotated() && panel->applyButton()->isEnabled();
                good=good && ready;
                if(ready) {
                    panel->applyButton()->click();good=good && rotated();
                    window.unEditInfoWindow();QApplication::processEvents();
                    window.undoStack().undo();good=good && located(6);
                    window.undoStack().redo();good=good && rotated();
                    window.undoStack().undo();
                }
            }
            window.unEditInfoWindow();QApplication::processEvents();
            test("A04 精确移动、成组旋转、单位、随动配合与原位撤销",good && located(6),info);
            const auto start=a.node(ref)->worldTransform;
            const auto linked=a.node(mov)->worldTransform;
            auto wrong=linked;wrong.translate({0,5,0});
            const auto denied=MxUi::commitGizmoPlacement(&window,mov,linked,wrong);
            auto target=start;target.translate({0,0,5});
            const auto accepted=MxUi::commitGizmoPlacement(&window,ref,start,target);
            bool correct=denied.contains("配合") && accepted.contains("随动") && qAbs(position(mov).z()-11)<1.e-4;
            if(a.node(ref)->worldTransform!=start)window.undoStack().undo();
            test("A04 操纵器拒绝违反配合，移动参考件时从动件跟随",correct && located(6),denied+" / "+accepted);
        }
        m.name="冲突的轴向偏置";m.offsetOrAngle=12;
        test("A02 冲突恢复原位",!a.addAssemblyMate(m,error) && error.contains("冲突") &&
            located(6) && a.assemblyMates().size()==1,error);
        auto model=slider();
        Bridge::removeEntity(model,"bodies",2);
        model.bodyPartBindings[0]=fixture.fixed;
        model.bodyPartBindings[0].append(int(ref));
        model.bodyPartBindings[1]={int(mov)};
        auto pinBody=model.entity("bodies",1);
        GProp_GProps properties;
        BRepGProp::VolumeProperties(pin,properties);
        const auto inertia=properties.MatrixOfInertia();
        constexpr double steelKgMm3=7.85e-6;
        const auto center=float(properties.CentreOfMass().Z()+6.);
        const auto pinMass=properties.Mass()*steelKgMm3;
        pinBody["centerOfMass"]=xyz(100,0,center);pinBody["mass"]=pinMass;
        pinBody["inertia"]=QJsonArray{inertia(1,1)*steelKgMm3,inertia(2,2)*steelKgMm3,inertia(3,3)*steelKgMm3,0.,0.,0.};
        Bridge::upsertEntity(model,"bodies",pinBody);
        auto guide=model.entity("joints",0);guide["axis"]=xyz(0,0,1);guide["origin"]=xyz(100,0,6);
        Bridge::upsertEntity(model,"joints",guide);
        auto lowering=model.entity("drives",0);lowering["expression"]="-40[mm/s]*t";
        Bridge::upsertEntity(model,"drives",lowering);
        auto load=model.entity("scalarForces",4);
        load["bodyIId"]=1;load["localI"]=xyz(100,0,34);load["localJ"]=xyz(100,0,50);
        load["forceFunction"]="8[N]+2[N/mm]*(6[mm]-S13)";
        Bridge::upsertEntity(model,"scalarForces",load);
        auto length=model.entity("sensors",12);
        length["name"]="上销中心高度";
        length["pointA"]=QJsonObject{{"bodyId",0},{"localPos",xyz(100)}};
        Bridge::upsertEntity(model,"sensors",length);
        MxGeo::SmartPickHit hit;
        hit.instanceNodeId=mov;hit.protoId=a.node(mov)->protoId;hit.topoKind=MxGeo::TopoKind::Face;
        const auto* movingPin=a.prototype(hit.protoId);
        for(int k=1;movingPin && k<=movingPin->faceMap.Extent();++k) {
            GProp_GProps g;BRepGProp::SurfaceProperties(movingPin->faceMap(k),g);
            if(std::abs(g.CentreOfMass().Z())<1.e-8 && g.Mass()>20.) hit.subShapeIndex=k;
        }
        hit.worldHitPoint={100,0,6};
        auto linked=[&](QJsonObject record,const char* kind,const char* field,float z) {
            const auto link=MxMotionCore::motionCadReference(a,model,hit,{100,0,z});
            record["cadReferences"]=QJsonObject{{field,link}};
            Bridge::upsertEntity(model,kind,record);
        };
        linked(pinBody,"bodies","centerOfMass",center);
        linked(guide,"joints","origin",6);
        linked(load,"scalarForces","localI",34);
        model.root["measurementView"]=QJsonObject{{"viewportLabels",true},{"watched",QJsonArray{"sensors/13/SensorValue/0","scalarForces/4/SignedForce/0"}}};
        const auto identity=MxMotionCore::measurementSurfaceReference(a,hit);
        auto face=model.entity("sensors",12);
        face["id"]=13;face["name"]="轴端间隙";face["variable"]="SurfaceDistance";
        face["surfaceRef"]=identity;
        Bridge::upsertEntity(model,"sensors",face);
        wb->applyMotionDocumentDirect(model);
        {
            wb->openSensorEditorPanel(13);
            finishLayout();
            auto* panel=window.mainWidget();
            auto* quantity=panel?panel->findChild<QComboBox*>("mxDistanceQuantity"):nullptr;
            auto* faceB=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mxMeasureFaceB"):nullptr;
            auto* edgeB=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mxMeasureEdgeB"):nullptr;
            auto* clear=faceB?faceB->findChild<QToolButton*>():nullptr;
            auto& hub=MxUi::MxPickTargetHub::instance();
            auto sensor=[&]{return wb->motionDocument().entity("sensors",13);};
            auto matches=[&]{
                const auto current=sensor();
                return current["surfaceRef"].toObject()==identity && !identity.isEmpty() &&
                    current["pointB"].toObject()["bodyId"].toInt(-1)==1 && faceB->hits().size()==1;
            };
            const bool ready=quantity && faceB && edgeB && clear && !faceB->isHidden() && edgeB->isHidden() &&
                quantity->currentData()=="SurfaceDistance" && matches();
            bool reset=false,repicked=false,filtered=false,restored=false,solved=false;
            if(ready) {
                clear->click();
                reset=faceB->hits().empty() && sensor()["surfaceRef"].toObject().isEmpty() &&
                    sensor()["surfaceTriangles"].toArray().isEmpty() && hub.isActiveOwner(faceB);
                repicked=hub.dispatchViewportHit(a,hit,0.f) && matches();
                quantity->setCurrentIndex(quantity->findData("PointEdgeDistance"));
                filtered=faceB->isHidden() && !edgeB->isHidden() && hub.isActiveOwner(edgeB) &&
                    hub.activeFilter()==MxRender::PickFilterMode::EdgeOnly &&
                    !hub.dispatchViewportHit(a,hit,0.f) && sensor()["surfaceRef"].toObject().isEmpty();
                quantity->setCurrentIndex(quantity->findData("SurfaceDistance"));
                finishLayout();
                restored=matches() && !hub.isActiveOwner(edgeB) &&
                    panel->grab().save(out.filePath("guide-pin-measure-face.png"));
                RigidResult checked;
                const bool ran=solve(wb->motionDocument(),checked);
                const auto* gap=ran?channel(checked,"sensors",13,"SensorValue"):nullptr;
                solved=gap && gap->values.size()==51 && std::abs(gap->values.front()-6.)<1.e-7 &&
                    std::abs(gap->values.back()-2.)<1.e-7;
            }
            test("A02 端面拾取、清除、边面过滤与恢复复算",ready && reset && repicked && filtered && restored && solved,
                QString("初始 %1 清除 %2 重选 %3 过滤 %4 恢复 %5 复算 %6 %7")
                    .arg(ready).arg(reset).arg(repicked).arg(filtered).arg(restored).arg(solved).arg(error));
            window.unEditInfoWindow();
            QApplication::processEvents();
            // 后续打包、重开和撤销检查继续使用原始夹具。
            wb->applyMotionDocumentDirect(model);
        }
        error.clear();
        const auto package=out.filePath("装配 轴端间隙.zip");
        auto* save=window.findChild<QAction*>("mxSaveMotionPackage");
        test("A02 保存菜单与快捷键",save && save->shortcut()==QKeySequence(QKeySequence::Save)
            && window.findChild<QToolButton*>("QuickSaveBtn"));
        test("A02 工程保存拒绝非 ZIP 后缀",!window.saveMotionPackage(package+".step",&error)
            && !QFileInfo::exists(package+".step"));
        error.clear();
        const bool written=window.saveMotionPackage(package,&error);
        test("A02 工程打包",written,error);
        test("A02 轴端间隙 STEP",a.exportStepFile(out.filePath("guide-pin.step"),a.rootNodeId(),error),error);
        if (written) {
            QTemporaryDir unpack;
            QString file; QSet<QString> names;
            NativeMotionDocument raw;
            bool read=unpack.isValid() && MxMotionCore::extractMotionArchive(package,unpack.path(),names,file,error)
                && readNativeMotionDocument(file,raw,error);
            MxGeo::AssemblyDocumentSnapshot snap;
            snap.rootNodeId=523;
            QFile change(unpack.filePath("assembly/index.json"));
            const bool changed=change.open(QIODevice::Append) && change.write(" ")==1; change.close();
            const bool rejected=read && changed && !MxMotionCore::readMotionPackageFolder(unpack.path(),raw,snap,error);
            test("A02 损坏清单不替换工作区",rejected && snap.rootNodeId==523 && error.contains("校验"),error);
            a.resetToEmptyAssembly("另一工程");
            wb->applyMotionDocumentDirect(slider());
            error.clear();
            const bool loaded=window.openProjectOrCadFile(package);
            bool restored=loaded && located(6) && a.assemblyMate(mid) && a.assemblyMate(mid)->axialOffsetEnabled &&
                a.datums().size()==1 && a.datums().front().datumId==did && wb->motionDocument().bodyPartBindings==model.bodyPartBindings
                && a.node(mov)->name==a.node(ref)->name;
            test("A02 同名实例、配合、基准和运动绑定重开",restored,error);
            if(restored) {
                const auto token=MxMotionCore::measurementSurfaceReference(a,hit);
                RigidResult result;
                const bool ran=solve(wb->motionDocument(),result);
                const auto* distance=ran?channel(result,"sensors",13,"SensorValue"):nullptr;
                test("A02 重开测量引用与实际求解",identity==token && !identity.isEmpty() && distance &&
                    distance->values.size()==51 && std::abs(distance->values.front()-6.)<.0001 && std::abs(distance->values.back()-2.)<.0001,
                    error+QString(" hash=%1 distance=%2").arg(identity==token).arg(distance?distance->values[0]:-1));
                const auto* ra=ran?channel(result,"sensors",13,"RulerPointA"):nullptr;
                const auto* rb=ran?channel(result,"sensors",13,"RulerPointB"):nullptr;
                bool flags=ra && rb && ra->values.size()==153 && rb->values.size()==153;
                if(flags) {
                    QFile csv(out.filePath("guide-pin-ruler.csv"));
                    flags=csv.open(QIODevice::WriteOnly);
                    QTextStream stream(&csv);stream.setRealNumberPrecision(14);
                    stream<<"time[s],Ax[mm],Ay[mm],Az[mm],Bx[mm],By[mm],Bz[mm],gap[mm]\n";
                    for(int i=0;i<51;++i) {
                        double square=0;
                        stream<<result.frames[i].seconds;
                        for(int j=3*i;j<3*i+3;++j) {
                            const auto diff=ra->values[j]-rb->values[j];
                            square+=diff*diff;
                            stream<<','<<ra->values[j];
                        }
                        for(int j=3*i;j<3*i+3;++j) stream<<','<<rb->values[j];
                        stream<<','<<distance->values[i]<<'\n';
                        flags=flags && std::abs(std::sqrt(square)-distance->values[i])<1.e-7 &&
                             std::abs(rb->values[3*i+2]-6.+40.*result.frames[i].seconds)<1.e-7;
                    }
                }
                test("A02 上下销端面标尺随动、逐帧两端坐标",flags,error);
                window.undoStack().undo(); const bool old=a.totalLeafInstanceCount()==0 && wb->motionDocument().bodyPartBindings.isEmpty();
                window.undoStack().redo();
                test("A02 重开撤销/重做", old && located(6) && wb->motionDocument().bodyPartBindings==model.bodyPartBindings);
                auto* edit=MxUi::openEditAssemblyMatePanel(&window,mid);
                QApplication::processEvents();
                auto* offset=edit?edit->findChild<QLineEdit*>("mate_offset"):nullptr;
                auto* check=edit?edit->findChild<QCheckBox*>("mate_axial"):nullptr;
                bool ready=offset && check && check->isChecked() && edit->okButton();
                if(ready) {
                    offset->setText("1.2 cm");QMetaObject::invokeMethod(offset,"editingFinished");
                    QApplication::processEvents();
                    auto* preview=edit->findChild<QCheckBox*>("mate_preview");
                    auto* reset=edit->findChild<QPushButton*>("mate_reset");
                    auto* hint=edit->findChild<QLabel*>("mate_diagnosis");
                    edit->grab().save(out.filePath("mate-edit.png"));
                    bool compare=preview && reset && hint && located(12) && hint->text().contains("12 mm");
                    if(compare) {
                        preview->click();compare=located(6);
                        preview->click();compare=compare && located(12);
                        reset->click();compare=compare && located(6);
                        offset->setText("4 V");QMetaObject::invokeMethod(offset,"editingFinished");
                        compare=compare && located(6) && !edit->okButton()->isEnabled();
                        offset->setText("1.2 cm");QMetaObject::invokeMethod(offset,"editingFinished");
                    }
                    test("A02 修改前后比较、重置和量纲保护",compare);
                    edit->okButton()->click();QApplication::processEvents();
                    const bool after=located(12);
                    window.undoStack().undo(); const bool undone=located(6);
                    window.undoStack().redo(); ready=after && undone && located(12);
                }
                test("A02 面板 6 → 12 mm 及撤销重做",ready,QString("Z=%1").arg(position(mov).z()));
                auto tied=wb->motionDocument();
                auto joint=tied.entity("joints",0);
                joint["origin"]=xyz(100,0,12);
                const auto link=MxMotionCore::motionCadReference(a,tied,hit,{100,0,12});
                joint["cadReferences"]=QJsonObject{{"origin",link}};
                Bridge::upsertEntity(tied,"joints",joint);
                auto load=tied.entity("scalarForces",4);
                load["bodyIId"]=1;load["localI"]=xyz(100,0,12);load["localJ"]=xyz();
                load["cadReferences"]=QJsonObject{{"localI",link}};
                Bridge::upsertEntity(tied,"scalarForces",load);
                wb->applyMotionDocumentDirect(tied);
                error.clear();
                const bool solved=wb->runSolveScenario(0,&error);
                auto same=[&](double z) {
                    const auto& cur=wb->motionDocument();
                    return cur.entity("joints",0)["origin"].toObject()["z"].toDouble()==z &&
                           cur.entity("scalarForces",4)["localI"].toObject()["z"].toDouble()==z;
                };
                const bool initialOK=solved && same(12) && !wb->isHistoricalResult();
                window.undoStack().undo();
                const bool moved=located(6) && same(6) && wb->isHistoricalResult();
                window.undoStack().redo();
                test("A03 配合联动与历史状态",initialOK && moved && located(12) && same(12) && !wb->isHistoricalResult(),
                    error+QString(" initial=%1 moved=%2").arg(initialOK).arg(moved));
                const auto full=a.captureSnapshot();
                const auto swapped=a.addCustomShapePart(0,"销轴",BRepPrimAPI_MakeCylinder(4.,28.).Shape(),first,Qt::red);
                const bool replaced=a.setNodePrototypeId(mov,a.node(swapped)->protoId);
                NativeMotionInput input;
                auto diagnosed=[&]() {
                    const bool ok=!prepare(wb->motionDocument(),input);
                    return ok && error.contains("锁销导轨") && error.contains("AC 载荷") && error.contains("轴端间隙");
                };
                const bool caught=replaced && diagnosed();
                test("A03 换面逐项诊断",caught,error);
                a.restoreSnapshot(full);
                const bool deleted=window.deleteAssemblyNodesWithUndo({mov});
                const bool all=deleted && diagnosed();
                test("A03 删除实例逐项诊断",all,error);
                if (deleted) window.undoStack().undo();
                const bool healthy=located(12) && prepare(wb->motionDocument(),input);
                const auto body=wb->motionDocument().entity("bodies",1);
                test("A03 撤销后恢复引用与自定义质量",healthy && same(12) && body["isCustomMassProps"].toBool() &&
                    std::abs(body["mass"].toDouble()-pinMass)<1.e-12 && body["inertia"]==pinBody["inertia"] &&
                    std::abs(body["centerOfMass"].toObject()["z"].toDouble()-center-6.)<1.e-5,
                    error+QString(" %1 kg  Z=%2 mm  期望 %3").arg(body["mass"].toDouble()).arg(body["centerOfMass"].toObject()["z"].toDouble()).arg(center+6.));

            }
        }
    }
    {
        const auto beam=flexBeam();
        auto flex=beam.entity("autoFlexBodies",1);
        flex["frequencyCutoffHz"]=1200.;
        flex["rayleighAlpha"]=9.0;
        flex["rayleighBeta"]=.00013;
        auto settings=NativeFlexSettings::read(flex);
        settings.write(flex);
        test("F02 阻尼字段兼容",flex.value("rayleighMass").toDouble()==9. &&
             flex.value("rayleighStiffness").toDouble()==.00013 && flex.value("freqCutoff").toDouble()==1200.);
        double baseTail=0;
        for(int i=0;i<4;++i) {
            auto trial=beam;
            settings.dampingType=i==3?1:2;
            settings.ratio=.04;
            settings.mass=i==1?24.:0.;settings.stiffness=i==2?.0004:0.;
            settings.write(flex);Bridge::upsertEntity(trial,"autoFlexBodies",flex);
            NativeMotionDocument again;
            RigidResult result;
            const auto file=out.filePath(QString("beam-%1.motion.json").arg(i));
            const bool ok=writeNativeMotionDocument(file,trial,error,true) && readNativeMotionDocument(file,again,error)
                && solve(again,result) && !result.flexBodies.empty() && result.complete();
            if (!ok) {test("F02 动态求解",false,error);continue;}
            const auto& f=result.flexBodies.front();
            const auto& hz=f.modalBasis.frequenciesHz;
            const auto& modes=f.modalCoordinates;
            double peak=0, tail=0;
            QFile trace(out.filePath(QString("beam-%1.csv").arg(i)));
            trace.open(QIODevice::WriteOnly);
            for (size_t k=0;k<modes.size();++k) {
                const double t=result.frames.at(k).seconds;
                trace.write(QByteArray::number(t));
                for (const double q:modes[k]) {
                    trace.write(","+QByteArray::number(q,'g',12));
                    peak=std::max(peak,std::abs(q));
                    if(t>.12) tail=std::max(tail,std::abs(q));
                }
                trace.write("\n");
            }
            if(i==0)baseTail=tail;
            double relative=1.;
            if(!hz.empty() && !modes.empty() && !modes[0].empty()) {
                constexpr double h=.0001;
                const double w=6.2831853071795864769*hz.front(),dh=2*w*h*settings.dampingRatio(hz.front());
                double sum=0,norm=0;
                for(size_t k=100;k+1<modes.size() && k<=400;++k) {
                    const double q=modes.at(k).at(0);
                    const double diff=(1+dh+w*w*h*h)*modes.at(k+1).at(0)-(2+dh)*q+modes.at(k-1).at(0);
                    sum+=diff*diff;norm+=q*q;
                }
                if(norm>0)relative=std::sqrt(sum/norm);
            }
            const bool valid=relative<1.e-6 && peak>1.e-14 && !hz.empty() && modes.size()==result.frames.size() && f.modalBasis.cutoffHz==1200. &&
                hz.back()<=1200. && f.modalBasis.diagnostics.contains(settings.description()) &&
                (i==0 || tail<.92*baseTail);
            test(QString("F02 自由衰减 %1").arg(i),valid,QString("f1=%1 Hz，峰值 %2，末段 %3，%4").arg(hz.empty()?-1:hz.front())
                .arg(peak).arg(tail).arg(f.modalBasis.diagnostics.join(" | "))+QString(" 离散方程相对残差 %1").arg(relative));
        }
    }
    {
        using namespace MxMotionCore;
        using Q=FlexDynamicQuantity;
        RigidResult result;
        result.frames.resize(2);
        result.frames[1].seconds=.25;
        RigidFlexResult sample;
        sample.referenceNodes={0,0,0, 1,0,0, 0,1,0, 0,0,1, 2,0,0, 3,0,0, 2,1,0, 2,0,1};
        sample.tetrahedra={0,1,2,3,4,5,6,7};
        sample.nodePositions={sample.referenceNodes,sample.referenceNodes};
        sample.modalBasis.shapes.assign(48,0.);
        sample.modalBasis.shapes[6]=1;
        sample.modalBasis.shapes[31]=1;
        sample.modalBasis.frequenciesHz={100,200};
        sample.sourceNodeIds={11,12,13,14,51,52,53,54};
        sample.modalCoordinates={{.005,.001},{.010,.002}};
        sample.bodyId=2;
        result.flexBodies.push_back(sample);
        sample.modalCoordinates={{.1,.02},{.03,.09}};
        sample.bodyId=9;
        result.flexBodies.push_back(sample);
        sample.tetrahedra.clear();
        sample.bodyId=10;
        result.flexBodies.push_back(sample);
        std::vector<MxFlexStressEvaluator> evaluators(3);
        for(int i=0;i<3;++i) evaluators[i].build(result.flexBodies[i],1000.,0.);
        FlexFieldEnvelope field;
        field.scan(result,evaluators,Q::VonMisesStress);
        auto peak=field.peak(result,evaluators,-1);
        const auto& b=field.bodies[1];
        test("F03 全部柔体峰值",peak.valid && peak.incompleteCoverage && peak.includedBodies==2 && peak.selectedBodies==3 &&
             peak.flexIndex==1 && peak.bodyId==9 && peak.peakFrameIndex==0 && peak.nodeNumber==11 &&
             peak.valueSeries==QVector<double>{100,30} && !field.bodies.back().hasData(),QString("ID=%1，%2 MPa，%3/%4 构件")
             .arg(peak.bodyId).arg(peak.peakAbsSignedValue).arg(peak.includedBodies).arg(peak.selectedBodies));
        auto end=evaluators[1].evaluateVirtualGauge(result.flexBodies[1],result.frames,Q::VonMisesStress,4);
        test("F03 单帧与节点包络",end.valueSeries==QVector<double>{20,90} && b.hasData() && b.values[0]==100 && b.values[4]==90 &&
             b.frames[0]==0 && b.frames[4]==1 && field.peak(result,evaluators,0).peakFrameIndex==1 &&
             !field.peak(result,evaluators,2).valid,QString("帧1 (100,20)，帧2 (30,90)，包络 (%1,%2)").arg(b.values[0]).arg(b.values[4]));
        QString path=out.filePath("峰值包络.csv");
        QFile csv(path);
        const bool written=field.exportCsv(result,-3,path,error) && csv.open(QIODevice::ReadOnly);
        const auto table=written?csv.readAll().trimmed().split('\n'):QList<QByteArray>{};
        test("F03 包络节点源号与时刻",written && table.size()==18 && table[13].startsWith("9,0,51,5,2,0,0,90,0.25,2,2,2,") &&
             table[17].split(',').size()==13 && table[17].contains("缺少有效数据"),error);
        result.flexBodies[1].modalCoordinates[1][1]=-.17;
        result.flexBodies[0].nodePositions.resize(1);
        field.scan(result,evaluators,Q::StressXX);
        peak=field.peak(result,evaluators,1);
        test("F03 有符号峰值与缺帧",peak.valid && peak.peakAbsSignedValue==-170 && peak.peakFrameIndex==1 && peak.nodeNumber==51 &&
             !peak.incompleteCoverage && field.peak(result,evaluators,0).incompleteCoverage && field.bodies[0].validFrames==1);
    }
    {
        auto trial=flexBeam();
        wb->applyMotionDocumentDirect(trial);
        const bool success=wb->runSolveScenario(0,&error);
        if(success) wb->openAnimationAndContourPanel(true);
        QApplication::processEvents();
        auto* dlg=window.findChild<QWidget*>("mMotionAnimationPanel");
        auto* button=dlg?dlg->findChild<QPushButton*>("mxMotionFlexEnvelope"):nullptr;
        auto* jump=dlg?dlg->findChild<QPushButton*>("motionJumpFlexPeakBtn"):nullptr;
        auto* post=wb->hostBindings().postRenderState;
        if(button) button->click();
        QApplication::processEvents();
        const auto g=wb->flexPeak();
        test("F03 动画面板全时程包络",success && g.valid && g.peakAbsSignedValue>0. && g.peakFrameIndex>0 && wb->flexEnvelopeVisible() &&
             post && post->legendHud.quantityTitle.contains("峰值包络") && post->measurementLabels.empty() &&
             !post->deformedFlexBatches.empty() && wb->exportFlexEnvelope(out.filePath("梁应力.csv"),error),
             QString("峰值 %1 MPa · #%2 · %3 s ").arg(g.peakAbsSignedValue).arg(g.nodeNumber).arg(g.peakTimeSec)+error);
        if(dlg) dlg->grab().save(out.filePath("stress-panel.png"));
        if(jump) jump->click();
        test("F03 峰值帧回跳",success && jump && !wb->flexEnvelopeVisible() && wb->currentAnimationFrameIndex()==g.peakFrameIndex &&
             post && !post->legendHud.quantityTitle.contains("包络") && std::abs(g.peakAbsSignedValue-post->legendHud.maxValue)<1.e-5);
        auto* stamp=dlg?dlg->findChild<QLabel*>("mxAnimTimeReadout"):nullptr;
        test("F03 细步长峰值帧保留十分之一毫秒",stamp &&
             stamp->text().contains(QString::number(g.peakTimeSec,'f',4)+" s"),stamp?stamp->text():QString());
        window.unEditInfoWindow();
        // 同一真实时刻，力矩从驱动标记移到指定世界点，对比输出的六个分量。
        bool transferred=false;
        double residual=0;
        if (success && g.valid) {
            std::vector<NativeLoadSample> samples;
            const NativeLoadSource drive{"drives",0};
            NativeLoadExportOptions options;
            options.frames=NativeLoadFrames::Specified;options.frameIndex=g.peakFrameIndex;
            options.useTargetPoint=true;options.targetPointMm={13.,-31.,8.};
            QString load=out.filePath("梁峰值载荷.csv");
            QFile file(load);
            if (nativeLoadSeries(*wb->lastPreparedInput(),*wb->lastSolvedResult(),drive,options.end,samples,error) &&
                exportNativeLoads(load,*wb->lastPreparedInput(),*wb->lastSolvedResult(),drive,options,error) && file.open(QIODevice::ReadOnly)) {
                auto fields=file.readAll().trimmed().split('\n').back().split(',');
                const auto& sample=samples.at(options.frameIndex);
                if (fields.size()==16 && fields.at(3).toInt()==g.peakFrameIndex) {
                    double norm=0;
                    for(int i=0;i<3;++i) {
                        const int j=(i+1)%3, k=(i+2)%3;
                        auto r=[&](int a){return sample.pointMm[a]-options.targetPointMm[a];};
                        const double moment=sample.torqueNmm[i]+r(j)*sample.forceN[k]-r(k)*sample.forceN[j];
                        residual=std::max({residual,std::abs(fields.at(10+i).toDouble()-sample.forceN[i]),
                                           std::abs(fields.at(13+i).toDouble()-moment)});
                        norm+=std::abs(sample.forceN[i]);
                    }
                    transferred=residual<1.e-8 && norm>1.e-9;
                }
            }
        }
        test("F04 实测峰值帧力矩移轴",transferred,QString("最大分量残差 %1 ").arg(residual)+error);
        NativeMotionInput input;
        auto row=trial.entity("autoFlexBodies",1);
        auto mesh=row.value("mesh").toObject();
        QJsonArray ids;
        for(int i=0;i<28;++i) ids.append(12345+i*2);
        mesh["nodeIds"]=ids;row["mesh"]=mesh;
        Bridge::upsertEntity(trial,"autoFlexBodies",row);
        RigidFlexResult inspected;
        if (prepare(trial,input) && inspectNativeFlexModes(input,1,inspected,error)==SolveStatus::Completed &&
            !inspected.modalBasis.frequenciesHz.empty()) {
            QStringList hz;
            for(auto v:inspected.modalBasis.frequenciesHz) hz<<QString::number(v,'g',16);
            QFile reference(out.filePath("beam-modes.txt"));
            if(reference.open(QIODevice::WriteOnly|QIODevice::Truncate)) reference.write(hz.join('\n').toUtf8());
            const auto& source=input.geometry->flexBodies.at(0);
            for (QString ext:{"bdf","inp"}) {
                FlexDeckSummary summary;
                const auto path=out.filePath("beam-modes."+ext);
                const bool ok=exportFlexModalDeck(source,path,summary,error);
                test("F04 完整计算模型 "+ext,ok && std::abs(summary.massKg-.05652)<1.e-10 && summary.nodes==28 && summary.cells==36 &&
                     summary.fixed==4 && summary.modes==4 && inspected.sourceNodeIds.size()==28,
                     summary.description()+error+" | "+hz.join(", "));
                if (ok) {
                    const int id=wb->importExternalFeMeshToAutoFlex(path,-1,false,&error);
                    const auto loaded=wb->motionDocument().entity("autoFlexBodies",id);
                    const auto back=loaded.value("mesh").toObject();
                    const auto mat=loaded.value("material").toObject();
                    test("F04 模型重开 "+ext,id>=0 && back.value("nodes").toArray().size()==28 &&
                         back.value("tetrahedra").toArray().size()==36 && back.value("nodeIds").toArray()==ids &&
                         std::abs(mat.value("density").toDouble()-7.85e-6)<1.e-15 && mat.value("youngModulus").toDouble()==206. &&
                         loaded.value("attachGroups")==row.value("attachGroups") && loaded.value("modeCount").toInt()==4,error);
                    if (id>=0) window.undoStack().undo();
                }
            }
        } else test("F04 模态模型准备",false,error);
        row["frequencyCutoffHz"]=120.;row["freqCutoff"]=120.;
        Bridge::upsertEntity(trial,"autoFlexBodies",row);
        wb->applyMotionDocumentDirect(trial);
        wb->openAutoFlexEditorPanel(1);
        QApplication::processEvents();
        auto* autoPanel=window.findChild<QWidget*>("mMotionAutoFlexPanel");
        auto* suggest=autoPanel?autoPanel->findChild<QPushButton*>("mxFlexSuggestModes"):nullptr;
        auto* apply=autoPanel?autoPanel->findChild<QPushButton*>("mxFlexAdoptModes"):nullptr;
        auto* advice=autoPanel?autoPanel->findChild<QLabel*>("mxFlexModeAdvice"):nullptr;
        if (suggest) suggest->click();
        finishLayout();
        auto reason=advice?advice->text():QString();
        auto* stats=autoPanel?autoPanel->findChild<QLabel*>("mxAutoFlexMeshStatsLbl"):nullptr;
        auto fits=[](QLabel* widget) {
            return widget && widget->isVisible() && widget->height()>=widget->heightForWidth(widget->width());
        };
        const bool reachable=apply && apply->isEnabled() && apply->isVisible() &&
            apply->visibleRegion().boundingRect().contains(apply->rect()) &&
            autoPanel->childAt(apply->mapTo(autoPanel,apply->rect().center()))==apply;
        test("F02 建议、统计和采用按钮完整可见",fits(stats) && fits(advice) && reachable &&
             reason.contains("复算关键响应"),QString("统计 %1 建议 %2 按钮 %3").arg(fits(stats)).arg(fits(advice)).arg(reachable));
        if (autoPanel) autoPanel->grab().save(out.filePath("modal-advice.png"));
        if (reachable && apply->property("count").toInt()==2) {
            for(auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
                QMouseEvent click(type,QPointF(apply->rect().center()),Qt::LeftButton,
                                  type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(apply,&click);
            }
        }
        test("F02 频带建议与采用",reason.contains("建议保留 2 阶") &&
            wb->motionDocument().entity("autoFlexBodies",1)["modeCount"].toInt()==2,reason);
        window.unEditInfoWindow();
        row["attachGroups"]=QJsonArray{0,1,2,3};Bridge::upsertEntity(trial,"autoFlexBodies",row);
        test("F01 结构错误的节点组",!prepare(trial,input) && error.contains("逐组"),error);
    }
    {
        auto d=flexBeam();
        Bridge::removeEntity(d,"drives",0);
        auto j=d.entity("joints",0);
        j["name"]="上铰"; j["jointType"]="Revolute";
        Bridge::upsertEntity(d,"joints",j);
        j["id"]=1;j["name"]="侧铰"; j["axis"]=xyz(1,0,0);
        auto other=d.entity("bodies",0);other["id"]=2;other["name"]="另一铰座";
        Bridge::upsertEntity(d,"bodies",other);
        j["baseBodyId"]=2;
        Bridge::upsertEntity(d,"joints",j);
        auto f=d.entity("autoFlexBodies",1);
        f["interfaceMode"]="Independent";
        f.remove("attachGroups");
        Bridge::upsertEntity(d,"autoFlexBodies",f);
        NativeMotionInput trial;
        const auto plan=planFlexInterfaces(d,f);
        const bool review=plan.needsReview && plan.attachments.size()==2 && !prepare(d,trial);
        test("F01 同点异轴异构件等待确认",review && error.contains("同点"),error);
        {
            auto coaxial=d;
            auto shell=coaxial.entity("joints",1);
            auto core=coaxial.entity("joints",0);
            core["axis"]=xyz(0,0,1);shell["axis"]=xyz(0,0,-1);
            core["origin"]=xyz(100000.,0,0);
            Bridge::upsertEntity(coaxial,"joints",core);
            auto separated=[&](double distance,QJsonObject opt) {
                shell["origin"]=xyz(100000.+distance,0,0);
                Bridge::upsertEntity(coaxial,"joints",shell);
                return planFlexInterfaces(coaxial,opt);
            };
            auto limit=f;
            limit["interfaceMergeToleranceMm"]=.005;
            const auto close=separated(.0008,f);
            const auto apart=separated(.002,f);
            const auto custom=separated(.002,limit);
            const auto joined=QJsonArray{QJsonValue(QJsonArray{0,1})};
            test("F01 远场双精度近点、反向轴、容差内外",close.ports==joined && !close.needsReview &&
                custom.ports==joined && apart.attachments.size()==2 && apart.attachments[0].suggestedGroup!=apart.attachments[1].suggestedGroup);
            auto invalid=f;invalid["interfaceMergeToleranceMm"]=-.001;
            test("F01 非法共点容差",!separated(0.,invalid).error.isEmpty());
            separated(.0008,f);
            auto third=shell;third["id"]=2;third["baseBodyId"]=3;third["origin"]=xyz(100000.0016,0,0);
            Bridge::upsertEntity(coaxial,"joints",third);
            auto chain=planFlexInterfaces(coaxial,f);
            test("F01 禁止容差链式扩大",chain.needsReview && !chain.error.isEmpty() && chain.ports.isEmpty());
            third["enabled"]=false;Bridge::upsertEntity(coaxial,"joints",third);
            test("F01 停用的副不参与共点",planFlexInterfaces(coaxial,f).ports==joined);
            shell["baseBodyId"]=core["baseBodyId"].toInt(-1);
            test("F01 重复的轴套约束需单独诊断",separated(0.,f).error.contains("重复约束"));
        }
        f["interfaceJointGroups"]=QJsonArray{QJsonArray{0},QJsonArray{1}};
        Bridge::upsertEntity(d,"autoFlexBodies",f);
        const bool separate=!prepare(d,trial);
        test("F01 独立同点须指定节点",separate && error.contains("重合"),error);
        f["attachGroups"]=QJsonArray{QJsonArray{0,1,2,3},QJsonArray{3,4,5}};
        Bridge::upsertEntity(d,"autoFlexBodies",f);
        const bool repeated=!prepare(d,trial);
        test("F01 节点重叠拒绝",repeated && error.contains("重复"),error);
        f["attachGroups"]=QJsonArray{QJsonArray{0,1,2,3},QJsonArray{4,5,6,7}};
        Bridge::upsertEntity(d,"autoFlexBodies",f);
        const bool split=prepare(d,trial) && trial.geometry && trial.geometry->flexBodies.size()==1;
        test("F01 显式双端口",split && trial.geometry->flexBodies.front().interfaceJointGroups==std::vector<std::vector<int>>{{0},{1}} &&
             trial.geometry->flexBodies.front().attachGroups==std::vector<std::vector<int>>{{0,1,2,3},{4,5,6,7}},error);
        wb->applyMotionDocumentDirect(d);
        QTimer timer;
        bool inspected=false;
        guard.stop();
        QObject::connect(&timer,&QTimer::timeout,&window,[&] {
            if(auto* dialog=window.findChild<QDialog*>("mxFlexInterfaces")) {
                timer.stop();
                auto* rows=dialog->findChild<QTableWidget*>("mxInterfaceAssignments");
                auto* check=dialog->findChild<QPushButton*>("mxCheckFlexGroups");
                auto* confirm=dialog->findChild<QPushButton*>("mxSaveFlexGroups");
                auto* feedback=dialog->findChild<QLabel*>("mxInterfaceFeedback");
                if(rows && rows->rowCount()==2 && check && confirm && feedback) {
                    check->click();dialog->grab().save(out.filePath("interfaces.png"));
                    inspected=feedback->text().contains("组 2 有 4 个节点");
                    auto* group=qobject_cast<QSpinBox*>(rows->cellWidget(1,4));
                    auto* nodes=qobject_cast<QLineEdit*>(rows->cellWidget(1,5));
                    if(group && nodes) {group->setValue(1);nodes->clear();confirm->click();return;}
                }
                dialog->reject();
            }
        });
        timer.start(90);
        QTimer deadline;
        deadline.setSingleShot(true);
        QObject::connect(&deadline,&QTimer::timeout,&window,[&]{if(auto* dlg=window.findChild<QDialog*>("mxFlexInterfaces")) dlg->reject();});
        deadline.start(3000);
        const bool saved=MxMotionUi::editFlexInterfaces(&window,wb->hostBindings(),d,f);
        deadline.stop();guard.start(350);
        test("F01 界面检查与合并",inspected && saved && f.value("interfaceJointGroups").toArray()==QJsonArray{QJsonValue(QJsonArray{0,1})},
             QString::fromUtf8(QJsonDocument(f.value("interfaceJointGroups").toArray()).toJson(QJsonDocument::Compact)));
        if(saved) {
            wb->upsertMotionEntityLive("autoFlexBodies",f,"合并试验接口");
            const bool merged=prepare(wb->motionDocument(),trial) && trial.geometry->flexBodies.front().attachGroups.size()==1;
            window.undoStack().undo();
            const bool undo=prepare(wb->motionDocument(),trial) && trial.geometry->flexBodies.front().attachGroups.size()==2;
            test("F01 接口组撤销",merged && undo,error);
        }
    }
    {
        for (double k:{100.,200.}) {
            auto d=wheelTestModel(k,true);
            NativeMotionDocument readBack;
            const auto file=out.filePath(QString("wheel-%1.motion.json").arg(k));
            RigidResult result;
            bool ok=writeNativeMotionDocument(file,d,error,true) && readNativeMotionDocument(file,readBack,error) && solve(readBack,result);
            const auto* f=channel(result,"tires",1,"Fz");
            const auto* contact=channel(result,"tires",1,"Contact");
            const auto* point=channel(result,"tires",1,"PointZ");
            const auto* sensor=channel(result,"sensors",20,"SensorValue");
            const auto* expression=channel(result,"sensors",21,"SensorValue");
            double diff=0,pathError=0;
            bool clear=false;
            if (ok && f && sensor && expression && contact && point && !result.frames.empty()) {
                for (size_t i=0;i<result.frames.size();++i) {
                    double t=std::clamp(result.frames[i].seconds/.02,0.,1.);
                    double z=0;
                    for(const auto& b:result.frames[i].bodies) if (b.bodyId==1) z=b.positionMm[2];
                    const double expected=k*std::max(0.,325.-z);
                    pathError=std::max(pathError,std::abs(z-315.-12*t*t*(3.-2*t)));
                    diff=std::max({diff,std::abs(expected-f->values[i]),std::abs(sensor->values[i]-f->values[i]),
                                   std::abs(expression->values[i]-f->values[i])});
                }
                clear=contact->values.front()==1. && contact->values.back()==0. && f->values.back()==0 && point->values.back()==0.;
            }
            test(QString("T01 整机载荷与测量 %1").arg(k),ok && f && std::abs(f->values.front()-10.*k)<1.e-5 &&
                clear && diff<1.e-6 && pathError<.01,QString("首帧 %1 N · %2 帧 · 偏差 %3 · 离地 %4 · 轮心偏差 %5 mm ").arg(f?f->values.front():-1.)
                .arg(result.frames.size()).arg(diff).arg(clear).arg(pathError)+error);
        }
        auto d=wheelTestModel(100.,false);
        RigidResult result;
        const bool ok=solve(d,result);
        auto* f=channel(result,"tires",1,"Fz");
        const double exact=1000*std::cos(std::sqrt(1000.)*.025);
        test("T04 自由回弹参与运动方程",ok && f && result.complete() && std::abs(f->values.back()-exact)<2.,
             QString("理论 %1 N · 实算 %2 N ").arg(exact).arg(f?f->values.back():-1.)+error);
        // 轮心落在有限道面的起始边界，横向差分探针会超出有效域，保持真实基点的求解能力。
        auto ext=d.root.value("pluginExtensions").toObject();
        auto section=ext["vehicle"].toObject();auto rows=section["entities"].toArray();
        auto road=rows[1].toObject();
        road["subType"]="Profile";
        road["params"]=QJsonObject{{"samples",QJsonArray{QJsonArray{0.,0.},QJsonArray{10.,0.}}}};
        rows[1]=road;section["entities"]=rows;ext["vehicle"]=section;d.root["pluginExtensions"]=ext;
        auto sc=d.entity("scenarios",0);sc["stepSize"]=.00005;Bridge::upsertEntity(d,"scenarios",sc);
        RigidResult half;
        bool valid=solve(d,half);
        auto* fine=channel(half,"tires",1,"Fz");
        auto* speed=channel(half,"bodies",1,"Velocity");
        auto dt=sc.value("stepSize").toDouble();
        double impulse=0.;
        if (fine && !fine->values.empty()) {
            for (size_t i=1;i<fine->values.size();++i) impulse+=dt*(fine->values[i]+fine->values[i-1])*.5;
        }
        double momentum=speed && !speed->values.empty()?100.*speed->values.back()*.001:-1.;
        test("T04 有限道面边界、步长减半及冲量平衡",valid && half.complete() && fine && f && speed &&
             !fine->values.empty() && std::abs(fine->values.back()-exact)<std::abs(f->values.back()-exact) &&
             std::abs(impulse-momentum)<.02,QString("%1 N · 冲量 %2 N·s · 动量 %3 kg·m/s ").arg(fine?fine->values.back():-1.)
                .arg(impulse).arg(momentum)+error);
        road["hardpointOrigin"]=xyz(1.);
        rows[1]=road;section["entities"]=rows;ext["vehicle"]=section;d.root["pluginExtensions"]=ext;
        RigidResult invalid;
        valid=solve(d,invalid);
        test("T04 真实基点越界仍拒绝",!valid && invalid.frames.empty() && error.contains("超出"),error);
    }
    {
        auto d=slider();
        auto body=d.entity("bodies",1);
        body["mass"]=150.; body["useCustomMass"]=true;
        body["centerOfMass"]=xyz(42275.08525126866,-194.0130000123,0.00000051);
        body["inertiaConvention"]="products";
        body["inertia"]=QJsonArray{56019200.123456785,64569101.321801,22776752.000004,0.0012300032,145.5,-12.3};
        body["initialVelocity"]=xyz(2.14322176891123,0.00001,-41.4);
        body["initialAngularVelocity"]=xyz(-62.7171231241,0.134120401,-1.000086);
        Bridge::upsertEntity(d,"bodies",body);
        wb->applyMotionDocumentDirect(d);
        wb->openBodyEditorPanel(1);
        QApplication::processEvents();
        auto* active=window.mainWidget();
        auto* edit=active ? active->findChild<QLineEdit*>("mxMotionBodyMass") : nullptr;
        bool rejected=false,accepted=false;
        if (edit && edit->isEnabled()) {
            edit->setText("0 kg"); edit->setModified(true);
            const bool zeroRejected=!edit->hasAcceptableInput();
            edit->setText("2 N"); edit->setModified(true);
            rejected=zeroRejected && !edit->hasAcceptableInput() && !edit->toolTip().isEmpty();
            QMetaObject::invokeMethod(edit,"editingFinished");
            rejected=rejected && wb->motionDocument().entity("bodies",1)["mass"].toDouble()==150.;
            edit->setText("225000 g"); edit->setModified(true);
            accepted=edit->hasAcceptableInput();
            QMetaObject::invokeMethod(edit,"editingFinished");
            active->grab().save(out.filePath("body-mass.png"));
        }
        auto changed=wb->motionDocument().entity("bodies",1);
        test("运动体拒绝零质量、力单位并保留原值",rejected);
        test("运动体质量支持克换算为千克",accepted && changed["mass"].toDouble()==225.);
        test("仅改质量时保持质心、惯量、积惯量约定和初始速度精度",
             changed["centerOfMass"]==body["centerOfMass"] && changed["inertia"]==body["inertia"] &&
             changed["inertiaConvention"]==body["inertiaConvention"] &&
             changed["initialVelocity"]==body["initialVelocity"] &&
             changed["initialAngularVelocity"]==body["initialAngularVelocity"],
             QString::fromUtf8(QJsonDocument(changed).toJson(QJsonDocument::Compact)));
        window.unEditInfoWindow();
    }
    {
        auto d=wheelTestModel(100.,true);
        auto ext=d.root.value("pluginExtensions").toObject();
        auto section=ext["vehicle"].toObject();auto rows=section["entities"].toArray();
        auto first=rows[0].toObject();auto params=first["params"].toObject();
        params["bench"]=QJsonObject{{"sweep","Compression"},{"from",0.},{"to",20.},{"samples",41},
            {"fitFrom",0.},{"fitTo",10.},{"output","Fz"},{"reference",QJsonArray{QJsonArray{0.,0.},QJsonArray{5.,600.},
             QJsonArray{10.,1200.},QJsonArray{15.,1800.},QJsonArray{20.,2400.}}}};
        first["params"]=params;rows[0]=first;section["entities"]=rows;ext["vehicle"]=section;d.root["pluginExtensions"]=ext;
        wb->applyMotionDocumentDirect(d);
        auto& sdk=MxPlugin::MxPluginHostImpl::instance();
        auto* plugin=sdk.findTreeContributorForType(32201);
        error.clear();
        bool before=wb->runSolveScenario(0,&error);
        auto run=before?wb->lastSolvedResult()->runId:QString();
        auto* original=before?channel(*wb->lastSolvedResult(),"tires",1,"Fz"):nullptr;
        before=before && original && std::abs(original->values[0]-1000.)<1.e-6;
        test("T04 工程识别轮胎与轮毂引用",before && plugin && sdk.motionReferenceUsers("tires",1).size()>=2 &&
            sdk.motionReferenceUsers("bodies",1).contains("试验胎"),error);
        if (plugin && plugin->onNodeSingleClicked(1,32201,1)) {
            QApplication::processEvents();
            auto* panel=qobject_cast<MxUi::MxActionPanelFrame*>(window.mainWidget());
            auto* start=panel?panel->findChild<QPushButton*>("mxTireOpenBench"):nullptr;
            auto* status=panel?panel->findChild<QLabel*>("mxTireStatus"):nullptr;
            if (panel) panel->grab().save(out.filePath("tire-editor.png"));
            guard.stop();
            QTimer monitor,timeout;
            bool viewed=false,adopted=false;
            QString feedback;
            QObject::connect(&monitor,&QTimer::timeout,&window,[&] {
                auto* dlg=window.findChild<QDialog*>("mxTireBench");
                if (!dlg) return;
                monitor.stop();
                auto* table=dlg->findChild<QTableView*>("mxTireSamples");
                QPushButton* fit=nullptr;
                for (auto* b:dlg->findChildren<QPushButton*>())
                    if (b->property("mxActionId").toString()=="mxTireFit") fit=b;
                auto* keep=dlg->findChild<QPushButton*>("mxTireKeep");
                auto* band=dlg->findChild<QLabel*>("mxTireFitReport");
                auto* msg=dlg->findChild<QLabel*>("mxTireMessage");
                if (msg) feedback=msg->text();
                feedback+=QString(" · 表 %1 拟合 %2 保存 %3 文本 %4 行数 %5")
                    .arg(bool(table)).arg(bool(fit)).arg(bool(keep)).arg(bool(band)).arg(table && table->model()?table->model()->rowCount():-1);
                auto* kind=dlg->findChild<QComboBox*>("mxTireSweep");
                auto* speed=dlg->findChild<QWidget*>("mxTireSpeed");
                auto* load=dlg->findChild<QWidget*>("mxTireLoad");
                auto* mode=dlg->findChild<QComboBox*>("mxTireControl");
                finishLayout();
                const bool still=kind && speed && mode && load && kind->currentData()=="Compression" &&
                      !speed->isVisible() && !load->isVisible() && !mode->isVisible();
                if(kind)kind->setCurrentIndex(kind->findData("SlipRatio"));
                finishLayout();
                const bool rolling=kind && kind->currentData()=="SlipRatio" && speed && speed->isVisible() && mode && mode->isVisible();
                if(kind)kind->setCurrentIndex(kind->findData("Compression"));
                finishLayout();
                for (auto* b:dlg->findChildren<QPushButton*>())
                    if (b->property("mxActionId")=="mxRunTireTest")b->click();
                finishLayout();
                test("T04 切换试验保留垂向参考值与工作区",still && rolling && !speed->isVisible() && fit && fit->isVisible() &&
                    fit->visibleRegion().boundingRect().contains(fit->rect()) && band && band->text().contains("120 N/mm") &&
                    table && table->model() && table->model()->rowCount()==41,QString("压缩 %1 滑移 %2").arg(still).arg(rolling));
                dlg->grab().save(out.filePath("tire-bench.png"));
                if (fit && keep && band && table && table->model() && table->model()->rowCount()==41) {
                    auto fz=[&]{return table->model()->index(20,3).data().toDouble();};
                    viewed=fit->isEnabled() && fz()==1000 && band->text().contains("120 N/mm");
                    fit->click();
                    adopted=fz()==1200. && band->text().contains("均方根误差 0");
                    feedback=band->text();
                    dlg->grab().save(out.filePath("tire-calibration.png"));
                    keep->click();
                    return;
                }
                dlg->reject();
            });
            QObject::connect(&timeout,&QTimer::timeout,&window,[&]{if(auto* dlg=window.findChild<QDialog*>("mxTireBench")) dlg->reject();});
            monitor.start(170);timeout.start(5000);
            if (start) start->click();
            monitor.stop();timeout.stop();guard.start(350);
            test("T04 试验台叠图与标定",start && viewed && adopted,(status?status->text():QString())+" | "+feedback);
            if (panel && panel->applyButton()) panel->applyButton()->click();
            QApplication::processEvents();
            auto rate=[&] {
                return wb->motionDocument().root.value("pluginExtensions").toObject()["vehicle"].toObject()["entities"]
                    .toArray().at(0).toObject()["params"].toObject()["verticalStiffnessNmm"].toDouble();
            };
            const bool changed=std::abs(rate()-120.)<1.e-6 && wb->isHistoricalResult();
            window.unEditInfoWindow();
            window.undoStack().undo();
            const double reverted=rate();
            const bool undone=std::abs(reverted-100.)<1.e-6 && !wb->isHistoricalResult();
            window.undoStack().redo();
            test("T04 轮胎参数事务与历史状态",changed && undone && wb->isHistoricalResult() && std::abs(rate()-120.)<1.e-6,
                 QString("修改 %1 撤销 %2 当前 %3 回退值 %4").arg(changed).arg(undone).arg(rate()).arg(reverted));
            auto firstForce=[&] {
                if(!wb->lastSolvedResult()) return -1.;
                auto* f=channel(*wb->lastSolvedResult(),"tires",1,"Fz");
                return f && !f->values.empty()?f->values.front():-1.;
            };
            bool recalculated=wb->runSolveScenario(0,&error) && std::abs(firstForce()-1200.)<1.e-6;
            bool archived=wb->activateResultRun(run) && std::abs(firstForce()-1000.)<1.e-6 && wb->isHistoricalResult();
            test("T04 标定整机复算与旧记录独立",recalculated && archived,error);
            if(plugin->onNodeSingleClicked(1,32301,2)) {
                QApplication::processEvents();
                auto* road=window.mainWidget();
                auto* type=road?road->findChild<QComboBox*>("mxRoadType"):nullptr;
                if (type) type->setCurrentIndex(type->findData("Sine"));
                QApplication::processEvents();
                if (road) road->grab().save(out.filePath("road-editor.png"));
                test("T02 道面切换",type && type->currentData()=="Sine" && type->count()==6);
                auto* state=wb->hostBindings().selectionState;
                auto* preview=road?road->findChild<QCheckBox*>("mxRoadPreview"):nullptr;
                auto* save=road?road->findChild<QPushButton*>("mxRoadSave"):nullptr;
                auto* chart=road?road->findChild<QWidget*>("mxRoadProfileChart"):nullptr;
                auto* height=road?road->findChild<QLineEdit*>("mxRoadHeight"):nullptr;
                bool ready=type && preview && save && height && chart && chart->isVisible() && save->isEnabled() &&
                    preview->isChecked() && state && state->featurePreview.active && state->featurePreview.solidTris.size()==4608;
                if(ready) {
                    preview->click();ready=!state->featurePreview.active;
                    preview->click();ready=ready && state->featurePreview.active;
                    type->setCurrentIndex(type->findData("Grid"));
                    ready=ready && !state->featurePreview.active && !save->isEnabled() && !chart->isVisible();
                    type->setCurrentIndex(type->findData("Sine"));
                    height->setText("2 N");finishLayout();
                    auto* warning=road->findChild<QLabel*>("mxRoadInfo");
                    test("T02 幅值量纲不符时隐藏旧网格并禁止导出",warning && warning->text().contains("长度") &&
                             !save->isEnabled() && !state->featurePreview.active && !chart->isVisible());
                    height->setText("1.8 cm");QMetaObject::invokeMethod(height,"editingFinished");
                    finishLayout();
                    QTemporaryDir temp;
                    const auto nonNative=qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
                    qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
                    const auto file=temp.filePath("sine.csv");
                    guard.start(3500);acceptSaveDialog(road,file);save->click();guard.start(350);
                    qApp->setAttribute(Qt::AA_DontUseNativeDialogs,nonNative);
                    QFile f(file);
                    const auto data=f.open(QIODevice::ReadOnly)?f.readAll():QByteArray();
                    const auto lines=data.trimmed().split('\n');
                    const auto crest=lines.value(1+193*2+120).trimmed().split(',');
                    const auto center=lines.value(1+193*2+96).trimmed().split(',');
                    QSaveFile result(out.filePath("road-sine.csv"));
                    const double slope=18.*2.*std::acos(-1.)/1000.;
                    const double nx=-slope/std::sqrt(1.+slope*slope);
                    ready=ready && lines.size()==966 && result.open(QIODevice::WriteOnly) &&
                        result.write(data)==data.size() && result.commit() && crest.size()==9 &&
                        crest[0].toDouble()==250. && crest[1].toDouble()==0. && crest[5].toDouble()==18. &&
                        std::abs(center.value(6).toDouble()-nx)<1.e-9;
                    test("T02 过滤空网格、1.8 cm 正弦高程、965 个真实坐标及法向",ready,
                         QString("%1 行 中心 %2，峰 %3").arg(lines.size()).arg(QString::fromUtf8(lines.value(483)),QString::fromUtf8(lines.value(507))));
                }
                window.unEditInfoWindow();
                test("T02 关闭道面编辑清除预览",ready && !state->featurePreview.active);
            }
        } else test("T04 车辆面板",false);
    }
    {
        const auto items=MxUi::motionExercises();
        bool complete=!items.isEmpty();
        QSet<QString> projects;
        for(const auto& item:items) {
            if(!QFileInfo::exists(item.primaryFilePath) || item.descriptionText.isEmpty()) complete=false;
            for(const auto& file:item.assetFileNames) if(!QFileInfo::exists(QDir(item.caseFolderPath).filePath(file))) complete=false;
            projects.insert(QFileInfo(item.primaryFilePath).fileName());
        }
        const QDir dir(trialData("docs/examples/measurement"));
        const auto paths=dir.entryList({"*.motion.json","*.zip"},QDir::Files);
        for(const auto& path:paths) if(!projects.contains(path)) complete=false;
        test("A01 试用练习目录覆盖全部工程和参考文件",complete && items.size()==paths.size(),QString::number(items.size()));
        bool shown=false,declined=false,accepted=false;
        QString step="未触发菜单";
        auto* action=window.findChild<QAction*>("mxOpenMotionExercises");
        if(action) {
            guard.stop();
            QTimer inspect;
            inspect.setSingleShot(true);
            QObject::connect(&inspect,&QTimer::timeout,&window,[&] {
                auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!dialog || dialog->objectName()!="mxMotionExercises") return;
                auto* table=dialog->findChild<QTableWidget*>("mxCaseLibraryTable");
                auto* query=dialog->findChild<QLineEdit*>("mxCaseLibSearchEdit");
                auto* open=dialog->findChild<QPushButton*>("mxCaseLibLoadBtn");
                auto* guide=dialog->findChild<QTextEdit*>("mxCaseDetailDescEdit");
                dialog->grab().save(out.filePath("exercises.png"));
                step="练习列表或说明";
                if(table && query && open && guide && table->rowCount()==items.size() && guide->toPlainText().contains("200 N")) {
                    step="搜索样表";
                    query->setText("pid-target.csv");
                    const bool file=table->rowCount()==1 && guide->toPlainText().contains("2.2 mm");
                    query->setText("measurement-load.motion.json");
                    shown=file && table->rowCount()==1 && guide->toPlainText().contains("250 N") && open->isEnabled();
                    if(file) step="搜索工程";
                    if(shown) {
                        step="关闭确认框并保留原模型";
                        const auto original=wb->motionDocument().entity("sensors",12);
                        auto answer=[&](QDialogButtonBox::StandardButton choice) {
                            bool clicked=false;
                            QTimer confirm;
                            confirm.setSingleShot(true);
                            QObject::connect(&confirm,&QTimer::timeout,dialog,[&] {
                                auto* popup=QApplication::activeModalWidget();
                                auto* box=popup && popup!=dialog?popup->findChild<QDialogButtonBox*>():nullptr;
                                auto* button=box?box->button(choice):nullptr;
                                if(button && box->button(QDialogButtonBox::Cancel) && box->button(QDialogButtonBox::Ok)) {
                                    clicked=true;button->click();
                                } else if(popup && popup!=dialog) popup->close();
                            });
                            confirm.start(70);
                            open->click();
                            return clicked;
                        };
                        declined=answer(QDialogButtonBox::Cancel) && dialog->isVisible() &&
                            wb->motionDocument().entity("sensors",12)==original;
                        if(declined) {
                            step="确认打开练习工程";
                            accepted=answer(QDialogButtonBox::Ok) && dialog->result()==QDialog::Accepted;
                            if(accepted) return;
                        }
                    }
                }
                dialog->reject();
            });
            inspect.start(110);
            guard.start(6000);
            auto silent=qApp->property("mxmotion_silent_ui");
            qApp->setProperty("mxmotion_silent_ui",false);
            action->trigger();
            qApp->setProperty("mxmotion_silent_ui",silent);
            guard.start(350);
        }
        test("A01 文件菜单打开试用练习、按样表检索、取消后确认加载关联载荷",shown && declined && accepted &&
            wb->motionDocument().entity("sensors",12)["name"]=="AB 长度",step);
    }
    {
        const auto file=trialData("docs/examples/json_templates/03_rigid_flex_autoflex_mnf.motion.json");
        error.clear();
        const bool opened=wb->importMotionModelFile(file,&error);
        const auto n=window.assemblyDocument().totalLeafInstanceCount();
        const auto bound=wb->motionDocument().bodyPartBindings.size();
        const bool ran=opened && wb->runSolveScenario(1,&error);
        const auto* result=ran?wb->lastSolvedResult():nullptr;
        const bool valid=opened && n==4 && bound==4 && result && result->complete() &&
            result->frames.size()==501 && std::abs(result->frames.back().seconds-1.)<1.e-8 && result->flexBodies.size()==1;
        test("模板 03 四件装配与独立柔性连杆",valid,QString("零件 %1，绑定 %2，帧 %3，柔性体 %4。")
            .arg(n).arg(bound).arg(result?int(result->frames.size()):0).arg(result?int(result->flexBodies.size()):0)+error);
        if(opened)if(auto* vp=wb->hostBindings().primaryViewport){
            vp->fitAll();QApplication::processEvents();
            vp->grabFramebufferImage().save(out.filePath("fourbar-flex.png"));
        }
    }
    // 逐件走普通文件入口。测试读取发布目录的原件，避免临时生成的数据掩盖漏包、缺插件、字段迁移等问题。
    {
        const QDir examples(trialData("docs/examples/measurement"));
        const auto names=examples.entryList({"*.motion.json","*.zip"},QDir::Files,QDir::Name);
        test("A01 随包工程数量",names.size()>=17,QString::number(names.size()));
        for (const auto& name:names) {
            const auto path=examples.filePath(name);
            const auto checksum=[&]{
                QFile f(path);
                return f.open(QIODevice::ReadOnly)?QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256):QByteArray();
            };
            error.clear();
            const auto original=checksum();
            const bool opened=wb->importMotionModelFile(path,&error);
            if(opened) {
                const auto& model=wb->motionDocument();
                const auto gx=model.root.value("geometryExchange").toObject();
                if(gx["instanceOrder"]=="step") {
                    auto& cad=window.assemblyDocument();
                    const auto parts=gx.value("parts").toArray();
                    int seen=0;
                    bool bound=parts.size()==cad.totalLeafInstanceCount();
                    QString problem;
                    for(const auto& b:gx.value("bindings").toArray()) {
                        const int bid=b.toObject()["bodyId"].toInt(-1);
                        const auto ids=b.toObject()["partIds"].toArray();
                        const auto mapped=model.bodyPartBindings.value(bid);
                        if(ids.size()!=mapped.size())bound=false;
                        for(int j=0;j<ids.size() && j<mapped.size();++j) {
                            const auto part=parts.at(ids[j].toInt()-1).toObject();
                            const auto* node=cad.node(mapped[j]);
                            const auto* proto=node?cad.prototype(node->protoId):nullptr;
                            bool fine=node && proto && node->name==part["name"].toString() && node->colorOverride.has_value();
                            if(fine && part.value("centroidMm").isObject()) {
                                auto c=part.value("centroidMm").toObject();
                                auto p=node->worldTransform*proto->unitDensityMass.centroidMm;
                                const auto q=QVector3D(c["x"].toDouble(),c["y"].toDouble(),c["z"].toDouble());
                                const auto v=part.value("volumeMm3").toDouble();
                                // 只有显式给出零体积、实际不含实体的薄壳才按面形心核对。
                                // 开放面上的体积分依赖参考原点，不能作装配质量或形心判据。
                                if(part.value("volumeMm3").isDouble() && v==0. && !proto->shape.IsNull() &&
                                   !TopExp_Explorer(proto->shape,TopAbs_SOLID).More()) {
                                    GProp_GProps surface;
                                    BRepGProp::SurfaceProperties(proto->shape,surface);
                                    const auto center=surface.CentreOfMass();
                                    p=node->worldTransform*QVector3D(center.X(),center.Y(),center.Z());
                                    fine=std::isfinite(surface.Mass()) && surface.Mass()>0. && (p-q).length()<.1;
                                } else {
                                    fine=v>0. && (p-q).length()<.1 &&
                                        std::abs(v-proto->unitDensityMass.volumeMm3)<std::max(.01,.001*v);
                                }
                                if(!fine && problem.isEmpty())problem=QString("%1 位置差 %2 体积 %3 / %4 ").arg(node->name)
                                    .arg((p-q).length()).arg(v).arg(proto->unitDensityMass.volumeMm3);
                            }
                            bound=bound && fine;
                            ++seen;
                        }
                    }
                    test("A02 装配实例顺序、质心、颜色与运动体 "+name,bound && seen==parts.size(),
                            QString("%1/%2 个零件 ").arg(seen).arg(parts.size())+problem);
                    if(auto* vp=wb->hostBindings().primaryViewport) {
                        vp->fitAll();QApplication::processEvents();
                        vp->grabFramebufferImage().save(out.filePath(name.section('.',0,0)+"-assembly.png"));
                    }
                }
            }
            const bool solved=opened && wb->runSolveScenario(name=="actuator-feedback.motion.json"?1:0,&error);
            const auto* r=solved?wb->lastSolvedResult():nullptr;
            const bool timeout=name=="timeout.motion.json";
            const bool interlock=name=="interlock.motion.json";
            bool valid=r && !r->frames.empty() && (timeout?r->termination==ResultTermination::SequenceTimeout:
                interlock?r->termination==ResultTermination::ConstraintConflict:r->complete());
            QString detail=QString("打开 %1 求解 %2 帧数 %3 ").arg(opened).arg(solved).arg(r?int(r->frames.size()):0)+error;
            if(valid) {
                if(name=="engine-harness.motion.json") valid=MxMotionExt::TrialHarness::verify(*r,false,detail);
                if(timeout) valid=std::abs(r->frames.back().seconds-.8)<1.e-8;
                if(interlock) valid=r->frames.size()==51 && std::abs(r->frames.back().seconds-.5)<1.e-8 &&
                    !r->events.isEmpty() && r->events.last().toObject()["event"]=="机构锁止" &&
                    r->events.last().toObject()["sourceId"]==2 && std::abs(last(*r,"drives",1,"ImposedValue"))<1.e-8;
                if(name.startsWith("wheel-")) {
                    const auto* f=channel(*r,"tires",1,"Fz");
                    valid=f && !f->values.empty() && std::abs(f->values.front()-(name.contains("200")?2000.:1000.))<1.e-6;
                }
                if(name=="actuator-feedback.motion.json")
                    valid=std::abs(last(*r,"sensors",81,"SensorValue")-last(*r,"emaActuators",1,"ControlSignal"))<1.e-9 &&
                        last(*r,"sensors",80,"SensorValue")>1400.;
                if(name=="measurement-load.motion.json")
                    valid=std::abs(last(*r,"scalarForces",4,"SignedForce")-200.)<1.e-6;
                if(name.startsWith("beam-")) {
                    // 在交付文件本身上复核，区别于 F03 中带默认瑞利阻尼的构造试件。
                    wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::VonMisesStress);
                    wb->setContourFlexScope(-1);
                    const auto stem=name.section('.',0,0);
                    valid=r->frames.size()==1601 && wb->exportFlexEnvelope(out.filePath(stem+"-stress.csv"),error);
                    const auto& g=wb->flexPeak();
                    valid=valid && g.valid && std::isfinite(g.peakAbsSignedValue) && g.peakAbsSignedValue>0.;
                    if(stem=="beam-0" && valid) {
                        NativeLoadExportOptions options;
                        options.frames=NativeLoadFrames::Specified;
                        options.frameIndex=g.peakFrameIndex;
                        valid=g.nodeNumber==2 && std::abs(g.peakAbsSignedValue-.0538932)<1.e-6 &&
                            std::abs(g.peakTimeSec-.0111)<1.e-9 &&
                            wb->lastPreparedInput() &&
                            exportNativeLoads(out.filePath("beam-0-peak-load.csv"),*wb->lastPreparedInput(),
                                              *r,NativeLoadSource{"drives",0},options,error);
                    }
                    test("F03 练习等效应力与峰值帧 "+stem,valid,
                         QString("%1 MPa · 节点 %2 · %3 s ").arg(g.peakAbsSignedValue,0,'g',9)
                             .arg(g.nodeNumber).arg(g.peakTimeSec)+error);
                }
                if(name=="spatial-rod.motion.json" || name=="spatial-fourbar.motion.json") valid=r->frames.size()==201;
                if(name=="spatial-fourbar.motion.json" && valid) {
                    auto& assembly=window.assemblyDocument();
                    auto select=[&](const QString& part) {
                        MxGeo::SmartPickHit hit;
                        for(const auto& node:assembly.nodes())if(node.name==part) {
                            hit.instanceNodeId=node.nodeId;hit.protoId=node.protoId;
                            hit.topoKind=MxGeo::TopoKind::Part;hit.subShapeIndex=1;break;
                        }
                        return hit;
                    };
                    auto ball=select("测量触球");
                    ball.worldHitPoint={110,-8,67};ball.snappedWorldCenter=ball.worldHitPoint;
                    ball.hasAnalyticInference=true;
                    wb->openMotionGeometryPanel();
                    finishLayout();
                    auto* g=window.mainWidget();
                    auto* pick=g?g->findChild<QPushButton*>("mxPathPick"):nullptr;
                    auto* build=g?g->findChild<QPushButton*>("mxBuildMotionGeometry"):nullptr;
                    auto* details=g?g->findChild<QLabel*>("mxGeometryDetails"):nullptr;
                    auto* state=wb->hostBindings().postRenderState;
                    bool picked=pick && build && details && state && ball.instanceNodeId;
                    double actual=1.e100;
                    if(picked) {
                        pick->click();
                        picked=MxUi::MxPickTargetHub::instance().dispatchViewportHit(assembly,ball,0);
                        finishLayout();build->click();finishLayout();
                        auto* x=g->findChild<QLineEdit*>("mxPathOffset0");
                        auto* y=g->findChild<QLineEdit*>("mxPathOffset1");
                        auto* z=g->findChild<QLineEdit*>("mxPathOffset2");
                        auto* mk=channel(*r,"markers",1,"Position");
                        picked=picked && x && y && z && mk && !state->trajectories.empty() && mk->values.size()==603 &&
                            state->trajectories.back().points.size()==201;
                        if(picked) {
                            actual=0;
                            const auto& trail=state->trajectories.back().points;
                            for(size_t i=0;i<201;++i)for(int k=0;k<3;++k)
                                actual=std::max(actual,std::abs(trail[i][k]-mk->values[3*i+k]));
                            MotionOcc::PointTrack track;track.body=2;
                            track.localMm={x->text().toDouble(),y->text().toDouble(),z->text().toDouble()};
                            MxMotionCore::PathGeometry generated;
                            picked=MxMotionCore::buildMotionPath(*r,track,{},generated,error) &&
                                MxMotionCore::exportPathCsv(generated,out.filePath("probe-path.csv"),error) &&
                                MxMotionCore::writeMotionStep(generated.shape,out.filePath("probe-path.stp"),error);
                        }
                        g->grab().save(out.filePath("probe-path.png"));
                    }
                    test("C06 从模型拾取触球轨迹、比较标记点并另存数据",picked && actual<.0001,
                         QString("201 个坐标最大差 %1 mm  ").arg(actual)+(details?details->text():error));
                    window.unEditInfoWindow();finishLayout();
                    wb->openMotionGeometryPanel(true);finishLayout();
                    g=window.mainWidget();
                    auto* method=g?g->findChild<QComboBox*>("mxSweepSource"):nullptr;
                    auto* precision=g?g->findChild<QComboBox*>("mxSweepAccuracy"):nullptr;
                    auto* parts=g?g->findChild<MxUi::MxTopoPickRowWidget*>("mxSweepParts"):nullptr;
                    auto* preview=g?g->findChild<QCheckBox*>("mxSweepPreview"):nullptr;
                    auto* seal=g?g->findChild<QCheckBox*>("mxSweepSeal"):nullptr;
                    auto* output=g?g->findChild<QPushButton*>("mxGeometryTable"):nullptr;
                    auto* geometry=g?g->findChild<QPushButton*>("mxGeometryStep"):nullptr;
                    auto* scen=wb->hostBindings().selectionState;
                    build=g?g->findChild<QPushButton*>("mxBuildMotionGeometry"):nullptr;
                    details=g?g->findChild<QLabel*>("mxGeometryDetails"):nullptr;
                    const std::vector<MxGeo::SmartPickHit> items{select("径向长槽曲柄"),select("调节杆"),select("推杆套筒"),
                                    select("测杆外筒"),select("触球测杆"),ball,select("摇臂长槽")};
                    bool sweepOk=method && parts && precision && preview && seal && !seal->isChecked() && build && output && geometry && details && scen &&
                        std::all_of(items.begin(),items.end(),[](const auto& item){return item.instanceNodeId!=0;});
                    QString info;
                    if(sweepOk) {
                        method->setCurrentIndex(1);parts->setHits(items,&assembly,true);
                        precision->setCurrentIndex(1);
                        finishLayout();build->click();finishLayout();
                        info=details->text();
                        sweepOk=output->isEnabled() && output->menu() && geometry->isEnabled() && geometry->menu() &&
                            info.contains("3 个运动体") && scen->featurePreview.hasSurface();
                        auto* soft=g->findChild<QCheckBox*>("mxSweepSmooth");
                        auto* translucent=g->findChild<QCheckBox*>("mxSweepTransparent");
                        auto shown=scen->featurePreview.indexedSurface;
                        if(soft && translucent && shown && !shown->indices.empty()) {
                            soft->click();finishLayout();
                            const auto raw=scen->featurePreview.indexedSurface;
                            sweepOk=sweepOk && raw && raw->indices.size()==shown->indices.size() &&
                                raw->vertices.size()>shown->vertices.size() && output->isEnabled();
                            translucent->click();finishLayout();
                            if(auto* vp=wb->hostBindings().primaryViewport)
                                vp->grabFramebufferImage().save(out.filePath("sweep-original.png"));
                            test("组合包络平滑显示与原始表面三角形数相同",sweepOk,
                                 QString("%1 个三角形，%2 个共享顶点").arg(shown->indices.size()/3).arg(shown->vertices.size()));
                            soft->click();finishLayout();
                            if(auto* vp=wb->hostBindings().primaryViewport)
                                vp->grabFramebufferImage().save(out.filePath("sweep-shaded.png"));
                            translucent->click();finishLayout();
                        } else sweepOk=false;
                        g->grab().save(out.filePath("sweep-panel.png"));
                        if(auto* vp=wb->hostBindings().primaryViewport)
                            vp->grabFramebufferImage().save(out.filePath("sweep-viewport.png"));
                        preview->click();sweepOk=sweepOk && !scen->featurePreview.active;
                        preview->click();sweepOk=sweepOk && scen->featurePreview.active;
                        QTemporaryDir exportDir;
                        const auto nonNative=qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
                        qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
                        auto writeItem=[&](QPushButton* button,int index,const QString& name){
                            if(!exportDir.isValid() || !button->isEnabled() || !button->menu())return false;
                            auto* item=button->menu()->actions().value(index,nullptr);
                            if(!item || !item->isEnabled())return false;
                            QTimer timeout;
                            QObject::connect(&timeout,&QTimer::timeout,&window,[]{
                                if(auto* dlg=qobject_cast<QFileDialog*>(QApplication::activeModalWidget()))dlg->reject();
                            });
                            const auto path=exportDir.filePath(name);
                            guard.stop();timeout.start(7000);acceptSaveDialog(&timeout,path);
                            item->trigger();timeout.stop();guard.start(350);
                            QFile from(path);
                            QSaveFile into(out.filePath(name));
                            if(!from.open(QIODevice::ReadOnly) || !into.open(QIODevice::WriteOnly))return false;
                            const auto data=from.readAll();
                            return data.size()>150 && into.write(data)==data.size() && into.commit();
                        };
                        auto jsonItem=[&](QString name){
                            if(!writeItem(output,2,name))return QJsonObject{};
                            QFile in(exportDir.filePath(name));
                            if(!in.open(QIODevice::ReadOnly))return QJsonObject{};
                            return QJsonDocument::fromJson(in.readAll()).object();
                        };
                        const auto raw=jsonItem("sweep-seven-raw.json");
                        seal->click();
                        bool invalidated=!output->isEnabled() && !scen->featurePreview.active;
                        finishLayout();build->click();finishLayout();
                        const auto report=details->text();
                        g->grab().save(out.filePath("sweep-seven-sealed.png"));
                        if(auto* vp=wb->hostBindings().primaryViewport)
                            vp->grabFramebufferImage().save(out.filePath("sweep-seven-sealed-viewport.png"));
                        const auto buttonBefore=output->mapToGlobal(QPoint());
                        const auto result=jsonItem("sweep-seven.json");
                        finishLayout();
                        const bool stable=output->mapToGlobal(QPoint())==buttonBefore && details->text().contains("117 个姿态");
                        bool files=writeItem(geometry,0,"sweep-seven.stp") && writeItem(geometry,1,"sweep-seven.stl") &&
                            writeItem(output,0,"sweep-seven-surface.csv") && writeItem(output,1,"sweep-seven-poses.csv");
                        qApp->setAttribute(Qt::AA_DontUseNativeDialogs,nonNative);
                        test("C06 外表面只补空格、封合边角、覆盖过期结果及五种导出",
                             files && stable && invalidated && raw["edgeContacts"].toInt()==2 && raw["filledCells"].toInt(-1)==0 &&
                             result["rawEdgeContacts"].toInt()==2 && result["filledCells"].toInt()==2 &&
                             result["edgeContacts"].toInt(-1)==0 && result["cornerContacts"].toInt(-1)==0 &&
                             result["poses"].toInt()==117 && std::abs(result["volume_mm3"].toDouble()-395159.670424)<1.e-4 &&
                             std::abs(raw["volume_mm3"].toDouble()-395140.069736)<1.e-4,
                             report.simplified()+QString(" 导出 %1，清除 %2，按钮稳定 %3").arg(files).arg(invalidated).arg(stable));
                        seal->click();
                        method->setCurrentIndex(2);
                        finishLayout();build->click();finishLayout();
                        const auto allText=details->text();
                        test("C06 四杆 STEP 全部运动体的闭合几何、多体外表面与固定件排除",
                             output->isEnabled() && geometry->isEnabled() && scen->featurePreview.active &&
                             allText.contains("3 个运动体") && allText.contains("跳过 1 项"),allText.simplified());
                        g->grab().save(out.filePath("sweep-all-panel.png"));
                        if(auto* vp=wb->hostBindings().primaryViewport)
                            vp->grabFramebufferImage().save(out.filePath("sweep-all-viewport.png"));
                        auto* first=g->findChild<QSpinBox*>("mxGeometryFirst");if(first)first->setValue(2);
                        sweepOk=sweepOk && !scen->featurePreview.active && !output->isEnabled();
                    }
                    window.unEditInfoWindow();finishLayout();
                    test("C06 四杆七个源零件与三体组合包络、预览和过期清理",sweepOk,info);
                }
                if (name=="pid-measurement.motion.json" || name=="actuator-feedback.motion.json" || name=="rolling-road.motion.json") {
                    QString driveReport;
                    const auto* input=wb->lastPreparedInput();
                    bool pass=input && r && MxMotionExt::verifyTrialDrive(*input,*r,out,name,driveReport);
                    if(pass) {
                        MxMotionUi::MxMotionPlotDockWidget plot;
                        plot.setNamedDocument(&input->document);
                        plot.setResultData(*r);
                        for(const auto& src:r->channels)if(src.sourceType=="drives" && src.variable=="MechanicalPower"){
                            int matches=0;
                            for(const auto& c:plot.discoveredChannels())if(c.sourceType=="drives" &&
                               c.entityId==src.sourceId && c.variableKey=="MechanicalPower") {
                                ++matches;
                                if(size_t(c.y.size())!=src.values.size() ||
                                   !std::equal(c.y.begin(),c.y.end(),src.values.begin()))pass=false;
                            }
                            if(matches!=1){pass=false;driveReport+=QString(" 功率曲线数量 %1").arg(matches);}
                        }
                    }
                    test(name+" 驱动两端全时程、导出与机械功率",pass,driveReport);
                    if (name=="rolling-road.motion.json" && qEnvironmentVariable("MX_TRIAL_ROAD_STEPS")=="1") {
                        QString steps;
                        const bool checked=input && MxMotionExt::verifyTrialRoadSteps(*input,out,steps);
                        test("B23 轮胎滚动步长复核",checked,steps);
                        pass=pass && checked;
                    }
                    valid=valid && pass;
                }
                if(name=="cable-press.motion.json") {
                    QString pressInfo;
                    const bool stable=r && r->frames.size()==501 && MxMotionExt::pressHistory(*r,pressInfo);
                    test("B25 夹持、线缆位置、长度与接触载荷全时程",stable,pressInfo);
                    valid=valid && stable;
                }
                if(name=="rolling-road.motion.json") {
                    // 第 23 项纵向进给副的基本端只绕 Y 定向。副系与全局的 Y 分量相同。
                    {
                        MxMotionUi::MxMotionPlotDockWidget reactions;
                        reactions.setResultData(*r);
                        const auto* joint=channel(*r,"joints",0,"JointReactionTorque");
                        const auto* base=channel(*r,"joints",0,"ReactionTorque");
                        QVector<double> corrected;
                        for (const auto& trace:reactions.discoveredChannels()) {
                            if (trace.sourceType=="joints" && trace.entityId==0 && trace.variableKey=="ReactionTorque_J.Y")
                                corrected=trace.y;
                        }
                        bool match=joint && base && joint->values.size()==1803 && base->values.size()==1803 && corrected.size()==601;
                        double errorMax=0.;
                        for (int f=0;match && f<corrected.size();++f) {
                            const double delta=std::abs(corrected[f]-joint->values[size_t(f)*3+1]);
                            match=delta<1.e-6;
                            errorMax=std::max(errorMax,delta);
                        }
                        match=match && std::abs(corrected[300]+151251.25356627)<.01 &&
                            std::abs(corrected[300]+base->values[901])>4.e6;
                        test("B23 动作端全局反力矩与副系反力矩逐帧核对",match,
                            QString("601 帧  0.6 s 的 My %1 N·mm  最大偏差 %2 N·mm")
                                .arg(corrected.value(300),0,'g',13).arg(errorMax,0,'g',9));
                        valid=valid && match;
                    }
                    wb->setAnimationPlaying(false);wb->seekAnimationFrame(300);finishLayout();
                    const auto* fz=channel(*r,"tires",1,"Fz");
                    const auto* normal=channel(*r,"tires",1,"NormalY");
                    const auto* contact=channel(*r,"tires",1,"Contact");
                    const double secant=std::hypot(1.,.0125);
                    const auto* post=wb->hostBindings().postRenderState;
                    bool ok=r->frames.size()==601 && fz && normal && contact && fz->values.size()==601 && post &&
                        std::abs(fz->values[0]-1500./secant)<1.e-5 && std::abs(fz->values[300]-3900./secant)<1.e-4 &&
                        std::abs(fz->values[600]-1500./secant)<1.e-4 && std::abs(normal->values[300]+.0125/secant)<1.e-8 &&
                        std::all_of(contact->values.begin(),contact->values.end(),[](double c){return c>.5;});
                    int arrows=0;
                    if(post)for(const auto& item:post->measurementLabels)if(item.force && !item.directionOnly)++arrows;
                    if(auto* vp=wb->hostBindings().primaryViewport)vp->grabFramebufferImage().save(out.filePath("rolling-road-annotations.png"));
                    const bool exported=wb->exportMeasurementGeometryCsv(out.filePath("rolling-road-annotations.csv"),&error) &&
                        wb->exportMeasurementCsv(out.filePath("rolling-road-force.csv"),&error);
                    QFile columns(out.filePath("rolling-road-force.csv"));
                    const auto titles=columns.open(QIODevice::ReadOnly)?QString::fromUtf8(columns.readLine()):QString{};
                    test("T05 导出区分质心、运动副两端和驱动点",exported &&
                         titles.contains("质心位置 · X [mm] (bodies/1/Position/0)") &&
                         titles.contains("I 端位移 · X [mm] (joints/0/Displacement/0)") &&
                         titles.contains("J 端位置 · X [mm] (joints/0/PositionJ/0)") &&
                         titles.contains("J 端角速度 · Z [°/s] (joints/1/AngularVelocityJ/2)") &&
                         titles.contains("驱动点位置 · X [mm] (drives/0/Position/0)"),error);
                    test("T05 定高滚过三维道面、起伏高程、接地坐标及力箭头",ok && exported && arrows==3,
                         QString("箭头 %1，0 和 0.6 秒 %2 / %3 N，导出 %4 ").arg(arrows)
                          .arg(fz && !fz->values.empty()?fz->values.front():-1.,0,'g',10)
                          .arg(fz && fz->values.size()>300?fz->values[300]:-1.,0,'g',10).arg(exported)+error);
                    const auto& d=wb->motionDocument();
                    NativeMotionInput input;RigidResult independent;
                    SolverCallbacks cb;
                    double worst=0.;int checked=0;
                    const MxMotionUi::ReadoutGeometryIndex archive(&d,r->channels);
                    cb.measurementFrame=[&](MeasurementFrame&& frame){
                        if(!frame.count || frame.count>r->frames.size())return;
                        const int i=int(frame.count-1);
                        const MxMotionUi::ReadoutGeometryIndex live(&d,frame.readings);
                        for(const auto& c:frame.readings) {
                            if(c.sourceType!="sensors" || (c.sourceId!=20 && c.sourceId!=21 && c.sourceId!=22 && c.sourceId!=25))continue;
                            const auto* old=channel(*r,c.sourceType,c.sourceId,c.variable);
                            if(!old)continue;
                            const auto a=live.resolve(frame.poses,0,c,0);
                            const auto b=archive.resolve(r->frames[i].bodies,i,*old,0);
                            if(!a.force || !b.force || !a.anchored || !b.anchored)continue;
                            ++checked;
                            for(int k=0;k<3;++k) {
                                worst=std::max(worst,std::abs(a.a[k]-b.a[k]));
                                worst=std::max(worst,std::abs(a.globalForceN[k]-b.globalForceN[k]));
                            }
                        }
                    };
                    const bool again=prepare(d,input) && solveNativeMotion(input,independent,error,cb)==SolveStatus::Completed;
                    test("T05 接地三向力及切向力实时标注与回放逐帧一致",again && worst<1.e-5 && checked==2404,
                         QString("%1 项 最大差 %2 ").arg(checked).arg(worst)+error);
                    auto openExisting=[&](QString key,int id){
                        const auto buttons=window.findChildren<QToolButton*>();
                        for(auto* button:buttons) {
                            if(button->property("mxPluginCommandId").toString()!=key || !button->menu())continue;
                            auto* menu=button->menu();
                            QMetaObject::invokeMethod(menu,"aboutToShow",Qt::DirectConnection);
                            for(auto* action:menu->actions())if(action->data().toInt()==id){
                                action->trigger();finishLayout();return window.mainWidget();
                            }
                        }
                        return static_cast<QWidget*>(nullptr);
                    };
                    auto* tire=openExisting("veh.tire_model",1);
                    bool opened=tire && tire->findChild<QPushButton*>("mxTireOpenBench");
                    window.unEditInfoWindow();
                    auto* road=openExisting("veh.road_profile",2);
                    auto* btn=road?road->findChild<QPushButton*>("mxRoadSave"):nullptr;
                    auto* field=road?road->findChild<QComboBox*>("mxRoadType"):nullptr;
                    auto* state=wb->hostBindings().selectionState;
                    // 未改动的已保存道路使用持久曲面，临时三角形会与它重叠闪烁。
                    auto gridMatches=[&](bool selected){
                        if(!state || state->featurePreview.active)return false;
                        for(const auto& symbol:state->modelSymbols)
                            if(symbol.owner=="MxExt.Vehicle.Store.v1" && symbol.entityId==2 && symbol.vertices.size()==707 &&
                               symbol.indices.size()==3600 && !symbol.outline.empty() && !symbol.grid.empty())
                                return !selected || state->symbolSelected(symbol);
                        return false;
                    };
                    auto* grid=road?road->findChild<QCheckBox*>("mxRoadPreview"):nullptr;
                    bool correct=field && btn && btn->isEnabled() && field->currentData()=="Grid" && grid &&
                        grid->isChecked() && gridMatches(true) && state->showSelectedSurfaceGrid;
                    if(correct){
                        grid->click();
                        correct=gridMatches(true) && !state->showSelectedSurfaceGrid;
                        grid->click();
                        correct=correct && gridMatches(true) && state->showSelectedSurfaceGrid;
                    }
                    if(correct){
                        QTemporaryDir temp;
                        const auto nonNative=qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
                        qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
                        const QString file=temp.filePath("sample.csv");
                        guard.start(3500);acceptSaveDialog(road,file);btn->click();guard.start(350);
                        qApp->setAttribute(Qt::AA_DontUseNativeDialogs,nonNative);
                        QFile f(file);
                        const auto bytes=f.open(QIODevice::ReadOnly)?f.readAll():QByteArray();
                        QSaveFile result(out.filePath("rolling-road-samples.csv"));
                        correct=bytes.count('\n')==708 && result.open(QIODevice::WriteOnly) &&
                            result.write(bytes)==bytes.size() && result.commit();
                        road->grab().save(out.filePath("rolling-road-preview.png"));
                    }
                    window.unEditInfoWindow();finishLayout();
                    test("T05 工具栏展开已有轮胎、道面与 707 个高程节点的坐标法向导出",opened && correct &&
                         gridMatches(false) && !state->showSelectedSurfaceGrid,QString("轮胎 %1，道面 %2").arg(opened).arg(correct));
                    auto& bus=MxPlugin::MxPluginHostImpl::instance();
                    auto* vehicle=bus.findTreeContributorForType(32301);
                    auto snapshot=[&]{
                        QJsonObject saved;
                        bus.exportPluginsToMotionJsonRoot(saved);
                        return saved;
                    };
                    auto hasWheel=[&]{
                        if(!state)return false;
                        for(const auto& s:state->modelSymbols)
                            if(s.owner=="MxExt.Vehicle.Store.v1" && s.entityId==1 && s.outline.size()==226 && s.bodyId>=0)return true;
                        return false;
                    };
                    auto captureState=[&](const QString& file){
                        finishLayout();
                        auto* vp=wb->hostBindings().primaryViewport;
                        return vp && vp->grabFramebufferImage().save(out.filePath(file));
                    };
                    const auto originalSurface=snapshot();
                    const int shownFrame=wb->currentAnimationFrameIndex();
                    const bool historical=wb->isHistoricalResult();
                    const auto samePose=[&]{
                        return wb->lastSolvedResult() && wb->currentAnimationFrameIndex()==shownFrame &&
                            shownFrame==300 && wb->isHistoricalResult()==historical;
                    };
                    bool persisted=gridMatches(false) && hasWheel() && captureState("road-saved.png");
                    if(persisted && vehicle && vehicle->onNodeCheckToggled(1,32301,2,false)){
                        const auto hidden=snapshot();
                        persisted=!gridMatches(false) && hasWheel() && hidden["pluginExtensions"]==originalSurface["pluginExtensions"] &&
                            !hidden["motionVehicleDisplay"].toObject().value("2").toBool(true) && captureState("road-hidden.png");
                        const bool keptFrame=samePose();
                        window.undoStack().undo();finishLayout();
                        persisted=persisted && gridMatches(false) && snapshot()==originalSurface;
                        test("T05 切换道面可见性保留当前回放帧与结果状态",keptFrame && samePose(),
                             QString("隐藏前 %1，撤销后 %2，历史 %3").arg(shownFrame).arg(wb->currentAnimationFrameIndex()).arg(wb->isHistoricalResult()));
                        window.undoStack().redo();finishLayout();
                        persisted=persisted && !gridMatches(false) && snapshot()==hidden;
                        window.undoStack().undo();
                        bus.importPluginsFromMotionJsonRoot(QJsonObject{});
                        persisted=persisted && !gridMatches(false) && !hasWheel();
                        bus.importPluginsFromMotionJsonRoot(hidden);
                        persisted=persisted && !gridMatches(false) && hasWheel() && snapshot()==hidden;
                        bus.importPluginsFromMotionJsonRoot(originalSurface);
                        persisted=persisted && gridMatches(false) && hasWheel() && snapshot()==originalSurface &&
                            captureState("road-reloaded.png");
                    }else persisted=false;
                    test("T05 道面与轮胎关闭面板后保留，树中显隐、撤销重做与重开不改变求解输入",persisted);
                }
                if(name=="aero-panel.motion.json" || name=="cylinder-direction.motion.json" || name=="measurement-load.motion.json") {
                    const auto stem=name.section('.',0,0);
                    wb->setAnimationPlaying(false);
                    wb->seekAnimationFrame(int(r->frames.size())/2);finishLayout();
                    const auto* post=wb->hostBindings().postRenderState;
                    const bool air=name.startsWith("aero");
                    const bool axes=name.startsWith("cylinder");
                    int arrows=0,rulers=0;
                    bool lengthOk=true;
                    if(post) for(const auto& label:post->measurementLabels) {
                        if(label.force) {
                            ++arrows;
                            if(air && (label.directionOnly || std::abs((label.b-label.a).length()-label.forceN.length()*1.25)>2.e-4))lengthOk=false;
                        }
                        if(label.span)++rulers;
                    }
                    QFile annotationFile(out.filePath(stem+"-annotations.csv"));
                    const bool exported=wb->exportMeasurementGeometryCsv(annotationFile.fileName(),&error) &&
                        annotationFile.open(QIODevice::ReadOnly) && annotationFile.readLine().contains("运行编号") &&
                        annotationFile.readLine().contains(air?",力,":",标尺,");
                    auto* vp=wb->hostBindings().primaryViewport;
                    if(vp)vp->grabFramebufferImage().save(out.filePath(stem+"-annotations.png"));
                    test("A14 "+stem+" 标注、箭头比例与全区间坐标导出",exported && lengthOk &&
                          arrows==(air?2:axes?0:1) && rulers==(air?0:axes?2:1),
                          QString("%1 力、%2 尺 ").arg(arrows).arg(rulers)+error);
                }
                if(name=="cylinder-direction.motion.json") {
                    valid=r->frames.size()==361;
                    {
                        QString issue;
                        const auto dir=out.filePath("port-units");
                        const auto spec=QJsonObject{{"inputs",QJsonArray{QJsonObject{{"binding","hydraulicCylinders:1:Command"},
                           {"unit","%"},{"name","opening"}}}},{"outputs",QJsonArray{QJsonObject{{"binding","sensors:10:Value"},{"name","travel"},{"unit","m"}}}}};
                        bool exported=wb->exportFmiAndSimulinkCoSimBundle(dir,spec,&issue);
                        QFile manifest(dir+"/port-mapping.json"),xml(dir+"/modelDescription.xml");
                        if(exported && manifest.open(QIODevice::ReadOnly) && xml.open(QIODevice::ReadOnly)) {
                            const auto ports=QJsonDocument::fromJson(manifest.readAll()).object()["ports"].toArray();
                            const auto model=xml.readAll();
                            exported=ports.size()==2 && ports.at(0).toObject()["effectiveScale"].toDouble()==.01 &&
                                ports.at(1).toObject()["effectiveScale"].toDouble()==.001 && model.contains("UnitDefinitions") &&
                                model.contains("Real unit=\"m\"");
                        } else exported=false;
                        test("H02 端口正反向换算与单位描述导出",exported,issue);
                        wb->openElectroImportPanel(1);
                        QApplication::processEvents();
                        auto* panel=window.mainWidget();
                        auto* parameters=panel?panel->findChild<QTableWidget*>("mxElectroParamTable"):nullptr;
                        auto* summary=panel?panel->findChild<QLabel*>("mxElectroSummaryLabel"):nullptr;
                        bool valid=parameters && summary && parameters->rowCount()==6 && parameters->item(0,4)->text().contains("40 mm");
                        if(valid) {
                            panel->grab().save(out.filePath("parameter-import.png"));
                            QString mapping;
                            const bool chosen=checkParameterEditing(panel,parameters,out,[&]{
                                return wb->motionDocument().entity("electroImports",1)["oneDimPackage"].toObject()
                                    .value("parameters").toArray().at(0).toObject()["targetBinding"].toString();
                            },mapping);
                            test("H02 绑定区三维目标选择与解除",chosen,mapping);
                            QString ports;
                            const bool verifiedPorts=checkPortEditing(panel,out,[&]{
                                return wb->motionDocument().entity("electroImports",1)["oneDimPackage"].toObject();
                            },ports);
                            test("H02 端口跨栏增删与参数展开",verifiedPorts,ports);
                            parameters->item(0,3)->setText("V");
                            QApplication::processEvents();
                            valid=summary->text().contains("缸径") && summary->text().contains("mm");
                            parameters->item(0,3)->setText("m");
                        }
                        test("H02 参数表换算预览和错误定位",valid,summary?summary->text():issue);
                        window.unEditInfoWindow();
                    }
                    wb->openMultiphysicsEntityPanel("hydraulicCylinders",2);
                    QApplication::processEvents();
                    auto* panel=window.mainWidget();
                    auto* direction=panel?panel->findChild<QComboBox*>("mxMpCombo_extensionDirection"):nullptr;
                    auto* label=panel?panel->findChild<QLabel*>("mxActuatorOrientationText"):nullptr;
                    bool ui=direction && label && direction->currentData()=="AgainstAxis" && label->text().contains("减少");
                    if(ui) {
                        panel->grab().save(out.filePath("cylinder-direction-panel.png"));
                        direction->setCurrentIndex(direction->findData("AlongAxis"));
                        ui=label->text().contains("增加") && wb->motionDocument().entity("hydraulicCylinders",2)["extensionDirection"]=="AlongAxis";
                    }
                    test("H01 伸出方向预览与修改",ui,label?label->text():QString());
                    window.unEditInfoWindow();
                }
                if(name=="aero-panel.motion.json") {
                    valid=r->frames.size()==201 && std::abs(last(*r,"vectorForces",6,"Lift")-105.84)<.002;
                    wb->openVectorForceOrBushingPanel(6);
                    QApplication::processEvents();
                    auto* panel=window.mainWidget();
                    auto* kind=panel?panel->findChild<QComboBox*>("mxLoadKind"):nullptr;
                    auto* wind=panel?panel->findChild<MxFunctions::mCalcLineEdit*>("mxAeroWindX"):nullptr;
                    auto* polar=panel?panel->findChild<QTableWidget*>("mxAeroPolar"):nullptr;
                    const bool edited=kind && wind && polar && kind->currentData()=="Aerodynamic" && polar->rowCount()==9;
                    test("P02 气动力面板与原系数表",edited);
                    if(edited) {
                        panel->grab().save(out.filePath("aero-load-panel.png"));
                        wind->setText("72 km/h");wind->setModified(true);
                        QMetaObject::invokeMethod(wind,"editingFinished",Qt::DirectConnection);
                        auto a=wb->motionDocument().entity("vectorForces",6)["aerodynamics"].toObject();
                        test("P02 面板来流速度换算与系数保持",std::abs(a["windMS"].toObject()["x"].toDouble()-20.)<1.e-10 &&
                             a["polar"].toArray().size()==9,wind->text());
                    }
                    window.unEditInfoWindow();
                }
                if(name=="landing-gear.motion.json") {
                    valid=r->events.size()==16 && exportActionEvents(r->events,out.filePath("landing-gear-events.csv"),error);
                    wb->setAnimationPlaying(false);
                    for(double t:{.73,1.25,1.95,3.90}) {
                        wb->seekAnimationTime(t);QApplication::processEvents();
                        if(auto* vp=wb->hostBindings().primaryViewport)
                            vp->grabFramebufferImage().save(out.filePath(QString("landing-gear-%1.png").arg(qRound(t*100))));
                    }
                }
                if(name=="sleeves.motion.json") {
                    auto* deck=window.findChild<QToolButton*>("mxFlexDeckCommand");
                    auto* groups=window.findChild<QToolButton*>("mxInspectFlexPorts");
                    auto* guide=window.findChild<QTextBrowser*>("mxExerciseGuide");
                    if(!guide) for(auto* w:QApplication::allWidgets()) if(w->objectName()=="mxExerciseGuide")guide=qobject_cast<QTextBrowser*>(w);
                    bool openedDeck=false,shown=false,exports=true;
                    QTemporaryDir staging;
                    const auto nonNative=qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
                    qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
                    const bool guideOk=guide && guide->toPlainText().contains("双层轴套");
                    test("F04 双层轴套首次打开的练习说明",guideOk,QString("功能区 %1/%2, 临时目录 %3, 说明 %4").arg(deck!=nullptr).arg(groups!=nullptr).arg(staging.isValid()).arg(guide?guide->toPlainText().simplified().left(38):"无"));
                    if(deck && groups && staging.isValid()) {
                        guard.stop();
                        QTimer timeout;
                        QObject::connect(&timeout,&QTimer::timeout,&window,[&]{
                            if(auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget()))dialog->reject();
                        });
                        timeout.start(6000);
                        QTimer::singleShot(90,&timeout,[&]{
                            auto* dialog=window.findChild<QDialog*>("mxFlexInterfaces");
                            if(!dialog)return;
                            shown=true;dialog->grab().save(out.filePath("sleeves-interface-review.png"));dialog->reject();
                        });
                        groups->click();
                        QTimer::singleShot(120,&timeout,[&]{
                            auto* dialog=window.findChild<QDialog*>("mxFlexDeckDialog");
                            if(!dialog)return;
                            auto* view=dialog->findChild<QTableWidget*>("mxFlexDeckPorts");
                            auto* fmt=dialog->findChild<QComboBox*>("mxFlexDeckFormat");
                            auto* model=dialog->findChild<QPushButton*>("mxFlexSaveDeck");
                            auto* nodes=dialog->findChild<QPushButton*>("mxFlexSaveNodes");
                            openedDeck=view && view->rowCount()==2 && fmt && model && nodes &&
                                view->item(1,1)->text().contains("、") && view->item(1,2)->text()=="16";
                            dialog->grab().save(out.filePath("sleeves-deck.png"));
                            if(openedDeck)for(const QString ext:{"bdf","inp","csv"}) {
                                auto file=staging.filePath("sleeve."+ext);
                                if(ext!="csv")fmt->setCurrentIndex(fmt->findData(ext));
                                acceptSaveDialog(dialog,file);
                                (ext=="csv"?nodes:model)->click();
                                QFile f(file);
                                const auto data=f.open(QIODevice::ReadOnly)?f.readAll():QByteArray();
                                const bool correct=(ext=="bdf"?data.contains("SOL 103") && data.count("SPC1,7,123,")==32 &&
                                    data.contains("DISPLACEMENT(PLOT) = ALL") && data.count("PARAM,POST,-1\n")==1 &&
                                    data.contains("PARAM,COUPMASS,-1\n") &&
                                    data.contains("SET1,1001,1,2,3,4,5,6,7\n+,8,9,10,11,12,13,15,16\n+,17\n"):
                                    ext=="inp"?data.contains("*FREQUENCY") && data.contains("*BOUNDARY"):
                                    data.count('\n')==33 && data.count(",1 2\r\n")==16);
                                QSaveFile save(out.filePath("sleeves-board."+ext));
                                const bool written=!data.isEmpty() && save.open(QIODevice::WriteOnly) && save.write(data)==data.size() && save.commit();
                                test("F04 界面导出 "+ext,correct && written,QString("%1 字节, %2 行, %3 个固定点, 共用 %4").arg(data.size()).arg(data.count('\n')).arg(data.count("SPC1,7,123,")).arg(data.count(",1 2\r\n")));
                                exports=exports && correct && written;
                            }
                            dialog->accept();
                        });
                        deck->click();timeout.stop();guard.start(350);
                    }
                    qApp->setAttribute(Qt::AA_DontUseNativeDialogs,nonNative);
                    test("F04 双层轴套共点识别入口、模型摘要、双格式计算文件和节点表",
                         shown && openedDeck && exports,QString("共点 %1 摘要 %2 写出 %3").arg(shown).arg(openedDeck).arg(exports));
                    RigidFlexResult basis;
                    QString modalError;
                    const bool modalOk=wb->inspectAutoFlexModes(-1,basis,&modalError) &&
                        basis.modalBasis.frequenciesHz.size()==6 && basis.referenceNodes.size()==3*255 &&
                        exportFlexModesCsv(out.filePath("sleeves-modes.csv"),basis,modalError);
                    test("F04 双层轴套模态检查器与节点振型",modalOk,QString("%1 阶 %2 个节点 %3")
                         .arg(basis.modalBasis.frequenciesHz.size()).arg(basis.referenceNodes.size()/3).arg(modalError));
                    const auto& model=wb->motionDocument();
                    const auto def=model.collection("autoFlexBodies").at(0).toObject();
                    const auto plan=planFlexInterfaces(model,def);
                    auto norm=[&](int id) {
                        double q=0;
                        for(int axis=0;axis<3;++axis) q+=std::pow(last(*r,"joints",id,"ReactionForce",axis),2);
                        return std::sqrt(q);
                    };
                    const double fa=norm(1),fb=norm(2);
                    auto finiteXYZ=[](const auto* signal,size_t frames) {
                        return signal && signal->components==3 && signal->values.size()==3*frames &&
                            std::all_of(signal->values.begin(),signal->values.end(),[](double v){return std::isfinite(v);});
                    };
                    QFile annotations(out.filePath("sleeves-annotations.csv"));
                    const bool written=wb->exportMeasurementGeometryCsv(annotations.fileName(),&error)
                        && annotations.open(QIODevice::ReadOnly);
                    const auto lines=written?annotations.readAll().trimmed().split('\n'):QList<QByteArray>{};
                    bool samples=written && lines.size()==1+2*int(r->frames.size());
                    double maxError=0;
                    QSet<QPair<int,int>> seenReactions;
                    for(int n=1;samples && n<lines.size();++n) {
                        const auto row=lines[n].split(',');
                        if(row.size()!=18) {samples=false;break;}
                        const int frame=row[0].toInt()-1;
                        const int id=row[2].split('/').value(1).toInt();
                        const auto* source=channel(*r,"joints",id,"ReactionForce");
                        if(frame<0 || frame>=int(r->frames.size()) || (id!=1 && id!=2) ||
                           !source || source->components!=3 || source->values.size()<3*(frame+1)) {samples=false;break;}
                        double f=0.;
                        for(int axis=0;axis<3;++axis) {
                            const auto v=source->values[3*frame+axis];
                            f+=v*v;
                            maxError=std::max(maxError,std::abs(row[14+axis].toDouble()-v));
                        }
                        maxError=std::max(maxError,std::abs(row[5].toDouble()-std::sqrt(f)));
                        seenReactions.insert(qMakePair(frame,id));
                    }
                    test("F01 两个旋转副共用芯轴接口，独立导出反力矢量与读数",
                         samples && seenReactions.size()==202 && maxError<1.e-8,
                         QString("%1 行，最大差 %2 N ").arg(seenReactions.size()).arg(maxError)+error);
                    const auto expected=QJsonArray{QJsonArray{0},QJsonArray{1,2}};
                    auto manual=model;
                    auto equivalent=def;
                    equivalent["interfaceJointGroups"]=expected;
                    Bridge::upsertEntity(manual,"autoFlexBodies",equivalent);
                    RigidResult manualResult;
                    bool match=solve(manual,manualResult) && manualResult.complete() && manualResult.frames.size()==r->frames.size();
                    double maxDifference=0.,maxImbalance=0.;
                    QFile trace(out.filePath("sleeves-reactions.csv"));
                    match=trace.open(QIODevice::WriteOnly) && match;
                    QTextStream os(&trace);
                    os.setRealNumberPrecision(15);
                    os<<"t (s),A (N),B (N),A balance (N),B balance (N),dx (mm),dy (mm),dz (mm)\n";
                    for(size_t k=0;match && k<r->frames.size();++k) {
                        os<<r->frames[k].seconds;
                        double balance[2]={};
                        for(int i:{1,2}) {
                            const auto* f=channel(*r,"joints",i,"ReactionForce");
                            const auto* f2=channel(manualResult,"joints",i,"ReactionForce");
                            const auto* acc=channel(*r,"bodies",i+1,"Acceleration");
                            if(!k && (!finiteXYZ(f,r->frames.size()) || !finiteXYZ(f2,r->frames.size()) ||
                                      !finiteXYZ(acc,r->frames.size()))) {
                                match=false;break;
                            }
                            const double mass=model.entity("bodies",i+1).value("mass").toDouble();
                            double forces=0.,err=0.;
                            for(int j=0;j<3;++j) {
                                const auto v=f->values[3*k+j];
                                maxDifference=std::max(maxDifference,std::abs(v-f2->values[3*k+j]));
                                const auto required=mass*(acc->values[3*k+j]+(j==2?9810.:0.))*.001;
                                forces+=v*v;
                                // ReactionForce 为 J 端全局力，I 端摆臂所受反力的方向相反。
                                err+=(v+required)*(v+required);
                            }
                            os<<","<<std::sqrt(forces);
                            balance[i-1]=std::sqrt(err);
                            if(k>0)maxImbalance=std::max(maxImbalance,balance[i-1]);
                        }
                        os<<","<<balance[0]<<","<<balance[1];
                        if(const auto* pos=channel(*r,"joints",1,"Displacement"))
                            for(int c=0;c<3;++c) os<<","<<pos->values[3*k+c];
                        os<<"\n";
                    }
                    os.flush();trace.close();
                    for(int i=0;match && i<3;++i) {
                        RigidResult repeat;
                        match=solve(i%2?manual:model,repeat) && repeat.complete() && repeat.frames.size()==r->frames.size();
                        for(int id:{1,2}) {
                            const auto* f=channel(*r,"joints",id,"ReactionForce");
                            const auto* candidate=channel(repeat,"joints",id,"ReactionForce");
                            if(!finiteXYZ(candidate,r->frames.size()) || !f) {match=false;break;}
                            for(size_t row=0;row<f->values.size();++row)
                                maxDifference=std::max(maxDifference,std::abs(candidate->values[row]-f->values[row]));
                        }
                    }
                    test("F01 自动与显式接口五轮逐轴反力相同",match && maxDifference<1.e-6,
                         QString("最大差 %1 N ").arg(maxDifference,0,'g',9)+error);
                    // 步末反力按收敛后的铰点方向输出，线性化积分器在步首组装力。加密时间步检查误差收敛。
                    auto refined=model;
                    for(const auto step:{.001,.0005}) {
                        auto scenario=refined.entity("scenarios",0);
                        scenario["stepSize"]=step;
                        Bridge::upsertEntity(refined,"scenarios",scenario);
                        RigidResult fine;
                        bool fineOK=solve(refined,fine) && fine.complete() && fine.frames.size()==size_t(std::lround(.2/step)+1);
                        double peak=0.,scalarError=0.;
                        for(int i:{1,2}) {
                            const auto* f=channel(fine,"joints",i,"ReactionForce");
                            const auto* a=channel(fine,"bodies",i+1,"Acceleration");
                            if(!finiteXYZ(f,fine.frames.size()) || !finiteXYZ(a,fine.frames.size())) {fineOK=false;break;}
                            const double mass=model.entity("bodies",i+1).value("mass").toDouble();
                            for(size_t k=0;k<fine.frames.size();++k) {
                                double error2=0.,n1=0.,n2=0.;
                                for(int c=0;c<3;++c) {
                                    const double v=f->values[3*k+c],ma=mass*(a->values[3*k+c]+(c==2?9810.:0.))*.001;
                                    error2+=(v+ma)*(v+ma);n1+=v*v;n2+=ma*ma;
                                }
                                peak=std::max(peak,std::sqrt(error2));
                                scalarError=std::max(scalarError,std::abs(std::sqrt(n1)-std::sqrt(n2)));
                            }
                        }
                        test("F01 摆臂平衡随步长加密",fineOK && peak<maxImbalance && scalarError<1.e-5,
                             QString("步长 %1 s，不平衡从 %2 降至 %3 N，力模误差 %4 N ").arg(step).arg(maxImbalance).arg(peak).arg(scalarError)+error);
                        maxImbalance=peak;
                    }
                    valid=r->frames.size()==101 && plan.ports==expected && !plan.needsReview &&
                        def.value("interfaceJointGroups").toArray().isEmpty() && def.value("attachGroups").toArray().isEmpty() &&
                        std::abs(last(*r,"drives",0,"ImposedValue")-25)<1.e-6 && std::abs(last(*r,"drives",1,"ImposedValue")+18)<1.e-6 &&
                        // 双端都使用内存多端口缩减与步中点采样，参考为对端同一模型 101 帧的独立结果。
                        std::abs(fa-2.45398344348)<1.e-4 && std::abs(fb-2.61534064299)<1.e-4;
                    detail+=QString(" 分组 %1，内套反力 %2 N，外套反力 %3 N，绑定 %4")
                        .arg(QString::fromUtf8(QJsonDocument(plan.ports).toJson(QJsonDocument::Compact))).arg(fa,0,'g',10).arg(fb,0,'g',10)
                        .arg(model.bodyPartBindings.size());
                    if(auto* vp=wb->hostBindings().primaryViewport) {
                        vp->fitAll();QApplication::processEvents();
                        vp->grabFramebufferImage().save(out.filePath("sleeves.png"));
                    }
                }
                if(name.endsWith(".zip")) {
                    valid=r->frames.size()==51 && window.assemblyDocument().totalLeafInstanceCount()>=17;
                    if(name.contains("装配")) valid=valid && std::abs(last(*r,"sensors",13,"SensorValue")-2.)<1.e-5;
                    if(auto* vp=wb->hostBindings().primaryViewport) {
                        vp->fitAll();QApplication::processEvents();
                        vp->grabFramebufferImage().save(out.filePath(name.contains("装配")?"guide-pin.png":"pressure-balance.png"));
                    }
                }
                if(name=="平面压力.zip") valid=valid && std::abs(last(*r,"sensors",41,"SensorValue")+20.)<1.e-7;
            }
            test("A01 B10 随包导入复算 "+name,valid && !original.isEmpty() && checksum()==original,detail);
            if(interlock && valid) {
                const auto run=r->runId;
                const auto events=r->events;
                const auto file=out.filePath("双保险中止.mxmres");
                const bool roundTrip=wb->exportMotionResultArchive(file,0,&error) && wb->importMotionResultArchive(file,&error);
                const auto* restored=wb->lastSolvedResult();
                test("B09 机械锁止原因、对象与最后有效帧可重开",roundTrip && restored &&
                    restored->termination==ResultTermination::ConstraintConflict && restored->events==events &&
                    restored->frames.size()==51 && restored->runId==run && !wb->isHistoricalResult(),error);
                guard.stop();
                wb->openAnimationAndContourPanel(true);
                QApplication::processEvents();
                QTimer jumpToEnd;jumpToEnd.setSingleShot(true);
                bool visited=false;
                QObject::connect(&jumpToEnd,&QTimer::timeout,&window,[&] {
                    auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(!dlg || dlg->objectName()!="mxResultHistory")return;
                    auto* frame=dlg->findChild<QSpinBox*>("mxRunFrame");
                    auto* view=dlg->findChild<QPushButton*>("mxViewRun");
                    if(!frame || !view) {dlg->reject();return;}
                    frame->setValue(51);visited=true;view->click();
                });
                jumpToEnd.start(120);guard.start(5000);
                wb->openResultHistory();
                QApplication::processEvents();
                guard.stop();
                auto* anim=window.mainWidget();
                auto* slider=anim?anim->findChild<QSlider*>("mxAnimFrameSlider"):nullptr;
                auto* stamp=anim?anim->findChild<QLabel*>("mxAnimTimeReadout"):nullptr;
                const bool finalFrame=visited && slider && stamp && slider->value()==50 && slider->maximum()==50
                    && wb->currentAnimationFrameIndex()==50 && stamp->text().contains("0.500 s / 0.500 s");
                auto* posMode=anim->findChild<QComboBox*>("mxSeekMode");
                auto* posEdit=anim->findChild<QLineEdit*>("mxSeekValue");
                auto* jumpTo=anim->findChild<QPushButton*>("mxSeekApply");
                auto* issue=anim->findChild<QLabel*>("mxSeekIssue");
                bool seekOk=posMode && posEdit && jumpTo && issue && slider;
                if(seekOk){
                    posMode->setCurrentIndex(1);
                    posEdit->setText("2");jumpTo->click();
                    seekOk=slider->value()==1 && issue->isHidden();
                    posEdit->setText("0");jumpTo->click();
                    seekOk=seekOk && slider->value()==1 && !issue->isHidden();
                    posMode->setCurrentIndex(0);
                    for(auto bad:{"12 N","-0.2 s","5e3 s"}){
                        posEdit->setText(bad);jumpTo->click();
                        seekOk=seekOk && slider->value()==1 && !issue->isHidden();
                    }
                    posEdit->setText("24 ms");jumpTo->click();
                    seekOk=seekOk && slider->value()==2 && issue->isHidden();
                    posEdit->setText("247 ms");jumpTo->click();
                    seekOk=seekOk && slider->value()==25 && issue->isHidden();
                }
                test("B09 时刻与帧号输入、毫秒换算及越界拦截",seekOk,stamp?stamp->text():"");
                wb->seekAnimationTime(.247);
                test("B09 求解记录末帧和跨面板时间轴同步",finalFrame && slider->value()==25 &&
                     stamp->text().contains("0.247 s / 0.500 s"),stamp?stamp->text():"缺少回放时间");
                wb->seekAnimationFrame(50);
                QTimer inspect;inspect.setSingleShot(true);
                bool located=false;
                QObject::connect(&inspect,&QTimer::timeout,&window,[&] {
                    auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(!dlg || dlg->objectName()!="mxResultHistory") return;
                    auto* locate=dlg->findChild<QPushButton*>("mxLocateRunFailure");
                    dlg->grab().save(out.filePath("interlock-history.png"));
                    located=locate && locate->isEnabled();
                    if(located) locate->click(); else dlg->reject();
                });
                inspect.start(120);guard.start(5000);
                wb->openResultHistory();
                guard.start(350);
                QApplication::processEvents();
                auto* panel=window.mainWidget();
                auto* joint=panel?panel->findChild<QComboBox*>("mxJointTypeCombo"):nullptr;
                if(joint) panel->grab().save(out.filePath("interlock-joint.png"));
                test("B07 由求解记录定位造成锁止的固定副",located && joint && joint->currentData()=="Fixed",
                     QString("可定位 %1，面板 %2").arg(located).arg(joint?joint->currentData().toString():"无"));
                window.unEditInfoWindow();
                QApplication::processEvents();
                QTreeWidgetItem* found=nullptr;
                for(auto* tree:window.findChildren<QTreeWidget*>()) {
                    for(QTreeWidgetItemIterator it(tree);*it;++it) {
                        if((*it)->data(0,MxMotionUi::kMotionTreeCollectionRole)=="joints" &&
                           (*it)->data(0,MxMotionUi::kMotionTreeEntityIdRole).toInt()==2) {found=*it;break;}
                    }
                    if(found) break;
                }
                auto active=[&] {return wb->motionDocument().entity("joints",2)["enabled"].toBool(true);};
                const bool changed=found && wb->toggleMotionTreeItemEnabled(found);
                QApplication::processEvents();
                const bool historical=changed && wb->isHistoricalResult() && !active();
                if(changed) window.undoStack().undo();
                const bool undone=changed && active() && !wb->isHistoricalResult();
                if(changed) window.undoStack().redo();
                test("B07 停用保险副、撤销恢复与重做",changed && historical && undone && !active(),
                    QString("模型树 %1，停用 %2，历史 %3，撤销 %4").arg(found!=nullptr).arg(changed).arg(historical).arg(undone));
                const bool open=changed && !active() && wb->runSolveScenario(0,&error);
                const auto* resumed=wb->lastSolvedResult();
                const bool released=open && resumed && resumed->runId!=run && resumed->complete() && resumed->frames.size()==201 &&
                    std::abs(last(*resumed,"drives",1,"ImposedValue")-30.)<1.e-6;
                const auto newFile=out.filePath("解除保险.mxmres");
                const bool saved=released && wb->exportMotionResultArchive(newFile,0,&error) &&
                    wb->importMotionResultArchive(newFile,&error);
                test("B08 B09 停用后完整展开并重新载入，不误标历史",released && saved && !wb->isHistoricalResult() &&
                    wb->lastSolvedResult() && wb->lastSolvedResult()->complete() && !active(),
                    QString("已解锁 %1，存取 %2，历史 %3 ").arg(released).arg(saved).arg(wb->isHistoricalResult())+error);
                test("B10 处理锁止后原练习不变",checksum()==original);
            }
        }
    }
    checkScenarioIsolation(window,slider(),out,test,finishLayout,acceptSaveDialog,guard);
    return failures==0?0:1;
}
} // namespace MxTests
