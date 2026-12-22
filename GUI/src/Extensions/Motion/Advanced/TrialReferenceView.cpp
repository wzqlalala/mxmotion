#pragma execution_character_set("utf-8")
#include "TrialReferenceGeometry.h"
#include "../UI/MotionCableScene.h"
#include "MotionModelStore.h"
#include "MxSweepDisplay.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/GeometryEditPreview.h"
#include "mxr/label/SymbolDescription.h"
#include "mxr/label/mSymbolController.h"
#include <QPointer>
#include <QTimer>
#include <algorithm>

namespace MxMotionExt::Trial {
namespace {
using View=mxr::CCSMRendWidget;
using Vec=QVector3D;
const QString previewId="mxMotionPreviewGeometry";
const QString contactId="mxMotionPreviewContacts";
const QString savedId="mxMotionReferenceGeometry_";
Vec xyz(const MotionOcc::Vector3d& v){return Vec(float(v[0]),float(v[1]),float(v[2]));}

Vec shade(const Vec& normal) {
    static const Vec light=Vec(.23f,-.48f,.85f).normalized();
    const auto c=Vec::dotProduct(normal,light);
    return Vec(22,76,140)+Vec(44,79,81)*(.5f+.5f*c)+Vec(24,27,28)*std::pow(std::max(c,0.f),12.f);
}
// 接触位置取自网格。标记可穿透遮挡，与透明预览和装配参考几何使用不同图元。
void paintContacts(View* view,const ReferenceGeometry& item) {
    const auto& s=item.sweep;
    if(s.contacts.empty())return;
    auto* ctrl=view->GetSymbolController();
    auto* symbol=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(contactId);
    symbol->_vexter.clear();symbol->_lineIndex.clear();symbol->_pointIndex_size.clear();
    symbol->_lineColor=Vec(233,119,3);symbol->_pointColor=Vec(245,145,5);
    symbol->_lineDepthState=false;symbol->_pointDepthState=false;symbol->_lineIsFixedPixel=false;
    symbol->_enableLineWidth=true;symbol->_lineWidth=3.f;symbol->_showState=true;
    for(const auto& c:s.contacts) {
        const auto n=unsigned(symbol->_vexter.size());
        Vec p=xyz(s.vertices.at(c.vertex))+xyz(item.at);
        symbol->_vexter.append(p);
        if(c.axis<0) {
            symbol->_pointIndex_size.push_back({n,9.f});
        } else {
            p[c.axis]+=float(s.cellMm);
            symbol->_vexter.append(p);
            symbol->_lineIndex.insert(symbol->_lineIndex.end(),{n,n+1});
            symbol->_pointIndex_size.push_back({n,5.f});
            symbol->_pointIndex_size.push_back({n+1,5.f});
        }
    }
    ctrl->createSymbol(symbol);
}

// 工作台的图元通道独立于实际部件，不参与运动体绑定、网格、质量、碰撞及柔性体计算。
void paintGeometry(View* view,const ReferenceGeometry& item,const QString& key,bool wire) {
    auto* ctrl=view->GetSymbolController();
    if(!ctrl)return;
    auto* symbol=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(key);
    symbol->_vexter.clear();symbol->_lineIndex.clear();symbol->_faceIndex.clear();
    symbol->_pointIndex_size.clear();symbol->_txt_pos.clear();symbol->_faceColorArray.clear();
    const Vec offset=xyz(item.at);
    symbol->_lineIsFixedPixel=false;symbol->_faceIsFixedPixel=false;symbol->_enableLineWidth=true;
    symbol->_lineWidth=item.envelope?1.f:3.f;symbol->_lineDepthState=item.envelope;
    symbol->_lineColor=item.envelope?Vec(29,90,147):Vec(12,98,212);
    symbol->_pointColor=Vec(0,100,203);symbol->_pointDepthState=false;
    symbol->_faceDepthState=true;symbol->_showState=true;
    if(!item.envelope){
        if(item.path.points.empty())return;
        for(const auto& point:item.path.points){
            const auto i=unsigned(symbol->_vexter.size());
            symbol->_vexter.append(xyz(point.positionMm)+offset);
            if(i){symbol->_lineIndex.push_back(i-1);symbol->_lineIndex.push_back(i);}
        }
        symbol->_pointIndex_size.push_back({0u,7.f});
        symbol->_pointIndex_size.push_back({unsigned(item.path.points.size()-1),7.f});
    } else {
        const auto& mesh=item.sweep;
        if(mesh.quads.empty())return;
        symbol->_faceColor=Vec(46,132,193);
        if(!wire && item.smooth) {
            const MxMotionCore::SweepDisplay shown(mesh);
            auto& ids=symbol->_faceIndex;
            ids.reserve(mesh.quads.size()*6);
            symbol->_vexter.reserve(int(shown.points.size()));
            symbol->_faceColorArray.reserve(int(shown.points.size()));
            for(size_t i=0;i<shown.points.size();++i) {
                symbol->_vexter.append(xyz(shown.points[i])+offset);
                symbol->_faceColorArray.append(shade(xyz(shown.normals[i])));
            }
            for(const auto& q:mesh.quads)ids.insert(ids.end(),{q[0],q[1],q[2],q[0],q[2],q[3]});
        } else if(!wire) {
            auto& ids=symbol->_faceIndex;
            ids.reserve(mesh.quads.size()*6);
            symbol->_vexter.reserve(int(mesh.quads.size()*4));symbol->_faceColorArray.reserve(int(mesh.quads.size()*4));
            for(const auto& q:mesh.quads){
                const auto p=xyz(mesh.vertices[q[0]]);
                const auto v=Vec::normal(xyz(mesh.vertices[q[1]])-p,xyz(mesh.vertices[q[2]])-p);
                const auto tone=shade(v);
                const auto i=unsigned(symbol->_vexter.size());
                for(const auto j:q){symbol->_vexter.append(xyz(mesh.vertices[j])+offset);symbol->_faceColorArray.append(tone);}
                ids.insert(ids.end(),{i,i+1,i+2,i,i+2,i+3});
            }
        } else {
            for(const auto& p:mesh.vertices)symbol->_vexter.append(xyz(p)+offset);
            MxMotionCore::forEachSweepEdge(mesh,[&](uint32_t i,uint32_t j,int) {
                symbol->_lineIndex.insert(symbol->_lineIndex.end(),{i,j});
            });
        }
    }
    ctrl->createSymbol(symbol);
}
class ReferenceCache final:public QObject {
public:
    View* view;
    QJsonArray saved;
    explicit ReferenceCache(View* parent):QObject(parent),view(parent){setObjectName(savedId);}
    void reset(const QJsonArray& data) {
        auto* ctrl=view->GetSymbolController();
        if(!ctrl)return;
        if(data==saved){
            std::vector<QString> visible;
            for(int i=0;i<saved.size();++i)
                if(saved.at(i).toObject()["visible"].toBool(true))visible.push_back(savedId+QString::number(i));
            if(!visible.empty()){
                ctrl->setSymbolShowState(visible,true);ctrl->UpdateAllSymbol();view->updatePaint();
            }
            return;
        }
        std::vector<QString> names;
        for(int i=0;i<saved.size();++i)names.push_back(savedId+QString::number(i));
        if(!names.empty())ctrl->deleteSymbol(names);
        saved=data;
        for(int i=0;i<data.size();++i) {
            auto definition=data.at(i).toObject();
            if(!definition["visible"].toBool(true))continue;
            QString error;ReferenceGeometry geom;
            if(geom.restore(definition,false,error))paintGeometry(view,geom,savedId+QString::number(i),definition["wire"].toBool());
        }
        ctrl->UpdateAllSymbol();
        view->updatePaint();
    }
};
}
void previewReference(ModelData::mModelData* model,const ReferenceGeometry* g,bool wire,bool translucent,bool markContacts) {
    auto* active=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!active || active->getModelData()!=model)return;
    auto* view=active->getPreRenderWidget();
    if(!view || !view->GetSymbolController())return;
    view->GetSymbolController()->deleteSymbol({previewId,contactId});
    // 半透明预览只在编辑期间占用几何通道。已添加的参考几何使用独立图元。
    auto preview=view->getGeoEditPreviewRender();
    const bool ghost=preview && g && g->envelope && !wire && translucent;
    if(preview && (view->property("mxTransparentSweep").toBool() || ghost)) {
        std::vector<glm::vec3> triangles;
        std::vector<glm::vec4> colors;
        if(ghost){
            const auto& s=g->sweep;
            std::unique_ptr<MxMotionCore::SweepDisplay> shown;
            if(g->smooth)shown=std::make_unique<MxMotionCore::SweepDisplay>(s);
            const auto& vertices=shown?shown->points:s.vertices;
            const auto offset=xyz(g->at);
            triangles.reserve(6*s.quads.size());colors.reserve(6*s.quads.size());
            for(const auto& q:s.quads) {
                const auto p=xyz(vertices[q[0]]);
                const auto normal=shown?Vec():Vec::normal(xyz(vertices[q[1]])-p,xyz(vertices[q[2]])-p);
                for(const auto i:{0,1,2,0,2,3}){
                    const auto v=xyz(vertices[q[i]])+offset;
                    triangles.emplace_back(v.x(),v.y(),v.z());
                    const auto c=shade(shown?xyz(shown->normals[q[i]]):normal)/255.f;
                    colors.emplace_back(c.x(),c.y(),c.z(),.32f);
                }
            }
        }
        preview->DrawFeatureFace(triangles,std::vector<float>(triangles.size(),1.f),colors);
    }
    view->setProperty("mxTransparentSweep",ghost);
    if(g && !ghost)paintGeometry(view,*g,previewId,wire);
    if(g && markContacts && g->envelope)paintContacts(view,*g);
    view->GetSymbolController()->UpdateAllSymbol();
    view->updatePaint();
}
void refreshReferences(int modelId) {
    auto* mgr=MechPreData::mViewportModelManager::getInstance();
    auto* vm=mgr?mgr->getViewportModel(modelId):nullptr;
    auto* view=vm?vm->getPreRenderWidget():nullptr;
    if(!view)return;
    const auto* rec=MotionModelStore::instance().findRecord(modelId);
    CableScene::refresh(view,rec?rec->extDoc.root:QJsonObject());
    const auto data=rec?rec->extDoc.root["motionReferenceGeometry"].toArray():QJsonArray();
    auto* cache=static_cast<ReferenceCache*>(view->findChild<QObject*>(savedId,Qt::FindDirectChildrenOnly));
    if(!cache && data.isEmpty())return;
    if(!cache)cache=new ReferenceCache(view);
    cache->reset(data);
}
}
