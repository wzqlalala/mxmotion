#pragma execution_character_set("utf-8")
#include "TrialMateOverlay.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/data/SelectDataStruct.h"
#include "mxr/view/HighlightController.h"
#include "mxr/view/mPreGeoHighLightRender.h"
#include "mGeoPartManager.h"
#include "mViewportModel.h"
#include <vector>
#include <string>
#include <algorithm>
#include <BRepAdaptor_Curve.hxx>
#include <BRep_Tool.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <QPainter>
#include <QTimer>
#include <cmath>

namespace MxMotionExt::Trial {
namespace {
const QColor roleColors[]{QColor(206,94,7),QColor(0,114,168),QColor(0,146,104),QColor(177,78,12),QColor(49,89,168)};
}
MateOverlay::MateOverlay(mxr::CCSMRendWidget* w):QWidget(w),view(w) {
    setObjectName("mxMateHighlights");
    setAttribute(Qt::WA_TransparentForMouseEvents);setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);setGeometry(w->rect());hide();
    auto* tick=new QTimer(this);
    connect(tick,&QTimer::timeout,this,[this]{
        if(!view || !isVisible())return;
        if(view->rect()!=geometry())setGeometry(view->rect());
        const auto camera=view->getCameraController();if(!camera)return;
        QVector<QPointF> now;
        for(auto p:{glm::vec3(0.f),glm::vec3(100.f,0.f,0.f),glm::vec3(0.f,100.f,0.f),glm::vec3(0.f,0.f,100.f)}){
            const auto xy=camera->worldToScreen(p);now.append(QPointF(xy.x,xy.y));
        }
        if(now!=lastProjection){lastProjection=now;update();}
    });
    tick->start(33);
}
void MateOverlay::clear(int k){
    if(highlighted[k])highlight(k,0,{});
    if(k<2)visibleTip[k]=false;
    if(!marks[k].feature.valid())return;
    marks[k]=Mark();
    if(!marks[0].feature.valid() && !marks[1].feature.valid() && !marks[2].feature.valid()
       && !marks[3].feature.valid() && !marks[4].feature.valid())hide();
    else update();
}
void MateOverlay::allowReverse(bool yes){
    if(reversible==yes)return;
    reversible=yes;
    visibleTip[0]=visibleTip[1]=false;
    update();
}
void MateOverlay::annotate(const QString& text){
    if(text==annotation)return;
    annotation=text;box={};update();
}
bool MateOverlay::reverseAt(QPoint p)const{
    if(!reversible || !isVisible())return false;
    for(int i=0;i<2;++i)if(visibleTip[i] && (arrow[i]-p).manhattanLength()<14)return true;
    return false;
}
// 选择、参考和悬停使用独立的三维高亮层，避免覆盖现有选择或绘制背面的轮廓。
void MateOverlay::highlight(int k,int live,const MateAnchor& f){
    if(!view || !view->getPreRender())return;
    auto* controller=view->getHighlightController();
    if(!controller)return;
    const auto layer="assemblyMate"+std::to_string(quintptr(this))+"."+std::to_string(k);
    if(highlighted[k]){
        controller->deleteExtraPreGeoHighLightRender({layer});
        highlighted[k]=0;view->updatePaint();
    }
    if(live<=0 || !f.valid() || f.index<1 || f.dimension<0 || f.dimension>2)return;
    auto* mgr=view->getModelData().getGeoPartMgr();
    auto* part=mgr?mgr->getPartPtrById(live):nullptr;
    if(!part)return;
    const auto& topo=part->getTopologyByDimension(f.dimension);
    if(f.index>int(topo.size()))return;
    if(auto* r=controller->getExtraPreGeoHighLightRender(layer,true)){
        const auto c=roleColors[k];
        r->setHighLightColor(c.red(),c.green(),c.blue());
        mxr::mGeoSelectData data;
        const auto kind=f.dimension==0?mxr::SelectionInfoType::GeoPoint:
                        f.dimension==1?mxr::SelectionInfoType::GeoEdge:mxr::SelectionInfoType::GeoFace;
        data.UpdatePickData(mxr::SelectionOperate::ADD,kind,std::vector<int>{int(topo[f.index-1])});
        r->updateHighLightRender(&data);
        highlighted[k]=live;
        view->updatePaint();
    }
}
void MateOverlay::markPart(int k,int live,const MateAnchor& f,const QMatrix4x4& pose){
    if(!f.valid()){clear(k);return;}
    auto& m=marks[k];
    if(highlighted[k]!=live || m.feature.index!=f.index || m.feature.dimension!=f.dimension)
        highlight(k,live,f);
    m.feature=f;m.pose=pose;m.paths.clear();
    if(!isVisible()){show();raise();}
    update();
}
void MateOverlay::mark(int k,const MateAnchor& f,const MxGeo::MxAssemblyDocument& a,const QMatrix4x4& pose){
    if(!f.valid()){clear(k);return;}
    auto& m=marks[k];
    const bool reuse=m.feature.valid() && m.feature.slot==f.slot && m.feature.dimension==f.dimension && m.feature.index==f.index;
    m.feature=f;m.pose=pose;
    if(!reuse) {
        m.paths.clear();
        try {
            const auto* n=f.slot>0?a.node(f.slot):nullptr;
            auto edge=[&](const TopoDS_Shape& shape){
                const auto e=TopoDS::Edge(shape);
                if(BRep_Tool::Degenerated(e))return;
                BRepAdaptor_Curve c(e);
                const double first=c.FirstParameter(),last=c.LastParameter();
                if(!std::isfinite(first) || !std::isfinite(last))return;
                const int steps=c.GetType()==GeomAbs_Line?1:64;
                QVector<QVector3D> path;path.reserve(steps+1);
                for(int i=0;i<=steps;++i){
                    const auto p=c.Value(first+(last-first)*i/steps);
                    path.append(QVector3D(float(p.X()),float(p.Y()),float(p.Z())));
                }
                m.paths.append(path);
            };
            if(n && f.index>0){
                if(f.dimension==1 && f.index<=n->edgeMap.Extent())edge(n->edgeMap(f.index));
                if(f.dimension==2 && f.index<=n->faceMap.Extent()){
                    for(TopExp_Explorer it(n->faceMap(f.index),TopAbs_EDGE);it.More() && m.paths.size()<512;it.Next())edge(it.Current());
                }
            }
        }catch(const Standard_Failure&){m.paths.clear();}
    }
    if(!isVisible()){show();raise();}
    update();
}
void MateOverlay::paintEvent(QPaintEvent*) {
    if(!view)return;
    const auto camera=view->getCameraController();if(!camera)return;
    const auto state=camera->getCameraState();
    auto project=[&](const QVector3D& p){
        const auto xy=camera->worldToScreen({p.x(),p.y(),p.z()});
        return QPointF(xy.x*width()/std::max(state.window_width,1),xy.y*height()/std::max(state.window_height,1));
    };
    QPainter paint(this);paint.setRenderHint(QPainter::Antialiasing);
    box={};
    visibleTip[0]=visibleTip[1]=false;
    for(int i=0;i<5;++i){
        const auto& m=marks[i];if(!m.feature.valid())continue;
        const auto origin=m.pose.map(m.feature.point);
        const auto center=project(origin);
        if(!std::isfinite(center.x()) || !std::isfinite(center.y()))continue;
        const QColor color=roleColors[i];
        paint.setPen(QPen(color,i==2?1.6:2.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        for(const auto& path:m.paths){
            QPolygonF line;
            for(const auto& local:path)line<<project(m.pose.map(local));
            paint.drawPolyline(line);
        }
        if(i==2 && (!m.paths.isEmpty() || highlighted[i]))continue;
        auto d=project(origin+m.pose.mapVector(m.feature.axis)*10.f)-center;
        const qreal length=std::hypot(d.x(),d.y());
        if(length>.001 && !m.feature.axis.isNull()) {
            d/=length;
            const QPointF n(-d.y(),d.x());
            const auto tip=center+d*(reversible && i==0?48.:32.);
            paint.drawLine(m.feature.kind==FeatureKind::Axis?center-d*32:center,tip);
            paint.drawLine(tip,tip-d*7+n*3);paint.drawLine(tip,tip-d*7-n*3);
            if(reversible && i<2){
                paint.setBrush(color);paint.drawPolygon(QPolygonF()<<tip<<(tip-d*10+n*5)<<(tip-d*10-n*5));
                arrow[i]=tip-d*4;visibleTip[i]=true;
            }
        }else if(reversible && i<2 && !m.feature.axis.isNull()){
            // 当视线与轴平行时，箭头端点用可点的反转符号代替。
            arrow[i]=center+QPointF(i?28:-28,0);visibleTip[i]=true;
            paint.setBrush(Qt::white);paint.drawEllipse(arrow[i],9.,9.);
            paint.drawText(QRectF(arrow[i]-QPointF(9,9),QSizeF(18,18)),Qt::AlignCenter,QStringLiteral("⇄"));
        }
        if(i<2 && visibleTip[i])setProperty(i?"referenceArrow":"movingArrow",arrow[i].toPoint());
        paint.setBrush(Qt::white);paint.drawEllipse(center,3.,3.);
        paint.setBrush(Qt::NoBrush);
        if(i==2)continue;
        const QPointF tag=center+QPointF(i==1 || i==4?23:-23,i>=3?22:-22);
        paint.setPen(QPen(color,1.2));paint.drawLine(center,tag);
        paint.setBrush(color);paint.drawEllipse(tag,9.,9.);
        const int seq=property("pairedFaces").toBool()?(i==1?3:i==3?2:i==4?4:1):i>2?i:i+1;
        paint.setPen(Qt::white);paint.drawText(QRectF(tag-QPointF(9,9),QSizeF(18,18)),Qt::AlignCenter,QString::number(seq));
        paint.setBrush(Qt::NoBrush);
    }
    if(!annotation.isEmpty() && marks[0].feature.valid()){
        const auto& a=marks[0];
        const auto start=project(a.pose.map(a.feature.point));
        if(!rect().contains(start.toPoint()))return;
        const auto w=std::min(width()-8,paint.fontMetrics().horizontalAdvance(annotation)+20);
        const int h=paint.fontMetrics().height()+8;
        if(w<=0 || h>=height())return;
        box=QRect(std::clamp(qRound(start.x())-w/2,4,width()-w-4),
                  std::clamp(qRound(start.y())+58,0,height()-h),w,h);
        paint.setPen(QPen(QColor(43,90,128),1.2));
        paint.drawLine(start,QPointF(box.center().x(),box.top()));
        paint.setBrush(QColor(250,252,254,240));paint.drawRect(box);
        paint.drawText(box,Qt::AlignCenter,annotation);
        setProperty("dimensionLabel",box.center());
    }
}
}
