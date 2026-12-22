#include "UI/VehiclePanels.h"
#include "UI/TireBench.h"
#include "UI/RoadProfileChart.h"
#include "MxPluginSdk/MxSurfacePreviewSdk.h"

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
using Host=MxPluginSdk::IMxPluginHost;
using Section=MxPluginSdk::IMxFoldSectionHandle;
using Editor=MxPluginSdk::IMxNumberEditHandle;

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
    m_activeEntityId=*tracked;
    auto* base=p->addFoldSection("模型与道面",true);
    auto* kind=m_host->createCompactCombo(base->widget());
    kind->setObjectName("mxTireModelType");
    kind->addItem("简化轮胎","Linear");kind->addItem("联合滑移","Combined");
    kind->setCurrentIndex(kind->findData(initial.subType));
    auto* road=m_host->createCompactCombo(base->widget());
    road->setObjectName("mxTireRoad");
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
    auto* run=action(m_host,base->widget(),"mxTireOpenBench","单轮试验台…","预览当前输入、叠加参考曲线并拟合参数。试验结果可导出。",true);
    base->addRow(run);
    auto* info=note(base);
    info->setObjectName("mxTireStatus");
    auto* mount=p->addFoldSection("安装位置与轴向",attach->isChecked());
    auto* hub=m_host->createBodyPicker(MxPluginSdk::PluginBodyRole::ActionPrimary,"选择车轮运动体",initial.primaryBodyId,true,mount->widget());
    auto* center=m_host->createPointPicker("轮心 · 初始装配坐标","模型拾取",mount->widget());
    center->setCoordinate(initial.hardpointOrigin,false);
    center->setSnapArcOrAxisCenter(true);
    auto* spin=m_host->createDirectionPicker("自转轴",mount->widget());
    auto* steer=m_host->createDirectionPicker("转向参考轴",mount->widget());
    spin->setDirection(initial.axisDir);
    steer->setDirection(vec(initial.params["steeringAxis"],{0,0,1}));
    mount->addRow("轮毂",hub->widget());mount->addRow(center->widget());mount->addRow(spin->widget());mount->addRow(steer->widget());
    auto* mech=p->addFoldSection("垂向与摩擦",true);
    auto* combined=p->addFoldSection("联合滑移与力矩",true);
    QMap<QString,Editor*> edits;
    auto defaults=defaultTireParameters(true);
    for (const auto& f:fields) {
        auto* sec=f.advanced?combined:mech;
        auto* ed=m_host->createNumberEdit(initial.params[f.key].toDouble(defaults[f.key].toDouble()),f.unit,true,sec->widget());
        ed->widget()->setObjectName(QString("mxTire_")+f.key);
        ed->widget()->setToolTip(QString(f.label)+(QString(f.unit).isEmpty()?"":" · "+QString(f.unit)));
        sec->addRow(f.label,ed->widget());edits.insert(f.key,ed);
    }
    edits["regularizationMmS"]->widget()->setToolTip("低速区的滑移率分母下限。简化轮胎用此速度平滑纵向摩擦过渡。");
    edits["patchRadiusMm"]->widget()->setToolTip("接触斑的等效力臂，用于限制扭矩与倾覆力矩。");
    auto* source=p->addFoldSection("参数文件与试验曲线",true);
    auto* read=action(m_host,source->widget(),"mxTireImport","导入参数","读取带单位约定的 MxTire/1 JSON 参数，不更改轮毂和道面。");
    auto* write=action(m_host,source->widget(),"mxTireExport","导出参数","导出当前参数和已采用的试验曲线，可作为导入模板。");
    pairRow(m_host,source,read,write);
    auto* sourceInfo=note(source);
    auto* clear=action(m_host,source->widget(),"mxTireClearCurves","恢复参数公式","移除所有已采用的力值曲线，保留试验台中的比较数据。");
    source->addRow(clear);
    auto refresh=[=] {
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
        sourceInfo->setToolTip(draft->params.value("sourceSha256").toString());
        source->setRowVisible(clear,!labels.isEmpty());
        QString text=detailed?"计算三向力和三个接地点力矩。":"仅计算法向力和纵向摩擦力。";
        if (kind->currentIndex()<0) text="旧参数没有对应的计算模型，请选择模型并复核参数。";
        if (attach->isChecked() && hub->bodyId(-1)<0) text+=" 请在安装位置中选择轮毂。";
        info->setText(text);
    };
    auto preview=[=] {
        m_host->highlightBodiesInViewport(hub->bodyId(-1),-1);
        MxPluginSdk::PluginPointMarker3D pt;
        pt.worldPos=center->coordinate();pt.color=QColor(219,89,43);pt.label="轮心";
        MxPluginSdk::PluginDirectionMarker3D ax;
        ax.worldOrigin=pt.worldPos;ax.worldDir=spin->direction();ax.color=QColor(36,128,255);ax.label="自转轴";
        auto turn=ax;turn.worldDir=steer->direction();turn.color=QColor(32,154,112);turn.label="转向轴";
        m_host->setViewportTransientMarkers({pt},{ax,turn});
    };
    hub->onBodyChanged([=](int){preview();refresh();});
    center->onCoordinateChanged([=](const QVector3D&){preview();});
    spin->onDirectionChanged([=](const QVector3D&){preview();});
    steer->onDirectionChanged([=](const QVector3D&){preview();});
    QObject::connect(kind,qOverload<int>(&QComboBox::currentIndexChanged),p->widget(),[=](int){refresh();});
    QObject::connect(attach,&QCheckBox::toggled,p->widget(),[=](bool on){if (on) mount->setExpanded(true);refresh();});
    auto collect=[=](VehicleEntity& row) {
        row=*draft;
        row.name=initial.name;
        row.id=*tracked;row.enabled=enabled->isChecked();row.primaryBodyId=hub->bodyId(-1);row.secondaryBodyId=-1;
        row.hardpointOrigin=center->coordinate();row.axisDir=spin->direction();
        row.subType=kind->currentData().toString();
        row.params["steeringAxis"]=coords(steer->direction());
        row.params["attachToBody"]=attach->isChecked();
        if (road->currentIndex()<0) {info->setText("原道面已不存在，请重新选择。");return false;}
        row.params["roadId"]=road->currentData().toInt();
        for (const auto& f:fields) {
            if (f.advanced && row.subType!="Combined") {row.params.remove(f.key);continue;}
            if (!edits[f.key]->widget()->hasAcceptableInput()) {info->setText(QString("请检查%1的数值与单位。").arg(f.label));return false;}
            row.params[f.key]=edits[f.key]->value();
        }
        QString error;
        if (!inspectTire(row,m_store->entities(modelId),error)) {info->setText(error);return false;}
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
            info->setText("试验设置已带回。点击应用或确定写入模型。");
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
            info->setText("参与整机求解时必须选择车轮运动体。");return false;
        }
        if (!commitEntityFromPanel(modelId,row,create,*tracked)) return false;
        selectEntity(*tracked);
        row.id=*tracked;*draft=row;refresh();return true;
    },[this]{clearActiveEditingState();});
    p->setTeardownCallback([this]{clearActiveEditingState();m_host->clearViewportTransientHighlights();});
    m_host->showPanelInInspectorDock(p);
    selectEntity(*tracked);
    refresh();preview();
}

