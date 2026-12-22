#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "TrialMateModel.h"
#include "TrialMateOverlay.h"
#include "TrialMateInput.h"
#include "TrialPlacementSelection.h"
#include "TrialAssemblyMap.h"
#include "TrialAssemblyNames.h"
#include "../MotionViewportPixels.h"
#include "mMeshData.h"
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <gp_Lin.hxx>
#include <TopoDS_Face.hxx>
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "NativePhysicalInput.h"
#include "mFoldSection.h"
#include "mPanelHostProvider.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QApplication>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QRegularExpression>
#include <QPointer>
#include <cmath>
#include <algorithm>

namespace MxMotionExt::Trial {
namespace {
using namespace MxGeo;
using Section=MechMainWindow::FoldSection;
using View=mxr::CCSMRendWidget;
struct LoadedSource { PlacementSource source; QString error; };
struct RayPart {int id;TopoDS_Shape shape;QMatrix4x4 pose;};
struct RayFace {int id;TopoDS_Face face;double distance;};
// 遮挡候选和点击未命中时按实体求交。普通悬停仍走视口拾取。
QVector<RayFace> layeredFaces(const QVector<RayPart>& parts,QVector3D origin,QVector3D direction){
    QVector<RayFace> hits;
    for(const auto& part:parts)try{
        const auto inverse=part.pose.inverted();
        const auto p=inverse.map(origin),v=inverse.mapVector(direction).normalized();
        if(v.isNull())continue;
        const gp_Lin line(gp_Pnt(p.x(),p.y(),p.z()),gp_Dir(v.x(),v.y(),v.z()));
        Bnd_Box box;BRepBndLib::Add(part.shape,box,false);
        if(box.IsVoid() || box.IsOpen() || box.IsOut(line))continue;
        const auto lo=box.CornerMin(),hi=box.CornerMax();
        const auto depth=gp_Vec(line.Location(),gp_Pnt((lo.XYZ()+hi.XYZ())*.5)).Dot(gp_Vec(line.Direction()));
        const double radius=1.+lo.Distance(hi);
        IntCurvesFace_ShapeIntersector inter;inter.Load(part.shape,1.e-7);
        inter.Perform(line,depth-radius,depth+radius);
        if(inter.IsDone())for(int i=1;i<=inter.NbPnt();++i)
            hits.append(RayFace{part.id,inter.Face(i),inter.WParameter(i)});
    }catch(const Standard_Failure&){continue;}
    std::stable_sort(hits.begin(),hits.end(),[](const RayFace& a,const RayFace& b){return a.distance<b.distance;});
    return hits;
}
struct NextMate {
    MateAnchor reference,second;
    bool lock=false,inside=false;
    int widthMode=0;
    QString lower,upper;
    int type=AutoMate,filter=2;
    bool continuous=false,snap=false,flip=false,axial=false;
    QString offset;
};
QString prefix(int i){return QStringList{"mxMateMoving","mxMateReference","mxMateAdditional","mxMateReferenceSecond"}.value(i);}
QString role(int i){return QStringList{"移动件","参考件","补充选择","第二参考"}.value(i);}
QString sideKey(int i){return i==0?"moving":"reference";}
QString featureFilter(int dim){
    return dim==2?"面":dim==1?"边":dim==0?"顶点":"零件";
}
bool sameModel(View* v,Model* md){
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    return v && vm && vm->getPreRenderWidget()==v && vm->getModelData()==md && v->getPreRender();
}
QWidget* strip(QWidget* parent,std::initializer_list<QWidget*> widgets){
    auto* w=new QWidget(parent);auto* l=new QHBoxLayout(w);
    l->setContentsMargins(0,0,0,0);l->setSpacing(MxFunctions::UiMetrics::rowGap());
    for(auto* child:widgets)l->addWidget(child,1);
    return w;
}
QLabel* label(Section* s,const QString& id){
    auto* l=new QLabel(s);l->setTextFormat(Qt::PlainText);l->setObjectName(id);
    l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);l->setWordWrap(true);s->addRow(l);
    return l;
}
template<typename T>T* control(QWidget* parent,const QString& id,const QString& title){
    auto* c=new T(title,parent);c->setObjectName(id);return c;
}
class MatePanel final:public QWidget {
    Model* model;
    QPointer<View> view;
    QPointer<QWidget> renderCanvas;
    QPointer<MateOverlay> overlay;
    QPointer<QLineEdit> inViewValue;
    NativeMotionDocument doc;
    QMap<int,int> liveToSlot,slotToLive;
    QSet<int> previewed;
    std::shared_ptr<LoadedSource> data;
    PlacementDraft draft;
    QJsonArray records;
    MateAnchor anchor[4];
    NextMate nextMate;
    int armed=-1,initialId=-1;
    bool ready=false,updating=false,committing=false,ok=false,pressed=false,removePending=false;
    bool reversing=false;
    QPoint pressPoint,hoverPoint;
    QPoint layerPoint;
    QVector<MateAnchor> layers;
    int layerIndex=-1;
    quint64 scanToken=0;
    bool scanning=false,hoverKnown=false,altPending=false;
    QTimer hover,typing;
    QVBoxLayout *root=nullptr,*pickRows=nullptr;
    Section *objects,*definition,*detail,*check;
    QComboBox *record,*type,*filter,*axis,*operation,*node[4],*widthMode;
    QMap<int,QString> partNames;
    QLineEdit *custom,*offset,*lower,*upper;
    QCheckBox *axial,*lock,*inside,*flip,*preview,*suppress,*continuous;
    QPushButton *pick[4],*swap,*restart,*apply,*accept,*cancel,*remove,*manual;
    QLabel *status,*amount,*boundsLabel;
    QWidget *options,*bounds,*offsetRow,*actions,*secondary;
    Section* group(const QString& title){
        auto* s=new Section(title,this);root->addWidget(s);return s;
    }
    int editing()const{return record->currentData().toInt();}
    int specified()const{return type->currentData().toInt();}
    int mode()const{return specified()!=AutoMate?specified():inferMate(anchor[0],anchor[1]);}
    bool pairMode()const{return specified()!=MxGeo::Translation && specified()!=Fixed;}
    bool snapping()const{return editing()<0 && specified()!=Fixed && operation->currentIndex()==1;}
    bool fixed(int slot)const{return slot>0 && fixedInstance(records,slot);}
    void focusCanvas(){
        if(!view)return;
        if(renderCanvas)renderCanvas->setFocus(Qt::MouseFocusReason);
        else view->setFocus(Qt::MouseFocusReason);
    }
    void orderByFixation(){
        if(specified()>=Width || editing()>=0 || !pairMode() || anchor[1].slot<=0 || !fixed(anchor[0].slot) || fixed(anchor[1].slot))return;
        std::swap(anchor[0],anchor[1]);
        normalizeControls(0);normalizeControls(1);
    }
    bool needs(int i)const{return MateInput::needed(i,mode(),anchor);}
    bool canReverse(int k)const{
        if(k<Width)return pairMode() && k!=Normal && k!=PointMate;
        return (k==Width && MateInput::plane(anchor[0])) || k==Tangent || k==SlotMate || k==FrameAlign || k==AngleRange;
    }
    bool ratio(int k)const{return k==Width && widthMode->currentData()=="ratio";}
    bool hasValue(int k)const{return ratio(k) || (k==Width && widthMode->currentData()=="offset") || k==Gap || k==Angle || k==MxGeo::Translation || (k==Coaxial && axial->isChecked());}
    const MxAssemblyDocument& ass()const{return data->source.assembly;}
    void message(const QString& text,bool valid=false){
        ok=valid;accept->setEnabled(valid);apply->setEnabled(valid);
        check->setVisible(!text.isEmpty());
        const auto shown=assemblyCaption(text.section('\n',0,0));
        if(status->text()!=shown){status->setText(shown);check->refreshLayout();}
        status->setToolTip(text.contains('\n')?assemblyCaption(text):QString());
    }
    void draw(bool on){
        drawPlacement(view,slotToLive,previewed,on?draft.deltas:Poses{});
        setProperty("previewCount",previewed.size());
        if(!overlay || !ready || !isVisible())return;
        overlay->setProperty("pairedFaces",mode()==Width && needs(2));
        for(int i=0;i<4;++i){
            const auto& f=anchor[i];
            const int layer=i<2?i:i+1;
            if(!f.valid() || !needs(i)){overlay->clear(layer);continue;}
            const QMatrix4x4 mat=f.slot<0?QMatrix4x4():on?draft.final.value(f.slot):ass().effectiveWorldMatrix(f.slot);
            // 原生面高亮使用提交前的网格。移动预览时只在目标位置绘制方向和序号。
            overlay->markPart(layer,on && draft.deltas.contains(f.slot)?0:slotToLive.value(f.slot),f,mat);
        }
    }
    void clearView(){
        if(!view || QCoreApplication::closingDown())return;
        hover.stop();typing.stop();pressed=false;
        forgetLayers();hoverKnown=false;
        if(inViewValue){inViewValue->hide();inViewValue->deleteLater();inViewValue=nullptr;}
        drawPlacement(view,slotToLive,previewed,{});
        reversing=false;
        if(overlay){for(int i=0;i<5;++i)overlay->clear(i);overlay->hide();}
    }
    void cancelEdit(){
        clearView();
        if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    }
    void setArmed(int i){
        forgetLayers();
        armed=i;pressed=false;hover.stop();
        setProperty("activeSide",i);
        if(overlay)overlay->clear(2);
        if(overlay && i>=0)overlay->annotate({});
        for(int k=0;k<4;++k)pick[k]->setChecked(i==k);
    }
    void resetArmed(){
        for(int i:{0,mode()==Width?2:1,mode()==Width?1:2,3})
            if(needs(i) && !anchor[i].valid()){setArmed(i);return;}
        setArmed(-1);
    }
    void updateControls(){
        const bool pair=pairMode();
        const int k=mode();
        const bool tr=k==MxGeo::Translation;
        const QSignalBlocker block(type);
        type->setItemText(0,specified()==AutoMate && k!=AutoMate?
            "自动 · "+mateTitle(k):"自动识别");
        const int extraRow=k==Width?1:2;
        if(pickRows->indexOf(pick[2])!=extraRow){
            pickRows->removeWidget(pick[2]);pickRows->insertWidget(extraRow,pick[2]);
        }
        for(int i=0;i<4;++i)pick[i]->setVisible(needs(i));
        objects->setRowVisible(filter,pair);
        objects->setRowVisible(operation,editing()<0 && k!=Fixed);
        continuous->setVisible(pair && editing()<0 && k!=Symmetry && k!=EqualSpacing);
        swap->setVisible(pair && (k<Width || k==Tangent || k==RigidGroup || k==AngleRange || k==FrameAlign));swap->setEnabled(anchor[1].slot>0 && anchor[0].slot>0 && !fixed(anchor[1].slot));
        restart->setEnabled(anchor[0].valid() || anchor[1].valid());
        flip->setVisible(canReverse(k));
        flip->setEnabled(k!=AutoMate);
        flip->setText(k==Coincident || k==Gap?"同向":"反向");
        if(overlay)overlay->allowReverse(armed<0 && k!=AutoMate && canReverse(k));
        axial->setVisible(k==Coaxial);
        const bool range=k==DistanceRange || k==AngleRange;
        definition->setRowVisible(options,canReverse(k));
        definition->setRowVisible(lock,k==Coaxial);
        definition->setRowVisible(inside,k==Tangent && !MateInput::plane(anchor[0]) && !MateInput::plane(anchor[1]));
        definition->setRowVisible(widthMode,k==Width);
        definition->setRowVisible(bounds,range);
        boundsLabel->setText(k==AngleRange?"范围 (°)":"范围 (mm)");
        definition->setRowVisible(axis,tr);
        definition->setRowVisible(custom,tr && axis->currentIndex()==3);
        definition->setRowVisible(offsetRow,hasValue(k));
        definition->setRowVisible(secondary,editing()>=0);
        amount->setText(ratio(k)?"比例 (%)":k==Angle?"夹角 (°)":k==Gap?"距离 (mm)":"偏置 (mm)");
        offset->setToolTip(ratio(k)?"从第一内面向第二内面分配剩余间隙，50% 为居中。":k==Angle?"输入 0° 到 180°，也可用 rad。":"沿参考方向的有符号长度，如 2 mm、0.5 cm。");
        remove->setText(removePending?"确认删除":"删除");
        for(int i=0;i<4;++i){
            const auto& f=anchor[i];
            const auto part=f.slot>0?partNames.value(f.slot):QString();
            const auto feature=assemblyCaption(f.label);
            const auto title=f.valid()?(part.isEmpty()?feature:part+" · "+feature):
                (node[i]->currentData().toInt()>0?node[i]->currentText():armed==i?"请选择":"待选");
            const auto heading=MateInput::caption(i,k)+"　";
            const auto available=std::max(128,width()-66-pick[i]->fontMetrics().horizontalAdvance(heading));
            pick[i]->setText(heading+pick[i]->fontMetrics().elidedText(title,Qt::ElideMiddle,available).replace("&","&&"));
            pick[i]->setToolTip(f.valid()?title+(fixed(f.slot)?"（固定）":""):
                !MateInput::help(i,k).isEmpty()?MateInput::help(i,k):i?"在视图中选择参考特征。":"依次选择两个特征。先选固定件时自动交换。");
            detail->setRowVisible(node[i],needs(i));
        }
        objects->refreshLayout();definition->refreshLayout();
        if(manual->isChecked())detail->refreshLayout();
    }
    void normalizeControls(int i){
        const QSignalBlocker block(node[i]);
        const auto& f=anchor[i];
        node[i]->setCurrentIndex(std::max(0,node[i]->findData(f.slot)));
        node[i]->setProperty("featureDimension",f.dimension);
        node[i]->setProperty("featureIndex",f.index);
    }
    void manualPick(int i){
        if(updating || !ready)return;
        const int id=node[i]->currentData().toInt();
        if(id && (id<0 || !pairMode() || filter->currentData().toInt()<0)){
            assign(i,{id,-1,0});return;
        }
        // 名称只限定候选零件，实际特征必须由用户在视口选择。
        anchor[i]={};node[i]->setProperty("featureIndex",0);
        setArmed(i);refresh();focusCanvas();
    }
    void reject(int i,const QString& error){
        setArmed(i);draw(false);updateControls();message(error);
    }
    void assign(int i,MateAnchor next){
        QString error;
        if(!mateAnchor(data->source,doc,next,error)){reject(i,error);return;}
        if(i==0 && specified()>=Width && fixed(next.slot) && editing()<0){
            reject(i,"该零件已固定，请先选择可移动的零件。");return;
        }
        if(i<2 && pairMode() && anchor[1-i].slot==next.slot){
            reject(i,"两处几何属于同一零件。请换一个零件，或点选上方对象重选。");return;
        }
        const int picked=specified();
        if((picked==PointOnPlane || picked==DistanceRange || picked==LineOnPlane) && i==1 && !MateInput::plane(next)){
            reject(i,"请选择平面或平面基准。");return;
        }
        if(((picked==PointOnLine && i==1) || (picked==LineOnPlane && i==0)) && !MateInput::line(next)){
            reject(i,"请选择直边、轴线或基准轴。");return;
        }
        if(picked==SlotMate && (!MateInput::line(next) || MateInput::radius(ass(),next)<=0.)){
            reject(i,"请选择圆弧边或圆柱面。");return;
        }
        if(picked==Width && ((i!=0 && !MateInput::plane(next)) || (i>1 && next.slot!=anchor[i-2].slot))){
            reject(i,"请在同一个零件上选择两侧平行的平面。");return;
        }
        if(picked==Width && i>=2){
            QVector3D mid,n;double gap=0.;
            if(!MateInput::midplane(anchor[i-2],next,mid,n,gap)){
                reject(i,"请选择与上一面平行且不重合的另一侧面。");return;
            }
        }
        if((picked==SlotMate && i==3 && next.slot!=anchor[1].slot) ||
           (picked==Symmetry && i==2 && !MateInput::plane(next))){
            reject(i,picked==SlotMate?"请选同一槽的另一端。":"请选择平面或平面基准。");return;
        }
        if(i<2 && (picked==Width || (picked==SlotMate && i==1)) && anchor[i+2].valid() &&
           (anchor[i+2].slot!=next.slot || (i==0 && !MateInput::plane(next)))){
            anchor[i+2]={};normalizeControls(i+2);
        }
        anchor[i]=next;normalizeControls(i);orderByFixation();
        if((i==0 && (picked==PointOnPlane || picked==LineOnPlane || picked==DistanceRange ||
                      picked==Width || picked==PointOnLine)) || (i==1 && picked==Symmetry)){
            QSignalBlocker stop(filter);filter->setCurrentIndex(filter->findData(picked==PointOnLine?1:2));
        }
        if((picked==Tangent || picked==SlotMate || picked==Width || picked==Coaxial) &&
            anchor[0].valid() && anchor[1].valid()){
            QSignalBlocker block(flip);flip->setChecked(MateInput::nearestFlip(ass(),picked,anchor));
        }
        if(specified()==AutoMate){
            const int k=mode();
            const auto direction=[&](const MateAnchor& f){
                return f.slot<0?f.axis:ass().effectiveWorldMatrix(f.slot).mapVector(f.axis);
            };
            QSignalBlocker block(flip);
            flip->setChecked(k==Coaxial && QVector3D::dotProduct(direction(anchor[0]),direction(anchor[1]))<0);
        }
        resetArmed();refresh();
    }
    bool draftRow(QJsonObject& row,int k,QString& error){
        double v=0.;
        if(ratio(k)){
            auto t=offset->text().trimmed();
            if(t.endsWith('%') || t.endsWith(QChar(0xff05)))t.chop(1);
            bool valid=false;v=t.toDouble(&valid)/100.;
            if(!valid || !std::isfinite(v) || v<0. || v>1.){error="比例应在 0% 至 100% 之间。";return false;}
        }else if(hasValue(k) && (offset->text().trimmed().isEmpty() ||
           !parsePhysicalValue(offset->text(),k==Angle?"deg":"mm",v,error) || !std::isfinite(v) || std::abs(v)>1.e9)){
            if(error.isEmpty())error=k==Angle?"请输入有效的角度。":"请输入有效的长度。";
            return false;
        }
        if(pairMode() && (anchor[0].slot==anchor[1].slot || anchor[0].slot<=0)){error="请选两个不同的零件。";return false;}
        if(editing()<0 && fixed(anchor[0].slot)){
            error=fixed(anchor[1].slot) && pairMode()?"两件均已固定，请先解除其中一件的固定。":"零件已固定，请在装配树中解除固定。";
            return false;
        }
        if(pairMode() && ((k<Width && k!=PointMate) || k==FrameAlign || k==AngleRange) && (anchor[0].axis.isNull() || anchor[1].axis.isNull())){
            error="顶点和球心没有方向。请用点重合，或改选带方向的几何。";return false;
        }
        if(k==Coaxial && (anchor[0].kind==FeatureKind::Plane || anchor[1].kind==FeatureKind::Plane)){
            error="同轴需要两个轴线。请选圆柱面、圆锥面、圆边、直边或基准轴。";return false;
        }
        if((k==Coincident || k==Gap) && (anchor[0].kind==FeatureKind::Axis || anchor[1].kind==FeatureKind::Axis)){
            error="贴合与距离请选两个平面。圆柱件可用同轴并限定轴向偏置。";return false;
        }
        const int old=row["type"].toInt(-1);
        const bool changed=old!=(k==PointMate?int(Coincident):k) || row["pointMatch"].toBool()!=(k==PointMate);
        const bool unchanged=!changed && row["moving"].toInt()==anchor[0].slot && row["reference"].toInt()-row["datum"].toInt()==anchor[1].slot &&
            row["movingIndex"].toInt()==anchor[0].index && row["referenceIndex"].toInt()==anchor[1].index &&
            row["movingDimension"].toInt()==anchor[0].dimension && row["referenceDimension"].toInt()==anchor[1].dimension &&
            (k!=Coaxial || (row["lockRotation"].toBool() && row["flip"].toBool()==flip->isChecked()));
        if(changed){
            auto name=row["name"].toString();
            const int prior=row["pointMatch"].toBool()?PointMate:old;
            const auto generated=QRegularExpression::escape(mateTitle(prior));
            if(QRegularExpression("^"+generated+"(?:配合)?(?: [0-9]+)?$").match(name).hasMatch())name.clear();
            row=QJsonObject{{"name",name},{"id",row["id"].toInt()}};
        }
        if(editing()<0 || changed){
            if(editing()<0 || row["name"].toString().trimmed().isEmpty()){
                const auto stem=mateTitle(k)+(k==MxGeo::Translation || k==Fixed || k==PointMate || k>=Width?"":"配合");
                QSet<QString> names;
                for(auto item:records)names.insert(item.toObject()["name"].toString());
                QString label=stem;
                for(int i=2;names.contains(label);++i)label=stem+" "+QString::number(i);
                row["name"]=label;
            }
            row.remove("fixedPose");row.remove("originalValue");
        }
        if(editing()<0){
            int id=1;for(auto item:records)id=std::max(id,item.toObject()["id"].toInt()+1);
            row["id"]=id;
        }
        row["type"]=k==PointMate?int(Coincident):k;
        if(k==PointMate)row["pointMatch"]=true;else row.remove("pointMatch");
        const int id=anchor[0].slot,ref=pairMode()?anchor[1].slot:0;
        row["reference"]=std::max(0,ref);row["datum"]=std::max(0,-ref);
        row["axial"]=k==Coaxial && axial->isChecked();
        row["flip"]=canReverse(k) && flip->isChecked();
        if(k==Coaxial){
            row["lockRotation"]=lock->isChecked();
            if(!lock->isChecked()){row.remove("movingX");row.remove("referenceX");}
        }
        if(k==Width){
            row["widthMode"]=widthMode->currentData().toString();
            if(!needs(2))for(auto key:row.keys())if(key.startsWith("movingSecond"))row.remove(key);
        }
        if(k==Tangent)row["internal"]=inside->isChecked();
        if(k==DistanceRange || k==AngleRange){
            double lo=0.,hi=0.;const auto unit=k==AngleRange?"deg":"mm";
            if(!parsePhysicalValue(lower->text(),unit,lo,error) || !parsePhysicalValue(upper->text(),unit,hi,error) ||
               !std::isfinite(lo) || !std::isfinite(hi) || hi<lo || (k==AngleRange && (lo<0. || hi>180.))){
                if(error.isEmpty())error=k==AngleRange?"角度应在 0° 到 180° 之间，下限不能大于上限。":"请输入有效范围，下限不能大于上限。";
                return false;
            }
            row["min"]=lo;row["max"]=hi;
        }
        row["suppressed"]=editing()>=0 && suppress->isChecked();
        row["value"]=v;
        if(k==MxGeo::Translation) {
            QVector3D vec;
            if(axis->currentIndex()!=3)vec[axis->currentIndex()]=1;
            else {
                const auto values=custom->text().split(QRegularExpression("[,，]"));
                if(values.size()!=3){error="请用逗号分隔方向的三个分量。";return false;}
                for(int i=0;i<3;++i){
                    bool parsed=false;vec[i]=values.at(i).trimmed().toFloat(&parsed);
                    if(!parsed || !std::isfinite(vec[i])){error="请输入三个无量纲方向分量。";return false;}
                }
                if(vec.lengthSquared()<1.e-12 || !std::isfinite(vec.lengthSquared())){error="方向不能为零或超出范围。";return false;}
            }
            row["referenceAxis"]=pointArray(vec.normalized());
            if(old!=MxGeo::Translation)row["originalValue"]=0.;
        }else if(k==Fixed) {
            if(changed || row["moving"].toInt()!=id || !row.contains("fixedPose"))
                row["fixedPose"]=matrixArray(ass().effectiveWorldMatrix(id));
        }else {
            for(int i=0;i<2;++i){
                const auto& f=anchor[i];
                const auto key=sideKey(i);
                row[key+"Point"]=pointArray(f.point);
                row[key+"Axis"]=pointArray(f.axis.isNull()?QVector3D(0,0,1):f.axis.normalized());
                row[key+"Index"]=f.index;row[key+"Dimension"]=f.dimension;
            }
            row["stepCoordinates"]=true;
        }
        row["moving"]=id;
        return (k<Width && k!=Coaxial) || MateInput::prepare(ass(),doc,anchor,row,unchanged,error);
    }
    void refresh(){
        if(!ready || updating || committing)return;
        typing.stop();removePending=false;updateControls();
        if(!sameModel(view,model)){clearView();message("请返回原视口重新打开装配配合。");return;}
        if(armed>=0) {
            draw(false);
            message({});
            return;
        }
        const int k=mode();QString error;
        if(overlay)overlay->annotate({});
        if(!anchor[0].valid() || (pairMode() && !anchor[1].valid())){
            draw(false);message("请补选配合对象。");return;
        }
        if(k==AutoMate){
            draw(false);message("几何类型不同。请选两个平面或两条轴线，或指定平行、垂直、角度。");return;
        }
        auto next=records;auto row=next.at(editing()).toObject();
        if(!draftRow(row,k,error)){draw(false);message(error);return;}
        if(editing()<0)next.append(row);else next[editing()]=row;
        if(!matePreview(data->source,doc,next,draft,error)){
            draw(false);message(error);return;
        }
        if(!snapping() && editing()<0 && (k>=Width || row["lockRotation"].toBool()) &&
           !checkMateIndependence(draft.document,int(ass().instances.size()),row["id"].toInt(),error)){
            draw(false);message(error);return;
        }
        if(snapping() && !detachedPose(data->source,doc,draft,error)){
            draw(false);message(error);return;
        }
        draw(preview->isChecked());
        QString dimension;
        if(k==Width && !row["suppressed"].toBool()){
            const double half=(row["referenceWidth"].toDouble()-row["movingWidth"].toDouble())*.5;
            const auto m=draft.final.value(anchor[0].slot),r=draft.final.value(anchor[1].slot);
            const double d=QVector3D::dotProduct(m.map(readPoint(row["movingPoint"]))-r.map(readPoint(row["referencePoint"])),
                                r.mapVector(readPoint(row["referenceAxis"])));
            dimension=QString("两侧间隙 %1 / %2 mm").arg(std::max(0.,half+d),0,'g',6).arg(std::max(0.,half-d),0,'g',6);
            if(overlay)overlay->annotate(dimension);
        }else if((k==DistanceRange || k==AngleRange || k==SlotMate) && !row["suppressed"].toBool()){
            dimension=QString("%1 %2 至 %3%4").arg(k==SlotMate?"槽内位置":k==DistanceRange?"距离":"夹角")
                .arg(row["min"].toDouble(),0,'g',7).arg(row["max"].toDouble(),0,'g',7).arg(k==AngleRange?"°":" mm");
            if(overlay)overlay->annotate(dimension);
        }else if(hasValue(k) && !row["suppressed"].toBool()){
            dimension=mateTitle(k)+"  "+QString::number(row["value"].toDouble(),'g',8)+(k==Angle?"°":" mm");
            if(draft.deltas.size()>1)dimension+=QString("  ·  共移动 %1 件").arg(draft.deltas.size());
            if(overlay)overlay->annotate(dimension);
        }else if(k==Coaxial && lock->isChecked())dimension="同轴 · 锁定旋转";
        const auto delta=draft.deltas.value(anchor[0].slot);
        const auto p=ass().effectiveWorldMatrix(anchor[0].slot).map(anchor[0].point);
        const auto shift=delta.map(p)-p;
        const auto angle=std::acos(std::clamp((double(delta(0,0))+delta(1,1)+delta(2,2)-1.)*.5,-1.,1.))*57.295779513;
        const auto freedom=assemblyFreedom(draft.document,int(ass().instances.size()),anchor[0].slot);
        QString hint=row["suppressed"].toBool()?"已停用":dimension.isEmpty()?mateTitle(k):dimension;
        if(!freedom.isEmpty())hint+="　"+(freedom.contains("整体移动")?QString("整组未固定"):
            freedom.contains("限位内")?QString("可在限位内移动"):freedom.section("（",0,0));
        const double distance=shift.length();
        hint+=QString("\n移动 %1 mm，转动 %2°").arg(distance<1.e-9?0.:distance,0,'g',6).arg(angle,0,'g',5);
        if(!freedom.isEmpty())hint+="\n"+freedom;
        message(hint,true);
    }
    void restoreRecord(){
        record->setToolTip(record->currentData(Qt::ToolTipRole).toString());
        updating=true;removePending=false;
        const auto r=records.at(editing()).toObject();
        int k=editing()<0?AutoMate:r["pointMatch"].toBool()?PointMate:r["type"].toInt(MxGeo::Translation);
        type->setCurrentIndex(type->findData(k));
        QString failure;
        for(int i=0;i<4;++i){
            anchor[i]={};
            const auto key=MateInput::key(i,k);
            const auto datum=i==1?r["datum"].toInt():r[key+"Datum"].toInt();
            const int slot=datum>0?-datum:r[key].toInt();
            if(slot!=0 && needs(i)){
                const int idx=pairMode()?r[key+"Index"].toInt():0;
                MateAnchor f{slot,idx>0?r[key+"Dimension"].toInt(2):-1,idx};
                QString reason;
                if(mateAnchor(data->source,doc,f,reason)){
                    // 旧工程可能只保存参考点、轴向，并未保存拓扑编号。编辑距离时不重建这些点。
                    if(k<Width && pairMode() && slot>0 && r[key+"Point"].isArray()){
                        const auto t=r["stepCoordinates"].toBool()?QMatrix4x4():sourcePose(doc,slot);
                        f.point=t.map(readPoint(r[key+"Point"]));
                        f.axis=t.mapVector(readPoint(r[key+"Axis"],{0,0,1})).normalized();
                        if(idx==0)f.label="已存参考";
                    }
                    anchor[i]=f;
                }else failure=role(i)+"  "+reason;
            }
            normalizeControls(i);
        }
        const auto v=readPoint(r["referenceAxis"],{0,0,1});
        axis->setCurrentIndex(v==QVector3D(1,0,0)?0:v==QVector3D(0,1,0)?1:v==QVector3D(0,0,1)?2:3);
        custom->setText(QString("%1, %2, %3").arg(v.x(),0,'g',8).arg(v.y(),0,'g',8).arg(v.z(),0,'g',8));
        filter->setCurrentIndex(0);
        widthMode->setCurrentIndex(std::max(0,widthMode->findData(r["widthMode"].toString())));
        offset->setText(QString::number(r["value"].toDouble()*(ratio(k)?100.:1.),'g',12));
        lower->setText(QString::number(r["min"].toDouble(),'g',12));upper->setText(QString::number(r["max"].toDouble(90.),'g',12));
        lock->setChecked(r["lockRotation"].toBool());inside->setChecked(r["internal"].toBool());
        flip->setChecked(r["flip"].toBool());axial->setChecked(r["axial"].toBool());
        suppress->setChecked(r["suppressed"].toBool());
        if(editing()<0 && nextMate.type!=AutoMate)type->setCurrentIndex(type->findData(nextMate.type));
        if(editing()<0 && nextMate.continuous && nextMate.reference.valid()){
            anchor[1]=nextMate.reference;normalizeControls(1);
            anchor[3]=nextMate.second;normalizeControls(3);
            widthMode->setCurrentIndex(nextMate.widthMode);
            lock->setChecked(nextMate.lock);inside->setChecked(nextMate.inside);
            lower->setText(nextMate.lower);upper->setText(nextMate.upper);
            type->setCurrentIndex(type->findData(nextMate.type));
            filter->setCurrentIndex(filter->findData(nextMate.filter));
            axial->setChecked(nextMate.axial);flip->setChecked(nextMate.flip);
            offset->setText(nextMate.offset);
        }
        if(editing()<0){
            continuous->setChecked(nextMate.continuous);
            operation->setCurrentIndex(nextMate.snap?1:0);
        }
        nextMate={};
        updating=false;resetArmed();refresh();
        if(!failure.isEmpty())message(failure);
    }
    void commit(bool close,bool erase=false){
        if(committing || !ready || !sameModel(view,model))return;
        QString error;
        if(erase){
            if(editing()<0)return;
            if(!removePending){
                removePending=true;remove->setText("确认删除");
                message("再次单击确认删除当前配合。删除后可撤销。");return;
            }
            auto remaining=records;remaining.removeAt(editing());
            if(!matePreview(data->source,doc,remaining,draft,error)){draw(false);message(error);return;}
        }else {refresh();if(!ok)return;}
        auto now=measurementDocument();
        if(trialSourceKey(doc,-1)!=trialSourceKey(now,-1) || doc.bodyPartBindings!=now.bodyPartBindings ||
           doc.collection("sensors")!=now.collection("sensors") ||
           doc.root["assemblyOffsets"]!=now.root["assemblyOffsets"] || doc.root["assemblyDatums"]!=now.root["assemblyDatums"]){
            clearView();message("模型已更改，请重新打开装配配合。");return;
        }
        if(snapping())now.root["assemblyPositions"]=draft.document.root["assemblyPositions"];
        else now.root["assemblyOffsets"]=draft.document.root["assemblyOffsets"];
        draft.document=now;
        if(!relinkPlacement(model,data->source,draft,error)){draw(false);message(error);return;}
        const auto what=erase?"删除配合":editing()>=0?"编辑配合":snapping()?"临时吸附":"新建配合";
        NextMate after;
        after.snap=snapping();
        after.continuous=pairMode() && mode()!=Symmetry && mode()!=EqualSpacing && editing()<0 && continuous->isChecked();
        if(after.continuous){
            after.second=anchor[3];after.widthMode=widthMode->currentIndex();
            after.lock=lock->isChecked();after.inside=inside->isChecked();
            after.lower=lower->text();after.upper=upper->text();
            after.reference=anchor[1];after.type=specified();after.filter=filter->currentData().toInt();
            after.flip=flip->isChecked();after.axial=axial->isChecked();after.offset=offset->text();
        }
        auto* target=model;auto* hub=MotionPanelHub::instance();
        const auto saved=draft.document;const auto changed=draft.final;
        QPointer<MatePanel> guard(this);
        committing=true;clearView();
        commitTrialEdit(target,saved,what);
        if(close){
            if(guard && isVisible())cancelEdit();
            return;
        }
        if(guard && isVisible() && sameModel(view,model)){
            doc=measurementDocument();
            for(auto& p:data->source.assembly.instances)p.second.worldTransform=changed.value(int(p.first));
            committing=false;initialId=-1;nextMate=after;fillRecords();return;
        }
        QTimer::singleShot(0,hub,[target,hub,after]{
            if(activeMeasurementModel()!=target)return;
            auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            if(!vm || !vm->getPreRenderWidget())return;
            Context ctx{vm->getPreRenderWidget()->window(),target,mxMotionRecord(target),measurementDocument(),-1};
            if(hub->isImportingMotionJson() || !sameModel(vm->getPreRenderWidget(),target))return;
            hub->mountMotionEditor(new MatePanel(vm->getPreRenderWidget(),ctx,-1,after));
        });
    }
    void fillRecords(){
        QSignalBlocker block(record);record->clear();
        records=doc.root["assemblyOffsets"].toArray();
        record->addItem("新建配合",-1);
        int selected=0;
        for(int i=0;i<records.size();++i){
            const auto r=records.at(i).toObject();
            auto name=assemblyCaption(r["name"].toString());
            if(name.isEmpty())name=mateTitle(r["type"].toInt());
            if(r["type"].toInt()==Fixed && name=="固定")name+=" · "+partNames.value(r["moving"].toInt());
            const auto title=name+(r["suppressed"].toBool()?" （停用）":"");
            const auto partName=[&](int id){return partNames.value(id,"零件");};
            const auto datum=r["datum"].toInt();
            QString tip=title+"\n移动件  "+partName(r["moving"].toInt());
            if(datum>0)tip+="\n"+node[1]->itemText(node[1]->findData(-datum));
            else if(r["reference"].toInt()>0)tip+="\n参考件  "+partName(r["reference"].toInt());
            record->addItem(title,i);
            record->setItemData(record->count()-1,tip,Qt::ToolTipRole);
            if(r["id"].toInt()==initialId)selected=i+1;
        }
        record->setCurrentIndex(selected);
        restoreRecord();
        if(initialId>=0 && !selected)message("配合已删除。请选择其他配合或新建。");
    }
    bool hit(const QPoint& p,MateAnchor& f,bool onClick=false){
        if(!view || !view->rect().contains(p))return false;
        const int dim=pairMode()?filter->currentData().toInt():-1;
        if(dim==2 && layerIndex>=0 && layerIndex<layers.size() && (p-layerPoint).manhattanLength()<=4){
            f=layers[layerIndex];return true;
        }
        int idx=0;
        const auto live=dim<0?placementPartAt(view,p):placementTopologyAt(view,p,dim,idx);
        const int id=liveToSlot.value(live,0);
        if(id<=0 || (dim>=0 && idx<1)){
            if(!onClick || dim!=2 || scanning || !model->getMeshData())return false;
            const auto cam=view->getCameraController();
            if(!cam)return false;
            const auto pixel=MotionViewportPixels(view,cam->getCameraState()).point(p);
            const auto ray=cam->makeRay(pixel.x(),pixel.y());
            QVector<RayPart> parts;
            for(int shown:model->getMeshData()->getAllShowPartIds()){
                const int slot=liveToSlot.value(shown);
                if(auto* part=ass().node(slot))parts.append({slot,part->shape,part->worldTransform});
            }
            const auto hits=layeredFaces(parts,{ray.origin.x,ray.origin.y,ray.origin.z},{ray.dir.x,ray.dir.y,ray.dir.z});
            if(hits.isEmpty())return false;
            const auto& front=hits.first();
            const int index=ass().node(front.id)->faceMap.FindIndex(front.face);
            if(index<1)return false;
            f={front.id,2,index};return true;
        }
        f={id,dim,idx};return true;
    }
    void forgetLayers(){
        ++scanToken;scanning=false;layerIndex=-1;layers.clear();altPending=false;setProperty("layerCount",0);
    }
    void cycleLayer(){
        if(!view || !overlay || scanning || armed<0 || !pairMode() || filter->currentData().toInt()!=2)return;
        hover.stop();
        if(!layers.isEmpty()){
            layerIndex=(layerIndex+1)%layers.size();
            setProperty("layerSteps",property("layerSteps").toInt()+1);
            const auto f=layers[layerIndex];
            overlay->markPart(2,slotToLive.value(f.slot),f,ass().effectiveWorldMatrix(f.slot));
            setProperty("candidatePart",f.slot);
            setProperty("candidateFace",f.index);
            message(partNames.value(f.slot)+" · "+assemblyCaption(f.label));
            return;
        }
        const auto cam=view->getCameraController();
        if(!cam || !model->getMeshData())return;
        layerPoint=hoverKnown?hoverPoint:view->mapFromGlobal(QCursor::pos());
        if(!view->rect().contains(layerPoint))return;
        const auto pixel=MotionViewportPixels(view,cam->getCameraState()).point(layerPoint);
        const auto ray=cam->makeRay(pixel.x(),pixel.y());
        const QVector3D start(ray.origin.x,ray.origin.y,ray.origin.z),dir(ray.dir.x,ray.dir.y,ray.dir.z);
        QVector<RayPart> parts;
        for(const auto live:model->getMeshData()->getAllShowPartIds()){
            const int id=liveToSlot.value(live);
            if(id<=0 || (armed<2 && id==anchor[1-armed].slot))continue;
            if((armed==3 || (armed==2 && mode()==Width)) && anchor[armed-2].valid() && id!=anchor[armed-2].slot)continue;
            if(auto* part=ass().node(id))parts.append(RayPart{id,part->shape,part->worldTransform});
        }
        const auto token=++scanToken;
        scanning=true;
        message("正在检查光标下的候选面…");
        auto* watcher=new QFutureWatcher<QVector<RayFace>>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,token,watcher]{
            watcher->deleteLater();
            if(token!=scanToken || !isVisible() || !sameModel(view,model))return;
            scanning=false;
            QSet<QPair<int,int>> checked;
            for(const auto& h:watcher->result()){
                const auto* part=ass().node(h.id);
                const int idx=part?part->faceMap.FindIndex(h.face):0;
                if(idx<=0 || checked.contains({h.id,idx}))continue;
                checked.insert({h.id,idx});
                MateAnchor f{h.id,2,idx};QString error;
                if(mateAnchor(data->source,doc,f,error))layers.append(f);
            }
            setProperty("layerCount",layers.size());
            if(layers.isEmpty()){message("该处没有可配合的面。请移动指针后重试。");return;}
            MateAnchor top;
            if(hit(layerPoint,top) && layers.first().slot==top.slot && layers.first().index==top.index)layerIndex=0;
            cycleLayer();
        });
        watcher->setFuture(QtConcurrent::run([parts,start,dir]{return layeredFaces(parts,start,dir);}));
    }
    void preselect(){
        if(!ready || !isVisible() || !overlay || armed<0 || !sameModel(view,model) || committing ||
           qApp->property("mxTrialPicking").toBool() || QApplication::activeModalWidget())return;
        MateAnchor f;QString error;
        if(hit(hoverPoint,f) && (armed>=2 || f.slot!=anchor[1-armed].slot) && mateAnchor(data->source,doc,f,error))
            overlay->markPart(2,slotToLive.value(f.slot),f,ass().effectiveWorldMatrix(f.slot));
        else overlay->clear(2);
    }
    bool choose(const QPoint& p){
        if(armed<0)return false;
        MateAnchor f;
        if(!hit(p,f,true)){message("未命中"+featureFilter(pairMode()?filter->currentData().toInt():-1)+"，请重选。");return false;}
        const int i=armed;
        const int chosen=node[i]->currentData().toInt();
        if(manual->isChecked() && !anchor[i].valid() && chosen>0 && chosen!=f.slot){
            message("请选择 "+partNames.value(chosen)+" 上的特征。");return false;
        }
        assign(i,f);return i!=armed;
    }
    void back(){
        if(pressed){pressed=false;return;}
        if(armed>=0 && anchor[armed].valid()){resetArmed();refresh();return;}
        if(editing()<0){
            const auto order=mode()==Width?QVector<int>{3,1,2,0}:QVector<int>{3,2,1,0};
            for(int side:order)if(needs(side) && anchor[side].valid()){
                anchor[side]={};normalizeControls(side);resetArmed();refresh();return;
            }
        }
        cancelEdit();
    }
    void editAnnotation(){
        if(!overlay || !hasValue(mode()) || overlay->labelRect().isEmpty())return;
        if(!inViewValue){
            inViewValue=new QLineEdit(view);inViewValue->setObjectName("mxMateInlineValue");
            inViewValue->setToolTip("按 Enter 更新预览，Esc 保留原值。");
            connect(inViewValue,&QLineEdit::editingFinished,this,[this]{finishAnnotation(true);});
        }
        QRect rect=overlay->labelRect();
        rect.setWidth(std::max(rect.width(),116));rect.setHeight(std::max(rect.height(),inViewValue->sizeHint().height()));
        if(rect.right()>=view->width())rect.moveRight(view->width()-1);
        inViewValue->setGeometry(rect);inViewValue->setText(offset->text());
        inViewValue->show();inViewValue->raise();inViewValue->setFocus();inViewValue->selectAll();
    }
    void finishAnnotation(bool keep){
        if(!inViewValue || !inViewValue->isVisible() || !isVisible() || committing)return;
        const auto value=inViewValue->text();
        {const QSignalBlocker quiet(inViewValue.data());inViewValue->hide();}
        if(keep){
            offset->setText(value);refresh();
            if(!ok){offset->setFocus();offset->selectAll();return;}
        }
        focusCanvas();
    }
    bool eventFilter(QObject* obj,QEvent* ev)override {
        if(!view || QCoreApplication::closingDown() || !isVisible())return false;
        // 仅处理在视口拾取面时单独按下又松开的 Alt，组合键和相机手势走原事件流程。
        if(altPending && (ev->type()==QEvent::WindowDeactivate || ev->type()==QEvent::MouseButtonPress ||
           ev->type()==QEvent::Wheel || ((ev->type()==QEvent::KeyPress || ev->type()==QEvent::ShortcutOverride)
             && static_cast<QKeyEvent*>(ev)->key()!=Qt::Key_Alt)))altPending=false;
        if(view && (obj==view || obj==renderCanvas) && (ev->type()==QEvent::Wheel ||
           ev->type()==QEvent::FocusOut || ev->type()==QEvent::Leave)){
            const bool internal=ev->type()==QEvent::FocusOut &&
                (QApplication::focusWidget()==view || QApplication::focusWidget()==renderCanvas);
            if(!internal){
                forgetLayers();hoverKnown=false;
                if(ev->type()==QEvent::FocusOut){pressed=false;reversing=false;}
            }
        }
        switch(ev->type()){
        case QEvent::KeyRelease:if(!altPending)return false;break;
        case QEvent::KeyPress: case QEvent::ShortcutOverride:
        case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease:
        case QEvent::MouseMove: case QEvent::MouseButtonDblClick: case QEvent::Leave:
            break;
        default:return false;
        }
        if(!isVisible() || committing || !sameModel(view,model) || qApp->property("mxTrialPicking").toBool() ||
           QApplication::activeModalWidget() || QApplication::activePopupWidget())return false;
        const bool inView=obj==view || obj==renderCanvas;
        if(ev->type()==QEvent::KeyRelease){
            const auto* key=static_cast<QKeyEvent*>(ev);
            if(key->key()!=Qt::Key_Alt || key->isAutoRepeat())return false;
            altPending=false;
            if(!inView || !hoverKnown || pressed || QApplication::mouseButtons()!=Qt::NoButton)return false;
            ev->accept();cycleLayer();return true;
        }
        if(ev->type()==QEvent::ShortcutOverride || ev->type()==QEvent::KeyPress){
            auto* widget=qobject_cast<QWidget*>(obj);
            if(inViewValue && obj==inViewValue){
                // QLineEdit 默认会向父视口继续传播回车。尺寸编辑结束时只更新预览，不能同时应用整个配合。
                const auto* keyEvent=static_cast<QKeyEvent*>(ev);
                const int key=keyEvent->key();
                if(key==Qt::Key_Escape || key==Qt::Key_Return || key==Qt::Key_Enter){
                    ev->accept();
                    if(ev->type()==QEvent::KeyPress && !keyEvent->isAutoRepeat())finishAnnotation(key!=Qt::Key_Escape);
                    return true;
                }
                return false;
            }
            if(!inView && (!widget || (widget!=this && !isAncestorOf(widget))))return false;
            const int key=static_cast<QKeyEvent*>(ev)->key();
            if(key==Qt::Key_Alt && inView && hoverKnown && armed>=0 && ready && pairMode() &&
               filter->currentData().toInt()==2 && !pressed && QApplication::mouseButtons()==Qt::NoButton &&
               !(static_cast<QKeyEvent*>(ev)->modifiers() & (Qt::ControlModifier|Qt::ShiftModifier|Qt::MetaModifier))){
                ev->accept();
                if(ev->type()==QEvent::KeyPress && !static_cast<QKeyEvent*>(ev)->isAutoRepeat())altPending=true;
                return true;
            }
            if(key==Qt::Key_Tab && inView && armed>=0 && ready && pairMode() &&
               filter->currentData().toInt()==2 && !static_cast<QKeyEvent*>(ev)->modifiers()){
                ev->accept();
                if(ev->type()==QEvent::KeyPress && !static_cast<QKeyEvent*>(ev)->isAutoRepeat())cycleLayer();
                return true;
            }
            if(key!=Qt::Key_Escape && key!=Qt::Key_Return && key!=Qt::Key_Enter)return false;
            if(key!=Qt::Key_Escape && !ready)return false;
            if(ev->type()==QEvent::ShortcutOverride){ev->accept();return true;}
            if(key==Qt::Key_Escape)back();else commit(false);
            return true;
        }
        if(!ready || !inView)return false;
        if(armed<0){
            if(overlay && (ev->type()==QEvent::MouseButtonPress || ev->type()==QEvent::MouseButtonRelease ||
               ev->type()==QEvent::MouseButtonDblClick)){
                const auto* m=static_cast<QMouseEvent*>(ev);
                if(m->button()==Qt::LeftButton && !m->modifiers() &&
                   overlay->labelRect().contains(view->mapFromGlobal(m->globalPos()))){
                    if(ev->type()==QEvent::MouseButtonDblClick)editAnnotation();
                    return true;
                }
            }
            if(ev->type()!=QEvent::MouseButtonPress && ev->type()!=QEvent::MouseButtonRelease)return false;
            auto* m=static_cast<QMouseEvent*>(ev);
            if(m->button()!=Qt::LeftButton || m->modifiers() || (m->buttons()&~Qt::LeftButton)){
                reversing=false;return false;
            }
            const auto p=view->mapFromGlobal(m->globalPos());
            const bool hitArrow=overlay && overlay->reverseAt(p);
            if(ev->type()==QEvent::MouseButtonPress){reversing=hitArrow;pressPoint=p;return reversing;}
            if(!reversing)return false;
            reversing=false;
            if(hitArrow && (p-pressPoint).manhattanLength()<QApplication::startDragDistance())flip->toggle();
            return true;
        }
        if(ev->type()==QEvent::Leave){hover.stop();if(overlay)overlay->clear(2);return false;}
        if(ev->type()!=QEvent::MouseButtonPress && ev->type()!=QEvent::MouseButtonRelease &&
           ev->type()!=QEvent::MouseMove && ev->type()!=QEvent::MouseButtonDblClick)return false;
        auto* m=static_cast<QMouseEvent*>(ev);
        if(m->modifiers() || (m->buttons()&(Qt::MiddleButton|Qt::RightButton))){
            pressed=false;forgetLayers();hover.stop();if(overlay)overlay->clear(2);return false;
        }
        const auto p=view->mapFromGlobal(m->globalPos());
        if(ev->type()==QEvent::MouseMove){
            if(!pressed && !m->buttons()){
                if((scanning || !layers.isEmpty()) && (p-layerPoint).manhattanLength()>4){forgetLayers();refresh();}
                hoverPoint=p;hoverKnown=true;hover.start();
            }
            return pressed;
        }
        if(m->button()!=Qt::LeftButton)return false;
        hover.stop();if(overlay)overlay->clear(2);
        if(ev->type()==QEvent::MouseButtonDblClick)return true;
        if(ev->type()==QEvent::MouseButtonPress){
            // 画布与父视口间的同步失焦不能把刚开始的点击当成取消。
            focusCanvas();pressPoint=p;pressed=true;return true;
        }
        if(!pressed)return false;
        pressed=false;
        const bool dragging=(pressPoint-p).manhattanLength()>=QApplication::startDragDistance();
        if(dragging && armed==0 && pairMode()){
            if(choose(pressPoint) && armed==1)choose(p);
        }else choose(p);
        return true;
    }
    void hideEvent(QHideEvent* e)override {clearView();QWidget::hideEvent(e);}
    void showEvent(QShowEvent* e)override {QWidget::showEvent(e);if(ready)refresh();}
    void buildObjects(){
        objects=group("装配配合");
        record=new QComboBox(objects);record->setObjectName("mxMateRecord");objects->addRow("配合:",record);
        record->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        operation=new QComboBox(objects);operation->setObjectName("mxMateOperation");
        operation->addItems({"建立约束","临时吸附"});
        operation->setToolTip("建立约束保留配合关系。临时吸附只改变初始位置，仍遵守已有配合。");
        objects->addRow("方式:",operation);
        connect(operation,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refresh();});
        type=new QComboBox(objects);type->setObjectName("mxMateType");
        type->addItem(mateTitle(AutoMate),AutoMate);
        for(int k=Coaxial;k<=EqualSpacing;++k)type->addItem(mateTitle(k),k);
        type->setMaxVisibleItems(22);
        objects->addRow("类型:",type);
        filter=new QComboBox(objects);filter->setObjectName("mxMateFilter");
        filter->addItem("面",2);filter->addItem("边",1);filter->addItem("顶点",0);filter->addItem("零件原点",-1);
        objects->addRow("拾取:",filter);
        filter->setToolTip("面拾取时，指向重叠区域按 Tab 或轻按 Alt 切换候选面，再单击选用。");
        auto* choices=new QWidget(objects);pickRows=new QVBoxLayout(choices);
        pickRows->setContentsMargins(0,0,0,0);pickRows->setSpacing(MxFunctions::UiMetrics::rowGap());
        objects->addRow(choices);
        for(int i=0;i<4;++i){
            pick[i]=control<QPushButton>(objects,prefix(i)+"Pick",role(i));pick[i]->setCheckable(true);
            pick[i]->setToolTip(i?"参考件保持不动。单击这里可重选。":"选中要移动的特征。先选固定件时自动交换。");
            pick[i]->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);pickRows->addWidget(pick[i]);
            connect(pick[i],&QPushButton::clicked,this,[this,i]{
                if(armed==i && anchor[i].valid())resetArmed();else setArmed(i);
                refresh();focusCanvas();
            });
        }
        swap=control<QPushButton>(objects,"mxMateSwap","交换");
        swap->setToolTip("交换移动件和参考件。");
        restart=control<QPushButton>(objects,"mxMateClear","重选");
        manual=control<QPushButton>(objects,"mxMateManual","列表");
        manual->setCheckable(true);manual->setToolTip("按名称选择零件，再点选几何特征；也可直接选取装配基准。");
        actions=strip(objects,{swap,restart,manual});objects->addRow(actions);
        connect(record,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{if(ready)restoreRecord();});
        connect(filter,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            if(!ready || updating)return;
            if(armed<0)setArmed(pairMode()?1:0);
            refresh();
        });
        connect(swap,&QPushButton::clicked,this,[this]{
            std::swap(anchor[0],anchor[1]);normalizeControls(0);normalizeControls(1);resetArmed();refresh();
        });
        connect(restart,&QPushButton::clicked,this,[this]{
            for(int i=0;i<4;++i){anchor[i]={};normalizeControls(i);}
            setArmed(0);refresh();focusCanvas();
        });
    }
    void buildManual(){
        detail=group("按名称选择");detail->hide();
        connect(manual,&QPushButton::toggled,detail,&QWidget::setVisible);
        for(int i=0;i<4;++i){
            node[i]=new QComboBox(detail);node[i]->setObjectName(prefix(i)+"Instance");
            node[i]->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            node[i]->setToolTip("选择零件后，在视图中点选配合特征。");
            detail->addRow(role(i)+":",node[i]);
            connect(node[i],qOverload<int>(&QComboBox::currentIndexChanged),this,[this,i]{manualPick(i);});
        }
    }
    void buildDefinition(){
        definition=group("配合条件");
        widthMode=new QComboBox(definition);widthMode->setObjectName("mxMateWidthMode");
        widthMode->addItem("居中","center");widthMode->addItem("偏置","offset");
        widthMode->addItem("比例","ratio");widthMode->addItem("自由","free");
        definition->addRow("定位:",widthMode);
        connect(widthMode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            if(!ready || updating)return;
            offset->setText(ratio(mode())?"50":"0");refresh();
        });
        lower=control<QLineEdit>(definition,"mxMateLower","0");
        upper=control<QLineEdit>(definition,"mxMateUpper","90");
        lower->setToolTip("下限");upper->setToolTip("上限");
        boundsLabel=new QLabel(definition);
        bounds=strip(definition,{boundsLabel,lower,upper});definition->addRow(bounds);
        lock=control<QCheckBox>(definition,"mxMateLockRotation","锁定旋转");
        lock->setToolTip("锁定当前绕轴的相对角度，轴向是否可滑动由限定轴向决定。");
        inside=control<QCheckBox>(definition,"mxMateInternal","内切");
        definition->addRow(lock);definition->addRow(inside);
        axis=new QComboBox(definition);axis->setObjectName("mxMateDirection");axis->addItems({"X","Y","Z","指定方向"});
        definition->addRow("方向:",axis);
        custom=control<QLineEdit>(definition,"mxMateVector","0, 0, 1");definition->addRow("分量:",custom);
        axial=control<QCheckBox>(definition,"mxMateAxial","限定轴向");
        axial->setToolTip("勾选时由偏置确定轴向位置，取消时保留沿轴线的滑动自由度。");
        flip=control<QCheckBox>(definition,"mxMateFlip","反向");flip->setToolTip("切换两个轴或法向的相对方向，也可单击视口中的方向箭头。");
        options=strip(definition,{flip,axial});definition->addRow(options);
        offset=control<QLineEdit>(definition,"mxMateOffset","0");amount=new QLabel(definition);
        offsetRow=strip(definition,{amount,offset});definition->addRow(offsetRow);
        preview=control<QCheckBox>(definition,"mxMatePreview","预览配合位置");preview->setChecked(true);
        preview->setToolTip("取消勾选查看原位置。确认前仅预览，不会改写装配。");
        continuous=control<QCheckBox>(definition,"mxMateContinuous","连续装配");
        continuous->setToolTip("单击应用或按 Enter 后保留参考件，继续选择下一移动件。");
        definition->addRow(strip(definition,{preview,continuous}));
        suppress=control<QCheckBox>(definition,"mxMateSuppressed","停用配合");
        remove=control<QPushButton>(definition,"mxMateDelete","删除");
        secondary=strip(definition,{suppress,remove});definition->addRow(secondary);
        connect(type,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            if(!ready || updating)return;
            for(int i:{2,3}){anchor[i]={};normalizeControls(i);}
            if(mode()==Width){widthMode->setCurrentIndex(0);offset->setText("0");}
            if(mode()==RigidGroup || mode()==FrameAlign || mode()==PointOnLine || mode()==PointOnPlane){
                QSignalBlocker block(filter);
                filter->setCurrentIndex(filter->findData(mode()==RigidGroup || mode()==FrameAlign?-1:0));
            }else if((mode()>=Width || mode()==AutoMate) && filter->currentData().toInt()<0){
                QSignalBlocker block(filter);filter->setCurrentIndex(0);
            }
            if(mode()>=Width && !canReverse(mode()))flip->setChecked(false);
            // 从固定/平移切回几何关系时，不把未拾取过的零件原点当作面。
            if(pairMode() && anchor[0].dimension<0 && filter->currentData().toInt()>=0 && editing()<0){
                anchor[0]={};normalizeControls(0);
            }
            orderByFixation();resetArmed();refresh();
        });
        connect(axis,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refresh();});
        for(auto* box:{flip,axial,preview,suppress,lock,inside})connect(box,&QCheckBox::toggled,this,[this]{refresh();});
        typing.setSingleShot(true);typing.setInterval(60);
        connect(&typing,&QTimer::timeout,this,[this]{refresh();});
        for(auto* field:{offset,custom,lower,upper}){
            connect(field,&QLineEdit::textChanged,this,[this]{if(ready && !updating)typing.start();});
            connect(field,&QLineEdit::editingFinished,this,[this]{if(typing.isActive())refresh();});
        }
        connect(remove,&QPushButton::clicked,this,[this]{commit(true,true);});
    }
    void buildButtons(){
        check=group("位置检查");status=label(check,"mxMateStatus");status->setFont(type->font());
        auto* bar=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Apply|QDialogButtonBox::Cancel,this);
        accept=bar->button(QDialogButtonBox::Ok);accept->setText("确定");accept->setObjectName("mxMateOk");
        apply=bar->button(QDialogButtonBox::Apply);apply->setText("应用");apply->setObjectName("mxMateApply");
        cancel=bar->button(QDialogButtonBox::Cancel);cancel->setText("取消");cancel->setObjectName("mxMateCancel");
        apply->setToolTip("保存此配合并继续下一组。快捷键 Enter。");
        connect(accept,&QPushButton::clicked,this,[this]{commit(true);});
        connect(apply,&QPushButton::clicked,this,[this]{commit(false);});
        connect(cancel,&QPushButton::clicked,this,[this]{cancelEdit();});
        root->addWidget(bar);root->addStretch(1);
        objects->setEnabled(false);definition->setEnabled(false);message("正在读取装配几何…");
    }
    void loaded(){
        if(!data->error.isEmpty()){message(data->error);return;}
        if(!sameModel(view,model)){message("请返回原视口重新打开配合。");return;}
        if(ass().instances.empty() || int(ass().instances.size())!=liveToSlot.size() || liveToSlot.size()!=slotToLive.size()){
            message("实体与原装配不匹配。请核对载入的 STEP 文件。");return;
        }
        partNames=assemblyNames(ass());
        for(auto* c:node){
            c->addItem("选择零件",0);
            for(const auto& p:ass().instances)c->addItem(partNames.value(int(p.first)),int(p.first));
        }
        for(auto d:doc.root["assemblyDatums"].toArray()){
            const auto r=d.toObject();const auto id=r["id"].toInt();
            for(int i:{1,2})node[i]->addItem("基准 · "+assemblyCaption(r["name"].toString()),-id);
        }
        ready=true;objects->setEnabled(true);definition->setEnabled(true);
        fillRecords();setProperty("ready",true);
        if(isVisible())focusCanvas();
    }
