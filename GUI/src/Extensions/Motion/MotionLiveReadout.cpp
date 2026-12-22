#include "MotionTrial.h"
#include "MotionMeasureGlyphs.h"
#include "MxMotionResultLabels.h"
#include "NativeMeasurementSignals.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mModelData.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <QPointer>
#include <QPainter>
#include "MotionUiHelpers.h"
#include "NativePhysicalInput.h"

#include <QHeaderView>
#include <QLabel>
#include <QSet>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <chrono>
#include <algorithm>
#include <mutex>
#include <cmath>

namespace MxMotionExt {
namespace {
using namespace MotionOcc;
struct Field {
    int channel=-1,axis=0;
    QString name,unit,key;
    double value=0.;
    int decimals=-1;
    QString text()const{return decimals<0?QString::number(value,'g',9):QString::number(value,'f',decimals);}
};
struct Screen {
    size_t frame=0;
    double time=0.;
    QVector<Field> fields;
    std::shared_ptr<MeasurementFrame> sample;
};

// 求解线程只发布完整样本，不在计算过程中访问控件或复制历史通道。
class ProgressReadings {
    using Clock=std::chrono::steady_clock;
    std::mutex lock;
    std::shared_ptr<MeasurementFrame> latest;
    Clock::time_point refresh{};
    QSet<QString> watched;
    QMap<QString,QString> titles;
    QJsonObject formats;
    bool explicitList=false;
public:
    NativeMotionInput input;
    QMap<int,glm::dvec3> centers;
    explicit ProgressReadings(const NativeMotionInput& source) {
        input.document=source.document;
        const auto& doc=input.document;
        const auto cfg=doc.root["measurementView"].toObject();
        explicitList=cfg.contains("watched");
        for(auto key:cfg["watched"].toArray())watched.insert(key.toString());
        formats=cfg["rowFormats"].toObject();
        if(explicitList)for(const auto& v:nativeSignalVariables(doc))
            titles[v.kind+"/"+QString::number(v.id)+"/"+v.variable]=v.title;
        for(const auto& body:source.bodies){
            const auto& c=body.properties.centerMm;
            centers[body.body.id]={c[0],c[1],c[2]};
        }
    }
    bool visible()const{
        if(explicitList)return !watched.isEmpty();
        for(auto item:input.document.collection("sensors"))if(item.toObject()["enabled"].toBool(true))return true;
        return false;
    }
    bool request(){
        const auto now=Clock::now();
        if(now<refresh)return false;
        refresh=now+std::chrono::milliseconds(65);
        return true;
    }
    void publish(MeasurementFrame&& frame){
        auto snap=std::make_shared<MeasurementFrame>(std::move(frame));
        std::lock_guard<std::mutex> guard(lock);
        latest.swap(snap);
    }
    Screen read(){
        Screen screen;
        {
            std::lock_guard<std::mutex> guard(lock);
            screen.sample.swap(latest);
        }
        if(!screen.sample)return screen;
        screen.frame=screen.sample->count;screen.time=screen.sample->time;
        const auto& channels=screen.sample->readings;
        for(size_t index=0;index<channels.size();++index){
            const auto& c=channels[index];
            const bool vector=c.components==3;
            if((!vector && c.components!=1) || c.values.size()!=size_t(c.components))continue;
            const bool sensor=c.sourceType=="sensors",measured=sensor && c.variable=="SensorValue";
            if(!explicitList && !measured)continue;
            auto item=input.document.entity(c.sourceType,c.sourceId);
            const auto mode=item["componentMode"].toString("Magnitude");
            const auto base=c.sourceType+"/"+QString::number(c.sourceId)+"/"+c.variable;
            for(int k=0;k<(vector?4:1);++k){
                Field f;f.channel=int(index);f.axis=k==3?-1:k;
                f.key=base+"/"+QString::number(f.axis);
                const auto part=vector?(k==3?"模值":QString("XYZ").mid(k,1)):QString();
                if(explicitList?!watched.contains(f.key):vector && mode!="All" && !(k==3?mode=="Magnitude":part==mode))continue;
                f.value=k==3?std::hypot(c.values[0],c.values[1],c.values[2]):c.values[k];
                if(!std::isfinite(f.value))continue;
                f.name=item["name"].toString();
                if(sensor)f.name=QString("S%1 · ").arg(c.sourceId)+f.name;
                if(!measured){
                    auto title=titles.value(base,MxMotionUi::resultVariableLabel(c.sourceType,c.variable));
                    if(c.variable.startsWith("RulerPoint"))title="标尺端点 "+c.variable.right(1);
                    f.name+=" · "+title;
                }
                if(!part.isEmpty())f.name+=" · "+part;
                f.unit=c.unit;
                const auto format=formats[f.key].toObject();
                const auto unit=format["unit"].toString();
                double factor=1.;
                if(!unit.isEmpty() && convertPhysicalValue(1.,c.unit,unit,factor)){f.unit=unit;f.value*=factor;}
                if(!std::isfinite(f.value))continue;
                f.decimals=std::clamp(format["decimals"].toInt(-1),-1,12);
                screen.fields.append(f);
            }
        }
        return screen;
    }
};

class LivePreview final:public QObject {
    QPointer<mxr::CCSMRendWidget> surface;
    QPointer<MeasureGlyphs> glyphs;
    QList<QPointer<QWidget>> previous;
    QSet<int> touched;
    int model=-1;
    bool active()const{
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        return surface && vm && vm->getPreRenderWidget()==surface && vm->getModelData() &&
            vm->getModelData()->getModelDataID()==model && surface->getPreRender();
    }
public:
    explicit LivePreview(QWidget* box):QObject(box){
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        if(!vm || !vm->getModelData())return;
        surface=vm->getPreRenderWidget();model=vm->getModelData()->getModelDataID();
    }
    ~LivePreview()override{
        delete glyphs.data();
        if(active() && !touched.isEmpty()){
            const auto render=surface->getPreRender();
            for(auto part:touched)render->setModelMat(part,glm::mat4(1.0f));
            render->updateModelMatrix();surface->updatePaint();
        }
        for(auto old:previous)if(old)old->show();
    }
    void draw(Screen& screen,const ProgressReadings& state){
        if(!screen.sample || screen.sample->poses.empty() || !active())return;
        if(!glyphs){
            for(auto* widget:surface->findChildren<QWidget*>()){
                if(widget->isVisible() && (widget->objectName()=="mxMonitorOverlay" || widget->objectName()=="mxMotionRulers")){
                    previous.append(widget);widget->hide();
                }
            }
            glyphs=new MeasureGlyphs(surface);
            glyphs->setObjectName("mxSolvingRulers");
            glyphs->setProperty("forceScale",state.input.document.root["measurementView"].toObject()["forceScale"].toDouble());
        }
        auto render=surface->getPreRender();
        for(const auto& body:screen.sample->poses){
            auto it=state.centers.constFind(body.bodyId);if(it==state.centers.cend())continue;
            const auto& p=body.positionMm;const auto& q=body.rotation;
            auto transform=glm::translate(glm::dmat4(1.),glm::dvec3(p[0],p[1],p[2]))*
                glm::mat4_cast(glm::normalize(glm::dquat(q[0],q[1],q[2],q[3])));
            transform=glm::translate(transform,-it.value());
            for(auto id:state.input.document.bodyPartBindings.value(body.bodyId)){
                render->setModelMat(id,glm::mat4(transform));touched.insert(id);
            }
        }
        if(!touched.isEmpty()){render->updateModelMatrix();surface->updatePaint();}
        RigidResult sample;sample.frames.resize(1);sample.frames.front().seconds=screen.time;
        sample.frames.front().bodies=std::move(screen.sample->poses);
        sample.channels=std::move(screen.sample->readings);
        QVector<MeasureMark> marks;
        for(auto& f:screen.fields) {
            marks.append({MeasureMark::Point,f.key,f.name,f.unit,f.text()+" "+f.unit,f.channel,f.axis,f.value});
        }
        // 数据只有一个样本，缓存键需随当前通道集合刷新。
        glyphs->setProperty("singleFrame",true);
        glyphs->setSamples(state.input,sample,0,marks);
        glyphs->setProperty("frame",int(screen.frame));
    }
};

QWidget* createReadingsWidget(QWidget* parent,const std::shared_ptr<ProgressReadings>& state) {
    auto* box=new QWidget(parent);
    auto* root=new QVBoxLayout(box);
    root->setContentsMargins(0,0,0,0);root->setSpacing(4);
    auto* info=new QLabel("正在等待首个有效测量帧",box);
    info->setTextFormat(Qt::PlainText);
    info->setObjectName("mxAcceptedFrame");
    auto* view=new QTableWidget(0,3,box);
    view->setObjectName("mxSolvingMeasurements");
    view->setHorizontalHeaderLabels({"测量与分量","当前值","单位"});
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setAlternatingRowColors(true);
    view->verticalHeader()->hide();
    view->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    view->setColumnWidth(1,116);
    view->setColumnWidth(2,84);
    const int h=MxFunctions::UiMetrics::controlHeight();
    view->verticalHeader()->setDefaultSectionSize(h);
    view->setFixedHeight(view->horizontalHeader()->sizeHint().height()+h*4+4);
    root->addWidget(info);root->addWidget(view);
    auto* timer=new QTimer(box);
    auto* live=new LivePreview(box);
    QObject::connect(timer,&QTimer::timeout,box,[state,view,info,live,last=size_t(0)]() mutable {
        auto snap=state->read();
        if(!snap.frame || snap.frame==last)return;
        last=snap.frame;
        live->draw(snap,*state);
        info->setText(QString("已接受第 %1 帧   ·   %2 s   ·   %3 项测量").arg(last).arg(snap.time,0,'g',9).arg(snap.fields.size()));
        if(view->rowCount()!=snap.fields.size())view->setRowCount(snap.fields.size());
        for(int i=0;i<snap.fields.size();++i){
            const auto& f=snap.fields[i];
            for(int col=0;col<3;++col)if(!view->item(i,col))view->setItem(i,col,new QTableWidgetItem);
            view->item(i,0)->setText(f.name);
            view->item(i,0)->setData(Qt::UserRole,f.key);
            view->item(i,0)->setToolTip(f.name);
            view->item(i,1)->setTextAlignment(Qt::AlignVCenter|Qt::AlignRight);
            view->item(i,1)->setText(f.text());
            view->item(i,1)->setToolTip(QString::number(f.value,'g',17));
            view->item(i,2)->setText(f.unit);
        }
    });
    timer->start(75);
    return box;
}
}
QWidget* trialLiveTable(const MotionOcc::NativeMotionInput& doc,QWidget* parent, MotionOcc::SolverCallbacks& callbacks) {
    auto shared=std::make_shared<ProgressReadings>(doc);
    if (!shared->visible()) return nullptr;
    callbacks.requestMeasurementFrame=[shared]{return shared->request();};
    callbacks.measurementFrame=[shared](MotionOcc::MeasurementFrame&& frame){shared->publish(std::move(frame));};
    return createReadingsWidget(parent,shared);
}
}
