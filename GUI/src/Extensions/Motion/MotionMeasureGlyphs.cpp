#pragma execution_character_set("utf-8")
#include "MotionMeasureGlyphs.h"
#include "MxRulerLayout.h"
#include "UiMetrics.h"
#include "MxReadoutGeometry.h"
#include "NativeMeasurements.h"
#include "NativePhysicalInput.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QPainter>
#include <QSaveFile>
#include <QTextStream>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <map>
#include <QSet>

namespace MxMotionExt {
namespace {
using namespace MotionOcc;
using motion::measure::Vector;
using motion::measure::Orientation;
glm::dvec3 vec(const Vector& a) {return glm::dvec3(a.x(),a.y(),a.z());}
struct Pose {
    Vector p{0.,0.,0.};
    Orientation q{1.,0.,0.,0.};
    Vector apply(Vector a) const {return p+q.Rotate(a);}
};
bool pose(const RigidFrame& frame,int id,Pose& out) {
    if(id<0){out={};return true;}
    for(const auto& b:frame.bodies)if(b.bodyId==id) {
        out.p=Vector(b.positionMm[0],b.positionMm[1],b.positionMm[2]);
        out.q=Orientation(b.rotation[0],b.rotation[1],b.rotation[2],b.rotation[3]);
        return true;
    }
    return false;
}
struct Anchors {
    const RigidResult* cached=nullptr;
    const NativeMotionDocument* document=nullptr;
    const ResultChannel* channels=nullptr;
    std::unique_ptr<ReadoutGeometryIndex> lookup;
    std::map<int,NativeMeasure> measurements;
    QSet<int> measuredEnds;
    void reset(const NativeMotionInput& input,const RigidResult& r) {
        if(cached==&r && channels==r.channels.data() && document==&input.document)return;
        measurements.clear();
        measuredEnds.clear();
        for(const auto& c:r.channels)
            if(c.sourceType=="sensors" && c.variable=="RulerPointA")measuredEnds.insert(c.sourceId);
        cached=&r;
        document=&input.document;
        channels=r.channels.data();
        lookup=std::make_unique<ReadoutGeometryIndex>(document,r.channels);
    }
    bool locate(const NativeMotionInput& input,const RigidResult& r,int frame,MeasureMark& mark) {
        if(frame<0 || frame>=int(r.frames.size()) || mark.channel<0 || mark.channel>=int(r.channels.size()))return false;
        const auto& c=r.channels[mark.channel];
        const auto& doc=input.document;
        const auto& f=r.frames[frame];
        const auto g=lookup->resolve(f.bodies,frame,c,mark.component);
        const bool distance=c.sourceType=="sensors" && c.variable=="SensorValue" &&
            doc.entity("sensors",c.sourceId)["sensorType"]=="Distance";
        if(distance && !measuredEnds.contains(c.sourceId)) {
            // 旧归档没有保存端点，需要按本帧的参考几何恢复实际投影点。
            auto it=measurements.find(c.sourceId);
            if(it==measurements.end())it=measurements.emplace(c.sourceId,nativeMeasure(doc.entity("sensors",c.sourceId),&doc)).first;
            const auto& s=it->second;
            if(motion::measure::hasDistanceSegment(s.quantity)) {
                motion::measure::View view;
                view.body=[&](int id) {
                    Pose a;
                    if(!pose(f,id,a))throw std::out_of_range("缺少测量参考体姿态。");
                    motion::state_kinematic body{};
                    body.pos={a.p.x(),a.p.y(),a.p.z()};body.rpos=a.q;return body;
                };
                const auto pair=motion::measure::distanceSegment(s,view);
                mark.p=vec(pair.a_mm);mark.q=vec(pair.b_mm);
                double mm=0.;
                if(!convertPhysicalValue(mark.value,mark.unit,"mm",mm) ||
                    std::abs(glm::length(mark.p-mark.q)-std::abs(mm))>1.e-5*std::max(1.,std::abs(mm)))return false;
                mark.kind=MeasureMark::Ruler;return true;
            }
        }
        if(!g.anchored)return false;
        mark.kind=g.force?MeasureMark::Force:g.ruler?MeasureMark::Ruler:MeasureMark::Point;
        const auto xyz=[](const Vector3d& a){return glm::dvec3(a[0],a[1],a[2]);};
        mark.p=xyz(g.a);mark.q=xyz(g.force?g.globalForceN:g.b);
        return true;
    }
};
QString quoted(QString text) {
    if(!text.trimmed().isEmpty() && QString("=+-@").contains(text.trimmed().at(0)))text.prepend(QLatin1Char(39));
    return "\""+text.replace("\"","\"\"")+"\"";}
}
struct MeasureGlyphs::State {
    mxr::CCSMRendWidget* parent=nullptr;
    Anchors cache;
    QVector<MeasureMark> marks;
    glm::dmat4 transform{1.};
};
MeasureGlyphs::MeasureGlyphs(mxr::CCSMRendWidget* owner):QWidget(owner),state(std::make_unique<State>()){
    state->parent=owner;
    setObjectName("mxMotionRulers");setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);setFocusPolicy(Qt::NoFocus);
    setGeometry(owner->rect());
    auto* timer=new QTimer(this);
    connect(timer,&QTimer::timeout,this,[this]{
        if(!isVisible())return;
        const auto* v=state->parent;
        if(geometry()!=v->rect())setGeometry(v->rect());
        auto camera=state->parent->getCameraController();if(!camera)return;
        const auto s=camera->getCameraState();
        const auto m=s.proj_mat*s.view_mat;
        if(m!=state->transform){state->transform=m;update();}
    });
    timer->start(33);
}
MeasureGlyphs::~MeasureGlyphs()=default;
void MeasureGlyphs::clearData(){state->cache=Anchors{};state->marks.clear();hide();}
void MeasureGlyphs::setSamples(const NativeMotionInput& input,const RigidResult& r,int fi,QVector<MeasureMark> samples){
    if(property("singleFrame").toBool())state->cache=Anchors{};
    state->cache.reset(input,r);
    state->marks.clear();
    int count=0;
    QStringList keys;
    for(auto& m:samples) {
        try {
            if(!state->cache.locate(input,r,fi,m))continue;
            if(m.kind==MeasureMark::Ruler)++count;
            state->marks.push_back(m);
            keys.append(m.key);
        } catch(const std::exception&){continue;}
    }
    setProperty("anchoredKeys",keys);
    setProperty("rulerCount",count);
    setProperty("markCount",state->marks.size());
    setProperty("frame",fi);
    if(state->marks.empty()){hide();return;}
    setGeometry(state->parent->rect());show();raise();update();
}

