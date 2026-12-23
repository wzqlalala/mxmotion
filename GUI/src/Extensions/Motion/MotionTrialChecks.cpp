#include "MotionTrial.h"
#include "Advanced/TrialFlexContactChecks.h"
#include "Advanced/TrialMates.h"
#include "Advanced/TrialAssemblyMap.h"
#include "mMechMainWindow.h"
#include "mGeoManager.h"
#include "mGeoPartManager.h"
#include "mGeoNeutralDataManager.h"
#include <QPointer>
#include "Advanced/TrialMateJointCases.h"
#include "Advanced/TrialMateJointChecks.h"
#include "Advanced/TrialMechanismArchiveChecks.h"
#include "Advanced/InputUiChecks.h"
#include "Advanced/TrialAssistantChecks.h"
#include "Advanced/TrialDesktopActions.h"
#include "Advanced/TrialMonitorChecks.h"
#include "Advanced/TrialCableChecks.h"
#include "Advanced/TrialTwinCable.h"
#include "Advanced/TrialStationSlide.h"
#include "MotionExtentFit.h"
#include "Advanced/TrialDriveOutput.h"
#include "Advanced/TrialCableEnvelope.h"
#include "Advanced/TrialCableSection.h"
#include "Advanced/TrialCableEdge.h"
#include "Advanced/TrialCableRouting.h"
#include "Advanced/TrialCableRouteRecord.h"
#include "Advanced/TrialCableDynamics.h"
#include "Advanced/TrialCableHarnessRecord.h"
#include "Advanced/TrialCableRibbon.h"
#include "Advanced/TrialWireConnections.h"
#include "Advanced/TrialCableApplications.h"
#include "IRibbonHost.h"
#include "MotionViewportPixels.h"
#include "mxr/view/CCSMPreRender.h"
#include "mGeneralPickUp.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"
#include "Advanced/TrialReferenceGeometry.h"
#include "Advanced/PointModeUiCheck.h"
#include "Advanced/TrialJointFields.h"
#include "Advanced/TrialParameterSession.h"
#include "MxNativeParameterBinding.h"
#include "MxParameterMatch.h"
#include "Advanced/TrialParameterChecks.h"
#include "Advanced/TrialStudySolver.h"
#include "NativeKinematicStudy.h"
#include "NativeMotionDiagnostics.h"
#include "NativeMeasurementReplay.h"
#include <QVBoxLayout>
#include <QTableWidget>
#include "mDockLayoutManager.h"
#include "DockWidget.h"
#include <QDockWidget>
#include "mxr/view/CCSMRendWidget.h"
#include "MotionSolverController.h"
#include <QTableView>
#include <QComboBox>
#include "MotionOneDimModelBridge.h"
#include "MotionPortMapping.h"
#include <thread>
#include <QSpinBox>
#include <QSlider>
#include "mMotionAnimationPanel.h"
#include "NativePhysicalInput.h"
#include "NativeMotionGeometry.h"
#include "NativeFlexExchange.h"
#include "NativeInitialPose.h"
#include "NativeActionSequence.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "MotionWorkbenchSignals.h"
#include "MotionJsonBridge.h"
#include "BaseMotionPrepare.h"
#include "MotionResultArchive.h"
#include "TrialAdvanced.h"
#include "TrialAircraft.h"
#include "TrialAircraftSystems.h"
#include "mViewTreeFunction.h"
#include "mBrowserWindow.h"
#include "mTreeView.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mFramelessMessageBox.h"
#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QMessageBox>
#include <QFile>
#include <QDir>
#include <QTimer>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QListWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include "mMotionExprBuilderWidget.h"
#include "mPanelHostProvider.h"
#include <QTextStream>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QCheckBox>
#include <QThread>
#include <cmath>
#include "Advanced/TrialControlChecks.h"
#include "Advanced/TrialLoadChecks.h"
#include "Advanced/TrialNativeAssemblyChecks.h"
#include "Advanced/TrialMateSolverChecks.h"
#include "Advanced/TrialWidthPickChecks.h"
#include "Advanced/TrialMateRecognitionChecks.h"
#include "Advanced/TrialPlacementSelection.h"
#include "mTreeModel.h"
#include <QTreeView>
#include "mMeshData.h"

