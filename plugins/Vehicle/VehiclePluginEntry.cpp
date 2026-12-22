#include "UI/VehiclePanels.h"
#include "UI/TireBench.h"
#include "Physics/TireDynamics.h"

using namespace MxVehiclePlugin;
extern "C" Q_DECL_EXPORT const MxPluginSdk::IBodyLoadProvider* mxTrialBodyLoads(int api) {
    if (api!=MxPluginSdk::kPluginSdkApiVersion) return nullptr;
    static TireLoadProvider provider;
    return &provider;
}

namespace {
void loadBodies(VehicleHost& host,const QJsonArray& bodyRows) {
    for(const auto& v:bodyRows){
        const auto b=v.toObject();
        MxPluginSdk::MotionBodySummary s;s.bodyId=b["id"].toInt(-1);s.name=b["name"].toString();
        s.isFixed=b["isFixed"].toBool();host.bodies.append(s);
    }
}

// 通过稳定的实例号合并本次已编辑的数据，保留其他模块写入的扩展字段。
QJsonObject mergeSection(const QJsonObject& before,const VehicleModelStore& store) {
    auto result=before;
    const auto edited=store.exportModelJson(1);
    for(auto it=edited.begin();it!=edited.end();++it)result[it.key()]=it.value();
    QMap<int,QJsonObject> old;
    for(const auto v:before["entities"].toArray()){
        const auto row=v.toObject();
        old.insert(row["id"].toInt(-1),row);
    }
    QJsonArray entities;
    for(const auto v:edited["entities"].toArray()) {
        auto changed=v.toObject();
        auto row=old.value(changed["id"].toInt(-1));
        if(!row.isEmpty() && row["kind"].toInt()!=changed["kind"].toInt()){
            entities.append(row);
            continue;
        }
        for(auto it=changed.begin();it!=changed.end();++it)row[it.key()]=it.value();
        entities.append(row);
    }
    result["entities"]=entities;
    return result;
}
}

namespace {
class VehicleSession final:public QWidget {
public:
    VehicleModelStore store;
    VehicleHost host;
    VehiclePanelController controller;
    QJsonObject before;
    VehicleSession(QWidget* parent,MxPluginSdk::IVehicleWorkbench* ui,const QJsonObject& data):
        QWidget(parent),host{this},controller{&host,&store},before(data){
        store.importModelJson(1,data);host.ui=ui;host.scene=ui->scene();
        setObjectName("mxVehicleSession");
    }
    bool begin(const QJsonArray& bodies,bool road,int id,QString& error){
        loadBodies(host,bodies);
        const auto kind=road?VehicleEntityKind::RoadProfile:VehicleEntityKind::TireModel;
        const bool create=id<0;
        const auto* existing=create?nullptr:store.findEntity(1,id);
        if(!create && (!existing || existing->kind!=kind)){error="未找到当前对象，请重新选择。";return false;}
        auto item=create?store.buildDefaultEntity(1,kind,{},host.bodies):*existing;
        if(road)controller.openRoadProfilePanel(1,item,create);
        else controller.openTireModelPanel(1,item,create);
        auto* panel=host.active.get();
        if(!panel){error="无法打开车辆属性。";return false;}
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);
        layout->addWidget(panel,1);
        panel->submit=[this](QString& why){
            const auto value=mergeSection(before,store);
            QVector<MxPluginSdk::BodyLoadDefinition> loads;
            if(!mxTrialBodyLoads(MxPluginSdk::kPluginSdkApiVersion)->prepare(value,true,loads,why))return false;
            return host.ui->commit(value,why);
        };
        return true;
    }
};
}
extern "C" Q_DECL_EXPORT QWidget* mxTrialVehicleProperties(int api,QWidget* parent,const QJsonArray* bodyRows,
        const QJsonObject* input,bool road,int id,QString* why,MxPluginSdk::IVehicleWorkbench* workbench) {
    if(api!=MxPluginSdk::kPluginSdkApiVersion || !workbench || !parent || !why || !bodyRows || !input)return nullptr;
    auto* owner=new VehicleSession(parent,workbench,*input);
    if(owner->begin(*bodyRows,road,id,*why))return owner;
    delete owner;return nullptr;
}

