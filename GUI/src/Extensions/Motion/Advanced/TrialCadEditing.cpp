#include <QAbstractItemView>
#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "TrialPropertyDock.h"
#include "TrialMateOverlay.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QDateTime>
#include <QMouseEvent>
#include <QPointer>
#include "TrialAssemblyMap.h"
#include "TrialMates.h"
#include "TrialMateModel.h"
#include "MxMotionCadLinks.h"
#include "MxMeasurementSurface.h"
#include "MotionMeasurementPanels.h"
#include "NativePhysicalInput.h"
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <QSignalBlocker>
#include <QRegularExpression>
#include <cmath>

namespace MxMotionExt::Trial {
namespace {
using namespace MxGeo;
using V=QVector3D;
using Assembly=MxAssemblyDocument;
QString vecText(const V& v) {
    return QString("%1, %2, %3").arg(v.x(),0,'g',8).arg(v.y(),0,'g',8).arg(v.z(),0,'g',8);
}
V fromPoint(QJsonValue value) {
    const auto a=value.toObject();return V(float(a["x"].toDouble()),float(a["y"].toDouble()),float(a["z"].toDouble()));
}
bool parseTriple(QLineEdit* box,const QString& unit,V& v,QString& error) {
    const auto values=box->text().split(QRegularExpression("[,，]"));
    if(values.size()!=3) {error="请依次填写 X、Y、Z 三个分量，用逗号分隔。";return false;}
    for(int i=0;i<3;++i) {
        if(values[i].trimmed().isEmpty()){error="三个分量均需填写。";return false;}
        double x=0;
        if(unit.isEmpty()) {
            bool ok=false;x=values[i].trimmed().toDouble(&ok);
            if(!ok){error="方向分量必须是无量纲数值。";return false;}
        } else if(!MotionOcc::parsePhysicalValue(values[i],unit,x,error))return false;
        if(!std::isfinite(x) || std::abs(x)>1.e14) {error="坐标或方向分量超出有效范围。";return false;}
        v[i]=float(x);
    }
    if(unit.isEmpty() && v.lengthSquared()<1.e-14f){error="方向不能为零。";return false;}
    return true;
}
int nextId(const QJsonArray& rows) {
    int id=1;
    for(const auto& v:rows) id=std::max(id,v.toObject()["id"].toInt()+1);
    return id;
}
template<class T> V vectorOf(const T& p) {return V(float(p.X()),float(p.Y()),float(p.Z()));}

// 抽取可重复的几何位置。圆弧和圆柱用轴，平面用面心及外法向，直线用中点和切向。
bool extract(const Assembly& a,const SmartPickHit& hit,V& p,V& axis,QString& error,bool snap=true) {
    const auto* node=a.node(hit.instanceNodeId);
    const int id=int(hit.subShapeIndex);
    error="所选几何已不存在，请重新拾取。";
    if(!node || id<1)return false;
    axis={};
    try {
        GProp_GProps props;
        if(hit.topoKind==TopoKind::Vertex) {
            if(id>=node->topoVertexPoints.size())return false;
            p=node->topoVertexPoints[id];
        } else if(hit.topoKind==TopoKind::Edge) {
            if(id>node->edgeMap.Extent())return false;
            const auto edge=TopoDS::Edge(node->edgeMap(id));
            BRepAdaptor_Curve curve(edge);
            if(snap && curve.GetType()==GeomAbs_Circle) {
                p=vectorOf(curve.Circle().Location());
                axis=vectorOf(curve.Circle().Axis().Direction());
            } else {
                BRepGProp::LinearProperties(edge,props);
                p=vectorOf(props.CentreOfMass());
                if(curve.GetType()==GeomAbs_Line) axis=vectorOf(curve.Line().Direction());
            }
        } else {
            if(id>node->faceMap.Extent())return false;
            const auto face=TopoDS::Face(node->faceMap(id));
            BRepAdaptor_Surface surface(face);
            BRepGProp::SurfaceProperties(face,props);
            p=vectorOf(props.CentreOfMass());
            if(snap && surface.GetType()==GeomAbs_Cylinder) {
                const auto o=vectorOf(surface.Cylinder().Location());
                axis=vectorOf(surface.Cylinder().Axis().Direction());
                p=o+axis*V::dotProduct(p-o,axis);
            } else if(snap && surface.GetType()==GeomAbs_Cone) {
                p=vectorOf(surface.Cone().Apex());
                axis=vectorOf(surface.Cone().Axis().Direction());
            } else if(surface.GetType()==GeomAbs_Plane) {
                axis=vectorOf(surface.Plane().Axis().Direction());
                if(face.Orientation()==TopAbs_REVERSED)axis=-axis;
            } else if(snap && surface.GetType()==GeomAbs_Sphere)p=vectorOf(surface.Sphere().Location());
        }
        error.clear();
        return true;
    } catch(const Standard_Failure&) {
        error="无法从所选几何提取位置和方向。";return false;
    }
}
SmartPickHit hitAt(int node,int dimension,int index) {
    SmartPickHit hit;
    hit.instanceNodeId=hit.protoId=uint32_t(node);
    hit.topoKind=dimension==0?TopoKind::Vertex:dimension==1?TopoKind::Edge:TopoKind::Face;
    hit.subShapeIndex=uint32_t(index);
    return hit;
}
bool pick(Context& ctx,int dim,int& node,int& index) {
    const auto id=pickTrialTopology(ctx.doc,dim,index);
    if(activeMeasurementModel()!=ctx.model || id<0 || index<1)return false;
    node=sourcePartMap(ctx.model,ctx.doc).value(id,-1);
    return node>0;
}
}

bool pathAnchor(const MxGeo::MxAssemblyDocument& assembly,int instance,int dim,int index,
                bool snap,QVector3D& position,QString& error) {
    QVector3D normal;
    if(!extract(assembly,hitAt(instance,dim,index),position,normal,error,snap))return false;
    position=assembly.effectiveWorldMatrix(instance).map(position);
    return true;
}

// 在初始装配坐标中定义轮心、里程正向和安装轴，不将当前回放位姿写入模型。
bool vehicleGeometryPick(Context& ctx,int dim,bool axis,QVector3D& out,QString& error) {
    error.clear();
    if(dim<0 || dim>2 || (dim==0 && axis) || activeMeasurementModel()!=ctx.model)return false;
    int id=-1,index=-1;
    if(!pick(ctx,dim,id,index))return false;
    MxGeo::MxAssemblyDocument a;
    if(!a.load(ctx.stepFile(),ctx.doc,error,false))return false;
    QVector3D point,normal;
    if(!extract(a,hitAt(id,dim,index),point,normal,error,true))return false;
    const auto m=a.effectiveWorldMatrix(id);
    out=axis?m.mapVector(normal).normalized():m.map(point);
    if(!std::isfinite(out.lengthSquared()) || (axis && out.isNull())) {
        error="请选择直边、圆弧、平面或圆柱面确定方向。";return false;
    }
    return true;
}

bool mateGeometry(const MxGeo::MxAssemblyDocument& a,MateAnchor& f,QString& error) {
    if(!extract(a,hitAt(f.slot,f.dimension,f.index),f.point,f.axis,error,true))return false;
    f.label=f.dimension==0?"顶点":f.dimension==1?"边":"面";
    try {
        if(f.dimension==0)f.kind=FeatureKind::Center;
        else if(f.dimension==1) {
            if(!f.axis.isNull()) {
                f.kind=FeatureKind::Axis;
                BRepAdaptor_Curve curve(TopoDS::Edge(a.node(f.slot)->edgeMap(f.index)));
                f.label=curve.GetType()==GeomAbs_Circle?"圆边":"直边";
            }
        } else {
            const auto face=TopoDS::Face(a.node(f.slot)->faceMap(f.index));
            switch(BRepAdaptor_Surface(face).GetType()) {
              case GeomAbs_Plane:f.kind=FeatureKind::Plane;f.label="平面";break;
              case GeomAbs_Cylinder:f.kind=FeatureKind::Axis;f.label="圆柱面";break;
              case GeomAbs_Cone:f.kind=FeatureKind::Axis;f.label="圆锥面";break;
              case GeomAbs_Sphere:f.kind=FeatureKind::Center;f.label="球心";break;
              default:break;
            }
        }
    }catch(const Standard_Failure&){error="无法识别几何，请重选。";return false;}
    if(!f.valid()){error="请选平面、柱面、锥面、球面、直边、圆边或顶点。";return false;}
    return true;
}

void selectAssemblyMate(Context&,int);

void assemblyPanel(Context& ctx) {selectAssemblyMate(ctx,-1);}

namespace {
using namespace MxMotionCore;
using View=mxr::CCSMRendWidget;
QString kindName(int dim) {return dim==0?"顶点":dim==1?"边":"面";}
QString cadCaption(QString text) {
    static const QRegularExpression number("\\s*#\\s*\\d+");
    return text.remove(number).replace('#',' ').simplified();
}
QString cadSuffix(int n) {
    QString s;
    for(++n;n>0;n=(n-1)/26)s.prepend(QChar(ushort('A'+(n-1)%26)));
    return s;
}
// 名称只用于显示，关联仍按对象原有的主键保存。过滤列表后也保留相同的字母后缀。
QStringList cadNames(QStringList names) {
    QMap<QString,int> counts,next;
    for(const auto& name:names)++counts[name];
    for(auto& name:names)if(counts.value(name)>1){
        const auto stem=name;
        do{name=stem+" "+cadSuffix(next[stem]++);}while(counts.contains(name));
        counts.insert(name,1);
    }
    return names;
}
struct Source {
    PlacementSource placement;
    QString error;
};

// 只在视口截取激活字段的一次左键单击。复用配合的拓扑命中和轮廓绘制，不开启嵌套事件循环。
class CadEditor : public PropertyDock {
    QPointer<View> view;
    QString file,project;
    QDateTime modified;
    qint64 size;
    QMap<int,int> slotsByPart;
    QMap<int,QString> partNames;
    bool pressed=false;
    QPoint start,cursor;
    QTimer hover;
    Fold* result=nullptr;
    QLabel* status=nullptr;

