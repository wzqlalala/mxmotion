#pragma execution_character_set("utf-8")
#include "TrialPlacementSelection.h"
#include "TrialAssemblyMap.h"
#include "MxMateJointRules.h"
#include "TrialMateModel.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mGeoManager.h"
#include "mGeoPartManager.h"
#include "mGeoNeutralDataManager.h"
#include "mFramelessMessageBox.h"
#include <QMenu>
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/CCSMPreRender.h"
#include "PickCommonFunction.h"
#include <QApplication>
#include <QListWidget>
#include <QMouseEvent>
#include <vector>

namespace MxMotionExt::Trial {
AssemblyStructure assemblyStructure(ModelData::mModelData* md,const MotionOcc::NativeMotionDocument& doc){
    AssemblyStructure out;
    if(!md)return out;
    out.liveToSlot=sourcePartMap(md,doc);
    auto* manager=md->getGeoManager()?md->getGeoManager()->getGeoPartMgr():nullptr;
    auto* data=manager?manager->dataManager():nullptr;
    // 与装配初始世界变换沿同一条父链回溯。不要把父装配本身当作一个附加的实体。
    for(auto i=out.liveToSlot.cbegin();i!=out.liveToSlot.cend();++i){
        const int live=i.key();
        const auto* part=data?data->findPart(live):nullptr;
        int last=0;
        QSet<int> visited{live};
        while(part && !part->parentId().empty()){
            const int id=part->parentId().front();
            if(id<=0 || visited.contains(id))break;
            visited.insert(id);
            part=data->findPart(id);
            if(!part)break;
            if(last==0)out.liveToGroup.insert(live,id);
            else out.branches[last].parent=id;
            auto& group=out.branches[id];
            group.leaves.append(live);
            group.title=part->getMetadata().name().trimmed();
            if(group.title.isEmpty())group.title="子装配";
            last=id;
        }
    }
    // 工程内嵌的几何可能在重开时只有一层。按原实例顺序恢复显示和组选择，不改写实时变换。
    const auto gx=doc.root.value("geometryExchange").toObject();
    const auto parts=gx.value("parts").toArray();
    if(gx.value("instanceOrder")!="step" || parts.isEmpty() || parts.size()>out.liveToSlot.size())return out;
    AssemblyStructure saved;
    saved.liveToSlot=out.liveToSlot;
    for(auto i=out.liveToSlot.cbegin();i!=out.liveToSlot.cend();++i){
        const auto path=parts.at(i.value()-1).toObject().value("assemblyPath").toArray();
        QSet<int> visited;
        int parent=0;
        for(const auto& value:path){
            const auto row=value.toObject();
            const int group=row["id"].toInt();
            if(group<=0 || visited.contains(group))return out;
            visited.insert(group);
            auto& branch=saved.branches[group];
            if(!branch.leaves.isEmpty() && branch.parent!=parent)return out;
            branch.parent=parent;
            branch.title=row["name"].toString("子装配");
            branch.leaves.append(i.key());
            parent=group;
        }
        if(parent>0)saved.liveToGroup.insert(i.key(),parent);
    }
    if(saved.branches.size()>out.branches.size())return saved;
    return out;
}
void fixSelectedParts(bool freeze){
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm || !vm->getModelData() || !vm->getPreRenderWidget() || MotionPanelHub::instance()->isImportingMotionJson())return;
    auto* md=vm->getModelData();
    auto* view=vm->getPreRenderWidget();
    const auto doc=measurementDocument();
    const auto map=sourcePartMap(md,doc);
    const auto rows=doc.root.value("assemblyOffsets").toArray();
    QVector<int> ids;
    for(int live:MechPreData::getPreWidgetSelectPartID(view)){
        const int id=map.value(live);
        if(id>0 && fixedInstance(rows,id)!=freeze && !ids.contains(id))ids.append(id);
    }
    if(!ids.isEmpty())return setAssemblyFixed(md->getModelDataID(),ids,freeze);
    if(freeze)return startAssemblyTool(false,true);
    QMenu menu(view);
    const auto parts=doc.root.value("geometryExchange").toObject()["parts"].toArray();
    for(auto item:rows){
        const auto row=item.toObject();
        if(row["type"].toInt(-1)!=MxGeo::Fixed || row["suppressed"].toBool())continue;
        const int id=row["moving"].toInt();
        if(id<=0 || id>map.size())continue;
        const auto label=MxMateJoints::objectLabels(parts,"零件",true).value(id,"固定零件");
        menu.addAction(label)->setData(id);
    }
    if(menu.isEmpty()){
        MechMainWindow::mFramelessMessageBox::information(view->window(),"解除固定","当前装配没有已固定的零件。");
        return;
    }
    const int modelId=md->getModelDataID();
    if(auto* action=menu.exec(QCursor::pos()))setAssemblyFixed(modelId,{action->data().toInt()},false);
}
namespace {
// 名称和复选框均可点选。委托已切换复选框时不再重复处理。
class PlacementList final:public QListWidget {
    QPersistentModelIndex down;
    Qt::CheckState before=Qt::Unchecked;
    QPoint origin;
public:
    explicit PlacementList(QWidget* owner):QListWidget(owner) {setSelectionMode(NoSelection);}
protected:
    void mousePressEvent(QMouseEvent* e)override {
        down=e->button()==Qt::LeftButton?indexAt(e->pos()):QModelIndex();
        origin=e->pos();
        if(down.isValid())before=item(down.row())->checkState();
        QListWidget::mousePressEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e)override {
        const auto at=down;down=QModelIndex();
        QListWidget::mouseReleaseEvent(e);
        if(!at.isValid() || e->button()!=Qt::LeftButton || at!=indexAt(e->pos()) ||
           (origin-e->pos()).manhattanLength()>QApplication::startDragDistance())return;
        auto* row=item(at.row());
        if(row && row->checkState()==before)row->setCheckState(before==Qt::Checked?Qt::Unchecked:Qt::Checked);
    }
};
QSet<int> readParts(mxr::CCSMRendWidget* surface) {
    const auto current=MechPreData::getPreWidgetSelectPartID(surface);
    QSet<int> ids;
    for(int id:current)ids.insert(id);
    return ids;
}
void mark(mxr::CCSMRendWidget* surface,const QSet<int>& before,const QSet<int>& after) {
    const auto remove=before-after;
    const auto add=after-before;
    if(remove.isEmpty() && add.isEmpty())return;
    if(!remove.isEmpty())MechPreData::reducePreWidgetSelectPartID(surface,std::vector<int>(remove.begin(),remove.end()));
    if(!add.isEmpty())MechPreData::addPreWidgetSelectPartID(surface,std::vector<int>(add.begin(),add.end()));
    MechPreData::UpdatePreWidgetHighlight(surface);
    surface->updatePaint();
}
}
void drawPlacement(mxr::CCSMRendWidget* surface,const QMap<int,int>& slotToLive,
               QSet<int>& previewed,const MxGeo::Poses& delta) {
    if(!surface || !surface->getPreRender())return;
    auto render=surface->getPreRender();
    QSet<int> next;
    for(auto it=delta.cbegin();it!=delta.cend();++it){
        const int live=slotToLive.value(it.key(),-1);if(live<0)continue;
        glm::mat4 m(1.f);
        for(int row=0;row<4;++row)for(int col=0;col<4;++col)m[col][row]=it.value()(row,col);
        render->setModelMat(live,m);next.insert(live);
    }
    for(int live:previewed)if(!next.contains(live))render->setModelMat(live,glm::mat4(1.f));
    if(!next.isEmpty() || !previewed.isEmpty()){
        render->updateModelMatrix();surface->updatePaint();
    }
    previewed=next;
}
QListWidget* placementList(QWidget* owner){return new PlacementList(owner);}
void PartHighlight::set(mxr::CCSMRendWidget* surface,const QSet<int>& next) {
    if(active && next==last)return;
    auto selected=readParts(surface);
    if(!active || selected!=last)saved=selected;
    active=true;last=next;
    mark(surface,selected,next);
}
void PartHighlight::restore(mxr::CCSMRendWidget* surface) {
    if(!active)return;
    active=false;
    // 模型树或其他活动面板已取得选择时，不覆盖其状态。
    if(readParts(surface)==last)mark(surface,last,saved);
}
}