// 持久道面和编辑视图通过同一个高程函数取样。插件保留计算模型，宿主只接收绘图数据。
extern "C" Q_DECL_EXPORT bool mxTrialSampleRoad(int api,const QJsonObject* data,int id,int* columns,
                                                QVector<QVector3D>* points,QString* issue) {
    if(api!=MxPluginSdk::kPluginSdkApiVersion || !data || !points || !columns || !issue)return false;
    points->clear();*columns=0;issue->clear();
    VehicleModelStore store;
    store.importModelJson(1,*data);
    const auto* row=store.findEntity(1,id);
    if(!row || row->kind!=VehicleEntityKind::RoadProfile){*issue="道面对象已不存在。";return false;}
    RoadSurface out;
    if(!sampleRoad(*row,true,out,*issue))return false;
    *columns=out.columns;points->reserve(out.nodes.size());
    for(const auto& n:out.nodes)points->append(QVector3D(float(n.point[0]),float(n.point[1]),float(n.point[2])));
    return true;
}

// 单独导出直达入口，旧宿主和对象管理器仍可调用原有函数。
extern "C" Q_DECL_EXPORT bool mxTrialEditVehicleScene(int api,QWidget* parent,const QJsonArray* bodyRows,
                     QJsonObject* data,const char* action,int id,QString* problem,const MxPluginSdk::VehicleScene* scene) {
    if(api!=MxPluginSdk::kPluginSdkApiVersion || !data || !bodyRows || !action || !problem || !parent)return false;
    problem->clear();
    const auto cmd=QByteArray(action);
    if(cmd!="tire" && cmd!="road" && cmd!="bench")return false;
    VehicleModelStore store;
    store.importModelJson(1,*data);
    VehicleHost host{parent};
    host.scene=scene && scene->version==1?scene:nullptr;
    loadBodies(host,*bodyRows);
    auto kind=cmd=="road"?VehicleEntityKind::RoadProfile:VehicleEntityKind::TireModel;
    const bool create=id<0;
    const auto* row=create?nullptr:store.findEntity(1,id);
    if((create && cmd=="bench") || (!create && (!row || row->kind!=kind))) {
        *problem="未找到当前对象，请重新选择。";return false;
    }
    auto draft=create?store.buildDefaultEntity(1,kind,{},host.bodies):*row;
    if(cmd=="bench"){
        if(!editTireBench(&host,store.entities(1),draft))return false;
        store.upsertEntity(1,draft);
    }else{
        VehiclePanelController panels{&host,&store};
        if(kind==VehicleEntityKind::TireModel)panels.openTireModelPanel(1,draft,create);
        else panels.openRoadProfilePanel(1,draft,create);
        const bool accepted=host.execute();
        host.active.reset();
        if(!accepted)return false;
    }
    auto section=mergeSection(*data,store);
    QVector<MxPluginSdk::BodyLoadDefinition> loads;
    if(!mxTrialBodyLoads(api)->prepare(section,true,loads,*problem))return false;
    *data=section;
    return true;
}

extern "C" Q_DECL_EXPORT bool mxTrialEditVehicleItem(int api,QWidget* parent,const QJsonArray* bodyRows,
                     QJsonObject* data,const char* action,int id,QString* problem) {
    return mxTrialEditVehicleScene(api,parent,bodyRows,data,action,id,problem,nullptr);
}