    bool current() const {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        return view && vm && vm->getPreRenderWidget()==view && vm->getModelData()==model &&
               !MotionPanelHub::instance()->isImportingMotionJson();
    }
    bool armed() const {
        return ready && pickButton->isEnabled() && pickButton->isVisible() && pickButton->isChecked();
    }
    bool hitAtCursor(const QPoint& pos,MateAnchor& f) const {
        if(!view || !view->rect().contains(pos))return false;
        const int dim=kind->currentData().toInt();
        int index=-1;
        const int part=placementTopologyAt(view,pos,dim,index);
        const int slot=slotsByPart.value(part,0);
        if(slot<1 || index<1)return false;
        f={slot,dim,index};
        QString error;
        if(!extract(assembly(),hitAt(slot,dim,index),f.point,f.axis,error))return false;
        f.kind=f.axis.isNull()?FeatureKind::Center:FeatureKind::Axis;
        return true;
    }
    void stopHover() {
        hover.stop();
        if(overlay)overlay->clear(2);
    }
    void hideEvent(QHideEvent* e) override {
        stopPick();
        if(overlay)overlay->hide();
        QWidget::hideEvent(e);
    }
    bool eventFilter(QObject* obj,QEvent* ev) override {
        const auto type=ev->type();
        const bool key=type==QEvent::ShortcutOverride || type==QEvent::KeyPress;
        if(!key && type!=QEvent::MouseButtonPress && type!=QEvent::MouseButtonRelease &&
           type!=QEvent::MouseButtonDblClick && type!=QEvent::MouseMove)return false;
        if(!isVisible() || !isEnabled() || !view || QApplication::activeModalWidget() ||
           QApplication::activePopupWidget() || qApp->property("mxTrialPicking").toBool())return false;
        const bool overView=obj==view || obj==view->getOsgWidget();
        if(key){
            auto* w=qobject_cast<QWidget*>(obj);
            if((!overView && (!w || (w!=this && !isAncestorOf(w)))) ||
               static_cast<QKeyEvent*>(ev)->key()!=Qt::Key_Escape || !current())return false;
            ev->accept();
            if(type==QEvent::KeyPress){
                if(pickButton->isChecked())stopPick();
                else dismiss();
            }
            return true;
        }
        if(!overView || !armed() || !current())return false;
        auto* m=static_cast<QMouseEvent*>(ev);
        if(m->modifiers() || (m->buttons()&(Qt::MiddleButton|Qt::RightButton))){
            pressed=false;stopHover();return false;
        }
        const auto pos=view->mapFromGlobal(m->globalPos());
        if(type==QEvent::MouseMove){
            cursor=pos;
            if(!pressed && !hover.isActive())hover.start();
            return pressed;
        }
        if(m->button()!=Qt::LeftButton)return false;
        if(type==QEvent::MouseButtonDblClick)return true;
        if(type==QEvent::MouseButtonPress){
            if(auto* canvas=view->getOsgWidget())canvas->setFocus(Qt::MouseFocusReason);
            start=pos;pressed=true;return true;
        }
        if(!pressed)return false;
        pressed=false;
        if((start-pos).manhattanLength()<QApplication::startDragDistance()){
            MateAnchor f;
            if(hitAtCursor(pos,f))chosen(f);
            else say("未选中"+kind->currentText()+"，请重选。");
        }
        return true;
    }
protected:
    Model* model;
    const NativeMotionDocument doc;
    NativeMotionDocument bound;
    std::shared_ptr<Source> source;
    QPointer<MateOverlay> overlay;
    bool ready=false,updating=false;
    QComboBox* kind;
    QPushButton *pickButton,*ok=nullptr,*remove=nullptr;
    const Assembly& assembly() const {return source->placement.assembly;}
    QString partName(int slot)const{return partNames.value(slot,"零件");}
    QString location(int slot,int dim,int index)const{
        MateAnchor f{slot,dim,index};
        QString reason;
        const auto label=mateGeometry(assembly(),f,reason)?f.label:kindName(dim);
        return partName(slot)+" · "+label;
    }
    virtual bool loaded()=0;
    virtual void chosen(const MateAnchor& f)=0;
    virtual void refresh()=0;
    virtual void submit(bool erase)=0;
    void say(const QString& hint,bool valid=false) {
        ok->setEnabled(valid);
        const auto text=cadCaption(hint);
        ok->setToolTip(valid && !text.isEmpty()?text:"保存修改并关闭面板。");
        const auto error=valid?QString():text.section("。",0,0);
        status->setText(error);
        status->setToolTip(valid?QString():text);
        result->setRowVisible(status,!error.isEmpty());
        result->refreshLayout();
    }
    void stopPick() {
        pressed=false;stopHover();
        pickButton->setChecked(false);
    }
    void draw(const MateAnchor& f,int side=0) {
        if(overlay && isVisible() && current())overlay->mark(side,f,assembly(),assembly().effectiveWorldMatrix(f.slot));
    }
    bool checkout(NativeMotionDocument& now) {
        if(!ready || !isVisible())return false;
        if(!current()){say("当前工程已切换，请重新打开"+windowTitle()+"。");return false;}
        now=measurementDocument();
        const QFileInfo step(file);
        bool stale=mxMotionRecord(model).lastProjectOrJsonPath!=project || step.size()!=size ||
                   step.lastModified()!=modified || now.baseDirectory!=doc.baseDirectory ||
                   now.bodyPartBindings!=doc.bodyPartBindings || now.collection("bodies")!=doc.collection("bodies") ||
                   sourcePartMap(model,now)!=slotsByPart;
        for(auto k:{"geometryExchange","assemblyPositions","assemblyOffsets","assemblyDatums"})
            stale=stale || now.root.value(k)!=doc.root.value(k);
        if(stale){
            say("装配或几何文件已更改，请重新打开"+windowTitle()+"。");
            return false;
        }
        return true;
    }
    void commit(const NativeMotionDocument& next,const QString& action) {
        if(!current() || !isVisible() || !ready)return;
        ready=false;stopPick();
        if(overlay)overlay->hide();
        QPointer<CadEditor> guard(this);
        commitTrialEdit(model,next,action);
        if(guard && isVisible() && current())dismiss();
    }
    QComboBox* combo(const QString& id,const QString& tip) {
        auto* b=new QComboBox(this);b->setObjectName(id);b->setToolTip(tip);
        connect(b,&QComboBox::currentTextChanged,b,[b,tip](const QString& text){
            b->setToolTip(text.isEmpty()?tip:text+"\n"+tip);
        });
        return b;
    }
    QLineEdit* triple(const QString& id,bool length=false) {
        auto* edit=new QLineEdit(this);edit->setObjectName(id);edit->setPlaceholderText("X, Y, Z");
        edit->setToolTip(length?"装配坐标，按 X、Y、Z 输入，默认单位 mm。例 10 cm, 0, 8 mm。":
                                  "依次输入 X、Y、Z 三个无量纲分量，方向不能为零。");
        return edit;
    }
    CadEditor(Context& ctx,View* surface,const QString& title,const QString& name,const QString& prefix):
        PropertyDock(title,name),view(surface),file(ctx.stepFile()),project(ctx.rec.lastProjectOrJsonPath),
        model(ctx.model),doc(ctx.doc),bound(doc) {
        const QFileInfo step(file);
        size=step.size();modified=step.lastModified();
        slotsByPart=sourcePartMap(model,doc);
        overlay=new MateOverlay(view);
        kind=combo(prefix+"Kind","选择视口拾取的几何类型。");
        for(int d:{2,1,0})kind->addItem(kindName(d),d);
        pickButton=new QPushButton("拾取",this);pickButton->setObjectName(prefix+"Pick");
        pickButton->setCheckable(true);pickButton->setToolTip("在视口单击几何。按 Esc 退出拾取，保留原值。");
        connect(pickButton,&QPushButton::toggled,this,[this](bool on){
            pressed=false;stopHover();
            pickButton->setText(on?"取消拾取":"拾取");
            if(!ready || updating)return;
            refresh();
            if(on && current() && view->getOsgWidget())view->getOsgWidget()->setFocus(Qt::OtherFocusReason);
        });
        hover.setSingleShot(true);hover.setInterval(75);
        connect(&hover,&QTimer::timeout,this,[this]{
            if(!armed() || !current() || QApplication::activeModalWidget() ||
               QApplication::activePopupWidget() || qApp->property("mxTrialPicking").toBool())return;
            MateAnchor f;
            if(hitAtCursor(cursor,f))draw(f,2);
            else stopHover();
        });
    }
public:
    ~CadEditor() override {qApp->removeEventFilter(this);delete overlay.data();}
    void openEditor(const QString& prefix,const QString& action) {
        const auto groups=findChildren<Fold*>(QString(),Qt::FindDirectChildrenOnly);
        for(auto* fold:groups)fold->setEnabled(false);
        result=section("检查与确认");
        status=message(result,prefix+"Status");
        status->setFont(font());
        auto* cancel=new QPushButton("取消",this);cancel->setObjectName(prefix+"Cancel");
        cancel->setToolTip("关闭面板，放弃本次修改。");
        remove=new QPushButton(action,this);remove->setObjectName(prefix+"Delete");remove->setEnabled(false);
        ok=new QPushButton("确定",this);ok->setObjectName(prefix+"Ok");
        ok->setToolTip("保存修改并关闭面板。可撤销本次操作。");
        styleMotionPrimaryButton(ok);
        result->addRow(line({remove,cancel,ok},true));
        connect(cancel,&QPushButton::clicked,this,[]{dismiss();});
        connect(remove,&QPushButton::clicked,this,[this]{submit(true);});
        connect(ok,&QPushButton::clicked,this,[this]{submit(false);});
        say("正在读取装配几何…");
        qApp->installEventFilter(this);
        present(false);
        auto* watcher=new QFutureWatcher<std::shared_ptr<Source>>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,groups]{
            source=watcher->result();watcher->deleteLater();
            if(!source->error.isEmpty()){say(source->error);return;}
            if(!current()){say("当前工程已切换，请重新打开"+windowTitle()+"。");return;}
            QString error;
            if(!sourceBindings(model,bound,assembly(),error)){say(error);return;}
            QStringList names;
            for(const auto& item:assembly().instances){
                const auto live=slotsByPart.key(int(item.first),-1);
                auto name=live>0?cadCaption(model->getNameByPhyID(MxFunctions::Physical_Part,live)):QString();
                if(name.isEmpty())name=cadCaption(item.second.name);
                names.append(name.isEmpty()?"零件":name);
            }
            names=cadNames(names);
            int i=0;
            for(const auto& item:assembly().instances)partNames.insert(int(item.first),names.at(i++));
            if(!loaded())return;
            for(auto* fold:groups)fold->setEnabled(true);
            for(auto* box:findChildren<QComboBox*>())compact(box);
            ready=true;refresh();setProperty("ready",true);
        });
        watcher->setFuture(QtConcurrent::run([input=doc,path=file]{
            auto out=std::make_shared<Source>();
            try {
                if(!out->placement.assembly.load(path,input,out->error) && out->error.isEmpty())
                    out->error="无法读取装配几何。";
            }catch(...){out->error="装配几何读取失败，请检查文件。";}
            return out;
        }));
    }
};

