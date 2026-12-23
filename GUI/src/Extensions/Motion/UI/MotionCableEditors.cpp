#pragma execution_character_set("utf-8")

#include "MotionCableEditors.h"
#include "MotionCableSectionPicker.h"
#include "MotionCableEdgePreview.h"
#include "MotionCableStation.h"
#include "MotionCableRouting.h"
#include "MotionCableHarnessPanel.h"
#include "mGeneralPickUp.h"
#include "MotionPickClick.h"
#include <QTimer>
#include "MotionWinchTable.h"
#include "MotionUiHelpers.h"
#include "MotionMeasurementPanels.h"
#include "NativeCableBend.h"
#include "NativeCableInspection.h"
#include "NativeCableDefaults.h"
#include "NativeMotionCables.h"
#include "mMotionPickerActivate.h"
#include "mPointPickerWidget.h"
#include "mDirectionSelectorWidget.h"
#include "mFoldSection.h"
#include "mGetSetTypeTemplate.h"
#include "UiMetrics.h"
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <utility>

namespace MxMotionExt {
namespace {
using Fold=MechMainWindow::FoldSection;
using Point=MechMainWindow::mPointPickerWidget;
using Direction=MechMainWindow::mDirectionSelectorWidget;
using Number=MxFunctions::mCalcLineEdit;
using Options=QList<QPair<QString,QString>>;

QVector3D xyz(const QJsonValue& value) {
    const auto p=value.toObject();
    return {float(p["x"].toDouble()),float(p["y"].toDouble()),float(p["z"].toDouble())};
}
QJsonObject coordinates(QVector3D v) {return {{"x",v.x()},{"y",v.y()},{"z",v.z()}};}
QString decimal(double v) {return QString::number(v,'g',15);}
QString dim(double v) {return QString::number(v,'g',6);}
QString detail(const QJsonObject& p) {
    return QString("(%1, %2, %3) mm").arg(decimal(p["x"].toDouble()),decimal(p["y"].toDouble()),decimal(p["z"].toDouble()));
}

class CableEditor final:public QObject {
    const QString group;
    const bool flex,pulley;
    const QString listKey;
    QJsonObject row,data,defaults;
    QVBoxLayout* layout;
    QList<QPointer<Point>>& points;
    QList<QPointer<Direction>>& directions;
    CableUpdate update;
    CableFocus focus;
    CableRead readProject;
    MotionCableSectionPicker* sectionPicker=nullptr;
    MxMotionExt::CableHarness::Panel* harness=nullptr;
    QJsonObject guideAxis{{"x",0},{"y",0},{"z",1}};
    int guideBody=-1;
    CableEdgeAccess edge;
    MotionCableEdgePreview* edgePreview=nullptr;
    int edgeEpoch=0;
    void buildEdge(Fold* f);
    void buildRouting(Fold* f);
    void replaceRoute(const QJsonObject& next);
    CableRouting::Editor* routing=nullptr;
    QList<QPointer<Fold>> pausedSections;
    QMap<QString,Fold*> folds;
    QMap<QString,QWidget*> fields;
    QMap<QString,QComboBox*> boxes;
    QMap<QString,Number*> numbers;
    QMap<QString,Point*> picks;
    QMap<QString,Direction*> axes;
    QLabel *lengthBase=nullptr,*restTotal=nullptr,*equivalentScale=nullptr;
    QLabel *lengthText=nullptr,*radiusText=nullptr,*stationText=nullptr,*problem=nullptr;
    QTableWidget* table=nullptr;
    QPushButton *insert=nullptr,*erase=nullptr,*up=nullptr,*down=nullptr;
    QListWidget* targets=nullptr;
    bool busy=true;
    int selected=-1;
    QString stretchMode;
    QJsonObject explicitY;
    QJsonObject previousEnds;
    double installedLength=0.;
    bool compatibleWithCable() const;
    void highlightStation() {
        if (!table || !focus) return;
        const auto* route=folds.value("route");
        focus(route && route->isExpanded() && (pulley || value("routeMode")=="Waypoints")?selected:-1);
    }