void VehiclePanelController::openRoadProfilePanel(int modelId,const VehicleEntity& initial,bool create) {
    auto* p=m_host->createActionPanel("道面模型","mVehicleRoadPanel",false,true,true);
    if (!p) return;
    auto tracked=std::make_shared<int>(create?-1:initial.id);
    auto draft=std::make_shared<VehicleEntity>(initial);
    m_activeEntityId=*tracked;
    auto* base=p->addFoldSection("道面与附着",true);
    auto* type=m_host->createCompactCombo(base->widget());
    type->setObjectName("mxRoadType");
    for (const auto& s:QStringList{"平面|Plane","斜面|Incline","正弦起伏|Sine","余弦减速带|Bump","纵向不平度|Profile","三维高程网格|Grid"})
        type->addItem(s.section('|',0,0),s.section('|',1,1));
    type->setCurrentIndex(type->findData(initial.subType));
    auto* mu=m_host->createNumberEdit(initial.params.value("frictionMu").toDouble(.85),{},true,base->widget());
    auto* enabled=new QCheckBox("启用道面",base->widget());enabled->setChecked(initial.enabled);
    base->addRow("类型",type);base->addRow("摩擦系数",mu->widget());base->addRow(enabled);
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
    auto* surface=dynamic_cast<MxPluginSdk::IMxSurfacePreviewHost*>(m_host);
    auto* view=new QCheckBox("显示道面网格",section->widget());view->setObjectName("mxRoadPreview");
    view->setChecked(surface && (initial.visible || !m_store->refreshDisplay));view->setEnabled(surface!=nullptr);
    view->setToolTip("按真实尺寸叠加计算道面的部分区域。基准几何不随参数改变。");
    auto* save=action(m_host,section->widget(),"mxRoadSave","导出采样点…","保存里程、横向位置、高程、世界坐标和单位法向。文件道面保存全部原始节点。");
    pairRow(m_host,section,view,save);
    auto* message=note(section);message->setObjectName("mxRoadInfo");message->hide();
    height->widget()->setObjectName("mxRoadHeight");
    length->widget()->setObjectName("mxRoadLength");phase->widget()->setObjectName("mxRoadPhase");
    auto* frame=p->addFoldSection("基准面与坐标",true);
    auto* origin=m_host->createPointPicker("基准原点","模型拾取",frame->widget());
    origin->setCoordinate(initial.hardpointOrigin,false);
    auto* normal=m_host->createDirectionPicker("道面向上法向",frame->widget());normal->setDirection(initial.axisDir);
    auto* axis=m_host->createDirectionPicker("里程正方向",frame->widget());
    axis->setDirection(vec(initial.params.value("longitudinalAxis"),{1,0,0}));
    axis->widget()->setToolTip("在基准面上的投影决定里程正方向和单轮试验朝向。请勿选取与法向平行的方向。");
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
    auto inputError=[=]()->QString {
        const auto kind=type->currentData().toString();
        if(!mu->widget()->hasAcceptableInput())return "摩擦系数应为非负的无量纲数值。";
        if(kind=="Sine" || kind=="Bump") {
            if(!height->widget()->hasAcceptableInput())return "幅值需要长度，例如 18 mm 或 1.8 cm。";
            if(!length->widget()->hasAcceptableInput() || length->value()<=0.)return "周期长度需要正的长度值，例如 1 m。";
            if(kind=="Sine" && !phase->widget()->hasAcceptableInput())return "初相位需要角度，例如 15°。";
        }
        return {};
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
        status->setText(detail);
        csvInfo->setText(grid?"首行 x_mm,y_mm,z_mm\n每个纵、横坐标交点提供一个高程。":"首行 station_mm,height_mm\n里程严格递增，高程沿法向。");
        const int count=row.params.value("samples").toArray().size();
        loaded->setText(count?QString("%1 · %2 点").arg(row.externalFilePath).arg(count):QString("尚未导入高程。"));
        loaded->setToolTip(row.params.value("sourceSha256").toString());
        MxPluginSdk::PluginPointMarker3D pt;
        pt.worldPos=row.hardpointOrigin;pt.label="基准原点";pt.color=QColor(231,139,36);
        MxPluginSdk::PluginDirectionMarker3D n;
        n.worldOrigin=pt.worldPos;n.worldDir=row.axisDir.normalized();n.label="法向";n.color=QColor(32,154,112);
        auto x=n;
        auto along=vec(row.params.value("longitudinalAxis"),{1,0,0});
        x.worldDir=(along-n.worldDir*QVector3D::dotProduct(along,n.worldDir)).normalized();
        x.label="里程";x.color=QColor(36,128,255);
        RoadSurface data;
        QString error=inputError();
        const bool valid=error.isEmpty() && sampleRoad(row,true,data,error);
        if(!valid)m_host->setViewportTransientMarkers({});
        else m_host->setViewportTransientMarkers({pt},{n,x});
        chart->setSurface(data);
        save->setEnabled(valid);
        message->setText(valid?(data.reduced?"屏幕按间隔显示，导出和求解使用全部数据。":""):error);
        message->setVisible(!message->text().isEmpty());
        if(surface) {
            QVector<QVector3D> points;
            if(valid && view->isChecked()) {
                points.reserve(data.nodes.size());
                for(const auto& node:data.nodes)points.push_back(QVector3D(float(node.point[0]),float(node.point[1]),float(node.point[2])));
            }
            surface->previewPanelSurface(data.columns,points);
        }
    };
    QObject::connect(type,qOverload<int>(&QComboBox::currentIndexChanged),p->widget(),[=](int){preview();});
    QObject::connect(view,&QCheckBox::toggled,p->widget(),[=](bool){preview();});
    for(auto* number:{height,length,phase,mu}) {
        number->onValueChanged([=](double){preview();});
        QObject::connect(number->widget(),&QLineEdit::textChanged,p->widget(),[=] {
            // 非法输入不会触发数值提交。撤掉上一组的网格和导出入口，避免沿用它误判当前值。
            if(!number->widget()->hasAcceptableInput() || !save->isEnabled())preview();
        });
    }
    QObject::connect(save,&QPushButton::clicked,p->widget(),[=]{
        RoadSurface data;QString error;
        error=inputError();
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
        const auto issue=inputError();
        if(!issue.isEmpty()){message->setText(issue);message->show();return false;}
        if (!inspectRoad(row,error)) {status->setText(error);return false;}
        if (!commitEntityFromPanel(modelId,row,create,*tracked)) return false;
        selectEntity(*tracked);
        if (surface && m_store->refreshDisplay) surface->previewPanelSurface(0,{});
        *draft=row;return true;
    },[this]{clearActiveEditingState();});
    p->setTeardownCallback([this,surface]{
        if(surface)surface->previewPanelSurface(0,{});
        clearActiveEditingState();m_host->clearViewportTransientHighlights();
    });
    m_host->showPanelInInspectorDock(p);selectEntity(*tracked);preview();
}

