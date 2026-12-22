#pragma execution_character_set("utf-8")
#include "TrialAircraft.h"
#include "TrialPanels.h"
#include "TrialDesktopActions.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mViewTreeFunction.h"
#include "mBrowserWindow.h"
#include "mTreeView.h"
#include "NativeAircraftStruts.h"
#include "NativePhysicalInput.h"
#include "MotionExtentFit.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QPointer>
#include <QPushButton>
#include <QTableView>
#include <QTabWidget>
#include <QToolButton>
#include <QSlider>
#include <QTextStream>
#include <cmath>
#include <tuple>

namespace MxMotionExt::Trial {
bool checkAircraft(QWidget* main,const QDir& out,QString& detail) {
    using namespace Air;
    DesktopActions ui(main,out,"aircraft",detail);
    QFile log(out.filePath("aircraft.txt"));
    if(!log.open(QIODevice::WriteOnly|QIODevice::Truncate))return false;
    auto note=[&](const QString& s){log.write((s+"\n").toUtf8());log.flush();};
    auto fail=[&](QString s){
        if(auto* status=qobject_cast<QLabel*>(ui.visible("mxAirStatus")))s+="　"+status->text();
        detail+=s;note("FAIL "+s);
        trialWindowImage(main).save(out.filePath("problem.png"));
        if(auto* win=ui.visible("mxAirResults"))win->grab().save(out.filePath("problem-result.png"));
        return false;
    };
    auto combo=[&](const QString& key){return qobject_cast<QComboBox*>(ui.visible(key));};
    auto box=[&](const QString& key){return qobject_cast<QLineEdit*>(ui.visible("mxAir_"+key));};
    auto tap=[&](const QString& key){return ui.tap(ui.visible(key));};
    auto action=[&](QString key)->bool{
        auto* button=ui.ribbon("航空","mxAircraft"+key);
        if(!button||button->icon().pixmap(24).isNull()||!ui.tap(button))return false;
        ui.wait(110);return ui.visible("mxAirPanel")!=nullptr;
    };
    auto waitResult=[&]()->QWidget* {
        QElapsedTimer t;t.start();
        while(t.elapsed()<6000&&!ui.visible("mxAirResults"))ui.wait(40);
        ui.wait(140);return ui.visible("mxAirResults");
    };
    auto resultCheck=[&](QString name)->bool{
        auto* win=waitResult();
        if(!win||win->windowTitle().contains("中止"))return false;
        auto* view=win->findChild<QTableView*>("mxAirSamples");
        auto* plot=ui.visible("mxAirPlot");
        if(!view||!view->model()||view->model()->rowCount()<3||!plot||plot->width()<200||plot->height()<160)return false;
        note(name+" "+win->windowTitle()+" "+QString::number(view->model()->rowCount())+" rows");
        return win->grab().save(out.filePath(name+".png"));
    };
    auto chooseFile=[&](const QString& button,QString path) {
        QTimer provide;
        QElapsedTimer started;started.start();
        bool accepted=false;
        QObject::connect(&provide,&QTimer::timeout,&provide,[&] {
            auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            if(started.elapsed()>4000){dialog->reject();return;}
            if(button=="mxAirLoad" && !exampleDirectory().isEmpty()) {
                if(QDir(dialog->directory().canonicalPath())!=QDir(exampleDirectory())||
                   !dialog->selectedNameFilter().contains("*.aircraft.json")||
                   dialog->selectedNameFilter().contains("*.json")) {
                    note("预装方案目录或筛选不正确 "+dialog->directory().absolutePath());
                    dialog->reject();return;
                }
                note("预装方案目录与筛选 "+dialog->selectedNameFilter());
            }
            dialog->setDirectory(QFileInfo(path).absolutePath());
            dialog->selectFile(QFileInfo(path).fileName());
            if(auto* entry=dialog->findChild<QLineEdit*>("fileNameEdit"))entry->setText(QFileInfo(path).fileName());
            QMetaObject::invokeMethod(dialog,"accept",Qt::DirectConnection);
            accepted=!dialog->isVisible();
            if(accepted)provide.stop();
        });
        provide.start(130);
        const bool clicked=tap(button);
        provide.stop();ui.wait(120);
        return clicked&&accepted&&QFileInfo(path).size()>0;
    };
    const QDir samples(qEnvironmentVariable("MX_AIRCRAFT_CASES",QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../docs/examples/aircraft")));
    if(!qEnvironmentVariableIsSet("MX_AIRCRAFT_CASES") &&
       (exampleDirectory().isEmpty()||QDir(exampleDirectory())!=QDir(samples.canonicalPath())))return fail("找不到预装算例。");
    auto rigCheck=[&]() {
        const auto files=samples.entryList({"*.motion.json"},QDir::Files);
        if(files.size()!=1)return fail("三维落震文件缺失。");
        auto* hub=MotionPanelHub::instance();
        hub->uneditAll(true);
        MechMainWindow::mViewTreeFunction::newViewportModel();
        if(auto* browser=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree())browser->addModelBrowserTree();
        ui.wait(180);
        const QString path=samples.absoluteFilePath(files.first());
        note("导入 "+path);
        hub->importMotionJsonInteractive(path);
        ui.wait(400);
        QElapsedTimer clock;clock.start();
        while(clock.elapsed()<30000 && (hub->isImportingMotionJson()||measurementDocument().collection("bodies").size()<4))
            ui.wait(100);
        auto* rig=activeMeasurementModel();
        const auto doc=measurementDocument();
        const auto list=doc.collection("aircraftStruts");
        if(!rig||list.size()!=1||doc.collection("markers").size()!=2||!doc.collection("scalarForces").isEmpty())
            return fail(QString("模型未恢复，支柱 %1 标记点 %2").arg(list.size()).arg(doc.collection("markers").size()));
        note("已读取独立支柱和两个安装点");
        auto* browser=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
        if(!browser||!browser->model())return fail("模型树未加载。");
        auto* treeModel=browser->model();
        const auto index=treeModel->index(0,0);
        const auto items=treeModel->match(index,Qt::DisplayRole,list.first().toObject()["name"].toString(),1,
                                          Qt::MatchExactly|Qt::MatchRecursive);
        if(items.isEmpty())return fail("力元组中未找到支柱。");
        const QModelIndex leaf=items.first();
        if(!leaf.parent().data().toString().contains("力元"))return fail("支柱树节点分组有误。");
        browser->expand(leaf.parent());
        browser->scrollTo(leaf,QAbstractItemView::PositionAtCenter);ui.wait(180);
        if(!ui.doubleTap(browser->viewport(),browser->visualRect(leaf).center())||!combo("mxAirRecord")||
           combo("mxAirRecord")->currentText()!=list.first().toObject()["name"].toString()||!tap("mxAirMountCancel"))
            return fail("模型树双击未定位到对应支柱。");
        note("力元树按名称双击支柱通过");
        fitExerciseGeometry(-.38,1.,-.18);ui.wait(240);
        if(!ui.tap(ui.ribbon("航空","mxAircraftMount")))return fail("安装支柱入口。");
        ui.wait(200);
        auto* panel=ui.visible("mxAirMountPanel");
        auto* lower=combo("mxAirBottom");
        auto* upper=combo("mxAirTop");
        if(!panel||!upper||!lower||lower->currentIndex()==upper->currentIndex())
            return fail("安装点未按名称恢复。");
        trialWindowImage(main).save(out.filePath("mounted.png"));
        const int bottom=lower->currentIndex();
        lower->setCurrentIndex(upper->currentIndex());
        if(!tap("mxAirMountApply")||!ui.visible("mxAirMountStatus")||measurementDocument().collection("aircraftStruts")!=list)
            return fail("同体支柱未拦截。");
        lower->setCurrentIndex(bottom);
        auto* len=qobject_cast<QLineEdit*>(ui.visible("mxAirLength"));
        if(!len||!ui.replaceText(len,"0.5 m")||!tap("mxAirMountOk"))return fail("安装长度。");
        ui.wait(180);
        auto updated=measurementDocument().collection("aircraftStruts").first().toObject();
        if(updated.value("length_mm").toDouble()!=500||ui.visible("mxAirMountPanel"))return fail("安装长度未换算。");
        auto invalid=updated;
        invalid["top"]=157301;
        if(aircraftMountIssue(doc,invalid).isEmpty())return fail("悬空引用未拦截。");
        const int sid=doc.collection("scenarios").first().toObject().value("id").toInt();
        auto& rec=mxMotionRecord(rig);
        NativeMotionInput input;RigidResult result;
        QString why;
        note("准备通用机构");
        if(!prepareBaseNativeMotion(rig,rec,sid,input,why))return fail("准备落震 "+why);
        note("运行通用动力学");
        const auto status=solveNativeMotion(input,result,why);
        if(status!=SolveStatus::Completed||result.frames.size()<100)
            return fail(QString("机构未完成 %1 帧 ").arg(qulonglong(result.frames.size()))+why);
        auto channel=[&](QString name,QString unit)->const ResultChannel*{
            for(auto& c:result.channels)
                if(c.sourceType=="aircraftStruts"&&c.variable==name&&c.unit==unit&&c.values.size()==result.frames.size())
                    return &c;
            return nullptr;
        };
        auto* stroke=channel("压缩行程","mm");auto* force=channel("支柱轴力","N");auto* pressure=channel("气室绝压","MPa");
        if(!stroke||!force||!pressure)return fail("支柱通道或单位缺失。");
        const ResultChannel* ground=nullptr;
        for(const auto& c:result.channels)
            if(c.sourceType=="contacts"&&c.variable=="NormalForce"&&c.unit=="N")ground=&c;
        if(!ground||ground->values.size()!=result.frames.size())return fail("接地力通道或单位缺失。");
        const auto& normal=ground->values;
        auto touch=std::find_if(normal.begin(),normal.end(),[](double x){return x>1.e-3;});
        auto load=std::max_element(normal.begin(),normal.end());
        if(touch==normal.end()||load==normal.end())return fail("机轮没有接地。");
        const double firstContact=result.frames[touch-normal.begin()].seconds;
        note(QString("首次接地 %1 s，轮地法向力峰值 %2 N，峰值时刻 %3 s").arg(firstContact)
                .arg(*load,0,'g',11).arg(result.frames[load-normal.begin()].seconds));
        if(firstContact<.008||firstContact>.013||*load<10000||*load>30000 ||
           *std::min_element(normal.begin(),normal.end())< -1e-8)return fail("机轮接地时刻或反力方向。");
        for(std::size_t i=0;i<result.frames.size();++i) {
            if(!std::isfinite(stroke->values[i])||!std::isfinite(force->values[i])||
               !std::isfinite(pressure->values[i])||pressure->values[i]<=0||!std::isfinite(normal[i])||
               std::abs(result.frames[i].seconds-.001*i)>1.e-7)return fail("落震采样时刻或物理量异常。");
        }
        Plan params;
        if(!Plan::read(updated.value("settings").toObject(),params,why))return fail(why);
        const auto value=motion::aircraft::strut(params.p,0,0,0,params.p.precharge_Pa);
        const auto peak=std::max_element(stroke->values.begin(),stroke->values.end());
        const auto peakLoad=*std::max_element(force->values.begin(),force->values.end());
        note(QString("首帧 %1 mm %2 N %3 MPa，最大行程 %4 mm 轴力 %5 N，%6 帧至 %7 s")
            .arg(stroke->values[0],0,'g',12).arg(force->values[0],0,'g',12).arg(pressure->values[0],0,'g',12)
            .arg(*peak,0,'g',12).arg(peakLoad,0,'g',12).arg(qulonglong(result.frames.size())).arg(result.frames.back().seconds));
        if(std::abs(stroke->values.front())>1.e-4||std::abs(force->values.front()-value.axial_N)>.0005*value.axial_N||
           std::abs(pressure->values.front()*1e6/value.pressure_Pa-1)>.0005||*peak<190||*peak>=params.p.maxStroke_m*1000||peakLoad<=value.axial_N)
            return fail("三维机构支柱力或行程不匹配。");
        syncSolvedResultToScenario(rig,rec,sid,input,result);
        seekTrialFrame(sid,int(peak-stroke->values.begin()),-1);
        ui.wait(220);
        trialWindowImage(main).save(out.filePath("mounted-peak.png"));
        QFile outData(out.filePath("mount.csv"));
        if(!outData.open(QFile::WriteOnly|QFile::Truncate))return fail("无法保存三维支柱测试数据。");
        QTextStream stream(&outData);stream.setRealNumberPrecision(15);
        stream<<"time_s,stroke_mm,axial_N,absolute_MPa,normal_N\n";
        for(std::size_t i=0;i<result.frames.size();++i)
            stream<<result.frames[i].seconds<<","<<stroke->values[i]<<","<<force->values[i]<<","<<pressure->values[i]<<","<<normal[i]<<"\n";
        auto curveCount=[] {
            int count=0;
            const auto scene=measurementDocument().collection("scenarios").first().toObject();
            for(auto row:scene.value("curveRequests").toArray()) {
                const auto curve=row.toObject();
                if(curve["sourceType"].toString().compare("aircraftStruts",Qt::CaseInsensitive)==0 ||
                   curve["nativeSource"].toString()=="aircraftStruts" || curve["sourceType"].toString()=="AircraftStrut")++count;
            }
            return count;
        };
        if(curveCount()!=3)return fail("加载三维工程时丢失支柱曲线。");
        if(!ui.tap(ui.ribbon("航空","mxAircraftMount"))||!tap("mxAirRemove"))return fail("删除支柱。");
        ui.wait(220);
        if(!measurementDocument().collection("aircraftStruts").isEmpty()||curveCount()!=0||!undoTrialEdit(rig)||curveCount()!=3||
           measurementDocument().collection("aircraftStruts").size()!=1)return fail("删除和撤销未恢复。");
        note("PASS 通用机构安装与求解");
        return true;
    };
    if(qEnvironmentVariableIsSet("MX_AIRCRAFT_RIG_ONLY"))return rigCheck();
    // 按面板原样回填量名与数值，并核对不同输入单位的物理等价性。
    const Parameters defaults;
    int units=0,unreadable=0;
    for(const auto& f:fields()) {
        if(!choices(f).isEmpty() || !*f.unit)continue;
        const auto u=display(f.key,f.unit);
        const auto entry=parameterText(f,defaults);
        double read=0;QString why;
        const double expected=(defaults.*(f.member))*u.multiplier;
        if(!parsePhysicalValue(entry,u.symbol,read,why) || std::abs(read-expected)>1e-9*std::max(1.,std::abs(expected))) {
            note("单位回读失败 "+entry+" "+u.symbol+" "+why);
            ++unreadable;
        }
        ++units;
    }
    if(unreadable)return fail("显示单位不能原样输入。");
    note(QString("可带单位回填 %1 项").arg(units));
    for(const auto& item:std::initializer_list<std::tuple<QString,QString,double>>{
            {"2000 mm/s","m/s",2.},{"3000 kPa","MPa",3.},{"0.006 m^3","L",6.},
            {"120 cm^2","mm^2",12000.},{"140000 N*mm*s/rad","N*m*s/rad",140.},
            {"0.15 kg*m^2","kg*m^2",.15},{"45 deg","rad",.7853981633974483}}) {
        double value=0;QString why;
        if(!parsePhysicalValue(std::get<0>(item),std::get<1>(item),value,why)||std::abs(value-std::get<2>(item))>1.e-7)
            return fail("单位换算 "+std::get<0>(item)+" "+why);
    }
    if(qEnvironmentVariableIsSet("MX_AIRCRAFT_UNITS_ONLY"))return true;
    int examples=0;
    for(const auto& path:samples.entryList({"*.aircraft.json"},QDir::Files,QDir::Name)) {
        Plan p;QString error;
        if(!loadPlan(samples.absoluteFilePath(path),p,error))return fail(path+" "+error);
        auto data=motion::aircraft::solve(p.study,p.p);
        const bool halted=path.startsWith("11 ");
        if(data.rows.empty()||data.complete==halted||(halted&&data.issue.key!="timeout_s"))return fail(path+" "+text(data.issue.message));
        note("样例 "+path+" "+QString::number(qulonglong(data.rows.size()))+" rows");
        if(!saveCsv(out.filePath("case-"+path.left(2)+".csv"),Run{p,data},error))return fail(error);
        ++examples;
    }
    if(examples!=11)return fail("航空方案数量未匹配。");
    auto* model=activeMeasurementModel();
    if(!model)return fail("未建立工程。");
    auto& store=MotionModelStore::instance();
    auto initial=measurementDocument().root.value("aircraft");
    if(!initial.isUndefined())return fail("旧工程出现航空数据。");
    note("入口巡检");
    struct Route {const char* key;const char* study;const char* group;};
    const Route routes[]={{"Layout","trim","支承布置"},{"Sequence","extend","收放顺序"},
        {"Latches","retract","上锁与下锁"},{"Emergency","emergency","应急放下"},{"Steering","taxi","转向与制动"},
        {"Trim","trim","机体"},{"Tire","tire","单轮条件"},{"Landing","landing","接地姿态"},{"Taxi","taxi","滑行条件"},
        {"Shimmy","shimmy","速度扫描"},{"Strut","drop","油气支柱"},{"Door","doors","舱门"},
        {"DoorSequence","doors","开关门顺序"},{"Interlock","extend","收放顺序"},{"Seal","doors","密封条"},
        {"Pressure","doors","舱压载荷"},{"Drop","drop","接地条件"}};
    for(const auto& route:routes) {
        if(!action(route.key))return fail(QString("入口不可用 ")+route.key);
        const auto* s=combo("mxAirStudy"),*g=combo("mxAirGroup");
        if(!s||!g||text(studyKey(Study(s->currentData().toInt())))!=route.study||g->currentText()!=route.group)
            return fail(QString("入口未定位 ")+route.key);
        note(QString(route.key)+" "+s->currentText()+" "+g->currentText());
    }
    auto* panel=ui.visible("mxAirPanel");
    if(!panel)return fail("未显示参数栏。");
    const int oldMax=panel->maximumWidth();
    panel->setMaximumWidth(250);ui.wait(180);
    panel->grab().save(out.filePath("panel-narrow.png"));
    for(auto* entry:panel->findChildren<QLineEdit*>())if(entry->isVisible()) {
        const auto point=entry->mapTo(panel,QPoint(0,0));
        if(entry->width()<32||point.x()+entry->width()>panel->width()+1)return fail("窄栏输入裁切 "+entry->objectName());
    }
    note("参数栏实测宽度 "+QString::number(panel->width()));
    panel->setMaximumWidth(oldMax);ui.wait(100);
    trialWindowImage(main).save(out.filePath("panel.png"));
    auto* speed=box("sink_m_s");
    if(!speed||!ui.replaceText(speed,"12 N")||!tap("mxAirRun"))return fail("输入量纲负例。");
    if(!ui.visible("mxAirStatus")||ui.visible("mxAirResults")||speed->text()!="12 N")return fail("量纲错误未阻止计算。");
    panel->grab().save(out.filePath("unit-check.png"));
    if(!ui.replaceText(speed,"2000 mm/s")||!tap("mxAirRun")||!resultCheck("drop"))return fail("落震或速度单位换算。");
    if(!tap("mxAirWork"))return fail("示功图按钮。");
    ui.wait(120);
    if(!combo("mxAirAbscissa")||!combo("mxAirAbscissa")->currentText().contains("行程"))return fail("示功图横轴。");
    ui.visible("mxAirResults")->grab().save(out.filePath("diagram.png"));
    if(!tap("mxAirClose")||!ui.replaceText(speed,"2.25")||!ui.visible("mxAirShow")||ui.visible("mxAirShow")->isEnabled())return fail("过期防护。");
    if(!tap("mxAirRun")||!resultCheck("compare"))return fail("对比复算。");
    auto* compare=qobject_cast<QCheckBox*>(ui.visible("mxAirCompare"));
    if(!compare||!compare->isChecked())return fail("未保留上一次同类试验。");
    const QString csv=out.filePath("drop.csv"),html=out.filePath("drop.html"),json=out.filePath("drop.aircraft.json");
    if(!chooseFile("mxAirCsv",csv)||!chooseFile("mxAirReport",html))return fail("报告和数据文件。");
    QFile stream(csv);
    if(!stream.open(QFile::ReadOnly))return fail("CSV 重开。");
    const auto bytes=stream.readAll();
    if(!bytes.contains("支柱力 (N)")||!bytes.contains("行程 (mm)")||!bytes.contains("计算状态")||bytes.count('\n')!=2002)return fail("CSV 行数或单位。");
    QFile page(html);
    if(!page.open(QFile::ReadOnly))return fail("报告重开。");
    const auto body=page.readAll();
    if(!body.contains("data:image/png;base64,")||!body.contains("2.25 m/s")||!body.contains("变化量")||!body.contains("试验报告")||!body.contains("内部积分步"))return fail("报告图文。");
    if(!tap("mxAirClose")||!chooseFile("mxAirSave",json))return fail("保存方案文件。");
    QString error;
    Plan stored;
    if(!loadPlan(json,stored,error)||stored.p.sink_m_s!=2.25||stored.study!=Study::Drop)return fail("载入方案 "+error);
    if(!ui.replaceText(speed,"1.4")||!chooseFile("mxAirLoad",json)||!box("sink_m_s")||box("sink_m_s")->text()!="2.25")
        return fail("载入原方案。");
    if(!tap("mxAirCancel")||measurementDocument().root.value("aircraft")!=initial)return fail("取消残留。");
    if(!action("Drop")||!chooseFile("mxAirLoad",json)||!tap("mxAirApply"))return fail("应用。");
    const auto applied=measurementDocument().root.value("aircraft").toObject();
    if(applied!=stored.encode())return fail("应用后参数变化。");
    if(!tap("mxAirCancel")||!undoTrialEdit(model)||!measurementDocument().root.value("aircraft").isUndefined()||
       !undoTrialEdit(model,true)||measurementDocument().root.value("aircraft")!=applied)return fail("撤销重做。");
    const int id=model->getModelDataID();
    const auto payload=store.serializeModel(id);
    if(payload.isEmpty())return fail("独立航空工程未保存。");
    MechMainWindow::mViewTreeFunction::newViewportModel();
    auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
    if(tree)tree->addModelBrowserTree();
    ui.wait(180);
    auto* next=activeMeasurementModel();
    if(!next||next==model||!measurementDocument().root.value("aircraft").isUndefined())return fail("跨工程隔离。");
    store.deserializeModel(next->getModelDataID(),payload);
    if(measurementDocument().root.value("aircraft")!=applied||!action("Report")||!resultCheck("reopened"))
        return fail("工程重开和报告入口。");
    if(!tap("mxAirClose"))return fail("关闭结果。");
    for(auto key:{"Trim","Tire","Landing","Taxi","Shimmy","Sequence","Latches","Emergency","Door"}) {
        if(!action(key)||!tap("mxAirRun")||!resultCheck(key)||!tap("mxAirClose"))
            return fail(QString("试验计算 ")+key);
    }
    if(!action("DoorSequence")||!combo("mxAir_doorOrder"))return fail("门序选项。");
    ui.key(combo("mxAir_doorOrder"),Qt::Key_End);
    if(combo("mxAir_doorOrder")->currentText()!="先关后开"||!tap("mxAirRun")||!resultCheck("reverse"))
        return fail("先关后开。");
    if(!chooseFile("mxAirCsv",out.filePath("doors-reverse.csv"))||!tap("mxAirClose"))
        return fail("反向门序数据。");
    if(!action("Sequence")||!box("trigger_rad")||!ui.replaceText(box("trigger_rad"),"95")||!tap("mxAirRun"))return fail("故障工况设置。");
    auto* partial=waitResult();
    if(!partial||!partial->windowTitle().contains("中止"))return fail("门角不足未中止。");
    partial->grab().save(out.filePath("timeout.png"));
    if(!chooseFile("mxAirCsv",out.filePath("timeout.csv"))||!chooseFile("mxAirReport",out.filePath("timeout.html")))
        return fail("门未开到位的有效数据与报告。");
    if(!tap("mxAirClose")||!tap("mxAirCancel"))return fail("退出航空试验。");
    auto bad=stored.encode();bad["version"]=9;
    if(Plan::read(bad,stored,error)||stored.encode()!=applied)return fail("未来版本覆盖。");
    if(savePlan(out.absolutePath(),stored,error)||error.isEmpty())return fail("不可写路径。");
    note("PASS 输入错误、重算、CSV、HTML、应用、取消、重开、隔离、事件故障和文件保护");
    if(!rigCheck())return false;
    detail+="19 个入口，10 项试验，工程和方案重开，对比与报告，三维落震。";
    return true;
}
}  // namespace MxMotionExt::Trial
