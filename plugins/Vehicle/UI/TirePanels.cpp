#include "UI/VehiclePanels.h"
#include "UI/TireBench.h"
#include "UI/RoadProfileChart.h"
#include "VehicleSchematic.h"
#include <QTimer>

#include <QCheckBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <memory>

namespace MxVehiclePlugin {
namespace {
using Host=VehicleHost;
using Section=VehicleSection;
using Editor=VehicleNumber;

QPushButton* action(Host* host,QWidget* parent,const QString& name,const QString& text,const QString& hint,bool primary=false) {
    auto* b=new QPushButton(text,parent);
    host->styleActionButton(b,primary);
    b->setAutoDefault(false);b->setObjectName(name);b->setToolTip(hint);
    b->setFixedHeight(host->uiTokens().controlHeight);
    return b;
}
QLabel* note(Section* section,const QString& text={}) {
    auto* label=new QLabel(text,section->widget());
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    section->addRow(label);
    return label;
}
QWidget* pairRow(Host* host,Section* sec,QWidget* a,QWidget* b) {
    auto* row=new QWidget(sec->widget());
    auto* l=new QHBoxLayout(row);
    l->setContentsMargins(0,0,0,0);l->setSpacing(host->uiTokens().baseGap);
    l->addWidget(a,1);l->addWidget(b,1);
    sec->addRow(row);
    return row;
}
QVector3D vec(const QJsonValue& value,QVector3D fallback) {
    auto a=value.toArray();
    if (a.size()!=3) return fallback;
    return {float(a[0].toDouble()),float(a[1].toDouble()),float(a[2].toDouble())};
}
QJsonArray coords(QVector3D v) {return {v.x(),v.y(),v.z()};}

struct Param {const char* key; const char* label;const char* unit;bool advanced;};
const std::vector<Param> fields={
    {"unloadedRadiusMm","自由半径","mm",false},{"verticalStiffnessNmm","垂向刚度","N/mm",false},
    {"verticalDampingNsmm","垂向阻尼","N·s/mm",false},{"frictionScale","摩擦倍率","",false},
    {"regularizationMmS","过渡速度","mm/s",false},{"longitudinalStiffN","滑移刚度","N",true},
    {"corneringStiffNRad","侧偏刚度","N/rad",true},{"camberStiffNRad","外倾刚度","N/rad",true},
    {"trailMm","轮胎拖距","mm",true},{"rollingResistance","滚阻系数","",true},
    {"overturningNmmRad","倾覆刚度","N·mm/rad",true},{"torsionNmmRad","扭转刚度","N·mm/rad",true},
    {"patchRadiusMm","接地半径","mm",true}};
const QMap<QString,QString> overrides={{"verticalCurve","垂向力"},{"sideCurve","侧向力"},{"tractionCurve","纵向力"},{"twistCurve","扭矩"}};
}

void VehiclePanelController::openTireModelPanel(int modelId,const VehicleEntity& initial,bool create) {
    auto* p=m_host->createActionPanel("轮胎模型","mVehicleTirePanel",false,true,true);
    if (!p) return;
    auto draft=std::make_shared<VehicleEntity>(initial);
    auto tracked=std::make_shared<int>(create?-1:initial.id);

    auto* base=p->addFoldSection("模型与道面",true);
    auto* kind=m_host->createCompactCombo(base->widget());
    kind->setObjectName("mxTireModelType");
    kind->addItem("简化轮胎","Linear");kind->addItem("联合滑移","Combined");
    kind->setCurrentIndex(kind->findData(initial.subType));
    auto* road=m_host->createCompactCombo(base->widget());
    road->setObjectName("mxTireRoad");
    road->setToolTip("选择接地道面。默认平面为装配坐标系的 XY 平面。");
    road->addItem("默认平面 · Z = 0",0);
    for (const auto& row:m_store->entities(modelId)) if (row.kind==VehicleEntityKind::RoadProfile)
        road->addItem(row.name+(row.enabled?"":" · 停用"),row.id);
    road->setCurrentIndex(road->findData(initial.params["roadId"].toInt()));
    auto* enabled=new QCheckBox("启用轮胎",base->widget());
    enabled->setChecked(initial.enabled);
    auto* attach=new QCheckBox("参与整机求解",base->widget());
    attach->setObjectName("mxTireAttach");
    attach->setChecked(initial.params["attachToBody"].toBool());
    attach->setToolTip("使用当前车轮运动体的实时位姿和速度计算轮胎接地力。未勾选时只用于单轮试验。");
    base->addRow("模型",kind);base->addRow("道面",road);
    pairRow(m_host,base,enabled,attach);
    const auto size=m_host->uiTokens().controlHeight;
    auto* diagram=new MxVehicleView::Diagram(size,true,p->widget());
    diagram->setObjectName("mxTireDiagram");diagram->setFixedHeight(7*size);
    p->setDiagram(diagram);
    auto* run=action(m_host,base->widget(),"mxTireOpenBench","单轮试验台…","预览当前输入、叠加参考曲线并拟合参数。试验结果可导出。",true);
    base->addRow(run);
    auto* info=note(base);
    info->setObjectName("mxTireStatus");
    auto* mount=p->addFoldSection("安装位置与轴向",true);
    auto* hub=m_host->createBodyPicker(MxPluginSdk::PluginBodyRole::ActionPrimary,"请选择",initial.primaryBodyId,true,mount->widget());
    hub->widget()->setObjectName("mxWheelHub");
    hub->widget()->setToolTip("从列表选择承受接地力和力矩的运动体。");
    auto* center=m_host->createPointPicker("轮心 (mm)","坐标输入",mount->widget());
    center->setCoordinate(initial.hardpointOrigin,false);

    auto* spin=m_host->createDirectionPicker("自转轴",mount->widget());
    auto* steer=m_host->createDirectionPicker("转向参考轴",mount->widget());
    spin->setDirection(initial.axisDir);
    steer->setDirection(vec(initial.params["steeringAxis"],{0,0,1}));
    mount->addRow("轮毂",hub->widget());mount->addRow(center->widget());mount->addRow(spin->widget());mount->addRow(steer->widget());
    auto* mech=p->addFoldSection("垂向与摩擦",true);
    auto* combined=p->addFoldSection("联合滑移与力矩",false);
    QMap<QString,Editor*> edits;
    auto defaults=defaultTireParameters(true);
    for (const auto& f:fields) {
        auto* sec=f.advanced?combined:mech;
        auto* ed=m_host->createNumberEdit(initial.params[f.key].toDouble(defaults[f.key].toDouble()),f.unit,true,sec->widget());
        ed->widget()->setObjectName(QString("mxTire_")+f.key);
        ed->setParameterHint(QString(f.label)+(QString(f.unit).isEmpty()?"":" · "+QString(f.unit)));
        ed->widget()->setToolTip(QString(f.label)+(QString(f.unit).isEmpty()?"（无量纲）":QString(" (%1)").arg(f.unit)));
        sec->addRow(f.label,ed->widget());edits.insert(f.key,ed);
    }
    edits["regularizationMmS"]->setParameterHint("低速区的滑移率分母下限。简化轮胎用此速度平滑纵向摩擦过渡。");
    edits["patchRadiusMm"]->setParameterHint("接触斑的等效力臂，用于限制扭矩与倾覆力矩。");
    auto* source=p->addFoldSection("参数文件与试验曲线",false);
    auto* read=action(m_host,source->widget(),"mxTireImport","导入参数","读取带单位约定的 MxTire/1 JSON 参数，不更改轮毂和道面。");
    auto* write=action(m_host,source->widget(),"mxTireExport","导出参数","导出当前参数和已采用的试验曲线，可作为导入模板。");
    pairRow(m_host,source,read,write);
    auto* sourceInfo=note(source);
    auto* clear=action(m_host,source->widget(),"mxTireClearCurves","恢复参数公式","移除所有已采用的力值曲线，保留试验台中的比较数据。");
    source->addRow(clear);
    // 一轮连续编辑只取最后的状态。试验台、视口拾取和参数文件同样走这里。
    auto updateDiagram=[=]{
        VehicleEntity current=*draft;
        current.hardpointOrigin=center->coordinate();current.axisDir=spin->direction();
        current.params["steeringAxis"]=coords(steer->direction());
        current.subType=kind->currentData().toString();
        if(road->currentIndex()<0){diagram->invalid("请选择接地道面。");return;}
        current.params["roadId"]=road->currentData().toInt();
        for(const auto& f:fields) {
            if(f.advanced && current.subType!="Combined")continue;
            auto* editor=edits[f.key];
            if(!editor->hasAcceptableInput()){diagram->invalid(QString("请检查%1及单位。").arg(f.label));return;}
            current.params[f.key]=editor->value();
        }
        TireFootprint state;QString problem;
        if(!tireFootprint(current,m_store->entities(modelId),state,problem)){
            diagram->invalid(problem);return;
        }
        MxVehicleView::Tire view;
        view.radius=state.radiusMm;view.clearance=state.clearanceMm;view.normalN=state.normalN;
        view.camberDeg=state.camberDeg;view.forward=state.forwardCosine<0?-1:1;
        view.mounted=true;view.detailed=current.subType=="Combined";
        view.detail=QString("外倾角 %1°　法向 (%2, %3, %4)").arg(MxVehicleView::number(view.camberDeg,4),
            MxVehicleView::number(state.normal[0],4),MxVehicleView::number(state.normal[1],4),
            MxVehicleView::number(state.normal[2],4));
        diagram->showTire(std::move(view));
    };
    auto* changed=new QTimer(diagram);changed->setSingleShot(true);changed->setInterval(65);
    QObject::connect(changed,&QTimer::timeout,diagram,updateDiagram);
    for(auto* e:edits)e->onValueChanged([changed](double){changed->start();});
    QObject::connect(road,qOverload<int>(&QComboBox::currentIndexChanged),diagram,[changed]{changed->start();});
    auto refresh=[=] {
        changed->start();
        bool detailed=kind->currentData()=="Combined";
        combined->widget()->setVisible(detailed);
        QStringList labels;
        for (auto it=overrides.begin();it!=overrides.end();++it) {
            const auto n=draft->params.value(it.key()).toArray().size();
            if (n) labels<<QString("%1 %2 点").arg(it.value()).arg(n);
        }
        for (const auto& f:fields) edits[f.key]->setWidgetEnabled(true);
        if (!draft->params.value("verticalCurve").toArray().isEmpty()) edits["verticalStiffnessNmm"]->setWidgetEnabled(false);
        if (!draft->params.value("sideCurve").toArray().isEmpty()) edits["corneringStiffNRad"]->setWidgetEnabled(false);
        if (!draft->params.value("tractionCurve").toArray().isEmpty()) edits["longitudinalStiffN"]->setWidgetEnabled(false);
        if (!draft->params.value("twistCurve").toArray().isEmpty()) edits["torsionNmmRad"]->setWidgetEnabled(false);
        sourceInfo->setText((draft->externalFilePath.isEmpty()?QString():QString("来源 %1\n").arg(draft->externalFilePath))+
            (labels.isEmpty()?"当前使用参数公式。":QString("已采用 %1。").arg(labels.join("、"))));
        sourceInfo->setToolTip(draft->externalFilePath);
        source->setRowVisible(sourceInfo,!labels.isEmpty() || !draft->externalFilePath.isEmpty());
        source->setRowVisible(clear,!labels.isEmpty());
        kind->setToolTip(detailed?"计算纵向力、侧向力、法向力和三个接地点力矩。":"计算法向力与纵向摩擦力。");
        QString text;
        if (kind->currentIndex()<0) text="旧参数没有对应的计算模型，请选择模型并复核参数。";
        if (attach->isChecked() && hub->bodyId(-1)<0) text="请选择轮毂。";
        info->setText(text);base->setRowVisible(info,!text.isEmpty());
    };
    center->setObjectName("mxWheelCenter");spin->setObjectName("mxWheelSpin");steer->setObjectName("mxWheelSteer");
    const auto preview=[=]{
        changed->start();
        m_host->preview(center->coordinate(),spin->direction().normalized(),steer->direction().normalized(),
                        attach->isChecked()?hub->bodyId(-1):-1);
    };
    m_host->repaint=preview;
    hub->onBodyChanged([=](int){preview();refresh();});
    center->onCoordinateChanged([=](QVector3D){preview();});
    spin->onDirectionChanged([=](QVector3D){preview();});
    steer->onDirectionChanged([=](QVector3D){preview();});
    QObject::connect(attach,&QCheckBox::toggled,p->widget(),[=](bool){preview();});
    preview();
    QObject::connect(kind,qOverload<int>(&QComboBox::currentIndexChanged),p->widget(),[=](int){refresh();});
    QObject::connect(attach,&QCheckBox::toggled,p->widget(),[=](bool on){refresh();});
    auto collect=[=](VehicleEntity& row) {
        row=*draft;
        row.name=initial.name;
        row.id=*tracked;row.enabled=enabled->isChecked();row.primaryBodyId=hub->bodyId(-1);row.secondaryBodyId=-1;
        row.hardpointOrigin=center->coordinate();row.axisDir=spin->direction();
        row.subType=kind->currentData().toString();
        row.params["steeringAxis"]=coords(steer->direction());
        row.params["attachToBody"]=attach->isChecked();
        if (road->currentIndex()<0) {base->setRowVisible(info,true);info->setText("原道面已不存在，请重新选择。");return false;}
        row.params["roadId"]=road->currentData().toInt();
        for (const auto& f:fields) {
            if (f.advanced && row.subType!="Combined") {row.params.remove(f.key);continue;}
            if (!edits[f.key]->widget()->hasAcceptableInput()) {base->setRowVisible(info,true);info->setText(QString("%1 · %2").arg(f.label,edits[f.key]->diagnostic()));edits[f.key]->widget()->setFocus();return false;}
            row.params[f.key]=edits[f.key]->value();
        }
        QString error;
        if (!inspectTire(row,m_store->entities(modelId),error)) {base->setRowVisible(info,true);info->setText(error);return false;}
        return true;
    };
    auto update=[=](const VehicleEntity& row) {
        *draft=row;
        kind->setCurrentIndex(kind->findData(row.subType));
        for (const auto& f:fields) edits[f.key]->setValue(row.params.value(f.key).toDouble(defaults.value(f.key).toDouble()));
        refresh();
    };
    QObject::connect(run,&QPushButton::clicked,p->widget(),[=] {
        VehicleEntity row;
        if (collect(row) && editTireBench(m_host,m_store->entities(modelId),row)) {
            update(row);
            base->setRowVisible(info,true);info->setText("试验设置已带回。点击确定写入模型。");
        }
    });
    QObject::connect(read,&QPushButton::clicked,p->widget(),[=] {
        auto file=QFileDialog::getOpenFileName(m_host->mainWindow(),"导入轮胎参数",{},"轮胎参数 (*.json)");
        if (file.isEmpty()) return;
        VehicleEntity row=*draft;QString why;
        if (!readTireFile(file,row,why)) {m_host->showFramelessWarning("导入轮胎参数",why);return;}
        update(row);
    });
    QObject::connect(write,&QPushButton::clicked,p->widget(),[=] {
        VehicleEntity row; if (!collect(row)) return;
        auto file=QFileDialog::getSaveFileName(m_host->mainWindow(),"导出轮胎参数",row.name+".tire.json","轮胎参数 (*.json)");
        QString why;
        if (!file.isEmpty() && !writeTireFile(file,row,why)) m_host->showFramelessWarning("导出轮胎参数",why);
    });
    QObject::connect(clear,&QPushButton::clicked,p->widget(),[=] {
        for (const auto& k:overrides.keys()) draft->params.remove(k);
        refresh();
    });
    p->setCommitCallbacks([=](bool) {
        VehicleEntity row; if (!collect(row)) return false;
        if (row.enabled && attach->isChecked() && row.primaryBodyId<0) {
            base->setRowVisible(info,true);info->setText("参与整机求解时必须选择车轮运动体。");return false;
        }
        if (!commitEntityFromPanel(modelId,row,create,*tracked)) return false;
        row.id=*tracked;*draft=row;refresh();return true;
    });

    
    refresh();
}

void VehiclePanelController::openRoadProfilePanel(int modelId,const VehicleEntity& initial,bool create) {
    auto* p=m_host->createActionPanel("道面模型","mVehicleRoadPanel",false,true,true);
    if (!p) return;
    auto tracked=std::make_shared<int>(create?-1:initial.id);
    auto draft=std::make_shared<VehicleEntity>(initial);

    auto* base=p->addFoldSection("道面与附着",true);
    auto* type=m_host->createCompactCombo(base->widget());
    type->setObjectName("mxRoadType");
    for (const auto& s:QStringList{"平面|Plane","斜面|Incline","正弦起伏|Sine","余弦减速带|Bump","纵向不平度|Profile","三维高程网格|Grid"})
        type->addItem(s.section('|',0,0),s.section('|',1,1));
    type->setCurrentIndex(type->findData(initial.subType));
    auto* mu=m_host->createNumberEdit(initial.params.value("frictionMu").toDouble(.85),{},true,base->widget());
    auto* enabled=new QCheckBox("启用道面",base->widget());enabled->setChecked(initial.enabled);
    base->addRow("类型",type);base->addRow("摩擦系数",mu->widget());base->addRow(enabled);
    const int size=m_host->uiTokens().controlHeight;
    auto* diagram=new MxVehicleView::Diagram(size,false,p->widget());
    diagram->setObjectName("mxRoadDiagram");diagram->setFixedHeight(6*size);
    p->setDiagram(diagram);
    auto* status=note(base);
    status->setObjectName("mxRoadStatus");
    auto* wave=p->addFoldSection("高程变化",true);
    auto* height=m_host->createNumberEdit(initial.params.value("amplitudeMm").toDouble(10.),"mm",false,wave->widget());
    auto* length=m_host->createNumberEdit(initial.params.value("wavelengthMm").toDouble(1000.),"mm",true,wave->widget());
    auto* phase=m_host->createNumberEdit(initial.params.value("phaseDeg").toDouble(0.),"°",false,wave->widget());
    wave->addRow("幅值",height->widget());wave->addRow("周期长度",length->widget());wave->addRow("初相位",phase->widget());
    auto* file=p->addFoldSection("高程数据",true);
    auto* open=action(m_host,file->widget(),"mxRoadCsv","导入高程 CSV…","读取毫米制道面数据并保存到本工程内。");
    auto* csvInfo=note(file);
    csvInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    file->addRow(open);
    auto* loaded=note(file);
    auto* section=p->addFoldSection("纵向剖面",true);
    auto* chart=new RoadProfileChart(section->widget());
    section->addRow(chart);
    const auto* surface=m_host->scene;
    auto* view=new QCheckBox("显示道面网格",section->widget());view->setObjectName("mxRoadPreview");
    view->setChecked(surface!=nullptr);view->setEnabled(surface!=nullptr);
    view->setToolTip("按真实尺寸叠加计算道面的部分区域。基准几何不随参数改变。");
    auto* save=action(m_host,section->widget(),"mxRoadSave","导出采样点…","保存里程、横向位置、高程、世界坐标和单位法向。文件道面保存全部原始节点。");
    pairRow(m_host,section,view,save);
    auto* message=note(section);message->setObjectName("mxRoadInfo");message->hide();
    height->widget()->setObjectName("mxRoadHeight");
    length->widget()->setObjectName("mxRoadLength");phase->widget()->setObjectName("mxRoadPhase");
    auto* frame=p->addFoldSection("基准面与坐标",true);
    auto* origin=m_host->createPointPicker("基准原点 (mm)","模型拾取",frame->widget());
    origin->setCoordinate(initial.hardpointOrigin,false);
    auto* normal=m_host->createDirectionPicker("道面向上法向",frame->widget());normal->setDirection(initial.axisDir);
    auto* axis=m_host->createDirectionPicker("里程正方向",frame->widget());
    axis->setDirection(vec(initial.params.value("longitudinalAxis"),{1,0,0}));
    axis->widget()->setToolTip("在基准面上的投影决定里程正方向和单轮试验朝向。请勿选取与法向平行的方向。");
    origin->setObjectName("mxRoadOrigin");normal->setObjectName("mxRoadNormal");axis->setObjectName("mxRoadAxis");
    frame->addRow(origin->widget());frame->addRow(normal->widget());frame->addRow(axis->widget());
    auto collect=[=] {
        auto row=*draft;
        row.name=initial.name;row.id=*tracked;row.enabled=enabled->isChecked();row.subType=type->currentData().toString();
        row.hardpointOrigin=origin->coordinate();row.axisDir=row.subType=="Plane"?QVector3D(0,0,1):normal->direction();
        row.params["longitudinalAxis"]=coords(axis->direction());
        row.params["frictionMu"]=mu->value();
        row.params["amplitudeMm"]=height->value();row.params["wavelengthMm"]=length->value();row.params["phaseDeg"]=phase->value();
        if ((row.subType!="Grid" && row.subType!="Profile") || row.subType!=draft->subType) {
            row.params.remove("samples");row.params.remove("sourceSha256");row.externalFilePath.clear();
        }
        return row;
    };
    auto quantityError=[=]{
        if(!mu->widget()->hasAcceptableInput())return QString("摩擦系数 · ")+mu->diagnostic();
        const auto mode=type->currentData().toString();
        if(mode=="Sine" || mode=="Bump"){
            if(!height->widget()->hasAcceptableInput())return QString("幅值 · ")+height->diagnostic();
            if(!length->widget()->hasAcceptableInput())return QString("周期长度 · ")+length->diagnostic();
            if(mode=="Sine" && !phase->widget()->hasAcceptableInput())return QString("初相位 · ")+phase->diagnostic();
        }
        return QString();
    };
    auto preview=[=] {
        auto row=collect();
        const bool grid=row.subType=="Grid",profile=row.subType=="Profile",sine=row.subType=="Sine",bump=row.subType=="Bump";
        wave->widget()->setVisible(sine || bump);file->widget()->setVisible(grid || profile);
        wave->setRowVisible(phase->widget(),sine);
        frame->setRowVisible(normal->widget(),row.subType!="Plane");
        QString detail="在轮胎模型中选择本条道面。";
        if (type->currentIndex()<0) detail="原道面缺少有效计算类型，请复核并重新选择。";
        if (grid || profile) detail="超出高程覆盖范围会提示并停止求解。";
        if (sine) detail="以里程和相位计算正弦高程与局部法向。";
        if (bump) detail="从原点开始，在一个周期长度内平滑起伏，前后为基准面。";
        if (row.subType=="Incline") detail="道面法向决定坡度，里程方向投影到基准面。";
        type->setToolTip(detail);base->setRowVisible(status,false);
        csvInfo->setToolTip(grid?"首行 x_mm,y_mm,z_mm\n每个纵、横坐标交点提供一个高程。":"首行 station_mm,height_mm\n里程严格递增，高程沿法向。");
        open->setToolTip(csvInfo->toolTip());file->setRowVisible(csvInfo,false);
        const int count=row.params.value("samples").toArray().size();
        loaded->setText(count?QString("%1 · %2 点").arg(row.externalFilePath).arg(count):QString("尚未导入高程。"));
        loaded->setToolTip(row.externalFilePath);file->setRowVisible(loaded,count>0);
        RoadSurface data;
        QString error=quantityError();
        const bool valid=error.isEmpty() && sampleRoad(row,true,data,error);
        chart->setSurface(data);save->setEnabled(valid);
        if(valid) {
            MxVehicleView::Road model;
            const int nx=data.columns;
            double low=data.nodes.front().point[2],high=low;
            for(int i=0;i<nx;++i)model.station<<data.nodes[i].station;
            for(int i=0;i<data.nodes.size();++i) {
                const auto& node=data.nodes[i];
                if(i%nx==0)model.lateral<<node.lateral;
                model.z<<node.point[2];low=std::min(low,node.point[2]);high=std::max(high,node.point[2]);
            }
            auto show=[](double v){return MxVehicleView::number(v,5);};
            const double dz=data.nodes[nx-1].point[2]-data.nodes.front().point[2];
            const auto incline=std::asin(std::clamp(dz/(model.station.back()-model.station.front()),-1.,1.))*180/3.141592653589793;
            model.height="高差 "+show(high-low)+" mm";
            model.description=QString("里程 %1 至 %2 mm").arg(show(model.station.front()),show(model.station.back()));
            if(sine||bump) {
                model.title=QString("%1　%2 %3 mm").arg(type->currentText(),sine?"幅值":"峰高",show(height->value()));
                model.length=QString("%1 %2 mm").arg(sine?"周期长度":"带长",show(length->value()));
            } else if(grid||profile) {
                model.title=type->currentText()+"　"+model.height;
                model.length=model.description;
            } else {
                model.title=type->currentText()+QString("　纵坡角 %1°").arg(show(incline));
                const auto n=row.axisDir.normalized();
                model.length=QString("法向 (%1, %2, %3)").arg(show(n.x()),show(n.y()),show(n.z()));
            }
            diagram->showRoad(std::move(model));
        } else diagram->invalid(error);
        message->setText(valid?(data.reduced?"已抽样显示，导出和求解使用全部数据。":""):error);
        message->setVisible(valid && !message->text().isEmpty());
        if(!valid){m_host->clearPreview();return;}
        const auto up=row.axisDir.normalized();
        const auto along=vec(row.params.value("longitudinalAxis"),{1,0,0});
        const auto travel=(along-up*QVector3D::dotProduct(along,up)).normalized();
        QVector<QVector3D> points;
        if(view->isChecked()){
            points.reserve(data.nodes.size());
            for(const auto& sample:data.nodes)points.append(QVector3D(float(sample.point[0]),float(sample.point[1]),float(sample.point[2])));
        }
        m_host->preview(row.hardpointOrigin,travel,up,-1,true,data.columns,points);
    };
    m_host->repaint=preview;
    QObject::connect(type,qOverload<int>(&QComboBox::currentIndexChanged),p->widget(),[=](int){preview();});
    QObject::connect(view,&QCheckBox::toggled,p->widget(),[=](bool){preview();});
    for(auto* number:{height,length,phase,mu})number->onValueChanged([=](double){preview();});
    QObject::connect(save,&QPushButton::clicked,p->widget(),[=]{
        RoadSurface data;QString error=quantityError();
        if(!error.isEmpty() || !sampleRoad(collect(),false,data,error)){message->setText(error);message->show();return;}
        const auto path=QFileDialog::getSaveFileName(m_host->mainWindow(),"导出道面采样点","道面采样点.csv","坐标及法向 (*.csv)");
        if(path.isEmpty())return;
        if(data.exportCsv(path,error))message->setText(QString("已导出 %1 个采样点。").arg(data.nodes.size()));
        else message->setText(error);
        message->show();
    });
    origin->onCoordinateChanged([=](const QVector3D&){preview();});
    axis->onDirectionChanged([=](const QVector3D&){preview();});
    normal->onDirectionChanged([=](const QVector3D&){preview();});
    QObject::connect(open,&QPushButton::clicked,p->widget(),[=] {
        auto path=QFileDialog::getOpenFileName(m_host->mainWindow(),"导入道面高程",{},"高程数据 (*.csv)");
        if (path.isEmpty()) return;
        auto row=collect();QString error;
        if (!readRoadFile(path,row,error)) {m_host->showFramelessWarning("导入高程",error);return;}
        *draft=row;preview();
    });
    p->setCommitCallbacks([=](bool) {
        auto row=collect();QString error;
        if (!mu->widget()->hasAcceptableInput() || ((row.subType=="Sine" || row.subType=="Bump") &&
            (!height->widget()->hasAcceptableInput() || !length->widget()->hasAcceptableInput() ||
             (row.subType=="Sine" && !phase->widget()->hasAcceptableInput())))) {
            base->setRowVisible(status,true);status->setText(quantityError());return false;
        }
        if (!inspectRoad(row,error)) {base->setRowVisible(status,true);status->setText(error);return false;}
        if (!commitEntityFromPanel(modelId,row,create,*tracked)) return false;
        *draft=row;return true;
    });

    preview();
}

}
