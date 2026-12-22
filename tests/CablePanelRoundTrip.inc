// 在 CableNextSmokeRunner.cpp 的 namespace MxTests 之前包含。
// 复用第 4 项创建的装配体和实体 ID。只向测试进程中的控件派发事件。
#pragma once
#include "MotionCore/Engine/NativeCableDefaults.h"
#include "MotionCore/Engine/NativeWinchCurve.h"
#include "mFoldSection.h"
#include "UiShell/MxParamWidgets.h"
#include <QCheckBox>
#include <QComboBox>
#include <QEventLoop>
#include <QFocusEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <functional>

namespace MxTests {
namespace CablePanelChecks {
using Object = QJsonObject;
using Array = QJsonArray;
using Document = MotionOcc::NativeMotionDocument;
using Bridge = MxMotionCore::MxNextMotionBridge;

inline void ensure(bool ok, const QString& reason)
{
    if (!ok) throw reason;
}

inline Object xyz(double x,double y,double z)
{
    return {{"x",x},{"y",y},{"z",z}};
}

// 比较全部字段，包括未知字段、原本缺失的可选值以及每一行的挂载信息。
inline void same(const Object& actual,const Object& expected,const QString& step)
{
    if (actual==expected) return;
    auto keys=expected.keys()+actual.keys();
    keys.removeDuplicates();
    for (const auto& key:keys) {
        if (actual.value(key)==expected.value(key)) continue;
        const auto values=QJsonDocument(Array{expected.value(key),actual.value(key)}).toJson(QJsonDocument::Compact);
        throw step+" / "+key+" [预期,实际] "+QString::fromUtf8(values).left(1200);
    }
    throw step+" / 实体不一致";
}

inline void settle()
{
    for (int i=0;i<3;++i) QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

struct Probe
{
    MxUi::MxMainWindow& window;
    const Document& base;
    const int id;
    const bool flexible;
    const QString kind, prefix;
    QPointer<QWidget> frame;
    QPointer<QScrollArea> area;

    Probe(MxUi::MxMainWindow& w,const Document& d,int key,bool flex)
        : window(w),base(d),id(key),flexible(flex),
          kind(flex?"flexibleCables":"pulleyCables"),prefix(flex?"mxCable_":"native_") {}

    Object read() const {return window.motionWorkbench()->motionDocument().entity(kind,id);}
    void check(const Object& expected,const QString& step) const {same(read(),expected,step);}
    void close() {
        window.unEditInfoWindow();
        settle();
        frame=nullptr;
        area=nullptr;
    }
    void open(const Object& expected) {
        auto* wb=window.motionWorkbench();
        if (flexible) wb->openFlexibleCableEditorPanel(id);
        else wb->openPulleyCableEditorPanel(id);
        settle();
        frame=window.mainWidget();
        ensure(frame && frame->objectName()==(flexible?"mMotionFlexibleCablePanel":"mMotionPulleyCablePanel"),
               kind+" / 参数面板未打开");
        ensure(frame->minimumWidth()<=250 && frame->maximumWidth()>=250,kind+" / 宽度约束不允许 250 px");
        frame->setFixedWidth(250);
        for (auto* fold:frame->findChildren<MechMainWindow::FoldWidget*>()) fold->setExpanded(true);
        settle();
        area=frame->findChild<QScrollArea*>();
        ensure(frame->width()==250 && area && area->widget() && area->viewport()->width()>0,
               kind+" / 250 px 布局未就绪");
        auto* bar=frame->findChild<QWidget*>("mxActionPanelCommitBar");
        ensure(!bar || !bar->isVisibleTo(frame),kind+" / 出现确认栏");
        check(expected,"打开面板不能更改实体");
    }
    void start(const Object& expected) {
        close();
        ensure(id>=0 && !base.entity(kind,id).isEmpty(),kind+" / 第 4 项未生成实体");
        auto doc=base;
        // 第 4 项仅供几何预览，另两条索可能引用同一端体，不能用来判定本面板的存盘。
        Bridge::setCollection(doc,"tensionCables",{});
        Bridge::setCollection(doc,flexible?"pulleyCables":"flexibleCables",{});
        ensure(Bridge::upsertEntity(doc,kind,expected)==id,kind+" / 无法准备数据");
        window.motionWorkbench()->applyMotionDocumentDirect(doc);
        open(expected);
    }
    // 与产品一致地写入并读取 .motion.json，重新接回当前装配的几何绑定。
    void reopen(const Object& expected) {
        close();
        check(expected,"关闭后");
        QTemporaryDir temp;
        ensure(temp.isValid(),"无法建立测试临时目录");
        auto* wb=window.motionWorkbench();
        const auto current=wb->motionDocument();
        Document loaded;
        QString reason;
        const auto file=temp.filePath("roundtrip.motion.json");
        if (!MotionOcc::writeNativeMotionDocument(file,current,reason)) throw "保存失败 "+reason;
        if (!MotionOcc::readNativeMotionDocument(file,loaded,reason)) throw "读取失败 "+reason;
        same(loaded.entity(kind,id),expected,"文件往返");
        auto rebound=current;
        rebound.root=loaded.root;
        wb->applyMotionDocumentDirect(rebound);
        open(expected);
    }
    QWidget* field(const QString& key,bool visible=true) const {
        const auto name=prefix+key;
        ensure(frame && area && window.mainWidget()==frame.data(),name+" / 面板已失效");
        auto* w=frame->findChild<QWidget*>(name);
        ensure(w && w->isVisibleTo(frame)==visible,name+(visible?" / 未显示":" / 应当隐藏"));
        if (visible) {
            ensure(area->widget()->isAncestorOf(w),name+" / 未放入滚动容器");
            const int x=w->mapTo(area->viewport(),QPoint()).x();
            const int maxW=area->viewport()->width();
            ensure(w->width()>5 && w->height()>0 && x>=0 && x+w->width()<=maxW,
                   QString("%1 / 横向越界或宽度不足 x=%2 w=%3 h=%4 可用=%5")
                        .arg(name).arg(x).arg(w->width()).arg(w->height()).arg(maxW));
        }
        return w;
    }
    template<class T> T* control(const QString& key) const {
        auto* w=qobject_cast<T*>(field(key));
        ensure(w && w->isEnabled(),prefix+key+" / 控件类型或启用状态错误");
        return w;
    }
    QComboBox* box(const QString& key) const {return control<QComboBox>(key);}
    void choose(const QString& key,const QVariant& value) const {
        auto* combo=box(key);
        const int i=combo->findData(value);
        ensure(i>=0 && combo->model()->flags(combo->model()->index(i,0)).testFlag(Qt::ItemIsEnabled),
               prefix+key+" / 无有效选项 "+value.toString());
        combo->setCurrentIndex(i);
        settle();
        ensure(box(key)->currentData()==value,prefix+key+" / 未切换到 "+value.toString());
    }
    void click(const QString& key) const {
        control<QPushButton>(key)->click();
        settle();
    }
    void edit(const QString& key,const QString& text) const {
        auto* w=field(key);
        auto* line=qobject_cast<QLineEdit*>(w);
        if (!line) line=w->findChild<QLineEdit*>();
        ensure(line && line->isEnabled() && !line->isReadOnly() && line->isVisibleTo(frame),
               prefix+key+" / 缺少可编辑输入框");
        line->selectAll();
        line->insert(text);
        ensure(line->isModified(),prefix+key+" / 未接受输入 "+text);
        QFocusEvent finish(QEvent::FocusOut,Qt::TabFocusReason);
        QCoreApplication::sendEvent(line,&finish);
        settle();
    }
    void reverse(const QString& key) const {
        for (auto* b:field(key)->findChildren<QToolButton*>())
            if (b->isCheckable() && b->isVisibleTo(frame) && b->toolTip()=="反向") {
                b->click();settle();return;
            }
        throw prefix+key+" / 缺少反向按钮";
    }
    QString label(const QString& key) const {return control<QLabel>(key)->text();}
};

inline int mountId(const Document& doc)
{
    int fallback=-1;
    for (const auto& item:doc.collection("bodies")) {
        const auto b=item.toObject();
        const int id=b.value("id").toInt(-1);
        if (id<0) continue;
        fallback=id;
        if (!b.value("isFixed").toBool()) return id;
    }
    ensure(fallback>=0,"缺少安装体");
    return fallback;
}

inline Object source(Probe& p,int bid)
{
    auto o=p.base.entity(p.kind,p.id);
    o["bodyIId"]=bid;
    o["bodyJId"]=-1;
    o["fixtureExtra"]=Object{{"unitTag","mm"},{"opaque",Array{"a",9.123456789123,true}}};
    return o;
}

inline void flexPath(Probe& p,int bid)
{
    auto row=source(p,bid);
    row["localI"]=xyz(.123456789123,2.34567891234,3.456789123456);
    row["localJ"]=xyz(120.125678901234,-2.567891234,5.4567890123);
    row["endConditionI"]="Pinned";
    row["endConditionJ"]="Clamped";
    row["rayleighBeta"]=.00456789123456;
    row["contactEnabled"]=false;
    row["contactBodyIds"]=Array{bid};
    auto b=xyz(55.0987654321,12.123456789123,8.345678912345);
    b["probe"]="保留点内未知字段";
    Object first{{"bodyId",bid},{"clampMode","Clamped"},{"point",xyz(25.123456789,1.2345678912,4.987654321)},{"tag","A"}};
    Object middle{{"bodyId",-1},{"clampMode","Pinned"},{"point",b},{"tag","B"}};
    Object last{{"bodyId",bid},{"clampMode","Free"},{"point",xyz(94.056789123,4.1234567891,2.3456789123)},{"tag","C"}};
    row["waypoints"]=Array{first,middle,last};
    p.start(row);
    for (auto key:{"localI","localJ","bodyIIdCombo","bodyJIdCombo","point","bodyIdCombo","pickEdge","up","down","insert","erase"})
        p.field(key);
    p.field("archDirection",false);
    p.field("contactBodyIds",false);
    ensure(p.label("health").contains("未检查") && !p.label("health").contains("无效"),"无下限应显示未检查");
    const auto select=[&](int i) {
        auto* table=p.control<QTableWidget>("waypoints");
        ensure(table->rowCount()==3,"夹点数量不符");
        table->setCurrentCell(i,0);settle();
        ensure(table->currentRow()==i,"选行失败");
    };
    select(2);p.field("bodyId",false);
    select(1);
    ensure(p.box("clampMode")->currentData()=="Pinned" && p.box("bodyIdCombo")->currentData().toInt()==-1,
           "第二行夹型或安装体未载入");
    p.check(row,"仅切行");
    p.edit("point","1 N, 2, 3");p.check(row,"错误量纲");
    p.edit("point","6 cm, 8+2, 0.005 m");
    b["x"]=60.;b["y"]=10.;b["z"]=5.;
    middle["point"]=b;
    row["waypoints"]=Array{first,middle,last};
    p.check(row,"只改第二行坐标并保留扩展字段");
    p.choose("bodyIdCombo",bid);
    p.choose("clampMode","Clamped");
    middle["bodyId"]=bid;middle["clampMode"]="Clamped";
    row["waypoints"]=Array{first,middle,last};
    p.check(row,"第二行安装体和夹型");
    p.click("up");
    row["waypoints"]=Array{middle,first,last};
    p.check(row,"路径上移");
    ensure(p.control<QTableWidget>("waypoints")->currentRow()==0 && !p.field("up")->isEnabled(),"上移后行状态错误");
    p.click("down");p.click("down");
    row["waypoints"]=Array{first,last,middle};
    p.check(row,"路径下移");
    ensure(!p.field("down")->isEnabled(),"末行仍可下移");
    p.choose("routeMode","Straight");p.field("waypoints",false);
    p.choose("routeMode","Waypoints");p.check(row,"切换路径后恢复原行");
    p.reopen(row);
    select(2);
    ensure(p.box("clampMode")->currentData()=="Clamped" && p.box("bodyIdCombo")->currentData().toInt()==bid,
           "重开后未恢复末夹");
    const auto* line=p.field("point")->findChild<QLineEdit*>();
    ensure(line && line->text().simplified().remove(' ')=="60,10,5","重开后坐标框未同步");
    p.check(row,"重开并选中末行");
}

inline void section(Probe& p,int bid)
{
    auto row=source(p,bid);
    row["waypoints"]=Array{};
    row["routeMode"]="Arch";
    row["archHeight"]=24.;
    row["archDirection"]=xyz(0,0,1);
    row["sectionMode"]="Circular";
    row["formulation"]="ANCFCable";
    row["poissonRatio"]=.31;row["density"]=1800.;
    row["widthY"]=12.;row["thicknessZ"]=3.;
    row.remove("sectionYDirection");
    p.start(row);
    p.field("orientation",false);p.field("sectionYDirection",false);
    p.field("archDirection");p.field("waypoints",false);
    const auto h=MotionOcc::computeCableGeometricHealth(row);
    ensure(h.minBendRadiusMm>0. && h.minBendRadiusMm<1000.,"拱形初始几何无有效半径");
    p.edit("minimumBendRadius","1000");
    row["minimumBendRadius"]=1000.;
    p.check(row,"半径输入");
    ensure(p.label("health").contains("超限"),"拱线未报告超限");
    p.edit("minimumBendRadius","1");
    row["minimumBendRadius"]=1.;
    ensure(p.label("health").contains("满足"),"小于最小半径的下限误报");
    p.choose("sectionMode","Rectangular");
    row["sectionMode"]="Rectangular";
    row["formulation"]="CorotationalBeam";
    const auto expectedY=MotionOcc::initialCableSectionY(row);
    ensure(!expectedY.isEmpty(),"未生成首端 Y");
    row["sectionYDirection"]=expectedY;
    p.check(row,"矩形截面自动切共旋梁且固定首端 Y");
    ensure(p.box("orientation")->currentData()=="User","指定 Y 控件状态错误");
    auto* model=p.box("formulation");
    const int a=model->findData("ANCFCable");
    ensure(a>=0 && !model->model()->flags(model->model()->index(a,0)).testFlag(Qt::ItemIsEnabled),
           "矩形截面仍可切 ANCF");
    p.field("outerDiameter",false);p.field("widthY");
    p.reverse("sectionYDirection");
    const auto y=p.read().value("sectionYDirection").toObject();
    for (auto k:{"x","y","z"})
        ensure(y.value(k).isDouble() && std::abs(y.value(k).toDouble()+expectedY.value(k).toDouble())<2.e-6,
               "反向后 Y 不符");
    row["sectionYDirection"]=y;
    p.edit("archHeight","30");row["archHeight"]=30.;
    p.check(row,"调整路径后指定 Y 保持不变");
    p.reopen(row);
    p.field("sectionYDirection");
    p.choose("sectionMode","DirectRigidity");
    const auto direct=p.read();
    ensure(direct.value("sectionMode")=="DirectRigidity" && direct.value("sectionYDirection")==y &&
           direct.value("bendingRigidityEIy").toDouble()>0. && direct.value("bendingRigidityEIz").toDouble()>0. &&
           direct.value("bendingRigidityEIy")!=direct.value("bendingRigidityEIz"),"直接刚度未沿用矩形惯性与方向");
    p.field("torsionRigidityGJ");p.field("youngModulus",false);
    p.close();
    row.remove("sectionYDirection");
    p.start(row);
    p.field("sectionYDirection",false);
    ensure(p.box("orientation")->currentData()=="Auto" && !p.label("issue").isEmpty(),"旧工程自动轴未提示");
    p.edit("archHeight","32");row["archHeight"]=32.;
    p.check(row,"旧工程改线不能自动补轴");
    p.choose("orientation","User");
    row["sectionYDirection"]=MotionOcc::initialCableSectionY(row);
    p.check(row,"按用户选择固定旧工程首端 Y");
}

inline Object pulley(Probe& p,int bid)
{
    auto row=source(p,bid);
    row["localI"]=xyz(-100.,-30.,0.);
    row["localJ"]=xyz(-100.,30.,0.);
    row["preloadMode"]="PreloadForce";row["preloadForce"]=40.;row["initialSlack"]=0.;
    row["stiffness"]=500.;
    row["pulleys"]=Array{Object{{"bodyId",-1},{"center",xyz(0.,0.,0.)},{"axis",xyz(0.,0.,1.)},
                                  {"radius",30.},{"wrapSide",1},{"keepWrap",true},{"frictionCoeff",.1234567890123},
                                  {"tag","wheel"}}};
    row["winchInterpolation"]="ShapePreserving";
    row["winchPayoutEnabled"]=false;
    row["winchPayout"]=Array{Array{0.,0.},Array{1.,-270.},Array{2.,-270.}};
    return row;
}

// 复用第 4 项的真实圆柱面，按同一条轴线指定两端推理中心。
// 直接向产品的视口命中分发器投递，不依赖屏幕坐标或控件内子项顺序。
inline MxGeo::SmartPickHit cylinderHit(Probe& p)
{
    auto& doc=p.window.assemblyDocument();
    for (const auto& node:doc.nodes()) {
        if (node.isSubAssembly || !node.nodeId) continue;
        const auto* part=doc.prototype(node.protoId);
        if (!part) continue;
        for (std::size_t i=1;i<part->faceMeta.size();++i) {
            if (part->faceMeta[i].kind!=MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder) continue;
            auto hit=doc.enrichGpuPickHit(node.nodeId,MxGeo::TopoKind::Face,static_cast<uint32_t>(i),
                                          QVector3D(10,0,120),QVector3D(0,0,-1),0.f);
            if (hit.isValid()) return hit;
        }
    }
    throw QStringLiteral("第 4 项的圆柱面未命中");
}

inline void directionRoundTrip(Probe& p,int bid)
{
    using Axis=MxUi::MxDirectionPickerWidget;
    const QString key=p.flexible ? "sectionYDirection" : "station_axis";
    auto row=p.flexible ? source(p,bid) : pulley(p,bid);
    if (p.flexible) {
        row["localI"]=xyz(0,0,0);row["localJ"]=xyz(120,0,0);
        row["waypoints"]=Array{};row["routeMode"]="Straight";
        row["sectionMode"]="Rectangular";row["widthY"]=12.;row["thicknessZ"]=3.;
        row["formulation"]="CorotationalBeam";
    } else {
        row["localI"]=xyz(-100,0,-30);row["localJ"]=xyz(-100,0,30);
    }
    const auto expectY=[&](double y) {
        if (p.flexible) row["sectionYDirection"]=xyz(0,y,0);
        else {
            auto wheels=row.value("pulleys").toArray();
            auto first=wheels.at(0).toObject();
            first["axis"]=xyz(0,y,0);wheels[0]=first;row["pulleys"]=wheels;
        }
    };
    expectY(1.);
    p.start(row);
    auto& hub=MxUi::MxPickTargetHub::instance();
    const auto mode=[&](Axis::Mode value) {
        auto* w=p.control<Axis>(key);
        const auto boxes=w->findChildren<QComboBox*>();
        ensure(boxes.size()==1,key+" / 方向方式不唯一");
        auto* box=boxes.first();
        const int i=box->findData(int(value));
        ensure(i>=0 && box->isEnabled() && box->isVisibleTo(p.frame),key+" / 方向方式不可选");
        box->setCurrentIndex(i);settle();
        ensure(box->currentData().toInt()==int(value),key+" / 方向方式未切换");
        if (value==Axis::TwoPoints || value==Axis::SelectObject)
            ensure(hub.isActiveOwner(w),key+" / 拾取未激活");
        p.check(row,key+" / 仅切换方向方式不得改写");
    };
    const auto seed=cylinderHit(p);
    const auto pick=[&](float y) {
        auto hit=seed;
        hit.hasAnalyticInference=true;
        hit.snappedWorldCenter=QVector3D(10,y,42);
        ensure(hub.isActiveOwner(p.control<Axis>(key)) &&
               hub.dispatchViewportHit(p.window.assemblyDocument(),hit,0.f),key+" / 两点拾取被拒绝");
        settle();
    };
    mode(Axis::SelectObject);
    mode(Axis::TwoPoints);
    pick(6.f);p.check(row,key+" / 只拾取起点不得写入");
    mode(Axis::DirectInput);
    mode(Axis::TwoPoints);
    pick(6.f);p.check(row,key+" / 重进两点仍须等待终点");
    pick(6.f);p.check(row,key+" / 两点重合不得写入");
    pick(-6.f);expectY(-1.);p.check(row,key+" / 两端完整，写入负 Y");
    p.reverse(key);expectY(1.);p.check(row,key+" / 反向后正 Y");
    p.reverse(key);expectY(-1.);p.check(row,key+" / 再次反向恢复负 Y");
    mode(Axis::SelectObject);
    mode(Axis::TwoPoints);
    pick(-6.f);p.check(row,key+" / 不能沿用上一轮终点");
    p.reopen(row);
    const auto direction=p.control<Axis>(key)->direction();
    ensure((direction-QVector3D(0,-1,0)).lengthSquared()<1.e-10f,key+" / 重开显示的方向错误");
}

inline void stretchRoundTrip(Probe& p,int bid)
{
    for (const bool ancf:{false,true}) {
        auto row=source(p,bid);
        row["localI"]=xyz(0,0,0);row["localJ"]=xyz(120,0,0);
        row["routeMode"]="Straight";row["waypoints"]=Array{};
        row["sectionMode"]="DirectRigidity";row["axialRigidityEA"]=50000.;
        row["bendingRigidityEIy"]=180000.;row["bendingRigidityEIz"]=180000.;
        row["torsionRigidityGJ"]=120000.;row["massPerLength"]=.08;row["visualDiameter"]=6.;
        row["formulation"]=ancf?"ANCFCable":"CorotationalBeam";
        if (!ancf) row["sectionYDirection"]=xyz(0,1,0);
        row.remove("stretchMode");row["preloadForce"]=0.;row["restLengthScale"]=1.;
        p.start(row);
        const QString tag=ancf?"ANCF / ":"共旋梁 / ";
        const auto display=[&](bool force,double expected) {
            const QString active=force?"preloadForce":"restLengthScale";
            p.field(force?"restLengthScale":"preloadForce",false);
            ensure(p.box("stretchMode")->currentData().toString()==(force?"Force":"Scale"),
                   tag+"原长定义显示错误");
            bool ok=false;
            const auto value=p.control<QLineEdit>(active)->text().toDouble(&ok);
            ensure(ok && std::abs(value-expected)<1.e-7,tag+active+" 显示值不符");
        };
        display(true,0.);
        p.edit("preloadForce","100");row["stretchMode"]="Force";row["preloadForce"]=100.;
        p.check(row,tag+"输入 100 N");
        p.choose("stretchMode","Scale");
        const double scale=p.read().value("restLengthScale").toDouble(-1.);
        const double lambda=scale>0. ? 1./scale : 0.;
        const double predicted=50000.*(lambda-1.)*(ancf ? .5*lambda*(lambda+1.):1.);
        ensure(scale>.05 && scale<1. && std::abs(predicted-100.)<1.e-8,tag+"原长倍率不等效");
        row["preloadForce"]=0.;row["stretchMode"]="Scale";row["restLengthScale"]=scale;
        p.check(row,tag+"倍率写回");p.reopen(row);display(false,scale);
        p.choose("stretchMode","Force");
        const double t=p.read().value("preloadForce").toDouble(-1.);
        ensure(std::abs(t-100.)<1.e-8,tag+"预张力往返丢值");
        row["preloadForce"]=t;row["stretchMode"]="Force";row["restLengthScale"]=1.;
        p.check(row,tag+"换回预张力");display(true,100.);
        p.edit("preloadForce","0");row["preloadForce"]=0.;
        p.check(row,tag+"预张力清零");
        p.choose("stretchMode","Scale");row["stretchMode"]="Scale";
        p.check(row,tag+"零预张力对应倍率 1");p.reopen(row);display(false,1.);
        p.edit("restLengthScale","1.1");row["restLengthScale"]=1.1;
        p.check(row,tag+"原长大于安装长度");
        auto* box=p.box("stretchMode");
        const int forceIndex=box->findData("Force");
        ensure(forceIndex>=0 && box->currentIndex()!=forceIndex,tag+"无预张力入口");
        box->setCurrentIndex(forceIndex);settle();
        p.check(row,tag+"不能把松弛原长改成零预张力");display(false,1.1);
        ensure(p.label("issue").contains("预张力"),tag+"倍率大于 1 未说明拒绝原因");
        p.edit("restLengthScale","0.05");
        p.check(row,tag+"0.05 边界必须拒绝");display(false,1.1);
        ensure(p.label("issue").contains("0.05"),tag+"未提示倍率下限");
        p.reopen(row);display(false,1.1);
    }
}

inline void guides(Probe& p,int bid)
{
    auto row=pulley(p,bid);
    row["localI"]=xyz(-100.23456789123,-30.12345678912,0.);
    row["localJ"]=xyz(-100.98765432123,30.98765432123,0.);
    auto wheel=row.value("pulleys").toArray().first().toObject();
    wheel["center"]=xyz(.123456789123,1.234567891234,0.);
    wheel["radius"]=30.1234567891234;
    Object hole{{"bodyId",bid},{"center",xyz(-50.567891234,30.123456789,0.)},{"axis",xyz(0.,0.,1.)},
                {"radius",0.},{"wrapSide",-1},{"keepWrap",false},{"frictionCoeff",.1789123456789},{"tag","guide"}};
    row["pulleys"]=Array{wheel,hole};
    p.start(row);
    for (auto key:{"station","station_axis","station_wrapSide","station_keepWrap","station_frictionCoeff",
                   "station_center","station_bodyId","stationAdd","stationRemove","stationUp","stationDown",
                   "localI","localJ","bodyIId","bodyJId","pickPulley"}) p.field(key);
    p.field("winchPayout",false);p.field("winchInterpolation",false);
    p.choose("tensionMode","EqualTension");p.field("station_frictionCoeff",false);
    p.choose("tensionMode","CapstanFriction");p.field("station_frictionCoeff");
    p.reverse("station_axis");
    auto flipped=wheel;
    flipped["axis"]=xyz(0.,0.,-1.);
    auto flipRow=row;flipRow["pulleys"]=Array{flipped,hole};
    p.check(flipRow,"仅反转当前轮轴");
    p.reverse("station_axis");
    p.choose("station",1);
    for (auto key:{"station_axis","station_wrapSide","station_keepWrap","station_frictionCoeff"}) p.field(key,false);
    p.check(row,"换轮与过滤选项不得损坏数据");
    auto* mount=p.field("station_bodyId")->findChild<QComboBox*>();
    ensure(mount && mount->currentIndex()>=0 && mount->currentData().toInt()==bid,"导向孔的安装体未同步");
    p.edit("station_center","-45, 32, 0");
    hole["center"]=xyz(-45.,32.,0.);
    row["pulleys"]=Array{wheel,hole};
    p.check(row,"只改第二个导向的孔心");
    p.edit("station_radius","4");p.field("station_axis");
    hole["radius"]=4.;row["pulleys"]=Array{wheel,hole};p.check(row,"导向孔切滑轮");
    p.edit("station_radius","0");p.field("station_axis",false);
    hole["radius"]=0.;
    p.click("stationUp");
    row["pulleys"]=Array{hole,wheel};p.check(row,"导向整体上移");
    ensure(p.box("station")->currentIndex()==0 && !p.field("stationUp")->isEnabled(),"导向上移未跟随");
    p.click("stationDown");
    row["pulleys"]=Array{wheel,hole};p.check(row,"导向整体下移");
    p.click("stationAdd");
    ensure(p.box("station")->count()==3 && p.box("station")->currentIndex()==2,"新导向未选中");
    p.click("stationRemove");p.check(row,"添加并移除临时导向");
    p.reopen(row);
    p.choose("station",1);
    p.field("station_axis",false);
    bool numeric=false;
    const auto r=p.control<QLineEdit>("station_radius")->text().toDouble(&numeric);
    ensure(numeric && r==0.,"重开后孔半径不为零");
    p.check(row,"重开后导向、隐藏摩擦系数与停用表");
}

inline void winch(Probe& p,int bid)
{
    auto row=pulley(p,bid);
    const auto original=row.value("winchPayout").toArray();
    p.start(row);
    const auto path=MotionOcc::evaluatePulleyPreviewChain(row);
    const double installed=200.+30.*std::acos(-1.);
    ensure(std::abs(path.totalLengthMm-installed)<1.e-6,
           QString("单轮半圈安装长度 %1，预期 %2").arg(path.totalLengthMm).arg(installed));
    p.choose("preloadMode","FreeLength");
    p.field("preloadForce",false);p.field("freeLength");
    const auto free=p.read().value("freeLength").toDouble();
    ensure(std::abs(free-(installed-40./500.))<1.e-6,"初张力折算错误");
    row["freeLength"]=free;row["preloadMode"]="FreeLength";
    p.check(row,"切换自由长度");
    p.choose("preloadMode","PreloadForce");
    row["preloadMode"]="PreloadForce";
    p.check(row,"切回初张力不丢数值");
    auto* toggle=p.control<QCheckBox>("winchPayoutEnabled");
    ensure(!toggle->isChecked(),"原表停用状态丢失");
    toggle->click();settle();
    row["winchPayoutEnabled"]=true;
    p.check(row,"启用已有表");
    auto* table=p.control<QTableWidget>("winchPayout");
    for (auto key:{"winchInsert","winchRemove","winchImport","winchExport"}) p.field(key);
    ensure(table->rowCount()==3 && table->columnCount()==2 && table->item(0,1) &&
           !table->item(0,1)->flags().testFlag(Qt::ItemIsEditable),"收放表首行或行列错误");
    ensure(p.label("winchRange").contains("-270"),"保形范围应包含 -270");
    for (bool smooth:{false,true}) {
        const QString mode=smooth?"CubicSpline":"ShapePreserving";
        p.choose("winchInterpolation",mode);
        row["winchInterpolation"]=mode;
        p.check(row,"切插值不改采样表");
        MotionOcc::NativeWinchCurve curve;
        ensure(curve.configure(row).isEmpty(),"参考曲线无效");
        const double y=curve.at(.5).payoutMm;
        // 首段两端斜率分别为 0 和 -202.5（三次样条）或 0 和 0（保形）。
        const double analytic=-135.+(smooth?202.5/8.:0.);
        ensure(std::abs(y-analytic)<1.e-9 && std::abs(curve.minimumPayout()+(smooth?300.:270.))<1.e-9,
               "收放插值与解析解不符 "+mode);
        if (smooth) ensure(p.label("winchRange").contains("自由长度"),"样条段内回转未显示长度告警");
        table->setCurrentCell(0,1);settle();
        ensure(!p.field("winchRemove")->isEnabled(),"首行允许删除");
        p.click("winchInsert");
        auto next=original;next.insert(1,Array{.5,y});
        row["winchPayout"]=next;
        p.check(row,"按当前插值插入 t=0.5 "+mode);
        ensure(table->currentRow()==1 && table->rowCount()==4 && table->item(1,1) &&
               std::abs(table->item(1,1)->text().toDouble()-y)<1.e-9,"表格未显示新插入点 "+mode);
        p.click("winchRemove");row["winchPayout"]=original;
        p.check(row,"移除插值行后恢复");
    }
    p.choose("winchInterpolation","ShapePreserving");row["winchInterpolation"]="ShapePreserving";
    table->setCurrentCell(2,1);
    ensure(table->item(2,1)!=nullptr,"缺少末行");
    table->item(2,1)->setText("-230 mm");settle();
    auto edited=original;edited[2]=Array{2.,-230.};row["winchPayout"]=edited;
    p.check(row,"修改末行并带单位");
    toggle->click();settle();row["winchPayoutEnabled"]=false;
    p.field("winchPayout",false);p.field("winchRange",false);
    p.reopen(row);
    p.control<QCheckBox>("winchPayoutEnabled")->click();settle();
    row["winchPayoutEnabled"]=true;
    p.check(row,"关闭收放、存盘重开、再启用");
    auto* restored=p.control<QTableWidget>("winchPayout");
    ensure(restored->rowCount()==3 && restored->item(2,1) &&
           restored->item(2,1)->text().toDouble()==-230.,"重新启用后收放表未显示原值");
}
} // namespace CablePanelChecks

inline void runCablePanelRoundTrip(MxUi::MxMainWindow& window,int flexId,int pulleyId,
        const std::function<void(const QString&,bool,const QString&)>& recordCheck)
{
    using namespace CablePanelChecks;
    auto* wb=window.motionWorkbench();
    const auto baseline=wb->motionDocument();
    const auto run=[&](const QString& name,bool flex,void(*exercise)(Probe&,int),const QString& detail) {
        Probe test(window,baseline,flex?flexId:pulleyId,flex);
        QString issue;
        try {exercise(test,mountId(baseline));}
        catch (const QString& why) {issue=why.isEmpty()?QString("未给出失败原因"):why;}
        test.close();
        wb->applyMotionDocumentDirect(baseline);
        settle();
        recordCheck("NEXT-CABLE-PANEL-"+name,issue.isEmpty(),issue.isEmpty()?detail:issue);
    };
    run("FLEX-PATH",true,flexPath,"250 px，带单位坐标，三行夹具与未知字段，重排、存盘和重开");
    run("SECTION",true,section,"半径判定，矩形与直接刚度，固定 Y、反向及旧工程自动轴");
    run("FLEX-DIRECTION",true,directionRoundTrip,"首端 Y，切换方式、单点与重合点、完成拾取、反向和重开");
    run("PULLEY-DIRECTION",false,directionRoundTrip,"轮轴，切换方式、单点与重合点、完成拾取、反向和重开");
    run("FLEX-STRETCH",true,stretchRoundTrip,"梁和 ANCF，100 N 与原长倍率、零预载、松弛、边界拒绝和重开");
    run("GUIDES",false,guides,"250 px，孔轮切换、轮轴、安装体、增删排序和精度保持");
    run("WINCH",false,winch,"单轮半圈，原长折算，保形与样条插值、增删、极值及停用表往返");
}
} // namespace MxTests
