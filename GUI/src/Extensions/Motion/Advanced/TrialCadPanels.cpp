#include "TrialPanels.h"
#include "TrialAssemblyMap.h"
#include "TrialAssemblyNames.h"
#include "TrialMates.h"
#include "MxMeasurementSurface.h"
#include "MxMotionCadLinks.h"
#include "NativePhysicalInput.h"
#include "MotionMeasurementPanels.h"
#include "mGeoManager.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mGeoPartManager.h"
#include "mGeoNeutralDataManager.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"
#include "TrialPropertyDock.h"
#include "TrialPressureSource.h"
#include "TrialMateOverlay.h"
#include "mMotionExprBuilderWidget.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QMouseEvent>
#include <QPointer>
#include <QSignalBlocker>

namespace MxMotionExt {
namespace {
using namespace MotionOcc;
using Assembly=MxGeo::MxAssemblyDocument;
}
QJsonObject advancedFeatureRef(ModelData::mModelData* model,int partId,int index,bool edge,QString& error) {
    if(!model){error="请先打开模型。";return {};}
    auto& rec=MotionModelStore::instance().ensure(model);
    Assembly ass;
    const auto path=MotionModelStore::resolveSourceCadPath(rec);
    if(!ass.load(path,rec.extDoc,error))return {};
    MxGeo::SmartPickHit hit;
    hit.instanceNodeId=hit.protoId=sourcePartMap(model,rec.extDoc).value(partId,0);
    hit.subShapeIndex=index;
    hit.topoKind=edge?MxGeo::TopoKind::Edge:MxGeo::TopoKind::Face;
    const auto ref=MxMotionCore::measurementFeatureReference(ass,hit,edge);
    if(ref.isEmpty())error="无法确认所选几何的零件或拓扑编号。请检查 STEP 来源和模型绑定。";
    return ref;
}
void applyAdvancedAssembly(ModelData::mModelData* md,const NativeMotionDocument& doc,const NativeMotionDocument& previous) {
    if(!md || !md->getGeoManager() || !md->getGeoEngineDataMgr())return;
    if(doc.root["assemblyPositions"]==previous.root["assemblyPositions"] &&
       doc.root["assemblyOffsets"]==previous.root["assemblyOffsets"] &&
       doc.root["assemblyDatums"]==previous.root["assemblyDatums"] &&
       doc.root["geometryExchange"].toObject()["jointPlacements"].toArray().isEmpty() &&
       previous.root["geometryExchange"].toObject()["jointPlacements"].toArray().isEmpty())return;
    const auto map=sourcePartMap(md,doc);
    MxGeo::Poses old,next;
    QString error;
    if(!MxGeo::solveMates(previous,map.size(),old,error) ||
       !MxGeo::solveMates(doc,map.size(),next,error) || old==next) return;
    auto* mgr=md->getGeoManager()->getGeoPartMgr();
    auto* data=mgr?mgr->dataManager():nullptr;
    if(!data)return;
    auto ids=old.keys().toSet();ids.unite(next.keys().toSet());
    bool moved=false;
    for(int pid:ids) {
        if(next.value(pid)==old.value(pid))continue;
        const auto move=next.value(pid)*old.value(pid).inverted();
        int live=map.key(pid,-1);
        auto* part=data->findPart(live);
        if(!part)continue;
        QMatrix4x4 parent;
        QSet<int> seen;
        auto* at=part;
        while(at && !at->parentId().empty()) {
            int p=at->parentId().front();if(seen.contains(p))break;
            seen.insert(p);at=data->findPart(p);if(!at)break;
            const auto matrix=at->localTransform().matrix();
            if(std::abs(matrix[15])<1.e-10)continue;
            QMatrix4x4 m;
            for(int r=0;r<4;++r)for(int c=0;c<4;++c)m(r,c)=float(matrix[4*r+c]);
            parent=m*parent;
        }
        bool invertible=false;
        const auto delta=parent.inverted(&invertible)*move*parent;
        if(!invertible)continue;
        auto matrix=part->localTransform().matrix();
        if(std::abs(matrix[15])<1.e-10)matrix={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        // 父装配可能已有转角。先把世界空间的增量映射到父坐标，再左乘原局部位姿。
        const auto original=matrix;
        // 交换文件已烘焙装配位置时，直接重建绝对位姿。避免撤销时浮点逆变换累积漂移。
        bool absolute=parent.isIdentity();
        for(int i=0;i<4;++i)for(int j=0;j<4;++j)
            if(std::abs(original[4*i+j]-double(old.value(pid)(i,j)))>1.e-10)absolute=false;
        for(int i=0;i<4;++i) for(int j=0;j<4;++j) {
            if(absolute){matrix[4*i+j]=double(next.value(pid)(i,j));continue;}
            matrix[4*i+j]=0.;
            for(int k=0;k<4;++k) matrix[4*i+j]+=double(delta(i,k))*original[4*k+j];
        }
        moved=true;
        part->setLocalTransform(GeoNeutralData::GN_Transform(matrix));
        EventDispatcher::mGeoTessellationRequest req;
        req.partID=uint64_t(live);req.forceUpdate=true;
        const auto tess=md->getGeoEngineDataMgr()->engine().partTessellation(req);
        if(tess.succeeded() && !tess.mesh.globalPoints.empty())part->setGeoDiscreteData(tess.mesh);
        md->getGeoManager()->syncMeshEntityFromGN(live,true);
    }
    if(!moved)return;
    auto& rec=MotionModelStore::instance().ensure(md);
    rec.partBBoxSigCache.clear();
    // 全部退回初始位置时也要清除之前的非单位矩阵快照。
    auto fields=rec.extDoc.root["motionData"].toObject();
    fields.remove("cadPartWorldTransforms");
    rec.extDoc.root["motionData"]=fields;
    captureCadAssemblyTransforms(md,rec);
    if(auto* view=MechPreData::mViewportModelManager::getInstance()->getViewportModel(md->getModelDataID()))
        view->updateAllGeoModelOperate();
}

namespace Trial {
namespace {
class PressurePanel final : public PropertyDock {
    using View=mxr::CCSMRendWidget;
    using Builder=MechMainWindow::mMotionExprBuilderWidget;
    Model* model;
    QPointer<View> view;
    QPointer<MateOverlay> overlay;
    const NativeMotionDocument doc;
    const QString path,project;
    NativeMotionDocument bound;
    std::shared_ptr<PressureSource> source;
    QMap<int,int> liveToSlot;
    QTimer hover;
    QPoint start,cursor;
    bool pressed=false,ready=false;
    Fold *target,*definition,*result;
    QComboBox *loads,*faces,*mode;
    QLineEdit* input;
    Builder* formula;
    QCheckBox* reverse;
    QPushButton *pick,*accept,*convert;
    QLabel *preview,*status;

    bool current() const {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        return view && vm && vm->getModelData()==model && vm->getPreRenderWidget()==view &&
            !MotionPanelHub::instance()->isImportingMotionJson() && mxMotionRecord(model).lastProjectOrJsonPath==project;
    }
    int editing() const {return loads->currentData().toInt();}
    int body(int i) const {return faces->itemData(i,Qt::UserRole+1).toInt();}
    QJsonObject reference(int i) const {return faces->itemData(i,Qt::UserRole+2).toJsonObject();}
    // 提示与预览同时出现时，折叠组不能挤掉方向行。
    void fitMessage(QLabel* label) {
        const int h=label->text().isEmpty()?0:label->heightForWidth(std::max(1,label->width()));
        if(h>=0 && h!=label->minimumHeight()){
            label->setMinimumHeight(h);
            result->refreshLayout();
        }
    }
    void report(const QString& text,bool valid=false) {
        accept->setEnabled(valid);
        convert->setEnabled(valid && doc.entity("vectorForces",editing()).contains("pressureFace"));
        status->setText(text);status->setToolTip(text);
        result->setRowVisible(status,!text.isEmpty());
        fitMessage(status);
        result->refreshLayout();
    }
    void stopHover() {
        hover.stop();
        if(overlay)overlay->clear(2);
    }
    void stopPick() {
        pressed=false;stopHover();
        const QSignalBlocker quiet(pick);
        pick->setChecked(false);pick->setText("拾取平面");
    }
    void invalidate(const QString& why) {
        ready=false;setProperty("ready",false);
        stopPick();if(overlay)overlay->hide();
        target->setEnabled(false);definition->setEnabled(false);
        result->setRowVisible(preview,false);
        report(why);result->setExpanded(true);
    }
    void mark(int side,const QJsonObject& row) {
        if(!overlay || !isVisible() || !current())return;
        const auto ref=row["pressureFace"].toObject();
        const int slot=ref["nodeId"].toInt();
        const auto pose=source->assembly.effectiveWorldMatrix(slot),inverse=pose.inverted();
        auto xyz=[](QJsonObject p){return QVector3D(float(p["x"].toDouble()),float(p["y"].toDouble()),float(p["z"].toDouble()));};
        MateAnchor f{slot,2,ref["faceId"].toInt(),inverse.map(xyz(row["actionPoint"].toObject())),
                     inverse.mapVector(xyz(row["direction"].toObject())),FeatureKind::Plane};
        overlay->mark(side,f,source->assembly,pose);
    }
    void choose(const QPoint& pos,bool hovering) {
        if(!ready || !isVisible() || !pick->isChecked() || !pick->isVisible() || !current() ||
           QApplication::activeModalWidget() || QApplication::activePopupWidget() ||
           qApp->property("mxTrialPicking").toBool())return;
        int index=-1;
        const int slot=view->rect().contains(pos)?liveToSlot.value(placementTopologyAt(view,pos,2,index),0):0;
        const int i=slot>0 && index>0?faces->findData(source->assembly.featureSignature(slot,index,false)):-1;
        QJsonObject row{{"pressureMPa",0.}};
        QString error;
        if(i<0 || !source->resolve(bound,body(i),reference(i),reverse->isChecked(),row,error)){
            stopHover();
            if(!hovering){
                if(i<0)error=slot<=0?"未拾取到面。":"请选择已绑定到刚性运动体的平面。";
                report(error+" 按 Esc 保留原选择。");
            }
            return;
        }
        if(hovering){mark(2,row);return;}
        // 再次选中同一面也要结束拾取。无效命中或 Esc 都保留原选择。
        stopPick();
        if(faces->currentIndex()==i)refresh();else faces->setCurrentIndex(i);
    }
    bool eventFilter(QObject* obj,QEvent* event) override {
        const auto type=event->type();
        if(type==QEvent::Resize && (obj==preview || obj==status)){
            fitMessage(static_cast<QLabel*>(obj));return false;
        }
        const bool key=type==QEvent::KeyPress || type==QEvent::ShortcutOverride;
        if(!key && type!=QEvent::MouseButtonPress && type!=QEvent::MouseButtonRelease &&
           type!=QEvent::MouseButtonDblClick && type!=QEvent::MouseMove && type!=QEvent::Leave)return false;
        if(!isVisible() || !isEnabled() || QApplication::activeModalWidget() ||
           QApplication::activePopupWidget() || qApp->property("mxTrialPicking").toBool())return false;
        const bool over=view && (obj==view || obj==view->getOsgWidget());
        if(key){
            auto* w=qobject_cast<QWidget*>(obj);
            if((!over && (!w || (w!=this && !isAncestorOf(w)))) ||
               static_cast<QKeyEvent*>(event)->key()!=Qt::Key_Escape)return false;
            event->accept();
            if(type==QEvent::KeyPress){
                if(pick->isChecked()){stopPick();refresh();}
                else dismiss();
            }
            return true;
        }
        if(!over || !ready || !pick->isChecked() || !pick->isVisible() || !current())return false;
        if(type==QEvent::Leave){pressed=false;stopHover();return false;}
        auto* mouse=static_cast<QMouseEvent*>(event);
        if(mouse->modifiers() || (mouse->buttons()&(Qt::MiddleButton|Qt::RightButton))){
            pressed=false;stopHover();return false;
        }
        const auto pos=view->mapFromGlobal(mouse->globalPos());
        if(type==QEvent::MouseMove){
            if(!pressed && !mouse->buttons()){cursor=pos;if(!hover.isActive())hover.start();}
            return pressed;
        }
        if(mouse->button()!=Qt::LeftButton)return false;
        stopHover();
        if(type==QEvent::MouseButtonDblClick)return true;
        if(type==QEvent::MouseButtonPress){
            pressed=true;start=pos;view->setFocus(Qt::MouseFocusReason);return true;
        }
        if(!pressed)return false;
        pressed=false;
        if((pos-start).manhattanLength()<QApplication::startDragDistance())choose(pos,false);
        return true;
    }
    void hideEvent(QHideEvent* e) override {
        stopPick();if(overlay)overlay->hide();
        QWidget::hideEvent(e);
    }
    void showEvent(QShowEvent* e) override {
        QWidget::showEvent(e);refresh();
    }
    bool draft(const NativeMotionDocument& mapped,QJsonObject& row,QString& why) const {
        const int i=faces->currentIndex();
        row=mapped.entity("vectorForces",editing());
        if(i<0){
            why=row.contains("pressureFace")?"原受压面或所属运动体已改变，请重新选面。":
                "请在视口拾取一个平面，或从受压面列表中选择。";
            return false;
        }
        if(editing()<0){
            int id=1;
            for(const auto* group:{"vectorForces","scalarForces","scalarTorques","threePointForces","threePointTorques"})
                id=std::max(id,nextExtendedEntityId(mapped,group));
            row={{"id",id},{"enabled",true},{"name",QString("平面压力-%1").arg(id)}};
        }else if(row.isEmpty() || row["loadType"]=="Aerodynamic"){
            why="原载荷已更改，请重新打开平面压力。";return false;
        }else if(!row.contains("pressureFace")){
            for(const auto* key:{"actionPointMode","velocityCurve","velocityCurveLaw","cadReferences","offset"})row.remove(key);
        }
        if(mode->currentIndex()==1){
            const auto expression=formula->expression();
            if(!usesPhysicalInput(expression) && !checkModelFormula(expression,"MPa",false,false,why))return false;
            row["magnitudeMode"]="Expression";row["pressureExpression"]=expression;row.remove("pressureMPa");
        }else{
            double v=0.;
            if(!parsePhysicalValue(input->text(),"MPa",v,why))return false;
            row["magnitudeMode"]="Constant";row["pressureMPa"]=v;row.remove("pressureExpression");
        }
        return source->resolve(mapped,body(i),reference(i),reverse->isChecked(),row,why);
    }
    void refresh() {
        if(!ready)return;
        if(!current()){invalidate("工程已切换，请重新打开平面压力。");return;}
        faces->setToolTip(faces->currentIndex()<0?"选择零件的受压面，也可在视口拾取。":
            faces->currentData(Qt::ToolTipRole).toString());
        const bool picking=pick->isChecked();
        const QString hint="在视口单击受压平面。按 Esc 保留原选择。";
        QJsonObject row;QString why;
        if(!draft(bound,row,why)){
            if(overlay)overlay->clear(0);
            preview->clear();result->setRowVisible(preview,false);report(picking?hint:why);return;
        }
        mark(0,row);
        auto xyz=[](QJsonObject point){
            QStringList parts;
            for(const auto* key:{"x","y","z"}){
                const double v=point[key].toDouble();
                parts.append(QString::number(std::abs(v)<1.e-10?0.:v,'g',7));
            }
            return "("+parts.join(", ")+")";
        };
        const auto area=QString::number(row["pressureAreaMm2"].toDouble(),'g',9);
        const auto force=mode->currentIndex()?QString("压力 × %1 mm²").arg(area):
            QString("%1 N").arg(row["magnitude"].toDouble(),0,'g',9);
        const auto normal=reverse->isChecked()?"向外":"向内";
        preview->setText(QString("净面积  %1 mm²\n合力  %2\n形心  %3 mm\n方向  %4  %5")
            .arg(area,force,xyz(row["actionPoint"].toObject()),normal,xyz(row["direction"].toObject())));
        preview->setToolTip(QString("初始装配坐标。孔洞不计入净面积，合力作用于形心并随运动体转动。")+
            (mode->currentIndex()?"\n合力 (N)  "+row["expression"].toString():QString()));
        result->setRowVisible(preview,true);
        fitMessage(preview);
        if(picking){report(hint);return;}
        report(editing()>=0 && !doc.entity("vectorForces",editing()).contains("pressureFace")?
            "确定后，面压将替换原矢量力的作用点、方向、幅值和速度曲线。":"",true);
    }
    void submit(bool toVector) {
        if(!ready || pick->isChecked() || !isVisible())return;
        if(!current()){invalidate("工程已切换，请重新打开平面压力。");return;}
        auto now=measurementDocument();
        bool stale=now.baseDirectory!=doc.baseDirectory || now.bodyPartBindings!=doc.bodyPartBindings ||
            sourcePartMap(model,now)!=liveToSlot || now.collection("bodies")!=doc.collection("bodies") ||
            (editing()>=0 && now.entity("vectorForces",editing())!=doc.entity("vectorForces",editing()));
        for(auto key:{"geometryExchange","assemblyOffsets","assemblyPositions","assemblyDatums"})
            stale=stale || now.root.value(key)!=doc.root.value(key);
        if(stale || !source->matches(path)){
            invalidate("装配、几何文件或原载荷已更改，请重新打开平面压力。");return;
        }
        // 拾取使用 STEP 实体顺序，提交仍保留当前工程的部件编号和其他编辑。
        auto mapped=now;mapped.bodyPartBindings=bound.bodyPartBindings;
        QJsonObject row;QString why;
        if(!draft(mapped,row,why)){report(why);return;}
        if(toVector){
            if(!now.entity("vectorForces",editing()).contains("pressureFace"))return;
            for(const auto* key:{"pressureFace","pressureAreaMm2","pressureMPa","pressureReverse","pressureExpression"})
                row.remove(key);
        }
        updateRow(now,"vectorForces",row);
        ready=false;stopPick();if(overlay)overlay->hide();
        QPointer<PressurePanel> guard(this);
        commitTrialEdit(model,now,toVector?"平面压力转为等效矢量力":"平面压力");
        if(guard && isVisible() && current())dismiss();
    }
    void updateMode() {
        const bool expression=mode->currentIndex()==1;
        definition->setRowVisible(input,!expression);input->setEnabled(!expression);
        definition->setRowVisible(formula,expression);formula->setEnabled(expression);
        definition->refreshLayout();
    }
    void restore() {
        stopPick();
        const auto row=doc.entity("vectorForces",editing());
        const auto ref=row["pressureFace"].toObject();
        int i=faces->findData(ref["signature"].toString());
        if(i>=0 && (body(i)!=row["bodyId"].toInt(-1) || reference(i)["nodeId"]!=ref["nodeId"] ||
                    reference(i)["faceId"]!=ref["faceId"]))i=-1;
        const QSignalBlocker a(mode),b(input),c(reverse),d(faces);
        faces->setCurrentIndex(i);
        reverse->setChecked(row["pressureReverse"].toBool());
        input->setText(QString::number(row["pressureMPa"].toDouble(.01),'g',15));
        formula->setExpression(row["pressureExpression"].toString());
        mode->setCurrentIndex(row.contains("pressureFace") && row["magnitudeMode"]=="Expression"?1:0);
        updateMode();
        result->setRowVisible(convert,row.contains("pressureFace"));
        refresh();
    }
    void loaded() {
        if(!source->error.isEmpty()){invalidate(source->error);return;}
        if(!current()){invalidate("工程已切换，请重新打开平面压力。");return;}
        QString why;
        liveToSlot=sourcePartMap(model,doc);
        if(!sourceBindings(model,bound,source->assembly,why)){invalidate(why);return;}
        const QSignalBlocker quiet(faces);
        const auto partNames=assemblyNames(source->assembly);
        const auto bodyNames=MxMateJoints::objectLabels(bound.collection("bodies"),"运动体");
        for(auto it=bound.bodyPartBindings.cbegin();it!=bound.bodyPartBindings.cend();++it){
            const auto owner=bound.entity("bodies",it.key());
            if(owner.isEmpty() || !owner["enabled"].toBool(true))continue;
            for(int slot:it.value()){
                QMap<int,QString> faceNames;
                const auto planes=source->planes.value(slot);
                for(int index:planes)faceNames.insert(index,"平面");
                faceNames=MxMateJoints::distinctLabels(faceNames);
                for(int index:planes){
                    const auto ref=source->reference(slot,index);
                    const int i=faces->count();
                    const auto title=partNames.value(slot,"零件")+" · "+faceNames.value(index);
                    faces->addItem(title,ref["signature"].toString());
                    faces->setItemData(i,it.key(),Qt::UserRole+1);
                    faces->setItemData(i,ref,Qt::UserRole+2);
                    faces->setItemData(i,bodyNames.value(it.key())+"\n"+title,Qt::ToolTipRole);
                }
            }
        }
        if(!faces->count()){invalidate("没有可用的受压面，请先将含平面的 STEP 实体绑定到刚性运动体。");return;}
        compact(faces);
        target->setEnabled(true);definition->setEnabled(true);
        ready=true;restore();setProperty("ready",ready);
    }
public:
    PressurePanel(Context& ctx,int initial,View* surface):
        PropertyDock("平面压力","mxPlanarPressure"),model(ctx.model),view(surface),doc(ctx.doc),
        path(ctx.stepFile()),project(ctx.rec.lastProjectOrJsonPath),bound(doc) {
        target=section("平面压力");
        loads=new QComboBox(this);loads->setObjectName("mxPressureRecord");loads->addItem("新建压力",-1);
        const auto names=MxMateJoints::objectLabels(doc.collection("vectorForces"),"平面压力");
        for(const auto& value:doc.collection("vectorForces")){
            const auto force=value.toObject();
            const int id=force["id"].toInt(-1);
            if(id>=0 && force["loadType"]!="Aerodynamic" && (force.contains("pressureFace") || id==initial))
                loads->addItem(names.value(id),id);
        }
        loads->setCurrentIndex(initial==-2?(loads->count()>1?1:0):loads->findData(initial));
        loads->setEnabled(initial<0);
        loads->setToolTip(initial>=0?"正在编辑所选载荷，保留原名称。":"选择已有载荷，或新建自动命名的平面压力。");
        target->addRow("载荷",loads);
        faces=new QComboBox(this);faces->setObjectName("mxPressureFace");
        target->addRow("受压面",faces);
        pick=new QPushButton("拾取平面",this);pick->setObjectName("mxPickPressureFace");
        pick->setCheckable(true);pick->setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
        pick->setToolTip("在视口中单击已绑定到刚性运动体的平面。按 Esc 退出拾取。");
        reverse=new QCheckBox("反向",this);reverse->setObjectName("mxPressureReverse");
        reverse->setToolTip("默认沿面法向压向实体。勾选后正压力指向外侧。");
        target->addRow(line({pick,reverse},true));

        definition=section("压力定义");
        mode=new QComboBox(this);mode->setObjectName("mxPressureDefinition");mode->addItems({"常量","函数"});
        mode->setToolTip("整个受压面采用同一压力值。函数输出的单位为 MPa。");
        definition->addRow("定义方式",mode);
        input=new QLineEdit(this);input->setObjectName("mxPressureValue");
        input->setToolTip("输入非负压力。默认单位为 MPa，也可输入 10 kPa。");
        definition->addRow("压力 (MPa)",input);
        formula=new Builder(this);formula->setObjectName("mxPressureFormula");
        formula->setUnit("MPa");formula->setProperty("mxPreferVariables",true);
        definition->addRow(formula);
        mode->setCurrentIndex(0);updateMode();

        result=section("等效合力");
        preview=message(result,"mxPressurePreview");result->setRowVisible(preview,false);
        status=message(result,"mxPressureStatus");
        convert=new QPushButton("转为等效矢量力",this);convert->setObjectName("mxPressureToVector");
        convert->setToolTip("保留当前随体合力及作用点，解除与受压面的关联。可撤销。");
        result->addRow(convert);result->setRowVisible(convert,false);
        auto* cancel=new QPushButton("取消",this);cancel->setObjectName("mxPressureCancel");
        cancel->setToolTip("放弃本次修改并退出拾取。");
        accept=new QPushButton("确定",this);accept->setObjectName("mxPressureAccept");
        accept->setToolTip("保存平面压力并关闭面板。可撤销。");styleMotionPrimaryButton(accept);
        result->addRow(line({cancel,accept},true));
        target->setEnabled(false);definition->setEnabled(false);
        report("正在读取装配平面…");
        connect(cancel,&QPushButton::clicked,this,[]{dismiss();});
        connect(accept,&QPushButton::clicked,this,[this]{submit(false);});
        connect(convert,&QPushButton::clicked,this,[this]{submit(true);});
        connect(loads,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{restore();});
        connect(faces,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{stopPick();refresh();});
        connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{stopPick();updateMode();refresh();});
        connect(input,&QLineEdit::textChanged,this,[this]{refresh();});
        connect(formula,&Builder::expressionChanged,this,[this]{refresh();});
        connect(reverse,&QCheckBox::toggled,this,[this]{refresh();});
        connect(pick,&QPushButton::toggled,this,[this](bool on){
            pressed=false;stopHover();
            pick->setText(on?"取消拾取":"拾取平面");
            refresh();
            if(on && current())view->setFocus(Qt::OtherFocusReason);
        });
        connect(target,&Fold::foldExpandChanged,this,[this](bool open){
            if(!open && pick->isChecked()){stopPick();refresh();}
        });
        overlay=new MateOverlay(surface);overlay->setObjectName("mxPressureOverlay");
        hover.setSingleShot(true);hover.setInterval(80);
        connect(&hover,&QTimer::timeout,this,[this]{choose(cursor,true);});
        qApp->installEventFilter(this);
        if(loads->currentIndex()<0){invalidate("未找到所选矢量力，请重新选择。");return;}
        auto* watcher=new QFutureWatcher<std::shared_ptr<PressureSource>>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher]{
            source=watcher->result();watcher->deleteLater();loaded();
        });
        watcher->setFuture(QtConcurrent::run([file=path,snapshot=doc]{return PressureSource::read(file,snapshot);}));
    }
    ~PressurePanel() override {
        qApp->removeEventFilter(this);delete overlay.data();
    }
};
}
void pressurePanel(Context& ctx,int initial) {
    if(MotionPanelHub::instance()->isImportingMotionJson())return;
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm || vm->getModelData()!=ctx.model || !vm->getPreRenderWidget())return;
    auto* panel=new PressurePanel(ctx,initial,vm->getPreRenderWidget());
    panel->present(false);
}
}
}