namespace MxMotionExt {
using namespace MotionOcc;
int runLegacyChecks(QWidget*,const QString&);
void checkTrialBoundaries(int,const NativeMotionInput&,const RigidResult&,const std::function<void(bool,QString,QString)>&);
QWidget* trialLiveTable(const MotionOcc::NativeMotionInput&,QWidget*,MotionOcc::SolverCallbacks&);
bool verifyTrialPanels(QWidget*,const QString&,QString&);
bool demonstrateTrial(QWidget*,int,const QDir&,QString&,int,double);
bool verifyTrialCommands(QWidget*,int,const QDir&,QString&);
bool verifyTrialReadout(QWidget*,int,const QDir&,QString&);
bool verifyAdvancedTrial(QWidget*,int,const QString&,QString&);
bool exportTrialAnchors(const QString&,QString&);
bool exportTrialSelection(const QString&,QString&);
bool checkJointAnnotations(const NativeMotionInput&,const RigidResult&,QString&);
bool checkKinematicReadout(const NativeMotionInput&,const RigidResult&,QString&);
bool checkTrialSubsteps(const NativeMotionInput&,const QDir&,QString&);
double liveOrientationError(const ResultChannel&,const RigidResult&,size_t);
namespace {
void pump(int ms=120){
    QElapsedTimer clock;clock.start();
    do {QApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}while(clock.elapsed()<ms);
}
double value(const RigidResult& r,QString group,int id,QString key,int frame=-1) {
    for(const auto& c:r.channels)
        if(c.sourceType==group && c.sourceId==id && c.variable==key && !c.values.empty()) {
            if(frame<0)return c.values.back();
            if(frame<int(c.values.size()))return c.values[frame];
        }
    return std::numeric_limits<double>::quiet_NaN();
}
bool nearValue(double x,double y){return std::abs(x-y)<1.e-6;}
bool solve(ModelData::mModelData* md,MotionModelRecord& rec,int sid,NativeMotionInput& in,RigidResult& r,QString& why) {
    if(!prepareBaseNativeMotion(md,rec,sid,in,why))return false;
    auto status=solveNativeMotion(in,r,why);
    if(r.frames.empty())return false;
    syncSolvedResultToScenario(md,rec,sid,in,r);
    return status==SolveStatus::Completed || !r.complete();
}
}
int runTrialChecks(QWidget* main,const QString& output) {
    if(qEnvironmentVariableIsSet("MX_INPUT_CHECK"))return MxInputChecks::run(main,output,"trial.txt");
    if(QCoreApplication::arguments().contains("--trial-legacy"))return runLegacyChecks(main,output);
    // 在隔离桌面上按物理像素指定窗口，兼顾高分屏与普通笔记本。
    if(qEnvironmentVariableIsSet("MX_TRIAL_SIZE")) {
        main->resize(Trial::trialWindowPixels()/main->devicePixelRatioF());
        pump(85);
    }
    // 联试允许从独立解压目录加载练习，不改动已安装的练习库。
    const auto inputRoot=qEnvironmentVariable("MX_CASES_STAGE").trimmed();
    QDir out(output),files(inputRoot.isEmpty() || !qEnvironmentVariable("MX_TRIAL_CASE_ROOT").trimmed().isEmpty()
        ? trialFolder() : QDir(inputRoot).filePath("docs/examples/measurement"));
    QFile log(out.filePath("trial.txt"));
    if(!log.open(QIODevice::WriteOnly|QIODevice::Truncate))return 2;
    int failed=0,passed=0;
    auto line=[&](QString s){log.write((s+"\n").toUtf8());log.flush();};
    auto test=[&](bool ok,QString name,QString detail=QString()){
        if(ok)++passed;else ++failed;
        line((ok?"PASS  ":"FAIL  ")+name+"   "+detail);
    };
    initAdvanced();
    QTimer guard;
    QObject::connect(&guard,&QTimer::timeout,&guard,[&]{
        auto* w=QApplication::activeModalWidget();
        if(auto* m=qobject_cast<MechMainWindow::mFramelessMessageBox*>(w)){line("提示 "+m->windowTitle());m->reject();}
        else if(auto* m=qobject_cast<QMessageBox*>(w)){line("消息 "+m->text());m->reject();}
    });
    guard.start(150);
    auto shot=[&](QWidget* w,QString name) {
        if(w==main)Trial::trialWindowImage(main).save(out.filePath(name+".png"));
        else if(w)w->grab().save(out.filePath(name+".png"));
    };
    QFile catalog(files.filePath("练习目录.json"));
    const auto rows=catalog.open(QIODevice::ReadOnly)?QJsonDocument::fromJson(catalog.readAll()).array():QJsonArray();
    bool valid=rows.size()>=23;
    QSet<QString> models;
    for(const auto& raw:rows) {
        const auto row=raw.toObject();
        const auto name=row.value("model").toString();
        valid=valid && !models.contains(name.toCaseFolded()) && QFileInfo(files.filePath(name)).isFile();
        models.insert(name.toCaseFolded());
        for(const auto& attachment:row.value("files").toArray())
            valid=valid && QFileInfo(files.filePath(attachment.toString())).isFile();
    }
    test(valid,"试用练习目录",QString("%1 项，含配套文件 · %2").arg(rows.size()).arg(files.absolutePath()));
    auto* hub=MotionPanelHub::instance();
    auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
    if(qEnvironmentVariableIsSet("MX_AIRCRAFT_SYSTEMS_TEST")){
        hub->uneditAll(true);
        MechMainWindow::mViewTreeFunction::newViewportModel();
        if(tree)tree->addModelBrowserTree();
        pump(180);
        QString detail;
        const bool pass=Trial::checkAircraftSystems(main,out,detail);
        test(pass,"航空装配与系统试验",detail);
        line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
        return failed?1:0;
    }
    if(qEnvironmentVariableIsSet("MX_AIRCRAFT_TEST")){
        hub->uneditAll(true);
        MechMainWindow::mViewTreeFunction::newViewportModel();
        if(tree)tree->addModelBrowserTree();
        pump(180);
        QString detail;
        const bool validAircraft=Trial::checkAircraft(main,out,detail);
        test(validAircraft,"航空专项试验",detail);
        line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
        return failed?1:0;
    }
    if(qEnvironmentVariableIsSet("MX_MECHANISM_CHECK_DIR")){
        const QDir directory(qEnvironmentVariable("MX_MECHANISM_CHECK_DIR"));
        const auto names=directory.entryList({"*.motion.json"},QDir::Files,QDir::Name);
        test(!names.isEmpty(),"整周机构练习");
        int serial=0;
        for(const QString& name:names){
            hub->uneditAll(true);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if(tree)tree->addModelBrowserTree();
            pump(150);
            auto* model=activeMeasurementModel();
            if(!model){test(false,name+" 无活动模型");continue;}
            const auto prefix=QString("stage-%1").arg(++serial);
            const auto path=directory.absoluteFilePath(name);
            QFile f(path);
            const auto raw=f.open(QIODevice::ReadOnly)?QJsonDocument::fromJson(f.readAll()).object():QJsonObject{};
            const auto gx=raw["geometryExchange"].toObject();
            const auto step=gx["stepFile"].toString();
            const int count=gx["parts"].toArray().size();
            if(count<4 || step.isEmpty() || !QDir::isRelativePath(step) || !QFileInfo::exists(directory.filePath(step))){
                test(false,name+" 配套 STEP 不完整");continue;
            }
            hub->importMotionJsonInteractive(path);pump(360);
            QElapsedTimer wait;wait.start();
            while(wait.elapsed()<30000 && (hub->isImportingMotionJson() || sourcePartMap(model,measurementDocument()).size()!=count))pump(90);
            auto& rec=mxMotionRecord(model);syncRecordToDocument(model,rec);
            const auto doc=rec.extDoc;
            auto scenarios=doc.collection("scenarios");
            const auto original=raw["motionData"].toObject();
            QString why;
            MxGeo::Poses poses;
            bool ok=sourcePartMap(model,doc).size()==count && doc.bodyPartBindings.size()==4 &&
                doc.root.value("assemblyOffsets").toArray()==raw["assemblyOffsets"].toArray() &&
                doc.collection("joints").size()==original["joints"].toArray().size() &&
                doc.collection("drives").size()==original["drives"].toArray().size() &&
                MxGeo::solveMates(doc,count,poses,why);
            test(ok,name+" 独立读入",QString("部件 %1，绑定 %2，配合 %3，副 %4，驱动 %5  ").arg(sourcePartMap(model,doc).size())
                .arg(doc.bodyPartBindings.size()).arg(doc.root.value("assemblyOffsets").toArray().size())
                .arg(doc.collection("joints").size()).arg(doc.collection("drives").size())+why);
            if(!ok)continue;
            fitExerciseGeometry(-.37,1.,-.27);pump(220);shot(main,prefix);
            if(original["drives"].toArray().isEmpty())continue;
            if(scenarios.isEmpty()){test(false,name+" 无求解方案");continue;}
            NativeMotionInput input;RigidResult result;
            const int sid=scenarios.first().toObject()["id"].toInt(-1);
            QString detail;
            bool done=solve(model,rec,sid,input,result,why);
            const bool cycle=done && Trial::verifyMechanismCycle(doc,result,out.filePath(prefix+".csv"),detail);
            test(cycle,name+" 整周复算",detail+" "+why);
            if(cycle) {
                auto* scenario=rec.scenarios.getData(sid);
                QString info;
                const bool valid=scenario && Trial::verifyMechanismPlayback(input,scenario->getResult(),info);
                test(valid,name+" 装配后逐帧回放",info);
            }
        }
        hub->uneditAll(true);pump();
        line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
        return failed?1:0;
    }
    if(qEnvironmentVariableIsSet("MX_ADVANCED_MATE_TEST")){
        QString detail;
        const bool numerical=MxGeo::verifyAdvancedMateSolver(detail);
        test(numerical,"高级配合求解和试拖",detail);
        detail.clear();
        const bool conversion=Trial::checkMateJointProposals(detail);
        test(conversion,"同轴锁转生成移动副及反例",detail);
        detail.clear();
        const bool recognized=Trial::verifyAdvancedRecognition(detail);
        test(recognized,"高级配合识别与预览",detail);
        detail.clear();
        const bool picked=Trial::verifyWidthPick(main,out,detail);
        test(picked,"双耳座四面拾取及重编辑",detail);
        line(QString("通过 %1，失败 %2").arg(passed).arg(failed));
        return failed?1:0;
    }
    if (qEnvironmentVariableIsSet("MX_RAW_STEP_DIR")) {
        const QDir folder(qEnvironmentVariable("MX_RAW_STEP_DIR"));
        const auto cases=folder.entryList({"04 *.step","00-*.stp"},QDir::Files,QDir::Name|QDir::Reversed);
        test(!cases.isEmpty(),"独立 STEP 文件");
        for(const auto& file:cases) {
            const bool small=file.startsWith("04");
            const int expected=small?6:170;
            const auto prefix=small?QString("gear"):QString("large");
            hub->uneditAll(true);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if(tree)tree->addModelBrowserTree();
            pump(160);
            auto* model=activeMeasurementModel();
            if(!model || !model->getGeoManager()){test(false,file,"新建失败");continue;}
            QElapsedTimer timer;timer.start();
            line("STEP "+file);
            model->getGeoManager()->slotImportGeoFiles(folder.absoluteFilePath(file));
            while(timer.elapsed()<90000){
                pump(80);
                if(sourcePartMap(model,{}).size()>=expected)break;
            }
            pump(380);
            const auto before=measurementDocument();
            const auto structure=Trial::assemblyStructure(model,before);
            auto& geo=model->getGeoEngineDataMgr()->engine().geoCalculate();
            const auto ids=model->getMeshData()->getAllPartIds();
            line(QString("结构 %1 个部件，分支 %2，映射 %3，实体 %4，用时 %5 ms")
                .arg(ids.size()).arg(structure.branches.size()).arg(structure.liveToSlot.size())
                .arg(geo.getAllGeoID(3).size()).arg(timer.elapsed()));
            for(auto id:ids)line(QString("part %1 group %2 slot %3 solid %4 face %5 %6")
                .arg(id).arg(structure.liveToGroup.value(id)).arg(structure.liveToSlot.value(id))
                .arg(geo.getAllGeoIDByPart(id,3).size()).arg(geo.getAllGeoIDByPart(id,2).size())
                .arg(model->getNameByPhyID(MxFunctions::Physical_Part,id)));
            test(structure.liveToSlot.size()==expected && geo.getAllGeoID(3).size()==(small?6:137) &&
                structure.branches.size()==(small?1:64) && before.root.value("assemblyOffsets").toArray().isEmpty() &&
                before.collection("bodies").isEmpty(),prefix+" 独立 STEP 导入");
            int leaves=0,maxDepth=0;
            for(auto* browser:main->findChildren<QTreeView*>()){
                if(!browser->isVisible() || !browser->model())continue;
                auto* source=browser->model();
                std::function<void(QModelIndex,int,int)> visit=[&](QModelIndex parent,int depth,int branch){
                    if(depth>30)return;
                    for(int i=0;i<source->rowCount(parent);++i){
                        const auto index=source->index(i,0,parent);
                        if(!index.isValid())continue;
                        if(branch && !source->rowCount(index)){
                            ++leaves;maxDepth=qMax(maxDepth,branch);
                        }else if(!branch && index.data().toString()=="装配结构" &&
                                 index.data(MechPreData::Roles::ModelRole).toInt()==model->getModelDataID()){
                            browser->expand(index);
                            visit(index,depth+1,1);
                        }else if(depth<2 || branch)visit(index,depth+1,branch?branch+1:0);
                    }
                };
                visit({},0,0);
                if(leaves)break;
            }
            test(leaves==expected,prefix+" 导入后立即显示装配结构",QString("叶件 %1，深度 %2").arg(leaves).arg(maxDepth));
            shot(main,prefix+"-initial");
            QString issue;
            const bool ok=prepareAssemblyGeometry(model,issue);
            test(ok,prefix+" 预备装配",issue);
            if(!ok)continue;
            fitExerciseGeometry(-.36,1.,-.28);
            pump(180);
            QString actions;
            Trial::DesktopActions ui(main,out,prefix,actions);
            const auto open=[&]()->QWidget*{
                auto* btn=ui.ribbon("装配","mxAssemblyRecognize");
                if(!btn || !ui.tap(btn))return nullptr;
                QElapsedTimer timeout;timeout.start();
                while(timeout.elapsed()<60000){
                    ui.wait(80);
                    auto* panel=ui.visible("mxRecognitionPanel");
                    if(panel && panel->property("loaded").toBool())return panel;
                }
                return nullptr;
            };
            timer.restart();
            auto* panel=open();
            auto* list=panel?panel->findChild<QListWidget*>("mxRecognitionItems"):nullptr;
            const auto report=[](QWidget* w){
                const auto* msg=w?w->findChild<QLabel*>("mxRecognitionStatus"):nullptr;
                return msg?msg->text():QString("无面板");
            };
            test(list && list->count() && panel->property("mapped").toInt()==expected,prefix+" 识别",
                report(panel)+actions+QString("，用时 %1 ms").arg(timer.elapsed()));
            ui.wait(220);
            shot(main,prefix+"-recognition");
            if(!list || !list->count())continue;
            for(int i=0;i<list->count();++i)line(QString("candidate %1 %2").arg(i).arg(list->item(i)->toolTip().replace('\n',' ')));
            auto selectRow=[&](int index){
                if(index<0 || index>=list->count())return false;
                list->setCurrentRow(index);
                auto* row=list->item(index);
                const auto box=list->visualItemRect(row);
                ui.tap(list->viewport(),QPoint(box.left()+19,box.center().y()));ui.wait();
                return row->checkState()==Qt::Checked;
            };
            if(small){
                auto* scope=panel->findChild<QComboBox*>("mxRecognitionScope");
                auto* other=panel->findChild<QComboBox*>("mxRecognitionOther");
                auto* filter=panel->findChild<QComboBox*>("mxRecognitionFilter");
                if(!scope || !other || !filter){test(false,prefix+" 筛选控件");continue;}
                scope->setCurrentIndex(scope->findData(2));other->setCurrentIndex(other->findData(1));
                const bool pair=list->count()==3;
                filter->setCurrentIndex(filter->findData(int(MxGeo::Gap)));
                test(pair && list->count()==1 && list->item(0)->text().startsWith("距离"),prefix+" 指定两件和类型筛选");
                filter->setCurrentIndex(0);
                int axisIndex=-1,gapIndex=-1;
                for(int i=0;i<list->count();++i){
                    if(list->item(i)->text().startsWith("同轴"))axisIndex=i;
                    if(list->item(i)->text().startsWith("距离"))gapIndex=i;
                }
                const bool selected=selectRow(axisIndex) && selectRow(gapIndex);
                ui.tap(panel->findChild<QPushButton*>("mxRecognitionOk"));pump();
                const auto paired=measurementDocument().root.value("assemblyOffsets").toArray();
                test(selected && paired.size()==2 && undoTrialEdit(model),prefix+" 同轴和距离一起提交再撤销");
                panel=open();
                list=panel?panel->findChild<QListWidget*>("mxRecognitionItems"):nullptr;
                if(!list || !list->count()){test(false,prefix+" 再次识别");continue;}
                filter=panel->findChild<QComboBox*>("mxRecognitionFilter");
                filter->setCurrentIndex(filter->findData(int(MxGeo::Width)));
                test(list->count()==1 && selectRow(0),prefix+" 筛选居中");
                shot(main,prefix+"-width-detect");
                ui.tap(panel->findChild<QPushButton*>("mxRecognitionOk"));pump();
                auto first=measurementDocument().root.value("assemblyOffsets").toArray();
                test(first.size()==1 && first.at(0).toObject()["type"].toInt()==MxGeo::Width,prefix+" 创建居中");
                const auto advanced=[&]()->QWidget*{
                    if(!ui.tap(ui.ribbon("装配","mxAssemblyAdvanced")))return nullptr;
                    QElapsedTimer wait;wait.start();
                    while(wait.elapsed()<16000){
                        ui.wait(60);auto* p=ui.visible("mxAssemblyOffset");
                        if(p && p->property("ready").toBool())return p;
                    }
                    return nullptr;
                };
                auto* w=advanced();
                if(!w){test(false,prefix+" 打开高级配合",actions);continue;}
                auto* type=w->findChild<QComboBox*>("mxMateType");
                test(type && type->currentData().toInt()==MxGeo::Width && type->findData(int(MxGeo::EqualSpacing))>=0,prefix+" 高级配合入口");
                auto* record=w->findChild<QComboBox*>("mxMateRecord");
                auto* okButton=w->findChild<QPushButton*>("mxMateOk");
                auto* width=w->findChild<QComboBox*>("mxMateWidthMode");
                auto* value=w->findChild<QLineEdit*>("mxMateOffset");
                auto* status=w->findChild<QLabel*>("mxMateStatus");
                if(!record || !okButton || !width || !value || !status){test(false,prefix+" 编辑控件");continue;}
                record->setCurrentIndex(1);pump(150);
                test(okButton->isEnabled() && status->text().contains("两侧间隙"),prefix+" 居中重编辑",status->text());
                shot(main,prefix+"-width-edit");
                width->setCurrentIndex(width->findData("offset"));value->setText("2 mm");pump(160);
                test(!okButton->isEnabled() && status->text().contains("偏置"),prefix+" 拦截超出间隙的偏置",status->text());
                width->setCurrentIndex(width->findData("ratio"));value->setText("75%");pump(200);
                test(okButton->isEnabled() && status->text().contains("两侧间隙"),prefix+" 居中改比例",status->text());
                shot(main,prefix+"-width-ratio");
                if(!okButton->isEnabled()){ui.tap(w->findChild<QPushButton*>("mxMateCancel"));continue;}
                ui.tap(okButton);pump(200);
                const auto updated=measurementDocument().root.value("assemblyOffsets").toArray();
                test(updated.size()==1 && updated.at(0).toObject()["value"].toDouble()==.75 &&
                     updated.at(0).toObject()["widthMode"].toString()=="ratio",prefix+" 保存比例");
                hub->exportMotionJsonInteractive(out.filePath("width.motion.json"));pump(180);
                for(int n=0;n<2;++n){
                    if(!undoTrialEdit(model)){test(false,prefix+" 撤销失败",QString::number(n));break;}
                    test(measurementDocument().root.value("assemblyOffsets").toArray()==(n==0?first:QJsonArray()),prefix+" 撤销"+(n?"居中":"比例"));
                }
                panel=open();
                list=panel?panel->findChild<QListWidget*>("mxRecognitionItems"):nullptr;
                if(!list || !list->count()){test(false,prefix+" 居中撤销后重新识别");continue;}
                const bool checked=selectRow(0);
                ui.tap(panel->findChild<QPushButton*>("mxRecognitionCancel"));pump();
                test(checked && measurementDocument().root.value("assemblyOffsets").toArray().isEmpty(),prefix+" 勾选取消");
                panel=open();
                list=panel?panel->findChild<QListWidget*>("mxRecognitionItems"):nullptr;
                if(!list || !list->count()){test(false,prefix+" 再次打开");continue;}
            }
            const auto originalCount=list->count();
            const bool selected=selectRow(0);
            const auto firstText=list->item(0)->text();
            if(!selected){test(false,prefix+" 勾选");continue;}
            shot(main,prefix+"-preview");
            QPointer<QWidget> alive(panel);
            ui.tap(panel->findChild<QPushButton*>("mxRecognitionOk"));pump(240);
            const auto saved=measurementDocument();
            const auto mates=saved.root.value("assemblyOffsets").toArray();
            test(mates.size()==1,prefix+" 应用配合",alive && alive->isVisible()?report(alive):firstText);
            shot(main,prefix+"-committed");
            if(mates.size()!=1)continue;
            auto duplicate=saved;
            auto copy=mates.first().toObject();copy["id"]=copy["id"].toInt()+1;
            duplicate.root["assemblyOffsets"]=QJsonArray{mates.first(),copy};
            test(!MxGeo::checkMateIndependence(duplicate,expected,copy["id"].toInt(),issue) && issue.contains("重复"),
                 prefix+" 拒绝冗余约束",issue);
            test(undoTrialEdit(model) && measurementDocument().root.value("assemblyOffsets").toArray().isEmpty() &&
                 undoTrialEdit(model,true) && measurementDocument().root.value("assemblyOffsets").toArray()==mates,prefix+" 撤销与重做");
            if(!small && !qEnvironmentVariableIsSet("MX_RAW_STEP_REOPEN_LARGE"))continue;
            panel=open();
            list=panel?panel->findChild<QListWidget*>("mxRecognitionItems"):nullptr;
            test(list && list->count()<originalCount,prefix+" 重复过滤",report(panel));
            if(panel)ui.tap(panel->findChild<QPushButton*>("mxRecognitionCancel"));
            const auto filePath=out.filePath(prefix+"-recognized.motion.json");
            hub->exportMotionJsonInteractive(filePath);pump(280);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if(tree)tree->addModelBrowserTree();
            pump(150);
            hub->importMotionJsonInteractive(filePath);pump(400);
            timer.restart();
            while(timer.elapsed()<60000 && (sourcePartMap(activeMeasurementModel(),measurementDocument()).size()<expected ||
                    measurementDocument().root.value("assemblyOffsets").toArray().isEmpty()))pump(120);
            const auto reopened=measurementDocument();
            test(activeMeasurementModel()!=model && reopened.root.value("assemblyOffsets").toArray()==mates &&
                 sourcePartMap(activeMeasurementModel(),reopened).size()==expected,prefix+" 保存重开");
            shot(main,prefix+"-reopened");
            if(small && QFileInfo::exists(out.filePath("width.motion.json"))){
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if(tree)tree->addModelBrowserTree();
                pump(150);
                hub->importMotionJsonInteractive(out.filePath("width.motion.json"));pump(500);
                timer.restart();
                while(timer.elapsed()<15000 && sourcePartMap(activeMeasurementModel(),measurementDocument()).size()!=expected)pump(80);
                const auto row=measurementDocument().root.value("assemblyOffsets").toArray().at(0).toObject();
                test(row["type"].toInt()==MxGeo::Width && row["widthMode"]=="ratio" &&
                     row["value"].toDouble()==.75 && row["referenceSecondIndex"].toInt()>0 &&
                     sourcePartMap(activeMeasurementModel(),measurementDocument()).size()==expected,prefix+" 居中比例保存重开");
            }
        }
        hub->uneditAll(true);pump();
        line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
        return failed?1:0;
    }
    if (qEnvironmentVariableIsSet("MX_ASSEMBLY_CASE_DIR")) {
        const QDir folder(qEnvironmentVariable("MX_ASSEMBLY_CASE_DIR"));
        const auto cases=folder.entryList(QStringList{"*.motion.json"},QDir::Files,QDir::Name);
        test(cases.size()==4,"装配练习数量");
        for (const QString& file:cases) {
            const int id=file.left(2).toInt();
            const int count=id==2?4:id==4?6:3;
            hub->uneditAll(true);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (tree) tree->addModelBrowserTree();
            pump();
            auto* model=activeMeasurementModel();
            if (!model) {test(false,file,"新建模型失败");continue;}
            hub->importMotionJsonInteractive(folder.filePath(file)); pump(300);
            auto& record=mxMotionRecord(model);
            syncRecordToDocument(model,record);
            auto doc=record.extDoc;
            QJsonArray rows=doc.root["assemblyOffsets"].toArray();
            QString issue;
            MxGeo::Poses poses;
            const bool ok=doc.collection("bodies").size()==count && !rows.isEmpty() &&
                MxGeo::solveMates(doc,count,poses,issue) && MxMotionExt::fitExerciseGeometry(-1.05,1.15,-.82);
            test(ok,file,issue);
            if (!ok) continue;
            pump(280); shot(main,file.left(2)+"-assembly");
            auto freedom=MxGeo::assemblyFreedom(doc,count,id==3?3:2);
            test(freedom.startsWith(id==1?"剩余自由度 6":"剩余自由度 1"),file+" 自由度",freedom);
            QString conversion;
            const bool converted=Trial::verifyMateJointCase(main,out,id,conversion);
            test(converted,file+" 配合转副、绑定、重复检查与撤销",conversion);
            if (id!=2 && id!=4) continue;
            auto angle=rows.last().toObject();
            angle["suppressed"]=false;
            const double goal=id==2?60.:80.;
            angle["value"]=goal;
            rows.replace(rows.size()-1,angle);doc.root["assemblyOffsets"]=rows;
            bool moved=MxGeo::solveMates(doc,count,poses,issue);
            const double rad=goal*std::acos(-1.)/180.;
            const auto actual=poses.value(2).map(id==2?QVector3D(0,200,0):QVector3D(0,0,-265));
            const auto expected=id==2 ? QVector3D(float(200*std::cos(rad)),float(200*std::sin(rad)),0)
                                      : QVector3D(float(265*std::cos(rad)),0,float(-265*std::sin(rad)));
            const auto delta=(actual-expected).length();
            test(moved && delta<1.e-4,file+" 修改安装角",issue+QString(" 定位误差 %1 mm").arg(delta,0,'g',7));
        }
        // 另开视口执行编辑，前面的算例与转副检测不受此处的保存、重开影响。
        const auto loadAssembly=[&](const QString& path){
            hub->uneditAll(true);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if(tree)tree->addModelBrowserTree();
            pump();
            if(!activeMeasurementModel())return false;
            hub->importMotionJsonInteractive(path);pump(250);
            QElapsedTimer timer;timer.start();
            while(hub->isImportingMotionJson() && timer.elapsed()<20000)pump(35);
            auto* layout=MechMainWindow::mDockLayoutManager::getInstance();
            layout->setDockVisible("Curve",false);layout->setDockVisible("Output",false);
            auto* ribbon=MechMainWindow::mMechMainWindow::getInstance()->getRibbonHost();
            if(!ribbon || hub->isImportingMotionJson())return false;
            ribbon->switchToPage("装配");pump(150);
            return activeMeasurementModel() && fitExerciseGeometry(-1.05,1.15,-.95);
        };
        // 从视口真实零件的离散点读出各件三向极值，验证写回的位姿已作用到几何。
        const auto viewportBounds=[](const MxGeo::Poses& transforms){
            QVector<QVector3D> result;
            auto* model=activeMeasurementModel();
            auto* parts=model && model->getGeoManager()?model->getGeoManager()->getGeoPartMgr():nullptr;
            if(!parts)return result;
            const auto map=sourcePartMap(model,measurementDocument());
            for(int i=1;i<=map.size();++i){
                auto* part=parts->getPartPtrById(map.key(i,-1));
                if(!part || part->getGeoDiscreteData().globalPoints.empty())return QVector<QVector3D>{};
                const auto matrix=transforms.value(i);
                QVector3D lo(1.e20f,1.e20f,1.e20f),hi=-lo;
                for(const auto& entry:part->getGeoDiscreteData().globalPoints){
                    const auto& v=entry.second;
                    const auto p=matrix.map(QVector3D(float(v.x()),float(v.y()),float(v.z())));
                    for(int k=0;k<3;++k){lo[k]=qMin(lo[k],p[k]);hi[k]=qMax(hi[k],p[k]);}
                }
                result<<lo<<hi;
            }
            return result;
        };
        for(const auto& file:cases){
            const auto key=file.left(2);
            if(key!="01" && key!="02" && key!="04")continue;
            const int count=key=="02"?4:6;
            const double goal=key=="02"?60.:80.;
            if(!loadAssembly(folder.filePath(file))){test(false,file+" 装配页签打开");continue;}
            const auto before=measurementDocument();
            const auto mates=before.root["assemblyOffsets"].toArray();
            auto* button=main->findChild<QToolButton*>("mxAssemblyPageMate");
            if(!button || !button->isVisible() || !button->isEnabled() || mates.isEmpty()){
                test(false,file+" 装配配合入口");continue;
            }
            button->click();
            QPointer<QWidget> panel;
            QElapsedTimer timer;timer.start();
            while(!panel && timer.elapsed()<10000){
                pump(30);
                for(auto* w:main->findChildren<QWidget*>("mxAssemblyOffset"))
                    if(w->isVisible() && w->property("ready").toBool()){panel=w;break;}
            }
            if(!panel){test(false,file+" 装配配合面板");continue;}
            auto* list=panel->findChild<QComboBox*>("mxMateRecord");
            auto* off=panel->findChild<QCheckBox*>("mxMateSuppressed");
            auto* value=panel->findChild<QLineEdit*>("mxMateOffset");
            auto* status=panel->findChild<QLabel*>("mxMateStatus");
            auto* ok=panel->findChild<QPushButton*>("mxMateOk");
            if(!list || !off || !value || !status || !ok){test(false,file+" 已有配合控件");continue;}
            if(key=="01"){
                auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* v=vm?vm->getPreRenderWidget():nullptr;
                auto* canvas=v?v->getOsgWidget():nullptr;
                auto* first=panel->findChild<QPushButton*>("mxMateMovingPick");
                auto* second=panel->findChild<QPushButton*>("mxMateReferencePick");
                auto* moving=panel->findChild<QComboBox*>("mxMateMovingInstance");
                auto* ref=panel->findChild<QComboBox*>("mxMateReferenceInstance");
                if(!canvas || !first || !second || !moving || !ref || !v->getCameraController()){
                    test(false,file+" 拾取控件");continue;
                }
                pump(250);
                // 还原从参数区切换到三维画布时的点击焦点，覆盖原生鼠标分派。
                QString events;
                Trial::DesktopActions ui(main,out,"pin",events);
                QApplication::setActiveWindow(main->window());
                const auto tap=[&](QWidget* w,QPoint pt){
                    ui.hover(w,pt);
                    ui.tap(w,pt);
                };
                const auto pickFace=[&](glm::vec3 point){
                    const auto xy=v->getCameraController()->worldToScreen(point);
                    const MotionViewportPixels px(v,v->getCameraController()->getCameraState());
                    const QPoint at(qRound(xy.x/px.xScale),qRound(xy.y/px.yScale));
                    canvas->setFocus(Qt::MouseFocusReason);
                    tap(canvas,canvas->mapFromGlobal(v->mapToGlobal(at)));
                };
                auto* clear=panel->findChild<QPushButton*>("mxMateClear");
                if(!clear){test(false,file+" 重选入口");continue;}
                const auto measured=viewportBounds({});
                pickFace({-43,0,19});
                pickFace({-62,-58,72});
                test(ok->isEnabled() && moving->currentData().toInt()==2 && ref->currentData().toInt()==1 &&
                    status->text().contains("同轴"),file+" 直接连点孔与销",status->text().simplified());
                if(clear->isEnabled())tap(clear,clear->rect().center());
                tap(first,first->rect().center());
                pickFace({-43,0,19});
                test(moving->currentData().toInt()==1 && panel->property("activeSide").toInt()==1,
                     file+" 先点左孔内壁",first->text()+" "+second->text()+" "+status->text().simplified());
                shot(main,"01-hole");
                tap(second,second->rect().center());
                pickFace({-62,-58,72});
                const bool aligned=ok->isEnabled() && moving->currentData().toInt()==2 && ref->currentData().toInt()==1 &&
                    status->text().contains("同轴") && status->text().contains("剩余自由度 2");
                test(aligned,file+" 手动点参考件再点销轴外圆",first->text()+" "+second->text()+" "+status->text().simplified());
                shot(main,"01-coaxial");
                if(!aligned)continue;
                tap(ok,ok->rect().center());pump(390);
                const auto after=viewportBounds({});
                const auto saved=measurementDocument().root["assemblyOffsets"].toArray();
                bool located=measured.size()==6 && after.size()==6 && saved.size()==mates.size()+1;
                for(int i=0;i<6 && located;++i){
                    const auto delta=(i==2 || i==3)?QVector3D(19,58,0):QVector3D();
                    located=(after[i]-measured[i]-delta).length()<1.e-4;
                }
                test(located,file+" 确定同轴后仅左销移动 (19,58,0) mm");
                shot(main,"01-coaxial-saved");
                if(!located)continue;
                tap(button,button->rect().center());timer.restart();
                while(!ui.visible("mxAssemblyOffset") && timer.elapsed()<5000)pump(40);
                panel=ui.visible("mxAssemblyOffset");
                while(panel && !panel->property("ready").toBool() && timer.elapsed()<8000)pump(40);
                if(!panel || !panel->property("ready").toBool()){test(false,file+" 重新打开装配");continue;}
                status=panel->findChild<QLabel*>("mxMateStatus");
                ok=panel->findChild<QPushButton*>("mxMateOk");
                fitExerciseGeometry(-.35,1.,.55);pump(180);
                pickFace({-43,-18,101});
                shot(main,"01-shoulder");
                fitExerciseGeometry(-.35,1.,-.55);pump(180);
                pickFace({-43,-19,20});
                const bool flush=ok && ok->isEnabled() && status && status->text().contains("贴合") &&
                    status->text().contains("剩余自由度 1");
                test(flush,file+" 选销肩底面和孔座顶面",status?status->text().simplified():QString());
                shot(main,"01-contact");
                if(!flush)continue;
                tap(ok,ok->rect().center());pump(350);
                const auto seated=viewportBounds({});
                bool complete=seated.size()==6 && measurementDocument().root["assemblyOffsets"].toArray().size()==mates.size()+2;
                for(int i=0;i<6 && complete;++i){
                    const auto delta=(i==2 || i==3)?QVector3D(19,58,-81):QVector3D();
                    complete=(seated[i]-measured[i]-delta).length()<1.e-4;
                }
                test(complete,file+" 销肩落座，固定座及右销不动");
                fitExerciseGeometry(-1.05,1.15,-.95);pump(200);
                shot(main,"01-seated");
                if(complete)hub->exportMotionJsonInteractive(out.filePath("01-seated.motion.json"));
                if(complete){
                    QString detail;
                    const bool okAdded=Trial::verifyAddedCylinder(main,out,detail);
                    test(okAdded,file+" 已装配 STEP 新建圆柱并再次配合、导出重开",detail);
                }
                continue;
            }
            list->setCurrentIndex(list->findData(mates.size()-1));pump(150);
            if(!off->isChecked() || !list->currentText().contains("安装角")){
                test(false,file+" 读取原安装角",list->currentText());continue;
            }
            // 四杆向右摆出，预留全行程画幅，前后采用同一视角。
            if(key=="02"){
                auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* surface=vm?vm->getPreRenderWidget():nullptr;
                if(surface && surface->getCameraController()){
                    auto cam=surface->getCameraController();
                    auto state=cam->getCameraState();
                    state.center.x+=46.;state.eye.x+=46.;
                    if(state.projection_type==mxr::CameraState::ProjectionType::ORTHOGRAPHIC)state.ortho_zoom*=1.13;
                    cam->setCameraState(state);cam->applyStateToCamera();cam->update();surface->updatePaint();
                }
            }
            pump(120);shot(main,key+"-angle-before");
            off->click();value->setText(QString::number(goal));pump(300);
            const int affected=panel->property("previewCount").toInt();
            const auto detail=status->text().simplified();
            const bool preview=ok->isEnabled() && affected>1 && detail.contains(QString::number(goal)+"°") &&
                measurementDocument().root.value("assemblyOffsets").toArray()==mates;
            const bool picture=Trial::trialWindowImage(main).save(out.filePath(key+"-angle.png"));
            test(preview && picture,file+" 装配页签修改安装角并预览",QString("预览 %1 件 · ").arg(affected)+detail);
            if(!preview)continue;
            // 用原几何和预期姿态生成极值基准。另按杆长及目标角独立计算铰点。
            auto expectedDoc=before;
            auto rows=mates;
            auto rule=rows.last().toObject();
            rule["suppressed"]=false;rule["value"]=goal;
            rows.replace(rows.size()-1,rule);expectedDoc.root["assemblyOffsets"]=rows;
            MxGeo::Poses transforms;QString issue;
            if(!MxGeo::solveMates(expectedDoc,count,transforms,issue)){test(false,file+" 预期位姿",issue);continue;}
            const auto expected=viewportBounds(transforms);
            auto verify=[&](const QString& phase){
                const auto doc=measurementDocument();
                const auto current=doc.root["assemblyOffsets"].toArray();
                const auto angle=current.at(mates.size()-1).toObject();
                const auto bounds=viewportBounds({});
                double error=0.;
                if(bounds.size()!=2*count || bounds.size()!=expected.size())error=1.e9;
                else for(int i=0;i<bounds.size();++i)error=qMax(error,double((bounds[i]-expected[i]).length()));
                MxGeo::Poses poses;
                const bool solved=MxGeo::solveMates(doc,count,poses,issue);
                const auto hinge=poses.value(2).map(key=="02"?QVector3D(0,200,0):QVector3D(0,0,-265));
                const auto rad=goal*std::acos(-1.)/180.;
                const auto target=key=="02"?QVector3D(float(200*std::cos(rad)),float(200*std::sin(rad)),0)
                                         :QVector3D(float(265*std::cos(rad)),0,float(-265*std::sin(rad)));
                const double delta=(hinge-target).length();
                test(solved && current.size()==mates.size() && !angle["suppressed"].toBool(true) &&
                     nearValue(angle["value"].toDouble(),goal) && delta<1.e-4 && error<1.e-3,
                     file+phase,QString("%1° · 铰点误差 %2 mm · %3 件几何极值最大误差 %4 mm ")
                     .arg(angle["value"].toDouble()).arg(delta,0,'g',6).arg(bounds.size()/2).arg(error,0,'g',6)+issue);
            };
            ok->click();pump(420);
            if(panel && panel->isVisible()){test(false,file+" 确认改角",status->text());continue;}
            verify(" 确认安装角及零件位置");shot(main,key+"-angle-applied");
            const auto path=out.filePath(key+"-angle.motion.json");
            hub->exportMotionJsonInteractive(path);pump();
            if(!QFileInfo(path).isFile() || !loadAssembly(path)){test(false,file+" 导出重开");continue;}
            verify(" 新视口重开安装角及零件位置");pump(150);shot(main,key+"-angle-reopened");
        }
        QString nativeDetail;
        const bool nativeOk=Trial::verifyNativeAssembly(main,out,nativeDetail);
        test(nativeOk,"自建几何直接装配、导出与重开",nativeDetail);
        QString rawDetail;
        const bool rawOk=Trial::verifyRawStepAppend(main,out,rawDetail);
        test(rawOk,"原始 STEP 新增圆柱后装配，再次新建后直接导出",rawDetail);
        hub->uneditAll(true);pump(120);
        line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
        return failed?1:0;
    }
    if(qEnvironmentVariable("MX_TRIAL_CABLE_SECTION")=="1") {
        hub->uneditAll(true);
        MechMainWindow::mViewTreeFunction::newViewportModel();
        if(tree)tree->addModelBrowserTree();
        pump();
        const auto lengthTest=qEnvironmentVariable("MX_TRIAL_LENGTH");
        const auto profile=qEnvironmentVariable("MX_TRIAL_PROFILE");
        const auto target=profile=="32" ? "free-lead.motion.json":profile=="30" ? "route-tray.motion.json":
            lengthTest=="25" || profile=="25" ? "cable-press.motion.json":
            profile=="28"?"twin-slide-b.motion.json":"twin-slide-a.motion.json";
        if (qEnvironmentVariable("MX_TRIAL_ROUTE_SOURCE")!="new") hub->importMotionJsonInteractive(files.filePath(target));
        pump(220);
        QElapsedTimer clock;clock.start();
        while (hub->isImportingMotionJson() && clock.elapsed()<30000) pump(40);
        const auto read=[](int id)->QJsonObject {
            auto* model=activeMeasurementModel();
            if (!model)return {};
            auto& rec=mxMotionRecord(model);
            syncRecordToDocument(model,rec);
            return rec.extDoc.entity("flexibleCables",id);
        };
        const auto history=[](bool redo) {
            auto* model=activeMeasurementModel();
            return model && canUndoTrialEdit(model,redo) && undoTrialEdit(model,redo);
        };
        const auto open=[&]{hub->openEditExtendedEntity("flexibleCables",0);};
        const auto close=[&]{hub->uneditAll(true);};
        const auto image=[&](const QString& id){shot(main,id);};
        auto controller=[](QWidget* w) {
            auto* host=w->parentWidget();
            while (host && !dynamic_cast<MechMainWindow::FoldSection*>(host)) host=host->parentWidget();
            return host?host->findChild<MechMainWindow::mPickWidgetController*>("native_edgeController"):nullptr;
        };
        auto edgeActive=[&](QWidget* w) {
            auto* c=controller(w);
            return c && c->isPickActive();
        };
        auto edgePick=[&](QWidget* w,const QString& feature) {
            auto* c=controller(w);
            auto* md=activeMeasurementModel();
            if (!c || !md || !md->getGeoEngineDataMgr()) return false;
            if (feature=="mouse") {
                auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* render=vm ? vm->getPreRenderWidget() : nullptr;
                if (!render || !render->getCameraController() || !render->getOsgWidget()) return false;
                const auto camera=render->getCameraController();
                auto* surface=render->getOsgWidget();
                const auto screen=camera->worldToScreen({-16.284271f,34.f,84.284271f});
                const MotionViewportPixels pixels(surface,camera->getCameraState());
                const QPoint pos(qRound(screen.x/pixels.xScale),qRound(screen.y/pixels.yScale));
                line(QString("视口单击 %1, %2   边过滤 %3").arg(pos.x()).arg(pos.y()).arg(int(render->getPickFilter())));
                if (!surface->rect().contains(pos)) return false;
                for (auto type:{QEvent::MouseMove,QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
                    const auto b=type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton;
                    QMouseEvent ev(type,pos,surface->mapToGlobal(pos),b,type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                    QApplication::sendEvent(surface,&ev);
                    pump(type==QEvent::MouseMove?160:40);
                }
                pump(140);
                return true;
            }
            const auto& bindings=mxMotionRecord(md).extDoc.bodyPartBindings;
            auto& engine=md->getGeoEngineDataMgr()->engine();
            QStringList seen;
            for (auto pos=bindings.cbegin();pos!=bindings.cend();++pos)
                for (const int pid:pos.value()) {
                    for (const int e:engine.geoCalculate().getAllGeoIDByPart(pid,1)) {
                        const EventDispatcher::mGeoObjectRef ref(GeoNeutralData::GN_ShapeType::Edge,e);
                        const auto length=engine.curveLength(ref);
                        const auto pts=engine.edgeSamplesUniformAbscissa(ref,6);
                        if (pts.empty()) continue;
                        const auto& p=pts.front().point;
                        seen<<QString("%1/%2 %3 (%4,%5,%6) n=%7").arg(pid).arg(e).arg(length).arg(p.x()).arg(p.y()).arg(p.z()).arg(pts.size());
                        const bool match=feature=="closed"?std::abs(length-75.398223686155)<1.e-5 :
                            feature=="line"?std::abs(length-100.)<1.e-5 && std::abs(p.x()-12.)<1.e-6 && std::abs(p.z()-56.)<1.e-6 :
                            std::abs(length-62.8318530718)<1.e-5 && std::abs(p.y()-34.)<1.e-6;
                        if (!match) continue;
                        line(seen.last());
                        MechMainWindow::PickWidgetData chosen;
                        auto& hit=chosen.pickedData[MxFunctions::PickDataType::GeoEdge].emplace_back();
                        hit.result_id=e;hit.part_id=pid;
                        c->replacePickedDataAndClearSets(chosen.pickedData);
                        return true;
                    }
                }
            line("候选边 "+seen.join(" | "));
            return false;
        };
        const auto routingTest=[&] {
            auto* ribbon=MechMainWindow::ribbonHostRef();
            if (ribbon) ribbon->switchToPage(QStringLiteral("线缆"));
            pump(180);
            auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* render=vm ? vm->getPreRenderWidget():nullptr;
            if (!render || !render->getOsgWidget() || !render->getCameraController()) return false;
            auto* surface=render->getOsgWidget();
            const auto fit=[&]{MxMotionExt::fitExerciseGeometry(-.28,1.,-.52);};
            const auto project=[&](QVector3D p,QPoint& at) {
                auto camera=render->getCameraController();
                auto s=camera->worldToScreen({p.x(),p.y(),p.z()});
                MotionViewportPixels scale(surface,camera->getCameraState());
                at={qRound(s.x/scale.xScale),qRound(s.y/scale.yScale)};
                return true;
            };
            const auto save=[&](const QString& base=QStringLiteral("optimized.motion.json")){
                auto file=out.filePath(base);
                hub->exportMotionJsonInteractive(file);
                pump(180);if (QFileInfo(file).size()<=0) return false;
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (tree) tree->addModelBrowserTree();
                pump(150);hub->importMotionJsonInteractive(file);pump(210);
                QElapsedTimer timer;timer.start();
                while (hub->isImportingMotionJson() && timer.elapsed()<30000) pump(60);
                return !hub->isImportingMotionJson() && !read(1).isEmpty();
            };
            if (qEnvironmentVariable("MX_TRIAL_ROUTE_SOURCE")=="new")
                return verifyFreshCableRouting(surface,pump,test,image,close);
            if (qEnvironmentVariable("MX_TRIAL_ROUTE_RECORD")=="1")
                return recordCableRoute(main,surface,out,[&]{return Trial::trialWindowImage(main);},pump,test,project,read,fit);
            const bool freeLead=profile=="32";
            if (freeLead) {
                if (!verifyWeightLead(surface,project,pump,test,image,read,close,fit,out)) return false;
            } else if (!verifyCableRouting(surface,project,pump,test,image,read,close,history,save,fit,out)) return false;
            auto* model=activeMeasurementModel();
            if (!model) return false;
            auto& rec=mxMotionRecord(model);
            NativeMotionInput input;RigidResult result;QString error;
            if (!solve(model,rec,0,input,result,error)) {test(false,"线缆路径求解",error);return false;}
            if (freeLead) {
                if (!verifyFreeLeadRelease(result,out.filePath("lead-release.csv"),test)) return false;
                const auto initial=qEnvironmentVariable("MX_TRIAL_INITIAL");
                const bool preserve=initial=="preserve";
                const bool applied=initial=="fit" || preserve;
                const auto setStart=[&] {
                    if (!TrialCableStart::choose(main,"native_",1,pump,test,image,read,
                         [&]{hub->openEditExtendedEntity("flexibleCables",1);},close,history)) return false;
                    auto* current=activeMeasurementModel();
                    if (!current) return false;
                    auto& recNow=mxMotionRecord(current);
                    const auto previous=recNow.solvedInputs.find(0);
                    const bool expired=previous==recNow.solvedInputs.end() || !previous->second ||
                        trialSourceKey(previous->second->document,0)!=trialSourceKey(recNow.extDoc,0);
                    test(expired,"改变初态后旧结果失效",{});
                    return expired;
                };
                if (preserve && !setStart()) return false;
                if (initial!="lead" && !verifyFitInstallation(pump,test,image,read,close,save,fit,out)) return false;
                if (initial!="lead" && !applied) return true;
                const auto compute=[&](bool balanced) {
                    auto* current=activeMeasurementModel();
                    if (!current) return false;
                    auto& now=mxMotionRecord(current);
                    NativeMotionInput in;RigidResult solved;QString issue;
                    if (!solve(current,now,0,in,solved,issue)) {
                        test(false,"引线初态求解",issue);return false;
                    }
                    if (!balanced) return TrialCableStart::verifyInstalled(solved,test);
                    const bool fresh=trialSourceKey(in.document,0)==trialSourceKey(now.extDoc,0) &&
                                     MotionOcc::cableStartsInEquilibrium(in.document.entity("flexibleCables",1));
                    test(fresh,"复算结果与当前平衡初态一致",{});
                    return fresh && TrialCableStart::verifyLead(solved,read(1),out,applied,test) &&
                        (applied || TrialCableStart::checkLeadInputs(in,test));
                };
                if (applied && !preserve && !compute(false)) return false;
                if (!preserve && !setStart()) return false;
                const auto selected=read(1);
                const bool reopened=save("equilibrium.motion.json") && read(1)==selected;
                test(reopened,"初态随线缆保存重开",{});
                return reopened && compute(true);
            }
            const auto saved=out.filePath("optimized.mxmres");
            QVector<int> attached;
            const bool archived=MotionResultArchive::saveToFile(saved,model,rec,&error,0) &&
                                MotionResultArchive::loadFromFile(saved,model,rec,&attached,&error);
            test(archived,"优化路径的结果归档重开",error);
            return archived && verifyRoutedHistory(*rec.solvedResults.at(0),out.filePath("optimized.csv"),test);
        };
        const bool ok=profile=="30" || profile=="32" ? routingTest() : qEnvironmentVariable("MX_TRIAL_EDGE")=="1"
            ? verifyCableEdge([&]{return main;},"native_",out,pump,test,image,read,open,close,history,edgePick,edgeActive)
            : lengthTest.isEmpty()
            ? MxMotionExt::verifySectionPicker([&]{return main;},files,out,guard,pump,test,image,read,open,close,history)
            : MxMotionExt::verifyLengthEditor([&]{return main;},"native_",out,lengthTest,pump,test,image,read,open,close,history);
        close();guard.stop();
        line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
        return ok && failed==0?0:1;
    }
    if(qEnvironmentVariable("MX_TRIAL_POINT_MODE")=="1"){
        const auto source=files.filePath("support-moment.motion.json");
        const auto read=[]()->QJsonObject {
            auto* md=activeMeasurementModel();if(!md)return {};
            auto& rec=mxMotionRecord(md);syncRecordToDocument(md,rec);
            return rec.extDoc.entity("vectorForces",1);
        };
        const auto load=[&](const QString& path,QString& err){
            hub->uneditAll(true);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if(tree)tree->addModelBrowserTree();
            pump();
            if(!activeMeasurementModel() || !read().isEmpty()){err="新文档未清空";return false;}
            hub->importMotionJsonInteractive(path);
            pump(180);
            QElapsedTimer timer;timer.start();
            while(hub->isImportingMotionJson() && timer.elapsed()<30000)pump(40);
            if(hub->isImportingMotionJson() || read().isEmpty()){err="偏心载荷导入失败";return false;}
            return true;
        };
        const auto save=[&](const QString& path,QString& err){
            hub->exportMotionJsonInteractive(path);
            pump();
            if(QFileInfo(path).size()<=0){err="导出未生成文件";return false;}
            return true;
        };
        const auto open=[&]{hub->openEditVectorForce(1);};
        const auto takeHistory=[](bool redo){
            auto* md=activeMeasurementModel();
            return md && canUndoTrialEdit(md,redo) && undoTrialEdit(md,redo);
        };
        const bool ok=PointModeUiCheck::run(out,source,"mxMotionLoadKind",load,save,read,open,takeHistory,test);
        hub->uneditAll(true);guard.stop();
        line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
        return ok && failed==0 ? 0:1;
    }
    const auto select=qEnvironmentVariable("MX_TRIAL_CASES").split(',',QString::SkipEmptyParts);
    for(int j=0;j<rows.size();++j) {
        const auto row=rows.at(j).toObject();
        const QString id=QString("%1").arg(j+1,2,10,QChar('0'));
        if(!select.isEmpty() && !select.contains(id))continue;
        const auto name=row["model"].toString();
        const bool stationSlide=name=="station-slide.motion.json";
        const bool routeTray=name=="route-tray.motion.json";
        const bool rig=name=="engine-harness.motion.json";
        line("开始 "+id+" "+name);
        const auto path=files.filePath(name);
        if(!QFileInfo::exists(path)){test(false,id,"缺文件");continue;}
        if(j>0){
            hub->uneditAll(true);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if(tree)tree->addModelBrowserTree();
            pump();
        }
        auto* md=activeMeasurementModel();
        if(!md){test(false,id,"未创建工程");continue;}
        if(j==0) {
            bool found=false;
            QTimer::singleShot(180,main,[&]{
                auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!d)return;
                shot(d,"exercises");
                if(auto* search=d->findChild<QLineEdit*>())search->setText("S12");
                auto* list=d->findChild<QListWidget*>();
                found=list && list->currentRow()==0;
                d->accept();
            });
            showTrialExercises(main);
            test(found,id+" 搜索并打开");
        } else {
            const auto problem = hub->importMotionJsonSync(path);
            if (!problem.isEmpty()) {
                test(false, id + " 导入 " + name, problem);
                continue;
            }
        }
        pump();
        auto& rec=mxMotionRecord(md);
        syncRecordToDocument(md,rec);
        if (qEnvironmentVariableIntValue("MX_FLEX_CONTACT_CHECK") == 1) {
            const auto prefix = out.filePath(id);
            fitExerciseGeometry(-.32, 1., -.38);
            pump(240);
            shot(main, id + "-model");
            if (!rec.extDoc.collection("contacts").isEmpty()) {
                QString detail;
                const int key = rec.extDoc.collection("contacts").first().toObject()["id"].toInt(-1);
                const bool ok = MxFlexTrial::exercise(main, prefix,
                    [&] { hub->openEditContact(key); }, [&] { hub->uneditAll(true); },
                    [&] { syncRecordToDocument(md, rec); return rec.extDoc.entity("contacts", key); },
                    [&](const QString& file) { return Trial::trialWindowImage(main).save(file); }, detail);
                test(ok, id + " 接触对象、采样和摩擦参数", detail);
            }
            QString restored;
            const auto expected = rec.extDoc;
            const bool kept = MxFlexTrial::roundTrip(prefix, expected, restored,
                [&](const QString& file) { hub->exportMotionJsonInteractive(file); pump(); });
            test(kept, id + " 接触、柔性体和线缆工程重开", restored);
        }
        if ((routeTray || stationSlide || rig) && row["files"].toArray().contains(name.section('.',0,0)+".step")) {
            const auto v=row["viewDirection"].toArray();
            const bool fit=v.size()==3 && MxMotionExt::fitExerciseGeometry(v[0].toDouble(),v[1].toDouble(),v[2].toDouble());
            pump(230);shot(main,id+"-rig");
            test(fit,id+(rig?" 台架视向":routeTray?" 接线盒视向":" 三夹具视向"));
        }
        auto scenarios=rec.extDoc.collection("scenarios");
        if(scenarios.isEmpty()){test(false,id,"导入后没有方案");continue;}
        int sid=scenarios.first().toObject()["id"].toInt(-1);
        QString err;
        const bool vehicleHarness=name=="car-vibration.motion.json";
        const bool cableApplication=vehicleHarness || name=="satellite-fold.motion.json" || name=="satellite-fold-clear.motion.json" || name=="satellite-fold-distributed.motion.json";
        if ((cableApplication || name=="engine-branches.motion.json" || name=="cross-slide.motion.json") &&
                qEnvironmentVariableIsSet("MX_TRIAL_WIRES")) {
            const bool branched=name=="engine-branches.motion.json";
            const auto variant=qEnvironmentVariable("MX_TRIAL_WIRES");
            const auto wait=[](int ms){pump(ms);};
            const auto image=[&](const QString& key){shot(main,key);};
            const auto cable=[&](int key){syncRecordToDocument(md,rec);return rec.extDoc.entity("flexibleCables",key);};
            const auto page=[] {if (auto* ribbon=MechMainWindow::ribbonHostRef()) ribbon->switchToPage(QStringLiteral("线缆"));};
            page();
            const auto v=row.value("viewDirection").toArray();
            test(v.size()==3 && MxMotionExt::fitExerciseGeometry(v[0].toDouble(),v[1].toDouble(),v[2].toDouble()),
                "练习装配视向",QString());
            pump(280);shot(main,id+"-rig");
            if (cableApplication && variant=="replay") {
                const auto current=[&]()->const MotionOcc::RigidResult*{
                    if (MotionSolverController::instance()->isBusy()) return nullptr;
                    const auto it=rec.solvedResults.find(sid);
                    return it==rec.solvedResults.end()?nullptr:it->second.get();
                };
                const bool ok=MxMotionExt::TrialHarness::record(main,out,
                    [&]{return Trial::trialWindowImage(main);},wait,current,err,id);
                test(ok,"线束界面操作回放",err);
                guard.stop();
                line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
                return ok && !failed?0:1;
            }
            if (variant=="panel") {
                const bool done=MxMotionExt::TrialWires::edit(main,out,branched,wait,test,image,cable,
                    [&](int key){hub->openEditExtendedEntity("flexibleCables",key);},[&]{hub->uneditAll(true);},
                    [&](bool redo){return canUndoTrialEdit(md,redo) && undoTrialEdit(md,redo);});
                test(done,"线束编辑与恢复",QString());
            } else {
                if (variant=="base") {
                    const auto file=out.filePath("saved.motion.json");
                    NativeMotionDocument stored;
                    test(writeNativeMotionDocument(file,rec.extDoc,err,false) && readNativeMotionDocument(file,stored,err) &&
                        stored.collection("flexibleCables")==rec.extDoc.collection("flexibleCables"),"线束关系随工程写入读回",err);
                }
                RigidResult result;NativeMotionInput input;
                const bool ran=solve(md,rec,sid,input,result,err);
                test(ran,"线束动力学",err);
                if (ran) {
                    const auto store=out.filePath(id+".mxmres");
                    QVector<int> attached;
                    const bool archived=MotionResultArchive::saveToFile(store,md,rec,&err,sid) &&
                        MotionResultArchive::loadFromFile(store,md,rec,&attached,&err) && attached.contains(sid) &&
                        rec.solvedResults.at(sid) && rec.solvedResults.at(sid)->runId==result.runId;
                    test(archived,"线束归档重开",err);
                    if (archived) {
                        const bool saved=cableApplication?
                            MxMotionExt::TrialApplications::output(*rec.solvedResults.at(sid),rec.extDoc,vehicleHarness,variant,out,test):
                            MxMotionExt::TrialWires::output(*rec.solvedResults.at(sid),rec.extDoc,branched,variant,out,test);
                        test(saved,"线束归档数据",QString());
                        if (variant=="base") {
                            page();pump(160);
                            const bool check=cableApplication?
                                MxMotionExt::TrialApplications::results(main,[&]{return hub->activeAnimationPanel();},
                                    vehicleHarness,out,wait,test,image):
                                MxMotionExt::TrialWires::results(main,[&]{return hub->activeAnimationPanel();},
                                branched,out,wait,test,image);
                            test(check,"线束结果面板",QString());
                        }
                    }
                }
            }
            guard.stop();
            line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
            return failed==0?0:1;
        }
        const bool balancedHarness=rig && qEnvironmentVariable("MX_TRIAL_INITIAL")=="harness";
        if (balancedHarness) {
            if (auto* ribbon=MechMainWindow::ribbonHostRef()) ribbon->switchToPage(QStringLiteral("线缆"));
            const auto getCable=[&](int key){
                syncRecordToDocument(md,rec);
                return rec.extDoc.entity("flexibleCables",key);
            };
            if (!TrialCableStart::choose(main,"native_",0,[](int ms){pump(ms);},test,
                    [&](const QString& tag){shot(main,tag);},getCable,
                    [&]{hub->openEditExtendedEntity("flexibleCables",0);},[&]{hub->uneditAll(true);},
                    [&](bool redo){return canUndoTrialEdit(md,redo) && undoTrialEdit(md,redo);})) {
                test(false,"31 切换动力线束初态",{});continue;
            }
        }
        if (rig && qEnvironmentVariableIsSet("MX_TRIAL_CABLE_RIBBON")) {
            const auto result=[&]()->const MotionOcc::RigidResult* {
                if (MotionSolverController::instance()->isBusy()) return nullptr;
                const auto it=rec.solvedResults.find(sid);
                return it==rec.solvedResults.end()?nullptr:it->second.get();
            };
            const auto ok=MxMotionExt::TrialHarness::ribbon31(main,"native_",[](int ms){pump(ms);},test,
                [&](const QString& tag){shot(main,tag);},
                [&](int key){syncRecordToDocument(md,rec);return rec.extDoc.entity("flexibleCables",key);},
                [&]{hub->uneditAll(true);},result,
                []{if (auto* ribbon=MechMainWindow::ribbonHostRef()) ribbon->switchToPage(QStringLiteral("线缆"));});
            guard.stop();
            line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
            return ok && failed==0?0:1;
        }
        if (rig && qEnvironmentVariable("MX_TRIAL_HARNESS_RECORD")=="1") {
            if (auto* ribbon=MechMainWindow::ribbonHostRef()) ribbon->switchToPage(QStringLiteral("线缆"));
            pump(240);
            const auto result=[&]()->const MotionOcc::RigidResult*{
                if (MotionSolverController::instance()->isBusy()) return nullptr;
                const auto it=rec.solvedResults.find(sid);
                return it==rec.solvedResults.end()?nullptr:it->second.get();
            };
            const auto ok=MxMotionExt::TrialHarness::record(main,out,[&]{return Trial::trialWindowImage(main);},
                                                            [](int ms){pump(ms);},result,err);
            test(ok,"31 实际操作与复算",err);
            hub->uneditAll(true);
            continue;
        }
        NativeMotionInput in;RigidResult r;
        QElapsedTimer timer;timer.start();
        const bool ran=solve(md,rec,sid,in,r,err);
        const auto secs=r.frames.empty()?-1:r.frames.back().seconds;
        QString detail=QString("帧数 %1  末帧 %2 s  %3  耗时 %4 ms  %5").arg(r.frames.size()).arg(secs,0,'g',10).arg(terminationText(r.termination)).arg(timer.elapsed()).arg(err);
        if(!ran){test(false,id+" 求解",detail);continue;}
        if(QCoreApplication::arguments().contains("--trial-scenes") && qEnvironmentVariable("MX_TRIAL_CLIP")=="xiaomai"){
            QString scope;
            const bool passed=Trial::verifyAssistantActions(main,md->getModelDataID(),rec,sid,out,scope);
            test(passed,id+" 小迈按方案求解与解读",scope);
            continue;
        }
        const double angle=value(r,"drives",1,"ImposedValue");
        bool ok=r.complete();
        if (rig) ok=ok && MxMotionExt::TrialHarness::verify(r,false,detail);
        if (balancedHarness) ok=ok && TrialCableStart::initialHarness(
            r,in.document.entity("flexibleCables",0),out,false,detail);
        const bool twinSlide=name=="twin-slide-a.motion.json" || name=="twin-slide-b.motion.json";
        const bool pressExercise=name=="press-rf.motion.json" || name=="press-ff.motion.json" || name=="press-ff-stiff.motion.json";
        const bool leafExercise=name=="cable-leaf.motion.json" || name=="cable-leaf-distributed.motion.json";
        const bool harnessRig = name=="engine-branches.motion.json" || name=="cross-slide.motion.json" ||
            name=="car-vibration.motion.json" || name=="satellite-fold.motion.json" ||
            name=="satellite-fold-clear.motion.json" || name=="satellite-fold-distributed.motion.json";
        const bool gearExample=name=="A380-A.motion.json" || name=="A380-B.motion.json" ||
                               name=="A380-C.motion.json" || name=="A380-D.motion.json";
        const auto bearingZ=[](const RigidResult& run,int sensor){
            for(const auto& c:run.channels)
                if(c.sourceType=="sensors" && c.sourceId==sensor && c.variable=="SensorValue" &&
                   c.components==3 && c.values.size()>930*3+2)return double(c.values[930*3+2]);
            return std::numeric_limits<double>::quiet_NaN();
        };
        if(gearExample){
            const bool timedOut=name=="A380-C.motion.json";
            ok=timedOut?r.termination==ResultTermination::SequenceTimeout && r.frames.size()==476 && nearValue(secs,4.75):
                ok && r.frames.size()==2401 && nearValue(secs,24.);
            detail+=QString(" 事件 %1。").arg(r.events.size());
            if(!timedOut){
                const double j7=name=="A380-B.motion.json"?-17413.6800:name=="A380-D.motion.json"?-18302.9235:-17557.5043;
                const double j27=name=="A380-B.motion.json"?3443.4289:3586.9338;
                ok=ok && r.events.size()==20 && std::abs(bearingZ(r,4)-j7)<.01 && std::abs(bearingZ(r,5)-j27)<.01;
                detail+=QString(" 9.30 s J7 %1 N，J27 %2 N。").arg(bearingZ(r,4),0,'f',4).arg(bearingZ(r,5),0,'f',4);
            } else {
                // 两扇门的起止共四条。门角未达阈值，五个候选动作必须全部停在原位并各自记录目标。
                QMap<int,double> expected{{3,-300.},{4,-766.03956564685},{5,139.896480875979},
                                          {6,52.007557497058},{7,20.}};
                ok=ok && r.events.size()==9;
                for(int pos=4;pos<r.events.size();++pos) {
                    const auto e=r.events.at(pos).toObject();
                    const int action=e["actionId"].toInt(-1);
                    ok=ok && expected.contains(action) && e["event"]=="超时" &&
                        nearValue(e["time"].toDouble(),4.75) && nearValue(e["readyTime"].toDouble(),4.25) &&
                        nearValue(e["localTime"].toDouble(),.5) && nearValue(e["threshold"].toDouble(),86.) &&
                        nearValue(e["measured"].toDouble(),82.) && e["measurementUnit"]=="°" &&
                        nearValue(e["command"].toDouble(-1.),0.) && nearValue(e["target"].toDouble(),expected.value(action)) &&
                        e["unit"].toString()==(action<5?"mm":"°") && !e["reason"].toString().isEmpty();
                    expected.remove(action);
                }
                ok=ok && expected.isEmpty();
                detail+=QString(" 门角 82°，阈值 86°，同步超时动作 %1 项。").arg(5-expected.size());
            }
            QFile evt(out.filePath(id+"-events.json"));
            if(evt.open(QIODevice::WriteOnly))evt.write(QJsonDocument(r.events).toJson());
        }
        if(j==0) {
            double ab=value(r,"sensors",12,"SensorValue"),ac=value(r,"scalarForces",4,"SignedForce");
            ok=ok && nearValue(ab,90.) && nearValue(ac,200.) && r.frames.size()==51;
            detail+=QString(" AB %1 mm，AC %2 N").arg(ab).arg(ac);
        } else if(j==1)ok=ok && nearValue(angle,45.) && !r.events.isEmpty();
        else if(j==2)ok=r.termination==ResultTermination::SequenceTimeout && r.frames.size()==81 && nearValue(secs,.8) && nearValue(angle,15.);
        else if(j==4)ok=ok && nearValue(value(r,"sensors",81,"SensorValue"),value(r,"emaActuators",1,"ControlSignal")) && value(r,"sensors",80,"SensorValue")>1400.;
        else if(j==7) {
            double delta=0.;
            for(int i=0;i<int(r.frames.size());++i){
                const double sample=value(r,"sensors",13,"SensorValue",i);
                ok=ok && std::isfinite(sample);
                delta=std::max(delta,std::abs(sample-6.+40.*r.frames[i].seconds));
            }
            ok=ok && r.frames.size()==51 && delta<1.e-5;
            detail+=QString("间隙 6→2 mm，逐帧最大差 %1 mm").arg(delta);
        }
        else if(j==8 || j==21)ok=ok && r.frames.size()==201;
        else if(j>=9 && j<=12)ok=ok && r.frames.size()==1601;
        else if(j==13 || j==14)ok=ok && nearValue(value(r,"tires",1,"Fz",0),j==13?1000.:2000.);
        else if(j==15)ok=ok && nearValue(value(r,"sensors",41,"SensorValue"),-20.);
        else if(j==16)ok=r.termination==ResultTermination::ConstraintConflict && r.frames.size()==51 &&
            nearValue(secs,.5) && nearValue(angle,0.) && !r.events.isEmpty() && r.events.last().toObject()["sourceId"].toInt(-1)==2;
        auto gear=[&](const RigidResult& result,QString caseName,double begin,double right){
            auto event=[&](int id,QString kind="启动"){
                for(const auto& v:result.events){
                    auto e=v.toObject();
                    if(e["actionId"]==id && e["event"]==kind)return e;
                }
                return QJsonObject();
            };
            double bottom=0.;
            for(const auto& c:result.channels)
                if(c.sourceType=="sensors" && c.sourceId==7 && c.variable=="SensorValue" && c.components==3)
                    for(size_t k=2;k<c.values.size();k+=3)bottom=std::min(bottom,c.values[k]);
            bool actual=true;
            for(int k=1;k<=8;++k){
                const auto e=event(k,"完成");
                actual=actual && e.contains("actual") && std::abs(e["residual"].toDouble())<=e["tolerance"].toDouble();
            }
            const auto down=event(4)["time"].toDouble(-1),up=event(5)["time"].toDouble(-1);
            const auto lock=event(8,"完成")["time"].toDouble(-1),door=event(3,"完成")["actual"].toDouble(-1);
            const bool exported=exportActionEvents(result.events,out.filePath("landing-gear-"+caseName+".csv"),err);
            const bool pass=exported && result.complete() && result.events.size()==16 && actual &&
                nearValue(down,begin) && nearValue(up,begin+1.45) && nearValue(lock,begin+3.14) &&
                nearValue(event(5)["localTime"].toDouble(-1),.45) && std::abs(door-right)<.05 && std::abs(bottom+800)<.1;
            test(pass,id+" 起落架 "+caseName,QString("事件 %1 放下 %2 s 收回 %3 s 锁定 %4 s 右门 %5° 轮轴最低 %6 mm ")
                .arg(result.events.size()).arg(down).arg(up).arg(lock).arg(door).arg(bottom)+err+result.diagnostics.join(" ").right(200));
            return pass;
        };
        if(j==18)ok=gear(r,"baseline",.75,92.);
        auto aeroValid=[&](const RigidResult& check,double ratio){
            const auto read=[&](QString name){return value(check,"vectorForces",6,name,0);};
            return check.complete() && nearValue(read("AirSpeed"),40.*ratio) &&
                nearValue(read("DynamicPressure"),980.*ratio*ratio) &&
                nearValue(read("Lift"),52.92*ratio*ratio) && nearValue(read("Drag"),3.528*ratio*ratio) &&
                nearValue(read("Fx"),3.528*ratio*ratio) && nearValue(read("Fz"),52.92*ratio*ratio) &&
                nearValue(read("My"),2116.8*ratio*ratio);
        };
        if(j==19){
            ok=aeroValid(r,1.);
            detail+=QString(" 动压 %1 Pa 升力 %2 N 阻力 %3 N 俯仰力矩 %4 N·mm")
                .arg(value(r,"vectorForces",6,"DynamicPressure",0)).arg(value(r,"vectorForces",6,"Lift",0))
                .arg(value(r,"vectorForces",6,"Drag",0)).arg(value(r,"vectorForces",6,"My",0));
        }
        if(j==17) {
            const auto& g=in.geometry;
            ok=ok && g && g->flexBodies.size()==1 && r.frames.size()==101 &&
               nearValue(value(r,"drives",0,"ImposedValue"),25.) && nearValue(value(r,"drives",1,"ImposedValue"),-18.);
            if(ok){
                const auto& ports=g->flexBodies.front().interfaceJointGroups;
                ok=ports.size()==2 && ports.at(0).size()==1 && ports.at(0).front()==0 &&
                   ports.at(1).size()==2 && ports.at(1).front()==1 && ports.at(1).back()==2;
            }
        }
        if(j==20) {
            bool aligned=r.complete() && r.frames.size()==361;
            double maxTravel=0.,minSpeed=0.,maxSpeed=0.,positionError=0.,speedError=0.,forceError=0.;
            auto get=[&](int i,int id,const char* key) {
                const double v=value(r,"hydraulicCylinders",id,key,i);
                aligned=aligned && std::isfinite(v);return v;
            };
            for(int i=0;i<int(r.frames.size());++i) {
                const double v1=get(i,1,"AxisVelocity"),v2=get(i,2,"AxisVelocity");
                const double q1=get(i,1,"AxisDisplacement"),q2=get(i,2,"AxisDisplacement");
                const double f1=get(i,1,"AxisForce"),f2=get(i,2,"AxisForce");
                const double s1=get(i,1,"StrokeChange"),s2=get(i,2,"StrokeChange");
                const double j1=value(r,"joints",1,"Coordinate",i),j2=value(r,"joints",2,"Coordinate",i);
                const double measured=value(r,"sensors",20,"SensorValue",i);
                aligned=aligned && std::isfinite(j1+j2+measured);
                maxTravel=std::max(maxTravel,s1);
                minSpeed=std::min(minSpeed,v1);maxSpeed=std::max(maxSpeed,v1);
                positionError=std::max({positionError,std::abs(q1-j1),std::abs(q2-j2),std::abs(q2-measured),
                    std::abs(q1+q2),std::abs(s1-s2),std::abs(s1-q1)});
                speedError=std::max(speedError,std::abs(v1+v2));
                forceError=std::max(forceError,std::abs(f1+f2));
            }
            ok=aligned && maxTravel>1. && minSpeed< -1. && maxSpeed>1. && positionError<1e-6 && speedError<1e-5 && forceError<1e-4;
            detail+=QString(" 伸出量 %1 mm 速度 %2 至 %3 mm/s 位移、速度、推力误差 %4 mm %5 mm/s %6 N")
                .arg(maxTravel).arg(minSpeed).arg(maxSpeed).arg(positionError).arg(speedError).arg(forceError);
        }
        if(j==22){
            const auto fz=[&](int i){return value(r,"tires",1,"Fz",i);};
            const double factor=1./std::hypot(1.,.0125);
            const double fx=value(r,"tires",1,"Fx",300),fy=value(r,"tires",1,"Fy",300);
            const double stop=value(r,"tires",1,"Vx");
            ok=ok && r.frames.size()==601 && nearValue(fz(0),1500.*factor) &&
               nearValue(fz(300),3900.*factor) && nearValue(fz(600),1500.*factor) &&
               nearValue(value(r,"tires",1,"PointZ",300),16.) && std::abs(stop)<1.e-4;
            for(int i=0;i<601 && ok;++i){
                ok=nearValue(fz(i),value(r,"sensors",20,"SensorValue",i)) &&
                   nearValue(value(r,"tires",1,"Fx",i),value(r,"sensors",21,"SensorValue",i)) &&
                   nearValue(value(r,"tires",1,"Fy",i),value(r,"sensors",22,"SensorValue",i)) &&
                   nearValue(fz(i),150.*value(r,"tires",1,"Deflection",i));
            }
            detail+=QString(" 法向力 %1 / %2 / %3 N，0.6 s 纵向 %4 N 侧向 %5 N，末速 %6 mm/s")
                .arg(fz(0),0,'g',11).arg(fz(300),0,'g',11).arg(fz(600),0,'g',11).arg(fx,0,'g',11).arg(fy,0,'g',11).arg(stop);
        }
        if(j==0 && !QCoreApplication::arguments().contains("--trial-panels")) {
            auto duplicate=in.document;
            auto rail=duplicate.entity("joints",0);
            rail["id"]=3;rail["name"]="重复导轨";
            replaceMeasurementRow(duplicate,"joints",rail);
            const auto report=diagnoseNativeMotion(duplicate,sid,[&](int,NativeMotionInput& sample,QString& message){
                sample=in;sample.document=duplicate;
                return validateNativeMotionDocument(sample.document,message);
            });
            const bool warned=std::any_of(report.items.begin(),report.items.end(),[](const MotionDiagnosticItem& item){
                return item.severity==MotionDiagnosticItem::Severity::Warning && item.message.contains("静不定");
            });
            test(report.hasJacobianAnalysis && report.constraintEquations==11 && report.jacobianRank==6 &&
                 report.redundantEquations==5 && warned,"A09 重复导轨与静不定反力警示",
                 QString("约束方程 %1，秩 %2，冗余 %3，警示 %4。").arg(report.constraintEquations).arg(report.jacobianRank)
                    .arg(report.redundantEquations).arg(warned));
        }
        if(j==1 || j==2 || j==16)detail+=QString(" 主铰 %1° ").arg(angle)+QString::fromUtf8(QJsonDocument(r.events).toJson(QJsonDocument::Compact));
        test(ok,id+" "+name,detail);
        if(!QCoreApplication::arguments().contains("--trial-panels"))
            checkTrialBoundaries(j+1,in,r,test);
        const auto saved=out.filePath(id+".mxmres");
        QVector<int> attached;
        bool archived=MotionResultArchive::saveToFile(saved,md,rec,&err,sid) && MotionResultArchive::loadFromFile(saved,md,rec,&attached,&err);
        auto loaded=rec.solvedResults.at(sid);
        test(archived && attached.contains(sid) && !r.runId.isEmpty() && loaded->runId==r.runId && loaded->events==r.events &&
             loaded->frames.size()==r.frames.size() && loaded->termination==r.termination && loaded->channels.size()==r.channels.size(),id+" 归档重开",err);
        if (rig) {
            MxMotionExt::TrialHarness::check(main,[&]{return hub->activeAnimationPanel();},
                [](int ms){pump(ms);},test,[&](const QString& key){shot(main,key);},out);
            if (qEnvironmentVariable("MX_TRIAL_ARCH")=="1") {
                const bool applied=rec.extDoc.entity("flexibleCables",0)["archOffsetJ"].toDouble()>9.;
                const auto file=out.filePath("31-optimized.motion.json");
                NativeMotionDocument reopened;
                const auto companion=out.filePath("engine-harness.step");
                if (!QFileInfo::exists(companion)) QFile::copy(files.filePath("engine-harness.step"),companion);
                const bool stored=applied && writeNativeMotionDocument(file,rec.extDoc,err,false) &&
                    readNativeMotionDocument(file,reopened,err) &&
                    reopened.entity("flexibleCables",0)==rec.extDoc.entity("flexibleCables",0);
                const bool rollback=applied && undoTrialEdit(md) && !rec.extDoc.entity("flexibleCables",0).contains("archOffsetJ");
                test(rollback,"31 应用预成形并撤销",QString("更新 %1  撤销 %2").arg(applied).arg(rollback));
                if (stored && rollback) {
                    hub->uneditAll(true);
                    pump();
                    const auto previous=rec.extDoc;
                    commitTrialEdit(md,reopened,"重开候选工程");
                    RigidResult confirmed;NativeMotionInput prepared;
                    const bool repeated=solve(md,rec,sid,prepared,confirmed,err) &&
                        TrialHarness::verifyUpdated(confirmed,out,err,prepared.document.entity("flexibleCables",0)) &&
                        (!balancedHarness || TrialCableStart::initialHarness(
                            confirmed,prepared.document.entity("flexibleCables",0),out,true,err));
                    test(repeated,"31 优化后工程另存、重开并复算",err);
                    if (repeated) {
                        hub->openCableDynamics(sid);pump(300);
                        if (auto* a=hub->activeAnimationPanel()) a->setCurrentTime(.846);
                        pump(160);shot(main,"31-after");
                        if (auto* a=hub->activeAnimationPanel()) if (auto* zoom=a->findChild<QPushButton*>("mxCableFrameLine")) zoom->click();
                        pump(250);shot(main,"31-after-local");
                        TrialHarness::verifyRadiusOwner(main,[](int ms){pump(ms);},test,
                            [&](const QString& name){shot(main,name);});
                        hub->uneditAll(true);
                        pump();
                    }
                    commitTrialEdit(md,previous,"恢复原路径");
                    syncSolvedResultToScenario(md,rec,sid,in,r);
                } else test(false,"31 优化后工程另存",err);
            }
            hub->uneditAll(true);
            pump();
        }
        if (name=="pid-measurement.motion.json" || name=="actuator-feedback.motion.json" || name=="rolling-road.motion.json") {
            QString driveReport;
            const bool pass=loaded && verifyTrialDrive(in,*loaded,out,name,driveReport);
            test(pass,id+" 驱动两端全时程、导出与机械功率",driveReport);
            if (name=="rolling-road.motion.json" && qEnvironmentVariable("MX_TRIAL_ROAD_STEPS")=="1") {
                QString steps;
                const bool checked=verifyTrialRoadSteps(in,out,steps);
                test(checked,id+" 轮胎滚动步长复核",steps);
            }
        }
        if (qEnvironmentVariable("MX_TRIAL_RECORDED")=="1" &&
            (name=="pid-measurement.motion.json" || name=="actuator-feedback.motion.json" ||
             name=="rolling-road.motion.json" || name=="平面压力.motion.json")) {
            const bool road=name=="rolling-road.motion.json";
            const int sourceId=road?21:name.startsWith("pid-")?13:name.startsWith("actuator-")?76:41;
            auto* scenario=rec.scenarios.getData(sid);
            if (!scenario || !scenario->hasResult()) {test(false,id+" 测量和功率曲线","无结果");continue;}
            scenario->clearCurveRequests();
            if (road) {
                MechMotionData::mMotionCurveRequest q;
                q.m_sourceType=MechMotionData::CurveSourceType::Drive;
                q.m_sourceId=1;
                q.m_variable=MechMotionData::CurveVariable::NativeChannel;
                q.m_nativeSource="drives";q.m_nativeVariable="MechanicalPower";q.m_nativeComponent=-1;
                q.m_component=MechMotionData::CurveComponent::Magnitude;
                q.m_requestName="滚转功率";q.m_visible=true;
                scenario->addCurveRequest(q);
            }
            hub->openCurvePanel(sid);pump(250);
            auto* curve=hub->activeCurvePanel();
            if (!curve) {test(false,id+" 结果曲线","面板未打开");continue;}
            auto* types=curve->findChild<QComboBox*>("motionCurveSourceCombo");
            auto* objects=curve->findChild<QComboBox*>("motionCurveObjectCombo");
            auto* categories=curve->findChild<QComboBox*>("motionCurveCategoryCombo");
            auto* vars=curve->findChild<QComboBox*>("motionCurveVariableCombo");
            auto* add=curve->findChild<QPushButton*>("motionCurveAddButton");
            if (!types || !objects || !vars || !add) {test(false,id+" 结果曲线","控件不可用");continue;}
            auto group=[&](QString s){types->setCurrentIndex(types->findText(s));pump(75);};
            if (sourceId==13 || sourceId==76) {
                group("驱动");
                objects->setCurrentIndex(objects->findData(sourceId==13?0:1));pump(75);
                QStringList keys;
                for (int k=0;k<std::max(1,categories?categories->count():0);++k) {
                    if(categories && categories->count())categories->setCurrentIndex(k);
                    for(int i=0;i<vars->count();++i)keys<<vars->itemData(i).toString();
                }
                test(keys.contains("Coordinate") && keys.contains("EffortApplied") && keys.count("MechanicalPower")==1 &&
                     !keys.contains("ImposedSpeed") && !keys.contains("ImposedAcc") && !keys.contains("ImposedValue"),
                     id+" 力控驱动仅展示实际运动量",keys.join(","));
            }
            group("传感与控制");
            objects->setCurrentIndex(objects->findData(sourceId));pump(130);
            QStringList shown;
            int occurrences=0;
            for (int i=0;i<objects->count();++i) {
                shown<<objects->itemText(i);
                if (objects->itemData(i).toInt()==sourceId) ++occurrences;
            }
            const auto sensorName=in.document.entity("sensors",sourceId)["name"].toString();
            const bool canAdd=occurrences==1 && objects->currentText().contains(sensorName) &&
                vars->currentData().toString()=="SensorValue" && add->isEnabled();
            test(canAdd,id+" 传感与控制按编号列出求解时的测量",shown.join(" / ")+"  "+vars->currentData().toString());
            if (canAdd) {add->click();pump(160);}
            QFile data(out.filePath(id+"-recorded.csv"));
            bool same=canAdd && curve->exportVisibleSeriesToCsv(data.fileName()) && data.open(QIODevice::ReadOnly);
            QStringList lines;
            if (same) lines=QString::fromUtf8(data.readAll()).trimmed().split('\n');
            same=same && size_t(lines.size())==loaded->frames.size()+1;
            double peakDiff=0.;
            for(int c=0;c<1+int(road);++c) {
                const bool power=road && c==0;
                const ResultChannel* ch=nullptr;
                for(const auto& src:loaded->channels)
                    if(src.sourceType==(power?"drives":"sensors") && src.sourceId==(power?1:sourceId) &&
                       src.variable==(power?"MechanicalPower":"SensorValue"))ch=&src;
                if(!ch || ch->components!=1 || ch->values.size()!=loaded->frames.size()) {same=false;break;}
                for(int i=1;i<lines.size() && size_t(i)<=loaded->frames.size();++i) {
                    bool ok=false;
                    const double x=lines[i].split(',').value(c+1).trimmed().toDouble(&ok);
                    const double diff=std::abs(x-ch->values[size_t(i-1)]);
                    if(!ok || !(diff<1.e-7) || (power && i==316 && !(x<-4055.)))same=false;
                    peakDiff=std::max(peakDiff,diff);
                }
            }
            test(same,id+" 测量和有符号标量逐帧导出",
                 QString("%1 帧  最大差 %2  %3").arg(lines.size()-1).arg(peakDiff).arg(lines.value(0)));
            shot(main,id+"-recorded");
            hub->uneditAll(true);pump(100);continue;
        }
        if (name=="support-moment.motion.json" && qEnvironmentVariable("MX_TRIAL_REACTION")=="1") {
            // 普通新增的传感器曲线（未显式绑定原生通道）也必须遵守已求解的取矩点。
            auto* scenario=rec.scenarios.getData(sid);
            if (!scenario || !scenario->hasResult()) {test(false,"06 取矩点与曲线","无结果");continue;}
            scenario->clearCurveRequests();
            for(int source:{2,3,4}) {
                MechMotionData::mMotionCurveRequest q;
                q.m_sourceType=MechMotionData::CurveSourceType::Sensor;
                q.m_sourceId=source;
                q.m_variable=MechMotionData::CurveVariable::SensorValue;
                q.m_component=MechMotionData::CurveComponent::Z;
                q.m_requestName=QString("传感器 %1 Z").arg(source);
                q.m_visible=true;
                scenario->addCurveRequest(q);
            }
            hub->openCurvePanel(sid);pump(210);
            auto* curve=hub->activeCurvePanel();
            QFile data(out.filePath("06-curve-moments.csv"));
            bool same=curve && curve->exportVisibleSeriesToCsv(data.fileName()) && data.open(QIODevice::ReadOnly);
            QStringList lines;
            if (same) lines=QString::fromUtf8(data.readAll()).trimmed().split('\n');
            same=same && size_t(lines.size())==loaded->frames.size()+1;
            double maxErr=0.;
            for (int c=0;c<3;++c) {
                const ResultChannel* source=nullptr;
                for (const auto& ch:loaded->channels) if (ch.sourceType=="sensors" && ch.sourceId==2+c && ch.variable=="SensorValue") source=&ch;
                if (!source || source->components!=3 || source->values.size()!=3*loaded->frames.size()) {same=false;break;}
                if (std::abs(source->values.back()-(c==0?-1000.:0.))>1.e-6) same=false;
                for (int i=1;i<lines.size() && size_t(i)<=loaded->frames.size();++i) {
                    bool valid=false;
                    const auto z=lines[i].split(',').value(c+1).trimmed().toDouble(&valid);
                    const auto diff=std::abs(z-source->values[size_t(i-1)*3+2]);
                    if (!valid || !(diff<1.e-6))same=false;
                    maxErr=std::max(maxErr,diff);
                }
            }
            test(same,"06 传感器曲线遵循动作端、基本端和指定取矩点",
                QString("偏差 %1 N·mm  末帧 %2").arg(maxErr).arg(lines.value(lines.size()-1)));
            shot(main,"06-reaction-curves");
            hub->uneditAll(true);pump(100);continue;
        }
        if(QCoreApplication::arguments().contains("--trial-monitor")){
            const int which=name=="A380-A.motion.json"?1:name=="A380-B.motion.json"?2:0;
            if (j==1) Trial::checkActionPlot(rec.scenarios.getData(sid),sid,main,out,pump,test);
            else Trial::checkMonitorTransitions(main,sid,r,out,id,which,pump,test);
            if(j==0)Trial::checkSignalExport(rec.scenarios.getData(sid),sid,main,out,pump,test);
            continue;
        }
        if(j==16 && !QCoreApplication::arguments().contains("--trial-panels")){
            // 将已有文件作为目录，稳定复现不可写路径，不依赖本机权限或修改磁盘容量。
            const auto invalid=QDir(saved).filePath("blocked.mxmres");
            const auto snapshot=loaded->runId;
            QString issue;
            const bool failed=!MotionResultArchive::saveToFile(invalid,md,rec,&issue,sid) && !issue.isEmpty();
            bool valid=MotionResultArchive::loadFromFile(saved,md,rec,&attached,&err);
            auto retained=rec.solvedResults.at(sid);
            test(failed && valid && retained && retained->runId==snapshot && retained->events==r.events &&
                 retained->termination==r.termination && retained->frames.size()==51 && nearValue(retained->frames.back().seconds,.5),
                 "B09 写入路径不可用后重开原档",issue);
        }
        if(QCoreApplication::arguments().contains("--trial-panels")){
            auto* layout=MechMainWindow::mDockLayoutManager::getInstance();
            layout->setDockVisible("Curve",false);layout->setDockVisible("Output",false);
            pump(100);
            if (QCoreApplication::arguments().contains("--trial-struct-loads")) {
                Trial::checkLoads(main,out,id,sid,name,in,r,test);
                continue;
            }
            const bool cableChecks=QCoreApplication::arguments().contains("--trial-cables");
            const bool scenes=QCoreApplication::arguments().contains("--trial-scenes");
            if(name=="joint-friction.motion.json" && QCoreApplication::arguments().contains("--trial-friction")){
                Trial::checkJointFields(main,out,id,in,test);
                continue;
            }
            const bool diameterTest=!MxMotionExt::diameterFixture().isEmpty();
            const bool envelopeCheck=qEnvironmentVariable("MX_TRIAL_CABLE_ENVELOPE")=="1";
            const bool pressTest=name=="cable-press.motion.json" && (diameterTest || MxMotionExt::spanFixture() || qEnvironmentVariable("MX_TRIAL_PRESS_SURFACE")=="1");
            const bool twinsTest=(cableChecks || scenes) && twinSlide;
            if (stationSlide || ((diameterTest || !envelopeCheck) && (pressTest || twinsTest))) {
                MxMotionExt::verifyDiameterSnapshot(*loaded,id,test);
                const auto spanMark=[&](double distance,double) {
                    auto* vp=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* view=vp?vp->getPreRenderWidget():nullptr;
                    auto* ctrl=view?view->GetSymbolController():nullptr;
                    const auto symbol=QStringLiteral("mxMotionBendFocus");
                    if (!ctrl || !ctrl->isExistSymbol(symbol)) return false;
                    auto* data=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(symbol);
                    if (!data || !data->_showState || data->_vexter.size()<2) return false;
                    const int n=data->_vexter.size();
                    return std::abs((data->_vexter[n-1]-data->_vexter[n-2]).length()-distance)<.001;
                };
                if (pressTest || stationSlide) {
                    hub->uneditAll(true);
                    const bool entry=MxMotionExt::clickCableInspection(main);
                    test(entry,id+" 线缆与拉索功能区","线缆检查");
                    pump(340);
                    auto* animator=hub->activeAnimationPanel();
                    const auto capture=[&](const QString& tag) {
                        pump(125);shot(main,id+"-"+tag);
                        if (animator) shot(animator->findChild<QWidget*>("motionCableStudy"),id+"-"+tag+"-panel");
                    };
                    if (stationSlide) {
                        auto* view=MechMainWindow::mCurveWindow::getInstance()->getPlotView();
                        const auto original=view?view->getCurveNames():QStringList();
                        const auto chart=[&](const QString& title,const QString& unit,double end) {
                            if (!view) return false;
                            const auto names=view->getCurveNames();
                            if (title.isEmpty()) return names==original;
                            if (names.size()!=1 || !names.front().contains(title) ||
                                view->getAxisSettings(PlotView::Y_Left).title!=unit) return false;
                            auto* line=view->getCurve(names.front());
                            if (!line || line->dataSize()!=loaded->frames.size() ||
                                std::abs(line->sample(line->dataSize()-1).y()-end)>1.e-7) return false;
                            for (size_t k=0;k<loaded->frames.size();++k)
                                if (line->sample(k).x()!=loaded->frames[k].seconds) return false;
                            return true;
                        };
                        MxMotionExt::verifyStationSlide(animator,*loaded,out,pump,test,capture,spanMark,chart);
                    }
                    else if (MxMotionExt::spanFixture())
                        MxMotionExt::verifySpanPosition(animator,*loaded,out,id,pump,test,capture,spanMark);
                    else MxMotionExt::verifyPressSurface(animator,*loaded,out,pump,test,capture);
                    hub->uneditAll(true);pump(80);
                } else {
                    const bool shifted=name=="twin-slide-b.motion.json";
                    hub->uneditAll(true);
                    const bool entry=MxMotionExt::clickCableInspection(main);
                    test(entry,id+" 线缆与拉索功能区","线缆检查");
                    if (!entry) hub->openCableInspection(sid);
                    pump(230);
                    auto* animator=hub->activeAnimationPanel();
                    const auto capture=[&](const QString& tag) {
                        pump(135);shot(main,id+"-"+tag);
                        if (animator) shot(animator->findChild<QWidget*>("motionCableStudy"),id+"-"+tag+"-panel");
                    };
                    const auto mark=[&](bool first) {
                        auto* vp=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                        auto* view=vp?vp->getPreRenderWidget():nullptr;
                        auto* ctrl=view?view->GetSymbolController():nullptr;
                        const auto symbol=QStringLiteral("mxMotionBendFocus");
                        if (!ctrl || !ctrl->isExistSymbol(symbol)) return false;
                        auto* data=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(symbol);
                        if (!data || !data->_showState || data->_vexter.size()<2) return false;
                        const int n=data->_vexter.size();
                        return std::abs((data->_vexter[n-1]-data->_vexter[n-2]).length()-
                                        (first?4.:MxMotionExt::diameterFixture()=="inspect"?(shifted?8.268:.732):(shifted?9.268:.268)))<0.005;
                    };
                    if (MxMotionExt::spanFixture())
                        MxMotionExt::verifySpanPosition(animator,*loaded,out,id,pump,test,capture,spanMark);
                    else MxMotionExt::verifyTwinCable(animator,*rec.solvedResults.at(sid),out,id,shifted,pump,test,capture,mark);
                    hub->uneditAll(true);pump(75);
                }
                if (stationSlide || !envelopeCheck) continue;
            }
            if (envelopeCheck) {
                hub->uneditAll(true);
                if (id=="24") {
                    const bool entry=MxMotionExt::clickCableInspection(main);
                    pump(340);
                    const auto path=out.filePath("24-xyz.csv");
                    test(entry && MxMotionExt::saveCableNodes(hub->activeAnimationPanel(),path,guard),
                         "24 逐帧中心线",path);
                    hub->uneditAll(true);pump(80);
                }
                openAdvanced("sweep",main);pump(240);
                const auto screen=[&](QWidget* panel,const QString& tag){
                    shot(main,id+"-"+tag);
                    if(tag=="envelope")shot(panel,id+"-envelope-panel");
                };
                const auto insertCable=[&](QPushButton* into,QString& why){
                    into->click();pump(200);
                    const auto objects=rec.extDoc.root.value("motionReferenceGeometry").toArray();
                    if(objects.isEmpty()){why+=" 未添加至装配";return false;}
                    auto obj=QJsonDocument::fromJson(QJsonDocument(objects.last().toObject()).toJson()).object();
                    Trial::ReferenceGeometry g;
                    QString reason;
                    if (!g.restore(obj,true,reason)) {why+=" "+reason;return false;}
                    const bool ok=g.sweep.cableId==(id=="28"?1:0) && g.sweep.cableSamples.size()==g.sweep.poses &&
                        !g.sweep.cableSamples.empty() && g.first==1 && g.last==10 &&
                        g.save(Trial::GeometryFile::Poses,out.filePath(id+"-envelope-reopened.csv"),reason);
                    obj["samples"]=QJsonArray{QJsonArray{1,2,.002,-1.,1.,2.,3.,1.,2.,3.}};
                    const bool rejects=!g.restore(obj,false,reason);
                    why+="  归档重开 "+QString::number(ok)+"，拒绝损坏记录 "+QString::number(rejects);
                    return ok && rejects;
                };
                verifyCableEnvelope(main,id,out,pump,test,screen,insertCable,guard);
                hub->uneditAll(true);pump(100);continue;
            }
        if((cableChecks || scenes) && Trial::cableExercise(name)){
                const auto oldRoot=qEnvironmentVariable("MX_TRIAL_CABLE_ARCHIVE");
                if (cableChecks && !oldRoot.isEmpty() && (name=="ribbon-slide.motion.json" || name=="cable-capstan.motion.json")) {
                    const auto oldPath=QDir(oldRoot).filePath(id+".mxmres");
                    const bool rope=name=="cable-capstan.motion.json";
                    attached.clear();
                    const bool reopened=MotionResultArchive::loadFromFile(oldPath,md,rec,&attached,&err) && attached.contains(sid);
                    auto* scenario=rec.scenarios.getData(sid);
                    auto* old=reopened && scenario?scenario->getResult():nullptr;
                    const auto oldRaw=rec.solvedResults.at(sid);
                    const bool hasMesh=old && !old->m_flexBodies.isEmpty() && !old->m_flexBodies.front().m_frames.isEmpty() &&
                        !old->m_flexBodies.front().m_frames.front().m_nodePositions.isEmpty();
                    const bool previous=oldRaw && !oldRaw->flexBodies.empty() && !oldRaw->flexBodies.front().modalCoordinates.empty();
                    auto* hub=MotionPanelHub::instance();
                    hub->uneditAll(true);
                    if (reopened) hub->openAnimation(sid);
                    pump(120);
                    auto* animator=hub->activeAnimationPanel();
                    auto* combo=animator?animator->findChild<QComboBox*>("originalMotionFlexContour"):nullptr;
                    auto* radius=animator?animator->findChild<QLabel*>("motionCableRadius"):nullptr;
                    test(previous && hasMesh && old->m_flexBodies.front().m_frames.front().m_modalQ.isEmpty()==rope &&
                         combo && combo->count()==(rope?1:2) && radius && !radius->isVisible(),
                         id+" 旧版结果保留位移和已有截面应力，隐藏无法核对的名义应力与半径",
                         QString("旧网格 %1，回放网格 %2，物理量 %3 ").arg(previous).arg(hasMesh).arg(combo?combo->count():0)+err);
                    hub->uneditAll(true);pump(60);
                    attached.clear();
                    const bool restored=MotionResultArchive::loadFromFile(saved,md,rec,&attached,&err) &&
                         attached.contains(sid) && rec.solvedResults.at(sid)->runId==r.runId;
                    test(restored,id+" 重开新结果以后恢复本次求解通道",err);
                    if (!restored) continue;
                }
                Trial::checkCableExercise(main,rec.scenarios.getData(sid),sid,in,r,out,id,name,pump,test);
                continue;
            }
            if(cableChecks && name=="sleeves.motion.json"){
                Trial::checkDisplacementPeak(rec.scenarios.getData(sid),sid,pump,test);
                if(!scenes)continue;
            }
            if(scenes){
                QString notes;
                const bool verified=demonstrateTrial(main,j+1,out,notes,int(r.frames.size()),secs);
                test(verified,id+" 实际操作与场景核验",notes);
                if(verified && j==0){
                    const auto checkForce=[&](double force){
                        NativeMotionInput data;
                        RigidResult result;
                        if(!prepareBaseNativeMotion(md,rec,sid,data,err) ||
                           solveNativeMotion(data,result,err)!=SolveStatus::Completed || !result.complete() ||
                           result.frames.size()!=51)return false;
                        // AB 自 100 mm 缩短至 90 mm。核对全程，而非把终点条件用在起始帧。
                        for(int i=0;i<51;++i){
                            const auto length=value(result,"sensors",12,"SensorValue",i);
                            const auto load=value(result,"scalarForces",4,"SignedForce",i);
                            const auto expected=force/10.*std::max(0.,100.-length);
                            if(!nearValue(load,expected)){
                                err=QString("第 %1 帧 AB %2 mm，AC %3 N，期望 %4 N。").arg(i+1).arg(length).arg(load).arg(expected);
                                return false;
                            }
                        }
                        return nearValue(value(result,"sensors",12,"SensorValue",0),100.) &&
                            nearValue(value(result,"sensors",12,"SensorValue"),90.) &&
                            nearValue(value(result,"scalarForces",4,"SignedForce"),force);
                    };
                    const bool pass=checkForce(250.) && undoTrialEdit(md) && checkForce(200.) &&
                        undoTrialEdit(md,true) && checkForce(250.) && undoTrialEdit(md);
                    test(pass,id+" 编辑器保存、实算及撤销重做","AB 90 mm，AC 250 → 200 → 250 N。"+err);
                }
                if(verified && j==7 && (qEnvironmentVariable("MX_TRIAL_CLIP").isEmpty() || qEnvironmentVariable("MX_TRIAL_CLIP")=="mate")){
                    NativeMotionInput changed;
                    RigidResult calc;
                    const bool ran=prepareBaseNativeMotion(md,rec,sid,changed,err) &&
                        solveNativeMotion(changed,calc,err)==SolveStatus::Completed && calc.complete();
                    const auto applied=rec.extDoc.root.value("assemblyOffsets");
                    const bool restored=undoTrialEdit(md) && rec.extDoc.root.value("assemblyOffsets")!=applied &&
                        undoTrialEdit(md,true) && rec.extDoc.root.value("assemblyOffsets")==applied && undoTrialEdit(md);
                    const auto first=ran?value(calc,"sensors",13,"SensorValue",0):0.;
                    const auto last=ran?value(calc,"sensors",13,"SensorValue",50):0.;
                    test(ran && restored && nearValue(first,12.) && nearValue(last,8.),
                         "08 编辑配合后的端面距离",QString("起始 %1 mm，终点 %2 mm，撤销重做 %3 %4").arg(first).arg(last).arg(restored).arg(err));
                }
                if(verified && j==13 && (qEnvironmentVariable("MX_TRIAL_CLIP").isEmpty() || qEnvironmentVariable("MX_TRIAL_CLIP")=="bench")) {
                    NativeMotionInput changed;
                    RigidResult calc;
                    const bool ran=prepareBaseNativeMotion(md,rec,sid,changed,err) &&
                        solveNativeMotion(changed,calc,err)==SolveStatus::Completed && calc.complete();
                    const auto beforeFz=value(r,"tires",1,"Fz",0);
                    const auto afterFz=ran?value(calc,"tires",1,"Fz",0):0.;
                    const auto applied=rec.extDoc.root.value("pluginExtensions");
                    const bool restored=undoTrialEdit(md) && rec.extDoc.root.value("pluginExtensions")!=applied &&
                        undoTrialEdit(md,true) && rec.extDoc.root.value("pluginExtensions")==applied && undoTrialEdit(md);
                    test(ran && restored && std::abs(beforeFz-1000.)<1.e-6 && std::abs(afterFz-1200.)<1.e-6,
                         "14 试验台参考表标定后复算整机",QString("%1 → %2 N，撤销重做 %3 %4").arg(beforeFz).arg(afterFz).arg(restored).arg(err));
                }
                continue;
            }
            if(j==0 || j==7 || j==15 || j==19){
                QString notes;const bool success=verifyTrialCommands(main,j+1,out,notes);
                test(success,id+" 新建与下拉编辑",notes);
            }
            if(j==0 || j==7 || j==19 || j==20 || j==22){
                QString notes;const bool success=verifyTrialReadout(main,j+1,out,notes);
                test(success,id+" 数值监测首次显示及菜单",notes);
            }
        }
        showTrialMonitor(main,sid);
        emit MotionWorkbenchSignals::instance()->animationFrameChangedSig(sid,int(r.frames.size())-1,secs);
        pump(35);
        test(exportTrialMonitor(out.filePath(id+".csv"),&err),id+" 通道导出",err);
        if (qEnvironmentVariableIntValue("MX_FLEX_CONTACT_CHECK") == 1 &&
            !rec.extDoc.collection("contacts").isEmpty()) {
            QString note;
            const bool valid = MxFlexTrial::monitor(out.filePath(id),
                [&](const QString& file) { return Trial::trialWindowImage(main).save(file); },
                [&](QAbstractButton* detail) {
                    QTimer timer;
                    timer.setSingleShot(true);
                    bool seen = false;
                    QObject::connect(&timer, &QTimer::timeout, &timer, [&] {
                        QWidget* dialog = QApplication::activeModalWidget();
                        if (!dialog) dialog = QApplication::activeWindow();
                        if (!dialog || dialog == main) return;
                        seen = dialog->windowTitle().contains("最深接触点坐标") &&
                               dialog->grab().save(out.filePath(id + "-gap.png"));
                        dialog->close();
                    });
                    timer.start(350);
                    detail->click();
                    return seen;
                }, note);
            test(valid, id + " 接触点分离区间与监测", note);
        }
        if (qEnvironmentVariableIntValue("MX_FLEX_CONTACT_CHECK") == 1 &&
            !rec.extDoc.collection("flexibleCables").isEmpty() && !r.frames.empty()) {
            auto* view = main->findChild<QWidget*>("mxMeasurementMonitor");
            auto* table = view ? view->findChild<QTableView*>("mxReadoutTable") : nullptr;
            auto* line = view ? view->findChild<QCheckBox*>("mxInlineCurve") : nullptr;
            auto* shortList = view ? view->findChild<QCheckBox*>("mxCurrentOnly") : nullptr;
            int at = -1;
            if (table && table->model()) for (int i = 0; i < table->model()->rowCount(); ++i) {
                const auto name = table->model()->index(i, 2).data().toString();
                if (name.contains("接触法向力总和")) { at = i; break; }
            }
            bool valid = at >= 0 && line && shortList;
            if (valid) {
                const bool hadLine = line->isChecked(), current = shortList->isChecked();
                shortList->setChecked(true);
                line->setChecked(true);
                const auto cell = table->model()->index(at, 2);
                table->setCurrentIndex(cell);
                table->selectRow(at);
                table->scrollTo(cell, QAbstractItemView::PositionAtCenter);
                const int frame = int(std::min_element(r.frames.begin(), r.frames.end(),
                    [](const auto& a, const auto& b) { return std::abs(a.seconds - .17) < std::abs(b.seconds - .17); })
                    - r.frames.begin());
                seekTrialFrame(sid, frame);
                pump(240);
                auto* chart = view->findChild<QWidget*>("mxReadoutTrend");
                bool number = false;
                const double shown = table->model()->index(at, 3).data().toString().toDouble(&number);
                const auto channel = std::find_if(r.channels.begin(), r.channels.end(), [](const auto& c) {
                    return c.sourceType == "flexibleCables" && c.variable == "CableContactNormal";
                });
                valid = chart && chart->isVisible() && number && channel != r.channels.end() &&
                        channel->values.size() == r.frames.size() &&
                        std::abs(shown - channel->values[frame]) < 1e-5;
                auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* surface=vm?vm->getPreRenderWidget():nullptr;
                const int viewHeight=surface?surface->height():0;
                test(viewHeight>=144, id + " 监测与三维视图可见", QString::number(viewHeight));
                shot(main, id + "-wire-force");
                if (auto* monitor = main->findChild<QDockWidget*>("mxMeasurementDock")) {
                    auto* layout = MechMainWindow::mDockLayoutManager::getInstance();
                    auto* curveDock = layout->GetDock("Curve");
                    const bool userHadPlot = curveDock && !curveDock->isClosed();
                    layout->activateDock("Curve");
                    pump(180);
                    const bool opened = curveDock && curveDock->isVisible();
                    const int before = surface ? surface->height() : 0;
                    showTrialMonitor(main, sid);
                    pump(170);
                    const int after = surface ? surface->height() : 0;
                    shot(main, id + "-layout");
                    monitor->close();
                    pump(170);
                    const bool restored = curveDock && curveDock->isVisible();
                    test(opened && restored && after >= 144,
                         id + " 手动曲线和停靠区恢复", QString("%1 / %2 / %3 / %4")
                         .arg(opened).arg(before).arg(after).arg(restored));
                    if (!userHadPlot) layout->setDockVisible("Curve",false);
                    showTrialMonitor(main, sid);
                    pump(120);
                }
                line->setChecked(hadLine);
                shortList->setChecked(current);
                seekTrialFrame(sid, int(r.frames.size()) - 1);
                pump();
            }
            test(valid, id + " 线缆接触力同屏曲线与回放帧", QString::number(at));
        }
        if(j==0) {
            QString note;
            const bool matched=checkTrialSubsteps(in,out,note);
            test(matched,id+" 指定细分及积分误差",note);
        }
        if(j==21) {
            QString note;
            const bool matched=checkKinematicReadout(in,r,note);
            test(matched,id+" 运动学实时读数、双端标注与归档逐帧核对",note);
        }
        if(j==5 || j==6 || j==15 || j==17 || j==18 || j==19) {
            QString note;
            const bool matched=checkJointAnnotations(in,r,note);
            test(matched,id+" 运动副两端标注和局部坐标旋转",note);
        }
        if(j==0 || j==7 || j==17 || j==19 || j==20 || j==22) {
            const auto marksPath=out.filePath("marks-"+id+".csv");
            bool exported=exportTrialAnchors(marksPath,err);
            QFile csv(marksPath);
            const auto rows=csv.open(QIODevice::ReadOnly)?csv.readAll().count('\n')-1:-1;
            test(exported && rows==int((j==22?3:2)*r.frames.size()),id+" 随动标注与逐帧坐标导出",QString("%1 行 ").arg(rows)+err);
        }
        if((j==0 || j==7 || j==15 || j==17 || j==19 || j==20 || j==21 || j==22) && QCoreApplication::arguments().contains("--trial-panels")){
            int checked=0,samples=0,shots=0,bad=0;
            double maxDeviation=0.;
            QString issue;
            {
                QWidget preview(main);
                preview.setObjectName("mxReadoutTest");
                auto* layout=new QVBoxLayout(&preview);
                SolverCallbacks callbacks;
                auto liveInput=in;
                const QMap<QString,QString> titles{
                    {"bodies/1/Displacement/0","质心位移"},{"markers/1/Position/2","标记点位置"},
                    {"joints/1/Velocity/0","I 端线速度"},{"joints/1/VelocityJ/0","J 端线速度"},
                    {"drives/0/Position/1","驱动点位置"}};
                if(j==21)liveInput.document.root["measurementView"]=QJsonObject{
                    {"watched",QJsonArray::fromStringList(titles.keys())},{"viewportLabels",true}};
                auto* widget=trialLiveTable(liveInput,&preview,callbacks);
                if(widget && callbacks.measurementFrame){
                    layout->addWidget(widget);
                    preview.setGeometry(main->width()-600,225,570,220);preview.show();preview.raise();pump(70);
                    auto* table=preview.findChild<QTableWidget*>("mxSolvingMeasurements");
                    const auto publish=callbacks.measurementFrame;
                    callbacks.requestMeasurementFrame=[](){return true;};
                    callbacks.measurementFrame=[&](MeasurementFrame&& sample){
                        const size_t index=sample.count-1;
                        if(index>=r.frames.size()){++bad;return;}
                        ++samples;
                        auto verify=[&](const QString& group,int source,const QString& field,int axis,double observed){
                            for(const auto& c:r.channels){
                                if(c.sourceType!=group || c.sourceId!=source || c.variable!=field || axis< -1 || axis>=c.components)continue;
                                const auto k=index*c.components;
                                if(c.components<=0 || k+c.components>c.values.size())break;
                                double expected=0.;
                                if(axis>=0)expected=c.values[k+axis];
                                else for(int a=0;a<c.components;++a)expected=std::hypot(expected,c.values[k+a]);
                                const double diff=std::abs(expected-observed);
                                if(!std::isfinite(diff) || diff>2.e-6*std::max(1.,std::abs(observed))){
                                    if(issue.isEmpty())issue=QString("%1 #%2 %3 帧 %4 · %5 / %6").arg(group).arg(source).arg(field).arg(index).arg(expected).arg(observed);
                                    ++bad;
                                }
                                maxDeviation=std::max(maxDeviation,diff);++checked;
                                return;
                            }
                            ++bad;if(issue.isEmpty())issue=group+"/"+field+" 缺少后处理通道";
                        };
                        for(const auto& c:sample.readings) {
                            if(c.variable=="OrientationJ") {
                                const auto diff=liveOrientationError(c,r,index);
                                if(!std::isfinite(diff) || diff>2.e-6){++bad;issue="副参考系与实时姿态不符";}
                                maxDeviation=std::max(maxDeviation,diff);
                                checked+=9;
                            } else for(int a=0;a<c.components;++a)verify(c.sourceType,c.sourceId,c.variable,a,c.values[a]);
                        }
                        if(index>0 && index!=r.frames.size()/2 && index+1!=r.frames.size())return;
                        publish(std::move(sample));pump(115);
                        auto* glyph=main->findChild<QWidget*>("mxSolvingRulers");
                        const int marks=glyph?glyph->property("markCount").toInt():-1;
                        const int expectedMarks=j==21?titles.size():j==22?3:2;
                        if(!table || table->rowCount()!=expectedMarks || (j!=15 && marks!=expectedMarks)){
                            issue+=QString(" 第 %1 帧 表 %2 标注 %3 ").arg(index+1).arg(table?table->rowCount():-1).arg(marks);++bad;return;
                        }
                        for(int k=0;k<table->rowCount();++k){
                            const auto channel=table->item(k,0)->data(Qt::UserRole).toString();
                            if(j==21 && (!titles.contains(channel) || !table->item(k,0)->text().contains(titles.value(channel)))) {
                                ++bad;issue+=" 关注项名称 "+channel+" "+table->item(k,0)->text();
                            }
                            auto key=channel.split('/');
                            if(key.size()!=4){++bad;continue;}
                            verify(key[0],key[1].toInt(),key[2],key[3].toInt(),table->item(k,1)->toolTip().toDouble());
                        }
                        ++shots;
                        if(index==r.frames.size()/2)shot(main,"solving-"+id);
                    };
                    RigidResult again;QString why;
                    if(solveNativeMotion(liveInput,again,why,callbacks)!=SolveStatus::Completed){++bad;issue+=why;}
                }
            }
            pump(60);
            test(!bad && shots==3 && samples==int(r.frames.size()) && checked>=2*samples && !main->findChild<QWidget*>("mxSolvingRulers"),
                id+" 求解实时读数、几何标注与结果逐项复核",QString("%1 帧 %2 分量 最大差 %3 · %4 帧标注，异常 %5 %6")
                    .arg(samples).arg(checked).arg(maxDeviation).arg(shots).arg(bad).arg(issue));
        }
        if(j==0) {
            if(auto* view=main->findChild<QWidget*>("mxMeasurementMonitor")){
                if(auto* c=view->findChild<QCheckBox*>("mxInlineCurve"))c->setChecked(true);
                pump();
                shot(view,"monitor");
                auto* compact=view->findChild<QCheckBox*>("mxCurrentOnly");
                auto* readout=view->findChild<QTableView*>("mxReadoutTable");
                auto* chart=view->findChild<QWidget*>("mxReadoutTrend");
                if(compact) compact->click();
                pump();
                test(compact && readout && chart && chart->isVisible() && readout->isColumnHidden(5) &&
                     !readout->isColumnHidden(4) && readout->columnWidth(3)>=readout->fontMetrics().horizontalAdvance("-1.23456789e-108"),
                     "01 仅当前值保留同屏曲线与完整数字",QString());
                if(compact) compact->click();
                pump();
                test(readout && !readout->isColumnHidden(7), "01 展开极值",QString());
                if(auto* b=view->findChild<QCheckBox*>("mxMonitorHud"))b->setChecked(true);
                pump(120);
                auto* mark=main->findChild<QWidget*>("mxMotionRulers");
                bool data=exportTrialAnchors(out.filePath("measure-points.csv"),err);
                test(mark && mark->isVisible() && mark->property("rulerCount").toInt()==1 && mark->property("markCount").toInt()>=2 && data,
                    "01 随动尺、力矢量和端点导出",QString("尺寸 %1，标记 %2，").arg(mark?mark->property("rulerCount").toInt():-1)
                        .arg(mark?mark->property("markCount").toInt():-1)+err);
                if(mark)shot(mark,"live-dimensions");
            }
            shot(main,"workbench");
        }
        if(j==0 && !QCoreApplication::arguments().contains("--trial-panels")){
            auto* view=main->findChild<QWidget*>("mxMeasurementMonitor");
            auto* table=view?view->findChild<QTableView*>("mxReadoutTable"):nullptr;
            auto* clock=view?view->findChild<QLabel*>("mxReadoutClock"):nullptr;
            if(table && clock && table->model()->rowCount()>0) {
                table->selectRow(0);
                auto* format=view->findChild<QPushButton*>("mxReadoutFormat");
                if(format){
                    QTimer::singleShot(150,main,[]{
                        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        if(!d)return;
                        if(auto* u=d->findChild<QComboBox*>("mxFormatUnit"))u->setCurrentText("cm");
                        if(auto* v=d->findChild<QSpinBox*>("mxFormatDigits"))v->setValue(3);
                        if(auto* b=d->findChild<QPushButton*>("mxSaveFormat"))b->click();
                        if(d->isVisible())d->reject();
                    });
                    format->click();
                    pump(80);
                }
                auto cell=[&](int k){return table->model()->index(0,k).data().toString();};
                test(cell(3)=="9.000" && cell(4)=="cm" && !clock->text().contains("历史"),"显示单位、精度与记录状态",cell(3)+cell(4)+" "+clock->text());
                table->selectRow(0);
                QFile selectedCsv(out.filePath("01-selected.csv"));
                bool written=exportTrialSelection(selectedCsv.fileName(),err);
                const auto selected=selectedCsv.open(QIODevice::ReadOnly)?selectedCsv.readAll():QByteArray{};
                test(written && selected.count('\n')==52 && selected.contains("[cm]") &&
                     selected.contains("sensors/12/SensorValue/0") && !selected.contains("scalarForces/4/"),
                     "01 单行选择和显示单位导出",err);
                test(exportTrialAnchors(out.filePath("01-cm-annotations.csv"),err),"01 读数单位与全局坐标分别导出",err);
                if(auto* b=view->findChild<QCheckBox*>("mxMonitorHud"))b->setChecked(true);
                pump(80);
                int jump=-1;
                const auto link=QObject::connect(MotionWorkbenchSignals::instance(),&MotionWorkbenchSignals::animationFrameChangedSig,
                   main,[&](int s,int i,double){if(s==sid)jump=i;});
                table->doubleClicked(table->model()->index(0,7));
                pump(120);
                const int maxJump=jump;
                table->doubleClicked(table->model()->index(0,5));
                pump(120);
                QObject::disconnect(link);
                auto* animation=hub->activeAnimationPanel();
                auto* timeline=animation?animation->findChild<QSlider*>():nullptr;
                test(timeline && timeline->value()==50 && maxJump==0 && jump==50 && cell(3)=="9.000","极值回跳与表格同步",QString("%1 → %2  %3 cm").arg(maxJump).arg(jump).arg(cell(3)));
                shot(view,"monitor");
                shot(main,"workbench");
                test(exportTrialMonitor(out.filePath("01-cm.csv"),&err),"01 按显示单位导出",err);
                hub->uneditAll(true);
                pump(90);
                {
                    const auto run=rec.solvedResults.at(sid)->runId;
                    auto more=rec.extDoc;
                    auto extra=more.entity("sensors",12);
                    extra["id"]=13;extra["name"]="派生位置";extra["variable"]="DeltaPosition";
                    replaceMeasurementRow(more,"sensors",extra);
                    QJsonObject negative{{"id",14},{"enabled",true},{"name","负值重复峰"},
                        {"sensorType","Expression"},{"variable","Expression"},{"expression","-2[N]"},{"outputUnit","N"}};
                    replaceMeasurementRow(more,"sensors",negative);
                    commitTrialEdit(md,more,"追加被动测量");pump(120);
                    showTrialMonitor(main,sid);pump(70);
                    emit MotionWorkbenchSignals::instance()->animationFrameChangedSig(sid,50,.1);
                    auto find=[&](const QString& key){
                        for(int i=0;i<table->model()->rowCount();++i)if(table->model()->index(i,1).data(Qt::UserRole)==key)return i;
                        return -1;
                    };
                    auto index=[&](int i,int col){return table->model()->index(i,col);};
                    const int vec=find("sensors/13/SensorValue/0");
                    const auto x=vec>=0?index(vec,3).data().toDouble():0.;
                    test(!clock->text().contains("历史") && rec.solvedResults.at(sid)->runId==run && nearValue(x,90.),
                         "A14 追加相对位置沿用运动结果",QString("X=%1 mm · %2").arg(x).arg(clock->text()));
                    const int nr=find("sensors/14/SensorValue/0");
                    const bool both=nr>=0 && nearValue(index(nr,5).data().toDouble(),-2) && nearValue(index(nr,7).data().toDouble(),-2);
                    int found=-1;
                    auto connection=QObject::connect(MotionWorkbenchSignals::instance(),&MotionWorkbenchSignals::animationFrameChangedSig,
                        main,[&](int sc,int frame,double){if(sc==sid)found=frame;});
                    if(nr>=0)table->doubleClicked(index(nr,5));
                    pump(120);const auto first=found;
                    if(nr>=0)table->doubleClicked(index(nr,5));
                    pump(120);QObject::disconnect(connection);
                    const auto sec=nr>=0?index(nr,6).data().toDouble():-1.;
                    QFile csv(out.filePath("01-negative.csv"));
                    bool exported=false;
                    if(nr>=0){
                        table->selectRow(nr);
                        exported=exportTrialSelection(csv.fileName(),err) && csv.open(QIODevice::ReadOnly);
                        if(exported){
                            const auto bytes=csv.readAll();
                            exported=bytes.count('\n')==52 && bytes.count(",-2\r\n")==51;
                        }
                    }
                    test(both && first==0 && found==1 && nearValue(sec,.002) && exported,
                        "A13 负值重复峰跳帧与原始读数",QString("行 %1，两次索引 %2 和 %3，时刻 %4 s，导出 %5。")
                           .arg(nr).arg(first).arg(found).arg(sec).arg(exported));
                    auto invalid=negative;invalid["expression"]="S689+1[N]";
                    auto bad=more;replaceMeasurementRow(bad,"sensors",invalid);
                    ResultChannel noData;QString why;
                    const bool rejected=!replayMeasurement(bad,invalid,r,noData,why);
                    test(rejected && !why.isEmpty() && noData.values.empty(),"A13 缺失测量不写零值",why);
                    hub->uneditAll(true);pump(80);
                    auto change=rec.extDoc;
                    auto input=change.entity("sensors",12);
                    input["pointA"]=QJsonObject{{"bodyId",0},{"localPos",QJsonObject{{"x",20.},{"y",0.},{"z",0.}}}};
                    replaceMeasurementRow(change,"sensors",input);
                    commitTrialEdit(md,change,"改动反馈测点");pump(90);showTrialMonitor(main,sid);
                    const bool marked=clock->text().contains("历史") && rec.solvedResults.at(sid)->runId==run;
                    const auto reversible=undoTrialEdit(md);pump(90);showTrialMonitor(main,sid);
                    const auto current=!clock->text().contains("历史");
                    bool original=reversible && undoTrialEdit(md);pump(100);showTrialMonitor(main,sid);
                    test(marked && current && original && rec.solvedResults.at(sid)->runId==run && find("sensors/14/SensorValue/0")==-1,
                         "A14 修改反馈后标记历史并撤销",QString("历史 %1 还原 %2 原始 %3。").arg(marked).arg(current).arg(original));
                }
                auto* controller=MotionSolverController::instance();
                const auto previous=rec.solvedResults.at(sid)->runId;
                controller->startSolve(sid,main);
                QElapsedTimer watch;watch.start();
                while(controller->isBusy() && watch.elapsed()<20000)pump(15);
                const auto updated=rec.solvedResults.at(sid);
                test(!controller->isBusy() && previous!=updated->runId && nearValue(value(*updated,"scalarForces",4,"SignedForce"),200.),
                     "01 后台求解控制器及运行编号",updated->runId);
                showTrialMonitor(main,sid);
                emit MotionWorkbenchSignals::instance()->animationFrameChangedSig(sid,50,.1);
            } else test(false,"数值监测表");
        }
        if(j==18){
            QTimer::singleShot(175,main,[&] {
                auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!d)return;
                if(auto* table=d->findChild<QTableWidget*>("mxActionTable")) {
                    table->setCurrentCell(3,0);pump(60);
                    shot(d,"landing-sequence");
                    table->setCurrentCell(4,0);pump(60);
                    shot(d,"landing-conditions");
                    if(auto* list=d->findChild<QTreeWidget*>("mxActionEvents")) {
                        for(auto* tabs:d->findChildren<QTabWidget*>())
                            if(tabs->indexOf(list)>=0)tabs->setCurrentWidget(list);
                        shot(d,"landing-events");
                    }
                }
                d->reject();
            });
            hub->openActionSequence(sid);
        }
        if((j==7 || j==15 || j==18 || j==0 || j==13 || j==17 || j==19 || j==20) && QCoreApplication::arguments().contains("--trial-panels")) {
            // 在独立测试窗口中按真实动画面板逐帧检查，图像仍由 Qt 与视口共同绘制。
            hub->openAnimation(sid);pump(200);
            auto* animation=hub->activeAnimationPanel();
            auto* view=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* surface=view?view->getPreRenderWidget():nullptr;
            auto* fit=animation?animation->findChild<QPushButton*>("mxFitMotion"):nullptr;
            auto* timeline=animation?animation->findChild<QSlider*>():nullptr;
            if(animation && fit && timeline && surface) {
                auto* mgr=MechMainWindow::mDockLayoutManager::getInstance();
                mgr->setDockVisible("Curve",false);mgr->setDockVisible("Output",false);pump(150);
                fit->click();pump(140);
                const double limit=surface->property("mxFitMotionMax").toDouble();
                test(limit>.55 && limit<.99,id+" 全程取景",QString("最大归一化坐标 %1").arg(limit));
                for(double time:j==18?QList<double>{0.,1.2,1.85,2.6,3.93}:QList<double>{0.,secs}) {
                    animation->setCurrentTime(time);pump(180);
                    shot(main,"animation-"+id+"-"+QString::number(qRound(time*1000)));
                }
            }else test(false,id+" 全程取景","动画控件不完整");
            hub->uneditAll(true);pump(80);
        }
        auto verifyPosition=[&](int frame,const QString& time,const QString& origin){
            pump(200);
            auto* panel=hub->activeAnimationPanel();
            auto* slider=panel?panel->findChild<QSlider*>("mxAnimationTimeline"):nullptr;
            auto* stamp=panel?panel->findChild<QLabel*>("mxAnimationTime"):nullptr;
            auto* readout=main->findChild<QLabel*>("mxReadoutClock");
            const QString shown=stamp?stamp->text():QString();
            const QString clock=readout?readout->text():QString();
            if(j==16 && panel){
                auto* posMode=panel->findChild<QComboBox*>("mxSeekMode");
                auto* posEdit=panel->findChild<QLineEdit*>("mxSeekValue");
                auto* jumpTo=panel->findChild<QPushButton*>("mxSeekApply");
                auto* issue=panel->findChild<QLabel*>("mxSeekIssue");
                bool located=posMode && posEdit && jumpTo && issue && slider;
                if(located){
                    posMode->setCurrentIndex(1);
                    posEdit->setText("2");jumpTo->click();
                    located=slider->value()==1 && issue->isHidden();
                    posEdit->setText("0");jumpTo->click();
                    located=located && slider->value()==1 && !issue->isHidden();
                    posMode->setCurrentIndex(0);
                    for(auto bad:{"12 N","-0.2 s","5e3 s"}){
                        posEdit->setText(bad);jumpTo->click();
                        located=located && slider->value()==1 && !issue->isHidden();
                    }
                    posEdit->setText("24 ms");jumpTo->click();
                    located=located && slider->value()==2 && issue->isHidden();
                    posEdit->setText("247 ms");jumpTo->click();
                    located=located && slider->value()==25 && issue->isHidden();
                }
                test(located,"17 时刻与帧号输入、毫秒换算及越界拦截");
                panel->setCurrentTime(.5);
            }
            const auto frameText=QString("第 %1 / %2 帧").arg(frame).arg(r.frames.size());
            const bool ok=slider && slider->value()+1==frame && slider->maximum()+1==int(r.frames.size())
                && shown.startsWith("时间: "+time+" s / ") && clock.contains(frameText)
                && clock.contains(QString::number(time.toDouble(),'g',9)+" s");
            test(ok,id+" "+origin+"同步动画与监测",QString("滑块 %1 · %2 · %3")
                    .arg(slider?slider->value()+1:-1).arg(shown,clock));
            shot(main,"frame-"+id+"-"+QString::number(frame));
        };
        if((j==9 || j==16) && QCoreApplication::arguments().contains("--trial-panels")){
            // 直接从求解记录回看时，动画时刻、滑块与数值表都应定位到同一个有效帧。
            QObject timer;
            bool visited=false;
            QTimer::singleShot(180,&timer,[&]{
                auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!d)return;
                if(auto* index=d->findChild<QSpinBox*>("mxRunFrame")){
                    if(j==9)index->setValue(112);
                    shot(d,"frame-dialog-"+id);
                    for(auto* b:d->findChildren<QPushButton*>())if(b->text()=="查看结果" && b->isEnabled()){
                        visited=index->value()==(j==9?112:51);
                        b->click();break;
                    }
                }
                if(d->isVisible())d->reject();
            });
            showTrialHistory(main);
            test(visited,id+" 选择有效帧");
            verifyPosition(j==9?112:51,j==9?"0.0111":"0.500","求解记录");
            if(auto* a=hub->activeAnimationPanel())a->setCurrentTime(0.);
            hub->uneditAll(true);pump(60);
        }
        if(j==1 || j==16) {
            QTimer::singleShot(180,main,[&]{
                if(auto* w=qobject_cast<QDialog*>(QApplication::activeModalWidget())){
                    shot(w,j==1?"actions":"interlock-history");w->reject();
                }
            });
            if(j==1)hub->openActionSequence(sid);else showTrialHistory(main);
            if(j==16 && !QCoreApplication::arguments().contains("--trial-panels")){
                QTimer::singleShot(160,main,[]{
                    auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(!d)return;
                    for(auto* button:d->findChildren<QPushButton*>())
                        if(button->text()=="由此帧新建工况"){button->click();break;}
                    if(d->isVisible())d->reject();
                });
                showTrialHistory(main);
                pump();
                hub->uneditAll(true);
                auto list=rec.extDoc.collection("scenarios");
                auto branch=list.last().toObject();
                int newSid=branch["id"].toInt(-1);
                RigidResult fresh;NativeMotionInput freshInput;
                bool fork=list.size()==2 && newSid!=sid && branch["initialPose"].toObject()["frame"].toInt(-1)==50 &&
                    solve(md,rec,newSid,freshInput,fresh,err) && fresh.complete() && nearValue(fresh.frames.front().seconds,0.) &&
                    nearValue(value(fresh,"drives",1,"ImposedValue",0),0.);
                test(fork,id+" 求解记录创建独立工况并从零求解",QString("方案 %1 帧数 %2 ").arg(newSid).arg(fresh.frames.size())+err);
                if(newSid!=sid) test(undoTrialEdit(md) && rec.extDoc.collection("scenarios").size()==1,id+" 撤销新建工况");
            }
        }
        if(j==7 || j==15) {
            pump(220);
            shot(main,j==7?"assembly-desktop":"plate-desktop");
        }
        if(j==9 && in.geometry && !in.geometry->flexBodies.empty()) {
            const auto& source=in.geometry->flexBodies.front();
            RigidFlexResult inspected;
            FlexDeckSummary summary;
            bool modes=inspectNativeFlexModes(in,source.definition["id"].toInt(),inspected,err)==SolveStatus::Completed;
            QFile hz(out.filePath("beam-modes.txt"));
            if(hz.open(QIODevice::WriteOnly))for(double f:inspected.modalBasis.frequenciesHz)hz.write(QByteArray::number(f,'g',16)+"\n");
            test(modes && !inspected.modalBasis.frequenciesHz.empty() &&
                exportFlexModesCsv(out.filePath("beam-modes.csv"),inspected,err) &&
                exportFlexModalDeck(source,out.filePath("beam-modes.bdf"),summary,err) &&
                exportFlexModalDeck(source,out.filePath("beam-modes.inp"),summary,err),id+" 固定接口模态与结构交换",err);
        }
        if(QCoreApplication::arguments().contains("--trial-panels")){
            QString details;
            if(j==0 || j==1) {
                out.mkpath(id);
                const bool passedUi=verifyTrialPanels(main,out.filePath(id),details);
                test(passedUi,id+" 面板联动",details);
                if(j==0) {
                    auto* button=main->findChild<QToolButton*>("mxCreateCustomForce");
                    if(!button)for(auto* child:QApplication::allWidgets())if(child->objectName()=="mxCreateCustomForce")
                        button=qobject_cast<QToolButton*>(child);
                    if(button)button->click();
                    pump();
                    auto current=[]()->QWidget*{
                        for(auto* w:QApplication::allWidgets())if(w->objectName()=="mxCustomForcePanel" && w->isVisible())return w;
                        return nullptr;
                    };
                    auto* form=current();
                    auto* a=form?form->findChild<QComboBox*>("mxCustom_bodyIId"):nullptr;
                    auto* b=form?form->findChild<QComboBox*>("mxCustom_bodyJId"):nullptr;
                    auto* kind=form?form->findChild<QComboBox*>("mxCustomForceType"):nullptr;
                    auto* expression=form?form->findChild<MechMainWindow::mMotionExprBuilderWidget*>("mxCustomFormula"):nullptr;
                    auto* save=form?form->findChild<QPushButton*>("mxSaveCustomForce"):nullptr;
                    bool checked=false;
                    if(a && b && kind && expression && save) {
                        expression->setExpression("125");
                        kind->setCurrentIndex(3);pump(40);
                        const bool switched=expression->unit()=="N·mm" && form->findChild<QComboBox*>("mxCustom_targetBodyId")->isVisible();
                        const bool fresh=expression->expression().isEmpty();
                        expression->setExpression("3[N*m]");
                        kind->setCurrentIndex(1);
                        const bool torque=expression->expression()=="3[N*m]";
                        kind->setCurrentIndex(2);
                        const bool force=expression->expression()=="125";
                        kind->setCurrentIndex(3);
                        const bool again=expression->expression()=="3[N*m]";
                        kind->setCurrentIndex(0);
                        test(fresh && torque && force && again && expression->expression()=="125" &&
                            b->itemText(b->findData(-1))=="大地","01 两点、三点载荷按力和力矩保留输入",
                            QString("隔离 %1，力矩 %2，力 %3，恢复 %4。").arg(fresh).arg(torque).arg(force).arg(again));
                        a->setCurrentIndex(a->findData(2));b->setCurrentIndex(b->findData(0));
                        expression->setExpression("1[N*m]");
                        save->click();pump(70);
                        const bool rejected=measurementDocument().collection("scalarForces").size()==1;
                        const QString rule="25[N/mm]*max(0mm,100mm-S12)";
                        auto* fn=expression;const auto& expected=rule;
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
                                test(hidden && reaction && blocked && pasted,"01 运动副分量筛选与反馈初值",report);
                                pump(80);shot(form,"formula-feedback");
                                group->setCurrentIndex(0);
                                const int sample=choice->findText("max(a, b)");
                                field->setPlainText("S12");field->selectAll();choice->setCurrentIndex(sample);paste->click();
                                const bool wrapped=field->toPlainText()=="max(S12, )" && field->textCursor().position()==7;
                                field->setPlainText("1+t");
                                const bool plain=choice->findText("pow(a, b)")>=0 && choice->findText("if_pos(x, a, b)")<0;
                                field->setPlainText("1[N]");
                                const bool typed=choice->findText("pow(a, b)")<0 && choice->findText("if_pos(x, a, b)")>=0;
                                test(wrapped && plain && typed,"01 模板包裹选区并按求解器切换函数",QString("选区 %1 普通 %2 量纲 %3").arg(wrapped).arg(plain).arg(typed));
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
                        test(inlineOk && fontsOk,"01 面板函数按光标插入测量并统一字体",info);
                        if(!inlineOk)expression->setExpression(rule);
                        pump(70);shot(form,"custom-force");
                        save->click();pump(100);
                        auto doc=measurementDocument();
                        auto rows=doc.collection("scalarForces");
                        if(rows.size()==2) {
                            const auto f=rows.last().toObject();
                            const int fid=f["id"].toInt(-1);
                            hub->openEditVectorForce(fid);pump();
                            auto* reopened=current();
                            NativeMotionDocument stored;
                            const auto path=out.filePath("custom-force.motion.json");
                            const bool read=writeNativeMotionDocument(path,doc,err,false) && readNativeMotionDocument(path,stored,err) &&
                                stored.entity("scalarForces",fid).value("forceFunction")==rule;
                            NativeMotionInput snapshot;RigidResult result;
                            const bool worked=prepareBaseNativeMotion(md,rec,sid,snapshot,err) &&
                                solveNativeMotion(snapshot,result,err)==SolveStatus::Completed;
                            const auto actual=value(result,"scalarForces",fid,"SignedForce");
                            const bool undo=undoTrialEdit(md) && measurementDocument().collection("scalarForces").size()==1;
                            const bool applied=nearValue(value(result,"scalarForces",fid,"PointI",1),150.) &&
                                nearValue(std::abs(value(result,"scalarForces",fid,"ForceI",3*50+1)),250.);
                            checked=switched && rejected && reopened && read && worked && nearValue(actual,250.) && applied && undo;
                            details=QString("位置 %1。").arg(applied);
                            details+=QString("新编号 %1 · 量纲拒绝 %2 · 重开 %3 · 文件 %4 · 末帧 %5 N · 撤销 %6 ").arg(fid).arg(rejected)
                                .arg(bool(reopened)).arg(read).arg(actual,0,'g',12).arg(undo)+err;
                        } else details="未创建力元 "+(current()?current()->findChild<QLabel*>("mxCustomMessage")->text():"");
                    } else details=QString("创建入口 %1 面板 %2").arg(bool(button)).arg(bool(form));
                    test(checked,"01 自定义力入口与复算",details);
                    if(auto* h=MechCommon::panelHostRef())h->unEditInfoWindow();
                }
            } else if(j==20){
                hub->openEditExtendedEntity("hydraulicCylinders",2);pump(150);
                auto* direction=main->findChild<QComboBox*>("native_extensionDirection");
                const bool shown=direction && direction->isVisible() && direction->currentData()=="AgainstAxis"
                           && direction->toolTip().contains("减少") && !main->findChild<QLabel*>("mxExtensionSign");
                bool changed=false;
                if(direction){
                    shot(direction->window(),"cylinder-axis");shot(direction->parentWidget(),"cylinder-connection");
                    QPointer<QComboBox> safe=direction;
                    direction->setCurrentIndex(direction->findData("AlongAxis"));pump(100);
                    auto* axis=main->findChild<QComboBox*>("native_extensionDirection");
                    changed=axis && axis->toolTip().contains("同时增加") &&
                        measurementDocument().entity("hydraulicCylinders",2)["extensionDirection"]=="AlongAxis";
                    if(safe)safe->setCurrentIndex(safe->findData("AgainstAxis"));
                }
                test(shown && changed,"21 反装与正装界面回写",QString("可见 %1 写入 %2").arg(shown).arg(changed));
                hub->uneditAll(true);
                hub->openElectroImport(1);pump(150);
                auto* parameters=main->findChild<QTableWidget*>("mxElectroParamTable");
                auto* summary=main->findChild<QLabel*>("mxBindingPreview");
                auto* automatic=main->findChild<QCheckBox*>("mxElectroAutoSyncChk");
                bool read=parameters && parameters->rowCount()==6 && summary && automatic && !automatic->isChecked();
                if(read){
                    if(qEnvironmentVariable("MX_TRIAL_CLIP")=="parameter"){
                        QString detail;
                        const bool clicked=Trial::parameterSession(main,out,parameters,[&]{
                            return measurementDocument().entity("electroImports",1)["oneDimPackage"].toObject()
                                .value("parameters").toArray().at(0).toObject()["targetBinding"].toString();
                        },detail);
                        test(clicked,"21 实点参数查找、替换、解绑、还原及换算表",detail);
                    }
                    shot(main,"one-dimension");
                    shot(parameters->parentWidget(),"converted-parameters");
                    QString mapping;
                    const bool chosen=checkParameterEditing(main,parameters,out,[&]{
                        return measurementDocument().entity("electroImports",1)["oneDimPackage"].toObject()
                            .value("parameters").toArray().at(0).toObject()["targetBinding"].toString();
                    },mapping);
                    test(chosen,"21 绑定区三维目标选择与解除",mapping);
                    QString ports;
                    const bool verifiedPorts=checkPortEditing(main,out,[&]{
                        return measurementDocument().entity("electroImports",1)["oneDimPackage"].toObject();
                    },ports);
                    test(verifiedPorts,"21 端口跨栏增删与参数展开",ports);
                    read=parameters->item(0,4)->text()=="40 mm" && parameters->item(1,4)->text()=="0.7975 MPa" &&
                        parameters->item(2,4)->text()=="12 L/min" && parameters->item(4,4)->text()=="18 mm";
                    parameters->item(0,1)->setText("48 mm");pump(120);
                    read=read && parameters->item(0,4)->text()=="48 mm" &&
                        measurementDocument().entity("hydraulicCylinders",1)["pistonDiameter"].toDouble()==40.;
                    if(auto* write=main->findChild<QPushButton*>("mxElectroWriteBackBtn")){
                        write->click();pump(100);
                        read=read && nearValue(measurementDocument().entity("hydraulicCylinders",1)["pistonDiameter"].toDouble(),48.) &&
                            undoTrialEdit(md) && nearValue(measurementDocument().entity("hydraulicCylinders",1)["pistonDiameter"].toDouble(),40.);
                    }else read=false;
                }
                test(read,"21 一维换算预览、手工写回和撤销",summary?summary->text():QString("未找到预览"));
                hub->uneditAll(true);
            } else if(j==19) {
                bool started=false,invalid=false,scale=false;
                hub->openEditVectorForce(6);pump(230);
                QPointer<QWidget> d;
                for(auto* w:main->findChildren<QWidget*>("mxAerodynamics"))if(w->isVisible())d=w;
                if(d && !QApplication::activeModalWidget()) {
                    auto* wind=d->findChild<QLineEdit*>("mxAeroWindX");
                    auto* load=d->findChild<QLineEdit*>("mxAeroScale");
                    auto* data=d->findChild<QTableWidget*>("mxAeroPolar");
                    auto* apply=d->findChild<QPushButton*>("mxAeroSave");
                    auto* feedback=d->findChild<QLabel*>("mxAeroStatus");
                    if(wind && apply && data && data->rowCount()==9 && load && feedback){
                        started=true;shot(d,"aero-panel");
                        wind->setText("20 N");apply->click();pump(70);
                        invalid=d && d->isVisible() && !feedback->text().isEmpty();
                        if(invalid){
                            wind->setText("20000 mm/s");load->setText("2[N]");apply->click();pump(70);
                            scale=d && d->isVisible() && !feedback->text().isEmpty();
                        }
                        if(scale){load->setText("1");pump(100);apply->click();pump(150);}
                    }
                    if(d && d->isVisible()) {
                        if(feedback)details+=feedback->text();
                        if(auto* cancel=d->findChild<QPushButton*>("mxAeroCancel"))cancel->click();
                    }
                }
                NativeMotionInput prepared;RigidResult after;
                const bool rerun=prepareBaseNativeMotion(md,rec,sid,prepared,err) &&
                    solveNativeMotion(prepared,after,err)==SolveStatus::Completed && aeroValid(after,.5);
                const bool undo=undoTrialEdit(md) && rec.extDoc.entity("vectorForces",6)["aerodynamics"].toObject()["windMS"].toObject()["x"]==40;
                test(started && invalid && scale && rerun && undo,"20 气动力面板、极曲线、量纲与撤销",
                    QString("面板 %1 拒绝力单位 %2 拒绝来流倍率单位 %3 复算 %4 撤销 %5 ").arg(started).arg(invalid).arg(scale).arg(rerun).arg(undo)+err+details);
            } else if(j==7 || j==8 || j==9 || j==13 || j==15 || j==17 || j==21){
                const bool passedUi=verifyAdvancedTrial(main,j+1,output,details);
                if(j==9){
                    verifyPosition(112,"0.0111","峰值定位");
                    auto* panel=hub->activeAnimationPanel();
                    auto* label=panel?panel->findChild<QLabel*>("motionFlexPeakSummary"):nullptr;
                    const auto summary=label?label->text():QString();
                    const bool field=panel && panel->flexContourQuantity()==int(MxMotionExt::FlexDynamicQuantity::VonMisesStress);
                    test(field && summary.contains("0.053893") && summary.contains("MPa") && summary.contains("0.0111 s") && summary.contains("热点节点 2") && !summary.contains('#'),
                         "10 定位峰值同步等效应力与节点",summary.simplified());
                    hub->uneditAll(true);pump(60);
                }
                test(passedUi,id+" 专项面板",details.replace("\n"," "));
            }
            if(j==0 || j==1 || j==4 || j==18)
                Trial::checkSavedControls(main,md,rec,j,sid,out,test,shot,[](int ms){pump(ms);});
            continue;
        }
        auto original=rec.extDoc, next=rec.extDoc;
        if(j==8 || j==21){
            using namespace Trial;
            auto settings=original.root["motionData"].toObject()["designOptimization"].toObject();
            auto config=settings["config"].toObject();
            std::atomic_bool stop{false};std::atomic_int progress{0};
            SpatialResult search;
            QString error;
            auto check=spatialSearch(in,settings,search,error,stop,progress);
            const auto& b=search.baseline;const auto& c=search.candidate;
            const QString info=QString("评估 %1，目标 %2 → %3，坐标 %4 / %5，传动角 %6°，测量 [%7, %8]，%9")
                .arg(search.evaluations).arg(b.objective,0,'g',13).arg(c.objective,0,'g',13).arg(search.values.value(0),0,'g',11)
                .arg(search.values.value(1),0,'g',11).arg(c.minTransmissionDeg).arg(c.sensorMin).arg(c.sensorMax).arg(error+c.issue);
            check=check && !b.feasible && c.feasible && search.trials.size()==search.evaluations && c.samples.size()==201;
            if(j==8)check=check && std::abs(b.sensorMax-24.455395)<.0001 && std::abs(c.sensorMax-15.3366)<.0002 && nearValue(search.values.value(0),42.);
            else check=check && std::abs(b.trajectoryRmseMm-4.265930539)<1.e-4 && c.matchedPath.size()==201 && c.trajectoryRmseMm<.0002 &&
                     c.minTransmissionDeg>61. && c.minTransmissionDeg<62. && std::abs(search.values.value(0)-48.)<.002 && std::abs(search.values.value(1)-72.)<.02;
            test(check,id+" 空间寻优全程实算",info);
            const int strata=std::clamp(config.value("doeSampleCount").toInt(12),2,12);
            const int axes=search.variables.size();
            bool coverage=axes>0 && strata==12 && search.trials.size()>=1+axes+strata;
            for(int axis=0;axis<axes && coverage;++axis){
                const auto v=search.variables.at(axis).toObject();
                const auto lo=v["lowerBound"].toDouble(),hi=v["upperBound"].toDouble();
                QSet<int> bins;
                for(int k=0;k<strata;++k){
                    const double u=search.trials.at(1+axes+k).toObject()["values"].toArray().at(axis).toDouble();
                    const double x=strata*(u-lo)/(hi-lo);
                    if(!std::isfinite(x) || x<0. || x>=strata || std::abs(x-std::floor(x)-.5)>1.e-8){coverage=false;break;}
                    bins.insert(int(x));
                }
                coverage=coverage && bins.size()==strata;
            }
            test(coverage,id+" 初始分层覆盖",QString("%1 个变量，每列 %2 个不同区间。").arg(axes).arg(strata));
            const auto historyOk=[&](const SpatialResult& study,int limit){
                if(study.history.isEmpty() || study.history.back().evalCount!=study.evaluations ||
                   std::abs(study.history.back().objectiveValue-study.candidate.objective)>1.e-12)return false;
                int previous=-1,count=0;
                for(const auto& h:study.history){
                    if(h.iteration!=previous+1 || h.iteration>limit || h.evalCount<=count)return false;
                    previous=h.iteration;count=h.evalCount;
                }
                return true;
            };
            test(historyOk(search,config.value("maxIterations").toInt()),id+" 迭代与候选一致",
                 QString("含初值 %1 行，末次评价 %2。").arg(search.history.size()).arg(search.evaluations));
            if(j==21){
                // 仅迭代一轮和初始单纯形提前收敛均须返回最后候选，无额外迭代行。
                for(bool early:{false,true}){
                    auto shortRun=settings;
                    auto sc=config;
                    sc["maxIterations"]=early?8:1;sc["functionTolerance"]=early?1.e10:0.;
                    // 此处保留原约束。不可行的初始顶点仍须先收缩至可行域才能提前结束。
                    sc["warmStartFromDoe"]=false;shortRun["config"]=sc;
                    SpatialResult one;
                    const bool ran=spatialSearch(in,shortRun,one,error,stop,progress);
                    const bool ended=early ? (one.history.size()>1 && one.history.back().iteration<sc["maxIterations"].toInt() &&
                                                one.candidate.feasible && one.evaluations>5)
                                           : (one.history.size()==2 && one.evaluations>5);
                    test(ran && ended && historyOk(one,sc["maxIterations"].toInt()),
                         early?"22 提前收敛无重复末行":"22 单轮求解记录当轮结果",
                         QString("%1 次评价，%2 行。").arg(one.evaluations).arg(one.history.size())+error);
                }
            }
            auto stored=search.toJson();
            QFile json(out.filePath(id+"-optimization.json"));
            if(json.open(QIODevice::WriteOnly))json.write(QJsonDocument(stored).toJson());
            json.close();
            SpatialResult reopened;
            bool exported=reopened.load(stored) && reopened.writeCsv(out.filePath(id+"-optimization.csv"),error);
            test(exported,id+" 目标、基线与逐次候选导出",error);
            const auto cache=settings.value("result").toObject();
            if(!cache.isEmpty()){
                SpatialResult library;
                const bool same=library.load(cache) && studyMatches(library,original,settings) &&
                    library.values==search.values && nearValue(library.candidate.objective,c.objective) &&
                    historyOk(library,config.value("maxIterations").toInt()) && library.trials.size()==search.trials.size() &&
                    std::equal(library.trials.begin(),library.trials.end(),search.trials.begin(),[](const QJsonValue& a,const QJsonValue& b){
                        return a.toObject()["values"]==b.toObject()["values"];
                    });
                test(same,id+" 随附结果校验",QString("模型 %1 几何 %2 条件 %3").arg(library.modelHash==studyModelHash(original))
                  .arg(library.assemblyHash==studyAssemblyHash(original)).arg(library.settingsHash==MxMotionUi::optimizationSettingsHash(settings)));
            }
            SpatialMetrics reviewed;
            bool valid=spatialVerify(in,settings,search.values,reviewed,error,stop) && nearValue(reviewed.objective,c.objective);
            auto altered=settings;config["maxIterations"]=config["maxIterations"].toInt()+1;altered["config"]=config;
            const bool agree=studyMatches(search,original,settings),prepared=studyMatches(search,in.document,settings);
            test(valid && agree && prepared && !studyMatches(search,original,altered),id+" 复算与失效保护",
                QString("复算 %1 模型 %2 求解副本 %3  %4").arg(valid).arg(agree).arg(prepared).arg(error));
            if(j==21 && valid){
                bool applied=applySpatialValues(next,search.variables,search.values,error) && !studyMatches(search,next,settings);
                test(applied,id+" 写回两个独立坐标",error);
                search.applied=true;search.modelHash=studyModelHash(next);setStudy(next,settings,&search);
            }
        }
        if(j==0){
            auto force=next.entity("scalarForces",4);
            auto expression=force["forceFunction"].toString();
            test(!checkPhysicalInput("10mm+5N","N",next,&err) && !checkPhysicalInput("1[N*m]","N",next,&err),"量纲不匹配拒绝");
            test(!checkPhysicalInput("SF4_SignedForce","N",next,&err) && !checkPhysicalInput("prev(SF4_SignedForce,1mm)","N",next,&err) &&
                  checkPhysicalInput("prev(SF4_SignedForce,0[N])","N",next,&err),"反馈必须显式延迟且首值量纲正确",err);
            QString outputText;
            QTimer::singleShot(160,main,[&]{
                auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!d)return;
                {
                    auto* editor=d->findChild<QPlainTextEdit*>("mxFunctionExpression");
                    auto* cells=d->findChild<QTableWidget*>("mxFunctionInputs");
                    auto* attempt=d->findChild<QPushButton*>("mxTryFunction");
                    auto* answer=d->findChild<QLabel*>("mxFunctionOutput");
                    auto* submit=d->findChild<QPushButton*>("mxAcceptFunction");
                    auto* query=d->findChild<QLineEdit*>("mxVariableFilter");
                    auto* pasteVar=d->findChild<QPushButton*>("mxInsertFunctionVariable");
                    auto* prev=d->findChild<QPushButton*>("mxInsertPreviousVariable");
                    auto* init=d->findChild<QLineEdit*>("mxPreviousSeed");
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
                    test(good,"01 单点试算分离时间与状态、拦截错误输入",details);
                }
                if(auto* e=d->findChild<QPlainTextEdit*>("mxFunctionExpression"))e->setPlainText("25[N/mm]*max(0mm,100mm-S12)");
                if(auto* t=d->findChild<QTableWidget*>("mxFunctionInputs"))for(int k=0;k<t->rowCount();++k)
                    if(t->item(k,1) && t->item(k,1)->text()=="S12" && t->item(k,3))t->item(k,3)->setText("0.09m");
                if(auto* b=d->findChild<QPushButton*>("mxTryFunction"))b->click();
                if(auto* l=d->findChild<QLabel*>("mxFunctionOutput"))outputText=l->text();
                shot(d,"function");
                if(auto* b=d->findChild<QPushButton*>("mxAcceptFunction"))b->click();
                if(d->isVisible())d->reject();
            });
            const bool accepted=editModelFormula(main,expression,"N",false,false,false,false,&next);
            test(accepted && outputText.contains("250") && expression.contains("25"),"01 试算后接受",outputText+" "+expression);
            force["forceFunction"]=expression;
            replaceMeasurementRow(next,"scalarForces",force);
        } else if(pressExercise) {
            // 39 加装同一几何的上片模态定义，40 与 41 仅改变上片材料。
            if(name=="press-rf.motion.json"){
                NativeMotionDocument paired;
                QString note;
                const auto file=files.filePath("press-ff.motion.json");
                const bool opened=readNativeMotionDocument(file,paired,note);
                const auto upper=paired.entity("autoFlexBodies",2);
                auto data=next.root["motionData"].toObject();
                auto lower=data["autoFlexBodies"].toArray();
                const bool matched=opened && lower.size()==1 && upper.value("targetBodyId").toInt(-1)==3 &&
                    paired.entity("autoFlexBodies",1)==lower.first().toObject() &&
                    upper.value("material").toObject().value("youngModulus").toDouble()==2060.;
                test(matched,id+" 同一台架的上、下片定义",note);
                if (matched) {
                    lower.append(upper);
                    data["autoFlexBodies"]=lower;
                    next.root["motionData"]=data;
                }
            } else {
                auto upper=next.entity("autoFlexBodies",2);
                auto material=upper["material"].toObject();
                material["youngModulus"]=name=="press-ff.motion.json"?4120.:2060.;
                upper["material"]=material;
                replaceMeasurementRow(next,"autoFlexBodies",upper);
            }
        } else if(leafExercise) {
            auto wire=next.entity("flexibleCables",0);
            wire["contactMethod"]=name=="cable-leaf.motion.json"?"Distributed":"Node";
            replaceMeasurementRow(next,"flexibleCables",wire);
        } else if(harnessRig){
            // 仅改复测副本。按练习改变支承、摩擦、激振幅值、安装拱高或检查柱接触。
            if(name=="car-vibration.motion.json"){
                auto drive=next.entity("drives",0);
                drive["expression"]=QString("0.5*(%1)").arg(drive["expression"].toString());
                replaceMeasurementRow(next,"drives",drive);
            } else {
                const bool branch=name=="engine-branches.motion.json";
                auto cable=next.entity("flexibleCables",branch?2:0);
                if(branch || name=="cross-slide.motion.json"){
                    const QString key=branch?"harnessGuides":"cableContacts";
                    auto list=cable[key].toArray();
                    if(!list.isEmpty()){
                        auto row=list.first().toObject();
                        if(branch){row["mode"]="Pivot";row.remove("axis");}
                        else row["friction"]=0.;
                        list[0]=row;
                        cable[key]=list;
                    }
                } else if(name=="satellite-fold-distributed.motion.json"){
                    cable["contactEnabled"]=false;
                } else {
                    cable["archHeight"]=name=="satellite-fold.motion.json"?36.:12.;
                }
                replaceMeasurementRow(next,"flexibleCables",cable);
            }
        } else if(j==20){
            auto cylinder=next.entity("hydraulicCylinders",2);
            cylinder["mountMode"]="Points";cylinder["bodyIId"]=2;cylinder["bodyJId"]=0;
            cylinder["localI"]=QJsonObject{{"x",-120.},{"y",68.},{"z",0.}};
            cylinder["localJ"]=QJsonObject{{"x",120.},{"y",68.},{"z",0.}};
            replaceMeasurementRow(next,"hydraulicCylinders",cylinder);
            auto m=next.root["motionData"].toObject();
            auto sensors=m["sensors"].toArray();
            for(int i=sensors.size()-1;i>=0;--i){
                int sensor=sensors[i].toObject()["id"].toInt();
                if(sensor==20 || sensor==22 || sensor==23)sensors.removeAt(i);
            }
            m["sensors"]=sensors;next.root["motionData"]=m;
        } else if(j==19){
            auto force=next.entity("vectorForces",6),a=force["aerodynamics"].toObject(),wind=a["windMS"].toObject();
            wind["x"]=20.;a["windMS"]=wind;force["aerodynamics"]=a;
            replaceMeasurementRow(next,"vectorForces",force);
        } else if(j==18){
            auto sc=next.entity("scenarios",sid);
            auto acts=sc["actionSequence"].toArray();
            auto door=acts.at(2).toObject();door["duration"]=.52;acts[2]=door;sc["actionSequence"]=acts;
            replaceMeasurementRow(next,"scenarios",sc);
        } else if(j==17){
            auto drive=next.entity("drives",1);
            drive["expression"]="step(t,0[s],0[deg],0.16[s],-12[deg])";
            replaceMeasurementRow(next,"drives",drive);
        } else if(j==16){
            QJsonObject branch;
            test(scenarioFromFrame(next,r,50,true,false,branch,err) && !branch.isEmpty(),"17 最后有效帧新工况",err);
            auto joint=next.entity("joints",2);joint["enabled"]=false;
            replaceMeasurementRow(next,"joints",joint);
        } else if(j==3 || j==4 || j==5 || j==7 || j==8 || (j>=9 && j<=12) || j==15) {
            const auto group=j==3?"controlInputs":j==4?"hydraulicComponents":j==5 || j==15?"vectorForces":"drives";
            auto obj=next.entity(group,j==15?5:j<=5?1:0);
            if(j==3)obj["expression"]="1.5[mm]+20[mm/s]*t";
            if(j==4)obj["speedExpression"]="1500[rpm]+prev(S76,2[MPa])*2[rpm/MPa]";
            if(j==5)obj["magnitude"]=12.;
            if(j==7)obj["expression"]="-50[mm/s]*t";
            if(j==8)obj["expression"]="step(t,0[s],0[deg],0.4[s],40[deg])";
            if(j>=9 && j<=12)obj["expression"]="step(t,0[s],0[mm],0.008[s],0.05[mm])";
            if(j==15)obj["pressureReverse"]=true;
            replaceMeasurementRow(next,group,obj);
        } else if(j==13 || j==14 || j==22) {
            auto plugins=next.root["pluginExtensions"].toObject(), vehicle=plugins["vehicle"].toObject();
            auto items=vehicle["entities"].toArray();
            auto tire=items.first().toObject(),params=tire["params"].toObject();
            params["verticalStiffnessNmm"]=j==13?120.:j==14?180.:165.;
            tire["params"]=params;items[0]=tire;vehicle["entities"]=items;
            plugins["vehicle"]=vehicle;next.root["pluginExtensions"]=plugins;
        } else if(name=="ribbon-slide.motion.json"){
            // 只改变检查下限，安装几何和计算出的曲率不应跟随下限改变。
            auto cable=next.entity("flexibleCables",0);
            cable["minimumBendRadius"]=50.;
            replaceMeasurementRow(next,"flexibleCables",cable);
        } else if(name=="cable-press.motion.json"){
            // 升程低于 1 mm 初始间隙，整个循环应无压头接触。
            auto drive=next.entity("drives",0);
            drive["expression"]="step(t,0.01[s],0[mm],0.04[s],0.5[mm])-step(t,0.06[s],0[mm],0.09[s],0.5[mm])";
            replaceMeasurementRow(next,"drives",drive);
        } else if(rig){
            auto drive=next.entity("drives",0);
            drive["expression"]=MxMotionExt::TrialHarness::shortStroke();
            replaceMeasurementRow(next,"drives",drive);
        } else if(name=="free-lead.motion.json"){
            // 自由端没有驱动。只改半径限值，验证校核读数变化且不改变物理响应。
            auto cable=next.entity("flexibleCables",1);
            cable["minimumBendRadius"]=30.;
            replaceMeasurementRow(next,"flexibleCables",cable);
        } else if(routeTray){
            auto cable=next.entity("flexibleCables",1);
            auto points=cable["waypoints"].toArray();
            if (points.size()==4) {
                auto via=points[1].toObject();auto pt=via["point"].toObject();
                pt["z"]=87.;via["point"]=pt;points[1]=via;cable["waypoints"]=points;
                replaceMeasurementRow(next,"flexibleCables",cable);
            }
        } else if(stationSlide){
            // 保留中夹空间位置与总原长，仅改为按初始路径比例分配材料。
            auto cable=next.entity("flexibleCables",1);
            auto points=cable["waypoints"].toArray();
            if (points.size()==1) {
                auto middle=points.first().toObject();
                middle.remove("materialStation");
                points[0]=middle;
                cable["waypoints"]=points;
                replaceMeasurementRow(next,"flexibleCables",cable);
            }
        } else if(twinSlide){
            // 两个工程只相差后侧信号线的两处安装孔。互换孔位，实际走一遍保存、重开和复算。
            auto cable=next.entity("flexibleCables",1);
            const double y=name=="twin-slide-a.motion.json"?28.:19.;
            for (const auto* key:{"localI","localJ"}) {
                auto pt=cable.value(key).toObject();
                pt["y"]=y;
                cable[key]=pt;
            }
            replaceMeasurementRow(next,"flexibleCables",cable);
        } else if(name=="cable-capstan.motion.json"){
            auto cable=next.entity("pulleyCables",0);
            cable["tensionMode"]="EqualTension";
            replaceMeasurementRow(next,"pulleyCables",cable);
        } else if(gearExample){
            // 基准工况延长轮架动作，三个变型则分别把各自的单个改动恢复至基准。
            if(name=="A380-D.motion.json"){
                auto wheel=next.entity("bodies",4);
                wheel["mass"]=150.;
                replaceMeasurementRow(next,"bodies",wheel);
            } else {
                auto sc=next.entity("scenarios",sid);
                auto actions=sc["actionSequence"].toArray();
                const bool door=name=="A380-C.motion.json";
                for(int i=0;i<actions.size();++i){
                    auto action=actions.at(i).toObject();
                    if(action["id"].toInt()!=(door?1:6))continue;
                    if(door)action["target"]=86.5;
                    else action["duration"]=name=="A380-A.motion.json"?12.:10.;
                    actions[i]=action;
                }
                sc["actionSequence"]=actions;
                replaceMeasurementRow(next,"scenarios",sc);
            }
        } else if(j!=21){
            auto sc=next.entity("scenarios",sid);
            if(j==6)sc["gravity"]=QJsonObject{{"x",-5000.},{"y",0.},{"z",0.}};
            if(j==2){
                auto acts=sc["actionSequence"].toArray();
                auto step=acts.first().toObject();step["target"]=10.;acts[0]=step;sc["actionSequence"]=acts;
            }
            if(j==1){
                auto acts=sc["actionSequence"].toArray();
                auto step=acts.first().toObject();step["duration"]=.7;acts[0]=step;sc["actionSequence"]=acts;
                sc["stepSize"]=.017;
            }
            replaceMeasurementRow(next,"scenarios",sc);
        }
        err.clear();
        commitTrialEdit(md,next,"练习参数");
        const auto changed=rec.extDoc;
        const bool undo=undoTrialEdit(md) && rec.extDoc.root["motionData"]==original.root["motionData"] &&
            rec.extDoc.root.value("pluginExtensions")==original.root.value("pluginExtensions");
        auto debugUndo=[&](const NativeMotionDocument& first,const NativeMotionDocument& second,const QString& phase){
            QFile f(out.filePath(id+"-"+phase+".json"));
            if(f.open(QIODevice::WriteOnly))f.write(QJsonDocument(QJsonObject{{"expected",first.root},{"actual",second.root}}).toJson());
        };
        if(!undo)debugUndo(original,rec.extDoc,"undo");
        const bool redo=undoTrialEdit(md,true) && rec.extDoc.root["motionData"]==changed.root["motionData"] &&
            rec.extDoc.root.value("pluginExtensions")==changed.root.value("pluginExtensions");
        if(!redo)debugUndo(changed,rec.extDoc,"redo");
        test(undo && redo && changed.root!=original.root,id+" 编辑、撤销与重做",QString("撤销 %1 重做 %2").arg(undo).arg(redo));
        const QString modelPath=out.filePath(id+".motion.json");
        NativeMotionDocument reloaded;
        // 几何和模型按同一套相对路径交付，在独立目录复核重开。
        for(const auto& item:row["files"].toArray()) {
            auto dep=item.toString();
            if(dep.endsWith(".step") && !QFileInfo::exists(out.filePath(dep)))QFile::copy(files.filePath(dep),out.filePath(dep));
        }
        const bool roundtrip=writeNativeMotionDocument(modelPath,rec.extDoc,err,false) &&
            readNativeMotionDocument(modelPath,reloaded,err) && reloaded.root["motionData"]==rec.extDoc.root["motionData"] &&
            reloaded.root.value("pluginExtensions")==rec.extDoc.root.value("pluginExtensions");
        test(roundtrip,id+" 工程另存与重开",err);
        if(!roundtrip)continue;
        {
            test(loadDocumentIntoRecord(reloaded,md,rec,&err),id+" 重建数据管理器",err);
            RigidResult changedResult;NativeMotionInput input;
            const bool again=solve(md,rec,sid,input,changedResult,err);
            double end=value(changedResult,j==0?"scalarForces":"drives",j==0?4:1,j==0?"SignedForce":"ImposedValue");
            const auto count=changedResult.frames.size();
            bool target=again && changedResult.complete() && nearValue(end,j==0?250.:j==1?45.:30.);
            auto expect=[&](QString group,int obj,QString key,double desired,int frame=-1){
                end=value(changedResult,group,obj,key,frame);
                target=again && changedResult.complete() && nearValue(end,desired);
            };
            if(harnessRig){
                const bool branch=name=="engine-branches.motion.json";
                const bool cross=name=="cross-slide.motion.json";
                const bool shake=name=="car-vibration.motion.json";
                const int frames=branch?651:cross?801:shake?1001:2101;
                target=again && changedResult.complete() && count==frames && r.frames.size()==frames;
                // 极值取自实算通道。只在设计上不应存在通道时，单独核对其是否被移除。
                auto hasChannel=[&](int id,const QString& key){
                    for(const auto& ch:changedResult.channels)
                        if(ch.sourceType=="flexibleCables" && ch.sourceId==id && ch.variable==key)return true;
                    return false;
                };
                auto extreme=[&](const RigidResult& result,int id,const QString& key,bool minimum=false){
                    for(const auto& ch:result.channels){
                        if(ch.sourceType!="flexibleCables" || ch.sourceId!=id || ch.variable!=key)continue;
                        if(ch.components!=1 || int(ch.values.size())!=frames)break;
                        double v=ch.values.front();
                        for(const double x:ch.values){
                            if(!std::isfinite(x))return std::numeric_limits<double>::quiet_NaN();
                            v=minimum?std::min(v,x):std::max(v,x);
                        }
                        return v;
                    }
                    return std::numeric_limits<double>::quiet_NaN();
                };
                if(branch){
                    end=extreme(changedResult,2,"GuideError_1");
                    target=target && end<1.e-6 && extreme(r,2,"GuideTravel_1")>.27 &&
                        extreme(r,2,"GuideTravel_1",true)<-.11 && !hasChannel(2,"GuideTravel_1") &&
                        nearValue(value(changedResult,"flexibleCables",2,"GuideNode_1"),13.);
                } else if(cross){
                    end=extreme(changedResult,0,"PairFriction_1");
                    target=target && extreme(r,0,"PairFriction_1")>.08 && std::abs(end)<1.e-9 &&
                        extreme(changedResult,0,"PairNormal_1")>.8;
                } else if(shake){
                    // 对照恒幅段 0.512 s 的发动机 Z 向实际位移。终时激振信号已过零。
                    const double z=std::sin(2.*std::acos(-1.)*20.*.512);
                    end=value(changedResult,"bodies",1,"Displacement",512*3+2);
                    target=target && nearValue(end,.5*z) && nearValue(value(r,"bodies",1,"Displacement",512*3+2),z);
                } else if(name=="satellite-fold-distributed.motion.json"){
                    const auto normal=extreme(changedResult,0,"CableContactNormal");
                    end=extreme(changedResult,0,"MaxEquivalentStress");
                    target=target && std::abs(extreme(r,0,"CableContactNormal")-.238)<.001 &&
                        (!hasChannel(0,"CableContactNormal") || nearValue(normal,0.)) && end>0. &&
                        extreme(r,0,"MaxEquivalentStress")-end>.1;
                } else {
                    const bool raised=name=="satellite-fold.motion.json";
                    end=extreme(changedResult,0,"MinBendRadius",true);
                    target=target && std::abs(end-(raised?34.69:31.47))<.01 &&
                        std::abs(extreme(r,0,"MinBendRadius",true)-(raised?31.47:34.69))<.01;
                }
            }
            if(gearExample){
                const bool longer=name=="A380-A.motion.json";
                end=bearingZ(changedResult,4);
                bool opened=false,folded=false,closed=false;
                for(const auto& event:changedResult.events){
                    const auto e=event.toObject();
                    const double time=e["time"].toDouble(-1.);
                    const int n=e["actionId"].toInt();
                    if(e["event"]=="启动" && n==6)opened=nearValue(time,4.30);
                    if(e["event"]=="完成" && n==8)folded=nearValue(time,longer?19.:17.);
                    if(e["event"]=="启动" && n==9)closed=nearValue(time,longer?19.:17.50);
                }
                target=again && changedResult.complete() && count==2401 && changedResult.events.size()==20 &&
                       opened && folded && closed && std::abs(end-(longer?-17413.6800:-17557.5043))<.01 &&
                       std::abs(bearingZ(changedResult,5)-(longer?3443.4289:3586.9338))<.01;
            }
            if(name=="ribbon-slide.motion.json"){
                expect("flexibleCables",0,"MinBendLimit",50.);
                target=target && count==241;
                for(int i=0;i<int(count) && target;++i) {
                    const double radius=value(changedResult,"flexibleCables",0,"MinBendRadius",i);
                    target=nearValue(radius,value(r,"flexibleCables",0,"MinBendRadius",i)) && radius>50.
                        && nearValue(value(changedResult,"flexibleCables",0,"BendUtilization",i),5000./radius);
                }
            }else if(name=="cable-press.motion.json"){
                expect("drives",0,"ImposedValue",.5,250);
                target=target && count==501 && value(r,"flexibleCables",0,"CableContactNormal",250)>1.;
                for(int i=0;i<int(count) && target;++i)
                    target=nearValue(value(changedResult,"flexibleCables",0,"CableContactNormal",i),0.) &&
                           nearValue(value(changedResult,"flexibleCables",0,"CableContactCount",i),0.);
            }else if(rig){
                QString summary;
                target=again && MxMotionExt::TrialHarness::verify(changedResult,true,summary);
                end=value(changedResult,"flexibleCables",0,"MinBendRadius",420);
                line(id+summary);
            }else if(name=="free-lead.motion.json"){
                expect("flexibleCables",1,"MinBendLimit",30.);
                target=target && count==801 && count==r.frames.size() &&
                       nearValue(value(r,"flexibleCables",1,"MinBendLimit",0),15.) &&
                       nearValue(reloaded.entity("flexibleCables",1)["minimumBendRadius"].toDouble(),30.);
                for(int i=0;i<int(count) && target;++i) {
                    const double radius=value(changedResult,"flexibleCables",1,"MinBendRadius",i);
                    target=radius>15. && radius<30. &&
                           nearValue(radius,value(r,"flexibleCables",1,"MinBendRadius",i)) &&
                           nearValue(value(changedResult,"flexibleCables",1,"BendUtilization",i),3000./radius);
                }
            }else if(routeTray){
                const auto cable=reloaded.entity("flexibleCables",1);
                end=value(changedResult,"flexibleCables",1,"CenterlineLength",0);
                target=again && changedResult.complete() && count==201 && r.frames.size()==count &&
                       cable["waypoints"].toArray().at(1).toObject()["point"].toObject()["z"].toDouble()==87. &&
                       end>200. && end<value(r,"flexibleCables",1,"CenterlineLength",0) &&
                       value(changedResult,"flexibleCables",1,"MinBendRadius",0)>15.;
            }else if(stationSlide){
                const auto cable=reloaded.entity("flexibleCables",1);
                const auto points=cable["waypoints"].toArray();
                const auto* before=CableStudy::column(r,1,"ClampForce_1");
                const auto* after=CableStudy::column(changedResult,1,"ClampForce_1");
                target=again && changedResult.complete() && count==1201 && r.frames.size()==count &&
                    points.size()==1 && !points.first().toObject().contains("materialStation") &&
                    nearValue(cable["referenceLength"].toDouble(),158.) &&
                    before && before->components==3 && before->unit=="N" &&
                    after && after->components==3 && after->unit=="N";
                if (target) {
                    // 三分量通道按帧交错存放，校核最后一帧的全局 X 分量。
                    const auto last=3*(count-1);
                    end=after->values[last];
                    target=std::abs(before->values[last]+96.453108)<.001 && std::abs(end+47.720395)<.001;
                }
                for(int i=0;i<int(count) && target;++i)
                    target=nearValue(value(r,"flexibleCables",1,"MaterialStation_1",i),39.25) &&
                           nearValue(value(changedResult,"flexibleCables",1,"MaterialStation_1",i),39.50);
            }else if(twinSlide){
                const bool outer=name=="twin-slide-a.motion.json";
                const auto cable=reloaded.entity("flexibleCables",1);
                const double y=outer?28.:19.;
                CableStudy::Path front,rear;
                target=again && changedResult.complete() && count==241 &&
                    cable["localI"].toObject()["y"].toDouble()==y && cable["localJ"].toObject()["y"].toDouble()==y &&
                    CableStudy::readPath(changedResult,reloaded,0,front,err) &&
                    CableStudy::readPath(changedResult,reloaded,1,rear,err);
                if (target) {
                    const auto check=CableStudy::inspect(front,rear,4.,true);
                    const auto& gap=check.result;
                    end=gap.minimum.gapMm;
                    target=gap.minimumResolved && std::abs(end-(outer?9.268125:.268125))<1.e-4 &&
                        std::abs(gap.minimum.seconds-.200)<1.e-5 &&
                        (outer ? gap.status==CableStudy::Gap::Status::Clear :
                            gap.status==CableStudy::Gap::Status::Hit && gap.firstResolved &&
                            std::abs(gap.first.seconds-.117991)<2.e-6);
                    for(int i=0;i<int(count) && target;++i)
                        target=nearValue(value(changedResult,"flexibleCables",0,"MinBendRadius",i),
                                         value(r,"flexibleCables",0,"MinBendRadius",i));
                }
            }else if(name=="cable-capstan.motion.json"){
                expect("pulleyCables",0,"SpanTension_3",40.,120);
                target=target && count==241 && value(r,"pulleyCables",0,"SpanTension_3",120)>47.;
                for(int i=0;i<int(count) && target;++i)
                    for(int s=1;s<=3 && target;++s)
                        target=nearValue(value(changedResult,"pulleyCables",0,QString("SpanTension_%1").arg(s),i),40.);
            }
            if(j==2)expect("drives",1,"ImposedValue",45.);
            if(j==3)expect("controllers",1,"PidTarget",2.7);
            if(j==4)expect("sensors",80,"SensorValue",1504.,0);
            if(j==5)expect("sensors",2,"SensorValue",-1200.);
            if(j==6)expect("sensors",4,"SensorValue",10.);
            if(j==7)expect("sensors",13,"SensorValue",1.);
            if(j==8)expect("drives",0,"ImposedValue",40.);
            if(j==21){
                auto settings=reloaded.root["motionData"].toObject()["designOptimization"].toObject();
                Trial::SpatialResult result;
                auto metric=Trial::SpatialMetrics{};
                std::atomic_bool stop{false};
                target=again && changedResult.complete() && count==201 && result.load(settings["result"].toObject()) &&
                    result.applied && Trial::spatialVerify(input,settings,result.values,metric,err,stop) &&
                    metric.trajectoryRmseMm<.0002 && std::abs(value(changedResult,"sensors",1,"SensorValue")-metric.samples.last().y())<1.e-6;
                end=metric.trajectoryRmseMm;
            }
            if(j>=9 && j<=12) {
                const double base=value(r,"autoFlexBodies",1,"ModalCoordinates",440);
                expect("autoFlexBodies",1,"ModalCoordinates",base*.5,440);
                target=target && std::abs(base)>1e-8 && count==1601;
            }
            if(j==13 || j==14)expect("tires",1,"Fz",j==13?1200.:1800.,0);
            if(j==22){
                expect("tires",1,"Fz",4290./std::hypot(1.,.0125),300);
                target=target && count==601 && nearValue(value(changedResult,"sensors",20,"SensorValue",0),1650./std::hypot(1.,.0125));
            }
            if(j==15)expect("sensors",41,"SensorValue",20.);
            if(j==16)target=target && count==201;
            if(j==17)expect("drives",1,"ImposedValue",-12.);
            if(j==20) {
                target=again && changedResult.complete() && count==r.frames.size() &&
                    !std::isfinite(value(changedResult,"hydraulicCylinders",2,"AxisDisplacement"));
                end=0.;
                for(int i=0;i<int(count);++i){
                    const double diff=value(changedResult,"hydraulicCylinders",2,"StrokeChange",i)-
                        value(r,"hydraulicCylinders",2,"StrokeChange",i);
                    target=target && std::abs(diff)<1.e-6;
                    end=std::max(end,std::abs(diff));
                }
            }
            if(j==19) {end=value(changedResult,"vectorForces",6,"Lift",0);target=again && aeroValid(changedResult,.5);}
            if(j==18) {
                target=again && gear(changedResult,"edit-duration",.85,92.);
                end=.85;
            }
            if(pressExercise || leafExercise){
                // 取保持段 0.17 s 的法向力，方向和峰值由导出时程独立复核。
                const QString group=pressExercise?"contacts":"flexibleCables";
                const QString field=pressExercise?"NormalForce":"CableContactNormal";
                const int key=pressExercise?1:0;
                const double before=name=="press-rf.motion.json"?3.918230458:
                    name=="press-ff.motion.json"?2.825224208:name=="press-ff-stiff.motion.json"?3.283177542:
                    name=="cable-leaf.motion.json"?.922600607:1.014320208;
                const double after=pressExercise?(name=="press-ff.motion.json"?3.283177542:2.825224208):
                    (name=="cable-leaf.motion.json"?1.014320208:.922600607);
                target=again && changedResult.complete() && count==2801 && r.frames.size()==count &&
                    std::abs(r.frames[1700].seconds-.17)<1.e-10 &&
                    std::abs(changedResult.frames[1700].seconds-.17)<1.e-10;
                if(target){
                    end=value(changedResult,group,key,field,1700);
                    target=std::abs(value(r,group,key,field,1700)-before)<.0001 && std::abs(end-after)<.0001;
                }
            }
            if(j==0)target=target && nearValue(value(changedResult,"sensors",12,"SensorValue"),90.);
            if(j==1){
                bool start=false,finish=false;
                for(auto event:changedResult.events) {
                    auto e=event.toObject();
                    if(e["driveId"].toInt()==1) {
                        start|=nearValue(e["time"].toDouble(),.7);
                        finish|=nearValue(e["time"].toDouble(),1.7);
                    }
                }
                target=target && start && finish;
            }
            test(target,id+" 修改参数后求解",QString("帧数 %1 核对值 %2 ").arg(count).arg(end)+err+QString::fromUtf8(QJsonDocument(changedResult.events).toJson(QJsonDocument::Compact)));
            if(again){
                const auto newPath=out.filePath(id+"-edited.mxmres");
                test(MotionResultArchive::saveToFile(newPath,md,rec,&err,sid) &&
                     MotionResultArchive::loadFromFile(newPath,md,rec,&attached,&err) &&
                     rec.solvedResults.at(sid)->runId==changedResult.runId && changedResult.runId!=r.runId,id+" 新工况归档重开",err);
                showTrialMonitor(main,sid);
                test(exportTrialMonitor(out.filePath(id+"-edited.csv"),&err),id+" 新结果导出",err);
            }
            if(j==0){
                auto decoupled=original;auto b=decoupled.entity("bodies",2);auto center=b["centerOfMass"].toObject();
                center["y"]=250.;b["centerOfMass"]=center;replaceMeasurementRow(decoupled,"bodies",b);
                commitTrialEdit(md,decoupled,"仅修改受力端位置");
                RigidResult other;
                bool ok=solve(md,rec,sid,input,other,err);
                test(ok && nearValue(value(other,"scalarForces",4,"SignedForce"),200.) && !rec.history.empty(),"01 改 AC 初始长度仍为 200 N，前次结果已保留",err);
                auto law=decoupled.entity("scalarForces",4);
                law["forceFunction"]="prev(SF4_SignedForce,1[N])+2[N]";
                replaceMeasurementRow(decoupled,"scalarForces",law);commitTrialEdit(md,decoupled,"反馈延迟");
                RigidResult delayed;
                bool delay=solve(md,rec,sid,input,delayed,err) && delayed.frames.size()==51;
                for(int i=0;i<int(delayed.frames.size());++i)delay&=nearValue(value(delayed,"scalarForces",4,"SignedForce",i),3.+2.*i);
                test(delay,"01 上一步反馈仅随接受帧推进",err);
                for(bool atStart:{false,true}) {
                    law["forceFunction"]=atStart?"table_strict(S12,[mm],[N],90,100,92,0)":"table_strict(S12,[mm],[N],95.1,98,101,-20)";
                    replaceMeasurementRow(decoupled,"scalarForces",law);
                    commitTrialEdit(md,decoupled,"曲线边界");
                    RigidResult stopped;err.clear();
                    bool delivered=solve(md,rec,sid,input,stopped,err);
                    if(atStart)test(!delivered && stopped.frames.empty() && rec.solvedResults.at(sid)->frames.size()==25,
                        "01 初始越界不产生虚假帧，保留上次部分结果",err);
                    else test(delivered && !stopped.complete() && stopped.frames.size()==25 &&
                        nearValue(stopped.frames.back().seconds,.048) && nearValue(stopped.attemptedTime,.05) &&
                        !stopped.events.isEmpty() && stopped.events.last().toObject()["sourceType"]=="scalarForces",
                        "01 载荷表越界保留 25 帧及中止对象",QString("帧数 %1 最后尝试 %2 s ").arg(stopped.frames.size()).arg(stopped.attemptedTime)+err);
                }
            }
            if(j==20) {
                auto parameterCase=original;
                auto entry=parameterCase.entity("electroImports",1);
                auto package=entry["oneDimPackage"].toObject();
                auto parameters=package["parameters"].toArray();
                if(parameters.size()==6){
                    test(checkParameterMatching(original),"21 缸径自动匹配排除重名、多义、占用及量纲冲突");
                    auto set=[&](int i,QString key,QJsonValue v){
                        auto row=parameters[i].toObject();row[key]=v;parameters[i]=row;
                        package["parameters"]=parameters;entry["oneDimPackage"]=package;
                        replaceMeasurementRow(parameterCase,"electroImports",entry);
                    };
                    {
                    QString exchangeError;
                    const bool exchangeOk=checkParameterFiles(out,[&](const QString& file,QJsonObject& data,QString& err){
                        OneDimModelPackage deck;
                        const auto target=out.filePath("ports-exchange.json");
                        if(!MotionOneDimModelBridge::parseOneDimModelFile(file,deck,err) ||
                           !MotionOneDimModelBridge::exportOneDimModelParameters(deck,{},target,err)) return false;
                        QFile f(target);
                        if(!f.open(QIODevice::ReadOnly))return false;
                        data=QJsonDocument::fromJson(f.readAll()).object();
                        return true;
                    },exchangeError);
                    test(exchangeOk,"21 过滤内部状态与计算量，保留端口、显式解绑及同步开关",exchangeError);
                    OneDimModelPackage xmlDeck,restored;
                    xmlDeck.modelName="验证 & 液压缸";
                    for (const auto& v:parameters) {
                        auto row=v.toObject();OneDimParameterItem p;
                        p.name=row["name"].toString();p.unit=row["unit"].toString();
                        p.currentValue=p.defaultValue=row["currentValue"].toString();
                        xmlDeck.parameters.append(p);
                    }
                    auto& first=xmlDeck.parameters.first();
                    first.currentValue="40 mm";first.minValue="30 mm";first.maxValue="0.05";
                    first.description="缸径 < 60 mm & 标记 \"A\"";
                    const auto card=out.filePath("parameter-21.xml");
                    QString why;
                    bool xmlOk=MotionOneDimModelBridge::exportOneDimModelParameters(xmlDeck,{},card,why) &&
                        MotionOneDimModelBridge::parseOneDimModelFile(card,restored,why) &&
                        restored.modelName==xmlDeck.modelName && restored.parameters.size()==6;
                    QJsonArray rows;
                    if(xmlOk) {
                        auto& p0=restored.parameters.first();
                        xmlOk=p0.description==first.description && nearValue(p0.minValue.toDouble(),.03) &&
                            nearValue(p0.maxValue.toDouble(),.05);
                        for (int i=0;i<6;++i) {
                            const auto& p=restored.parameters[i];
                            auto row=parameters.at(i).toObject();
                            xmlOk=xmlOk && row["name"]==p.name && row["unit"]==p.unit && p.targetBinding.isEmpty();
                            row["currentValue"]=p.currentValue;row["unit"]=p.unit;
                            row["minValue"]=p.minValue;row["maxValue"]=p.maxValue;
                            rows.append(row);
                        }
                        auto imported=original;
                        int count=0;
                        xmlOk=xmlOk && applyParameterImports(imported,QJsonArray{QJsonObject{{"parameters",rows}}},why,&count) && count==6;
                        const auto result=imported.entity("hydraulicCylinders",1);
                        xmlOk=xmlOk && nearValue(result["pistonDiameter"].toDouble(),40.)
                            && nearValue(result["rodDiameter"].toDouble(),18.) && nearValue(result["initialStroke"].toDouble(),80.)
                            && nearValue(result["viscousFriction"].toDouble(),1.25) && nearValue(result["initialPressureA"].toDouble(),.7975)
                            && nearValue(result["ratedFlowLpm"].toDouble(),12.);
                    }
                    test(xmlOk,"21 机电液参数 XML 往返、转义、源单位及六个目标值",why);
                    first.maxValue="45 N";
                    auto invalid=rows.at(0).toObject();invalid["maxValue"]=first.maxValue;
                    if(!rows.isEmpty())rows[0]=invalid;
                    auto protectedDoc=original;
                    const bool rejected=!applyParameterImports(protectedDoc,QJsonArray{QJsonObject{{"parameters",rows}}},why) &&
                        original.root==protectedDoc.root && why.contains("上限") &&
                        !MotionOneDimModelBridge::exportOneDimModelParameters(xmlDeck,{},card,why) &&
                        MotionOneDimModelBridge::parseOneDimModelFile(card,restored,why) && restored.parameters.size()==6;
                    test(rejected,"21 错误范围不改模型及已保存的 XML",why);
                    }
                    set(0,"currentValue","0.048");set(1,"currentValue","1000 kPa");
                    auto disabled=parameterCase;
                    QStringList log;
                    test(MotionOneDimModelBridge::applyOneDimParametersToDocument(disabled,&log)==0 && disabled.root==parameterCase.root,
                        "21 停用自动同步时原输入不变",log.join(" "));
                    package["autoSyncToSolver"]=true;set(0,"targetBinding","hydraulicCylinders:1.pistonDiameter");
                    auto execute=[&](double expected,bool run){
                        commitTrialEdit(md,parameterCase,"一维参数");
                        NativeMotionInput prepared;RigidResult actual;err.clear();
                        const bool built=run?solve(md,rec,sid,prepared,actual,err):prepareBaseNativeMotion(md,rec,sid,prepared,err);
                        auto target=prepared.document.entity("hydraulicCylinders",1);
                        const auto stroke=value(actual,"hydraulicCylinders",1,"StrokeChange");
                        const auto originalStroke=value(r,"hydraulicCylinders",1,"StrokeChange");
                        const bool good=built && nearValue(target["pistonDiameter"].toDouble(),expected)
                          && nearValue(target["initialPressureA"].toDouble(),1.) && nearValue(target["ratedFlowLpm"].toDouble(),12.)
                          && nearValue(target["viscousFriction"].toDouble(),1.25) && nearValue(target["rodDiameter"].toDouble(),18.)
                          && nearValue(target["initialStroke"].toDouble(),80.) &&
                          nearValue(measurementDocument().entity("hydraulicCylinders",1)["pistonDiameter"].toDouble(),40.)
                          && (!run || (actual.complete() && std::isfinite(stroke) && std::abs(stroke-originalStroke)>.0001));
                        test(good,QString("21 缸径 %1 mm 的求解副本").arg(expected),QString("缸径 %1 初压 %2 行程变化 %3 mm ")
                            .arg(target["pistonDiameter"].toDouble()).arg(target["initialPressureA"].toDouble()).arg(stroke)+err.left(180));
                    };
                    execute(48.,true);
                    set(2,"unit","N·m");
                    auto bad=parameterCase;
                    test(MotionOneDimModelBridge::applyOneDimParametersToDocument(bad,&log)<0 && bad.root==parameterCase.root &&
                        log.join("").contains("额定流量"),"21 错误量纲整批拒绝",log.join(" "));
                    set(2,"unit","m³/s");set(4,"targetBinding","hydraulicCylinders:1:pistonDiameter");
                    bad=parameterCase;log.clear();
                    test(MotionOneDimModelBridge::applyOneDimParametersToDocument(bad,&log)<0 && bad.root==parameterCase.root &&
                        log.join("").contains("同时写入"),"21 同一目标的两种编号格式拒绝重复绑定",log.join(" "));
                    package["parameterOverrides"]=QJsonObject{{"缸径",.05}};
                    set(4,"targetBinding","hydraulicCylinders:1:rodDiameter");
                    execute(50.,true);
                    set(5,"unit","");bad=parameterCase;log.clear();
                    test(MotionOneDimModelBridge::applyOneDimParametersToDocument(bad,&log)==6 && log.join("").contains("未标单位"),
                        "21 缺省单位提示",log.join(" "));
                }else test(false,"21 一维参数表读取",QString::number(parameters.size()));
                QJsonObject port{{"name","行程"},{"unit","m"},{"binding","sensors:10:Value"},{"scale",-2.0},{"offset",4.}};
                test(convertPlantPort(original,port,false,err) && nearValue(port["effectiveScale"].toDouble(),-.002) &&
                    port["offset"]==4.,"21 端口负比例与偏置",err);
                port["unit"]="N";
                test(!convertPlantPort(original,port,false,err) && err.contains("mm"),"21 位移不可作为力",err);
                auto angular=original;
                auto mo=angular.root["motionData"].toObject();
                mo["drives"]=QJsonArray{QJsonObject{{"id",1},{"controlMode","Velocity"},{"motionType","Rotation"}}};
                angular.root["motionData"]=mo;
                port=QJsonObject{{"name","转速"},{"unit","rpm"},{"binding","drives:1:Command"}};
                bool validAngular=convertPlantPort(angular,port,true,err);
                test(validAngular && nearValue(port["effectiveScale"].toDouble(),6.),
                    "21 外部转速 rpm 到 °/s",err);
                port["unit"]="m/s";
                test(!convertPlantPort(angular,port,true,err),"21 平动与转动分开",err);
                CosimSessionConfig cfg;
                cfg.name="双缸换算";cfg.host="127.0.0.1";cfg.tcpPort=0;cfg.timeoutSec=6.;
                cfg.commStepSec=.005;cfg.scenarioId=sid;
                cfg.inputs.append({"u","hydraulicCylinders:1:Command",.5,.1,"1",0.,{}});
                cfg.outputs.append({"stroke","sensors:10:Value",-2.,4.,"m",0.,{}});
                cfg.outputs.append({"axis","hydraulicCylinders:1:AxisDisplacement",1.,0.,"mm",0.,{}});
                cfg.outputs.append({"joint","joints:1:Position",1.,0.,"mm",0.,{}});
                SimulinkPackageExportResult files;
                const auto portFolder=out.filePath("端口换算");
                QString why;
                auto checkPort=cfg;
                checkPort.outputs[0].unit="N";
                QJsonArray mapped;
                CosimSessionConfig converted;
                bool wrong=!buildPortMapping(in.document,checkPort,converted,mapped,why) && why.contains("mm");
                test(wrong,"21 联算端口单位不符时拒绝下发",why);
                bool success=MotionSimulinkCosimEngine::exportSimulinkPackage(in.document,cfg,portFolder,
                    QCoreApplication::applicationFilePath(),files,why);
                QFile mapFile(QDir(portFolder).filePath("port-mapping.json"));
                if(mapFile.open(QIODevice::ReadOnly))mapped=QJsonDocument::fromJson(mapFile.readAll()).object()["ports"].toArray();
                test(success && mapped.size()==4 && mapped[0].toObject()["direction"]=="externalToModel" &&
                    mapped[1].toObject()["direction"]=="modelToExternal" &&
                    nearValue(mapped[1].toObject()["effectiveScale"].toDouble(),-.002),"21 端口交换表正反向导出",why);
                std::thread client;
                QString clientError;int exchanges=0;
                double peak=0.,deviation=0.;
                bool connected=false,valid=true;
                CosimRuntimeCallbacks callbacks;
                callbacks.onListening=[&](int portNumber) {
                    client=std::thread([&,portNumber]{
                        auto controller=[&](double t,const std::vector<double>& y,std::vector<double>& u){
                            u.assign(1,t<.15?.5:-.6);
                            if(y.size()!=3){valid=false;return;}
                            for(double v:y)if(!std::isfinite(v))valid=false;
                            peak=std::max(peak,std::abs(y[1]));
                            deviation=std::max({deviation,std::abs(y[1]-y[2]),std::abs((4.-y[0])*500.-y[1])});
                        };
                        connected=MotionSimulinkCosimEngine::runBuiltinTcpControllerClient(
                            "127.0.0.1",portNumber,controller,&exchanges,clientError,{},6.);
                    });
                };
                RigidResult live;
                const auto status=MotionSimulinkCosimEngine::runTcpCosimServerSession(in,cfg,live,why,callbacks);
                if(client.joinable())client.join();
                const auto command=value(live,"hydraulicCylinders",1,"ControlSignal",20);
                test(status==SolveStatus::Completed && live.complete() && connected && valid && peak>.01 &&
                    deviation<1.e-6 && exchanges>=71 && nearValue(command,.35),
                    "21 本机联算实际往返，传感器、副轴、活塞杆逐帧一致",
                    QString("%1 次，最大位移 %2 mm，差 %3 mm，阀指令 %4  ").arg(exchanges).arg(peak).arg(deviation).arg(command)
                    +why+clientError+live.diagnostics.join(" ").right(155));
                // 同一机构依次装电液、机电作动器。恒定伺服给定由行程闭环转为机械推力。
                for(QString group:{"ehaActuators","emaActuators"}){
                    auto model=original;
                    auto motion=model.root["motionData"].toObject();
                    auto actuators=motion["hydraulicCylinders"].toArray();
                    for(int i=0;i<actuators.size();++i){
                        auto a=actuators[i].toObject();
                        a["commandExpression"]="80[mm]+step(t,0[s],0[mm],0.1[s],5[mm])";
                        a["controlMode"]="PositionServo";
                        a["deadVolume"]=10000.;a["inverterId"]=-1;
                        a["resistance"]=.35;a["torqueConstant"]=.55;a["backEmfConstant"]=.55;
                        a["busVoltage"]=270.;a["maxCurrent"]=45.;
                        if(group=="ehaActuators")a["pumpDisplacementCcRev"]=4.5;
                        else {a["screwLead"]=10.;a["gearRatio"]=2.5;a["kpPosition"]=12.;}
                        actuators[i]=a;
                    }
                    motion[group]=actuators;motion["hydraulicCylinders"]=QJsonArray{};
                    motion["sensors"]=QJsonArray{};motion["electroImports"]=QJsonArray{};
                    model.root["motionData"]=motion;model.root.remove("measurementView");
                    commitTrialEdit(md,model,"更换作动器");
                    NativeMotionInput prepared;RigidResult trial;err.clear();
                    bool good=solve(md,rec,sid,prepared,trial,err) && trial.complete() && trial.frames.size()==361;
                    double travel=0,dx=0,dv=0,df=0;
                    for(int i=0;i<int(trial.frames.size());++i){
                        auto get=[&](int id,const char* var) {
                            double u=value(trial,group,id,var,i);
                            good=good && std::isfinite(u);
                            return u;
                        };
                        const double s=get(1,"StrokeChange");
                        travel=std::max(travel,std::abs(s));
                        dx=std::max({dx,std::abs(s-get(2,"StrokeChange")),
                            std::abs(s-get(1,"AxisDisplacement")),std::abs(s+get(2,"AxisDisplacement")),
                            std::abs(s-value(trial,"joints",1,"Coordinate",i)),std::abs(s+value(trial,"joints",2,"Coordinate",i))});
                        dv=std::max(dv,std::abs(get(1,"AxisVelocity")+get(2,"AxisVelocity")));
                        df=std::max(df,std::abs(get(1,"AxisForce")+get(2,"AxisForce")));
                    }
                    test(good && travel>.05 && dx<1.e-5 && dv<1.e-4 && df<1.e-3,
                        "21 "+group+" 反装与正装",
                        QString("%1 帧 伸出量 %2 mm 偏差 %3 mm %4 mm/s %5 N ").arg(trial.frames.size()).arg(travel).arg(dx).arg(dv).arg(df)
                        +err.right(200)+trial.diagnostics.join(" ").right(160));
                }
            }
            if(j==19) {
                const auto last=value(r,"vectorForces",6,"Lift");
                test(nearValue(value(r,"vectorForces",6,"Incidence"),12.) && nearValue(last,105.84),
                    "20 旋转 12° 的升力插值",QString("%1 N").arg(last));
                auto data=original;auto load=data.entity("vectorForces",6);auto spec=load["aerodynamics"].toObject();
                spec["polar"]=QJsonArray{QJsonArray{-2.,.1,.01},QJsonArray{4.,.4,.08}};
                load["aerodynamics"]=spec;
                replaceMeasurementRow(data,"vectorForces",load);commitTrialEdit(md,data,"攻角范围");
                NativeMotionInput prepared;RigidResult partial;err.clear();
                const bool got=solve(md,rec,sid,prepared,partial,err);
                const auto diagnostic=partial.diagnostics.join(" ")+err;
                test(got && !partial.complete() && !partial.frames.empty() && partial.frames.back().seconds<.9 && diagnostic.contains("攻角"),
                    "20 攻角超表保留有效结果",QString("%1 帧 ").arg(partial.frames.size())+diagnostic.right(210));
                double numeric=0.;
                bool velocity=parsePhysicalValue("72 km/h","m/s",numeric,err) && nearValue(numeric,20.);
                bool compatible=checkPhysicalInput("12[V]*2[A]","W",data,&err);
                QString diagnosticUnits;
                bool mismatch=!checkPhysicalInput("3[N*m]","N",data,&diagnosticUnits) && diagnosticUnits.contains("力臂");
                test(velocity && compatible && mismatch,"20 复合单位、电功率和力矩诊断",QString("速度 %1，电功率 %2，%3").arg(velocity).arg(compatible).arg(diagnosticUnits));
            }
            if(j==18){
                for(QString key:{"edit-target","either","kinematic"}){
                    auto data=original;auto sc=data.entity("scenarios",sid);
                    auto acts=sc["actionSequence"].toArray();
                    auto put=[&](int i,const QString& k,QJsonValue val){auto row=acts.at(i).toObject();row[k]=val;acts[i]=row;};
                    if(key=="edit-target")put(2,"target",88.);
                    else if(key=="either"){
                        put(3,"join","Any");
                        for(int i:{5,6})put(i,"afterIds",QJsonArray{5,i-3});
                    } else sc["analysisType"]="Kinematic";
                    sc["actionSequence"]=acts;replaceMeasurementRow(data,"scenarios",sc);
                    commitTrialEdit(md,data,"调整起落架时序");
                    NativeMotionInput snapshot;RigidResult check;err.clear();
                    if(solve(md,rec,sid,snapshot,check,err))gear(check,key,key=="either"?.71:.75,key=="edit-target"?88.:92.);
                    else test(false,"19 "+key,err);
                }
            }
            if(j==1) {
                // 同一份机械模型分别检查实测到位、两种时钟、公式局部时间与前置组合。
                auto scenario=original.entity("scenarios",sid);
                const auto source=scenario["actionSequence"].toArray();
                auto first=source[0].toObject(),second=source[1].toObject();
                first["target"]=12.;first["finishMode"]="Reached";first["endTolerance"]=.01;
                first["settleTime"]=.023;first["reachTimeout"]=.1;
                second["trigger"]="After";second["afterId"]=1;second["start"]=.031;
                second["finishMode"]="Reached";second["settleTime"]=.01;second["endTolerance"]=.01;
                second["profile"]="Cubic";second["duration"]=.4;
                scenario["eventSampleStep"]=.007;
                auto check=[&](QString title,const QJsonArray& items,int action,double expected,double angle,double start,double finish){
                    auto doc=original;auto scheme=scenario;
                    scheme["actionSequence"]=items;replaceMeasurementRow(doc,"scenarios",scheme);
                    commitTrialEdit(md,doc,"时序联试");
                    NativeMotionInput in;RigidResult rr;QString why;
                    const bool ok=solve(md,rec,sid,in,rr,why);
                    double when=-1.,measured=-1.,end=-1.,initial=-1.;
                    for(auto ev:rr.events){
                        const auto e=ev.toObject();
                        if(e["actionId"].toInt()!=action)continue;
                        if(e["event"]=="启动"){when=e["time"].toDouble();initial=e["command"].toDouble();}
                        if(e["event"]=="完成"){end=e["time"].toDouble();measured=e.value("actual").toDouble(-1.);}
                    }
                    const auto text=QString("启动 %1 s，完成 %2 s，起点 %3，实测 %4，主铰 %5°，%6 帧 ")
                        .arg(when,0,'g',10).arg(end,0,'g',10).arg(initial).arg(measured,0,'g',12).arg(value(rr,"drives",1,"ImposedValue")).arg(rr.frames.size());
                    const bool matched=ok && rr.complete() && nearValue(when,start) && nearValue(end,finish)
                           && nearValue(initial,expected) && nearValue(value(rr,"drives",1,"ImposedValue"),angle)
                           && std::abs(measured-(action==2?angle:0.))<.01;
                    test(matched,title,text+why+(matched?QString():QString::fromUtf8(QJsonDocument(rr.events).toJson(QJsonDocument::Compact))));
                };
                check("02 实测到位连续稳定、局部延时、三次曲线",{first,second},2,15.,45.,.554,.964);
                second["timeBase"]="Global";
                check("02 全局时刻早于到位仍等待",{second,first},2,15.,45.,.523,.933);
                second["start"]=.63;
                check("02 全局时刻晚于到位",{first,second},2,15.,45.,.63,1.04);
                second["trigger"]="Formula";second["timeBase"]="Local";second["start"]=.031;
                second["conditionUnit"]="s";second["condition"]="tau+t";second["threshold"]=.582;
                // 判定在 0.554 s 开始，局部 0.014 s 时与 t 之和首次达到 0.582 s。
                check("02 公式组合局部与全局时间、输出帧不重置采样",{first,second},2,15.,45.,.568,.978);
                auto third=first;
                third["id"]=3;third["name"]="锁销复位";third["relative"]=false;third["target"]=0.;
                third["duration"]=.2;third["trigger"]="After";third["afterId"]=1;third["afterIds"]=QJsonArray{1,2,1};
                third["join"]="All";
                check("02 全部到位后复位、重复依赖去重",{third,second,first},3,12.,45.,.978,1.201);
                third["join"]="Any";
                check("02 任一完成且共用必经前序",{first,second,third},3,12.,45.,.523,.746);
                second.remove("afterId");auto invalid=scenario;
                invalid["actionSequence"]=QJsonArray{first,second,third};
                test(!validateActionSequence(original,invalid,err) && err.contains("自由度"),"02 任一路径不得绕过同自由度保护",err);
                second["trigger"]="After";second["afterId"]=1;second["afterIds"]=QJsonArray{1,3};
                invalid["actionSequence"]=QJsonArray{first,second,third};
                test(!validateActionSequence(original,invalid,err) && err.contains("循环"),"02 任一前序同样拒绝循环",err);
                first["settleTime"]=.2;
                invalid["actionSequence"]=QJsonArray{first};
                test(!validateActionSequence(original,invalid,err) && err.contains("稳定时间"),"02 拒绝超出等待上限的稳定时间",err);
            }
            if(j==2) {
                auto base=next.entity("scenarios",sid);
                auto actions=base["actionSequence"].toArray();
                auto a=actions[0].toObject(),b=actions[1].toObject();
                auto conflict=base;
                a["afterId"]=2;b["afterId"]=1;
                conflict["actionSequence"]=QJsonArray{a,b};
                test(!validateActionSequence(next,conflict,err) && err.contains("循环"),"03 拒绝前置循环");
                a.remove("afterId");b.remove("afterId");b["driveId"]=0;
                conflict["actionSequence"]=QJsonArray{a,b};
                test(!validateActionSequence(next,conflict,err) && err.contains("自由度"),"03 拒绝同驱动争用");
                auto controlled=next;
                replaceMeasurementRow(controlled,"controllers",QJsonObject{{"id",4},{"name","接管试验"},{"targetDriveId",0},{"enabled",true}});
                test(!validateActionSequence(controlled,base,err) && err.contains("接管试验"),"03 拒绝控制器争用");
                auto checkStart=[&](QString title,double duration,double initial,bool relative,double threshold,bool cross,double step,double when){
                    auto model=next;
                    auto scheme=base,drive=model.entity("drives",1);
                    drive["expression"]=QString::number(initial)+"deg";
                    replaceMeasurementRow(model,"drives",drive);
                    auto first=actions[0].toObject(),second=actions[1].toObject();
                    first["duration"]=duration;second["relative"]=relative;
                    second["threshold"]=threshold;second["crossing"]=cross;
                    scheme["actionSequence"]=QJsonArray{first,second};scheme["stepSize"]=step;
                    replaceMeasurementRow(model,"scenarios",scheme);
                    commitTrialEdit(md,model,"时序边界");
                    RigidResult result;NativeMotionInput data;err.clear();
                    bool delivered=solve(md,rec,sid,data,result,err);
                    double started=-1;
                    for(auto ev:result.events)if(ev.toObject()["actionId"]==2 && ev.toObject()["event"]=="启动")started=ev.toObject()["time"].toDouble();
                    double finalAngle=value(result,"drives",1,"ImposedValue");
                    test(delivered && nearValue(started,when) && (when<0?
                        result.termination==ResultTermination::SequenceTimeout && nearValue(finalAngle,initial):
                        result.complete() && nearValue(finalAngle,relative?initial+30.:30.)),title,
                        QString("启动 %1 s，终值 %2° ").arg(started).arg(finalAngle)+err);
                };
                checkStart("03 同刻到位优先于超时",.8,15.,true,10.,false,.01,.8);
                checkStart("03 初始满足立即启动",.5,15.,true,0.,false,.017,0.);
                checkStart("03 未跨越保持等待",.5,15.,true,0.,true,.017,-1.);
                checkStart("03 增量目标",.5,20.,true,10.,false,.015,.5);
                checkStart("03 绝对目标",.5,20.,false,10.,false,.015,.5);
            }
        }
    }
    line(QString("通过 %1  失败 %2").arg(passed).arg(failed));
    return failed?1:0;
}
}
