#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "../MotionViewportPixels.h"
#include "TrialPlacementSelection.h"
#include "TrialVehiclePickers.h"
#include "TrialVehicleObjects.h"
#include "TrialVehicleView.h"
#include "TrialPropertyDock.h"
#include <cmath>
#include "MotionWorkbenchSignals.h"
#include "MotionPanelHub.h"
#include "mPanelHostProvider.h"
#include "MxPluginSdk/MxVehicleScene.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"
#include "MotionMeasurementPanels.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/label/SymbolDescription.h"
#include "mxr/label/mSymbolController.h"
#include <QPointer>
#include <QLibrary>
#include <QCollator>
#include <QSignalBlocker>
#include <cmath>

namespace MxMotionExt::Trial {
bool vehicleGeometryPick(Context&,int,bool,QVector3D&,QString&);
namespace {
using Vec=QVector3D;
using Scene=MxPluginSdk::VehicleScene;
using Command=bool(*)(int,QWidget*,const QJsonArray*,QJsonObject*,const char*,int,QString*,const Scene*);
const QString root="mxVehicleEditor_";
class Preview {
    Context& ctx;
    QPointer<mxr::CCSMRendWidget> view;
    PartHighlight selected;
    bool visible=false;
public:
    bool commonPickers=false;
    explicit Preview(Context& c):ctx(c){
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        if(vm && vm->getModelData()==ctx.model)view=vm->getPreRenderWidget();
    }
    void reset() {
        if(!view)return;
        selected.restore(view);
        view->setProperty("mxVehicleMeshPoints",0);
        auto* ctrl=view->GetSymbolController();
        if(visible && ctrl){
            ctrl->deleteSymbol({root+"mesh",root+"first",root+"second"});
            ctrl->UpdateAllSymbol();view->updatePaint();
        }
        visible=false;
    }
    ~Preview(){reset();}
    void show(int cols,const Vec* grid,int count,const Vec* f,bool road,int body){
        if(!view || !f || activeMeasurementModel()!=ctx.model){reset();return;}
        auto* ctrl=view->GetSymbolController();
        if(!ctrl)return;
        if(visible)ctrl->deleteSymbol({root+"mesh",root+"first",root+"second"});
        if(body>=0 && !commonPickers){
            QSet<int> ids;
            for(int part:ctx.doc.bodyPartBindings.value(body))ids.insert(part);
            if(!ids.isEmpty())selected.set(view,ids);else selected.restore(view);
        } else selected.restore(view);
        visible=true;
        auto symbol=[&](const QString& key,const Vec& rgb,bool mesh){
            auto* s=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(root+key);
            s->_vexter.clear();s->_lineIndex.clear();s->_faceIndex.clear();
            s->_pointIndex_size.clear();s->_txt_pos.clear();s->_faceColorArray.clear();
            s->_lineIsFixedPixel=false;s->_lineWidth=mesh?1.35f:2.8f;
            s->_enableLineWidth=true;s->_showState=true;s->_lineDepthState=mesh;
            s->_pointDepthState=false;s->_lineColor=rgb;s->_pointColor=Vec(226,105,42);
            return s;
        };
        // 行列方向逐段连接，保留非均匀间距和真实高程。独立临时图元不参与质量、拾取或接触。
        if(road && grid && cols>=2 && count>=cols*2 && count%cols==0){
            auto* s=symbol("mesh",Vec(21,135,166),true);
            s->_vexter.reserve(count);
            for(int k=0;k<count;++k){
                s->_vexter.append(grid[k]);
                if(k%cols){s->_lineIndex.push_back(k-1);s->_lineIndex.push_back(k);}
                if(k>=cols){s->_lineIndex.push_back(k-cols);s->_lineIndex.push_back(k);}
            }
            ctrl->createSymbol(s);
        }
        const auto& at=f[0];
        float span=85.f;
        if(auto cam=view->getCameraController()){
            const glm::vec3 v{at.x(),at.y(),at.z()};
            const auto p=cam->worldToScreen(v);
            const auto scale=MotionViewportPixels(view,cam->getCameraState());
            const auto len=glm::length(cam->screenToWorld(p.x+85.f*float(scale.xScale),p.y,p.z)-v);
            if(len>1.e-5f && std::isfinite(len))span=len;
        }
        const auto camera=view->getCameraController();
        for(int k=0;k<2;++k) {
            auto* s=symbol(k?"second":"first",k?Vec(26,149,96):Vec(28,100,220),false);
            const auto d=f[k+1].normalized();
            s->_vexter.append(at);
            if(!k){
                s->_pointIndex_size.push_back({0u,7.f});
                s->_txt_pos.push_back({road?QString("基准原点"):QString("轮心"),at});
            }
            if(!d.isNull()){
                const auto end=at+span*d;
                const auto side=Vec::crossProduct(d,std::abs(d.z())<.8f?Vec(0,0,1):Vec(0,1,0)).normalized();
                const auto side2=Vec::crossProduct(side,d);
                s->_vexter.append(end);s->_lineIndex.push_back(0);s->_lineIndex.push_back(1);
                for(auto v:{side,-side,side2,-side2}){
                    s->_lineIndex.push_back(1);s->_lineIndex.push_back(unsigned(s->_vexter.size()));
                    s->_vexter.append(end+span*(.055f*v-.14f*d));
                }
                const QString name=road?(k?"法向":"里程"):(k?"转向轴":"自转轴");
                // 沿视线的轴投影到原点时只保留原点标注，避免把两段文字叠在一起。
                auto visibleAxis=[&] {
                    if(!camera)return true;
                    const auto p=camera->worldToScreen(glm::vec3(at.x(),at.y(),at.z()));
                    const auto q=camera->worldToScreen(glm::vec3(end.x(),end.y(),end.z()));
                    return std::hypot(p.x-q.x,p.y-q.y)>36;
                };
                if(visibleAxis())s->_txt_pos.push_back({name,end});
            }
            ctrl->createSymbol(s);
        }
        ctrl->UpdateAllSymbol();view->updatePaint();
        view->setProperty("mxVehicleMeshPoints",count);
    }
    Scene interface(){
        Scene s;s.context=this;
        s.preview=[](void* p,int c,const Vec* grid,int n,const Vec* frame,bool road,int body){
            static_cast<Preview*>(p)->show(c,grid,n,frame,road,body);
        };
        s.pick=[](void* p,int dim,bool axis,Vec& out,QString& error){
            auto* self=static_cast<Preview*>(p);
            self->reset();
            return vehicleGeometryPick(self->ctx,dim,axis,out,error);
        };
        return s;
    }
};
}
namespace {
using Properties=QWidget*(*)(int,QWidget*,const QJsonArray*,const QJsonObject*,bool,int,QString*,MxPluginSdk::IVehicleWorkbench*);
namespace Objects=VehicleObjects;
// 模型号可能复用。保留原视口的弱引用，工程关闭后原面板不能写入新工程。
class VehicleOwner {
    QPointer<MechPreData::mViewportModel> viewport;
    Model* model;
public:
    const int modelId;
    explicit VehicleOwner(Model* md):viewport(MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()),
        model(md),modelId(md->getModelDataID()){}
    bool current()const{
        return viewport && viewport==MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()
            && viewport->getModelData()==model && model->getModelDataID()==modelId;
    }
};

class VehicleManager final:public PropertyDock {
    VehicleOwner owner;
    NativeMotionDocument doc;
    QComboBox* filter=new QComboBox;
    QLineEdit* search=new QLineEdit;
    QTableWidget* table=new QTableWidget(0,3);
    QPushButton *edit,*visibility,*del,*newRoad,*newTire,*bench;
    QLabel* status;
    int selected=-1,kind=0,orderBy=-1;
    Qt::SortOrder order=Qt::AscendingOrder;
    QString issue;
    QMap<int,QString> objectNames;
    void describe(){
        const auto item=Objects::find(Objects::rows(doc),selected);
        const bool valid=issue.isEmpty() && owner.current();
        const bool found=valid && table->selectionModel()->hasSelection() && item.value("kind")==kind;
        const bool visible=found && vehicleVisible(doc,selected);
        newRoad->setEnabled(valid);newTire->setEnabled(valid);
        edit->setEnabled(found);visibility->setEnabled(found);
        bench->setEnabled(found && kind==1);
        visibility->setText(!found || visible?"隐藏":"显示");
        visibility->setToolTip("只改变视口显示，保留求解设置。");
        del->setEnabled(false);
        del->setToolTip("删除所选对象，可在编辑记录中撤销。");
        if(!valid){status->setText(issue.isEmpty()?"工程已切换，请重新打开对象管理。":MxMateJoints::cleanLabel(issue,"对象无效。"));return;}
        if(!found){
            if(table->rowCount())status->clear();
            else status->setText(Objects::rows(doc).isEmpty()?"暂无轮胎或道面。":"未找到匹配的轮胎或道面。");
            return;
        }
        const auto refs=Objects::users(doc,item);
        del->setEnabled(refs.isEmpty());
        QStringList lines;
        QString state=item["enabled"].toBool(true)?"已启用":"已停用";
        if(kind==1){
            const auto params=item["params"].toObject();
            const int body=item["primaryBodyId"].toInt(-1),road=params["roadId"].toInt();
            if(!params["attachToBody"].toBool())state+=" · 仅单轮试验";
            else lines<<"车轮运动体  "+MxMateJoints::objectLabels(doc.collection("bodies"),"运动体").value(body,"未找到");
            lines<<(road==0?"道面  默认平面":"道面  "+objectNames.value(road,"未找到"));
        }
        lines.prepend(objectNames.value(selected)+" · "+state);
        if(!refs.isEmpty()){
            const auto names=MxMateJoints::cleanLabel(refs.join("、"),"其他对象");
            del->setToolTip("删除前请先修改以下引用。\n"+names);
            lines<<"引用  "+names;
        }
        status->setText(lines.join("\n"));
    }
    void refresh(){
        const QSignalBlocker blocked(table);
        issue=Objects::check(Objects::section(doc));
        objectNames=MxMateJoints::objectLabels(Objects::rows(doc),"车辆对象");
        QVector<QJsonObject> matches;
        const auto name=search->text().trimmed();
        const int type=filter->currentData().toInt();
        for(const auto& v:Objects::rows(doc)){
            const auto item=v.toObject();
            const int k=item["kind"].toInt();
            if((k==1 || k==2) && (!type || type==k) &&
               item["name"].toString().contains(name,Qt::CaseInsensitive))matches.append(item);
        }
        const auto label=[](const QJsonObject& row){return row.value("kind")==1?QString("轮胎"):QString("道面");};
        if(orderBy>=0){
            QCollator collator;collator.setNumericMode(true);collator.setCaseSensitivity(Qt::CaseInsensitive);
            const auto key=[&](const QJsonObject& row){return orderBy==0?row.value("name").toString():label(row);};
            std::stable_sort(matches.begin(),matches.end(),[&](const auto& a,const auto& b){
                const int cmp=collator.compare(key(a),key(b));
                return order==Qt::AscendingOrder?cmp<0:cmp>0;
            });
        }
        table->setRowCount(0);table->setRowCount(matches.size());
        for(int i=0;i<matches.size();++i){
            const auto& item=matches.at(i);
            const int id=item["id"].toInt(-1);
            const auto title=objectNames.value(id);
            auto* cell=new QTableWidgetItem(title);
            cell->setData(Qt::UserRole,id);cell->setData(Qt::UserRole+1,item["kind"].toInt());
            cell->setToolTip(title+"\n双击编辑，名称在模型树中按 F2 修改。");
            table->setItem(i,0,cell);
            table->setItem(i,1,new QTableWidgetItem(label(item)));
            table->setItem(i,2,new QTableWidgetItem(vehicleVisible(doc,id)?"显示":"隐藏"));
            if(id==selected && item["kind"]==kind)table->setCurrentCell(i,0);
        }
        const int h=MxFunctions::UiMetrics::controlHeight();
        table->setFixedHeight(h*(1+(matches.isEmpty()?1:qBound(6,matches.size(),10)))+2*table->frameWidth());
        describe();
    }
    void run(const QString& action){
        if(!isVisible() || !owner.current() || !issue.isEmpty()){describe();return;}
        if(action=="road" || action=="tire"){openAdvanced(action,window());return;}
        if(!table->selectionModel()->hasSelection())return;
        auto now=measurementDocument();
        const auto item=Objects::find(Objects::rows(now),selected);
        if(Objects::section(doc)!=Objects::section(now) || item.value("kind")!=kind ||
           vehicleVisible(doc,selected)!=vehicleVisible(now,selected)){
            doc=now;selected=-1;refresh();status->setText("对象已更改，请重新选择。");return;
        }
        if(action=="visibility"){
            setVehicleVisible(owner.modelId,selected,!vehicleVisible(now,selected));
        }else if(action=="delete"){
            const auto problem=Objects::remove(now,kind,selected);
            if(!problem.isEmpty()){doc=now;describe();status->setText(problem);return;}
            selected=-1;
            commitTrialEdit(activeMeasurementModel(),now,kind==1?"删除轮胎":"删除道面");
        }else{
            const auto command=action=="bench"?"bench:":kind==1?"tire:":"road:";
            openAdvanced(command+QString::number(selected),window());
        }
    }
public:
    explicit VehicleManager(Context& c):PropertyDock("车辆对象管理","mxVehicleManager"),owner(c.model),doc(c.doc){
        auto* box=section("轮胎与道面");
        filter->setObjectName("mxVehicleFilter");filter->setToolTip("按对象类型筛选。");
        filter->addItem("全部",0);filter->addItem("轮胎",1);filter->addItem("道面",2);
        search->setObjectName("mxVehicleSearch");search->setPlaceholderText("搜索名称");
        search->setClearButtonEnabled(true);search->setToolTip("按名称查找，忽略字母大小写。");
        auto* fields=new QHBoxLayout;fields->setSpacing(MxFunctions::UiMetrics::rowGap());
        fields->addWidget(filter,1);fields->addWidget(search,2);box->addRow(fields);
        const int h=MxFunctions::UiMetrics::controlHeight();
        table->setObjectName("mxVehicleTable");table->setHorizontalHeaderLabels({"名称","类型","视口"});
        table->setToolTip("选择一行查看关联，双击编辑。名称在模型树中按 F2 修改。");
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setWordWrap(false);table->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        table->verticalHeader()->hide();table->verticalHeader()->setMinimumSectionSize(h);
        table->verticalHeader()->setDefaultSectionSize(h);
        auto* header=table->horizontalHeader();header->setFixedHeight(h);
        header->setSectionResizeMode(0,QHeaderView::Stretch);header->setSectionsClickable(true);
        for(int i:{1,2}){header->setSectionResizeMode(i,QHeaderView::Fixed);header->resizeSection(i,2*h);}
        for(int i:{0,1})table->horizontalHeaderItem(i)->setToolTip("单击按"+table->horizontalHeaderItem(i)->text()+"排序。");
        box->addRow(table);
        auto button=[this](const QString& name,const QString& title,const QString& tip,const QString& action){
            auto* b=new QPushButton(title,this);b->setObjectName("mxVehicle"+name);b->setToolTip(tip);
            connect(b,&QPushButton::clicked,this,[this,action]{run(action);});return b;
        };
        edit=button("Edit","编辑","打开所选对象的属性。","edit");
        styleMotionPrimaryButton(edit);
        visibility=button("Visibility","隐藏","只改变视口显示。","visibility");
        del=button("Delete","删除","删除所选对象。","delete");
        box->addRow(line({edit,visibility,del},true));
        status=message(box,"mxVehicleStatus");
        newRoad=button("NewRoad","新建道面","在属性面板定义道面与高程。","road");
        newTire=button("NewTire","新建轮胎","在属性面板选择道面和车轮运动体。","tire");
        box->addRow(line({newRoad,newTire},true));
        bench=button("Bench","单轮试验台…","选择轮胎后打开试验台，检查轮胎特性。","bench");
        box->addRow(bench);
        connect(filter,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{refresh();});
        connect(search,&QLineEdit::textChanged,this,[this]{refresh();});
        connect(header,&QHeaderView::sectionClicked,this,[this,header](int col){
            if(col>1)return;
            order=orderBy==col && order==Qt::AscendingOrder?Qt::DescendingOrder:Qt::AscendingOrder;
            orderBy=col;header->setSortIndicator(col,order);header->setSortIndicatorShown(true);refresh();
        });
        connect(table,&QTableWidget::itemSelectionChanged,this,[this]{
            // Ctrl 取消选择时当前单元格仍可能有效，操作只作用于实际高亮的行。
            const auto rows=table->selectionModel()->selectedRows();
            auto* cell=rows.isEmpty()?nullptr:table->item(rows.first().row(),0);
            selected=cell?cell->data(Qt::UserRole).toInt():-1;
            kind=cell?cell->data(Qt::UserRole+1).toInt():0;describe();
        });
        connect(table,&QTableWidget::cellActivated,this,[this]{run("edit");});
        connect(MotionWorkbenchSignals::instance(),&MotionWorkbenchSignals::extendedDocumentChangedSig,this,[this](int id){
            if(id!=owner.modelId || !owner.current())return;
            if(const auto* rec=MotionModelStore::instance().findRecord(id)){doc=rec->extDoc;refresh();}
        });
        refresh();
    }
};

class VehicleProperties final:public QWidget,public VehiclePickers {
    Context ctx;
    VehicleOwner owner;
    Preview preview;
    Scene callbacks;
    bool road;
    int id;
    bool submitted=false;
    QPointer<QWidget> viewport;
    void fitDock(){
        if(!viewport || !isVisible())return;
        const int available=std::max(0,viewport->height()-2);
        if(minimumHeight()!=available)setMinimumHeight(available);
    }
    bool eventFilter(QObject* watched,QEvent* event)override{
        if(watched==viewport && event->type()==QEvent::Resize)fitDock();
        return QWidget::eventFilter(watched,event);
    }
    void showEvent(QShowEvent* event)override {
        QWidget::showEvent(event);
        for(auto* ancestor=parentWidget();ancestor;ancestor=ancestor->parentWidget()){
            if(auto* scroll=qobject_cast<QScrollArea*>(ancestor)) {
                if(viewport && viewport!=scroll->viewport())viewport->removeEventFilter(this);
                viewport=scroll->viewport();
                viewport->installEventFilter(this);
                fitDock();break;
            }
        }
    }
public:
    VehicleProperties(Context& c,bool isRoad,int row):ctx(c),owner(c.model),preview(ctx),callbacks(preview.interface()),road(isRoad),id(row){
        setObjectName("mxVehicleProperties");setWindowTitle(road?"道面模型":"轮胎模型");
        setProperty("entityId",id);setProperty("isRoad",road);
        preview.commonPickers=true;
    }
    const Scene* scene()const override{return &callbacks;}
    bool open(Properties create,const QJsonArray& bodies,const QJsonObject& source,QString& error) {
        auto* child=create(MxPluginSdk::kPluginSdkApiVersion,this,&bodies,&source,road,id,&error,this);
        if(!child)return false;
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(6,5,6,6);
        layout->addWidget(child,1);
        return true;
    }
    bool commit(const QJsonObject& section,QString& error)override{
        if(submitted || !isVisible() || !owner.current()){error="工程已切换，请重新打开。";return false;}
        auto now=measurementDocument();
        auto ext=now.root.value("pluginExtensions").toObject();
        if(ext.value("vehicle")!=ctx.doc.root.value("pluginExtensions").toObject().value("vehicle") ||
           now.collection("bodies")!=ctx.doc.collection("bodies") ||
           (!road && now.bodyPartBindings!=ctx.doc.bodyPartBindings)){
            error="轮胎、道面或运动体已更改，请重新打开。";return false;
        }
        error=Objects::merge(now,section,road?2:1,id);
        if(!error.isEmpty())return false;
        submitted=true;preview.reset();endPicking(this);
        auto* model=ctx.model;
        const auto what=QString(id<0?"新建":"修改")+(road?"道面":"轮胎");
        QPointer<VehicleProperties> guard(this);
        commitTrialEdit(model,now,what);
        if(guard && isVisible())cancel();
        return true;
    }
    void cancel()override{
        if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    }
    void hideEvent(QHideEvent* e)override{
        if(viewport){viewport->removeEventFilter(this);viewport.clear();}
        endPicking(this);preview.reset();QWidget::hideEvent(e);
    }
};
}
void openVehicleManager(Context& ctx){
    PropertyDock::dismiss();
    (new VehicleManager(ctx))->present();
}
void openVehicleProperties(QFunctionPointer create,Context& ctx,const QJsonArray& bodies,const QJsonObject& input,bool road,int id){
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    auto* panel=new VehicleProperties(ctx,road,id);QString error;
    if(panel->open(reinterpret_cast<Properties>(create),bodies,input,error))MotionPanelHub::instance()->mountMotionEditor(panel);
    else {delete panel;ctx.warn(error.isEmpty()?"无法打开车辆属性。":error);}
}
// 旧插件继续使用原入口，不更改载荷提供者或求解器接口。
bool invokeVehicleScene(QFunctionPointer function,Context& ctx,const QJsonArray& bodies,
                        QJsonObject& data,const QByteArray& action,int id,QString& issue){
    Preview preview(ctx);
    const auto scene=preview.interface();
    const auto ok=reinterpret_cast<Command>(function)(MxPluginSdk::kPluginSdkApiVersion,ctx.parent,&bodies,&data,
                                                      action.constData(),id,&issue,&scene);
    if(activeMeasurementModel()!=ctx.model){issue="工程已切换，未写入本次编辑。";return false;}
    return ok;
}
}