void MeasureGlyphs::paintEvent(QPaintEvent*){
    auto cam=state->parent->getCameraController();if(!cam)return;
    QPainter draw(this);
    draw.setRenderHint(QPainter::Antialiasing);
    QFont font(MxFunctions::UiMetrics::uiFontFamily());
    font.setPixelSize(MxFunctions::UiMetrics::bodyFontSize());
    draw.setFont(font);
    const QFontMetrics metrics(font);
    const auto safe=QRectF(rect()).adjusted(10,10,-10,-10);
    if(safe.width()<32 || safe.height()<metrics.height()+8)return;
    const auto s=cam->getCameraState();
    auto project=[&](const glm::dvec3& v) {
        auto pt=cam->worldToScreen({float(v.x),float(v.y),float(v.z)});
        return QPointF(pt.x*width()/std::max(s.window_width,1),pt.y*height()/std::max(s.window_height,1));
    };
    auto arrow=[&](QPointF tip,QPointF d,QColor color) {
        const QPointF n(-d.y(),d.x());
        QPolygonF head;head<<tip<<tip-10*d+n*3.5<<tip-10*d-n*3.5;
        draw.setPen(Qt::NoPen);draw.setBrush(color);draw.drawPolygon(head);
    };
    struct Label {QRectF box; QColor edge,ink; QString text;};
    QVector<Label> labels;
    QVector<MxRulerLayout::Graduation> rulerMarks;
    auto fits=[&](const QRectF& box) {
        if(!safe.contains(box))return false;
        return std::none_of(labels.begin(),labels.end(),[&](const auto& entry){
            return entry.box.adjusted(-4,-4,4,4).intersects(box);
        });
    };
    auto visible=[&](QPointF point) {
        return std::isfinite(point.x()) && std::isfinite(point.y()) && safe.contains(point);
    };
    for(const auto& m:state->marks) {
        auto a=project(m.p);
        const bool ruler=m.kind==MeasureMark::Ruler;
        const auto b=ruler?project(m.q):a;
        if(!visible(a) && ruler)a=b;
        const bool anchored=visible(a);
        if(!anchored && !ruler)continue;
        const auto text=MxRulerLayout::caption(metrics,m.title,m.text,std::min(410,int(safe.width())-16));
        if(text.isEmpty())continue;
        QRectF box(0,0,metrics.horizontalAdvance(text)+16,metrics.height()+8);
        const bool force=m.kind==MeasureMark::Force;
        const auto ink=force?QColor("#b34d13"):QColor("#114f79");
        const auto color=force?QColor("#dc641d"):QColor("#156ba5");
        const QPen line(color,1.6,Qt::SolidLine,Qt::RoundCap);
        draw.setPen(line);draw.setBrush(Qt::white);
        QPointF anchor=a,textCenter;
        if(!anchored) {
            textCenter=safe.topRight()+QPointF(-box.width()*.5,box.height()*.5);
        } else if(ruler && visible(b) && QLineF(a,b).length()>2.) {
            const auto length=QLineF(a,b).length();
            const auto t=(b-a)/length;
            const auto placed=MxRulerLayout::place(a,b,box.size(),safe,1.,fits);
            const auto p=a+placed.offset,q=b+placed.offset;
            draw.setPen(QPen(QColor(255,255,255,216),3.4));
            draw.drawLine(p,q);draw.drawLine(a,p);draw.drawLine(b,q);
            if(!placed.offset.isNull()) {
                draw.setPen(QPen(color,1.));
                for(auto point:{a,b}){
                    draw.drawLine(point,point+placed.offset*(39./34.));
                    draw.drawEllipse(point,3.,3.);
                }
            }
            draw.setPen(line);draw.drawLine(p,q);
            if(length>=28){arrow(p,-t,color);arrow(q,t,color);}
            else {draw.drawLine(p-t*15,p);draw.drawLine(q,q+t*15);arrow(p,t,color);arrow(q,-t,color);}
            rulerMarks+=MxRulerLayout::graduations(a,b,placed.offset,m.value,1.,metrics,[&](double fraction,QPointF& point) {
                point=project(m.p+(m.q-m.p)*fraction);
                return visible(point);
            });
            anchor=(p+q)*.5;
            textCenter=placed.box.isEmpty()?anchor+QPointF(55,-28):placed.box.center();
        } else if(force && glm::dot(m.q,m.q)>1.e-20) {
            const double factor=property("forceScale").toDouble();
            const auto offset=factor>0.?m.q*factor:glm::normalize(m.q)*std::max(1.,s.world_per_pixel*60.);
            const auto projected=project(m.p+offset)-a;
            const auto len=std::hypot(projected.x(),projected.y());
            if(std::isfinite(len) && len>.5) {
                const auto direction=projected/len;
                anchor=a+direction*(factor>0.?len:68.);
                if(!rect().contains(anchor.toPoint())) {
                    // 保留离开视野的箭杆及数值，不在边界上伪造力矢量端点。
                    draw.drawLine(a,anchor);
                    anchor=a;
                }
                draw.setPen(QPen(color,2.6));draw.drawLine(a,anchor);
                draw.drawEllipse(a,3.,3.);
                if(anchor!=a && (factor<=0 || len>=8))arrow(anchor,direction,color);
                textCenter=anchor+direction*25.;
            } else {
                draw.drawEllipse(a,4.,4.);textCenter=a+QPointF(60,-28);
            }
        } else { draw.drawEllipse(a,3.,3.);textCenter=a+QPointF(55,-28); }
        box.moveCenter(textCenter);
        if(force){box.moveLeft(anchor.x()+(anchor.x()>width()*.7?-box.width()-14:14));}
        box.moveLeft(std::clamp(box.left(),safe.left(),std::max(safe.left(),safe.right()-box.width())));
        box.moveTop(std::clamp(box.top(),safe.top(),safe.bottom()-box.height()));
        const auto y=box.top();
        for(int k=1;k<=2*(safe.height()/box.height()+1) && !fits(box);++k)
            box.moveTop(y+(k%2?1:-1)*((k+1)/2)*(box.height()+4));
        if(!fits(box))continue;
        labels.append({box,color,ink,text});
        if(anchored && (ruler || QLineF(anchor,box.center()).length()>27)){
            draw.setPen(QPen(color,1.));draw.drawLine(anchor,box.center());
        }
    }
    QVector<QRectF> numbers;
    for(const auto& tick:rulerMarks) {
        const auto halo=QColor(255,255,255,226);
        draw.setPen(QPen(halo,3.));draw.drawLine(tick.mark);
        draw.setPen(QPen(QColor("#156ba5"),1.2));draw.drawLine(tick.mark);
        if(tick.number.isEmpty() || !fits(tick.box) ||
           std::any_of(numbers.begin(),numbers.end(),[&](const auto& box){return tick.box.intersects(box);}))continue;
        numbers.append(tick.box);
        draw.fillRect(tick.box,halo);
        draw.drawText(tick.box,Qt::AlignCenter,tick.number);
    }
    // 完成所有线段后再画数值，防止后续标尺或力箭头划过已显示的文字。
    for(const auto& item:labels) {
        draw.setPen(QPen(item.edge,1));draw.setBrush(QColor(255,255,255,242));draw.drawRoundedRect(item.box,3.,3.);
        draw.setPen(item.ink);draw.drawText(item.box,Qt::AlignCenter,item.text);
    }
}
bool MeasureGlyphs::writeCsv(const QString& path,const NativeMotionInput& input,const RigidResult& r,
                             int first,int last,const QVector<MeasureMark>& rows,QString& error) {
    if(first<0 || last<first || last>=int(r.frames.size())){error="请先指定有效帧范围。";return false;}
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)){error=file.errorString();return false;}
    QTextStream os(&file);os.setCodec("UTF-8");os.setGenerateByteOrderMark(true);os.setRealNumberPrecision(16);
    os<<QStringLiteral("帧,时间 [s],通道,对象,变量,数值,单位,标注类型,A X [mm],A Y [mm],A Z [mm],B X [mm],B Y [mm],B Z [mm],Fx [N],Fy [N],Fz [N],运行编号\r\n");
    os.setRealNumberPrecision(17);
    Anchors cache;cache.reset(input,r);
    int writes=0;
    for(int i=first;i<=last;++i)for(auto m:rows) {
        if(m.channel<0 || m.channel>=int(r.channels.size()))continue;
        const auto& c=r.channels[m.channel];
        if(c.components<=0 || m.component>=c.components || c.values.size()!=r.frames.size()*c.components)continue;
        const auto* data=c.values.data()+size_t(i)*c.components;
        const double value=m.component<0 && c.components==3?std::hypot(data[0],data[1],data[2]):data[std::max(0,m.component)];
        if(c.unit==m.unit)m.value=value;
        else if(!convertPhysicalValue(value,c.unit,m.unit,m.value)){
            error=QString("无法换算 %1 的显示单位。").arg(m.title);return false;
        }
        bool anchored=false;
        try {anchored=cache.locate(input,r,i,m);}
        catch(const std::exception&){anchored=false;}
        os<<i+1<<','<<r.frames[i].seconds<<','<<quoted(m.key)<<','<<quoted(m.title)<<','<<quoted(m.text)<<',';
        if(std::isfinite(m.value))os<<m.value;
        os<<','<<quoted(m.unit)<<','<<QString::fromUtf8(!anchored?"数值":m.kind==MeasureMark::Force?"力":m.kind==MeasureMark::Point?"测点":"标尺");
        const auto triple=[&](glm::dvec3 p,bool valid){
            for(int k=0;k<3;++k){os<<',';if(valid && std::isfinite(p[k]))os<<p[k];}
        };
        triple(m.p,anchored);
        triple(m.q,anchored && m.kind==MeasureMark::Ruler);
        triple(m.q,anchored && m.kind==MeasureMark::Force);
        os<<','<<quoted(r.runId)<<"\r\n";++writes;
    }
    if(!writes){error="请在数值监测中勾选关注项。";return false;}
    os.flush();
    if(os.status()!=QTextStream::Ok || !file.commit()){error=file.errorString();return false;}
    return true;
}
}
