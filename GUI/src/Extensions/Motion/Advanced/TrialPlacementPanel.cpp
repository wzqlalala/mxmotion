#pragma execution_character_set("utf-8")
#include "TrialPlacementPlan.h"
#include "TrialMateModel.h"
#include "TrialPlacementGizmo.h"
#include "TrialPlacementSelection.h"
#include "TrialAssemblyMap.h"
#include "TrialAssemblyNames.h"
#include "MotionTrial.h"
#include "MotionJsonBridge.h"
#include "MotionPanelHub.h"
#include "MotionMeasurementPanels.h"
#include "MotionUiHelpers.h"
#include "mPanelHostProvider.h"
#include "mFramelessMessageBox.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mGetSetTypeTemplate.h"
#include "mFoldSection.h"
#include "mMotionPickerActivate.h"
#include "NativePhysicalInput.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"
#include "PickCommonFunction.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QComboBox>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QListWidget>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QPointer>
#include <cmath>
#include <algorithm>
#include <QRegularExpression>

namespace MxMotionExt {
int placementPartAt(mxr::CCSMRendWidget*,const QPoint&);
namespace Trial {
using namespace MechMainWindow;
using namespace MotionOcc;
namespace {
QString coords(const QVector3D& p){
    auto value=[](float v){
        // 装配变换保留单精度矩阵，显示时抑制大坐标相减产生的尾差。
        const auto number=std::abs(v)<1.e-6f?0.:std::abs(v)>=.01f?std::round(double(v)*1.e4)/1.e4:double(v);
        return QString::number(number,'g',8);
    };
    return QString("%1, %2, %3 mm").arg(value(p.x()),value(p.y()),value(p.z()));
}
bool activeSurface(mxr::CCSMRendWidget* surface,ModelData::mModelData* model){
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    return surface && vm && vm->getModelData()==model && vm->getPreRenderWidget()==surface && surface->getPreRender();
}
struct Load {
    QString error;
    PlacementSource source;
};
}
class PlacementPanel final:public QWidget {
    ModelData::mModelData* model;
    QPointer<mxr::CCSMRendWidget> surface;
    QPointer<PlacementGizmo> gizmo;
    NativeMotionDocument doc;
    QMap<int,int> liveToSlot,slotToLive;
    std::shared_ptr<Load> data;
    PlacementDraft draft;
    QVector<int> ids;
    QSet<int> previewed;
    PartHighlight selection;
    void highlight(bool restore=false) {
        if(!activeSurface(surface,model))return;
        if(restore){selection.restore(surface);return;}
        QSet<int> active;
        for(int id:ids)if(slotToLive.contains(id))active.insert(slotToLive.value(id));
        selection.set(surface,active);
    }
    QVector<QLineEdit*> values;
    QVBoxLayout* layout;
    QTimer timer;
    QPushButton *pick,*reset,*accept,*apply;
    QCheckBox *preview,*handles,*constrained;
    QComboBox *frame,*centerMode;
    QListWidget* instances;
    QLineEdit *filter,*customAxis;
    mPointPickerWidget* pivot;
    QLabel *summary,*names;
    QMap<int,QString> partNames;
    FoldSection *objects,*rotation,*result;
    bool valid=false,ready=false,locked=false,pressed=false;
    QPoint pressPoint;
    QStringList beforeDrag;
    double dragStart[6]{};
    bool projected=false,previousProjected=false;
    int freedomId=-1;
    QString freedom;
    QMatrix4x4 solved,referenceAxes;
    QVector3D referenceCenter;
    int dragAxis=-1;
    FoldSection* group(const QString& text){
        auto* section=new FoldSection(text,this);
        layout->addWidget(section);
        return section;
    }
    void tell(const QString& text,bool ok=false) {
        valid=ok;
        accept->setEnabled(ok);apply->setEnabled(ok);
        result->setVisible(!text.isEmpty());
        if(text!=summary->text()){summary->setText(text);result->refreshLayout();}
    }
    void draw(const MxGeo::Poses& delta) {
        drawPlacement(surface,slotToLive,previewed,delta);
        setProperty("previewCount",previewed.size());
    }
    // 从约束解恢复输入栏中相同的局部 X、Y、Z 顺序，避免下一次拖动又从不可行的目标起算。
    void writeTransform(const QMatrix4x4& transform,const QMatrix4x4& axes,const QVector3D& pivotAt){
        const auto inv=axes.transposed();
        const auto t=inv.mapVector(transform.map(pivotAt)-pivotAt);
        const auto r=inv*transform*axes;
        const auto cy=std::hypot(double(r(0,0)),double(r(1,0)));
        const double scale=57.29577951308232;
        const double n[]={t.x(),t.y(),t.z(),cy<1.e-6?0.:scale*std::atan2(r(2,1),r(2,2)),
            scale*std::atan2(-r(2,0),cy),scale*(cy<1.e-6?std::atan2(-r(0,1),r(1,1)):std::atan2(r(1,0),r(0,0)))};
        for(int i=0;i<6;++i){
            const QSignalBlocker quiet(values[i]);
            values[i]->setText(QString::number(std::abs(n[i])<1.e-6?0.:n[i],'g',10));
        }
    }
    bool customFrame(QMatrix4x4& axes,QString& error)const{
        const auto text=customAxis->text().split(QRegularExpression("[,，]"));
        QVector3D z;
        error="请输入三个无量纲方向分量，如 1, 1, 0。";
        if(text.size()!=3)return false;
        for(int i=0;i<3;++i){
            bool valid=false;z[i]=text[i].trimmed().toFloat(&valid);
            if(!valid || !std::isfinite(z[i]))return false;
        }
        if(z.lengthSquared()<1.e-12f || !std::isfinite(z.lengthSquared())){error="转轴方向无效。";return false;}
        z.normalize();
        const auto base=std::abs(z.x())>.95f?QVector3D(0,1,0):QVector3D(1,0,0);
        const auto y=QVector3D::crossProduct(z,base).normalized();
        axes.setColumn(0,QVector4D(QVector3D::crossProduct(y,z),0));
        axes.setColumn(1,QVector4D(y,0));axes.setColumn(2,QVector4D(z,0));
        error.clear();return true;
    }
    void attachToFeature(const QPoint& p){
        if(!ready || !activeSurface(surface,model))return;
        const auto old=valid?solved:QMatrix4x4();
        for(int dim:{0,1,2}){
            int index=0;
            const int id=liveToSlot.value(placementTopologyAt(surface,p,dim,index));
            if(id<=0 || index<=0)continue;
            MateAnchor f{id,dim,index};QString error;
            if(!mateAnchor(data->source,doc,f,error))continue;
            const auto pose=data->source.assembly.effectiveWorldMatrix(id);
            auto origin=pose.map(f.point);
            auto axis=pose.mapVector(f.axis);
            if(valid && preview->isChecked()){
                const auto previewDelta=draft.deltas.value(id);
                const auto undo=old.inverted();
                origin=undo.map(previewDelta.map(origin));
                axis=previewDelta.mapVector(axis);
            }
            {
                QSignalBlocker q1(pivot),q2(centerMode),q3(frame),q4(customAxis);
                pivot->setCoordinate(origin);centerMode->setCurrentIndex(2);
                rotation->setRowVisible(pivot,true);
                if(!axis.isNull()){
                    customAxis->setText(QString("%1, %2, %3").arg(axis.x(),0,'g',9).arg(axis.y(),0,'g',9).arg(axis.z(),0,'g',9));
                    frame->setCurrentIndex(frame->findData(-2));
                    objects->setRowVisible(customAxis,true);
                    if(!customFrame(referenceAxes,error))return tell(error);
                }
            }
            objects->refreshLayout();rotation->refreshLayout();
            writeTransform(old,referenceAxes,origin);refresh();
            tell(QString("指南针已附着 · %1 · %2\n").arg(partNames.value(id),f.label)+summary->text(),valid);
            return;
        }
        tell("请将中心圆点拖到顶点、直边、圆边或解析面。",valid);
    }
    void refresh() {
        timer.stop();
        if(!ready || locked)return;
        if(!activeSurface(surface,model)){draw({});return tell("请切换回原视口后重新选择。");}
        valid=false;
        highlight();
        const auto& assembly=data->source.assembly;
        QStringList labels;
        for(int id:ids)if(assembly.node(id))labels<<partNames.value(id);
        objects->setRowVisible(names,!labels.isEmpty());
        names->setText(labels.isEmpty()?"":labels.size()==1?labels.front():
            QString("%1 个零件　首件 %2").arg(labels.size()).arg(labels.first()));
        names->setToolTip(labels.join("\n"));
        PlacementFrame basis;QString issue;
        auto fail=[&](const QString& text){
            draw({});if(gizmo)gizmo->updatePlacement({},QMatrix4x4(),false);
            tell(text);
        };
        const int frameId=frame->currentData().toInt();
        if(ids.isEmpty())return fail({});
        if(!placementFrame(data->source,doc,ids,frameId,basis,issue))return fail(issue);
        if(frameId==-2 && !customFrame(basis.axes,issue))return fail(issue);
        if(freedomId!=ids.front()){
            freedomId=ids.front();
            freedom=MxGeo::assemblyFreedom(doc,int(assembly.instances.size()),freedomId);
        }
        if(!freedom.isEmpty())names->setText(names->text()+"\n"+(ids.size()>1?QString("首件 "):QString())+freedom);
        double n[6]{};
        for(int i=0;i<6;++i){
            const auto text=values.at(i)->text().trimmed();
            if(text.isEmpty() || !parsePhysicalValue(text,i<3?"mm":"°",n[i],issue) || !std::isfinite(n[i]) || std::abs(n[i])>1.e9)
                return fail(QString("%1%2　%3").arg(i<3?"平移 ":"绕 ").arg(QString("XYZ").mid(i%3,1))
                        .arg(issue.isEmpty()?(i<3?"请输入长度。":"请输入转角。"):issue));
        }
        const auto center=centerMode->currentIndex()==2?pivot->coordinate():centerMode->currentIndex()==1?basis.origin:basis.center;
        const auto shift=basis.axes.mapVector(QVector3D(float(n[0]),float(n[1]),float(n[2])));
        QMatrix4x4 delta;delta.translate(center+shift);
        for(int i=2;i>=0;--i)delta.rotate(float(n[i+3]),basis.axes.column(i).toVector3D());
        delta.translate(-center);
        referenceCenter=center;referenceAxes=basis.axes;
        const bool moved=placedDocument(data->source,doc,ids,delta,draft,issue,projected);
        solved=moved?draft.deltas.value(ids.front()):QMatrix4x4();
        const bool shown=moved && preview->isChecked();
        draw(shown?draft.deltas:MxGeo::Poses{});
        QString readout;
        if(moved && draft.deltas.size()>1){
            const QVector3D skew(solved(2,1)-solved(1,2),solved(0,2)-solved(2,0),solved(1,0)-solved(0,1));
            const double turn=std::atan2(double(skew.length()),double(solved(0,0))+solved(1,1)+solved(2,2)-1.)*57.295779513;
            readout=QString("共移动 %1 件").arg(draft.deltas.size());
            if(turn>1.e-4)readout=QString("首件转动 %1°  ·  ").arg(turn,0,'g',5)+readout;
        }
        if(gizmo)gizmo->updatePlacement(shown?solved.map(center):center,basis.axes,handles->isChecked(),shown?readout:QString());
        if(!issue.isEmpty())return tell(issue);
        if(!moved)return tell("中心　"+coords(basis.center));
        auto hint="原中心　"+coords(basis.center)+"\n新中心　"+coords(solved.map(basis.center));
        if(!readout.isEmpty())hint+="\n"+readout;
        
        if(draft.followers)hint+=QString("\n另有 %1 个零件随配合移动。").arg(draft.followers);
        tell(hint,true);
    }
    void resetData() {
        projected=false;
        for(auto* v:values){QSignalBlocker block(v);v->setText("0");}
        refresh();
    }
    void commit(bool closing) {
        refresh();
        if(!valid || locked || !activeSurface(surface,model))return;
        const auto now=measurementDocument();
        if(trialSourceKey(doc,-1)!=trialSourceKey(now,-1) || doc.bodyPartBindings!=now.bodyPartBindings ||
           doc.collection("sensors")!=now.collection("sensors")){
            draw({});tell("模型已更改，请重新打开精确移动。");return;
        }
        auto after=now;
        after.root["assemblyPositions"]=draft.document.root["assemblyPositions"];
        draft.document=after;
        QString issue;
        if(!relinkPlacement(model,data->source,draft,issue)){draw({});tell(issue);return;}
        auto* target=model;
        auto* hub=MotionPanelHub::instance();
        const bool showHandles=handles->isChecked();
        const auto selected=ids;
        const auto saved=draft.document;
        const auto changed=draft.final;
        const auto what=QString("移动 %1 个零件").arg(ids.size());
        locked=true;
        highlight(true);draw({});
        QPointer<PlacementPanel> guard(this);
        commitTrialEdit(target,saved,what);
        if(closing){
            if(guard && isVisible())if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
            return;
        }
        if(guard && isVisible() && activeSurface(surface,model)){
            doc=measurementDocument();
            for(auto& pair:data->source.assembly.instances)pair.second.worldTransform=changed.value(int(pair.first));
            locked=false;freedomId=-1;resetData();return;
        }
        // 与几何联动的质心等字段改变后，原管理器会关闭面板，使用新的模型记录继续编辑。
        QTimer::singleShot(0,hub,[hub,target,showHandles,selected]{
            if(activeMeasurementModel()!=target)return;
            hub->openAssemblyPlacement(showHandles);
            auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            if(!vm || !vm->getPreRenderWidget())return;
            auto* w=vm->getPreRenderWidget()->window()->findChild<QWidget*>("mxComponentPlacement");
            if(auto* p=dynamic_cast<PlacementPanel*>(w))p->selectIds(selected);
        });
    }
    void selectIds(const QVector<int>& selected) {
        ids=selected;projected=false;
        if(!ready)return;
        QSignalBlocker quiet(instances);
        for(int i=0;i<instances->count();++i){
            auto* item=instances->item(i);
            item->setCheckState(ids.contains(item->data(Qt::UserRole).toInt())?Qt::Checked:Qt::Unchecked);
        }
        refresh();
    }
    void loaded() {
        if(!data->error.isEmpty()){tell(data->error);return;}
        if(!activeSurface(surface,model)){tell("请在当前视口重新打开精确移动。");return;}
        if(int(data->source.assembly.instances.size())!=liveToSlot.size()){
            tell("STEP 实体数与当前装配不符。请检查几何来源。");return;
        }
        QSignalBlocker quiet(instances);
        partNames=assemblyNames(data->source.assembly);
        for(const auto& part:data->source.assembly.instances){
            int id=int(part.first);
            const auto label=partNames.value(id)+
                (fixedInstance(doc.root.value("assemblyOffsets").toArray(),id)?"（固定）":"");
            auto* item=new QListWidgetItem(label,instances);
            item->setData(Qt::UserRole,id);item->setToolTip(label);
            item->setCheckState(ids.contains(id)?Qt::Checked:Qt::Unchecked);
        }
        ready=true;
        setProperty("ready",true);
        pick->setEnabled(true);
        pick->setChecked(ids.empty() || handles->isChecked());
        filter->setEnabled(true);refresh();
    }
protected:
    void hideEvent(QHideEvent* event) override {
        if(gizmo)gizmo->cancelDrag();
        timer.stop();highlight(true);draw({});
        if(gizmo)gizmo->hide();
        QWidget::hideEvent(event);
    }
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        if(ready)timer.start();
    }
    bool eventFilter(QObject* obj,QEvent* ev) override {
        if(!ready || !isVisible() || locked || !surface || (obj!=surface && obj!=surface->getOsgWidget()) || !pick->isChecked() ||
           !activeSurface(surface,model) || qApp->property("mxTrialPicking").toBool())return false;
        if(ev->type()==QEvent::KeyPress && static_cast<QKeyEvent*>(ev)->key()==Qt::Key_Escape){
            pressed=false;pick->setChecked(false);return true;
        }
        if(ev->type()!=QEvent::MouseButtonPress && ev->type()!=QEvent::MouseButtonRelease)return false;
        const auto* m=static_cast<QMouseEvent*>(ev);
        if((m->modifiers()&~Qt::ControlModifier) || (m->buttons()&Qt::MiddleButton) ||
           (m->button()!=Qt::LeftButton && !(m->button()==Qt::RightButton && m->modifiers().testFlag(Qt::ControlModifier))))return false;
        if(ev->type()==QEvent::MouseButtonPress){pressPoint=m->pos();pressed=true;return true;}
        if(!pressed)return false;
        pressed=false;
        if((m->pos()-pressPoint).manhattanLength()>QApplication::startDragDistance())return true;
        auto live=placementPartAt(surface,surface->mapFromGlobal(m->globalPos()));
        const int id=liveToSlot.value(live,-1);
        if(id<1)return true;
        auto selected=ids;
        if(m->button()==Qt::RightButton)selected.removeAll(id);
        else {
            if(!m->modifiers().testFlag(Qt::ControlModifier))selected.clear();
            if(!selected.contains(id))selected.append(id);
        }
        selectIds(selected);
        if(auto* item=instances->item(id-1))instances->scrollToItem(item);
        return true;
    }
public:
    ~PlacementPanel()override {highlight(true);draw({});delete gizmo.data();}
    bool fromTree(const QSet<int>& parts){
        if(locked || !activeSurface(surface,model))return false;
        QVector<int> selected;
        for(auto it=slotToLive.cbegin();it!=slotToLive.cend();++it)
            if(parts.contains(it.value()))selected.append(it.key());
        if(selected.isEmpty())return false;
        if(gizmo)gizmo->cancelDrag();
        selectIds(selected);return true;
    }
    void toggleHandles(){handles->toggle();if(handles->isChecked())pick->setChecked(true);}
    PlacementPanel(mxr::CCSMRendWidget* view,const NativeMotionDocument& input,
                   const std::vector<int>& initial,bool drag):model(activeMeasurementModel()),surface(view),doc(input){
        setObjectName("mxComponentPlacement");
        liveToSlot=sourcePartMap(model,doc);
        for(auto it=liveToSlot.cbegin();it!=liveToSlot.cend();++it)slotToLive.insert(it.value(),it.key());
        for(int live:initial)if(liveToSlot.contains(live))ids.append(liveToSlot.value(live));
        layout=new QVBoxLayout(this);layout->setSpacing(MxFunctions::UiMetrics::rowGap());
        buildObjects();
        buildTransform(drag);
        buildConfirmation();
        attachHandles(view);
        loadAssembly(input);
    }
private:
    void buildObjects() {
        objects=group("移动对象");
        auto* row=new QWidget(objects);
        auto* controls=new QHBoxLayout(row);controls->setContentsMargins(0,0,0,0);
        pick=new QPushButton("拾取零件",row);pick->setCheckable(true);pick->setObjectName("mxMoveParts");
        pick->setToolTip("单击选取零件。Ctrl 加左键添加，Ctrl 加右键移除。按 Esc 结束拾取。");
        pick->setEnabled(false);
        auto* clear=new QPushButton("清空",row);clear->setObjectName("mxMoveClear");
        controls->addWidget(pick,2);controls->addWidget(clear,1);objects->addRow(row);
        filter=new QLineEdit(objects);filter->setPlaceholderText("搜索零件名称");filter->setClearButtonEnabled(true);
        filter->setObjectName("mxMoveFilter");filter->setEnabled(false);objects->addRow(filter);
        instances=placementList(objects);instances->setObjectName("mxMoveInstances");instances->setFixedHeight(108);
        instances->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);instances->setTextElideMode(Qt::ElideMiddle);objects->addRow(instances);
        names=new QLabel(objects);names->setObjectName("mxMoveNames");names->setTextFormat(Qt::PlainText);
        names->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);names->setWordWrap(true);names->setFont(pick->font());objects->addRow(names);
        frame=new QComboBox(objects);frame->setObjectName("mxMoveFrame");
        frame->addItem("世界坐标",0);frame->addItem("首件局部坐标",-1);
        for(auto d:doc.root["assemblyDatums"].toArray()){
            auto datum=d.toObject();
            if(datum["type"].toInt()==2)frame->addItem(datum["name"].toString(),datum["id"].toInt());
        }
        frame->addItem("指定轴向",-2);
        objects->addRow("方向参考:",frame);
        customAxis=new QLineEdit("0, 0, 1",objects);customAxis->setObjectName("mxMoveCustomAxis");
        customAxis->setToolTip("输入轴向三个分量，或把指南针中心拖到边、面上。绕 Z 旋转即绕指定轴转动。");
        objects->addRow("Z 方向:",customAxis);objects->setRowVisible(customAxis,false);
        connect(customAxis,&QLineEdit::textChanged,this,[this]{projected=false;timer.start();});
        connect(instances,&QListWidget::itemChanged,this,[this](QListWidgetItem* item){
            const int id=item->data(Qt::UserRole).toInt();
            projected=false;
            if(item->checkState()==Qt::Checked){if(!ids.contains(id))ids.append(id);}
            else ids.removeAll(id);
            refresh();
        });
        connect(filter,&QLineEdit::textChanged,this,[this](const QString& key){
            for(int i=0;i<instances->count();++i)instances->item(i)->setHidden(!instances->item(i)->text().contains(key.trimmed(),Qt::CaseInsensitive));
        });
        connect(clear,&QPushButton::clicked,this,[this]{selectIds({});});
        connect(pick,&QPushButton::toggled,this,[this](bool on){if(on && surface)surface->setFocus();});
        connect(frame,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            objects->setRowVisible(customAxis,frame->currentData().toInt()==-2);
            objects->refreshLayout();projected=false;refresh();
        });
    }
    void buildTransform(bool drag) {
        auto* shifts=group("平移");rotation=group("旋转");
        for(int i=0;i<6;++i){
            const bool angle=i>=3;
            auto* section=angle?rotation:shifts;
            auto* v=new QLineEdit("0",section);
            const QString axis=QString("XYZ").mid(i%3,1);
            v->setObjectName("mxMove"+QString(angle?"R":"D")+axis);
            v->setToolTip(angle?"正角按右手定则。可输入 30° 或 0.5 rad。":"可输入 12 mm、1.2 cm 或 0.012 m。");
            section->addRow((angle?"绕 "+axis+" (°):":axis+" (mm):"),v);
            values.append(v);
        }
        centerMode=new QComboBox(rotation);centerMode->setObjectName("mxMoveCenterMode");
        centerMode->addItems({"选择集中心","参考系原点","指定点"});rotation->addRow("旋转中心:",centerMode);
        pivot=new mPointPickerWidget("指定中心 (mm)","模型拾取",rotation);
        pivot->setObjectName("mxMoveCenter");installSafePointPickerCalculator(pivot);
        pivot->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        rotation->addRow(pivot);rotation->setRowVisible(pivot,false);
        auto* options=new QWidget(rotation);auto* choices=new QHBoxLayout(options);choices->setContentsMargins(0,0,0,0);
        preview=new QCheckBox("预览位置",options);preview->setObjectName("mxMovePreview");preview->setChecked(true);
        preview->setToolTip("橙色框标记所选零件的原位置，实体预览移动后的位置。");
        handles=new QCheckBox("移动与旋转",options);handles->setObjectName("mxMoveGizmo");handles->setChecked(drag);
        handles->setToolTip("拖动指南针的轴、平面或圆环。中心圆点可拖到几何上对齐。Esc 取消，W 切换显示。");
        choices->addWidget(preview);choices->addWidget(handles);rotation->addRow(options);
        constrained=new QCheckBox("沿约束拖动",rotation);constrained->setObjectName("mxMoveConstrained");
        constrained->setToolTip("勾选时将拖动投影到剩余自由度。关闭后拖动目标必须精确满足配合。数值输入始终严格检查。");
        constrained->setChecked(true);rotation->addRow(constrained);rotation->setRowVisible(constrained,drag);
        connect(constrained,&QCheckBox::toggled,this,[this]{projected=false;refresh();});
        reset=new QPushButton("恢复原位",rotation);reset->setObjectName("mxMoveReset");rotation->addRow(reset);
        timer.setSingleShot(true);timer.setInterval(70);
        connect(&timer,&QTimer::timeout,this,[this]{refresh();});
        for(auto* edit:values){
            connect(edit,&QLineEdit::textChanged,this,[this]{if(dragAxis<0)projected=false;timer.start();});
            connect(edit,&QLineEdit::editingFinished,this,[this]{refresh();});
        }
        connect(centerMode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int which){
            rotation->setRowVisible(pivot,which==2);rotation->refreshLayout();projected=false;refresh();
        });
        connect(pivot,&mPointPickerWidget::coordinateChanged,this,[this]{projected=false;refresh();});
        connect(pivot,&mPointPickerWidget::pickControllerActivated,this,[this]{pick->setChecked(false);draw({});});
        connect(preview,&QCheckBox::toggled,this,[this]{refresh();});
        connect(handles,&QCheckBox::toggled,this,[this](bool yes){
            rotation->setRowVisible(constrained,yes);rotation->refreshLayout();
            if(yes)preview->setChecked(true);refresh();
        });
        connect(reset,&QPushButton::clicked,this,[this]{resetData();});
    }
    void buildConfirmation() {
        result=group("位置检查");summary=new QLabel(result);summary->setObjectName("mxMoveStatus");
        summary->setTextFormat(Qt::PlainText);summary->setWordWrap(true);summary->setFont(pick->font());
        summary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);result->addRow(summary);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Apply|QDialogButtonBox::Cancel,this);
        accept=buttons->button(QDialogButtonBox::Ok);accept->setText("确定");accept->setObjectName("mxMoveOk");
        apply=buttons->button(QDialogButtonBox::Apply);apply->setText("应用");apply->setObjectName("mxMoveApply");
        auto* cancel=buttons->button(QDialogButtonBox::Cancel);cancel->setText("取消");cancel->setObjectName("mxMoveCancel");
        layout->addWidget(buttons);layout->addStretch(1);
        connect(apply,&QPushButton::clicked,this,[this]{commit(false);});
        connect(accept,&QPushButton::clicked,this,[this]{commit(true);});
        connect(cancel,&QPushButton::clicked,this,[this]{
            draw({});if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
        });
    }
    void attachHandles(mxr::CCSMRendWidget* view) {
        view->installEventFilter(this);
        if(auto* gl=view->getOsgWidget())gl->installEventFilter(this);
        gizmo=new PlacementGizmo(view);
        gizmo->attach=[this](QPoint p){attachToFeature(p);};
        gizmo->start=[this](int i){
            dragAxis=i;beforeDrag.clear();previousProjected=projected;projected=constrained->isChecked();
            for(int j=0;j<6;++j){
                beforeDrag<<values[j]->text();QString error;
                if(!parsePhysicalValue(beforeDrag[j],j<3?"mm":"°",dragStart[j],error))dragStart[j]=0.;
            }
        };
        gizmo->change=[this](int i,double increment){
            values[i]->setText(QString::number(dragStart[i]+increment,'g',10));refresh();
        };
        gizmo->movePlane=[this](int k,double a,double b){
            const int i=(k+1)%3,j=(k+2)%3;
            values[i]->setText(QString::number(dragStart[i]+a,'g',10));
            values[j]->setText(QString::number(dragStart[j]+b,'g',10));refresh();
        };
        gizmo->finish=[this](bool keep){
            if(!keep || !valid){
                projected=previousProjected;
                for(int i=0;i<beforeDrag.size();++i)values[i]->setText(beforeDrag[i]);
            }else if(projected)writeTransform(solved,referenceAxes,referenceCenter);
            dragAxis=-1;refresh();
        };
    }
    void loadAssembly(const NativeMotionDocument& input) {
        tell("正在读取装配几何…");
        auto& record=mxMotionRecord(model);
        auto path=MotionModelStore::resolveSourceCadPath(record);
        if(!QFileInfo(path).isFile()){
            path=doc.root["geometryExchange"].toObject()["stepFile"].toString();
            if(!path.isEmpty() && QDir::isRelativePath(path))path=QDir(doc.baseDirectory).filePath(path);
        }
        auto* watcher=new QFutureWatcher<std::shared_ptr<Load>>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher]{
            data=watcher->result();watcher->deleteLater();loaded();
        });
        watcher->setFuture(QtConcurrent::run([input,path]{
            auto out=std::make_shared<Load>();
            try {
                if(!loadPlacementShape(path,input,out->source,out->error) && out->error.isEmpty())
                    out->error="无法读取装配几何，请检查 STEP 来源。";
            } catch(const std::exception&){out->error="读取装配几何失败，请检查文件和可用内存。";}
            return out;
        }));
    }
};
bool selectAssemblyParts(mxr::CCSMRendWidget* view,const QSet<int>& liveIds){
    if(!view || liveIds.isEmpty())return false;
    for(auto* panel:view->window()->findChildren<QWidget*>("mxComponentPlacement"))
        if(panel->isVisible())if(auto* p=dynamic_cast<PlacementPanel*>(panel))return p->fromTree(liveIds);
    return false;
}
void placePartsFromTree(const std::vector<int>& parts,bool drag) {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* hub=MotionPanelHub::instance();
    if(!vm || !vm->getModelData() || !vm->getPreRenderWidget() || hub->isImportingMotionJson())return;
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    QString issue;
    if(!prepareAssemblyGeometry(vm->getModelData(),issue)){
        MechMainWindow::mFramelessMessageBox::warning(vm->getPreRenderWidget()->window(),"装配定位",issue);
        return;
    }
    hub->mountMotionEditor(new PlacementPanel(vm->getPreRenderWidget(),measurementDocument(),parts,drag));
}
}
void MotionPanelHub::openAssemblyPlacement(bool drag) {
    if(auto* p=dynamic_cast<Trial::PlacementPanel*>(m_measurementPanel.data());p && p->isVisible()){
        if(drag)p->toggleHandles();
        return;
    }
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm || !vm->getModelData() || !vm->getPreRenderWidget() || isImportingMotionJson())return;
    auto* surface=vm->getPreRenderWidget();
    const auto selected=MechPreData::getPreWidgetSelectPartID(surface);
    Trial::placePartsFromTree(selected,drag);
}
}