class DatumEditor final : public CadEditor {
    const int initial;
    const QJsonArray rows;
    Fold* definition;
    QComboBox *record,*type,*use;
    QLineEdit *origin,*axis,*xdir;
    QPushButton* reverse;
    bool pending=false;
    QString selected;
    int at()const{return record->currentIndex()-1;}
    QJsonObject original()const{return rows.at(at()).toObject();}
    QString usedBy()const{
        if(at()<0)return {};
        const QJsonValue id=original().value("id");
        for(auto item:doc.root["assemblyOffsets"].toArray()){
            const auto mate=item.toObject();
            if(mate["datum"]==id || mate["thirdDatum"]==id)return QString("配合「%1」").arg(cadCaption(mate["name"].toString("装配配合")));
        }
        return {};
    }
    void select(){
        updating=true;stopPick();selected.clear();
        const auto d=original();
        type->setCurrentIndex(d["type"].toInt(2));
        origin->setText(vecText(readPoint(d["origin"])));
        axis->setText(vecText(readPoint(d["z"],{0,0,1})));
        xdir->setText(vecText(readPoint(d["x"],{1,0,0})));
        use->setCurrentIndex(0);
        updating=false;refresh();
    }
    bool loaded()override {
        record->addItem("新建基准",-1);
        QStringList names;
        for(const auto& item:rows){
            const auto d=item.toObject();
            const auto name=cadCaption(d["name"].toString());
            names.append(name.isEmpty()?type->itemText(d["type"].toInt(2)):name);
        }
        names=cadNames(names);
        int n=0;
        for(const auto& item:rows){
            const auto d=item.toObject();
            const int id=d["id"].toInt();
            record->addItem(names.at(n++),id);
        }
        const int idx=record->findData(initial);
        if(idx<0){say("指定的基准已删除，请重新选择。");return false;}
        record->setCurrentIndex(idx);select();
        return true;
    }
    bool frame(V& p,V& z,V& x,QString& error)const{
        if(type->currentIndex()<0){error="请选择基准类型。";return false;}
        if(!parseTriple(origin,"mm",p,error)){error.prepend("原点 · ");return false;}
        if(!parseTriple(axis,{},z,error)){error.prepend("Z 方向 · ");return false;}
        z.normalize();
        if(type->currentIndex()==2){
            if(!parseTriple(xdir,{},x,error)){error.prepend("X 参考方向 · ");return false;}
        }else{
            // 基准面和轴只由原点及 Z 方向定义，沿用原横向，退化时补一条正交方向。
            x=readPoint(original()["x"],{1,0,0});
            if(V::crossProduct(z,x.normalized()).lengthSquared()<1.e-12f)
                x=std::abs(z.x())<.92?V(1,0,0):V(0,1,0);
        }
        const V y=V::crossProduct(z,x.normalized());
        if(y.lengthSquared()<1.e-12f){error="X 参考方向不能与 Z 方向平行。";return false;}
        x=V::crossProduct(y.normalized(),z).normalized();
        return true;
    }
    void refresh()override {
        if(!ready || updating)return;
        pending=false;remove->setText("删除");
        const bool local=type->currentIndex()==2;
        definition->setRowVisible(xdir,local);
        xdir->setEnabled(local);
        if(!local && use->count()==4){
            updating=true;
            if(use->currentIndex()==3)use->setCurrentIndex(0);
            use->removeItem(3);updating=false;
        }else if(local && use->count()==3){
            use->addItem("仅 X 参考方向");compact(use);
        }
        definition->refreshLayout();
        const auto ref=usedBy();
        remove->setEnabled(at()>=0 && ref.isEmpty() && !pickButton->isChecked());
        remove->setToolTip(ref.isEmpty()?"删除所选基准，删除后可撤销。":"仍用于"+ref+"，请先修改配合。");
        V p,z,x;QString error;
        const bool valid=frame(p,z,x,error);
        if(valid){
            draw({-1,-1,0,p,z,FeatureKind::Origin});
            if(local)draw({-1,-1,0,p,x,FeatureKind::Origin},1);
        }else if(overlay)overlay->clear(0);
        if(overlay && (!local || !valid))overlay->clear(1);
        if(pickButton->isChecked()){say({});return;}
        if(!valid){say(error);return;}
        if(!ref.isEmpty() && (original()["type"].toInt()==0)!=(type->currentIndex()==0)){
            say("基准仍用于"+ref+"。切换平面和轴线前请先修改配合。");return;
        }
        const QString hint=local?"Z 方向和 X 参考方向确定局部坐标系。":
                                  type->currentIndex()==0?"Z 方向为基准面法向。":"Z 方向为基准轴正向。";
        say((selected.isEmpty()?QString():selected+"\n")+hint+(ref.isEmpty()?QString():"\n用于"+ref+"。"),true);
    }
    void chosen(const MateAnchor& f)override {
        const auto transform=assembly().effectiveWorldMatrix(f.slot);
        const int method=use->currentIndex();
        const V z=transform.mapVector(f.axis).normalized();
        if(method>=2 && z.isNull()){
            say("所选几何没有唯一方向。请选择平面、回转面、直边或圆边。");return;
        }
        updating=true;stopPick();
        if(method<=1)origin->setText(vecText(transform.map(f.point)));
        if(method==3)xdir->setText(vecText(z));
        else if(method!=1 && !z.isNull()){
            axis->setText(vecText(z));
            V x;QString error;
            if(method==0 && parseTriple(xdir,{},x,error) && V::crossProduct(z,x.normalized()).lengthSquared()<1.e-12f)
                xdir->setText(vecText(std::abs(z.x())<.92?V(1,0,0):V(0,1,0)));
        }
        selected=location(f.slot,f.dimension,f.index)+(method==0 && z.isNull()?"，仅提取原点。":"");
        updating=false;refresh();
    }
    void submit(bool erase)override{
        NativeMotionDocument now;
        if(!checkout(now))return;
        auto next=rows;
        if(erase){
            if(at()<0 || !usedBy().isEmpty())return;
            if(!pending){
                pending=true;remove->setText("确认删除");
                say("确认删除「"+record->currentText()+"」？");return;
            }
            next.removeAt(at());
        }else{
            refresh();
            if(!ok->isEnabled())return;
            V p,z,x;QString error;
            if(!frame(p,z,x,error)){say(error);return;}
            auto d=original();
            if(at()<0){
                d["id"]=nextId(rows);
                QSet<QString> names;
                for(auto item:rows)names.insert(item.toObject()["name"].toString());
                const auto stem=type->currentText();
                auto label=stem;
                for(int n=0;names.contains(label);++n)label=stem+" "+cadSuffix(n);
                d["name"]=label;
            }
            d["type"]=type->currentIndex();d["origin"]=pointArray(p);
            d["x"]=pointArray(x);d["y"]=pointArray(V::crossProduct(z,x).normalized());d["z"]=pointArray(z);
            if(at()<0)next.append(d);else next[at()]=d;
        }
        PlacementDraft draft;
        draft.document=now;draft.document.root["assemblyDatums"]=next;
        QString error;
        if(!solveMates(draft.document,int(assembly().instances.size()),draft.final,error) ||
           !relinkPlacement(model,source->placement,draft,error)){say(error);return;}
        commit(draft.document,erase?"删除装配基准":at()<0?"新建装配基准":"编辑装配基准");
    }
public:
    DatumEditor(Context& ctx,View* view,int id):
        CadEditor(ctx,view,"装配基准","mxAssemblyDatum","mxDatum"),initial(id),rows(doc.root["assemblyDatums"].toArray()){
        auto* target=section("装配基准");
        record=combo("mxDatumRecord","选择已有基准或新建。切换对象会重新读取已保存的参数。");
        type=combo("mxDatumType","基准面取法向，基准轴取轴线，局部坐标系另需 X 参考方向。");
        type->addItems({"基准面","基准轴","局部坐标系"});
        target->addRow("基准:",record);target->addRow("类型:",type);
        definition=section("位置与方向");
        use=combo("mxDatumUse","提取装配初始位置和方向。顶点或球心只提供原点，不建立随动引用。");
        use->addItems({"原点与 Z 方向","仅原点","仅 Z 方向"});
        definition->addRow("提取内容:",use);
        definition->addRow("几何类型:",line({kind,pickButton},true));
        origin=triple("mxDatumOrigin",true);axis=triple("mxDatumAxis");xdir=triple("mxDatumX");
        reverse=new QPushButton("反向",this);reverse->setObjectName("mxDatumReverse");
        reverse->setToolTip("反转 Z 方向，原点不动。");
        definition->addRow("原点 (mm):",origin);
        auto* zRow=row({axis,reverse});
        zRow->layout()->setSpacing(MxFunctions::UiMetrics::rowGap());
        definition->addRow("Z 方向:",zRow);
        definition->addRow("X 参考方向:",xdir);
        connect(record,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{if(ready)select();});
        for(auto* box:{type,kind,use})
            connect(box,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
                if(!ready || updating)return;
                stopPick();selected.clear();refresh();
            });
        connect(reverse,&QPushButton::clicked,this,[this]{
            V v;QString error;
            if(parseTriple(axis,{},v,error))axis->setText(vecText(-v));
            else{say(error);axis->setFocus();}
        });
        for(auto* edit:{origin,axis,xdir})
            connect(edit,&QLineEdit::textChanged,this,[this]{
                if(!ready || updating)return;
                stopPick();selected.clear();refresh();
            });
    }
};

