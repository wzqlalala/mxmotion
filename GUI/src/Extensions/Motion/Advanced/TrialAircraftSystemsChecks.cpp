#pragma execution_character_set("utf-8")
#include "TrialAircraftSystemsRig.h"
#include "TrialPanels.h"
#include "TrialDesktopActions.h"
#include "TrialAssemblyMap.h"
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
#include <QCheckBox>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextStream>
#include <QTableView>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <algorithm>
#include <cmath>

namespace MxMotionExt::Trial {
namespace Fleet {
namespace {
using Test=sys::Test;
using Note=std::function<void(const QString&)>;
QByteArray digest(const QString& file) {
    QFile f(file);QCryptographicHash h(QCryptographicHash::Sha256);
    if(!f.open(QFile::ReadOnly)||!h.addData(&f))return {};
    return h.result().toHex();
}

bool writeExamples(const QDir& out,const Note& note,QString& why) {
    if(!QDir().mkpath(out.path())){why="无法创建示例目录";return false;}
    for(int i=0;i<=int(Test::Strut);++i) {
        Setup a;
        auto kind=Test(i);a.plane=sys::example(kind,kind==Test::Taxi || kind==Test::Drop?6:4);
        if(kind==Test::Static)a.plane.gears[0].style=sys::Style::Tripod;
        if(kind==Test::Taxi)a.plane.modes={{"机身一阶弯曲",5200,7,.05,{-.25,1,1}}};
        if(kind==Test::Drop)a.axes={{"sink_m_s",{1.,1.6}},{"precharge_Pa",{2.8e6,3.2e6}}};
        if(kind==Test::Shimmy)a.axes={{"free_rad",{0,.0015}},{"torsionC_Nms_rad",{80.,240.}}};
        if(kind==Test::Brake)a.axes={{"leftGrip",{.4,.9}}};
        if(kind==Test::Strut) {
            a.plane.strut.hole_m2={{0,.00032},{.08,.0003},{.22,.00026},{.36,.00021}};
            a.axes={{"relief_Pa",{0.,2e6}}};
        }
        const auto file=out.filePath(QString("%1 %2.airsystem.json").arg(i+1,2,10,QChar('0')).arg(text(sys::title(kind))));
        if(!a.save(file,why))return false;
        Setup b;
        if(!b.load(file,why) || b.encode()!=a.encode()){why="方案回读 "+file+" "+why;return false;}
        auto runs=sys::sweep(b.plane,b.axes);
        if(runs.issue || runs.cases.empty()){why=text(runs.issue.message);return false;}
        for(const auto& c:runs.cases)if(!c.data.complete){why=file+" "+text(c.data.issue.message);return false;}
        if(kind==Test::Taxi && !writeTable(out.filePath("安装口振型.csv"),a.plane,Sheet::Modes,why))return false;
        if(kind==Test::Flight && !writeTable(out.filePath("飞行操纵.csv"),a.plane,Sheet::Controls,why))return false;
        if(kind==Test::Strut && !writeTable(out.filePath("计量孔.csv"),a.plane,Sheet::Holes,why))return false;
        note(text(sys::title(kind))+QString(" 方案往返与 %1 次求解").arg(int(runs.cases.size())));
    }
    for(auto style:{sys::Style::Post,sys::Style::Trailing,sys::Style::Tripod})for(int n:{1,2,4,6}) {
        auto sample=sys::layout("主起落架","机身",style,n);
        const QString file=out.filePath(styleTitle(style)+QString(" %1 轮.airgear.json").arg(n));
        sys::Gear loaded;
        if(!saveGear(file,sample,why) || !loadGear(file,loaded,why) || loaded.style!=style ||
           int(loaded.wheels.size())!=n || loaded.wheels.back().at.x_m!=sample.wheels.back().at.x_m)return false;
    }
    Setup sample;
    sample.plane=sys::example(Test::Deck);
    sample.plane.settings.deckApproach=1;sample.plane.settings.deckPhase_rad=1.5707963267948966;
    sample.plane.common.sink_m_s=1.2;sample.plane.common.duration_s=1.;
    sample.plane.name="甲板下沉接地";
    if(!sample.save(out.filePath("14 甲板下沉接地.airsystem.json"),why))return false;
    sys::Assembly ref=sys::example(Test::Strut);
    sample.plane=ref;sample.plane.strut.gas=sys::Gas::Measured;
    sample.plane.name="气弹簧曲线示例";
    for(int i=0;i<=18;++i) {
        double x=ref.common.maxStroke_m*i/18;
        sample.plane.strut.spring_N.push_back({x,sys::evaluate(ref.common,ref.strut,x,0).force.gas_N});
    }
    if(!sample.save(out.filePath("15 气弹簧曲线示例.airsystem.json"),why) ||
       !writeTable(out.filePath("气弹簧参考曲线.csv"),sample.plane,Sheet::Gas,why))return false;
    return true;
}

bool tableChecks(const QDir& out,const Note& note,QString& why) {
    int count=0;
    for(const auto& f:sys::inputs()) {
        if(f.choices) {
            if(labelsFor(f).size()!=f.choices){why="枚举项数量 "+text(f.title);return false;}
            continue;
        }
        const auto u=display(f.key,f.unit);
        const auto value=f.read(sys::Assembly());
        double got=0;
        const auto user=(u.format(value,14)+" "+u.label()).trimmed();
        if(!numberSI(user,f.key,f.unit,got,why) || std::abs(got-value)>1e-9*std::max(1.,std::abs(value))) {
            why=text(f.title)+" "+user+" "+why;return false;
        }
        ++count;
    }
    double x=0;
    if(!numberSI("10 mm","speed","m",x,why)||std::abs(x-.01)>1.e-12||
        !numberSI("0.1 1/deg","clAlpha","1/rad",x,why) || std::abs(x-5.729577951308232)>1e-10 ||
        numberSI("1 1/s","clAlpha","1/rad",x,why) ||
        numberSI("42 N*m","force","N",x,why)) {why="量纲换算或拒绝";return false;}
    note(QString("%1 个连续工程输入回读及错误量纲拒绝").arg(count));
    auto a=sys::example(Test::Brake,6);
    a.modes={{"对称弯曲",5200,7,.05,{-.25,1,1}}};
    a.strut.spring_N={{0,12000},{.12,32000},{.36,61000}};
    a.strut.hole_m2={{0,.00031},{.36,.00024}};
    for(auto sheet:{Sheet::Ports,Sheet::Legs,Sheet::Wheels,Sheet::Modes,Sheet::Controls,Sheet::Gas,Sheet::Holes}) {
        const auto file=out.filePath("readback"+QString::number(int(sheet))+".csv");
        if(!writeTable(file,a,sheet,why,1) || !readTable(file,a,sheet,why,1)){why=file+" "+why;return false;}
    }
    auto invalid=out.filePath("bad-table.csv");
    if(!writeFile(invalid,QString("行程 (N),净力 (N)\n0,21000\n360,51000\n").toUtf8(),why))return false;
    if(readTable(invalid,a,Sheet::Gas,why)||a.strut.spring_N.size()!=3){why="特性表非法量纲覆盖原件";return false;}
    Setup plan;plan.plane=a;
    auto saved=plan.encode(),unknown=saved;
    unknown["unsupported"]=true;
    if(Setup::read(unknown,plan,why) || plan.encode()!=saved){why="不兼容方案覆盖";return false;}
    note("七类表格往返、未知字段及错误单位保护");
    TrialSet set;
    set.setup.plane=sys::example(Test::Drop);
    set.setup.plane.common.duration_s=.25;
    set.setup.axes={{"sink_m_s",{1.,1.6}},{"precharge_Pa",{2.8e6,3.2e6}}};
    set.batch=sys::sweep(set.setup.plane,set.setup.axes);
    if(set.batch.cases.size()!=4 || !exportBatch(out.filePath("batch"),set,why))return false;
    if(exportBatch(out.filePath("batch"),set,why)){why="批次覆盖已存在文件夹";return false;}
    int i=0;
    for(auto& c:set.batch.cases) {
        QDir dir(out.filePath(QString("batch/工况%1").arg(++i,2,10,QChar('0'))));
        Setup one;if(!one.load(dir.filePath("输入.airsystem.json"),why))return false;
        if(sys::run(one.plane).rows!=c.data.rows){why="复算差异";return false;}
        QFile f(dir.filePath("采样.csv"));
        if(!f.open(QFile::ReadOnly)){why="输出缺失";return false;}
        const auto title=QString::fromUtf8(f.readLine());
        if(!title.contains("时间 (s)") || !title.contains("支柱行程 (mm)") || !title.contains("法向力 (N)")) {
            why="采样列头";return false;
        }
        int n=0;
        while(!f.atEnd()) {
            auto cells=f.readLine().trimmed().split(',');
            if(cells.size()!=int(c.data.columns.size()) || n>=int(c.data.rows.size())){why="列数不一致";return false;}
            for(int j=0;j<cells.size();++j) {
                auto& col=c.data.columns[size_t(j)];
                bool ok=false;
                const double read=cells[j].toDouble(&ok)/display(col.key,col.unit).multiplier;
                const double expected=c.data.rows[size_t(n)][size_t(j)];
                if(!ok || std::abs(read-expected)>1e-10*std::max(1.,std::abs(expected))){why="导出值不一致 "+text(col.title);return false;}
            }
            ++n;
        }
        if(n!=int(c.data.rows.size())){why="采样数不一致";return false;}
    }
    set.setup.axes.back().valuesSI[0]=0;
    set.batch=sys::sweep(set.setup.plane,set.setup.axes);
    if(set.batch.cases[0].data.complete || !set.batch.cases.back().data.complete ||
       !exportBatch(out.filePath("partial"),set,why))return false;
    note("两参数四工况全部采样重读、单算一致、失败点与已存在目录保护");
    why.clear();return true;
}

bool testDiagrams(QWidget* main,DesktopActions& ui,const QDir& out,const Note& note,QString& why) {
    const auto original=measurementDocument().root;
    auto show=[&](QWidget* w) {
        if(!w)return false;
        for(auto* p=w->parentWidget();p;p=p->parentWidget())
            if(auto* sc=qobject_cast<QScrollArea*>(p))sc->ensureWidgetVisible(w,5,8);
        ui.wait(135);return w->isVisible() && !w->visibleRegion().isEmpty();
    };
    auto press=[&](const QString& key) {
        auto* w=ui.visible(key);if(!w || !w->isEnabled() || !show(w))return false;
        auto ok=ui.tap(w);ui.wait(130);return ok;
    };
    auto choose=[&](QComboBox* box,QString data) {
        if(!box || !show(box) || box->findData(data)<0)return false;
        box->setCurrentIndex(box->findData(data));ui.wait(175);
        return box->currentData().toString()==data;
    };
    auto capture=[&](QWidget* panel,QWidget* diagram,QString name) {
        if(!show(diagram) || !panel || !diagram->isVisible() || diagram->width()<146 || diagram->height()<100)return false;
        note(QString("%1 栏宽 %2 图幅 %3 × %4").arg(name).arg(panel->width()).arg(diagram->width()).arg(diagram->height()));
        if(!diagram->grab().save(out.filePath(name+"-drawing.png")))return false;
        if(!panel->grab().save(out.filePath(name+"-panel.png")))return false;
        return trialWindowImage(main).save(out.filePath(name+".png"));
    };
    auto pinned=[&](QWidget* panel,QWidget* drawing,const QString& key) {
        auto* area=panel->findChild<QScrollArea*>("mxVehicleInputs");
        if(!area || !drawing)return false;
        auto* bar=area->verticalScrollBar();
        auto xy=drawing->mapToGlobal(QPoint());
        bar->setValue(bar->maximum());ui.wait(125);
        for(auto button:{"mxVehicleOk","mxVehicleCancel"}) {
            auto* b=ui.visible(button);
            if(!b || !b->visibleRegion().contains(b->rect().center()))return false;
        }
        if(drawing->mapToGlobal(QPoint())!=xy || !drawing->visibleRegion().contains(drawing->rect().center()))return false;
        if(!panel->grab().save(out.filePath(key+"-scroll.png")))return false;
        bar->setValue(0);ui.wait(120);return true;
    };
    auto change=[&](QLineEdit* e,QString value) {
        if(!show(e) || !ui.replaceText(e,value))return false;
        ui.wait(150);return true;
    };
    auto action=[&](const QString& title) {
        auto* b=ui.ribbon("车辆",title);if(!b || !ui.tap(b))return false;
        ui.wait(470);return ui.visible("mxVehicleProperties")!=nullptr;
    };
    if(!action("轮胎模型")){why="未打开轮胎";return false;}
    auto* panel=ui.visible("mxVehicleProperties");
    auto* type=panel->findChild<QComboBox*>("mxTireModelType");
    auto* tire=panel->findChild<QWidget*>("mxTireDiagram");
    auto* radius=panel->findChild<QLineEdit*>("mxTire_unloadedRadiusMm");
    if(!type || !radius || !capture(panel,tire,"tire")){why="轮胎参数栏";return false;}
    auto baseline=tire->grab().toImage();
    if(!choose(type,"Combined") || !capture(panel,tire,"combined") || baseline==tire->grab().toImage()){
        why="未切换联合滑移";return false;
    }
    if(!pinned(panel,tire,"combined")){why="滚动后轮胎示意或操作不可见";return false;}
    QToolButton* flip=nullptr;
    for(auto* b:panel->findChildren<QToolButton*>())if(b->toolTip()=="反向" && b->isVisible()){flip=b;break;}
    const auto direction=tire->grab().toImage();
    if(!flip || !show(flip) || !ui.tap(flip)){why="自转轴反向按钮";return false;}
    ui.wait(220);
    if(tire->grab().toImage()==direction || !capture(panel,tire,"reverse-axis") ||
       !show(flip) || !ui.tap(flip)){why="反转自转轴未更新图示";return false;}
    ui.wait(220);
    if(tire->grab().toImage()!=direction){why="恢复自转轴方向";return false;}
    if(!change(radius,"0.3 m") || !capture(panel,tire,"clearance") || tire->grab().toImage()==baseline){
        why="改变自由半径或换算";return false;
    }
    if(!change(radius,"2 N") || !capture(panel,tire,"tire-invalid") ||
       !tire->accessibleName().contains("检查")){why="无效单位未去除载荷";return false;}
    if(!press("mxVehicleCancel")){why="取消轮胎";return false;}
    if(!action("道面模型")){why="未打开道面";return false;}
    panel=ui.visible("mxVehicleProperties");type=panel->findChild<QComboBox*>("mxRoadType");
    auto* road=panel->findChild<QWidget*>("mxRoadDiagram");
    auto* profile=panel->findChild<QWidget*>("mxRoadProfileChart");
    auto* button=panel->findChild<QPushButton*>("mxRoadCsv");
    auto* save=panel->findChild<QPushButton*>("mxRoadSave");
    auto* input=panel->findChild<QLineEdit*>("mxRoadHeight");
    if(!road || !profile || !button || !save || !input){why="道面组件";return false;}
    auto read=[&](bool grid) {
        const auto file=out.absoluteFilePath(grid?"surface.csv":"profile.csv");
        QByteArray values;
        if(grid) {
            values="x_mm,y_mm,z_mm\n";
            for(int j=-4;j<=4;++j)for(int i=-20;i<=20;++i)
                values+=QByteArray::number(i*50)+","+QByteArray::number(j*75)+","+
                    QByteArray::number(15*std::sin(i*.3)+j*(1+std::cos(i*.13)))+"\n";
        } else values="station_mm,height_mm\n-100,0\n0,0\n150,15\n280,18\n360,0\n410,-11\n520,0\n730,5\n900,0\n";
        if(!writeFile(file,values,why) || !show(button))return false;
        QTimer timer;bool accepted=false;
        QObject::connect(&timer,&QTimer::timeout,[&]{
            auto* box=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(!box)return;
            box->setDirectory(out.absolutePath());box->selectFile(file);
            if(auto* edit=box->findChild<QLineEdit*>("fileNameEdit"))edit->setText(file);
            QMetaObject::invokeMethod(box,"accept",Qt::DirectConnection);accepted=!box->isVisible();
            if(accepted)timer.stop();
        });
        const bool old=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,true);
        timer.start(180);
        bool ok=ui.tap(button);timer.stop();QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,old);
        ui.wait(250);return ok && accepted;
    };
    QVector<QImage> pictures;
    for(QString mode:{"Plane","Incline","Sine","Bump","Profile","Grid"}) {
        if(!choose(type,mode)){why="选择道面 "+mode;return false;}
        if(mode=="Sine") {
            if(!change(input,"2 N") || save->isEnabled() || !capture(panel,road,"bad-road") ||
               !change(input,"1.8 cm") || !save->isEnabled()){why="道面错误单位或恢复";return false;}
        }
        if(mode=="Profile" || mode=="Grid") {
            if(save->isEnabled() || !capture(panel,road,"empty-"+mode) ||
                !read(mode=="Grid")) {why="导入高程 "+mode+" "+why;return false;}
        }
        if(!save->isEnabled() || !capture(panel,road,"road-"+mode) || !show(profile)){
            why="示意或剖面 "+mode;return false;
        }
        if(mode=="Bump" && !pinned(panel,road,"road-Bump")){why="滚动后道面示意或操作不可见";return false;}
        auto frame=road->grab().toImage();
        if(pictures.contains(frame)){why="不同道面未切换";return false;}
        pictures<<frame;
        if(mode=="Grid" && (!ui.tap(profile) || !profile->grab().save(out.filePath("road-section.png")))){
            why="纵向剖面读数";return false;
        }
    }
    if(!press("mxVehicleCancel") || measurementDocument().root.value("pluginExtensions")!=original.value("pluginExtensions")){
        why="取消道面写入工程";return false;
    }
    auto* b=ui.ribbon("航空","mxAircraftTaxi");
    if(!b || !ui.tap(b)){why="航空滑行入口";return false;}
    ui.wait(300);
    auto* group=qobject_cast<QComboBox*>(ui.visible("mxAirGroup"));
    if(!group){why="航空试验参数组";return false;}
    for(const QString& name:{QString("轮胎"),QString("道面")}) {
        group->setCurrentText(name);ui.wait(250);
        QString id=name=="轮胎"?"Tire":"Road";
        if(!capture(ui.visible("mxAirPanel"),ui.visible("mxAir"+id+"Diagram"),"classic-"+id)){
            why="航空试验 "+name;return false;
        }
        auto* scroll=qobject_cast<QScrollArea*>(ui.visible("mxAirInputs"));
        if(!scroll){why="航空试验输入滚动区";return false;}
        const auto* diagram=ui.visible("mxAir"+id+"Diagram");
        const auto before=diagram->mapToGlobal(QPoint());
        auto* bar=scroll->verticalScrollBar();
        bar->setValue(bar->maximum());ui.wait(135);
        for(auto key:{"mxAirRun","mxAirApply","mxAirCancel"}) {
            auto* b=ui.visible(key);
            if(!b || !b->visibleRegion().contains(b->rect().center()) ||
                diagram->mapToGlobal(QPoint())!=before || !diagram->visibleRegion().contains(diagram->rect().center())){
                why="滚动后图示或操作区不可见 "+name;return false;
            }
        }
        trialWindowImage(main).save(out.filePath("classic-"+id+"-scroll.png"));
        bar->setValue(0);ui.wait(100);
    }
    if(!press("mxAirCancel")){why="关闭原航空试验";return false;}
    note("PASS 两种轮胎、六种道面、采样、单位、取消和航空试验");
    return true;
}

bool testRig(QWidget* main,DesktopActions& ui,const QDir& out,const QString& path,const Note& note,QString& why) {
    auto* hub=MotionPanelHub::instance();
    NativeMotionDocument source;
    if(!readNativeMotionDocument(path,source,why))return false;
    const auto step=QFileInfo(path).dir().absoluteFilePath(source.root["geometryExchange"].toObject()["stepFile"].toString());
    const auto a=digest(path),b=digest(step);
    if(a.isEmpty()||b.isEmpty()){why="装配源缺失";return false;}
    auto import=[&](const QString& file,int count,bool fromPanel=false) {
        if(fromPanel) {
            if(!ui.tap(ui.visible("mxRigOpen"))){why="打开副本按钮不可用";return false;}
        } else {
            hub->uneditAll(true);MechMainWindow::mViewTreeFunction::newViewportModel();
            auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();if(tree)tree->addModelBrowserTree();
            ui.wait(160);hub->importMotionJsonInteractive(file);
        }
        QElapsedTimer t;t.start();ui.wait(350);
        while(t.elapsed()<240000 && (hub->isImportingMotionJson()||measurementDocument().collection("bodies").size()!=count))ui.wait(120);
        ui.wait(280);auto* model=activeMeasurementModel();
        if(!model || measurementDocument().collection("bodies").size()!=count) {why="打开运动工程失败 "+file;return false;}
        return true;
    };
    note("原 STEP "+QString::fromLatin1(b)+"\n原方案 "+QString::fromLatin1(a));
    auto list=candidates(source);
    note(QString("原文件，候选连接 %1").arg(list.size()));
    if(list.isEmpty() || list.front().axles.size()!=6){why="原工程六轮识别失败";return false;}
    if(!import(path,source.collection("bodies").size()))return false;
    const auto model=activeMeasurementModel();
    auto& rec=mxMotionRecord(model);
    syncRecordToDocument(model,rec);
    auto doc=rec.extDoc;
    list=candidates(doc);
    if(list.isEmpty() || list.front().axles.size()!=6){why="工作台六轮识别失败";return false;}
    note(QString("已打开原工程，连接 %1，固定轮 %2，驱动 %3").arg(list.front().caption).arg(list.front().fixed).arg(list.front().driveCount));
    auto* button=ui.ribbon("航空","mxAircraftRig");
    if(!button || !ui.tap(button)){why="三维入口";return false;}
    ui.wait(260);
    auto* window=ui.visible("mxFleetRig");
    auto* table=qobject_cast<QTableWidget*>(ui.visible("mxFleetAxles"));
    auto* agree=qobject_cast<QCheckBox*>(ui.visible("mxRigConfirm"));
    if(!window || !table || !agree || table->rowCount()<6 || agree->isChecked()) {why="预检界面";return false;}
    int checked=0;for(int j=0;j<table->rowCount();++j)if(table->item(j,0)->checkState()==Qt::Checked)++checked;
    if(checked!=6 || !ui.tap(ui.visible("mxRigBuild"))) {why="机轮选择或冲突检查";return false;}
    if(!ui.visible("mxRigStatus") || !ui.tap(agree) || !agree->isChecked()){why="未确认替换边界时应拦截";return false;}
    ui.wait(110);
    window->grab().save(out.filePath("rig-settings.png"));
    Rig r;r.connection=list.front();r.strut=sys::example(Test::Drop).strut;
    if(verifyRig(doc,r,why)) {why="未确认边界";return false;}
    r.replaceLoads=true;
    Rig invalid=r;invalid.connection.axles[1]=r.connection.axles[0];
    if(verifyRig(doc,invalid,why)){why="重复轮轴未拒绝";return false;}
    invalid=r;invalid.upper_kg=-1;
    if(verifyRig(doc,invalid,why)){why="质量未拦截";return false;}
    invalid=r;invalid.connection.beam=-1;
    if(verifyRig(doc,invalid,why)){why="轮架断接未拦截";return false;}
    if(!verifyRig(doc,r,why))return false;
    Built built;
    const bool before=canUndoTrialEdit(model);
    if(qEnvironmentVariableIsSet("MX_FLEET_RIG_UI")) {
        auto* build=ui.visible("mxRigBuild");
        QTimer respond;bool accepted=false;
        QObject::connect(&respond,&QTimer::timeout,[&]{
            auto* box=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(!box)return;
            box->setDirectory(out.absolutePath());box->selectFile(out.absolutePath());
            if(auto* edit=box->findChild<QLineEdit*>("fileNameEdit"))edit->setText(out.absolutePath());
            QMetaObject::invokeMethod(box,"accept",Qt::DirectConnection);accepted=!box->isVisible();
            if(accepted)respond.stop();
        });
        respond.start(150);const bool clicked=ui.tap(build);respond.stop();
        if(!clicked || !accepted){why="选择台架存放位置";return false;}
        QElapsedTimer clock;clock.start();
        while(clock.elapsed()<260000 && !build->isEnabled())ui.wait(200);
        auto* label=qobject_cast<QLabel*>(ui.visible("mxRigStatus"));
        if(label)note(label->text());
        if(!ui.visible("mxRigOpen") || !ui.visible("mxRigOpen")->isEnabled()){why="界面副本生成失败";return false;}
        built.path=out.absoluteFilePath("三维落震台/落震台.motion.json");
        for(int row=0;row<table->rowCount();++row)if(table->item(row,3))built.radius_mm<<table->item(row,3)->text().toDouble();
        window->grab().save(out.filePath("rig-written.png"));
    } else if(!buildRig(doc,step,r,out.absoluteFilePath("三维落震台"),built,why))return false;
    const bool viaPanel=qEnvironmentVariableIsSet("MX_FLEET_RIG_UI");
    if(!viaPanel && !ui.tap(ui.visible("mxRigClose"))) {why="关闭台架编辑";return false;}
    ui.wait(200);
    const auto current=measurementDocument();
    if(activeMeasurementModel()!=model || current.root["motionData"]!=doc.root["motionData"] ||
        current.bodyPartBindings!=doc.bodyPartBindings || canUndoTrialEdit(model)!=before)
        {why="原模型、几何绑定或撤销历史发生变化";return false;}
    if(built.radius_mm.size()!=6 || !QFileInfo(built.path).isFile()){why="轮径或配套文件缺失";return false;}
    for(auto x:built.radius_mm)if(std::abs(x-built.radius_mm.front())>.05){why="轮径校核";return false;}
    const bool airbus=source.collection("bodies").size()==33;
    if(airbus && std::abs(built.radius_mm.front()-721.16435)>.005){why="六轮实测尺寸";return false;}
    NativeMotionDocument saved;
    if(!readNativeMotionDocument(built.path,saved,why))return false;
    note(QString("实测机轮半径 %1 mm，实体 %2").arg(built.radius_mm.front(),0,'f',5)
                                    .arg(saved.root["geometryExchange"].toObject()["parts"].toArray().size()));
    if(saved.collection("bodies").size()!=10 || saved.collection("contacts").size()!=6 ||
       saved.collection("joints").size()!=9 || !saved.collection("drives").isEmpty() || saved.collection("aircraftStruts").size()!=1)
        {why="三维台架输出结构不一致";return false;}
    if(airbus && saved.root["geometryExchange"].toObject()["parts"].toArray().size()!=17){why="真实机轮几何丢失";return false;}
    auto attempt=built;
    if(buildRig(doc,step,r,QFileInfo(built.path).absolutePath(),attempt,why)) {why="同名目录覆盖";return false;}
    why.clear();
    double reference=0;
    for(int repeat=0;repeat<2;++repeat) {
        auto dest=built.path;
        if(repeat) {
            if(!out.mkdir("搬移后")){why="回读目录";return false;}
            dest=out.absoluteFilePath("搬移后/落震台.motion.json");
            if(!QFile::copy(built.path,dest) ||
               !QFile::copy(QFileInfo(built.path).dir().absoluteFilePath("落震台.step"),out.absoluteFilePath("搬移后/落震台.step"))) {
                why="无法复制到独立文件夹";return false;
            }
        }
        if(!import(dest,10,!repeat && viaPanel))return false;
        if(!repeat)trialWindowImage(main).save(out.filePath("rig-initial.png"));
        auto* rig=activeMeasurementModel();
        auto& loaded=mxMotionRecord(rig);syncRecordToDocument(rig,loaded);
        auto rigDoc=loaded.extDoc;
        for(int id=5;id<=10;++id)if(rigDoc.bodyPartBindings.value(id).size()<2){why="轮毂与轮胎未同时加载";return false;}
        const int scenario=rigDoc.collection("scenarios").first().toObject()["id"].toInt(-1);
        NativeMotionInput input;RigidResult result;
        if(!prepareBaseNativeMotion(rig,loaded,scenario,input,why))return false;
        note("求解独立六轮台架 "+dest);
        auto finish=solveNativeMotion(input,result,why);
        if(finish!=SolveStatus::Completed || result.frames.size()<100){why="落震求解 "+why;return false;}
        const ResultChannel *stroke=nullptr,*force=nullptr,*pressure=nullptr,*gas=nullptr,*hyd=nullptr,*friction=nullptr,*stopForce=nullptr;
        QVector<const ResultChannel*> wheels;
        for(const auto& c:result.channels) {
            if(c.values.size()!=result.frames.size())continue;
            if(c.sourceType=="contacts" && c.variable=="NormalForce" && c.unit=="N")wheels<<&c;
            if(c.sourceType!="aircraftStruts")continue;
            if(c.variable=="压缩行程" && c.unit=="mm")stroke=&c;
            if(c.variable=="支柱轴力" && c.unit=="N")force=&c;
            if(c.variable=="气室绝压" && c.unit=="MPa")pressure=&c;
            if(c.variable=="气弹簧")gas=&c;
            if(c.variable=="节流阻尼")hyd=&c;
            if(c.variable=="轴承与密封摩擦")friction=&c;
            if(c.variable=="行程止挡")stopForce=&c;
        }
        if(wheels.size()!=6 || !stroke || !force || !pressure || !gas || !hyd || !friction || !stopForce) {
            why=QString("轮地或支柱分力通道缺失，轮数 %1").arg(wheels.size());return false;
        }
        std::sort(wheels.begin(),wheels.end(),[](auto* x,auto* y){return x->sourceId<y->sourceId;});
        for(int i=0;i<wheels.size();++i)if(wheels[i]->sourceId!=i+1){
            why="轮载与接触对象不一一对应";return false;
        }
        const auto peak=std::max_element(stroke->values.begin(),stroke->values.end());
        note(QString("落震帧 %1，最大压缩 %2 mm，峰压 %3 MPa").arg(int(result.frames.size())).arg(*peak,0,'g',12)
            .arg(*std::max_element(pressure->values.begin(),pressure->values.end()),0,'g',12));
        if(*peak<5 || *peak>r.law.maxStroke_m*1100 || std::abs(stroke->values.front())>.1 ||
           std::abs(pressure->values.front()*1e6-r.law.precharge_Pa)>20){why="支柱行程或初充绝压";return false;}
        if(repeat && std::abs(*peak-reference)>.01) {why="搬移后求解不一致";return false;}
        reference=*peak;
        for(auto* w:wheels) {
            auto p=std::max_element(w->values.begin(),w->values.end());
            if(p==w->values.end() || *p<500 || std::abs(w->values.front())>.1){why="单轮初始间隙或接地力";return false;}
            if(!repeat)note(QString("轮载峰值 %1 N").arg(*p,0,'f',3));
        }
        QFile data(out.filePath(repeat?"reopened.csv":"loads.csv"));
        if(!data.open(QFile::WriteOnly|QFile::Truncate)){why=data.errorString();return false;}
        QTextStream stream(&data);stream.setRealNumberPrecision(15);
        stream<<"time_s,stroke_mm,force_N,absolute_MPa,gas_N,hydraulic_N,friction_N,stop_N";
        for(int j=0;j<wheels.size();++j)stream<<",contact_"<<j+1<<"_N";
        stream<<"\n";
        for(size_t i=0;i<result.frames.size();++i) {
            if(!std::isfinite(force->values[i]) || !std::isfinite(stroke->values[i]) ||
               std::abs(force->values[i]-gas->values[i]-hyd->values[i]-friction->values[i]-stopForce->values[i])>.15 ||
               (i && result.frames[i].seconds<=result.frames[i-1].seconds)) {why="分力平衡或时间轴";return false;}
            stream<<result.frames[i].seconds;
            for(auto* q:{stroke,force,pressure,gas,hyd,friction,stopForce})stream<<","<<q->values[i];
            for(auto* q:wheels)stream<<","<<q->values[i];
            stream<<"\n";
        }
        stream.flush();
        if(stream.status()!=QTextStream::Ok || !data.flush()){why="台架载荷写出失败";return false;}
        data.close();
        if(repeat && digest(out.filePath("loads.csv"))!=digest(out.filePath("reopened.csv"))) {
            why="重开后轮载、时间或分力数据发生变化";return false;
        }
        if(!repeat) {
            syncSolvedResultToScenario(rig,loaded,scenario,input,result);
            seekTrialFrame(scenario,int(peak-stroke->values.begin()),-1);
            ui.wait(400);trialWindowImage(main).save(out.filePath("rig-peak.png"));
        }
    }
    if(a!=digest(path)||b!=digest(step)){why="源文件发生改变";return false;}
    note("PASS 副本重开、复算与源文件保护");return true;
}
} // namespace
} // namespace Fleet