void VehiclePanelController::openTireTest(int modelId) {
    QVector<VehicleEntity> options;
    for (const auto& t:m_store->entities(modelId)) if (t.kind==VehicleEntityKind::TireModel) options.push_back(t);
    if (options.isEmpty()) {
        openNewEntityPanel(VehicleEntityKind::TireModel,"Linear");
        auto* panel=m_host->activeInspectorPanelWidget();
        if (panel) if (auto* button=panel->findChild<QPushButton*>("mxTireOpenBench")) button->click();
        return;
    }
    int pick=0;
    if (options.size()>1) {
        auto* content=new QWidget;
        std::unique_ptr<QDialog> dlg(m_host->createToolDialog("选择试验轮胎",content));
        auto* l=new QVBoxLayout(content);
        auto* select=m_host->createCompactCombo(content);
        for (const auto& row:options) select->addItem(row.name+" · #"+QString::number(row.id));
        l->addWidget(select);
        auto* next=action(m_host,content,"mxTireChoose","进入试验台","使用选定轮胎的已保存参数和道面。",true);
        QObject::connect(next,&QPushButton::clicked,dlg.get(),&QDialog::accept);
        l->addWidget(next);
        dlg->resize(360,132);
        if (dlg->exec()!=QDialog::Accepted) return;
        pick=select->currentIndex();
    }
    auto row=options.at(pick);
    int id=row.id;
    if (editTireBench(m_host,m_store->entities(modelId),row)) {
        if (m_activeEntityId==id) m_host->closeActiveInspectorPanel();
        commitEntityFromPanel(modelId,row,false,id);
    }
}
}
