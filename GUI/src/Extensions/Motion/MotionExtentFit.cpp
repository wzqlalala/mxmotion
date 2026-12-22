#include "MotionExtentFit.h"
#include "UI/MotionCableScene.h"
#include "MotionModelStore.h"
#include "NativeMotionSolver.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mGeoManager.h"
#include "mMeshData.h"
#include "Advanced/TrialAssemblyMap.h"
#include "mGeoPartManager.h"
#include "mGeoNeutralDataManager.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace MxMotionExt {
namespace {
using Vec=glm::dvec3;
using Mat=glm::dmat3;
struct Bounds {
    Vec lo{1.e100},hi{-1.e100};
    void add(const Vec& v){if(std::isfinite(v.x+v.y+v.z)){lo=glm::min(lo,v);hi=glm::max(hi,v);}}
    bool valid()const{return lo.x<=hi.x && lo.y<=hi.y && lo.z<=hi.z;}
    Vec mid()const{return .5*(lo+hi);}
    Vec half()const{return .5*(hi-lo);}
    void extend(const Bounds& src,const Mat& rotation,const Vec& translation){
        if(!src.valid())return;
        const auto center=rotation*src.mid()+translation;
        const auto radius=Mat(glm::abs(rotation[0]),glm::abs(rotation[1]),glm::abs(rotation[2]))*src.half();
        add(center-radius);add(center+radius);
    }
};
template<class Surface,class Camera>
bool fitToBounds(Surface* surface,Camera camera,const Mat& world,const Bounds& all) {
    if(!all.valid())return false;
    const auto initial=camera->getCameraState();
    const auto mid=world*all.mid(),radius=all.half();
    const double bound=glm::length(radius);
    if(!std::isfinite(bound) || bound<1.e-8)return false;
    camera->fitToRotateCenter(float(mid.x),float(mid.y),float(mid.z),float(bound));
    camera->immediateToTargetState();camera->applyStateToCamera();
    auto state=camera->getCameraState();
    state.eye_dir=initial.eye_dir;state.up=initial.up;state.center=mid;
    state.pan_offset=Vec(0.);
    const double aspect=double(std::max(1,state.window_width))/std::max(1,state.window_height);
    // 小视口给左下角坐标轴留出一侧净空。细长件只需满足一个方向，不按整圈边距缩小。
    const double xSpace=std::max(.60,1.-2.*136./std::max(1,surface->width()));
    const double ySpace=std::max(.62,1.-2.*128./std::max(1,surface->height()));
    const double clearance=std::min(radius.x/(aspect*xSpace),radius.y/ySpace);
    const double halfHeight=std::max(std::max(radius.x/aspect,radius.y)*1.17,clearance);
    if(state.projection_type==mxr::CameraState::ProjectionType::ORTHOGRAPHIC){
        const double k=std::abs(state.proj_mat[1][1]);
        if(std::isfinite(k) && k>0.)state.ortho_zoom=std::clamp(state.ortho_zoom*k*halfHeight,1.e-8,1.e12);
    }else{
        state.eye_center_distance=radius.z+halfHeight*std::abs(state.proj_mat[1][1]);
    }
    state.eye=state.center-state.eye_dir*state.eye_center_distance;
    camera->setCameraState(state);camera->applyStateToCamera();camera->update();surface->updatePaint();
    const auto final=camera->getCameraState();
    const auto xy=glm::abs(final.proj_mat*final.view_mat*glm::dvec4(world*all.hi,1.));
    surface->setProperty("mxFitMotionMax",qMax(xy.x,xy.y)/qMax(xy.w,1.e-12));
    return true;
}
}
// The origin marker can be far outside a STEP assembly. Only CAD vertices belong to its initial fit.
bool fitExerciseGeometry(double x,double y,double z) {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* surface=vm?vm->getPreRenderWidget():nullptr;
    if (!surface || !surface->getCameraController()) return false;
    const Vec direction(x,y,z);
    if (!std::isfinite(glm::length(direction)) || std::hypot(x,y)<1.e-8) return false;
    auto camera=surface->getCameraController();
    camera->immediateToTargetState();
    const auto initial=camera->getCameraState();
    auto state=initial;
    state.eye_dir=glm::normalize(direction);
    const Vec right=glm::normalize(glm::cross(state.eye_dir,Vec(0,0,1)));
    state.up=glm::cross(right,state.eye_dir);
    state.eye=state.center-state.eye_dir*state.eye_center_distance;
    camera->setCameraState(state);camera->applyStateToCamera();camera->update();
    if (fitLoadedGeometry()) return true;
    camera->setCameraState(initial);camera->applyStateToCamera();camera->update();
    return false;
}
bool fitLoadedGeometry() {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* md=vm?vm->getModelData():nullptr;
    auto* surface=vm?vm->getPreRenderWidget():nullptr;
    auto* parts=md && md->getGeoManager()?md->getGeoManager()->getGeoPartMgr():nullptr;
    if(!parts || !md->getMeshData() || !surface || !surface->getCameraController())return false;
    auto camera=surface->getCameraController();
    camera->immediateToTargetState();
    const auto state=camera->getCameraState();
    const auto right=glm::normalize(glm::cross(state.eye_dir,state.up));
    const Mat world(right,glm::cross(right,state.eye_dir),-state.eye_dir);
    const Mat screen=glm::transpose(world);
    Bounds all;
    const auto* record=MotionModelStore::instance().findRecord(md->getModelDataID());
    if(!record)return false;
    const auto leaves=sourcePartMap(md,record->extDoc);
    for(auto it=leaves.cbegin();it!=leaves.cend();++it) {
        const int id=it.key();
        auto* part=parts->getPartPtrById(id);
        if(!part)continue;
        for(const auto& v:part->getGeoDiscreteData().globalPoints)
            all.add(screen*Vec(v.second.x(),v.second.y(),v.second.z()));
    }
    for (const auto& point:CableScene::installedPoints(record->extDoc.root))
        all.add(screen*Vec(point.x(),point.y(),point.z()));
    return fitToBounds(surface,camera,world,all);
}
bool fitMotionRange(int sid,int cableId) {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* md=vm?vm->getModelData():nullptr;
    auto* surface=vm?vm->getPreRenderWidget():nullptr;
    if(!md || !surface || !surface->getCameraController())return false;
    const auto* rec=MotionModelStore::instance().findRecord(md->getModelDataID());
    if(!rec || !rec->solvedInputs.count(sid) || !rec->solvedResults.count(sid))return false;
    const auto input=rec->solvedInputs.at(sid);const auto result=rec->solvedResults.at(sid);
    if(!input || !result || result->frames.empty())return false;
    auto camera=surface->getCameraController();
    camera->immediateToTargetState();
    const auto initial=camera->getCameraState();
    const auto right=glm::normalize(glm::cross(initial.eye_dir,initial.up));
    const Mat world(right,glm::cross(right,initial.eye_dir),-initial.eye_dir);
    const Mat screen=glm::transpose(world);
    if (cableId>=0 || cableId==-2) {
        Bounds bounds;
        for (const auto& mesh:result->flexBodies) if (mesh.bodyId<=-10000 && mesh.bodyId>-20000 && (cableId==-2 || -10000-mesh.bodyId==cableId))
            for (const auto& frame:mesh.nodePositions)
                for (size_t j=0;j+2<frame.size();j+=3)
                    bounds.add(screen*Vec(frame[j],frame[j+1],frame[j+2]));
        if (!bounds.valid()) return false;
        const Vec margin(.09*glm::length(bounds.half()));
        bounds.lo-=margin;bounds.hi+=margin;
        return fitToBounds(surface,camera,world,bounds);
    }
    auto* mgr=md->getGeoManager()?md->getGeoManager()->getGeoPartMgr():nullptr;
    // 顶点仅遍历一次。之后只变换每个零件的包围盒，超长时程先合并同一运动体内的包围盒。
    std::map<int,std::vector<Bounds>> byBody;
    size_t count=0;
    for(const auto& b:input->bodies) {
        auto& boxes=byBody[b.body.id];
        const auto& p=b.properties.centerMm;
        const Vec centroid(p[0],p[1],p[2]);
        for(int id:input->document.bodyPartBindings.value(b.body.id)){
            auto* part=mgr?mgr->getPartPtrById(id):nullptr;
            if(!part)continue;
            Bounds box;
            for(const auto& v:part->getGeoDiscreteData().globalPoints)
                box.add(Vec(v.second.x(),v.second.y(),v.second.z())-centroid);
            if(box.valid())boxes.push_back(box);
        }
        count+=boxes.size();
    }
    if(count>2500000u/result->frames.size())for(auto& row:byBody) {
        if(row.second.size()<2)continue;
        Bounds box;
        for(const auto& b:row.second){box.add(b.lo);box.add(b.hi);}
        row.second.assign(1,box);
    }
    Bounds all;
    for(const auto& f:result->frames) {
        for(const auto& b:f.bodies){
            const auto& p=b.positionMm;
            const Vec center=screen*Vec(p[0],p[1],p[2]);
            const auto it=byBody.find(b.bodyId);
            if(it==byBody.end() || it->second.empty()){all.add(center);continue;}
            const auto& r=b.rotation;
            const auto rot=screen*glm::mat3_cast(glm::normalize(glm::dquat(r[0],r[1],r[2],r[3])));
            for(const auto& box:it->second)all.extend(box,rot,center);
        }
    }
    // 已保存的线缆和柔性网格可能远离刚体包围盒。沿当前视向合并所有已接受帧。
    for (const auto& mesh:result->flexBodies) {
        for (const auto& frame:mesh.nodePositions)
            for (std::size_t j=0;j+2<frame.size();j+=3)
                all.add(screen*Vec(frame[j],frame[j+1],frame[j+2]));
    }
    return fitToBounds(surface,camera,world,all);
}
}