bool checkAircraftSystems(QWidget* main,const QDir& out,QString& detail) {
    namespace S=motion::aircraft::systems;
    DesktopActions ui(main,out,"aircraft-systems",detail);
    QFile log(out.filePath("systems.txt"));
    if(!log.open(QFile::WriteOnly|QFile::Truncate))return false;
    auto note=[&](const QString& value){log.write((value+"\n").toUtf8());log.flush();};
    auto fail=[&](QString issue) {
        for(auto k:{"mxFleetStatus","mxFleetResultStatus","mxRigStatus"})
            if(auto* label=qobject_cast<QLabel*>(ui.visible(k)))issue+=" "+label->text();
        note("失败 "+issue);detail=issue;
        trialWindowImage(main).save(out.filePath("problem.png"));
        for(auto k:{"mxFleetEditor","mxFleetResults","mxFleetRig"})if(auto* w=ui.visible(k))
            w->grab().save(out.filePath(QString(k)+".png"));
        return false;
    };
    QString why;
    const QString rig=qEnvironmentVariable("MX_AIRCRAFT_RIG_FILE");
    if(!rig.isEmpty())return Fleet::testRig(main,ui,out,rig,note,why) || fail(why);
    const bool diagrams=qEnvironmentVariableIsSet("MX_TEST_DIAGRAMS");
    if(diagrams) {
        if(!Fleet::testDiagrams(main,ui,out,note,why))return fail(why);
    } else {
        if(!Fleet::tableChecks(out,note,why))return fail(why);
        if(!Fleet::writeExamples(QDir(out.filePath("systems")),note,why))return fail(why);
    }
    auto path=qEnvironmentVariable("MX_FLEET_CHECK_EXAMPLES");
    if(!path.isEmpty()) {
        QDir samples(path);
        const auto names=samples.entryList({"*.airsystem.json"},QDir::Files,QDir::Name);
        if(names.size()!=15)return fail("交付方案数量不符");
        for(const auto& name:names) {
            Fleet::Setup plan;
            if(!plan.load(samples.filePath(name),why))return fail(name+why);
            auto answer=S::sweep(plan.plane,plan.axes);
            if(answer.cases.empty())return fail("无工况 "+name);
            for(auto& c:answer.cases)if(!c.data.complete)return fail(name+" "+Fleet::text(c.data.issue.message));
        }
        note("交付目录十五个方案复算通过");
    }
    auto* model=activeMeasurementModel();
    if(!model)return fail("无活动工程");
    auto initial=measurementDocument().root.value("aircraftSystem");
    auto tap=[&](const QString& name){
        auto* w=ui.visible(name);if(!w || !w->isEnabled())return false;
        bool pressed=ui.tap(w);ui.wait(110);return pressed;
    };
    auto combo=[&](const QString& key){return qobject_cast<QComboBox*>(ui.visible(key));};
    auto open=[&](QString key) {
        auto* btn=ui.ribbon("航空","mxAircraft"+key);
        if(!btn || btn->icon().pixmap(24).isNull() || !ui.tap(btn))return false;
        ui.wait(240);return ui.visible("mxFleetEditor")!=nullptr;
    };
    auto select=[&](const QString& id) {
        auto* tree=qobject_cast<QTreeWidget*>(ui.visible("mxFleetTree"));
        if(!tree)return false;
        for(QTreeWidgetItemIterator it(tree);*it;++it)if((*it)->data(0,Qt::UserRole).toString()==id) {
            tree->scrollToItem(*it);ui.wait(45);const auto pos=tree->visualItemRect(*it).center();
            if(!ui.tap(tree->viewport(),pos))return false;
            ui.wait(130);
            return tree->currentItem() && tree->currentItem()->data(0,Qt::UserRole).toString()==id;
        }
        return false;
    };
    auto table=[&]{return qobject_cast<QTableWidget*>(ui.visible("mxFleetTable"));};
    auto capture=[&](QString id,const QString& file) {
        ui.wait(150);auto* window=ui.visible(id);return window && window->grab().save(out.filePath(file+".png"));
    };
    auto waitResult=[&] {
        QElapsedTimer timer;timer.start();
        while(timer.elapsed()<30000 && !ui.visible("mxFleetResults"))ui.wait(70);
        ui.wait(200);return ui.visible("mxFleetResults")!=nullptr;
    };
    auto closeView=[&] {
        auto* w=qobject_cast<QDialog*>(ui.visible("mxFleetResults"));if(!w)return false;
        w->close();ui.wait(200);return !ui.visible("mxFleetResults");
    };
    if(!open("System")||!table()||table()->rowCount()!=3)return fail("航空装配入口");
    trialWindowImage(main).save(out.filePath("ribbon.png"));
    if(!capture("mxFleetEditor","ports"))return fail("安装口预览");
    if(!select("轮胎") || !capture("mxFleetEditor","system-tire"))return fail("机轮示意");
    auto* list=combo("mxFleetDiagramWheel");
    if(!list || list->count()<3)return fail("逐轮选择");
    list->setCurrentIndex(2);ui.wait(140);
    if(!select("道面") || !capture("mxFleetEditor","system-road"))return fail("试验道面示意");
    auto* surface=ui.visible("mxFleetDiagram");
    if(!surface)return fail("航空道面联动");
    auto first=surface->grab().toImage();
    for(int i=0;i<table()->rowCount();++i)
        if(table()->item(i,0)->text()=="峰高")table()->item(i,1)->setText("-4 cm");
    ui.wait(190);
    if(surface->grab().toImage()==first || !capture("mxFleetEditor","system-pit"))return fail("凹坑回显");
    if(!tap("mxFleetCancel") || measurementDocument().root.value("aircraftSystem")!=initial)return fail("图示串写");
    note("PASS 航空逐轮与道面示意图，正负高度切换");
    if(diagrams){detail="轮胎与道面示意检查通过";return true;}
    if(!open("System"))return fail("重开装配");
    table()->item(0,0)->setText("左翼");
    if(!tap("mxFleetApply") || measurementDocument().root.value("aircraftSystem")!=initial)return fail("重复安装口未拦截");
    table()->item(0,0)->setText("机头");
    table()->item(0,1)->setText("10 kg");
    if(!tap("mxFleetRun") || ui.visible("mxFleetResults"))return fail("量纲负例未拦截");
    if(!capture("mxFleetEditor","bad-unit"))return fail("量纲截屏");
    table()->item(0,1)->setText("6 m");
    if(!select("wheels"))return fail("机轮页");
    auto* g=combo("mxFleetGear");if(!g)return fail("起落架选择");
    g->setCurrentIndex(1);ui.wait(120);
    auto* wheels=combo("mxFleetWheelCount");if(!wheels)return fail("机轮布置");
    wheels->setCurrentIndex(wheels->findData(6));
    if(!tap("mxFleetArrange") || table()->rowCount()!=6)return fail("六轮重排");
    g->setCurrentIndex(2);ui.wait(100);wheels->setCurrentIndex(wheels->findData(6));
    if(!tap("mxFleetArrange") || !select("legs") || !capture("mxFleetEditor","gear"))return fail("起落架与连接");
    if(!select("wheels") || !capture("mxFleetEditor","wheels"))return fail("轮组");
    if(!select("modes")||!tap("mxFleetAdd")||!tap("mxFleetApply"))return fail("接口振型");
    const auto saved=measurementDocument().root.value("aircraftSystem");
    Fleet::Setup restored;
    if(!Fleet::Setup::read(saved.toObject(),restored,why)||restored.plane.ports[0].at.x_m!=6 ||
       restored.plane.gears[1].wheels.size()!=6 || restored.plane.modes.size()!=1)return fail("应用或单位回写 "+why);
    auto live=measurementDocument();
    if(!writeNativeMotionDocument(out.filePath("system.motion.json"),live,why) ||
       !readNativeMotionDocument(out.filePath("system.motion.json"),live,why) ||
       live.root.value("aircraftSystem")!=saved)return fail("工程持久化 "+why);
    if(!tap("mxFleetCancel") || !undoTrialEdit(model) || measurementDocument().root.value("aircraftSystem")!=initial ||
       !undoTrialEdit(model,true)||measurementDocument().root.value("aircraftSystem")!=saved)return fail("应用撤销和重做");
    note("装配重排、拒绝、应用、撤销、重做与独立读档通过");
    if(!open("Batch"))return fail("批算入口");
    for(int j=0;j<2;++j) {
        auto* box=combo(QString("mxFleetAxis%1").arg(j));
        auto* line=qobject_cast<QLineEdit*>(ui.visible(QString("mxFleetValues%1").arg(j)));
        if(!box||!line)return fail("参数页");
        const int i=box->findData(j==0?"speed_m_s":"roadHeight_m");
        if(i<=0)return fail("参数选项 "+QString::number(j));
        box->setCurrentIndex(i);ui.wait(45);
        if(!ui.replaceText(line,j==0?"12 m/s, 16 m/s":"20 mm, 35 mm"))return fail("参数输入");
    }
    if(!capture("mxFleetEditor","grid") || !tap("mxFleetRun") || !waitResult())return fail("异步批算");
    auto* cases=qobject_cast<QTableWidget*>(ui.visible("mxFleetCases"));
    if(!cases || cases->rowCount()!=4)return fail("组合数量");
    for(int i=0;i<4;++i)if(cases->item(i,1)->text()!="完成")return fail("批算工况中止");
    auto* slider=qobject_cast<QSlider*>(ui.visible("mxFleetFrame"));
    if(!slider || slider->maximum()<10)return fail("结果时间轴");
    slider->setValue(slider->maximum()*45/100);ui.wait(80);
    if(!capture("mxFleetResults","compare"))return fail("批算对比");
    auto* tabs=qobject_cast<QTabWidget*>(ui.visible("mxFleetResultTabs"));
    if(!tabs)return fail("结果页");tabs->setCurrentIndex(1);
    if(!capture("mxFleetResults","metrics"))return fail("指标");
    tabs->setCurrentIndex(3);ui.wait(100);
    auto* samples=qobject_cast<QTableView*>(ui.visible("mxFleetSamples"));
    if(!samples || samples->model()->columnCount()<300 || samples->model()->rowCount()<100)return fail("完整通道表");
    {
        // 从结果页按真实的导出路径写入四组，并回读可独立复算的输入。
        QTimer respond;bool accepted=false;
        QObject::connect(&respond,&QTimer::timeout,[&]{
            auto* box=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(!box)return;
            box->setDirectory(out.absolutePath());box->selectFile(out.absolutePath());
            if(auto* edit=box->findChild<QLineEdit*>("fileNameEdit"))edit->setText(out.absolutePath());
            QMetaObject::invokeMethod(box,"accept",Qt::DirectConnection);accepted=!box->isVisible();
            if(accepted)respond.stop();
        });
        respond.start(150);const bool clicked=tap("mxFleetExport");respond.stop();
        QDir dir(out.filePath("航空试验结果"));
        Fleet::Setup again;
        if(!clicked || !accepted || !dir.exists("试验报告.html") || !dir.exists("指标对比.csv") ||
           !again.load(dir.filePath("批算方案.airsystem.json"),why) || again.axes.size()!=2 ||
           again.axes[0].valuesSI.size()!=2 || again.axes[1].valuesSI.size()!=2 ||
           dir.entryList(QDir::Dirs|QDir::NoDotAndDotDot).size()!=4)return fail("试验报告和整组输入 "+why);
        note("滑行越障整组导出、方案回读通过");
    }
    if(!closeView())return fail("关闭窗口");
    auto* line=qobject_cast<QLineEdit*>(ui.visible("mxFleetValues0"));
    if(!line || !ui.replaceText(line,"13, 16") || !ui.visible("mxFleetSee") || ui.visible("mxFleetSee")->isEnabled())return fail("编辑失效保护");
    if(!tap("mxFleetCancel") || measurementDocument().root.value("aircraftSystem")!=saved)return fail("取消写入了工程");
    note("批算四组、结果叠加、采样与过期保护通过");
    for(auto key:{"Hydraulics","Airframe"}) {
        if(!open(key))return fail("专项入口 "+QString(key));
        if(!tap("mxFleetRun") || !waitResult())return fail("专项求解 "+QString(key));
        auto* control=qobject_cast<QSlider*>(ui.visible("mxFleetFrame"));
        if(!control)return fail("专项播放");
        control->setValue(control->maximum()/2);
        if(!capture("mxFleetResults",key)||!closeView()||!tap("mxFleetCancel"))return fail("专项结果 "+QString(key));
    }
    if(!open("System") || !tap("mxFleetRun") || !tap("mxFleetCancel"))return fail("停止按钮");
    ui.wait(500);
    if(ui.visible("mxFleetResults")||measurementDocument().root.value("aircraftSystem")!=saved)return fail("取消后串写");
    if(ui.visible("mxFleetEditor"))tap("mxFleetCancel");
    note("PASS 入口、批算、液压收放和飞行操纵");
    detail="航空系统检查通过";
    return true;
}
}  // namespace MxMotionExt::Trial
