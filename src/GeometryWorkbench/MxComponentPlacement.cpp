#include "MxComponentPlacement.h"
#include "GeometryWorkbench/MxGeometryWorkbench.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxParamWidgets.h"
#include "UiPalette.h"

#include <QSet>
#include <QTimer>
#include <QQuaternion>
#include <QSignalBlocker>
#include <cmath>

namespace MxUi {
namespace {
using MxFunctions::mCalcLineEdit;
using Positions=MxGeo::AssemblyPositionSnapshot;
using Targets=QMap<uint32_t,QMatrix4x4>;
using Doc=MxGeo::MxAssemblyDocument;
using Kind=MxGeo::AssemblyMateKind;

QString label(const Doc& doc,uint32_t id) {
    const auto* node=doc.node(id);
    return node?node->name:QString("已删除");
}

bool samePose(const QMatrix4x4& a,const QMatrix4x4& b) {
    for(int i=0;i<3;++i)for(int j=0;j<4;++j)
        if(std::abs(a(i,j)-b(i,j))>(j==3?1.e-4f:1.e-6f))return false;
    return true;
}

// 输入以世界坐标表达，快照存储相对父级位姿。全部配合在同一候选上求解。
// 数值定位要求严格达到目标。单件拖动允许投影到可行构型，整组始终保留相对位置。
bool evaluate(Doc& doc,const Targets& targets,Positions& result,QString& issue,int& followers,bool drag=false) {
    followers=0;
    result=doc.capturePositions();
    bool moved=false;
    QSet<uint32_t> driven;
    bool single=targets.size()==1;
    for(auto it=targets.cbegin();it!=targets.cend();++it) {
        const auto* n=doc.node(it.key());
        if(!n || n->nodeId==doc.rootNodeId()) {issue="目标零件已失效，请重新选择。";return false;}
        if(n->isSubAssembly) {
            single=false;
            for(const auto id:doc.collectSubtreeNodeIds(n->nodeId)) {
                const auto* leaf=doc.node(id);
                if(leaf && !leaf->isSubAssembly) driven.insert(id);
            }
        } else driven.insert(it.key());
        for(auto* p=n;p;p=p->parentNodeId?doc.node(p->parentNodeId):nullptr)
            for(const auto& mate:result.mates)
                if(!mate.suppressed && mate.kind==Kind::FixComponent && mate.movingNodeId==p->nodeId) {
                    issue=label(doc,p->nodeId)+" 已固定，请先解除固定。";return false;
                }
        for(int r=0;r<4;++r)for(int c=0;c<4;++c)
            if(!std::isfinite(it.value()(r,c))) {issue="位置超出可计算范围。";return false;}
        if(!samePose(n->worldTransform,it.value()))moved=true;
        const auto* parent=n->parentNodeId?doc.node(n->parentNodeId):nullptr;
        bool ok=true;
        auto inv=parent?parent->worldTransform.inverted(&ok):QMatrix4x4{};
        if(!ok){issue="无法换算上层装配的局部位置。";return false;}
        result.localPoses[it.key()]=inv*it.value();
    }
    if(!moved){issue.clear();return false;}
    if(result.mates.empty())return true;
    for(const auto& mate:result.mates)
        if(!mate.suppressed && mate.kind==Kind::FixComponent && driven.contains(mate.movingNodeId)) {
            issue=label(doc,mate.movingNodeId)+" 已固定，不能移动所在子装配。";return false;
        }
    // 预览只交换位置快照，不按鼠标移动频率复制离散几何。
    struct Restore {
        Doc& model;
        Positions initial;
        ~Restore() { model.restorePositions(initial); }
    } guard{doc,doc.capturePositions()};
    QMap<uint32_t,QMatrix4x4> original,expected;
    for(const auto& n:doc.nodes())if(!n.isSubAssembly)original[n.nodeId]=n.worldTransform;
    doc.restorePositions(result);
    std::vector<uint32_t> ids(driven.cbegin(),driven.cend());
    std::sort(ids.begin(),ids.end());
    for(auto id:ids)expected[id]=doc.node(id)->worldTransform;
    const bool project=drag && single;
    if(!doc.solveDrivenMates(ids,project,&issue)) {
        if(!issue.contains("配合"))issue.prepend("配合限制了移动。");
        return false;
    }
    if(!project)for(auto id:ids) {
        if(!samePose(doc.node(id)->worldTransform,expected[id])) {
            issue=label(doc,id)+" 的目标位置与现有配合不一致。";
            return false;
        }
    }
    if(project && samePose(doc.node(ids.front())->worldTransform,original[ids.front()])) {
        issue="配合限制了这个方向，请沿剩余自由度移动。";return false;
    }
    for(const auto& node:doc.nodes())
        if(!node.isSubAssembly && !driven.contains(node.nodeId) &&
           !samePose(original[node.nodeId],node.worldTransform))++followers;
    result=doc.capturePositions();
    return true;
}

void commit(MxMainWindow* window,const Positions& before,const Positions& after,const QString& title) {
    auto restore=[window](const Positions& state){
        window->assemblyDocument().restorePositions(state);
        if(window->transformGizmo().isEnabled())window->geometryWorkbench()->syncTransformGizmoToSelection();
        window->refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
    };
    window->undoStack().push(title,[=]{restore(after);},[=]{restore(before);});
}

QString coordinates(const QVector3D& v) {
    auto f=[](float x){return QString::number(std::abs(x)<1.e-5?0.:x,'g',6);};
    return QString("%1, %2, %3 mm").arg(f(v.x()),f(v.y()),f(v.z()));
}
}

QString previewGizmoPlacement(MxMainWindow* window,uint32_t id,const QMatrix4x4& target) {
    auto& doc=window->assemblyDocument();
    Positions after;
    int count=0;
    QString issue;
    if(!evaluate(doc,{{id,target}},after,issue,count,true))return issue;
    doc.restorePositions(after);
    if(doc.assemblyMates().empty())return {};
    const QVector3D p=doc.node(id)->worldTransform.column(3).toVector3D();
    return QString("沿约束拖动  %1").arg(coordinates(p))+(count?QString("，%1 个零件随动").arg(count):QString());
}

QString commitGizmoPlacement(MxMainWindow* window,uint32_t id,const QMatrix4x4& start,const QMatrix4x4& final) {
    auto& doc=window->assemblyDocument();
    if(!doc.node(id))return "已取消移动，零件不存在。";
    doc.setNodeWorldTransform(id,start);
    if(samePose(start,final))return {};
    Positions after;
    int count=0;
    QString issue;
    if(!evaluate(doc,{{id,final}},after,issue,count,true)) {
        window->geometryWorkbench()->syncTransformGizmoToSelection();
        window->refreshPropertyAndSemanticPanels();
        return issue;
    }
    const QString title="移动 "+label(doc,id);
    commit(window,doc.capturePositions(),after,title);
    return title+(count?QString("，另有 %1 个零件随动。").arg(count):"  ")+doc.assemblyFreedom(id);
}

void openComponentPlacement(MxMainWindow* window) {
    if(!window)return;
    window->unEditInfoWindow();
    auto& doc=window->assemblyDocument();
    if(window->transformGizmo().isEnabled())window->geometryWorkbench()->setTransformGizmoEnabled(false);
    auto* panel=new MxActionPanelFrame("精确移动",true);
    panel->setObjectName("mxComponentPlacement");
    auto* group=new MechMainWindow::FoldSection("移动对象",panel);
    auto* pick=new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly,true,false,false,group);
    pick->setObjectName("mxMoveParts");pick->bindSceneSelection(&window->sceneSelection());
    pick->setPromptText("选择零件");
    pick->setToolTip("可多选，所选零件的相对位置保持不变。");
    group->addRow(pick);
    auto* names=new QLabel(group);
    names->setObjectName("mxMoveNames");names->setTextFormat(Qt::PlainText);
    group->addRow(names);
    auto* frame=new QComboBox(group);
    frame->setObjectName("mxMoveFrame");
    frame->addItem("世界坐标",0);
    frame->addItem("首件局部坐标",-1);
    frame->addItem("指定轴向",-2);
    for(const auto& d:doc.datums())if(d.kind==MxGeo::DatumKind::Csys)frame->addItem(d.name,int(d.datumId));
    group->addRow("方向参考",frame);
    auto* direction=new MxDirectionPickerWidget("Z 轴方向",false,"","",group);
    direction->setObjectName("mxMoveAxis");
    direction->setDirectionVectorMode({0,0,1});
    group->addRow(direction);group->setRowVisible(direction,false);
    panel->addSection(group);