    Fold* section(const QString& id,const QString& name,bool open=true) {
        auto* f=new Fold(name,layout->parentWidget());
        f->setObjectName("native_section_"+id);
        layout->addWidget(f);
        folds.insert(id,f);
        if (!open) f->setExpanded(false);
        connect(f,&Fold::foldExpandChanged,this,[f](bool on){if (on) revealCableGroup(f);});
        return f;
    }
    void add(Fold* f,const QString& key,const QString& title,QWidget* widget,const QString& tip={}) {
        widget->setObjectName("native_"+key);
        if (!tip.isEmpty()) widget->setToolTip(tip);
        if (title.isEmpty()) f->addRow(widget);
        else {
            auto* label=new PanelLabel(title,f);
            if (!tip.isEmpty()) label->setToolTip(tip);
            f->addRow(label,widget);
        }
        fields.insert(key,widget);folds.insert("field_"+key,f);
    }
    void visible(const QString& key,bool show) {
        if (auto* w=fields.value(key)) {
            if (w->property("mxRowVisible").isValid() && w->property("mxRowVisible").toBool()==show) return;
            if (!show) {
                if (auto* p=picks.value(key)) {
                    if (p->pickController()) p->pickController()->setPickActive(false);
                    p->clearAllHighlight();
                }
            }
            w->setProperty("mxRowVisible",show);
            folds.value("field_"+key)->setRowVisible(w,show);
        }
    }
    QLabel* reading(Fold* f,const QString& key,const QString& label,const QString& tip={}) {
        auto* w=new QLabel(f);
        w->setMinimumWidth(0);
        w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        w->setTextFormat(Qt::PlainText);
        w->setTextInteractionFlags(Qt::TextSelectableByMouse);
        add(f,key,label,w,tip);
        return w;
    }
    QJsonObject ref(const QString& collection,int id) const {
        if (id>=0) for (const auto& item:data.value(collection).toArray())
            if (item.toObject()["id"].toInt(-1)==id) return item.toObject();
        return {};
    }
    QString bodyName(int id) const {
        if (id<0) return "大地";
        const auto b=ref("bodies",id);
        return b.isEmpty()?"缺失引用":b["name"].toString();
    }
    bool markerMode() const {return row.contains("markerIId") || row.contains("markerJId");}
    QJsonObject endpoint(const QString& suffix) const {
        const int m=row.value("marker"+suffix+"Id").toInt(-1);
        return m<0 ? row.value("local"+suffix).toObject() : ref("markers",m).value("localPosition").toObject();
    }
    QJsonArray stations() const {return row.value(listKey).toArray();}
    QJsonObject station() const {
        const auto items=stations();
        return selected>=0 && selected<items.size()?items.at(selected).toObject():QJsonObject();
    }
    static bool local(const QString& key) {return key.startsWith("station_");}
    QJsonValue value(const QString& key) const {
        if (key=="guideAxis") return guideAxis;
        if (key=="guideBodyId") return guideBody;
        if (local(key)) {
            const auto sub=key.mid(8);
            const auto item=station();
            if (sub=="materialMode") return item.contains("materialStation")?"Fixed":"Auto";
            if (item.contains(sub)) return item[sub];
            if (sub=="clampMode") return "Free";
            if (sub=="axis") return coordinates({0,0,1});
            if (sub=="wrapSide") return 1;
            if (sub=="radius") return 10.;
            if (sub=="frictionCoeff" || sub=="slipTransitionMmS") return 0.;
            if (sub=="keepWrap") return false;
            return QJsonValue(QJsonValue::Undefined);
        }
        if (key=="attachment") return markerMode()?"Markers":"Points";
        if (key=="orientation") return row.contains("sectionYDirection")?"User":"Auto";
        if (key=="stretchMode") return stretchMode;
        if (row.contains(key)) return row.value(key);
        if (key=="axialLaw") return "Linear";
        if (key=="contactRadius") return MotionOcc::computeCableSectionProps(row).visualRadiusMm;
        if (key=="sectionYDirection") return explicitY.isEmpty()?coordinates({0,1,0}):explicitY;
        return defaults.value(key);
    }
    static void setIndex(QComboBox* cb,const QVariant& item) {
        const QSignalBlocker block(cb);
        int idx=cb->findData(item);
        if (idx<0 && item.isValid()) {
            cb->addItem("缺失引用",item);
            idx=cb->count()-1;
        }
        cb->setCurrentIndex(idx);
    }
    void syncBox(const QString& key) {
        auto* cb=boxes.value(key);if (!cb) return;
        const auto v=value(key);
        if (key.endsWith("Id")) setIndex(cb,v.toInt(-1));
        else if (key.endsWith("_wrapSide")) setIndex(cb,v.toInt(1));
        else if (key.endsWith("_keepWrap")) setIndex(cb,v.toBool());
        else setIndex(cb,v.toString());
    }
    QComboBox* choice(Fold* f,const QString& key,const QString& label,const Options& items,const QString& tip={}) {
        auto* cb=new QComboBox(f);
        cb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        cb->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        cb->setMinimumWidth(54);
        if (key.endsWith("Id")) {
            const bool marker=key.startsWith("marker");
            cb->addItem(marker?"未选择":"大地",-1);
            for (const auto& raw:data.value(marker?"markers":"bodies").toArray()) {
                const auto r=raw.toObject();
                cb->addItem(r["name"].toString(),r["id"].toInt(-1));
                cb->setItemData(cb->count()-1,r["name"].toString(),Qt::ToolTipRole);
            }
        } else for (const auto& opt:items) {
            if (key.endsWith("_wrapSide")) cb->addItem(opt.second,opt.first.toInt());
            else if (key.endsWith("_keepWrap")) cb->addItem(opt.second,opt.first=="1");
            else cb->addItem(opt.second,opt.first);
        }
        boxes[key]=cb;add(f,key,label,cb,tip);
        syncBox(key);
        connect(cb,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,cb,key](int index) {
            if (!busy && index>=0) change(key,QJsonValue::fromVariant(cb->currentData()));
        });
        return cb;
    }
    void check(Fold* f,const QString& key,const QString& title,const QString& tip,bool defaultOn=false) {
        auto* toggle=new QCheckBox(title,f);
        toggle->setChecked(value(key).toBool(defaultOn));
        add(f,key,{},toggle,tip);
        connect(toggle,&QCheckBox::toggled,this,[this,key](bool on){if (!busy) change(key,on);});
    }
    enum Range { Nonnegative, Positive, Signed, Poisson, Scale };
    Number* number(Fold* f,const QString& key,const QString& label,const QString& unit,
                   Range range=Nonnegative,const QString& tip={}) {
        auto* w=new Number(decimal(value(key).toDouble()),Number::CalcMode::Standard,f);
        w->setMinimumWidth(54);
        setMotionQuantityUnit(w,unit);
        add(f,key,label,w,tip);numbers.insert(key,w);
        connect(w,&QLineEdit::editingFinished,this,[this,w,key,range] {
            if (busy || (local(key) && selected<0) || (key=="station_materialStation" && w->isReadOnly())) return;
            const double original=value(key).toDouble();
            if (w->text().trimmed()==decimal(original)) return;
            double x=0.;
            QString issue;
            if (!evalMotionCalcEdit(w,x) || !std::isfinite(x)) issue="请输入有效的数值或表达式。";
            else if (range==Poisson && (x<0. || x>=.5)) issue="泊松比须在 0 到 0.5 之间，不含 0.5。";
            else if (range==Positive && x<=0.) issue="请输入大于零的数值。";
            else if (range==Nonnegative && x<0.) issue="数值不能为负。";
            else if (range==Scale && x<=.05) issue="原长比须大于 0.05。";
            if (issue.isEmpty() && key=="referenceLength" && x!=original) {
                auto rowWithLength=row;
                rowWithLength[key]=x;
                MotionOcc::FlexibleCableLengths lengths;
                issue=MotionOcc::flexibleCableLengths(rowWithLength,lengths);
            }
            if (!issue.isEmpty()) {
                QToolTip::showText(w->mapToGlobal(w->rect().bottomLeft()),issue,w);
                const QSignalBlocker guard(w);w->setExpression(decimal(original));return;
            }
            if (x!=original) change(key,x);
        });
        return w;
    }
    void point(Fold* f,const QString& key,const QString& title) {
        auto* p=new Point(title,"点拾取",f);
        MechMainWindow::installSafePointPickerCalculator(p);
        Trial::assistPointPick(p);
        p->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        p->pickController()->setDefultTip("选择",title);
        p->setCoordinate(xyz(value(key)));
        add(f,key,{},p,"输入安装姿态下的全局坐标，或在视口中拾取。");
        points.append(p);picks[key]=p;
        connect(p,&Point::coordinateChanged,this,[this,p,key]{
            if (!busy && p->coordinate()!=xyz(value(key))) change(key,coordinates(p->coordinate()));
        });
    }
    // 宿主 buildCoordinateGroup 把每端的拾取框放在 (0,1)，坐标框放在 (1,1)。
    // 由端点控制器确定分组，不依赖 QObject 子项排列。宿主布局不匹配则禁止写入。
    static QLineEdit* endpointEdit(MechMainWindow::mPickWidgetController* controller) {
        auto* pick=controller ? controller->widget() : nullptr;
        auto* group=pick ? pick->parentWidget() : nullptr;
        auto* grid=group ? qobject_cast<QGridLayout*>(group->layout()) : nullptr;
        if (!grid || !grid->itemAtPosition(0,1) || grid->itemAtPosition(0,1)->widget()!=pick) return nullptr;
        auto* item=grid->itemAtPosition(1,1);
        return item ? qobject_cast<QLineEdit*>(item->widget()) : nullptr;
    }
    static void displayDirection(Direction* d,const QVector3D& v) {
        const QSignalBlocker guard(d);
        d->resetToDefault();
        d->setDirectionMode(Direction::DirectInput);
        d->setReversed(false);
        d->setDirection(v);
        d->setProperty("cableMode",int(Direction::DirectInput));
        d->setProperty("cableReversed",false);
    }
    void direction(Fold* f,const QString& key,const QString& title,const QString& tip) {
        auto* d=new Direction(title,false,QString(),false,QString(),false,f);
        displayDirection(d,xyz(value(key)));
        Trial::assistDirectionPick(d);
        add(f,key,{},d,tip);directions.append(d);axes[key]=d;
        connect(d,&Direction::layoutRefreshRequested,f,&Fold::refreshLayout);
        connect(d,&Direction::directionChanged,this,[this,d,key] {
            if (busy) return;
            const auto mode=d->directionMode();
            const bool entering=d->property("cableMode").toInt()!=int(mode);
            const bool flip=!entering && d->property("cableReversed").toBool()!=d->isReversed();
            d->setProperty("cableMode",int(mode));
            d->setProperty("cableReversed",d->isReversed());
            if (mode==Direction::CustomCoordinate) {
                auto* start=endpointEdit(d->startPickController());
                auto* end=endpointEdit(d->endPickController());
                if (!start || !end || start==end) {
                    QToolTip::showText(d->mapToGlobal(d->rect().bottomLeft()),"请改用向量输入方向。",d);
                    return;
                }
                if (entering) {
                    const QSignalBlocker guard(d);
                    d->setCustomCoordinatePoints({},{});
                    start->clear();end->clear();
                    start->setPlaceholderText("拾取并应用起点，或输入 x,y,z");
                    end->setPlaceholderText("拾取并应用终点，或输入 x,y,z");
                    return;
                }
                for (auto* line:{start,end})
                    if (!line->hasAcceptableInput() || line->text().count(',')!=2) return;
                if ((d->endPoint()-d->startPoint()).lengthSquared()<=1.e-12f) return;
            } else if (mode==Direction::SelectObject) {
                auto* pick=d->objectPickController();
                if (!pick) return;
                if (entering) {
                    const QSignalBlocker guard(d);
                    pick->displayData({});
                    return;
                }
                bool found=false;
                for (const auto& group:pick->getAllData().pickedData)
                    if (!group.second.empty()) {found=true;break;}
                if (!found) return;
            } else if (mode==Direction::DirectInput && entering) {
                const QSignalBlocker guard(d);
                d->setDirection(xyz(value(key)));
                return;
            }
            const auto next=d->getDirection();
            const auto v=next.value<QVector3D>();
            if (!next.isValid() || !std::isfinite(v.lengthSquared()) || v.lengthSquared()<=1.e-12f) return;
            // 宿主应用坐标时会先清空拾取数据，再计算方向。丢弃中间的旧方向通知。
            if (mode==Direction::CustomCoordinate &&
                (v-(d->endPoint()-d->startPoint()).normalized()).lengthSquared()>1.e-12f) return;
            auto result=value(key).toObject();
            if (flip && !xyz(result).isNull()) {
                for (const auto* k:{"x","y","z"}) result[k]=-result.value(k).toDouble();
            } else {
                if (v==xyz(result)) return;
                result["x"]=v.x();result["y"]=v.y();result["z"]=v.z();
            }
            change(key,result);
        });
    }
    void setNumber(const QString& key,double n) {
        if (auto* w=numbers.value(key)) {const QSignalBlocker guard(w);w->setExpression(decimal(n));}
    }
    void writeStation(int index);
    void setStation(int index);
    void renderTable(int index);
    void buildStations(Fold* f);
    void buildEndpoints();
    void buildFlexible();
    void buildTension();
    void buildContact();
    void buildHarness();
    void syncContact();
    void change(const QString& key,const QJsonValue& v);
    void refresh();
    void refreshMeasurements();
    void setSectionDirection() {
        if (row.contains("sectionYDirection")) return;
        if (explicitY.isEmpty()) explicitY=MotionOcc::initialCableSectionY(row);
        if (explicitY.isEmpty()) explicitY=coordinates({0,1,0});
        row.insert("sectionYDirection",explicitY);
        syncBox("orientation");
        if (auto* field=axes.value("sectionYDirection")) {
            displayDirection(field,xyz(explicitY));
        }
    }
    void selectSection(const QString& section);
    void attachByMarker(bool enabled);
    void addStation();
    void replaceStations(QJsonArray items,int index);
public:
    CableEditor(const QString& family,const QJsonObject& initial,const QJsonObject& model,
                QVBoxLayout* parent,QList<QPointer<Point>>& pts,QList<QPointer<Direction>>& dirs,CableUpdate changed,CableFocus select,CableRead project,CableEdgeAccess edgeAccess)
        :QObject(parent->parentWidget()),group(family),flex(group=="flexibleCables"),pulley(group=="pulleyCables"),
         listKey(pulley?"pulleys":"waypoints"),row(initial),data(model),defaults(MotionOcc::cableFieldDefaults(group,row)),
         layout(parent),points(pts),directions(dirs),update(std::move(changed)),focus(std::move(select)),readProject(std::move(project)),edge(std::move(edgeAccess)) {
        stretchMode=MotionOcc::flexibleCableDefinition(row);
        explicitY=row.value("sectionYDirection").toObject();
        selected=stations().isEmpty()?-1:0;
        if (flex) buildRouting(section("design","路径设计"));
        auto* base=section("summary",flex?"柔性线缆":pulley?"滑轮拉索":"只拉绳索");
        check(base,"enabled","参与求解","关闭后，该对象及相应结果不参与本次计算。",true);
        lengthText=reading(base,"installedLength","安装长度","沿安装姿态中心线计算，滑轮按切线和节圆弧长计算。");
        if (flex) {
            restTotal=reading(base,"restTotal","无应力原长","各单元轴向参考长度之和。在初始状态与阻尼中设定。");
            radiusText=reading(base,"installedRadius","初始最小半径","按安装状态的中心线计算。超限时在视口标出位置。");
            stationText=reading(base,"installedStation","距首端","沿中心线从首端量至最小半径处。");
            number(base,"minimumBendRadius","半径下限","mm",Nonnegative,"输入允许的最小弯曲半径。零表示不检查限值。");
        }
        problem=new QLabel(base);problem->setWordWrap(true);problem->setTextFormat(Qt::PlainText);
        problem->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        add(base,"cableIssue",{},problem);
        if (!flex && !pulley) choice(base,"attachment","端点定义",{{"Points","坐标"},{"Markers","标记点"}});
        if (pulley) choice(base,"axialLaw","轴向弹性",{{"Linear","线性刚度"},{"CurrentSpan","按当前直段长度"}},
                           "按当前直段长度时，输入安装状态的轴向刚度。伸长越大，单位伸长产生的张力增量越小。");
        if (pulley) choice(base,"tensionMode","张力传递",{{"EqualTension","等张力"},{"CapstanFriction","绕绳摩擦"}},
                           "等张力忽略轮槽摩擦。绕绳摩擦按各轮包角、相对滑移和摩擦系数计算。");
        buildEndpoints();
        if (flex) {
            buildFlexible();
            for (auto* p:layout->parentWidget()->findChildren<MechMainWindow::mPickWidgetController*>()) {
                if (p->objectName()=="native_edgeController") continue;
                connect(p,&MechMainWindow::mPickWidgetController::pickActiveChanged,this,[this](bool active){
                    if (active && edgePreview->active()) edgePreview->reset();
                });
            }
        } else buildTension();
        if (table) renderTable(selected);
        refresh();
        busy=false;
        highlightStation();
    }
};

void CableEditor::buildEndpoints() {
    for (const auto& suffix:{QStringLiteral("I"),QStringLiteral("J")}) {
        const QString name=suffix=="I"?"首端":"末端";
        auto* f=section("end"+suffix,name+" "+suffix,!pulley);
        if (flex) choice(f,"endCondition"+suffix,"连接方式",
                        {{"Clamped","固接"},{"Pinned","铰接"},{"Free","自由"}},
                        "固接约束位置和方向。铰接只约束位置。自由端不连接运动体。");
        if (!flex && !pulley) choice(f,"marker"+suffix+"Id","标记点",{},"随标记点所属运动体运动。");
        choice(f,"body"+suffix+"Id","安装体",{},"大地表示端点位置固定在全局坐标系中。");
        point(f,"local"+suffix,name+"位置 (mm)");
    }
}

void CableEditor::replaceRoute(const QJsonObject& next) {
    if (busy || row==next) return;
    const auto old=row;
    {
        const QScopedValueRollback<bool> lock(busy,true);
        row=next;
        defaults=MotionOcc::cableFieldDefaults(group,row);
        syncBox("routeMode");
        for (const auto& k:{"localI","localJ"}) {
            auto* p=picks.value(k);
            const QSignalBlocker guard(p);
            if (p->pickController()) p->pickController()->setPickActive(false);
            p->clearAllHighlight();
            p->setCoordinate(xyz(row.value(k)));
        }
        setNumber("minimumBendRadius",row.value("minimumBendRadius").toDouble());
    renderTable(0);
        refresh();
    }
    QPointer<CableEditor> self(this);
    update(old,next);
    if (self) highlightStation();
}

void CableEditor::buildRouting(Fold* f) {
    using Controller=MechMainWindow::mPickWidgetController;
    auto* picker=MechMainWindow::mGeneralPickUp::createMorePickWidget(MechMainWindow::CBNone,f);
    picker->setObjectName("mxCableRoutePartController");
    Trial::assistPartsPick(picker);
    picker->setDefultTip("选取避让零件","选择一个或多个零件");
    picker->setPickWidgetVisible(true);
    picker->setSelectSetBtnVisible(false);
    picker->setKeepHighlightOnDeactivate(false);
    picker->setAllowedTypes([]()->QSet<MxFunctions::PickDataType>{return {MxFunctions::PickDataType::Part};});
    CableRouting::Services service;
    service.view=edge.routing;
    service.picker=picker->widget();
    service.selected=[picker] {
        const auto& all=picker->getAllData().pickedData;
        const auto it=all.find(MxFunctions::PickDataType::Part);
        std::vector<int> parts;
        if (it!=all.end()) for (const auto& hit:it->second) {
            if (int(hit.result_id)>=0) parts.push_back(int(hit.result_id));
        }
        return parts;
    };
    service.picking=[picker]{return picker->isPickActive();};
    service.pick=[picker](bool on){
        if (on!=picker->isPickActive()) picker->setPickActive(on);
    };
    service.number=[](QWidget* parent,bool) {
        auto* w=new Number("0",Number::CalcMode::Standard,parent);
        w->setMinimumWidth(0);
        w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setMotionQuantityUnit(w,"mm");
        return w;
    };
    service.set=[](QLineEdit* w,double x){static_cast<Number*>(w)->setExpression(decimal(x));};
    service.value=[](QLineEdit* w,double& x){return evalMotionCalcEdit(w,x);};
    service.current=[this] {
        if (busy) return QJsonObject{};
        const auto current=MotionOcc::CableSectionUse::item(readProject().value("flexibleCables").toArray(),row.value("id").toInt(-1));
        return current==row?row:QJsonObject{};
    };
    service.verify=edge.verify;
    service.replace=[this](const QJsonObject& next){replaceRoute(next);};
    service.coupledIssue=[this]()->QString {
        const auto lines=readProject().value(group).toArray();
        if (MotionOcc::Harness::coupled(row,lines))
            return "该线参与分支、导向或接触。请用整机求解查看受载形状和夹具力。单线试算需先解除相关连接。";
        return {};
    };
    service.focus=[this,f](bool on) {
        if (on) {
            edgePreview->reset();sectionPicker->reset();
            for (auto* w:layout->parentWidget()->findChildren<Controller*>())
                if (w->isPickActive()) w->setPickActive(false);
            for (auto* w:folds) if (w!=f && !w->isHidden()) {
                pausedSections.append(w);w->hide();
            }
            revealCableGroup(f);
        } else {
            for (auto& w:pausedSections) if (w) w->show();
            pausedSections.clear();
            highlightStation();
        }
    };
    routing=new CableRouting::Editor(f,std::move(service));
    connect(picker,&Controller::dataChanged,routing,&CableRouting::Editor::partsChanged);
}

void CableEditor::buildEdge(Fold* f) {
    using Controller=MechMainWindow::mPickWidgetController;
    using Path=MotionOcc::CableEdge::Path;
    auto* picker=MechMainWindow::mGeneralPickUp::createDirectionPickWidgetPickOne(MechMainWindow::CBNone,f);
    picker->setObjectName("native_edgeController");
    Trial::assistEdgePick(picker);
    picker->setDefultTip("从 CAD 边线提取路径","选择开口边");
    picker->setAllowedTypes([]()->QSet<MxFunctions::PickDataType>{return {MxFunctions::PickDataType::GeoEdge};});
    auto release=[this,picker] {
        ++edgeEpoch;
        const QSignalBlocker guard(picker);
        picker->setPickActive(false);
        picker->clearAllHighlight();
        picker->displayData({},false);
    };
    MotionCableEdgePreview::Services service;
    service.current=[this] {
        const auto current=MotionOcc::CableSectionUse::item(readProject().value("flexibleCables").toArray(),row.value("id").toInt(-1));
        return current==row?current:QJsonObject{};
    };
    service.verify=edge.verify;
    service.mark=edge.mark;
    service.release=release;
    service.relayout=[f]{f->refreshLayout();};
    service.replace=[this](const QJsonObject& next){replaceRoute(next);};
    edgePreview=new MotionCableEdgePreview(f,picker->widget(),"native_",std::move(service));
    add(f,"edgePreview",{},edgePreview);
    connect(f,&Fold::foldExpandChanged,this,[this](bool open){if (!open) edgePreview->reset();});
    connect(picker,&Controller::pickActiveChanged,this,[this](bool active){
        ++edgeEpoch;
        if (active) {
            if (sectionPicker) sectionPicker->reset();
            edgePreview->begin();
        } else edgePreview->released();
    });
    connect(picker,&Controller::dataChanged,this,[this,picker,release] {
        const int epoch=++edgeEpoch;
        if (busy || !picker->isPickActive() || !edgePreview->active()) return;
        const auto& all=picker->getAllData().pickedData;
        const auto i=all.find(MxFunctions::PickDataType::GeoEdge);
        if (i==all.end() || i->second.size()!=1) return;
        const int id=i->second.front().result_id;
        QTimer::singleShot(0,this,[this,epoch,id,picker,release] {
            if (epoch!=edgeEpoch || !edgePreview->active() || !picker->isPickActive()) return;
            release();
            edgePreview->picked([this,id](int count,Path& out){return edge.read(id,count,out);});
        });
    });
}

void CableEditor::buildFlexible() {
    auto* path=section("route","布线路径");
    choice(path,"routeMode","路径形式",{{"Straight","直线"},{"Arch","拱形"},{"Waypoints","经路径点"}},
           "路径点可以作为初始形状控制点，也可定义随机构运动的夹持点。");
    number(path,"archHeight","拱高","mm",Signed,"相对首尾连线的拱高。负值使拱形沿相反方向凸起。");
    direction(path,"archDirection","拱起方向","拾取与首尾连线不平行的方向，取其垂直于连线的分量。");
    if (row.contains("archOffsetMid")) {
        number(path,"archOffsetI","1/4 处偏移","mm",Signed,"相对原始拱形，沿拱起方向的增量。位置按首尾连线的比例确定，端部切向不变。");
        number(path,"archOffsetMid","中点偏移","mm",Signed,"中点实际拱高等于拱高与中点偏移之和。");
        number(path,"archOffsetJ","3/4 处偏移","mm",Signed,"相对原始拱形，沿拱起方向的增量。三项均设为零可恢复原始拱形。");
    }
    buildEdge(path);
    buildStations(path);

    auto* sec=section("material","截面与材料",false);
    sectionPicker=new MotionCableSectionPicker(sec,row.value("id").toInt(-1),readProject,
        [this](const QJsonObject& before,const QJsonObject& next) {
            if (busy || row!=before || before==next) return false;
            {
                const QScopedValueRollback<bool> lock(busy,true);
                row=next;
                defaults=MotionOcc::cableFieldDefaults(group,row);
                for (const auto& key:{"sectionMode","formulation","orientation"}) syncBox(key);
                for (auto it=numbers.cbegin();it!=numbers.cend();++it)
                    if (!local(it.key()) && value(it.key()).isDouble())
                        setNumber(it.key(),value(it.key()).toDouble());
                if (row.contains("sectionYDirection") && before.value("sectionYDirection")!=row.value("sectionYDirection")) {
                    explicitY=row.value("sectionYDirection").toObject();
                    if (auto* d=axes.value("sectionYDirection")) displayDirection(d,xyz(explicitY));
                }
                refresh();
            }
            update(before,next);
            return true;
        },[sec]{sec->refreshLayout();});
    sec->addRow(sectionPicker);
    choice(sec,"sectionMode","截面定义",{{"Circular","圆形"},{"Rectangular","矩形"},{"DirectRigidity","直接输入刚度"}},
           "矩形截面使用共旋梁。直接输入刚度时只输出内力和力矩，不按显示直径计算应力。");
    number(sec,"outerDiameter","外径","mm",Positive);
    number(sec,"innerDiameter","内径","mm",Nonnegative,"实心截面填零。空心截面的内径须小于外径。");
    number(sec,"widthY","宽度 Y","mm",Positive,"截面局部 Y 轴方向的尺寸。");
    number(sec,"thicknessZ","厚度 Z","mm",Positive,"截面局部 Z 轴方向的尺寸。");
    number(sec,"visualDiameter","显示直径","mm",Positive,"用于绘制截面。启用接触时请核对接触半径。");
    number(sec,"inspectionDiameter","检查外径","mm",Nonnegative,"含护套的圆形外径，用于净距和运动包络。填 0 表示未指定。接触力仍按接触半径计算。");
    choice(sec,"orientation","截面方向",{{"Auto","自动"},{"User","指定 Y 轴"}},
           "指定 Y 轴后，修改路径时将原方向投影到首端法平面。自动模式会根据新路径重新选择方向。");
    direction(sec,"sectionYDirection","首端 Y 方向","选择宽度方向。该方向在首端法平面上的投影必须非零。");
    number(sec,"youngModulus","弹性模量","MPa",Positive);
    number(sec,"poissonRatio","泊松比",{},Poisson,"各向同性材料的泊松比，范围为 0 至小于 0.5。");
    number(sec,"density","密度","kg/m³",Positive);
    number(sec,"axialRigidityEA","轴向刚度 EA","N",Positive);
    number(sec,"bendingRigidityEIy","抗弯 EIy","N·mm²",Nonnegative,"绕局部 Y 轴的抗弯刚度。索单元的两个方向取相同值。");
    number(sec,"bendingRigidityEIz","抗弯 EIz","N·mm²",Nonnegative,"绕局部 Z 轴的抗弯刚度。");
    number(sec,"torsionRigidityGJ","抗扭 GJ","N·mm²",Positive);
    number(sec,"massPerLength","线密度","kg/m",Positive);

    auto* model=section("mesh","单元与离散",false);
    choice(model,"formulation","单元类型",{{"CorotationalBeam","共旋梁"},{"ANCFCable","ANCF 索"}},
           "共旋梁考虑弯扭。ANCF 索不传递扭矩，要求各向同性抗弯刚度。");
    choice(model,"discretizationMode","单元分布",{{"Uniform","均匀"},{"CurvatureAdaptive","弯曲处加密"}},
           "按安装路径分配单元。已夹持的路径点始终设为节点。");
    auto* count=new QSpinBox(model);
    count->setRange(2,64);count->setValue(value("elementCount").toInt());
    add(model,"elementCount","单元数",count,"输入 2 至 64。细化网格后应比较弯曲和接触峰值。");
    connect(count,qOverload<int>(&QSpinBox::valueChanged),this,[this](int x){if (!busy) change("elementCount",x);});

    auto* prestress=section("reference","初始状态与阻尼",false);
    choice(prestress,"dynamicStart","动力学初态",{{"Installed","安装姿态"},{"Equilibrium","自重平衡"}},
           MotionOcc::cableDynamicStartHint());
    choice(prestress,"stressFreeState","自然形状",{{"Assembled","安装形状"},{"Straight","直线"}},
           "选择安装形状时，以安装曲率为无弯曲应力的基准。选择直线时，初始弯曲会产生弯矩。");
    choice(prestress,"stretchMode","原长定义",{{"Force","按预张力"},{"Scale","按原长比"},{"Length","按原长"}},
           "切换方式时保留无应力原长。改线后要保持总原长，请选按原长。原长大于换算基准时不能切为按预张力。");
    number(prestress,"preloadForce","预张力","N",Nonnegative,"根据轴向刚度反算原长。输入零表示无初始轴向拉伸。");
    number(prestress,"restLengthScale","原长比",{},Scale,"原长除以换算基准。须大于 0.05。");
    number(prestress,"referenceLength","原长","mm",Positive,"无应力时各单元原长之和。移动端点或夹具后保持总长，按新的单元弦长比例分配。");
    lengthBase=reading(prestress,"lengthBase","换算基准");
    equivalentScale=reading(prestress,"equivalentRatio","等效原长比","当前无应力原长除以换算基准。");
    number(prestress,"rayleighAlpha","质量系数 α","1/s",Nonnegative,"与质量成比例的阻尼系数。");
    number(prestress,"rayleighBeta","刚度系数 β","s",Nonnegative,"与刚度成比例的阻尼系数。");
    buildContact();
    buildHarness();
}

void CableEditor::buildTension() {
    if (pulley) buildStations(section("route","绕绳路径"));
    auto* f=section("tension","张力与刚度",!pulley);
    choice(f,"preloadMode","原长定义",{{"FreeLength","按自由长度"},{"PreloadForce","按初张力"}},
           "按初张力定义时，自由长度等于安装长度加初始松弛量，再减去初张力与刚度之比。");
    number(f,"freeLength","自由长度","mm",Positive);
    number(f,"preloadForce","初张力","N",Nonnegative);
    number(f,"initialSlack","初始松弛量","mm",Nonnegative,"松弛量增加自由长度，可能使实际初张力低于输入值。");
    number(f,"stiffness","拉伸刚度","N/mm",Positive);
    number(f,"damping","拉伸阻尼","N·s/mm");
    number(f,"engagementWidth","过渡宽度","mm",Nonnegative,"由松弛到张紧的平滑过渡距离。");
    if (pulley) for (const auto& prefix:{QStringLiteral("winch"),QStringLiteral("endWinch")}) {
        const bool first=prefix=="winch";
        auto* winch=section(prefix,first?"首端卷筒收放":"末端卷筒收放",false);
        auto* curve=new MotionWinchTable(winch,row,[this,winch,prefix](bool on,const QJsonArray& table) {
            if (busy) return;
            const auto before=row;
            row[prefix+"PayoutEnabled"]=on;
            row[prefix+"Payout"]=table;
            winch->refreshLayout();
            refresh();
            if (on) revealCableGroup(winch);
            if (before!=row) update(before,row);
        },[this,prefix] {return row.value(prefix+"Interpolation").toString("ShapePreserving");},prefix);
        add(winch,prefix,{},curve);
        choice(winch,prefix+"Interpolation","插值",{{"ShapePreserving","分段保形"},{"CubicSpline","三次样条"},
                {"CubicRest","三次启停"},{"QuinticRest","五次启停"}},
               "分段保形不超出相邻值。三次样条可能越过输入极值。启停曲线在各行时刻速度为零，五次启停还保证加速度为零。");
        reading(winch,prefix+"Range","收放范围","本端累计放绳量的最小值与最大值，包含采样点之间的极值。");
    }
    auto* sizes=section("sizes","截面与显示",false);
    number(sizes,"stressArea","承载面积","mm²",Nonnegative,"名义拉应力为张力除以承载面积。零表示不计算应力。");
    number(sizes,"visualDiameter","显示直径","mm",Positive,"只改变绳索外观，不影响受力、节圆半径和应力。");
}

void CableEditor::buildHarness() {
    CableHarness::Services ui;
    ui.fold=[this](const QString& name,const QString& title){return section(name,title,false);};
    ui.row=[this]{return row;};
    ui.project=readProject;
    ui.current=[this] {
        if (busy || !readProject) return false;
        return MotionOcc::CableSectionUse::item(readProject().value(group).toArray(),row.value("id").toInt(-1))==row;
    };
    ui.apply=[this](const QJsonObject& next){
        if (busy || row==next) return;
        const auto old=row;
        {
            const QScopedValueRollback<bool> lock(busy,true);
            row=next;
            defaults=MotionOcc::cableFieldDefaults(group,row);
            if (old.value("harnessBranch")!=next.value("harnessBranch")) {
                for (const auto& side:{QStringLiteral("I"),QStringLiteral("J")}) {
                    syncBox("endCondition"+side);syncBox("body"+side+"Id");
                    auto* p=picks.value("local"+side);
                    const QSignalBlocker guard(p);
                    if (p->pickController()) p->pickController()->setPickActive(false);
                    p->clearAllHighlight();
                    p->setCoordinate(xyz(row.value("local"+side)));
                }
            }
            refresh();
        }
        update(old,next);
    };
    ui.number=[](QWidget* f,const QString& unit) {
        auto* w=new Number("0",Number::CalcMode::Standard,f);
        if (!unit.isEmpty()) setMotionQuantityUnit(w,unit);
        return w;
    };
    ui.setNumber=[](QLineEdit* w,double x){static_cast<Number*>(w)->setExpression(decimal(x));};
    ui.readNumber=[](QLineEdit* w,double& x){return !w->text().trimmed().isEmpty() && evalMotionCalcEdit(w,x);};
    ui.makeAxis=[this](Fold* f) {
        direction(f,"guideAxis","导向轴","初始全局方向，求解时随支承转动。沿该轴为正滑程。");
        return axes.value("guideAxis");
    };
    ui.setAxis=[this](const QJsonObject& v){guideAxis=v;displayDirection(axes.value("guideAxis"),xyz(v));};
    ui.axis=[this]{return guideAxis;};
    ui.makeBody=[this](Fold* f) {
        return choice(f,"guideBodyId","支承",{},"夹具原点取自所选材料节点，导向轴随支承转动。");
    };
    ui.setBody=[this](int i){guideBody=i;syncBox("guideBodyId");};
    ui.body=[this]{return guideBody;};
    ui.highlight=[this](const motion::MotionVector<>* p) {
        if (!edge.mark || busy) return;
        MotionOcc::CableEdge::Path path;
        if (p) path.push_back({p->x(),p->y(),p->z()});
        edge.mark(path);
    };
    harness=new CableHarness::Panel(this,std::move(ui));
}

void CableEditor::buildContact() {
    auto* f=section("contact","接触",false);
    check(f,"contactEnabled","与运动体接触","按当前运动体的三角面计算接触。细小零件宜采用沿线分布，并逐步减小间距和时间步复核。");
    targets=new QListWidget(f);
    targets->setSelectionMode(QAbstractItemView::NoSelection);
    targets->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    targets->setTextElideMode(Qt::ElideRight);
    const auto addItem=[this](const QString& title,int id,const QString& hint) {
        auto* item=new QListWidgetItem(title,targets);
        item->setData(Qt::UserRole,id);item->setToolTip(hint);
        item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    };
    addItem("自动选择",-1,"检查其他运动体，跳过线缆所连接的端座和夹具。手动选择时允许检查安装体上的其他接触。");
    auto unresolved=row.value("contactBodyIds").toArray();
    for (const auto& v:data["bodies"].toArray()) {
        const auto item=v.toObject();const int id=item["id"].toInt(-1);
        if (id<0) continue;
        addItem(bodyName(id),id,bodyName(id));
        for (int k=unresolved.size()-1;k>=0;--k) if (unresolved[k].toInt()==id) unresolved.removeAt(k);
    }
    for (auto v:unresolved) addItem("缺失引用",v.toInt(),"取消勾选后重新选择接触对象。");
    targets->setFixedHeight(std::min(5,targets->count())*std::max(targets->sizeHintForRow(0),targets->fontMetrics().height()+3)+6);
    targets->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    add(f,"contactBodyIds",{},targets,"勾选参与接触的运动体。清空后恢复自动选择。");
    syncContact();
    connect(targets,&QListWidget::itemChanged,this,[this](QListWidgetItem* item) {
        if (busy || !item) return;
        QJsonArray ids;
        if (item!=targets->item(0) || item->checkState()!=Qt::Checked)
            for (int i=1;i<targets->count();++i)
                if (targets->item(i)->checkState()==Qt::Checked)
                    ids.append(targets->item(i)->data(Qt::UserRole).toInt());
        change("contactBodyIds",ids);
        syncContact();
    });
    choice(f,"contactMethod","接触方式",{{"Node","自由节点"},{"Distributed","沿线分布"}},
        "自由节点仅在未安装的节点计算接触。沿线分布在各段内部取样，载荷按初始弦长分配至两端。");
    number(f,"contactRadius","接触半径","mm",Positive,"中心线至接触表面的距离。矩形截面同样采用等效圆，需按接触方向单独设定。");
    auto* lockRadius=new QPushButton("固定当前接触半径",f);
    add(f,"fixContactRadius",{},lockRadius,"沿用当前数值。固定后，修改显示直径或截面不再改变节点接触球。");
    connect(lockRadius,&QPushButton::clicked,this,[this]{
        if (MotionOcc::followsCableDisplay(row)) change("contactRadius",value("contactRadius"));
    });
    number(f,"contactStiffness","法向刚度","N/mm",Positive,"单个节点与支承面间的法向接触刚度。");
    number(f,"contactDamping","法向阻尼","N·s/mm");
    number(f,"contactMaxSpacing","最大间距","mm",Positive,"按安装弦长等分，在小段中点求积。间距宜小于最窄接触区域，使用更小间距复核。");
    number(f,"contactLineStiffness","单位长度刚度","N/mm²",Positive,"每毫米初始弦长、每毫米压入的法向力。请用试验值或经核对的等效参数。");
    number(f,"contactLineDamping","单位长度阻尼","N·s/mm²",Nonnegative,"每毫米初始弦长对应的法向阻尼。压入深度不足时平滑减小。");
    number(f,"contactDampingDepth","过渡深度","mm",Positive,"达到给定阻尼系数所需的压入深度。");
    number(f,"contactFriction","摩擦系数",{});
    number(f,"contactTransitionSpeed","过渡速度","mm/s",Positive,"低速滑动摩擦的平滑速度尺度，不表示静摩擦锁止。");
}

void CableEditor::syncContact() {
    if (!targets) return;
    const QSignalBlocker guard(targets);
    const auto ids=row.value("contactBodyIds").toArray();
    for (int i=0;i<targets->count();++i) {
        auto* item=targets->item(i);
        const bool checked=i==0 ? ids.isEmpty() : ids.contains(item->data(Qt::UserRole).toInt());
        item->setCheckState(checked?Qt::Checked:Qt::Unchecked);
    }
}

void CableEditor::buildStations(Fold* f) {
    table=new QTableWidget(f);
    table->setColumnCount(3);
    table->setHorizontalHeaderLabels({"序号",pulley?"半径 (mm)":"约束","安装体"});
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setTextElideMode(Qt::ElideRight);
    table->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    auto* header=table->horizontalHeader();
    header->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    header->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    header->setSectionResizeMode(2,QHeaderView::Stretch);
    table->verticalHeader()->setDefaultSectionSize(table->fontMetrics().height()+8);
    add(f,listKey+"_table",{},table,"选择一行后在下方拾取位置或修改安装条件。顺序由首端指向末端。");
    auto* holder=new QWidget(f);
    auto* buttons=new QHBoxLayout(holder);
    buttons->setContentsMargins(0,0,0,0);buttons->setSpacing(4);
    const auto action=[&](const QString& key,const QString& label,const QString& hint) {
        auto* b=new QPushButton(label,holder);
        styleCableRowAction(b);
        b->setObjectName("native_"+listKey+"_"+key);
        b->setToolTip(hint);
        buttons->addWidget(b,1);return b;
    };
    insert=action("add","插入",pulley?"在所选轮后插入导向孔，输入节圆半径后作为滑轮。":"在所选点与下一点之间插入路径点。");
    erase=action("remove","删除",pulley?"删除所选滑轮。":"删除所选路径点。仅有一个点时恢复直线。");
    up=action("up","上移","将当前项向首端移动一位。");
    down=action("down","下移","将当前项向末端移动一位。");
    add(f,"stationButtons",{},holder);
    if (pulley) {
        choice(f,"station_bodyId","安装体",{});
        point(f,"station_center","轮心 (mm)");
        direction(f,"station_axis","轮轴方向","拾取节圆所在平面的法向。翻转轮轴会改变正向包绕的定义。");
        number(f,"station_radius","节圆半径","mm",Nonnegative,"绳索中心线至轮轴的距离。零表示无半径导向孔。");
        choice(f,"station_wrapSide","绕向",{{"1","正向"},{"-1","反向"}},
               "沿绳索从首端到末端观察路径。正向遵循绕轮轴的右手定则。");
        choice(f,"station_keepWrap","绕行方式",{{"0","允许脱离"},{"1","保持包绕"}},
               "允许脱离时，绳路可按切线条件离轮。保持包绕时连续跟踪绕角，不考虑叠层。");
        number(f,"station_frictionCoeff","摩擦系数",{},Nonnegative,"当前轮槽的滑动摩擦系数。仅在绕绳摩擦模型中生效。");
        number(f,"station_slipTransitionMmS","摩擦过渡速度","mm/s",Nonnegative,"达到滑动摩擦系数时的相对绳速。填零使用默认的平滑摩擦曲线。");
    } else {
        point(f,"station_point","路径点 (mm)");
        choice(f,"station_clampMode","约束",{{"Free","无约束"},{"Pinned","铰接"},{"Clamped","固接"}},
               "无约束只控制初始路径。铰接固定点的位置，固接还约束方向。");
        choice(f,"station_bodyId","安装体",{},"选择与夹持点一起运动的刚体，或选择大地。");
        choice(f,"station_materialMode","材料位置",{{"Auto","按比例分配"},{"Fixed","按原长指定"}},MotionOcc::cableMaterialHint(row));
        number(f,"station_materialStation","距首端原长","mm",Positive,CableStation::manualHint);
    }
    connect(table,&QTableWidget::currentCellChanged,this,[this](int index,int,int,int) {
        if (!busy && index>=0) {setStation(index);refresh();highlightStation();}
    });
    connect(f,&Fold::foldExpandChanged,this,[this](bool){if (!busy) highlightStation();});
    connect(insert,&QPushButton::clicked,this,[this]{addStation();});
    connect(erase,&QPushButton::clicked,this,[this] {
        auto list=stations();
        if (selected<0 || selected>=list.size() || (pulley && list.size()==1)) return;
        list.removeAt(selected);
        replaceStations(list,std::min(selected,list.size()-1));
    });
    auto reorder=[this](int delta) {
        const int target=selected+delta;
        auto items=stations();
        if (target<0 || target>=items.size() || selected<0 || selected>=items.size()) return;
        const auto current=items.takeAt(selected);
        items.insert(target,current);
        replaceStations(items,target);
    };
    connect(up,&QPushButton::clicked,this,[reorder]{reorder(-1);});
    connect(down,&QPushButton::clicked,this,[reorder]{reorder(1);});
}

void CableEditor::setStation(int index) {
    const QScopedValueRollback<bool> lock(busy,true);
    selected=index;
    if (selected<0) return;
    for (auto it=boxes.begin();it!=boxes.end();++it)
        if (local(it.key())) syncBox(it.key());
    for (auto it=numbers.begin();it!=numbers.end();++it)
        if (local(it.key())) setNumber(it.key(),value(it.key()).toDouble());
    const QString pointKey=pulley?"station_center":"station_point";
    auto* p=picks.value(pointKey);
    if (p) {
        if (p->pickController()) p->pickController()->setPickActive(false);
        p->clearAllHighlight();
        const QSignalBlocker block(p);
        p->setCoordinate(xyz(value(pointKey)));
    }
    if (pulley) {
        auto* d=axes.value("station_axis");
        displayDirection(d,xyz(value("station_axis")));
    }
}

void CableEditor::writeStation(int index) {
    if (!table || index<0 || index>=table->rowCount()) return;
    const QSignalBlocker guard(table);
    const auto entry=stations().at(index).toObject();
    const auto mode=entry.value("clampMode").toString("Free");
    const auto attached=pulley || mode!="Free";
    const auto body=attached?bodyName(entry.value("bodyId").toInt(-1)):QStringLiteral("—");
    const auto radius=entry.value("radius").toDouble(10.);
    const auto label=pulley?(radius==0.?QStringLiteral("导向孔"):dim(radius)):
                     (mode=="Free"?QStringLiteral("无约束"):mode=="Pinned"?QStringLiteral("铰接"):QStringLiteral("固接"));
    const QStringList text{QString::number(index+1),label,body};
    QString hint=detail(entry.value(pulley?"center":"point").toObject());
    if (!pulley && entry.contains("materialStation"))
        hint+=QString("\n距首端原长 %1 mm").arg(decimal(entry.value("materialStation").toDouble()));
    if (attached) hint+="\n"+body;
    for (int col=0;col<3;++col) {
        auto* cell=table->item(index,col);
        if (!cell) {cell=new QTableWidgetItem();table->setItem(index,col,cell);}
        cell->setText(text.at(col));
        cell->setToolTip(hint);
        cell->setTextAlignment(col==2 ? Qt::AlignVCenter|Qt::AlignLeft : Qt::AlignCenter);
    }
}

void CableEditor::renderTable(int index) {
    const QSignalBlocker guard(table);
    const int n=stations().size();
    table->setRowCount(n);
    for (int i=0;i<n;++i) writeStation(i);
    table->setFixedHeight(table->horizontalHeader()->sizeHint().height()+table->verticalHeader()->defaultSectionSize()*
                          std::max(1,std::min(4,n))+table->frameWidth()*2+2);
    index=n?std::clamp(index,0,n-1):-1;
    if (index>=0) {
        table->setCurrentCell(index,0);
        table->selectRow(index);
        table->scrollToItem(table->item(index,0));
    }
    setStation(index);
}

void CableEditor::replaceStations(QJsonArray items,int index) {
    const auto old=row;
    if (flex && MotionOcc::hasCableMaterialStations(row)) {
        auto next=row;
        next[listKey]=items;
        const auto issue=MotionOcc::stationDefinitionIssue(next);
        if (!issue.isEmpty()) {QToolTip::showText(table->mapToGlobal(table->rect().bottomLeft()),issue,table);return;}
    }
    row[listKey]=items;
    if (flex) {
        row["routeMode"]=items.isEmpty()?"Straight":"Waypoints";
        syncBox("routeMode");
    }
    renderTable(index);
    refresh();
    if (row!=old) update(old,row);
    highlightStation();
}

void CableEditor::addStation() {
    auto items=stations();
    if (pulley && items.size()>=16) return;
    const int next=std::clamp(selected+1,0,items.size());
    const QString key=pulley?"center":"point";
    const auto left=next==0?endpoint("I"):items.at(next-1).toObject().value(key).toObject();
    const auto right=next==items.size()?endpoint("J"):items.at(next).toObject().value(key).toObject();
    QJsonObject mid;
    for (const auto& c:{"x","y","z"}) mid[c]=.5*(left[c].toDouble()+right[c].toDouble());
    QJsonObject item{{"bodyId",-1},{key,mid}};
    if (pulley) {
        item["axis"]=station().value("axis").toObject(coordinates({0,0,1}));
        item["radius"]=0.;item["wrapSide"]=1;item["frictionCoeff"]=0.;
    } else item["clampMode"]="Free";
    items.insert(next,item);
    replaceStations(items,next);
}

void CableEditor::selectSection(const QString& kind) {
    const auto props=MotionOcc::computeCableSectionProps(row);
    auto fill=[&](const QString& key,double initial) {
        if (!row.contains(key)) {row.insert(key,initial);setNumber(key,initial);}
    };
    if (kind=="DirectRigidity") {
        fill("axialRigidityEA",props.EA_N);
        fill("bendingRigidityEIy",props.EIy_Nmm2);
        fill("bendingRigidityEIz",props.EIz_Nmm2);
        fill("torsionRigidityGJ",props.GJ_Nmm2);
        fill("massPerLength",props.massPerLengthKgM);
        fill("visualDiameter",2.*props.visualRadiusMm);
    } else {
        for (const auto& k:{"youngModulus","poissonRatio","density"}) fill(k,value(k).toDouble());
        if (kind=="Rectangular") {
            fill("widthY",value("widthY").toDouble());
            fill("thicknessZ",value("thicknessZ").toDouble());
        } else {
            fill("outerDiameter",value("outerDiameter").toDouble());
            fill("innerDiameter",value("innerDiameter").toDouble());
        }
    }
    row["sectionMode"]=kind;
    if (value("formulation")=="ANCFCable" && !compatibleWithCable()) {
        row["formulation"]="CorotationalBeam";syncBox("formulation");
        QToolTip::showText(boxes["sectionMode"]->mapToGlobal(QPoint(0,0)),"此截面需要区分抗弯方向，已切换为共旋梁。",boxes["sectionMode"]);
    }
}

bool CableEditor::compatibleWithCable() const {
    const auto p=MotionOcc::computeCableSectionProps(row);
    return value("sectionMode")!="Rectangular" &&
        std::abs(p.EIy_Nmm2-p.EIz_Nmm2)<=1.e-10*std::max(p.EIy_Nmm2,p.EIz_Nmm2);
}

void CableEditor::attachByMarker(bool enabled) {
    if (enabled) {
        const auto markers=data.value("markers").toArray();
        if (markers.size()<2) {
            syncBox("attachment");
            auto* cb=boxes.value("attachment");
            QToolTip::showText(cb->mapToGlobal(cb->rect().bottomLeft()),"请先创建两个标记点。",cb);
            return;
        }
        for (const auto& s:{QStringLiteral("I"),QStringLiteral("J")}) {
            const auto key="marker"+s+"Id";
            const int remembered=previousEnds.value(key).toInt(-1);
            int id=ref("markers",remembered).isEmpty()?-1:remembered;
            if (id<0) for (const auto& v:markers) {
                const auto m=v.toObject();
                if (m.value("bodyId").toInt(-1)==value("body"+s+"Id").toInt(-1) &&
                    xyz(m["localPosition"])==xyz(value("local"+s))) {id=m["id"].toInt(-1);break;}
            }
            row[key]=id;
            syncBox(key);
        }
    } else {
        for (const auto& s:{QStringLiteral("I"),QStringLiteral("J")}) {
            const auto key="marker"+s+"Id";
            const auto m=ref("markers",row.value(key).toInt(-1));
            if (!m.isEmpty()) {
                previousEnds[key]=row.value(key);
                row["body"+s+"Id"]=m.value("bodyId").toInt(-1);
                row["local"+s]=m.value("localPosition").toObject();
            }
            row.remove(key);
            syncBox("body"+s+"Id");
            auto* p=picks["local"+s];
            QSignalBlocker guard(p);p->setCoordinate(xyz(row["local"+s]));
        }
    }
}

void CableEditor::change(const QString& key,const QJsonValue& v) {
    if (busy) return;
    if (key=="guideAxis") {guideAxis=v.toObject();return;}
    if (key=="guideBodyId") {guideBody=v.toInt(-1);return;}
    if (flex && MotionOcc::hasCableMaterialStations(row) &&
        ((key=="routeMode" && v!="Waypoints") || (key=="formulation" && v=="ANCFCable"))) {
        syncBox(key);
        auto* w=boxes.value(key);
        QToolTip::showText(w->mapToGlobal(w->rect().bottomLeft()),CableStation::fixedHint,w);
        return;
    }
    if (flex && MotionOcc::followsCableDisplay(row) && MotionOcc::editsCableDisplay(key) && v!=value(key)) {
        if (key=="sectionMode") setIndex(boxes.value(key),value(key).toVariant());
        else setNumber(key,value(key).toDouble());
        problem->setText(MotionOcc::cableContactHint());
        visible("cableIssue",true);
        return;
    }
    const auto old=row;
    {
        QScopedValueRollback<bool> lock(busy,true);
        if (flex && (key=="station_materialMode" || key=="station_materialStation")) {
            const bool setting=key=="station_materialMode";
            auto next=row;
            const auto issue=setting?MotionOcc::setCableStationMode(next,selected,v=="Fixed"):
                CableStation::changePosition(next,selected,v.toDouble());
            auto* w=fields.value(key);
            if (!issue.isEmpty()) {
                if (setting) syncBox(key); else setNumber(key,value(key).toDouble());
                QToolTip::showText(w->mapToGlobal(w->rect().bottomLeft()),issue,w);
                return;
            }
            row=next;
            const auto hint=CableStation::modeChangeHint(old,next);
            if (!hint.isEmpty()) {
                stretchMode="Length";
                syncBox("stretchMode");
                for (const auto* input:{"restLengthScale","preloadForce","referenceLength"}) setNumber(input,value(input).toDouble());
                QToolTip::showText(w->mapToGlobal(w->rect().bottomLeft()),hint,w);
            }
            writeStation(selected);
        } else if (local(key)) {
            auto items=stations();
            if (selected<0 || selected>=items.size()) return;
            auto item=items.at(selected).toObject();
            if (key=="station_clampMode" && v=="Free") item.remove("materialStation");
            item[key.mid(8)]=v;
            items.replace(selected,item);
            row[listKey]=items;
            writeStation(selected);
        } else if (key=="routeMode" && v=="Waypoints" && stations().isEmpty()) {
            addStation();return;
        } else if (key=="sectionMode") {
            selectSection(v.toString());
            if (MotionOcc::automaticCableSection(row)) setSectionDirection();
        } else if (key=="formulation" && v=="ANCFCable" && !compatibleWithCable()) {
            syncBox(key);return;
        } else if (key=="stretchMode") {
            const auto issue=MotionOcc::switchFlexibleCableDefinition(row,v.toString());
            if (!issue.isEmpty()) {
                syncBox(key);
                if (auto* w=boxes.value(key))
                    QToolTip::showText(w->mapToGlobal(w->rect().bottomLeft()),issue,w);
                return;
            }
            stretchMode=v.toString();
            setNumber("preloadForce",row.value("preloadForce").toDouble());
            setNumber("restLengthScale",row.value("restLengthScale").toDouble());
            if (stretchMode=="Length") setNumber("referenceLength",row.value("referenceLength").toDouble());
        } else if (key=="orientation") {
            if (v=="Auto") {
                if (row.contains("sectionYDirection")) explicitY=row.value("sectionYDirection").toObject();
                row.remove("sectionYDirection");
            } else {
                setSectionDirection();
            }
        } else if (key=="attachment") attachByMarker(v=="Markers");
        else {
            row[key]=v;
            if (flex && (key=="restLengthScale" || key=="preloadForce") && v!=old.value(key))
                row["stretchMode"]=stretchMode;
            if (key=="formulation" && MotionOcc::automaticCableSection(row)) setSectionDirection();
            if ((key=="contactMethod" && v=="Distributed") ||
                (key=="contactEnabled" && v.toBool() && row.value("contactMethod")=="Distributed")) {
                for (const auto* k:{"contactMaxSpacing","contactLineStiffness","contactLineDamping"})
                    if (!row.contains(k)) row.insert(k,value(k));
            }
            if (key=="contactEnabled" && v.toBool()) {
                for (const auto& k:{"contactRadius","contactStiffness"}) {
                    if (row.contains(k)) continue;
                    const auto initial=value(k);
                    row[k]=initial;
                    setNumber(k,initial.toDouble());
                }
            }
            if (key=="preloadMode") {
                row=old;
                if (!MotionOcc::switchCableLengthMode(row,v.toString(),installedLength,pulley)) {
                    auto* type=boxes.value(key);
                    if (type) {
                        const QSignalBlocker guard(type);
                        type->setCurrentIndex(type->findData(value(key).toString()));
                        QToolTip::showText(type->mapToGlobal(type->rect().center()),
                            "请先检查安装长度、刚度和当前原长。",type);
                    }
                }
                for (const auto* input:{"freeLength","preloadForce","initialSlack"})
                    setNumber(input,value(input).toDouble());
            }
            if (key=="bendingRigidityEIy" && value("formulation")=="ANCFCable") {
                row["bendingRigidityEIz"]=v;setNumber("bendingRigidityEIz",v.toDouble());
            }
        }
        refresh();
    }
    if (old!=row) update(old,row);
    if (key=="routeMode") highlightStation();
}

void CableEditor::refresh() {
    const QScopedValueRollback<bool> lock(busy,true);
    if (edgePreview) edgePreview->reset();
    if (sectionPicker) sectionPicker->reset();
    const bool markers=markerMode() && !flex && !pulley;
    for (const auto& s:{QStringLiteral("I"),QStringLiteral("J")}) {
        visible("body"+s+"Id",!markers && (!flex || value("endCondition"+s)!="Free"));
        visible("local"+s,!markers);
        visible("marker"+s+"Id",markers);
    }
    if (table) {
        const bool on=pulley || value("routeMode")=="Waypoints";
        visible(listKey+"_table",on);visible("stationButtons",on);
        const bool active=on && selected>=0;
        const int n=stations().size();
        up->setEnabled(selected>0);down->setEnabled(active && selected+1<n);
        erase->setEnabled(active && (!pulley || n>1));
        insert->setEnabled(!pulley || n<16);
        if (pulley) {
            const bool wheel=active && value("station_radius").toDouble()>0.;
            visible("station_bodyId",active);visible("station_center",active);visible("station_radius",active);
            visible("station_axis",wheel);visible("station_wrapSide",wheel);visible("station_keepWrap",wheel);
            visible("station_frictionCoeff",wheel && value("tensionMode")=="CapstanFriction");
            visible("station_slipTransitionMmS",wheel && value("tensionMode")=="CapstanFriction");
        } else {
            visible("station_point",active);visible("station_clampMode",active);
            const bool clamped=active && value("station_clampMode")!="Free";
            visible("station_bodyId",clamped);
            visible("station_materialMode",clamped);
            visible("station_materialStation",clamped);
            if (clamped) syncBox("station_materialMode");
            CableStation::syncChoices(row,boxes["station_materialMode"],boxes["stretchMode"],boxes["routeMode"]);
        }
    }
    if (flex) {
        const auto mode=value("sectionMode").toString();
        const bool direct=mode=="DirectRigidity",ancf=value("formulation")=="ANCFCable";
        const bool arch=value("routeMode")=="Arch";
        visible("archHeight",arch);visible("archDirection",arch);
        for (const auto* key:{"archOffsetI","archOffsetMid","archOffsetJ"}) visible(key,arch);
        visible("widthY",mode=="Rectangular");visible("thicknessZ",mode=="Rectangular");
        visible("outerDiameter",mode=="Circular");visible("innerDiameter",mode=="Circular");
        const bool oriented=mode!="Circular" && !ancf;
        visible("orientation",oriented);visible("sectionYDirection",oriented && row.contains("sectionYDirection"));
        for (auto k:{"density","poissonRatio","youngModulus"}) visible(k,!direct);
        for (auto k :{"visualDiameter","inspectionDiameter","axialRigidityEA","massPerLength","bendingRigidityEIy"}) visible(k,direct);
        visible("bendingRigidityEIz",direct && !ancf);visible("torsionRigidityGJ",direct && !ancf);
        visible("preloadForce",stretchMode=="Force");visible("restLengthScale",stretchMode=="Scale");
        visible("referenceLength",stretchMode=="Length");visible("equivalentRatio",stretchMode=="Length");
        const bool contact=value("contactEnabled").toBool();
        visible("fixContactRadius",MotionOcc::followsCableDisplay(row));
        const bool distributed=value("contactMethod")=="Distributed";
        for (auto k:{"contactBodyIds","contactMethod","contactRadius","contactFriction"}) visible(k,contact);
        for (auto k:{"contactStiffness","contactDamping"}) visible(k,contact && !distributed);
        for (auto k:{"contactMaxSpacing","contactLineStiffness","contactLineDamping"}) visible(k,contact && distributed);
        visible("contactDampingDepth",contact && value(distributed?"contactLineDamping":"contactDamping").toDouble()>0.);
        visible("contactTransitionSpeed",contact && value("contactFriction").toDouble()>0.);
        if (!row.contains("contactRadius")) setNumber("contactRadius",value("contactRadius").toDouble());
        auto* type=boxes["formulation"];
        if (auto* model=qobject_cast<QStandardItemModel*>(type->model())) {
            if (auto* item=model->item(type->findData("ANCFCable"))) {
                const bool pinned=MotionOcc::hasCableMaterialStations(row);
                item->setEnabled(!pinned && compatibleWithCable());
                item->setToolTip(pinned?CableStation::fixedHint:QStringLiteral("仅适用于圆形截面或两个方向抗弯刚度相同的索。"));
            }
        }
    } else {
        if (pulley) for (const auto& prefix:{QStringLiteral("winch"),QStringLiteral("endWinch")}) {
            const bool on=row.value(prefix+"PayoutEnabled").toBool(!row.value(prefix+"Payout").toArray().isEmpty());
            visible(prefix+"Interpolation",on);visible(prefix+"Range",on);
            if (auto* label=qobject_cast<QLabel*>(fields.value(prefix+"Range"))) {
                label->setText("—");label->setToolTip({});
            }
        }
        const bool free=value("preloadMode")=="FreeLength";
        visible("freeLength",free);visible("preloadForce",!free);visible("initialSlack",!free);
    }
    if (harness) {
        harness->sync();
        const auto branchEnd=row.value("harnessBranch").toObject().value("end").toString();
        for (const auto& side:{QStringLiteral("I"),QStringLiteral("J")}) {
            const bool editable=side!=branchEnd;
            picks.value("local"+side)->setEnabled(editable);
            boxes.value("endCondition"+side)->setEnabled(editable);
        }
    }
    refreshMeasurements();
}

void CableEditor::refreshMeasurements() {
    QString why;
    installedLength=0.;
    if (flex) {
        if (value("sectionMode")=="Circular" && value("innerDiameter").toDouble()>=value("outerDiameter").toDouble())
            why="内径须小于外径。";
        else if (value("routeMode")=="Waypoints" && stations().isEmpty()) why="请插入路径点。";
        else why=MotionOcc::cableDynamicStartIssue(row);
        if (why.isEmpty()) why=MotionOcc::cableAnalysisIssue(row);
        if (why.isEmpty()) why=MotionOcc::Harness::issue(data.value(group).toArray(),data.value("bodies").toArray(),row);
        MotionOcc::FlexibleCableLengths lengths;
        const auto issue=MotionOcc::flexibleCableLengths(row,lengths);
        if (value("routeMode")=="Waypoints" && selected>=0 && value("station_clampMode")!="Free") {
            const bool fixed=station().contains("materialStation");
            auto* w=numbers.value("station_materialStation");
            w->setReadOnly(!fixed);
            w->setToolTip(fixed?CableStation::manualHint:MotionOcc::cableMaterialHint(row));
            if (fixed) setNumber("station_materialStation",value("station_materialStation").toDouble());
            else if (issue.isEmpty() && lengths.materialStationMm.contains(selected))
                setNumber("station_materialStation",lengths.materialStationMm.value(selected));
            else {const QSignalBlocker guard(w);w->clear();}
        }
        restTotal->setText(issue.isEmpty()?QString::number(lengths.restMm,'g',8)+" mm":QStringLiteral("—"));
        restTotal->setToolTip(issue.isEmpty()?decimal(lengths.restMm)+" mm\n在初始状态与阻尼中设定。":issue);
        lengthBase->setText(issue.isEmpty()?QString::number(lengths.baseMm,'g',8)+" mm":QStringLiteral("—"));
        lengthBase->setToolTip(issue.isEmpty()?decimal(lengths.baseMm)+" mm\n"+MotionOcc::cableLengthBaseTip(row):issue);
        equivalentScale->setText(issue.isEmpty()?QString::number(lengths.ratio,'g',8):QStringLiteral("—"));
        equivalentScale->setToolTip(issue.isEmpty()?decimal(lengths.ratio)+"\n当前无应力原长除以换算基准。":issue);
        if (why.isEmpty()) {
            const auto bend=MotionOcc::initialCableBend(row);
            installedLength=bend.lengthMm;
            QString radius=bend.curved()?dim(1./bend.maxCurvature)+" mm":QStringLiteral("直线");
            const double limit=value("minimumBendRadius").toDouble();
            if (limit<=0.) radius+="  未设下限";
            else if (bend.violates(limit)) radius+="  超限";
            radiusText->setText(radius);
            radiusText->setToolTip(bend.curved()?decimal(1./bend.maxCurvature)+" mm":"直线段无有限弯曲半径。");
            visible("installedStation",bend.curved());
            if (bend.curved()) {
                stationText->setText(dim(bend.stationMm)+" mm");
                stationText->setToolTip(QString("全局坐标 (%1, %2, %3) mm")
                    .arg(decimal(bend.point.x()),decimal(bend.point.y()),decimal(bend.point.z())));
            }
        } else {
            radiusText->setText("—");radiusText->setToolTip(why);visible("installedStation",false);
        }
    } else if (pulley) {
        why=MotionOcc::pulleyMountIssue(row,data.value("bodies").toArray());
        if (why.isEmpty()) why=MotionOcc::pulleyPathIssue(row);
        if (why.isEmpty()) {
            std::vector<motion::MotionVector<>> points;
            MotionOcc::buildPulleyPreviewPolyline(row,points,&installedLength);
        }
    } else {
        const auto start=endpoint("I"),end=endpoint("J");
        if (start.isEmpty() || end.isEmpty()) why="请选择首端和末端的标记点。";
        else {
            const auto delta=[&](const QString& k){return start[k].toDouble()-end[k].toDouble();};
            installedLength=std::hypot(delta("x"),delta("y"),delta("z"));
            if (installedLength<=1.e-8) why="首尾两点重合，请重新指定端点。";
        }
    }
    if (why.isEmpty() && !flex) {
        const auto initial=MotionOcc::cableInstalledFreeLength(row,installedLength,pulley);
        if (!(initial>(pulley?1.e-3:1.e-6))) why="自由长度过短，请检查原长定义、刚度和初张力。";
        double lower=initial;
        if (pulley) for (const auto& prefix:{QStringLiteral("winch"),QStringLiteral("endWinch")}) {
            if (!row.value(prefix+"PayoutEnabled").toBool(!row.value(prefix+"Payout").toArray().isEmpty())) continue;
            MotionOcc::NativeWinchCurve curve;
            const auto issue=curve.configure(row,prefix=="endWinch");
            lower+=curve.minimumPayout();
            if (why.isEmpty()) why=issue;
            auto* label=qobject_cast<QLabel*>(fields.value(prefix+"Range"));
            if (label && issue.isEmpty()) {
                label->setText(dim(curve.minimumPayout())+" ～ "+dim(curve.maximumPayout())+" mm");
                label->setToolTip(decimal(curve.minimumPayout())+" ～ "+decimal(curve.maximumPayout())+" mm");
            }
            if (why.isEmpty() && lower<=1.e-3)
                why=QString("最大收绳量达到初始自由长度 %1 mm。请减少收绳量。").arg(dim(initial));
        }
    }
    lengthText->setText(installedLength>0.?dim(installedLength)+" mm":QStringLiteral("—"));
    lengthText->setToolTip(installedLength>0.?decimal(installedLength)+" mm":why);
    if (why.isEmpty() && flex && MotionOcc::followsCableDisplay(row))
        why=MotionOcc::cableContactHint();
    if (why.isEmpty() && flex && MotionOcc::automaticCableSection(row))
        why=MotionOcc::cableOrientationHint();
    problem->setText(why);
    visible("cableIssue",!why.isEmpty());
}

} // namespace

void buildCableEditor(const QString& group,const QJsonObject& original,const QJsonObject& data,
                      QVBoxLayout* layout,QList<QPointer<MechMainWindow::mPointPickerWidget>>& points,
                      QList<QPointer<MechMainWindow::mDirectionSelectorWidget>>& directions,CableUpdate update,CableFocus focus,CableRead readProject,CableEdgeAccess edge) {
    new CableEditor(group,original,data,layout,points,directions,std::move(update),std::move(focus),std::move(readProject),std::move(edge));
}
} // namespace MxMotionExt