public:
    MatePanel(View* surface,Context& ctx,int id,NextMate next={}):model(ctx.model),view(surface),doc(ctx.doc),nextMate(next),initialId(id){
        setObjectName("mxAssemblyOffset");setWindowTitle("装配配合");
        liveToSlot=sourcePartMap(model,doc);
        for(auto it=liveToSlot.cbegin();it!=liveToSlot.cend();++it)slotToLive.insert(it.value(),it.key());
        root=new QVBoxLayout(this);root->setSpacing(MxFunctions::UiMetrics::rowGap());
        buildObjects();buildManual();buildDefinition();buildButtons();
        overlay=new MateOverlay(surface);
        hover.setSingleShot(true);hover.setInterval(84);
        connect(&hover,&QTimer::timeout,this,[this]{preselect();});
        // 退出时渲染器可能早于参数面板析构。事件分发不再回调视口查询画布。
        renderCanvas=surface->getOsgWidget();
        connect(qApp,&QCoreApplication::aboutToQuit,this,[this]{
            qApp->removeEventFilter(this);
            hover.stop();typing.stop();forgetLayers();ready=false;
            view.clear();renderCanvas.clear();
            if(overlay)overlay->hide();
        },Qt::DirectConnection);
        qApp->installEventFilter(this);
        auto* watcher=new QFutureWatcher<std::shared_ptr<LoadedSource>>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher]{
            data=watcher->result();watcher->deleteLater();loaded();
        });
        const auto path=ctx.stepFile();const auto input=doc;
        watcher->setFuture(QtConcurrent::run([input,path]{
            auto out=std::make_shared<LoadedSource>();
            try{
                if(!loadPlacementShape(path,input,out->source,out->error) && out->error.isEmpty())
                    out->error="无法读取装配，请检查几何来源。";
            }catch(...){out->error="无法读取装配，请检查几何来源。";}
            return out;
        }));
    }
    ~MatePanel()override {if(qApp)qApp->removeEventFilter(this);clearView();delete overlay.data();}
};
}
void selectAssemblyMate(Context& ctx,int initial){
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm || !sameModel(vm->getPreRenderWidget(),ctx.model) || MotionPanelHub::instance()->isImportingMotionJson())return;
    auto* view=vm->getPreRenderWidget();
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    MotionPanelHub::instance()->mountMotionEditor(new MatePanel(view,ctx,initial));
}
static void startPresetMate(bool snap,int preset){
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* hub=MotionPanelHub::instance();
    if(!vm || !vm->getModelData() || !vm->getPreRenderWidget() || hub->isImportingMotionJson())return;
    auto* md=vm->getModelData();
    auto* view=vm->getPreRenderWidget();
    if(!sameModel(view,md))return;
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    QString issue;
    if(!prepareAssemblyGeometry(md,issue)){Notice::warning(view->window(),"装配",issue);return;}
    Context ctx{view->window(),md,mxMotionRecord(md),measurementDocument(),-1};
    NextMate next;next.snap=snap;
    next.type=preset;
    hub->mountMotionEditor(new MatePanel(view,ctx,-1,next));
}
void startAssemblyTool(bool snap,bool freeze){startPresetMate(snap,freeze?int(MxGeo::Fixed):AutoMate);}
void startAdvancedMate(){startPresetMate(false,MxGeo::Width);}
void setAssemblyFixed(int modelId,const QVector<int>& ids,bool fixed){
    auto* md=activeMeasurementModel();
    if(!md || md->getModelDataID()!=modelId || ids.isEmpty() || MotionPanelHub::instance()->isImportingMotionJson())return;
    auto warn=[](const QString& s){Notice::warning(QApplication::activeWindow(),"装配定位",s);};
    MxGeo::Poses current,after;
    QString error;
    if(!prepareAssemblyGeometry(md,error))return warn(error);
    auto doc=measurementDocument();
    const int count=sourcePartMap(md,doc).size();
    if(!MxGeo::solveMates(doc,count,current,error))return warn(error);
    const auto old=doc.root.value("assemblyOffsets").toArray();
    int next=1;
    QJsonArray rows;
    for(const auto& entry:old){
        const auto row=entry.toObject();
        next=std::max(next,row["id"].toInt()+1);
        if(!fixed && row["type"].toInt(-1)==MxGeo::Fixed && !row["suppressed"].toBool() &&
           ids.contains(row["moving"].toInt()))continue;
        rows.append(entry);
    }
    if(fixed){
        for(int id:ids){
            if(id<1 || id>count)return warn("零件已变更，请重新选择。");
            if(fixedInstance(rows,id))continue;
            rows.append(QJsonObject{{"id",next++},{"name","固定 · "+assemblyCaption(doc.root.value("geometryExchange").toObject()["parts"].toArray().at(id-1).toObject()["name"].toString("零件"))},
                {"type",int(MxGeo::Fixed)},{"moving",id},{"fixedPose",MxGeo::matrixArray(current.value(id))}});
        }
    }
    if(rows==old)return;
    doc.root["assemblyOffsets"]=rows;
    if(!MxGeo::solveMates(doc,count,after,error))return warn(error);
    // 解除固定不应把原先由固定配合定位的实例送回 STEP 初始位置。
    if(!fixed){
        auto positions=doc.root.value("assemblyPositions").toArray();
        for(int id:ids)if(current.value(id)!=after.value(id)){
            for(int i=positions.size()-1;i>=0;--i)
                if(positions.at(i).toObject()["instance"].toInt()==id)positions.removeAt(i);
            positions.append(QJsonObject{{"instance",id},{"transform",MxGeo::matrixArray(current.value(id))}});
        }
        if(!positions.isEmpty())doc.root["assemblyPositions"]=positions;
        if(!MxGeo::solveMates(doc,count,after,error))return warn(error);
    }
    for(int id=1;id<=count;++id)for(int c=0;c<4;++c)
        if((current.value(id).column(c)-after.value(id).column(c)).length()>1.e-4f)
            return warn("所选零件的位置受其他配合影响。请检查装配配合。");
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    commitTrialEdit(md,doc,fixed?"固定零件":"解除固定");
}
}

#include "TrialRecognitionPanel.h"