// 编辑入口与求解入口共享同一个字段表和轮胎定律。插件不访问宿主模型内存。
extern "C" Q_DECL_EXPORT bool mxTrialEditVehicle(int api,QWidget* parent,const QJsonArray* bodyRows,QJsonObject* data) {
    if(api!=MxPluginSdk::kPluginSdkApiVersion || !data || !bodyRows) return false;
    VehicleModelStore store;
    store.importModelJson(1,*data);
    QDialog dialog(parent);dialog.setWindowTitle("轮胎与道面");dialog.resize(610,405);
    VehicleHost host{&dialog};
    loadBodies(host,*bodyRows);
    VehiclePanelController panels{&host,&store};
    auto* root=new QVBoxLayout(&dialog);
    auto* commands=new QHBoxLayout;root->addLayout(commands);
    auto* addTire=new QPushButton("新建轮胎");
    auto* addRoad=new QPushButton("新建道面");
    auto* edit=new QPushButton("编辑");
    auto* bench=new QPushButton("单轮试验台…");
    auto* del=new QPushButton("删除");
    for(auto* button:{addTire,addRoad,edit,del,bench}){
        commands->addWidget(button);button->setAutoDefault(false);host.styleActionButton(button,button==bench);
    }
    auto* table=new QTreeWidget;
    table->setHeaderLabels({"对象","类型","状态","关联"});table->setRootIsDecorated(false);
    table->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    root->addWidget(table);
    auto* note=new QLabel("双击对象修改参数。单轮试验台标定后，请点击确定将参数写入当前工程。");
    note->setWordWrap(true);root->addWidget(note);
    auto* footer=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    root->addWidget(footer);
    auto selected=[&]{return table->currentItem()?table->currentItem()->data(0,Qt::UserRole).toInt():-1;};
    auto refresh=[&](int id) {
        table->clear();
        for(const auto& e:store.entities(1)) {
            if(e.kind!=VehicleEntityKind::RoadProfile && e.kind!=VehicleEntityKind::TireModel) continue;
            const bool road=e.kind==VehicleEntityKind::RoadProfile;
            auto* row=new QTreeWidgetItem(table,{e.name+"  #"+QString::number(e.id),road?"道面":e.subType=="Combined"?"联合滑移":"简化轮胎",
                e.enabled?"启用":"停用",road?QString():e.params["attachToBody"].toBool()?QString("轮毂 #%1").arg(e.primaryBodyId):QString("仅试验")});
            row->setData(0,Qt::UserRole,e.id);
            if(e.id==id || (id<0 && !road)) table->setCurrentItem(row);
        }
        if(!table->currentItem() && table->topLevelItemCount()) table->setCurrentItem(table->topLevelItem(0));
    };
    auto open=[&](VehicleEntityKind kind,bool create){
        auto* original=store.findEntity(1,selected());
        if(!create && !original) return;
        auto draft=create?store.buildDefaultEntity(1,kind,{},host.bodies):*original;
        if(draft.kind==VehicleEntityKind::TireModel) panels.openTireModelPanel(1,draft,create);
        else panels.openRoadProfilePanel(1,draft,create);
        if(host.active && host.active->exec()==QDialog::Accepted) refresh(draft.id);
        host.active.reset();
    };
    QObject::connect(table,&QTreeWidget::currentItemChanged,&dialog,[&]{
        const auto* e=store.findEntity(1,selected());
        bench->setEnabled(e && e->kind==VehicleEntityKind::TireModel);edit->setEnabled(e);del->setEnabled(e);
    });
    QObject::connect(addTire,&QPushButton::clicked,&dialog,[&]{open(VehicleEntityKind::TireModel,true);});
    QObject::connect(addRoad,&QPushButton::clicked,&dialog,[&]{open(VehicleEntityKind::RoadProfile,true);});
    QObject::connect(edit,&QPushButton::clicked,&dialog,[&]{open(VehicleEntityKind::TireModel,false);});
    QObject::connect(table,&QTreeWidget::itemDoubleClicked,&dialog,[&]{edit->click();});
    QObject::connect(del,&QPushButton::clicked,&dialog,[&]{
        const int id=selected();if(id<0) return;
        for(const auto& e:store.entities(1)) if(e.params["roadId"].toInt()==id) {
            note->setText(QString("请先在「%1」中更换道面。").arg(e.name));return;
        }
        if(QMessageBox::question(&dialog,"删除对象","确认删除选中的对象？")==QMessageBox::Yes) {
            store.removeEntity(1,id);refresh(-1);
        }
    });
    QObject::connect(bench,&QPushButton::clicked,&dialog,[&]{
        const auto* e=store.findEntity(1,selected());if(!e || e->kind!=VehicleEntityKind::TireModel)return;
        auto row=*e;
        if(editTireBench(&host,store.entities(1),row)){store.upsertEntity(1,row);refresh(row.id);note->setText("参数已带回。点击确定写入模型。");}
    });
    QObject::connect(footer,&QDialogButtonBox::accepted,&dialog,[&]{
        QJsonObject section=mergeSection(*data,store);
        QVector<MxPluginSdk::BodyLoadDefinition> rows;QString why;
        if(!mxTrialBodyLoads(api)->prepare(section,true,rows,why)) {note->setText(why);return;}
        *data=section;dialog.accept();
    });
    QObject::connect(footer,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    bench->setEnabled(false);edit->setEnabled(false);del->setEnabled(false);
    refresh(-1);
    return dialog.exec()==QDialog::Accepted;
}
