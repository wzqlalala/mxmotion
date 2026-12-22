#pragma execution_character_set("utf-8")
#include "TrialVehicleView.h"
#include "MotionTrial.h"
#include "MotionModelStore.h"
#include "MotionMeasurementPanels.h"
#include "MotionPickRay.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/label/SymbolDescription.h"
#include "mxr/label/mSymbolController.h"
#include <QTimer>
#include <cmath>
#include <algorithm>

namespace MxMotionExt::Trial {
namespace {
using View=mxr::CCSMRendWidget;
using V=QVector3D;
using Symbol=mxr::UniversalSymbolFont;
const QString prefix="mxRoadAndWheel_";
ReadRoad sampler=nullptr;
V vector(const QJsonValue& x) {
    const auto point=x.toObject();
    return V(float(point["x"].toDouble()),float(point["y"].toDouble()),float(point["z"].toDouble()));
}
Symbol* prepare(View* view,const QString& key,const V& line,float width) {
    auto* ctrl=view->GetSymbolController();
    auto* s=ctrl->getOrCreateSymbolData<Symbol>(key);
    s->_vexter.clear();s->_lineIndex.clear();s->_faceIndex.clear();
    s->_pointIndex_size.clear();s->_txt_pos.clear();s->_faceColorArray.clear();
    s->_lineIsFixedPixel=false;s->_faceIsFixedPixel=false;s->_enableLineWidth=true;
    s->_lineWidth=width;s->_lineDepthState=true;s->_pointDepthState=true;s->_faceDepthState=true;
    s->_lineColor=line;s->_showState=true;
    return s;
}
void roadSurface(View* view,const QString& key,const QVector<V>& points,int cols,bool selected) {
    if(cols<2 || points.size()<cols*2 || points.size()%cols!=0)return;
    const int rows=points.size()/cols;
    // 保持接触面在真实高程。与台架重合时，只让选中边界穿透遮挡。
    auto* s=prepare(view,key,selected?V(19,110,202):V(46,84,95),selected?2.8f:1.35f);
    s->_lineDepthState=!selected;
    s->_faceColor=selected?V(96,165,199):V(113,146,151);
    for(auto p:points)s->_vexter.append(p);
    // 线框仅保留外边界。光照沿高程数据的实际切平面变化，不把采样网格作为装配棱线。
    const V light=V(.27f,-.45f,.85f).normalized();
    for(int y=0;y<rows;++y)for(int x=0;x<cols;++x) {
        const auto i=unsigned(y*cols+x),next=i+unsigned(cols);
        const V u=points[int(i)+(x+1<cols)]-points[int(i)-(x>0)];
        const V v=points[int(i)+(y+1<rows?cols:0)]-points[int(i)-(y>0?cols:0)];
        const float weight=.76f+.24f*std::abs(V::dotProduct(light,V::crossProduct(u,v).normalized()));
        s->_faceColorArray.append(s->_faceColor*weight);
        if(x+1<cols && y+1<rows)
            s->_faceIndex.insert(s->_faceIndex.end(),{i,i+1,next+1,i,next+1,next});
        if((y==0 || y+1==rows) && x+1<cols)s->_lineIndex.insert(s->_lineIndex.end(),{i,i+1});
        if((x==0 || x+1==cols) && y+1<rows)s->_lineIndex.insert(s->_lineIndex.end(),{i,next});
    }
    view->GetSymbolController()->createSymbol(s);
}
struct Wheel {
    QString key;
    int body=-1;
    V center,axis;
    float radius=0.f;
    QMatrix4x4 last;
    bool drawn=false,selected=false;
    bool draw(View* view){
        QMatrix4x4 pose;
        if(auto* frame=MotionDisplayedPose::find(view)){
            const auto it=frame->matrices.find(body);
            if(it!=frame->matrices.end())pose=it->second;
        }
        if(drawn && pose==last)return false;
        last=pose;drawn=true;
        const V p=pose.map(center);
        const V a=pose.mapVector(axis).normalized();
        const V x=V::crossProduct(a,std::abs(a.z())<.8f?V(0,0,1):V(1,0,0)).normalized();
        const V y=V::crossProduct(a,x).normalized();
        auto* s=prepare(view,key,selected?V(19,110,202):V(36,100,136),selected?2.8f:1.65f);
        s->_lineDepthState=!selected;
        constexpr unsigned n=112;
        for(unsigned i=0;i<n;++i){
            const float angle=float(i*6.283185307179586/n);
            s->_vexter.append(p+radius*(x*std::cos(angle)+y*std::sin(angle)));
            s->_lineIndex.insert(s->_lineIndex.end(),{i,(i+1)%n});
        }
        s->_vexter.append(p-a*(.4f*radius));s->_vexter.append(p+a*(.4f*radius));
        s->_lineIndex.insert(s->_lineIndex.end(),{n,n+1});
        view->GetSymbolController()->createSymbol(s);return true;
    }
};
class VehicleCache final:public QObject {
    View* view;
    std::vector<QString> names;
    QJsonObject oldModel,oldDisplay;
    QSet<int> highlighted;
public:
    QVector<Wheel> wheels;
    explicit VehicleCache(View* v):QObject(v),view(v){setObjectName(prefix);}
    void select(const MotionOcc::NativeMotionDocument& doc,const QSet<int>& ids){
        // 树控件会统一隐藏临时符号。保存的道路和车轮在切换选中项后仍需保留。
        if(ids==highlighted){
            if(auto* ctrl=view->GetSymbolController();ctrl && !names.empty()){
                ctrl->setSymbolShowState(names,true);ctrl->UpdateAllSymbol();view->updatePaint();
            }
            return;
        }
        highlighted=ids;
        update(doc,true);
    }
    void update(const MotionOcc::NativeMotionDocument& doc,bool force=false){
        auto* ctrl=view->GetSymbolController();if(!ctrl)return;
        const auto section=doc.root.value("pluginExtensions").toObject()["vehicle"].toObject();
        const auto display=doc.root.value("motionVehicleDisplay").toObject();
        if(!force && section==oldModel && display==oldDisplay)return;
        oldModel=section;oldDisplay=display;
        if(!names.empty())ctrl->deleteSymbol(names);
        names.clear();wheels.clear();
        int count=0,roads=0;
        QSet<int> shown;
        QStringList errors;
        for(auto entry:section["entities"].toArray()){
            const auto row=entry.toObject();
            const int k=row["kind"].toInt(),id=row["id"].toInt(-1);
            if(id<0 || !vehicleVisible(doc,id))continue;
            const auto key=prefix+QString::number(id);
            if(k==2) {
                QVector<V> grid;int cols=0;QString error;
                if(!sampler || !sampler(MxPluginSdk::kPluginSdkApiVersion,&section,id,&cols,&grid,&error) || cols<2 || grid.size()<2*cols) {
                    errors<<row["name"].toString()+"  "+(error.isEmpty()?QString("无法读取道面高程。"):error);continue;
                }
                roadSurface(view,key,grid,cols,highlighted.contains(id));
                shown.insert(id);
                names.push_back(key);count+=grid.size();++roads;
            }else if(k==1){
                const auto params=row["params"].toObject();
                Wheel w;w.key=key;w.body=row["primaryBodyId"].toInt(-1);
                w.center=vector(row["hardpointOrigin"]);w.axis=vector(row["axisDir"]).normalized();
                w.radius=float(params["unloadedRadiusMm"].toDouble());
                if(w.radius<=0 || !std::isfinite(w.radius) || w.axis.isNull())continue;
                w.selected=highlighted.contains(id);shown.insert(id);
                w.draw(view);wheels.append(w);names.push_back(key);
            }
        }
        highlighted.intersect(shown);
        view->setProperty("mxVehicleHighlights",highlighted.size());
        view->setProperty("mxSavedRoadNodes",count);view->setProperty("mxSavedRoads",roads);
        view->setProperty("mxSavedWheels",wheels.size());view->setProperty("mxVehicleDisplayIssue",errors.join("\n"));
        ctrl->UpdateAllSymbol();view->updatePaint();
    }
};
VehicleCache* cacheOf(View* v){
    return v?static_cast<VehicleCache*>(v->findChild<QObject*>(prefix,Qt::FindDirectChildrenOnly)):nullptr;
}
}
void setRoadReader(ReadRoad reader){sampler=reader;}
bool vehicleVisible(const MotionOcc::NativeMotionDocument& doc,int id){
    return doc.root.value("motionVehicleDisplay").toObject().value(QString::number(id)).toBool(true);
}
void setVehicleVisible(int modelId,int id,bool visible){
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm || !vm->getModelData() || vm->getModelData()->getModelDataID()!=modelId)return;
    auto doc=measurementDocument();
    auto states=doc.root.value("motionVehicleDisplay").toObject();
    if(visible)states.remove(QString::number(id));else states[QString::number(id)]=false;
    if(states.isEmpty())doc.root.remove("motionVehicleDisplay");else doc.root["motionVehicleDisplay"]=states;
    commitTrialEdit(vm->getModelData(),doc,visible?"显示车辆对象":"隐藏车辆对象");
}
void refreshVehicleView(int modelId){
    auto* mgr=MechPreData::mViewportModelManager::getInstance();
    auto* vm=mgr?mgr->getViewportModel(modelId):nullptr;
    auto* view=vm?vm->getPreRenderWidget():nullptr;if(!view)return;
    const auto* rec=MotionModelStore::instance().findRecord(modelId);
    auto* cache=cacheOf(view);
    if(!cache && (!rec || rec->extDoc.root.value("pluginExtensions").toObject()["vehicle"].toObject()["entities"].toArray().isEmpty()))return;
    if(!cache)cache=new VehicleCache(view);
    if(rec)cache->update(rec->extDoc);else cache->update({});
}
void selectVehicleObjects(int modelId,const QSet<int>& ids){
    auto* mgr=MechPreData::mViewportModelManager::getInstance();
    auto* vm=mgr?mgr->getViewportModel(modelId):nullptr;
    auto* cache=cacheOf(vm?vm->getPreRenderWidget():nullptr);
    if(!cache)return;
    if(auto* rec=MotionModelStore::instance().findRecord(modelId))cache->select(rec->extDoc,ids);
}
void syncWheelLocations(mxr::CCSMRendWidget* view) {
    auto* cache=cacheOf(view);
    if(!cache || cache->wheels.isEmpty() || !view->GetSymbolController())return;
    bool changed=false;
    for(auto& w:cache->wheels)changed|=w.draw(view);
    if(changed)view->GetSymbolController()->UpdateAllSymbol();
}
}
