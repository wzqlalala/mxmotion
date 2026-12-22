#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "TrialAssemblyMap.h"
#include "TrialAssemblyNames.h"
#include "TrialReferenceGeometry.h"
#include "MotionMeasurementPanels.h"
#include "MotionExtentFit.h"
#include "NativePhysicalInput.h"
#include "NativeCableStudy.h"
#include "mMeshData.h"
#include <Bnd_Box.hxx>
#include <BRepCheck_Analyzer.hxx>
#include "MotionPickRay.h"
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <TopoDS.hxx>
#include <gp_Lin.hxx>
#include <BRepBndLib.hxx>
#include <QTreeWidget>
#include <QJsonDocument>
#include <QMenu>
#include <QScrollArea>
#include "TrialPropertyDock.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QProgressBar>
#include <QApplication>
#include <QPointer>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QTextBrowser>
#include <cmath>
#include <algorithm>

namespace MxMotionExt::Trial {
using namespace MxMotionCore;
namespace {
using Doc=MotionOcc::NativeMotionDocument;
using V=MotionOcc::Vector3d;
using Assembly=MxGeo::MxAssemblyDocument;
bool center(const NativeMotionInput& input,int id,V& out) {
    out={};if(id<0)return true;
    for(const auto& b:input.bodies)if(b.body.id==id){out=b.properties.centerMm;return true;}
    return false;
}
// 在零件初始几何中求拾取射线与真实裁剪面的交点，避免把显示三角片的插值点当成面上点。
bool pickedAnchor(const Assembly& a,int slot,int dim,int index,const MotionPickRay& ray,bool snap,
                  QVector3D& point,QString& why) {
    if(dim==0)return pathAnchor(a,slot,dim,index,true,point,why);
    const auto* item=a.node(slot);
    if(!item || index<1 || index>(dim==1?item->edgeMap.Extent():item->faceMap.Extent())) {
        why="几何已变化，请重新拾取。";return false;
    }
    try {
        const auto& shape=dim==1?item->edgeMap(index):item->faceMap(index);
        if(snap){
            if(dim==1 && BRepAdaptor_Curve(TopoDS::Edge(shape)).GetType()==GeomAbs_Circle)
                return pathAnchor(a,slot,dim,index,true,point,why);
            if(dim==2){
                const auto kind=BRepAdaptor_Surface(TopoDS::Face(shape)).GetType();
                if(kind==GeomAbs_Cylinder || kind==GeomAbs_Cone || kind==GeomAbs_Sphere)
                    return pathAnchor(a,slot,dim,index,true,point,why);
            }
        }
        const auto partPose=a.effectiveWorldMatrix(slot);
        bool ok=false;
        const auto inverse=(ray.bodyPose*partPose).inverted(&ok);
        const auto start=inverse.map(ray.origin);
        const auto dir=inverse.mapVector(ray.direction).normalized();
        if(!ok || !std::isfinite(start.lengthSquared()) || !(dir.lengthSquared()>.99f)) {
            why="当前视图无法计算测点，请复位后重试。";return false;
        }
        Bnd_Box bounds;BRepBndLib::Add(shape,bounds,false);
        if(bounds.IsVoid() || bounds.IsOpen()){why="所选几何没有有限边界。";return false;}
        const auto lo=bounds.CornerMin(),hi=bounds.CornerMax();
        const auto o=gp_Pnt(start.x(),start.y(),start.z());
        const auto u=gp_Dir(dir.x(),dir.y(),dir.z());
        const auto mid=gp_Pnt((lo.XYZ()+hi.XYZ())*.5);
        const double depth=gp_Vec(o,mid).Dot(gp_Vec(u)),r=1.+lo.Distance(hi);
        const auto accept=[&](const gp_Pnt& p){
            point=partPose.map(QVector3D(float(p.X()),float(p.Y()),float(p.Z())));
            return std::isfinite(point.lengthSquared());
        };
        if(dim==2){
            IntCurvesFace_ShapeIntersector solver;solver.Load(shape,1.e-7);
            solver.Perform(gp_Lin(o,u),depth-r,depth+r);
            if(solver.IsDone() && solver.NbPnt()>0) {
                int first=1;
                for(int i=2;i<=solver.NbPnt();++i)
                    if(solver.WParameter(i)<solver.WParameter(first))first=i;
                return accept(solver.Pnt(first));
            }
        }
        // 圆弧轮廓和边允许数个像素的点击误差，但回填点始终在所选边或面上。
        auto path=BRepBuilderAPI_MakeEdge(o.Translated(gp_Vec(u)*(depth-r)),o.Translated(gp_Vec(u)*(depth+r))).Edge();
        BRepExtrema_DistShapeShape distance(path,shape);
        if(distance.IsDone() && distance.NbSolution() && std::isfinite(ray.pixelMm) &&
           distance.Value()<=std::max(1.e-4,(dim==1?10.:3.)*ray.pixelMm)){
            int first=1;
            for(int i=2;i<=distance.NbSolution();++i)
                if(gp_Vec(o,distance.PointOnShape2(i)).Dot(gp_Vec(u))<gp_Vec(o,distance.PointOnShape2(first)).Dot(gp_Vec(u)))first=i;
            return accept(distance.PointOnShape2(first));
        }
        why="点击位置未落在所选边或面上。请放大后重试。";
        return false;
    }catch(const Standard_Failure&){why="当前几何无法定位测点，请重新拾取。";return false;}
}
struct SourceParts {
    QMap<int,int> live;
    QSet<int> flex;
    QSet<int> hidden,selected;
    bool visibleOnly=true;
    int method=0,cable=-1;
    bool check=false;
    double ratio=.01;
    SweepOptions options;
    bool collect(const Assembly& assembly,const NativeMotionInput& input,const RigidResult& result,
                 ReferenceGeometry& item,QString& error,const GeometryProgress& callback) {
        const int ref=options.reference;
        if(flex.contains(ref)){error="请选择刚性参考系。";return false;}
        if(method==3) {
            options.cellRatio=ratio;
            item.body=-1;
            return buildCableSweep(result,input.document,cable,options,item.sweep,error,callback);
        }
        auto doc=input.document;
        if(!live.isEmpty() && live.size()!=int(assembly.instances.size())){
            error="源几何与当前装配的实体数不同，请重新核对零件绑定。";return false;
        }
        if(method==1 && selected.isEmpty()){error="请先勾选或从模型中拾取零件。";return false;}
        QStringList ignored;
        const auto bodyNames=MxMateJoints::objectLabels(doc.collection("bodies"),"运动体");
        const auto partNames=assemblyNames(assembly);
        QSet<int> bound;
        QMap<int,QVector<int>> groups;
        for(auto b=doc.bodyPartBindings.begin();b!=doc.bodyPartBindings.end();++b){
            const auto id=b.key();
            for(int& part:b.value()){
                const int slot=live.isEmpty()?part:live.value(part,-1);
                part=slot;
                const auto name=partNames.value(slot,"零件");
                if(!assembly.node(slot)){error=bodyNames.value(id,"运动体")+" 的零件引用失效。";return false;}
                if(bound.contains(slot)){error=name+" 绑定了多个运动体。";return false;}
                bound.insert(slot);
                if((method==0 && id!=options.body) || (method==1 && !selected.contains(slot)))continue;
                if(id==ref){ignored<<name+"（参考体）";continue;}
                if(visibleOnly && hidden.contains(slot)){ignored<<name+"（隐藏）";continue;}
                if(flex.contains(id)){ignored<<name+"（柔性体）";continue;}
                groups[id].append(slot);
            }
        }
        if(method==2)for(const auto& b:input.bodies)if(!doc.bodyPartBindings.contains(b.body.id) || doc.bodyPartBindings[b.body.id].isEmpty())
            ignored<<bodyNames.value(b.body.id,"运动体")+"（无几何）";
        for(int slot:selected-bound)ignored<<partNames.value(slot,"零件")+"（未绑定）";
        if(groups.isEmpty()){error="没有可生成包络的刚性零件。"+ignored.join("、");return false;}
        std::vector<SweepSource> sources;
        for(auto it=groups.cbegin();it!=groups.cend();++it){
            auto partDoc=doc;
            partDoc.bodyPartBindings[it.key()]=it.value();
            V pos{};
            if(!center(input,it.key(),pos)){error="本次计算缺少 "+bodyNames.value(it.key(),"运动体")+" 的初始质心。";return false;}
            SweepSource value;value.body=it.key();
            QStringList ids;for(int i:it.value())ids<<QString::number(i);
            value.name=QString("B%1 [%2]").arg(it.key()).arg(ids.join(','));
            if(!bodyLocalShape(assembly,partDoc,it.key(),pos,value.local,error))return false;
            sources.emplace_back(std::move(value));
        }
        options.cellRatio=ratio;
        options.skipStationary=true;
        if(check && !bodyLocalShape(assembly,doc,ref,item.at,options.obstacle,error))return false;
        if(!buildMotionSweep(sources,result,options,item.sweep,error,callback))return false;
        item.body=sources.size()==1?sources.front().body:-1;
        item.sweep.skipped+=ignored;
        return true;
    }
};

QString detailText(const ReferenceGeometry& g,const QMap<int,QString>& bodyNames) {
    if(!g.envelope)return QString("%1 个测点，拟合圆弧 %2 段、直线 %3 段，最大误差 %4 mm。")
           .arg(g.path.points.size()).arg(g.path.arcs).arg(g.path.segments).arg(g.path.maxFitErrorMm,0,'g',7);
    const auto& s=g.sweep;
    QString message=QString("%1 个运动体，%2 个姿态\n网格 %3 mm，体积 %4 mm³")
        .arg(s.included.size()).arg(s.poses).arg(s.cellMm).arg(s.volumeMm3,0,'g',9);
    if(s.cableId>=0) {
        message=QString("%1 帧，区间采样 %2 次\n网格边长  %3 mm\n估算体积  %4 mm³")
            .arg(g.last-g.first+1).arg(s.poses).arg(s.cellMm,0,'g',6).arg(s.volumeMm3,0,'g',7);
        if(s.cableCircumscribed)message+="\n矩形按外接圆估算";
        if(s.cableVisualDiameterMm>0.)message+=QString("\n检查外径  %1 mm").arg(s.cableDiameterMm,0,'g',7);
    }
    if(s.checked)message+=s.intersection?QString("\n%1 s 确认 %2 与参考体相交。").arg(s.witnessTime,0,'g',8).arg(bodyNames.value(s.witnessBody,"运动体")):
        s.possible?"\n近似包络相交，采样姿态下未确认实体干涉。":"\n未检出与参考体的体积干涉。";
    if(s.edgeContacts || s.cornerContacts)
        message+=QString("\n多面共边 %1 条，角接触 %2 处。").arg(s.edgeContacts).arg(s.cornerContacts);
    if(s.filledCells)message+=QString("\n已封合边角，补入 %1 个网格。").arg(s.filledCells);
    if(!s.skipped.isEmpty())message+=QString("\n已跳过 %1 项").arg(s.skipped.size());
    return message;
}

struct Generation {
    bool ready=false;
    ReferenceGeometry item;
    SourceParts source;
    Assembly assembly;
    QString error;
    std::atomic_bool stop{false};
    std::atomic_int percent{0};
};
class GeometryDock final : public PropertyDock {
    bool down=false,previewed=false;
    QPoint pressed;
public:
    Model* model;
    QPointer<mxr::CCSMRendWidget> view;
    QPushButton *anchor=nullptr,*parts=nullptr;
    std::function<void(QPoint,bool)> select;
    std::function<void()> redraw;
    std::shared_ptr<Generation> job=std::make_shared<Generation>();
    GeometryDock(Model* md,mxr::CCSMRendWidget* viewport,bool envelope):
        PropertyDock(envelope?"运动包络":"测点轨迹","mxMotionGeometryPanel"),model(md),view(viewport) {
        qApp->installEventFilter(this);
    }
    ~GeometryDock()override{job->stop=true;qApp->removeEventFilter(this);erasePreview();}
    void preview(const ReferenceGeometry* item,bool wire,bool transparent,bool mark=false) {
        if(!item && !previewed)return;
        previewReference(model,item,wire,transparent,mark);previewed=item!=nullptr;
    }
    void erasePreview(){preview(nullptr,false,false);}
    void hideEvent(QHideEvent* e)override {
        down=false;erasePreview();QWidget::hideEvent(e);
    }
    void showEvent(QShowEvent* e)override {
        QWidget::showEvent(e);
        if(job->ready && redraw)redraw();
    }
    bool eventFilter(QObject* obj,QEvent* e)override {
        switch(e->type()) {
        case QEvent::ShortcutOverride: case QEvent::KeyPress:
        case QEvent::MouseButtonPress:case QEvent::MouseButtonRelease:
        case QEvent::MouseMove:case QEvent::MouseButtonDblClick:break;
        default:return false;
        }
        if(!view || !isVisible() || !parts || !anchor || !select || !isEnabled() ||
           activeMeasurementModel()!=model || QApplication::activeModalWidget() ||
           QApplication::activePopupWidget() || qApp->property("mxTrialPicking").toBool())return false;
        const bool inView=obj==view || obj==view->getOsgWidget();
        const bool armed=(anchor->isEnabled() && anchor->isChecked()) ||
                         (parts->isEnabled() && parts->isChecked());
        if(e->type()==QEvent::KeyPress || e->type()==QEvent::ShortcutOverride) {
            auto* w=qobject_cast<QWidget*>(obj);
            if(!inView && (!w || (w!=this && !isAncestorOf(w))))return false;
            if(static_cast<QKeyEvent*>(e)->key()!=Qt::Key_Escape)return false;
            e->accept();
            if(e->type()==QEvent::KeyPress){
                if(armed){parts->setChecked(false);anchor->setChecked(false);down=false;}
                else dismiss();
            }
            return true;
        }
        if(!inView || !armed)return false;
        auto* m=static_cast<QMouseEvent*>(e);
        if(m->modifiers() || (m->buttons()&(Qt::MiddleButton|Qt::RightButton))){down=false;return false;}
        if(e->type()==QEvent::MouseMove)return down;
        if(m->button()!=Qt::LeftButton)return false;
        const auto point=view->mapFromGlobal(m->globalPos());
        if(e->type()==QEvent::MouseButtonDblClick)return true;
        if(e->type()==QEvent::MouseButtonPress){
            pressed=point;down=true;view->setFocus(Qt::MouseFocusReason);return true;
        }
        if(!down)return false;
        down=false;
        if((pressed-point).manhattanLength()<QApplication::startDragDistance())select(point,parts->isChecked());
        return true;
    }
};
}

void geometryPanel(Context& ctx,bool startEnvelope) {
    auto found=ctx.rec.solvedResults.find(ctx.scenario);
    if(found==ctx.rec.solvedResults.end() && ctx.rec.solvedResults.size()==1)found=ctx.rec.solvedResults.begin();
    if(found==ctx.rec.solvedResults.end() || !found->second || found->second->frames.size()<2){
        if(!ctx.doc.root["motionReferenceGeometry"].toArray().isEmpty())referencePanel(ctx.parent);
        else ctx.warn("请先计算或打开至少两帧的运动结果。");
        return;
    }
    const auto result=found->second;
    const int id=found->first;
    auto prepared=ctx.rec.solvedInputs.find(id);
    if(prepared==ctx.rec.solvedInputs.end()||!prepared->second) {ctx.warn("未找到该次计算的输入快照。");return;}
    const auto input=prepared->second;
    const auto& doc=input->document;
    const bool compatible=trialSourceKey(doc,id)==trialSourceKey(ctx.doc,id);
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* model=ctx.model;
    if(!vm || vm->getModelData()!=model || !vm->getPreRenderWidget())return;
    const int modelId=model->getModelDataID();
    auto current=[=]{
        if(activeMeasurementModel()!=model)return false;
        auto* rec=MotionModelStore::instance().findRecord(modelId);
        if(!rec)return false;
        auto it=rec->solvedResults.find(id);
        return it!=rec->solvedResults.end() && it->second==result;
    };
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    auto* panel=new GeometryDock(model,vm->getPreRenderWidget(),startEnvelope);
    const auto state=panel->job;
    const auto stepPath=ctx.stepFile();
    const bool env=startEnvelope;
    const int n=int(result->frames.size());
    int moving=-1;
    for(const auto& b:input->bodies)if(!b.body.fixed){moving=b.body.id;break;}
    auto* ref=choices(doc,"bodies",-1,true);ref->setObjectName("mxGeometryReference");
    ref->setToolTip("随动坐标系以参考体质心为原点，坐标轴随该体转动。");
    auto* part=choices(doc,"bodies",moving);part->setObjectName("mxGeometryBody");
    auto* first=integer(1,1,n-1);auto* last=integer(n,2,n);
    first->setObjectName("mxGeometryFirst");last->setObjectName("mxGeometryLast");
    auto* times=new QLabel;
    auto* point=new QComboBox;point->setObjectName("mxPathPoint");
    const auto markerNames=MxMateJoints::objectLabels(doc.collection("markers"),"测点");
    const auto jointNames=MxMateJoints::objectLabels(doc.collection("joints"),"运动副");
    for(const auto& v:doc.collection("markers")){
        const auto r=v.toObject();if(r["enabled"].toBool(true))point->addItem(markerNames.value(r["id"].toInt()),r["id"].toInt());
    }
    point->addItem("运动体上的指定点",-1);
    for(const auto& v:doc.collection("joints")){
        const auto r=v.toObject();const auto i=r["id"].toInt(-1);
        if(i>=0 && i<=1000000000 && r["enabled"].toBool(true))point->addItem("运动副  "+jointNames.value(i),-2-i);
    }
    auto* pick=new QPushButton("拾取测点");pick->setObjectName("mxPathPick");
    auto* dimension=new QComboBox;dimension->addItems({"顶点","边","面"});dimension->setCurrentIndex(2);
    dimension->setObjectName("mxPathTopology");
    auto* snap=new QCheckBox("圆边和轴面取中心");snap->setChecked(true);snap->setObjectName("mxPathSnap");
    snap->setText("取圆心、球心或轴线中心");
    snap->setToolTip("圆边取圆心，球面取球心，圆柱面取轴线中心，圆锥面取锥顶。取消勾选后按点击位置取边上点或面上点。");
    auto* pickRow=panel->line({dimension,pick},true);
    auto* stride=integer(1,1,n-1);stride->setToolTip("无论间隔大小，始终保留最后一帧。");
    auto* x=number(0);auto* y=number(0);auto* z=number(0);
    int k=0;for(auto* b:{x,y,z})b->setObjectName("mxPathOffset"+QString::number(k++));
    auto* fit=new QComboBox;fit->addItems({"圆弧与直线","逐点折线"});
    auto* tol=number(.01);auto* cell=number(5);auto* gap=number(0);
    auto* scope=new QComboBox;scope->setObjectName("mxSweepSource");scope->addItems({"单个运动体","选择零件","全部运动体"});
    auto* cableSource=new QComboBox;
    cableSource->setObjectName("mxSweepCable");
    cableSource->setToolTip("按线缆中心线生成安装空间。圆形用外径，矩形用外接圆，直接刚度用检查外径。");
    const auto cableNames=MxMateJoints::objectLabels(doc.collection("flexibleCables"),"线缆");
    for (const auto& v:doc.collection("flexibleCables")) {
        const auto item=v.toObject();
        const int cableId=item.value("id").toInt(-1);
        if (!item.value("enabled").toBool(true) || cableId<0 || cableId>=10000) continue;
        cableSource->addItem(cableNames.value(cableId),cableId);
    }
    if(cableSource->count()>0) scope->addItem("柔性线缆");
    auto* cableAccuracy=new QComboBox;
    cableAccuracy->setObjectName("mxCableSweepAccuracy");
    cableAccuracy->addItem("快速  1/4",.25);
    cableAccuracy->addItem("常规  1/8",.125);
    cableAccuracy->addItem("精细  1/12",1./12.);
    cableAccuracy->addItem("指定尺寸",0.);
    cableAccuracy->setCurrentIndex(1);
    cableAccuracy->setToolTip("网格边长按检查尺寸的比例设置。保留全部结果帧，按需要在帧间补采。");
    auto* visible=new QCheckBox("仅计算可见零件");visible->setObjectName("mxSweepVisibleOnly");visible->setChecked(true);
    auto* pickPart=new QPushButton("拾取零件");pickPart->setObjectName("mxPickSweepPart");
    auto* tree=new QTreeWidget;tree->setObjectName("mxSweepParts");tree->setHeaderHidden(true);
    tree->setMinimumHeight(134);tree->setMaximumHeight(175);
    auto& source=state->source;
    source.live=sourcePartMap(model,doc);
    for(const auto& b:result->flexBodies)source.flex.insert(b.bodyId);
    for(const auto& group:{"autoFlexBodies","importedMnfBodies","flexBodies","mnfFlexBodies"})
        for(auto v:doc.collection(group)){
            auto r=v.toObject();if(r["enabled"].toBool(true))source.flex.insert(r["targetBodyId"].toInt(r["bodyId"].toInt(-2)));
        }
    const auto parts=doc.root["geometryExchange"].toObject()["parts"].toArray();
    auto* mesh=ctx.model->getMeshData();
    const auto bodyNames=MxMateJoints::objectLabels(doc.collection("bodies"),"运动体");
    QMap<int,QString> partNames;
    for(const auto& ids:doc.bodyPartBindings)for(int live:ids){
        const int pid=source.live.value(live,live);
        auto label=parts.at(pid-1).toObject()["name"].toString();
        if(label.isEmpty() && mesh)label=mesh->getPartNameByPartId(live);
        partNames.insert(pid,MxMateJoints::cleanLabel(label,"零件"));
    }
    partNames=MxMateJoints::distinctLabels(partNames);
    QMap<int,QTreeWidgetItem*> boxes;
    for(const auto& b:input->bodies){
        int i=b.body.id;
        auto ids=doc.bodyPartBindings.value(i);
        if(ids.isEmpty())continue;
        auto* root=new QTreeWidgetItem(tree,{bodyNames.value(i,"运动体")});
        root->setFlags(root->flags()|Qt::ItemIsAutoTristate|Qt::ItemIsUserCheckable);
        for(int live:ids){
            int pid=source.live.value(live,live);
            const bool hidden=mesh && mesh->getGeoPartMask(live);
            if(hidden)source.hidden.insert(pid);
            auto* child=new QTreeWidgetItem(root,{partNames.value(pid)+(hidden?"（隐藏）":"")});
            child->setData(0,Qt::UserRole,pid);child->setFlags(child->flags()|Qt::ItemIsUserCheckable);
            child->setCheckState(0,Qt::Unchecked);boxes[pid]=child;
        }
        root->setExpanded(i==moving);
    }
    auto* accuracy=new QComboBox;accuracy->setObjectName("mxSweepAccuracy");
    accuracy->addItem("快速  4%",.04);accuracy->addItem("常规  2%",.02);accuracy->addItem("精细  1%",.01);
    accuracy->addItem("指定尺寸",0.);accuracy->setCurrentIndex(2);
    accuracy->setToolTip("按运动体的最大边长换算网格尺寸。相对静止的零件将跳过，也可直接指定边长。");
    auto* interval=integer(std::min(n-1,10),1,std::min(n-1,500));interval->setObjectName("mxSweepStride");
    interval->setToolTip("按累计运动距离合并相邻帧，合并段的运动上界不得超过一格。检查干涉时使用全部帧。");
    cell->setObjectName("mxSweepCell");gap->setObjectName("mxSweepClearance");
    auto* check=new QCheckBox("检查与参考体的干涉");check->setObjectName("mxSweepCheck");
    auto* seal=new QCheckBox("封合边角");seal->setObjectName("mxSweepSeal");
    seal->setToolTip("存在点或棱接触时补入网格，使外表面三角形连续连接。补入部分计入体积和安全检查。");
    auto* visiblePreview=new QCheckBox("显示包络");visiblePreview->setObjectName("mxSweepPreview");visiblePreview->setChecked(true);
    auto* appearance=new QComboBox;appearance->setObjectName("mxSweepDisplayMode");
    appearance->setAccessibleName("显示方式");
    appearance->addItem("半透明","Transparent");
    appearance->addItem("着色","Shaded");
    appearance->addItem("棱线","Edges");
    PropertyDock::compact(appearance);
    auto* contacts=new QCheckBox("标出边角接触");contacts->setObjectName("mxSweepContacts");contacts->setChecked(true);
    contacts->setToolTip("橙色标记显示多面共边和仅角点相接的位置。需要连续外表面时，勾选封合边角后重新生成。");
    auto* frameAll=new QPushButton("适应全程");frameAll->setToolTip("按全程运动范围调整视野。");
    auto* run=new QPushButton;run->setObjectName("mxBuildMotionGeometry");run->setProperty("mxActionId","生成");
    auto* details=new QPushButton("详情…");details->setObjectName("mxSweepDetails");
    auto* insert=new QPushButton("添加至装配");insert->setObjectName("mxInsertMotionGeometry");
    auto* smooth=new QCheckBox("平滑显示");smooth->setObjectName("mxSweepSmooth");smooth->setChecked(true);
    smooth->setToolTip("仅调整显示，顶点最大移动 0.35 倍网格边长。关闭可查看干涉检查与导出使用的原始网格。");
    appearance->setToolTip("半透明用于对照装配，着色显示包络形状，棱线显示原始网格折角。");
    scope->setToolTip("可指定运动体、拾取已绑定的零件，或选择已求解的柔性线缆。");
    point->setToolTip("按标记点、运动副或指定点提取轨迹。");
    visible->setToolTip("取消后，隐藏的已绑定零件也参与计算。");
    check->setToolTip("选择刚性参考体后可检查干涉。逐帧复核实体与参考体的相交情况。");
    gap->setToolTip("在外包网格上预留间隙，可输入带长度单位的值。");
    pick->setCheckable(true);pickPart->setCheckable(true);
    pick->setToolTip("在视口中选择顶点、边或面，自动确定所属运动体。按 Esc 结束拾取。");
    pickPart->setToolTip("可连续点选零件，重复点选取消选择。按 Esc 结束拾取。");
    panel->anchor=pick;panel->parts=pickPart;
    auto* curve=panel->section("测点与拟合");
    curve->addRow("测点",point);curve->addRow(pickRow);curve->addRow(snap);
    curve->addRow("采样间隔",stride);curve->addRow("几何类型",fit);curve->addRow("容差 (mm)",tol);
    auto* sourceBox=panel->section(env?"包络源":"运动体");
    sourceBox->addRow("选择方式",scope);sourceBox->addRow("运动体",part);sourceBox->addRow(pickPart);
    sourceBox->addRow("线缆",cableSource);
    sourceBox->addRow(tree);sourceBox->addRow(visible);
    for(auto* b:{x,y,z})b->setToolTip("测点相对运动体初始质心的偏置，可输入带长度单位的值。");
    sourceBox->addRow("偏置 X (mm)",x);sourceBox->addRow("偏置 Y (mm)",y);sourceBox->addRow("偏置 Z (mm)",z);
    auto* range=panel->section("结果与范围");
    auto* limits=row({first,new QLabel("至"),last});limits->layout()->setSpacing(4);
    first->setToolTip("开始帧，首帧编号为 1。");last->setToolTip("结束帧，包含本帧。");
    range->addRow("参考系",ref);range->addRow("帧范围",limits);
    times->setWordWrap(true);times->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    range->addRow(times);
    auto* options=panel->section("包络精度");
    options->addRow("计算精度",accuracy);options->addRow("计算精度",cableAccuracy);
    options->addRow("边长 (mm)",cell);
    options->addRow("最大帧间隔",interval);options->addRow("预留间隙 (mm)",gap);
    options->addRow(panel->line({check,seal}));
    auto* display=panel->line({appearance,smooth},true);
    auto* actions=panel->section("生成与导出");
    visiblePreview->setText(env?"显示包络":"显示轨迹");
    actions->addRow(panel->line({visiblePreview,frameAll}));actions->addRow(display);
    actions->addRow(contacts);
    run->setText(env?"生成包络":"生成轨迹");
    run->setToolTip(env?"按所选帧生成刚体或线缆的外包网格。临界间隙请用原始几何复核。":"按帧范围和参考系提取测点轨迹。");
    actions->addRow(run);
    auto* progress=new QProgressBar;progress->setObjectName("mxGeometryProgress");progress->setRange(0,100);
    actions->addRow(progress);
    auto* status=panel->message(actions,"mxGeometryDetails");
    auto* about=new QTextBrowser;about->setObjectName("mxMotionGeometryDetails");about->setMinimumHeight(142);
    about->setTextInteractionFlags(Qt::TextSelectableByMouse|Qt::TextSelectableByKeyboard);
    actions->addRow(about);
    auto* step=new QPushButton("导出 STEP");step->setObjectName("mxGeometryStep");
    auto* csv=new QPushButton("导出 CSV");csv->setObjectName("mxGeometryTable");
    auto* more=new QPushButton("其他导出");more->setObjectName("mxGeometryMore");
    step->setToolTip(env?"导出包络实体块，保留块间贴合面。仅需外表面时可导出 STL。":"导出轨迹曲线。");
    csv->setToolTip(env?"导出包络检查结果。":"按时刻导出测点的三维坐标。");
    details->setText("计算详情");details->setCheckable(true);
    details->setToolTip("查看计算范围、参与计算的对象和跳过原因。");
    actions->addRow(panel->line({step,csv},true));
    actions->addRow(panel->line({more,details},true));
    actions->addRow(insert);insert->setToolTip("添加独立参考几何，不分配至运动体。");
    auto say=[=](const QString& msg){
        actions->setRowVisible(status,!msg.isEmpty());
        status->setText(msg);status->setToolTip(msg);actions->refreshLayout();
    };
    auto show=[=] {
        const bool on=visiblePreview->isChecked(),wire=appearance->currentData()=="Edges";
        appearance->setEnabled(on);smooth->setEnabled(!wire && on);contacts->setEnabled(on);
        if(!state->ready)return;
        state->item.smooth=env && smooth->isChecked();
        panel->preview(current() && on && panel->isVisible()?&state->item:nullptr,wire,
                       appearance->currentData()=="Transparent",contacts->isChecked());
    };
    panel->redraw=show;
    auto output=[=](GeometryFile type) {
        if(!state->ready || !current()){say("结果已切换，请重新打开。");return;}
        saveGeometry(panel,status,state->item,type);actions->refreshLayout();
    };
    addGeometryExports(more,env,output);
    auto clear=[=] {
        if(panel->property("calculating").toBool())return;
        if(state->ready){state->ready=false;panel->erasePreview();state->item={};}
        details->setChecked(false);actions->setRowVisible(about,false);actions->setRowVisible(progress,false);
        for(auto* b:{step,csv,more,details,insert})b->setEnabled(false);
        const bool specified=!env && point->currentData().toInt()==-1;
        const bool multi=env && scope->currentIndex()==1;
        if(!multi)pickPart->setChecked(false);
        curve->setVisible(!env);options->setVisible(env);sourceBox->setVisible(env || specified);
        const bool cable=env && scope->currentIndex()==3;
        sourceBox->setRowVisible(scope,env);sourceBox->setRowVisible(visible,env && !cable);
        sourceBox->setRowVisible(cableSource,cable);
        options->setRowVisible(cableAccuracy,cable);
        options->setRowVisible(accuracy,!cable);
        options->setRowVisible(interval,!cable);
        check->setVisible(!cable);
        sourceBox->setRowVisible(part,specified || (env && scope->currentIndex()==0));
        sourceBox->setRowVisible(tree,multi);sourceBox->setRowVisible(pickPart,multi);
        for(auto* ed:{x,y,z})sourceBox->setRowVisible(ed,specified);
        snap->setEnabled(dimension->currentIndex()!=0);
        actions->setRowVisible(display,env);actions->setRowVisible(contacts,false);
        curve->setRowVisible(tol,fit->currentIndex()==0);
        options->setRowVisible(cell,(cable?cableAccuracy:accuracy)->currentData().toDouble()==0.);
        check->setEnabled(!cable && ref->currentData().toInt()>=0);
        if(!check->isEnabled()){QSignalBlocker block(check);check->setChecked(false);}
        interval->setEnabled(!check->isChecked());
        const auto& frames=result->frames;
        times->setText(QString("%1 · %2 至 %3 s").arg(result->complete()?"完整结果":"部分结果")
            .arg(frames[size_t(first->value()-1)].seconds,0,'g',7).arg(frames[size_t(last->value()-1)].seconds,0,'g',7));
        MotionOcc::CableStudy::SectionSize dims;
        const auto issue=cable?MotionOcc::CableStudy::sectionSize(*result,cableSource->currentData().toInt(),dims):QString();
        say(!compatible?QString("装配或参数已变化，可导出已有测点轨迹。使用当前几何请重新计算。"):
            issue.isEmpty() && dims.visual?QString("检查外径 %1 mm，显示直径 %2 mm").arg(dims.mm(),0,'g',7).arg(dims.display(),0,'g',7):issue);
        pick->setEnabled(compatible);
        run->setEnabled(!env || (compatible && issue.isEmpty()));
        for(auto* fold:{curve,sourceBox,range,options,actions})fold->refreshLayout();
    };
    for(auto* b:{part,ref,scope,point,fit,accuracy,dimension,cableSource,cableAccuracy})
        QObject::connect(b,qOverload<int>(&QComboBox::currentIndexChanged),panel,clear);
    for(auto* b:{first,last,interval,stride})QObject::connect(b,qOverload<int>(&QSpinBox::valueChanged),panel,clear);
    for(auto* b:{x,y,z,gap,cell,tol})QObject::connect(b,&QLineEdit::textChanged,panel,clear);
    for(auto* b:{visible,check,snap,seal})QObject::connect(b,&QCheckBox::toggled,panel,clear);
    for(auto* b:{visiblePreview,contacts,smooth})QObject::connect(b,&QCheckBox::toggled,panel,show);
    QObject::connect(appearance,qOverload<int>(&QComboBox::currentIndexChanged),panel,show);
    QObject::connect(tree,&QTreeWidget::itemChanged,panel,clear);
    QObject::connect(frameAll,&QPushButton::clicked,panel,[=]{if(current())fitMotionRange(id);});
    for(auto* button:{pick,pickPart})QObject::connect(button,&QPushButton::toggled,panel,[=](bool on) {
        if(on && panel->view){panel->view->setFocus();say(button==pick?"请在视口拾取"+dimension->currentText()+"。":"单击零件添加或取消，按 Esc 结束。");}
        else if(!state->ready)say({});
    });
    QObject::connect(details,&QPushButton::toggled,panel,[=](bool on){
        actions->setRowVisible(about,on);actions->refreshLayout();if(on)PropertyDock::reveal(about);
    });
    auto load=[=] {
        auto& assembly=state->assembly;
        if(!assembly.instances.empty())return true;
        Assembly fresh;
        if(!fresh.load(stepPath,input->document,state->error,false))return false;
        assembly=std::move(fresh);
        return true;
    };
    auto busy=[=](bool pending) {
        panel->setProperty("calculating",pending);
        for(auto* box:{curve,sourceBox,range,options})box->setEnabled(!pending);
        run->setText(pending?"取消计算":env?"生成包络":"生成轨迹");
        run->setEnabled(true);actions->setRowVisible(progress,pending);actions->refreshLayout();
    };
    auto finish=[=] {
        if(!current()){say("结果已切换，请重新打开。");return;}
        auto& item=state->item;
        state->ready=true;
        more->setProperty("mxCableEnvelope",item.sweep.cableId>=0);
        csv->setEnabled(true);step->setEnabled(!item.shape().IsNull());more->setEnabled(true);
        insert->setEnabled(!item.shape().IsNull() && compatible);details->setEnabled(true);
        actions->setRowVisible(contacts,env && !item.sweep.contacts.empty());
        if(env)step->setToolTip(QString("导出 %1 个实体块，保留块间贴合面。仅需外表面时可导出 STL。")
                                  .arg(item.sweep.boxes));
        const auto summary=detailText(item,bodyNames);
        say(summary);
        auto text=item.envelope?item.sweep.notes+"\n\n参与计算\n"+item.sweep.included.join("\n"):
            point->currentText()+"\n"+summary;
        if(!item.sweep.skipped.isEmpty())text+="\n\n已跳过\n"+item.sweep.skipped.join("\n");
        about->setPlainText(times->text()+"\n"+ref->currentText()+"\n"+text);
        show();PropertyDock::reveal(insert);
    };
    auto perform=[=] {
        if(panel->property("calculating").toBool()) {
            state->stop=true;run->setEnabled(false);return;
        }
        pick->setChecked(false);pickPart->setChecked(false);
        auto& item=state->item;auto& source=state->source;auto& why=state->error;
        auto read=[&](QLineEdit* b,double& v){
            if(parsePhysicalValue(b->text(),"mm",v,why))return true;
            say(why);b->setFocus();return false;
        };
        if(env && (!current() || trialSourceKey(measurementDocument(),id)!=trialSourceKey(doc,id))){
            say("模型已变更，请重新计算。");return;
        }
        clear();why.clear();
        if(!current()){say("结果已切换，请重新打开。");return;}
        if(first->value()>=last->value()){say("结束帧应晚于起始帧。");return;}
        item={};item.envelope=env;item.reference=ref->currentData().toInt();
        item.body=part->currentData().toInt();item.first=first->value()-1;item.last=last->value()-1;
        if(!center(*input,item.reference,item.at)){say("本次计算缺少参考体的初始质心。");return;}
        const auto reference=item.reference<0?QString("世界坐标系"):bodyNames.value(item.reference,"运动体")+" 随动系";
        if(!item.envelope){
            PointTrack track;track.relativeTo=item.reference;
            const auto src=point->currentData().toInt();
            if(src>=0)track.marker=src;
            else if(src<-1)track.joint=-2-src;
            else {
                track.body=item.body;
                if(source.flex.contains(track.body)){say("柔性体请使用已计算的标记点或接口。");return;}
                if(!read(x,track.localMm[0]) || !read(y,track.localMm[1]) || !read(z,track.localMm[2]))return;
            }
            item.body=track.body;
            auto& opt=item.fit;
            opt.first=size_t(item.first);opt.last=size_t(item.last);opt.stride=stride->value();opt.fitArcs=fit->currentIndex()==0;
            if(opt.fitArcs&&!read(tol,opt.fitToleranceMm))return;
            if(!buildMotionPath(*result,track,opt,item.path,why)){say(why);return;}
            item.label=QString("轨迹 · %1 · %2").arg(src==-1?part->currentText():point->currentText(),reference);
            finish();
        } else {
            source.hidden.clear();
            if(auto* currentMesh=model->getMeshData())
                for(auto ids:doc.bodyPartBindings)for(auto live:ids)
                    if(currentMesh->getGeoPartMask(live))source.hidden.insert(source.live.value(live,live));
            source.selected.clear();
            source.visibleOnly=visible->isChecked();
            source.cable=cableSource->currentData().toInt();
            source.ratio=(scope->currentIndex()==3?cableAccuracy:accuracy)->currentData().toDouble();
            source.method=scope->currentIndex();source.check=check->isEnabled()&&check->isChecked();
            if(source.method==1)for(auto it=boxes.cbegin();it!=boxes.cend();++it)
                if(it.value()->checkState(0)==Qt::Checked)source.selected.insert(it.key());
            auto& opt=source.options;opt={};
            opt.body=item.body;opt.reference=item.reference;opt.closeContacts=seal->isChecked();
            opt.first=size_t(item.first);opt.last=size_t(item.last);opt.maxStride=source.check?1:interval->value();
            if((source.ratio<=0. && !read(cell,opt.cellMm)) || !read(gap,opt.safetyMm))return;
            if(opt.safetyMm<0.){say("预留间隙不能为负值。");gap->setFocus();return;}
            state->stop=false;state->percent=0;progress->setValue(0);busy(true);
            auto* meter=new QTimer(panel);
            QObject::connect(meter,&QTimer::timeout,progress,[=]{progress->setValue(state->percent.load());});
            meter->start(60);
            auto* watcher=new QFutureWatcher<bool>(panel);
            QObject::connect(watcher,&QFutureWatcherBase::finished,panel,[=]{
                meter->stop();meter->deleteLater();
                const bool ok=watcher->result();watcher->deleteLater();busy(false);
                if(state->stop){say("已取消包络计算。");return;}
                if(!ok){say(state->error.isEmpty()?"未能生成包络，请检查包络源。":state->error);return;}
                if(!current() || trialSourceKey(measurementDocument(),id)!=trialSourceKey(doc,id)){
                    say("模型已变更，请重新计算。");return;
                }
                state->item.label=state->item.sweep.cableId>=0 ?
                    QString("运动包络 · %1 · %2").arg(state->item.sweep.included.value(0),reference):
                    QString("运动包络 · %1 个运动体 · %2").arg(state->item.sweep.included.size()).arg(reference);
                finish();
            });
            watcher->setFuture(QtConcurrent::run([state,input,result,load] {
                try {
                    return (state->source.method==3 || load()) && !state->stop && state->source.collect(state->assembly,*input,*result,
                        state->item,state->error,[&](int p){state->percent=p;return !state->stop.load();});
                } catch(const Standard_Failure& ex) {
                    state->error="提取包络源失败。"+QString::fromUtf8(ex.GetMessageString());
                } catch(const std::exception& ex) {state->error=QString::fromUtf8(ex.what());}
                return false;
            }));
        }
    };
    QObject::connect(run,&QPushButton::clicked,panel,perform);
    QObject::connect(step,&QPushButton::clicked,panel,[=]{output(GeometryFile::Step);});
    QObject::connect(csv,&QPushButton::clicked,panel,[=]{output(GeometryFile::Table);});
    QObject::connect(insert,&QPushButton::clicked,panel,[=] {
        if(!state->ready || !current() || !compatible)return;
        const auto& item=state->item;
        auto next=measurementDocument();
        if(trialSourceKey(next,id)!=trialSourceKey(doc,id)){say("装配已变更，请重新计算。");return;}
        auto list=next.root["motionReferenceGeometry"].toArray();
        auto data=item.pack();data["wire"]=item.envelope && appearance->currentData()=="Edges";
        QSet<QString> used;
        for(const auto& record:list)used.insert(record.toObject()["name"].toString());
        int suffix=1;QString title;
        do {title=item.label+QString(" · %1").arg(suffix++);}while(used.contains(title));
        data["name"]=title;
        list.append(data);next.root["motionReferenceGeometry"]=list;
        panel->erasePreview();
        QPointer<GeometryDock> alive(panel);
        commitTrialEdit(model,next,"添加"+item.label);
        refreshReferences(modelId);
        if(!alive)return;
        insert->setEnabled(false);say("已添加至装配参考几何。");
    });
    panel->select=[=](QPoint pos,bool parts) {
        if(panel->property("calculating").toBool() || !current())return;
        auto& source=state->source;auto& assembly=state->assembly;auto& why=state->error;
        const int dim=parts?4:dimension->currentIndex();
        int index=-1;
        MotionPickRay ray;
        const int live=parts?placementPartAt(panel->view,pos):motionAnchorAt(panel->view,pos,doc,dim,index,ray);
        if(live<0){say(parts?"请选择已绑定的零件。":"请重新拾取"+dimension->currentText()+"。");return;}
        const auto slot=source.live.value(live,live);
        if(parts) {
            if(auto* itemRow=boxes.value(slot)) {
                itemRow->setCheckState(0,itemRow->checkState(0)==Qt::Checked?Qt::Unchecked:Qt::Checked);
                tree->setCurrentItem(itemRow);tree->scrollToItem(itemRow);
                int count=0;for(auto* box:boxes)if(box->checkState(0)==Qt::Checked)++count;
                say(QString("已选 %1 个零件。").arg(count));
            } else say("未绑定运动体的零件无法参与计算。");
            return;
        }
        int owner=-1;
        for(auto it=doc.bodyPartBindings.cbegin();it!=doc.bodyPartBindings.cend();++it)
            if(it.value().contains(live)){if(owner>=0){owner=-1;break;}owner=it.key();}
        V origin{};
        if(owner<0 || !center(*input,owner,origin) || part->findData(owner)<0){
            say("测点必须属于唯一的运动体。");return;
        }
        if(source.flex.contains(owner)){say("柔性体请使用已计算的标记点或接口。");return;}
        QVector3D chosen;
        if(!load()){say(why);return;}
        if(!assembly.node(slot) || !BRepCheck_Analyzer(assembly.node(slot)->shape).IsValid()){
            say(partNames.value(slot,"零件")+" 实体校验失败，请修复后重新拾取。");return;
        }
        if(!pickedAnchor(assembly,slot,dim,index,ray,snap->isChecked(),chosen,why)){say(why);return;}
        pick->setChecked(false);
        point->setCurrentIndex(point->findData(-1));part->setCurrentIndex(part->findData(owner));
        int j=0;for(auto* edit:{x,y,z}){edit->setText(QString::number(chosen[j]-origin[j],'g',14));++j;}
        say(QString("已拾取 %1 的%2").arg(partNames.value(slot,"零件"),dimension->currentText()));
    };
    clear();panel->present();
}
}