    auto* shifts=new MechMainWindow::FoldSection("平移",panel);
    auto* rotations=new MechMainWindow::FoldSection("旋转",panel);
    QVector<mCalcLineEdit*> values;
    for(int i=0;i<6;++i) {
        const bool rot=i>=3;
        auto* sec=rot?rotations:shifts;
        auto* edit=new mCalcLineEdit("0",sec);
        const QString axis=QString("XYZ").mid(i%3,1);
        edit->setUnit(rot?"°":"mm");
        edit->setObjectName("mxMove"+QString(rot?"R":"D")+axis);
        edit->setToolTip(rot?"正角按右手定则。可输入 0.25 rad。":"可直接输入 1.5 cm 或 0.02 m。");
        values.append(edit);
        sec->addRow(rot?"绕 "+axis:axis,edit);
    }
    panel->addSection(shifts);
    auto* centerMode=new QComboBox(rotations);centerMode->setObjectName("mxMoveCenterMode");
    centerMode->addItems({"选择集中心","参考系原点","指定点"});
    rotations->addRow("旋转中心",centerMode);
    auto* pivot=new MxPointPickerWidget("指定中心 / mm","拾取中心",rotations);
    pivot->setSnapCenterDefault(true);
    pivot->setObjectName("mxMoveCenter");
    rotations->addRow(pivot);
    rotations->setRowVisible(pivot,false);
    auto* live=new QCheckBox("预览位置",rotations);live->setChecked(true);live->setObjectName("mxMovePreview");
    rotations->addRow(live);
    auto* reset=new QPushButton("恢复原位",rotations);
    reset->setObjectName("mxMoveReset");
    rotations->addRow(reset);
    panel->addSection(rotations);
    auto* summary=new MechMainWindow::FoldSection("位置检查",panel);
    auto* hint=new QLabel(summary);hint->setObjectName("mxMoveStatus");hint->setTextFormat(Qt::PlainText);
    hint->setWordWrap(true);hint->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    summary->addRow(hint);panel->addSection(summary);
    struct State {
        Positions before,after;
        bool live=false,accept=false;
        uint64_t shownRevision=0;
        QString label;
    };
    auto state=std::make_shared<State>();
    auto restore=[=]{
        if(!state->live)return;
        auto& model=window->assemblyDocument();
        state->live=false;
        if(state->shownRevision==model.revision())model.restorePositions(state->before);
        MxRender::MxBgfxContext::instance().requestFrame();
    };
    auto* timer=new QTimer(panel);timer->setSingleShot(true);timer->setInterval(100);
    auto refresh=[=]{
        timer->stop();restore();
        auto& model=window->assemblyDocument();
        auto tell=[=](QString text,bool problem=false){
            summary->setVisible(!text.isEmpty());
            hint->setText(text);hint->setToolTip(text);
            hint->setStyleSheet("color:"+(problem?MxFunctions::UiPalette::errorHex():MxFunctions::UiPalette::textHex()));
            const int w=std::max(160,hint->width());
            const int needed=hint->fontMetrics().boundingRect({0,0,w-4,3000},Qt::TextWordWrap,text).height();
            hint->setFixedHeight(std::max(44,needed+10));
            summary->refreshLayout();
        };
        panel->okButton()->setEnabled(false);panel->applyButton()->setEnabled(false);state->accept=false;
        state->before=model.capturePositions();
        QVector<uint32_t> ids;
        QStringList selected;
        QVector3D center;
        for(const auto& hit:pick->hits()) {
            const auto* n=model.node(hit.instanceNodeId);
            if(!n || n->isSubAssembly || n->protoId!=hit.protoId || ids.contains(n->nodeId))continue;
            ids<<n->nodeId;selected<<label(model,n->nodeId);
            const auto& props=model.prototype(n->protoId)->unitDensityMass;
            center+=n->worldTransform.map(props.centroidMm);
        }
        names->setText(selected.size()>1?QString("%1 个零件    首件 %2").arg(selected.size()).arg(selected.first()):selected.value(0));
        names->setToolTip(selected.join("\n"));
        names->setWordWrap(true);
        names->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        names->setFixedHeight(std::max(23,names->fontMetrics().boundingRect(
            {0,0,std::max(164,names->width())-4,2000},Qt::TextWordWrap,names->text()).height()+6));
        group->setRowVisible(names,selected.size()>1);group->refreshLayout();
        if(ids.empty())return tell({});
        if(window->workspaceSession().currentExplosionFactor()>1.e-6f)return tell("先收拢爆炸视图，再调整装配位置。",true);
        center/=float(ids.size());
        const int which=frame->currentData().toInt();
        QMatrix4x4 axes;
        QVector3D origin;
        if(which==-2) {
            const auto z=direction->direction();
            if(!std::isfinite(z.lengthSquared()) || z.lengthSquared()<1.e-8f)return tell("请指定非零方向。",true);
            axes.rotate(QQuaternion::rotationTo(QVector3D(0,0,1),z.normalized()));
            origin=center;
        } else if(which==-1) {
            const auto m=model.node(ids.first())->worldTransform;
            origin=m.map(QVector3D());
            for(int k=0;k<3;++k)axes.setColumn(k,QVector4D(m.column(k).toVector3D().normalized(),0));
        } else if(which>0) {
            bool found=false;
            for(const auto& d:model.datums())if(int(d.datumId)==which) {
                axes.setColumn(0,QVector4D(d.xAxis.normalized(),0));
                axes.setColumn(1,QVector4D(d.yAxis.normalized(),0));
                axes.setColumn(2,QVector4D(d.normalOrAxis.normalized(),0));
                origin=d.originWorld;found=true;break;
            }
            if(!found)return tell("所选参考坐标系已删除。",true);
        }
        for(int i=0;i<6;++i)if(!values[i]->isValid())
            return tell(i<3?"请检查平移距离。可输入 12 mm 或 1.2 cm。":"请检查旋转角度。可输入 30° 或 0.5 rad。",true);
        QVector3D shift=axes.mapVector({float(values[0]->value()),float(values[1]->value()),float(values[2]->value())});
        const auto point=centerMode->currentIndex()==2?pivot->coordinate():centerMode->currentIndex()==1?origin:center;
        QMatrix4x4 delta;delta.translate(point+shift);
        for(int i=2;i>=0;--i)delta.rotate(float(values[i+3]->value()),axes.column(i).toVector3D());
        delta.translate(-point);
        Targets targets;
        for(auto id:ids)targets[id]=delta*model.node(id)->worldTransform;
        int followers=0;QString problem;
        if(!evaluate(model,targets,state->after,problem,followers)) {
            if(!problem.isEmpty())return tell(problem,true);
            return tell("中心  "+coordinates(center)+"\n"+(ids.size()==1?model.assemblyFreedom(ids.front()):QString("成组移动，保持相对位置。")));
        }
        if(live->isChecked()) {
            model.restorePositions(state->after);state->shownRevision=model.revision();state->live=true;
            MxRender::MxBgfxContext::instance().requestFrame();
        }
        state->label="移动 "+(ids.size()==1?selected.first():QString("%1 个零件").arg(ids.size()));
        QString message="原中心  "+coordinates(center)+"\n新中心  "+coordinates(delta.map(center));
        if(followers)message+=QString("\n另有 %1 个零件随配合移动。").arg(followers);
        tell(message);
        state->accept=true;panel->okButton()->setEnabled(true);panel->applyButton()->setEnabled(true);
    };
    QObject::connect(timer,&QTimer::timeout,panel,refresh);
    for(auto* value:values) {
        QObject::connect(value,&QLineEdit::textChanged,panel,[=]{timer->start();});
        QObject::connect(value,&QLineEdit::editingFinished,panel,refresh);
    }
    auto resetValues=[=] {
        for(auto* value:values){QSignalBlocker block(value);value->setValue(0.);}
        refresh();
    };
    QObject::connect(reset,&QPushButton::clicked,panel,resetValues);
    QObject::connect(live,&QCheckBox::toggled,panel,refresh);
    QObject::connect(frame,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=] {
        const bool custom=frame->currentData().toInt()==-2;
        group->setRowVisible(direction,custom);
        if(!custom)MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(direction);
        group->refreshLayout();refresh();
    });
    QObject::connect(direction,&MxDirectionPickerWidget::directionChanged,panel,refresh);
    QObject::connect(centerMode,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=](int index){
        rotations->setRowVisible(pivot,index==2);
        if(index!=2)pivot->deactivatePick();
        rotations->refreshLayout();refresh();
    });
    QObject::connect(pivot,&MxPointPickerWidget::pickerActivated,panel,restore);
    QObject::connect(pivot,&MxPointPickerWidget::coordinateChanged,panel,refresh);
    QObject::connect(pick,&MxTopoPickRowWidget::hitsChanged,panel,refresh);
    panel->setTeardownCallback([=] {
        timer->stop();restore();
        MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(direction);
        pick->deactivatePick();pivot->deactivatePick();
    });
    panel->setCommitCallbacks([=](bool closing) {
        refresh();
        if(!state->accept)return false;
        restore();
        commit(window,state->before,state->after,state->label);
        window->appendLog(state->label);
        if(!closing) resetValues();
        return true;
    });
    auto hits=window->sceneSelection().selectedHits;
    if(hits.empty()) {
        const auto id=window->workspaceSession().selectedTreeNodeId();
        const auto* node=doc.node(id);
        if(node && id!=doc.rootNodeId())
            for(auto part:doc.collectSubtreeNodeIds(id)) {
                const auto* n=doc.node(part);
                if(!n || n->isSubAssembly || !n->protoId)continue;
                MxGeo::SmartPickHit hit;hit.instanceNodeId=part;hit.protoId=n->protoId;
                hit.topoKind=MxGeo::TopoKind::Part;hit.subShapeIndex=1;hits.push_back(hit);
            }
    }
    if(!hits.empty())pick->setHits(hits,&doc,false);
    window->setMainWidget(panel);
    window->activatePanelDock();refresh();
    if(hits.empty())pick->activatePick();
}
} // namespace MxUi