class CadLinksEditor final : public CadEditor {
    struct Target {
        QString group,field;
        int id;
        QString bodyField,title;
        bool surface()const{return field=="surfaceRef" || field=="featureRefA";}
        bool sensorPoint()const{return group=="sensors" && (field=="pointA" || field=="pointB");}
        QString token()const{return group+"/"+QString::number(id)+"/"+field;}
    };
    QVector<Target> targets;
    Target target;
    QJsonObject object,reference;
    V savedPosition;
    Fold *fields,*geometry,*settings;
    QComboBox *which,*node,*method;
    int featureIndex=0;
    QLineEdit *filter,*position;
    QCheckBox *direction,*rebind;
    QLabel* currentLink;
    bool broken=false;
    int slot()const{return node->currentData().toInt();}
    int dim()const{return kind->currentData().toInt();}
    void collect(){
        const QMap<QString,QString> groupTitles={
            {"joints","运动副"},{"markers","标记点"},{"bodyDrives","运动体驱动"},{"sensors","测量"},
            {"scalarForces","标量力"},{"vectorForces","矢量力"},{"springs","弹簧"},{"threePointForces","三点力"},
            {"softStops","止挡"},{"tensionCables","只拉绳索"},{"scalarTorques","标量力矩"}};
        const QMap<QString,QString> fields={{"origin","原点"},{"localI","作用点"},{"localJ","反作用点"},
            {"actionPoint","作用点"},{"localOrigin","起点"},{"localTarget","目标点"},{"pointA","测点 A"},
            {"pointB","测点 B"},{"referencePoint","参考点"},{"momentPoint","取矩点"},{"localPosition","位置"},
            {"surfaceRef","目标几何"},{"featureRefA","起始几何"}};
        for(auto g=groupTitles.cbegin();g!=groupTitles.cend();++g)for(const auto& v:bound.collection(g.key())){
            const auto r=v.toObject();
            if(r.contains("pressureFace"))continue;
            for(auto k=fields.cbegin();k!=fields.cend();++k){
                const auto key=k.key();
                if(!r[key].isObject() || r[key].toObject().isEmpty())continue;
                if(key=="origin" && r.contains("actionPoint"))continue;
                if(key=="actionPoint" && r.contains("localI"))continue;
                if(key=="localPosition" && g.key()!="markers")continue;
                if((key=="surfaceRef" || key=="featureRefA") && g.key()!="sensors")continue;
                const int id=r["id"].toInt();
                QString body;
                if(key=="localI")body="bodyIId";
                if(key=="localJ")body="bodyJId";
                if(key=="actionPoint")body="bodyId";
                if(key=="referencePoint")body="targetBodyId";
                if(!r.contains(body))body.clear();
                const auto name=cadCaption(r["name"].toString());
                const auto text=(name.isEmpty()?g.value():name+" · "+g.value())+" · "+k.value();
                targets.push_back({g.key(),key,id,body,text});
            }
        }
    }
    bool loaded()override {
        collect();
        if(targets.isEmpty()){say("请先创建带位置参数的运动副、载荷或测量。");return false;}
        QStringList titles;
        for(const auto& t:targets)titles.append(t.title);
        titles=cadNames(titles);
        for(int i=0;i<targets.size();++i)targets[i].title=titles[i];
        node->addItem("全部零件",0);
        for(const auto& entry:assembly().instances)
            node->addItem(partName(int(entry.first)),int(entry.first));
        filterTargets();
        return true;
    }
    void filterTargets(){
        const auto token=which->currentData().toString();
        const auto term=filter->text().trimmed();
        {
            QSignalBlocker block(which);
            which->clear();
            for(const auto& t:targets)
                if(t.title.contains(term,Qt::CaseInsensitive)) {
                    which->addItem(t.title,t.token());
                    which->setItemData(which->count()-1,t.title,Qt::ToolTipRole);
                }
            which->setCurrentIndex(std::max(0,which->findData(token)));
        }
        which->setToolTip(which->currentText()+"\n切换对象将重新读取已保存的参数。");
        compact(which);
        int width=which->width();
        for(int i=0;i<which->count();++i)
            width=qMax(width,which->fontMetrics().horizontalAdvance(which->itemText(i))+36);
        which->view()->setMinimumWidth(qMin(600,width));
        if(which->currentData().toString()!=token)select();
    }
    void setFeature(int pid,int dim,int number){
        const QSignalBlocker n(node),k(kind);
        node->setCurrentIndex(std::max(0,node->findData(pid)));
        kind->setCurrentIndex(kind->findData(dim));
        const auto* part=assembly().node(slot());
        const int count=!part?0:dim==0?part->topoVertexPoints.size()-1:
                                      dim==1?part->edgeMap.Extent():part->faceMap.Extent();
        featureIndex=number>0 && number<=count?number:0;
    }
    void select(){
        updating=true;stopPick();
        const auto token=which->currentData().toString();
        if(token.isEmpty()){updating=false;refresh();return;}
        for(const auto& t:targets)if(token==t.token()){target=t;break;}
        object=bound.entity(target.group,target.id);
        const auto field=target.field;
        const bool surface=target.surface();
        reference=surface?object.value(field).toObject():object.value("cadReferences").toObject().value(field).toObject();
        const int d=reference.contains("vertexId")?0:reference.contains("edgeId")?1:2;
        const int number=reference.value(d==0?"vertexId":d==1?"edgeId":"faceId").toInt();
        const int pid=reference.value("nodeId").toInt();
        // 旧编号仍存在也不代表同一几何。签名、顶点位置或归属变动后必须由用户重新选择。
        broken=false;
        if(!reference.isEmpty()){
            const auto test=motionCadReference(assembly(),bound,hitAt(pid,d,number),V());
            const auto identity=d==0?"position":"signature";
            broken=test.isEmpty() || reference.value(identity)!=test.value(identity) ||
                   (reference.contains("owner") && reference.value("owner")!=test.value("owner"));
        }
        currentLink->setText(reference.isEmpty()?"独立坐标":broken?partName(pid)+"（已失效）":location(pid,d,number));
        fields->refreshLayout();
        setFeature(pid,d,broken?0:number);
        kind->setEnabled(!surface);
        method->setCurrentIndex(0);
        direction->setChecked(reference.contains("localAxis"));
        direction->setEnabled(!surface && (target.group=="joints" || (target.group=="sensors" && object.contains("planeNormal"))));
        rebind->setChecked(false);rebind->setEnabled(!target.bodyField.isEmpty() || target.sensorPoint());
        savedPosition=fromPoint(object.value(field));
        if(target.group=="sensors" && !surface){
            int body=-1;
            if(target.sensorPoint()){
                const auto p=object.value(field).toObject();
                savedPosition=fromPoint(p["localPos"]);body=p["bodyId"].toInt(-1);
            }else if(field=="referencePoint")body=object.value("targetBodyId").toInt(-1);
            if(body>=0)savedPosition+=fromPoint(bound.entity("bodies",body)["centerOfMass"]);
        }
        position->setText(surface?QString():vecText(savedPosition));
        updating=false;refresh();
    }
    void chosen(const MateAnchor& f)override {
        if(!featureIndex && slot()>0 && f.slot!=slot()){
            say("请在「"+partName(slot())+"」上拾取"+kind->currentText()+"。");return;
        }
        updating=true;stopPick();
        setFeature(f.slot,f.dimension,f.index);
        updating=false;refresh();
    }
    void refresh()override{
        if(!ready || updating)return;
        const bool selected=which->currentIndex()>=0;
        geometry->setEnabled(selected);
        settings->setVisible(selected && !target.surface());
        settings->setEnabled(selected && !target.surface());
        remove->setEnabled(selected && !target.surface() && !reference.isEmpty() && !pickButton->isChecked());
        remove->setToolTip(target.surface()?"距离测量需要目标几何，请重新拾取。":"保留当前位置和方向，解除此字段的几何引用。");
        settings->setRowVisible(position,method->currentIndex()==2);
        position->setEnabled(method->currentIndex()==2);
        settings->refreshLayout();
        if(!selected){
            currentLink->clear();
            if(overlay)overlay->clear(0);
            say("未找到匹配的对象，请更改查找条件。");return;
        }
        if(pickButton->isChecked()){say({});return;}
        if(slot()<1 || featureIndex<1){
            if(overlay)overlay->clear(0);
            say(broken?"原引用已失效，请重新拾取。":"");return;
        }
        QString error;
        MateAnchor f{slot(),dim(),featureIndex};
        if(!extract(assembly(),hitAt(f.slot,f.dimension,f.index),f.point,f.axis,error)){
            if(overlay)overlay->clear(0);
            say(error);return;
        }
        f.kind=f.axis.isNull()?FeatureKind::Center:FeatureKind::Axis;
        draw(f);
        QString summary=location(f.slot,f.dimension,f.index);
        if(!target.surface()){
            if(direction->isEnabled() && direction->isChecked() && f.axis.isNull()){
                say("所选几何无法确定方向。请选择平面、回转面、直边或圆边。");return;
            }
            V p=savedPosition;
            if(method->currentIndex()==1)p=assembly().effectiveWorldMatrix(f.slot).map(f.point);
            else if(method->currentIndex()==2 && !parseTriple(position,"mm",p,error)){say(error);return;}
            summary+="\n装配坐标 (mm)  "+vecText(p);
        }
        say(summary,true);
    }
    void submit(bool erase)override{
        NativeMotionDocument now;
        if(!checkout(now) || which->currentIndex()<0)return;
        if(now.entity(target.group,target.id)!=object){
            say("所选对象已更改，请重新打开几何引用。");return;
        }
        auto obj=object;
        const auto field=target.field;
        auto links=obj.value("cadReferences").toObject();
        if(erase){
            if(target.surface() || !links.contains(field))return;
            links.remove(field);
        }else{
            refresh();if(!ok->isEnabled())return;
            const auto hit=hitAt(slot(),dim(),featureIndex);
            const auto transform=assembly().effectiveWorldMatrix(slot());
            V anchor,axis;QString error;
            if(!extract(assembly(),hit,anchor,axis,error)){say(error);return;}
            if(target.surface()){
                const auto ref=measurementFeatureReference(assembly(),hit,dim()==1);
                if(ref.isEmpty()){say("所选几何无法用于测量，请重新拾取。");return;}
                obj[field]=ref;
                obj.remove(field=="surfaceRef"?"surfaceTriangles":"featureTrianglesA");
            }else{
                V world=savedPosition;
                if(method->currentIndex()==1)world=transform.map(anchor);
                else if(method->currentIndex()==2 && !parseTriple(position,"mm",world,error)){say(error);return;}
                if(!direction->isEnabled() || !direction->isChecked())axis=V();
                const auto ref=motionCadReference(assembly(),bound,hit,world,transform.mapVector(axis));
                const int owner=ref["owner"].toInt(-1);
                if(ref.isEmpty() || owner==-2){say("无法确定唯一实例或所属运动体。");return;}
                if(rebind->isChecked() && rebind->isEnabled()){
                    if(owner<0){say("请先将实例绑定到运动体。");return;}
                    if(target.sensorPoint()){
                        auto p=obj.value(field).toObject();p["bodyId"]=owner;obj[field]=p;
                    }else obj[target.bodyField]=owner;
                    if(obj.contains("bodyIId") && obj.value("bodyIId")==obj.value("bodyJId")){
                        say("作用体与反作用体不能相同。请改选实例或取消改绑运动体。");return;
                    }
                }
                links[field]=ref;
            }
        }
        if(links.isEmpty())obj.remove("cadReferences");else obj["cadReferences"]=links;
        // 单独刷新当前字段，保留同一对象上尚待修复的其余引用和原值。
        if(!erase){
            auto single=obj;
            if(!target.surface()){
                single["cadReferences"]=QJsonObject{{field,links.value(field)}};
                single.remove("surfaceRef");single.remove("featureRefA");
            }else{
                single.remove("cadReferences");single.remove(field=="surfaceRef"?"featureRefA":"surfaceRef");
            }
            auto isolated=bound;
            isolated.root["motionData"]=QJsonObject{{target.group,QJsonArray{single}},{"bodies",bound.collection("bodies")}};
            const auto errors=refreshMotionCadLinks(assembly(),isolated);
            if(!errors.isEmpty()){say(errors.join("\n"));return;}
            const auto fixed=isolated.entity(target.group,target.id);
            for(const auto& k:fixed.keys())if(k!="cadReferences")obj[k]=fixed[k];
        }
        updateRow(now,target.group,obj);
        commit(now,erase?"解除几何引用":"编辑几何引用");
    }
public:
    CadLinksEditor(Context& ctx,View* view):CadEditor(ctx,view,"几何引用","mxCadReferences","mxLink"){
        fields=section("对象与字段");
        filter=new QLineEdit(this);filter->setObjectName("mxLinkFilter");
        filter->setPlaceholderText("名称、类型或字段");filter->setClearButtonEnabled(true);
        which=combo("mxLinkTarget","选择要关联的对象与字段，切换对象将重新读取已保存的参数。");
        fields->addRow("查找:",filter);fields->addRow("目标字段:",which);
        currentLink=new QLabel(this);currentLink->setObjectName("mxLinkCurrent");currentLink->setWordWrap(true);
        currentLink->setTextFormat(Qt::PlainText);
        currentLink->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        fields->addRow("当前引用:",currentLink);
        geometry=section("引用几何");
        node=combo("mxLinkInstance","选择零件名称后，在视口拾取该零件的面、边或顶点。");
        geometry->addRow("零件:",node);
        geometry->addRow("几何类型:",line({kind,pickButton},true));
        settings=section("位置与随动");
        method=combo("mxLinkMethod","位置按装配初始坐标确定，建立引用后随装配变化更新。");
        method->addItems({"保留当前坐标","使用几何特征点","指定装配坐标"});
        position=triple("mxLinkPosition",true);
        direction=new QCheckBox("方向跟随几何",this);direction->setObjectName("mxLinkAxis");
        direction->setToolTip("适用于运动副轴向或测量平面法向，所选几何必须提供方向。");
        rebind=new QCheckBox("采用所选零件的运动体",this);rebind->setObjectName("mxLinkBody");
        rebind->setToolTip("将当前点所属的运动体改为所选零件唯一绑定的运动体。");
        settings->addRow("位置定义:",method);settings->addRow("位置 (mm):",position);
        settings->addRow(direction);settings->addRow(rebind);
        connect(filter,&QLineEdit::textChanged,this,[this]{if(ready)filterTargets();});
        connect(which,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{if(ready)select();});
        for(auto* box:{node,kind})
            connect(box,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
                if(!ready || updating)return;
                setFeature(slot(),dim(),0);stopPick();refresh();
            });
        connect(method,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refresh();});
        connect(position,&QLineEdit::textChanged,this,[this]{refresh();});
        for(auto* check:{direction,rebind})connect(check,&QCheckBox::toggled,this,[this]{refresh();});
    }
};

View* editView(Context& ctx){
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm || vm->getModelData()!=ctx.model || !vm->getPreRenderWidget() ||
       MotionPanelHub::instance()->isImportingMotionJson())return nullptr;
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    return vm->getPreRenderWidget();
}
}
void datumPanel(Context& ctx,int initial){
    if(auto* view=editView(ctx)) (new DatumEditor(ctx,view,initial))->openEditor("mxDatum","删除");
}
void referencesPanel(Context& ctx){
    if(auto* view=editView(ctx)) (new CadLinksEditor(ctx,view))->openEditor("mxLink","解除引用");
}
}
