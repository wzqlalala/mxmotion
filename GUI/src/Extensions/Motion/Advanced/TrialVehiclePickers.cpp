#pragma execution_character_set("utf-8")
#include "TrialVehiclePickers.h"
#include "MotionPickClick.h"
#include "../MotionViewportPixels.h"
#include "TrialPropertyDock.h"
#include "MotionMeasurementPanels.h"
#include "mGeneralPickUp.h"
#include "mFoldSection.h"
#include "mGetSetTypeTemplate.h"
#include "mMechGlobalSignals.h"
#include <QToolButton>
#include "MotionViewportNavigation.h"
#include "mMotionPickerActivate.h"
#include <QComboBox>
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QToolTip>
#include "mxr/view/SelectionCaculator.h"
#include <QSignalBlocker>
#include <QTimer>

namespace MxMotionExt::Trial {
using namespace MechMainWindow;
namespace {
// 部分视口把第一次单击只用于激活窗口。等工作台处理完事件，仅在公共拾取器没有
// 收到结果时才用同一拾取计算器补读。多选器只追加这一击，不替换早先的选择。
class PickClick final:public QObject {
    QPointer<QWidget> owner;
    QPointer<mPickWidgetController> partPicker,edgePicker;
    QPointer<mPickWidgetController> controller;
    QPoint down;
    int sequence=0;
    const bool multiPart;
public:
    explicit PickClick(QWidget* w,mPickWidgetController* part=nullptr,mPickWidgetController* edge=nullptr,bool multi=false)
        :QObject(w),owner(w),partPicker(part),edgePicker(edge),multiPart(multi){
        qApp->installEventFilter(this);
        auto* dedicated=part?part:edge;
        if (multiPart) connect(part,&mPickWidgetController::dataChanged,this,[this] {
            ++sequence;controller=nullptr;
        });
        if(dedicated)connect(dedicated,&mPickWidgetController::pickActiveChanged,this,[this]{
            // 取消后立即重新激活时，上一轮点击的补读也必须失效。
            ++sequence;controller=nullptr;
        });
    }
    bool eventFilter(QObject* target,QEvent* e)override{
        if(edgePicker && !edgePicker->isPickActive())return false;
        if(multiPart && (!partPicker || !partPicker->isPickActive()))return false;
        if(partPicker && partPicker->isPickActive() &&
           (e->type()==QEvent::ShortcutOverride || e->type()==QEvent::KeyPress) &&
           static_cast<QKeyEvent*>(e)->key()==Qt::Key_Escape && !QApplication::activeModalWidget() &&
           !QApplication::activePopupWidget()){
            if(routeViewNavigation(target,e))return true;
            e->accept();
            if(e->type()==QEvent::KeyPress)partPicker->setPickActive(false);
            return true;
        }
        if((e->type()!=QEvent::MouseButtonPress && e->type()!=QEvent::MouseButtonRelease) ||
           !owner || !owner->isVisible() || QApplication::activeModalWidget() || QApplication::activePopupWidget())return false;
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* view=vm?vm->getPreRenderWidget():nullptr;
        if(!view || (target!=view && target!=view->getOsgWidget()))return false;
        // 右键旋转及中键组合先交给视图。仅真正的右键单击结束拾取。
        if(routeViewNavigation(target,e))return true;
        const auto* m=static_cast<QMouseEvent*>(e);
        if(partPicker && partPicker->isPickActive() && m->button()==Qt::RightButton &&
           e->type()==QEvent::MouseButtonPress)partPicker->setPickActive(false);
        if(m->button()!=Qt::LeftButton || m->modifiers() || m->buttons()&(Qt::MiddleButton|Qt::RightButton))return false;
        const QPoint pos=view->mapFromGlobal(m->globalPos());
        if(e->type()==QEvent::MouseButtonPress){
            ++sequence;controller=edgePicker?edgePicker:partPicker;down=pos;
            if(auto* p=qobject_cast<mPointPickerWidget*>(owner.data()))controller=p->pickController();
            if(auto* d=qobject_cast<mDirectionSelectorWidget*>(owner.data())){
                for(auto* c:{d->objectPickController(),d->startPickController(),d->endPickController()})
                    if(c && c->isPickActive()){controller=c;break;}
            }
            if(controller && (!controller->isPickActive() || (!multiPart && !controller->getAllData().pickedData.empty())))controller=nullptr;
            return false;
        }
        if(!controller || (pos-down).manhattanLength()>=QApplication::startDragDistance())return false;
        const auto token=++sequence;
        QPointer<mxr::CCSMRendWidget> surface(view);
        const auto active=controller;
        const auto filter=view->getPickFilter();
        QTimer::singleShot(45,this,[this,surface,pos,token,active,filter]{
            if(token!=sequence || active!=controller || !surface || !owner || !owner->isVisible() || !controller ||
               !controller->isPickActive() || (!multiPart && !controller->getAllData().pickedData.empty()))return;
            auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            if(!vm || vm->getPreRenderWidget()!=surface || surface->getPickFilter()!=filter)return;
            if(partPicker){
                const int part=placementPartAt(surface,pos);
                PickWidgetData data;
                if (multiPart) {
                    if (part<0) return;
                    data=controller->getAllData();
                    for (const auto& r:data.pickedData[MxFunctions::PickDataType::Part])
                        if (int(r.result_id)==part) return;
                }
                if(part>=0){
                    RenderPickResultData record{};
                    record.part_id=record.result_id=part;
                    data.pickedData[MxFunctions::PickDataType::Part].push_back(record);
                }
                if (multiPart) {
                    controller->replacePickedDataAndClearSets(data.pickedData);
                    return;
                }
                controller->displayData(data);
                emit controller->dataChanged();
                return;
            }
            auto* calc=surface->getSelectionCaculator();
            const auto camera=surface->getCameraController();
            if(!calc || !camera || !surface->rect().contains(pos))return;
            const auto pixel=MotionViewportPixels(surface,camera->getCameraState()).point(pos);
            using Filter=mxr::PickFilter;
            const auto type=surface->getPickFilter();
            if(type!=Filter::PickGeoFace && type!=Filter::PickGeoPoint && type!=Filter::PickGeoLine &&
               type!=Filter::PickGeoSmartPick && type!=Filter::PickGeoSolid)return;
            auto hits=[&]{
                QSignalBlocker quiet(calc);
                mxr::SelectionCaculator::CaculateExternArg args{type,mxr::PickMode::SoloPick,mxr::MultiplyPickMode::NoPick,0.f};
                calc->startPick({pixel},args);
                return calc->getGeoSelectInfo();
            }();
            using Id=mxr::SelectionInfoType;
            using Kind=MxFunctions::PickDataType;
            for(auto key:{Id::GeoPoint,Id::GeoEdge,Id::GeoFace,Id::GeoSolid}){
                if(edgePicker && key!=Id::GeoEdge)continue;
                const auto& set=hits[key];
                if(set.empty())continue;
                PickWidgetData data;RenderPickResultData record{};
                record.result_id=set.front().id;
                data.pickedData[key==Id::GeoPoint?Kind::GeoPoint:key==Id::GeoEdge?Kind::GeoEdge:
                    key==Id::GeoFace?Kind::GeoFace:Kind::GeoSolid].push_back(record);
                controller->displayData(data);
                emit controller->dataChanged();
                break;
            }
        });
        return false;
    }
};

// 组合框保存唯一的运动体编号，公共单选器只负责拾取，不持久化视口中的临时零件。
class BodyField final:public QWidget {
    QComboBox* combo;
    mPickWidgetController* picker;
    QPointer<MechPreData::mViewportModel> viewport;
    ModelData::mModelData* model;
    int previousFilter=-1;
    bool current()const{
        return viewport && viewport==MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel() &&
               model && model==viewport->getModelData();
    }
    void receive(){
        if(!picker->isPickActive())return;
        const auto& data=picker->getAllData().pickedData;
        const auto it=data.find(MxFunctions::PickDataType::Part);
        const int part=it!=data.end() && it->second.size()==1?it->second.front().result_id:-1;
        picker->setPickActive(false);
        if(!current() || !isVisible())return;
        int body=-1;
        if(part>=0){
            const auto doc=measurementDocument();
            for(auto i=doc.bodyPartBindings.cbegin();i!=doc.bodyPartBindings.cend();++i){
                if(!i.value().contains(part))continue;
                if(body>=0){body=-1;break;}
                body=i.key();
            }
            const auto row=doc.entity("bodies",body);
            if(row.isEmpty() || !row.value("enabled").toBool(true))body=-1;
        }
        const int index=body>=0?combo->findData(body):-1;
        if(index>=0)combo->setCurrentIndex(index);
        else QToolTip::showText(picker->widget()->mapToGlobal(picker->widget()->rect().bottomLeft()),
            "请选择仅绑定到一个可用运动体的零件。原选择已保留。",picker->widget());
    }
public:
    explicit BodyField(QComboBox* box):QWidget(box->parentWidget()),combo(box),
        picker(mGeneralPickUp::createOnePickWidget(CBNone,this)),
        viewport(MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()),
        model(viewport?viewport->getModelData():nullptr){
        auto* line=new QHBoxLayout(this);
        line->setContentsMargins(0,0,0,0);line->setSpacing(MxFunctions::UiMetrics::rowGap());
        PropertyDock::compact(combo);line->addWidget(combo,1);
        auto* view=picker->widget();
        view->setObjectName(combo->objectName()+"Pick");
        picker->setObjectName(view->objectName()+"Controller");
        view->setAccessibleName("拾取运动体");
        view->setFixedWidth(2*MxFunctions::UiMetrics::controlHeight());
        line->addWidget(view);
        picker->setPickWidgetVisible(true);
        picker->setSelectSetBtnVisible(false);
        picker->setKeepHighlightOnDeactivate(false);
        auto* manager=MechPreData::mViewportModelManager::getInstance();
        const auto updateEnabled=[this,view]{view->setEnabled(current() && viewport->getPreRenderWidget());};
        updateEnabled();
        connect(manager,&MechPreData::mViewportModelManager::currentViewportChanged,this,updateEnabled);
        picker->setAllowedTypes([this,manager]{
            // 单选器会在发出激活信号之前改动工具栏，需在过滤条件生效前记住原模式。
            auto* previous=manager->getCurrentViewportPrivate();
            previousFilter=previous?previous->_pickFilter:-1;
            return QSet<MxFunctions::PickDataType>{MxFunctions::PickDataType::Part};
        });
        const QString hint="在视口单击轮毂零件，选择其所属运动体。按 Esc 取消拾取。";
        picker->setDefultTip("拾取");view->setRoundTooltipText(hint);
        new PickClick(view,picker);
        connect(picker,&mPickWidgetController::pickActiveChanged,this,[this,hint](bool active){
            picker->setDefultTip(active?"点选":"拾取");picker->widget()->setRoundTooltipText(hint);
            if(active){
                QToolTip::hideText();
                MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
            }else{
                picker->displayData(PickWidgetData{});
                picker->setAllPickTypesDisabled(false);
                if(current() && previousFilter>=0 && previousFilter<9)
                    MechCommon::mMechGlobalSignals::getInstance()->activePickSig(previousFilter);
                previousFilter=-1;
            }
        });
        connect(picker,&mPickWidgetController::dataChanged,this,&BodyField::receive);
        connect(combo,qOverload<int>(&QComboBox::activated),this,[this]{picker->setPickActive(false);});
        connect(MechCommon::mMechGlobalSignals::getInstance(),&MechCommon::mMechGlobalSignals::viewportModelAboutToChange,
                this,[this]{picker->setPickActive(false);});
    }
    void hideEvent(QHideEvent* e)override{
        picker->setPickActive(false);
        QWidget::hideEvent(e);
    }
};
class Section final:public QObject,public MxPluginSdk::IMxFoldSectionHandle {
    FoldSection* group;
public:
    explicit Section(FoldSection* g):QObject(g),group(g){}
    QWidget* widget()const override{return group;}
    void addRow(QWidget* w)override{group->addRow(w);}
    void addRow(const QString& name,QWidget* w)override{
        const auto text=name.endsWith(':')?name:name+":";
        if(auto* combo=qobject_cast<QComboBox*>(w);combo && combo->property("mxMotionBodyPicker").toBool())
            w=new BodyField(combo);
        group->addRow(text,w);
    }
    void setRowVisible(QWidget* w,bool visible)override{
        if(w && w->property("mxMotionBodyPicker").toBool())w=w->parentWidget();
        group->setRowVisible(w,visible);
    }
    void setExpanded(bool on)override{group->setExpanded(on);}
    void refreshLayout()override{group->refreshLayout();}
};
class Point final:public QObject,public MxPluginSdk::IMxPointPickerHandle {
    mPointPickerWidget* input;
    bool center=true,firstWheelPick=false;
public:
    Point(mPointPickerWidget* p,bool wheel):QObject(p),input(p),firstWheelPick(wheel){
        input->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        // 初次选轮心优先选面，避免继承此前的网格节点或整件过滤器。后续切换遵循用户的工具栏选择。
        connect(input,&mPointPickerWidget::pickControllerActivated,this,[this]{
            if(firstWheelPick){
                firstWheelPick=false;
                MechCommon::mMechGlobalSignals::getInstance()->activePickSig(3);
            }
        });
        // 空选择时禁止“应用”覆盖原坐标。有效原点 (0,0,0) 仍可提交。
        for(auto* apply:input->findChildren<QToolButton*>())if(apply->text()=="应用"){
            apply->setEnabled(false);
            apply->setToolTip("将当前拾取结果写入坐标。");
            connect(input->pickController(),&mPickWidgetController::dataChanged,this,[this,apply]{
                const auto& picks=input->pickController()->getAllData().pickedData;
                bool hasData=false;
                for(const auto& pair:picks)if(!pair.second.empty()){hasData=true;break;}
                apply->setEnabled(hasData);
            });
        }
        installMotionOriginPickerCalculator(input,[this]{
            return center?MotionOriginPickMode::ArcOrAxisCenter:MotionOriginPickMode::GeometricCenter;
        });
    }
    QWidget* widget()const override{return input;}
    QVector3D coordinate()const override{return input->coordinate();}
    void setCoordinate(const QVector3D& v,bool emitSignal)override{
        if(emitSignal)input->setCoordinate(v);
        else {QSignalBlocker block(input);input->setCoordinate(v);}
    }
    void setSnapArcOrAxisCenter(bool on)override{center=on;}
    void activatePick()override{input->pickController()->setPickActive(true);}
    void deactivatePick()override{input->pickController()->setPickActive(false);input->clearAllHighlight();}
    void setWidgetEnabled(bool on)override{input->setEnabled(on);}
    void onCoordinateChanged(std::function<void(const QVector3D&)> f)override{
        connect(input,&mPointPickerWidget::coordinateChanged,this,[this,f]{f(coordinate());});
    }
};
class Direction final:public QObject,public MxPluginSdk::IMxDirectionPickerHandle {
    mDirectionSelectorWidget* input;
public:
    explicit Direction(mDirectionSelectorWidget* s):QObject(s),input(s){
        installMotionDirectionPickerCalculator(input);
        input->setDirectionMode(mDirectionSelectorWidget::DirectInput);
        connect(input,&mDirectionSelectorWidget::layoutRefreshRequested,this,[this]{
            for(auto* p=input->parentWidget();p;p=p->parentWidget())if(auto* group=qobject_cast<FoldSection*>(p)){
                group->refreshLayout();break;
            }
        });
    }
    QWidget* widget()const override{return input;}
    QVector3D direction()const override{return input->getDirection().value<QVector3D>();}
    void setDirection(const QVector3D& dir)override{
        using DirectionWidget=mDirectionSelectorWidget;
        // 输入与拾取保留原向量。标准轴直接反显对应选项，避免让用户重输三项分量。
        input->setReversed(false);
        for(int i=0;i<3;++i){
            QVector3D axis;axis[i]=dir[i]<0.f?-1.f:1.f;
            if(dir!=axis)continue;
            input->setDirectionMode(i==0?DirectionWidget::XAxis:i==1?DirectionWidget::YAxis:DirectionWidget::ZAxis);
            input->setReversed(dir[i]<0.f);
            return;
        }
        input->setDirectionMode(DirectionWidget::DirectInput);
        input->setDirection(dir);
    }
    void activateObjectPick()override{input->setDirectionMode(mDirectionSelectorWidget::SelectObject);}
    void setWidgetEnabled(bool on)override{input->setEnabled(on);}
    void onDirectionChanged(std::function<void(const QVector3D&)> f)override{
        connect(input,&mDirectionSelectorWidget::directionChanged,this,[this,f]{f(direction());});
    }
};
}
void assistPartsPick(mPickWidgetController* picker){
    if (picker && picker->widget()) new PickClick(picker->widget(),picker,nullptr,true);
}
void assistEdgePick(mPickWidgetController* picker){
    if (picker && picker->widget()) new PickClick(picker->widget(),nullptr,picker);
}
void assistPointPick(mPointPickerWidget* widget){if(widget)new PickClick(widget);}
void assistDirectionPick(mDirectionSelectorWidget* widget){if(widget)new PickClick(widget);}
MxPluginSdk::IMxFoldSectionHandle* VehiclePickers::section(const QString& title,QWidget* p,bool open){
    return new Section(new FoldSection(title,p,QColor(),open));
}
MxPluginSdk::IMxPointPickerHandle* VehiclePickers::point(const QString& label,QWidget* p){
    auto* picker=new mPointPickerWidget(label,"模型拾取",p);
    picker->setToolTip(label.contains("轮心")?"选择轮毂圆边或圆柱面提取轴心。坐标以初始装配为准，单位 mm。":
        "选择几何点、圆边或面确定道面原点。坐标以初始装配为准，单位 mm。");
    assistPointPick(picker);
    return new Point(picker,label.contains("轮心"));
}
MxPluginSdk::IMxDirectionPickerHandle* VehiclePickers::direction(const QString& label,QWidget* p){
    auto* input=new mDirectionSelectorWidget(label,false,QString(),false,QString(),false,p);
    QString hint;
    if(label.contains("自转"))hint="沿轮轴选取圆柱面、圆边或直边。正转按右手定则。";
    else if(label.contains("转向"))hint="指定转向参考轴。应与自转轴不平行。";
    else if(label.contains("法向"))hint="指向车轮所在的一侧。可拾取支承平面，再按需要反向。";
    else hint="沿道面行驶方向取轴。求解时投影到基准面。";
    input->setToolTip(hint+" 也可选坐标轴、指定两点或输入分量。");
    assistDirectionPick(input);
    return new Direction(input);
}
void VehiclePickers::endPicking(QWidget* root){
    for(auto* c:root->findChildren<mPickWidgetController*>("mxWheelHubPickController"))c->setPickActive(false);
    for(auto* p:root->findChildren<mPointPickerWidget*>()){
        if(auto* controller=p->pickController()){controller->setPickActive(false);p->clearAllHighlight();}
    }
    for(auto* s:root->findChildren<mDirectionSelectorWidget*>()){
        for(auto* c:{s->startPickController(),s->endPickController(),s->objectPickController()})
            if(c){c->setPickActive(false);c->clearAllHighlight();}
    }
}
}
