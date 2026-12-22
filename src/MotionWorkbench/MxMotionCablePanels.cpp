#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MxMotionCadPicking.h"
#include "NativePhysicalInput.h"
#include "Engine/NativeMotionCables.h"
#include "Engine/NativeCableDefaults.h"
#include "Engine/NativeCableInspection.h"
#include "MotionWinchTable.h"
#include "MotionCableSectionPicker.h"
#include "MotionCableEdgePreview.h"
#include "MotionCableStation.h"
#include "MotionCableRouting.h"
#include "MotionCableHarnessPanel.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include <QToolTip>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QKeyEvent>
#include <QMap>
#include <QPointer>
#include <initializer_list>
#include <utility>

#include <QAbstractItemView>
#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace MxMotionUi
{
    using namespace Detail;

    void MxMotionWorkbench::openFlexibleCableEditorPanel(int cableId)
    {
        auto* host = MechCommon::panelHostRef();
        if (!host || m_motionDoc.entity("flexibleCables", cableId).isEmpty()) return;
        host->unEditInfoWindow();
        const auto original = m_motionDoc.entity("flexibleCables", cableId);
        if (original.isEmpty()) return;

        m_activeEditCollection = "flexibleCables";
        m_activeEditEntityId = cableId;
        m_activePanelPickReceiver = nullptr;
        syncViewportSymbolsAndPostFrame();

        // 面板保留原始 JSON，不用控件显示值重建整条线。所有写入共用实时撤销入口。
        struct Editor final : QObject
        {
            using Fold = MechMainWindow::FoldSection;
            using Point = MxUi::MxPointPickerWidget;
            using Axis = MxUi::MxDirectionPickerWidget;
            using Body = MxMotionBodyPickerWidget;
            using Number = MxFunctions::mCalcLineEdit;
            using Metrics = MxFunctions::UiMetrics;
            using Options = std::initializer_list<std::pair<const char*,const char*>>;
            enum Range { Signed, Nonnegative, Positive };

            QPointer<MxMotionWorkbench> wb;
            MxUi::MxActionPanelFrame* panel;
            const QString group = "flexibleCables";
            const int id;
            QJsonObject row, defaults, savedY;
            MxMotionExt::MotionCableSectionPicker* sectionPicker=nullptr;
            MxMotionExt::CableHarness::Panel* harness=nullptr;
            QJsonObject guideAxis{{"x",0},{"y",0},{"z",1}};
            int guideBody=-1;
            bool busy = true, closed = false;
            QLabel *lengthBase=nullptr,*equivalentScale=nullptr;
            int index = -1;
            QMap<QString,QComboBox*> boxes;
            QMap<QString,Number*> numbers;
            QMap<QString,Body*> bodies;
            QMap<QString,Point*> points;
            QMap<QString,Axis*> axes;
            QMap<QLineEdit*,Point*> coordinates;
            QMap<QWidget*,Fold*> sections;
            QCheckBox *enabled = nullptr, *contact = nullptr;
            QSpinBox* count = nullptr;
            QLabel *health = nullptr, *message = nullptr;
            QTableWidget* table = nullptr;
            QListWidget* targets = nullptr;
            QWidget *operations = nullptr;
            QPushButton *up = nullptr, *down = nullptr, *erase = nullptr, *pickEdge = nullptr, *lockRadius = nullptr;
            std::vector<QVector3D> candidate;
            MxMotionExt::MotionCableEdgePreview* edgePreview=nullptr;
            QPointer<MxMotionExt::CableRouting::Editor> routing;
            QList<QPointer<Fold>> pausedSections;
            int edgeEpoch=0;

            Editor(MxMotionWorkbench* owner, MxUi::MxActionPanelFrame* frame, int cable, const QJsonObject& initial)
                : QObject(frame), wb(owner), panel(frame), id(cable), row(initial),
                  defaults(MotionOcc::cableFieldDefaults(group,initial)),
                  savedY(initial.value("sectionYDirection").toObject())
            {
                index = stations().isEmpty() ? -1 : 0;
                build();
                reload();
                panel->setTeardownCallback([this] {
                    if (closed) return;
                    if (routing) routing->reset();
                    closed = true;
                    edgePreview->reset();
                    MxUi::MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(panel);
                    if (!ownsEntity()) return;
                    wb->clearPanelTransientHighlights();
                    wb->m_activeEditCollection.clear();
                    wb->m_activeEditEntityId = -1;
                    wb->syncViewportSymbolsAndPostFrame();
                });
            }

            bool ownsEntity() const {
                return wb && wb->m_activeEditCollection==group && wb->m_activeEditEntityId==id;
            }
            bool ready() {
                if (busy || closed || !ownsEntity()) return false;
                const auto current=wb->m_motionDoc.entity(group,id);
                if (current==row) return true;
                if (current.isEmpty()) {panel->notifyTeardown();return false;}
                // 撤销或其他入口已改写同一对象时，先校正行号和坐标，禁止旧拾取写到另一夹点。
                row=current;
                index=stations().isEmpty() ? -1 : 0;
                savedY=row.value("sectionYDirection").toObject();
                reload();
                note("线缆已从工程重新载入，请核对当前选择。");
                return false;
            }
            QJsonArray stations() const {return row.value("waypoints").toArray();}
            QJsonObject station() const {
                const auto list=stations();
                return index>=0 && index<list.size() ? list.at(index).toObject() : QJsonObject{};
            }
            QJsonValue value(const QString& key) const {
                if (key=="guideAxis") return guideAxis;
                if (key=="guideBodyId") return guideBody;
                if (key=="orientation") return row.contains("sectionYDirection") ? "User" : "Auto";
                if (key=="stretchMode") return MotionOcc::flexibleCableDefinition(row);
                if (key=="materialMode") return station().contains("materialStation")?"Fixed":"Auto";
                if (key=="materialStation") return station().value(key);
                if (key=="clampMode") return station().value(key).toString("Free");
                if (key=="bodyId" || key=="point") return station().value(key);
                if (row.contains(key)) return row.value(key);
                if (key=="contactRadius") return MotionOcc::computeCableSectionProps(row).visualRadiusMm;
                if (key=="localJ") return makeVec3Json(100.,0.,0.);
                return defaults.value(key);
            }
            static QString fmt(double n) {return QString::number(n,'g',8);}
            static bool finite(const QVector3D& v) {
                return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
            }
            QString bodyName(int bid) const {
                if (bid<0) return "大地";
                auto b=wb->m_motionDoc.entity("bodies",bid);
                if (b.isEmpty()) return QString("缺失引用 #%1").arg(bid);
                return b.value("name").toString(QString("运动体 #%1").arg(bid));
            }
            Fold* section(const QString& title,bool open=true) {
                auto* f=new Fold(title,panel->bodyWidget(),QColor(),open);
                panel->addSection(f);
                return f;
            }
            void field(Fold* f,QWidget* w,const QString& key,const QString& title={},const QString& tip={}) {
                w->setObjectName("mxCable_"+key);
                if (!tip.isEmpty()) w->setToolTip(tip);
                w->setMinimumWidth(0);
                w->setSizePolicy(QSizePolicy::Ignored,w->sizePolicy().verticalPolicy());
                if (title.isEmpty()) f->addRow(w); else f->addRow(title,w);
                sections.insert(w,f);
            }
            void showField(QWidget* w,bool on) {
                if (!on) MxUi::MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(w);
                sections.value(w)->setRowVisible(w,on);
            }
            QLabel* label(Fold* f,const QString& key) {
                auto* l=new QLabel(f);
                l->setTextFormat(Qt::PlainText);l->setWordWrap(true);
                field(f,l,key);
                return l;
            }
            void note(const QString& text) {
                message->setText(text);
                showField(message,!text.isEmpty());
                sections.value(message)->refreshLayout();
            }
            void choice(Fold* f,const QString& key,const QString& title,Options items,const QString& tip={}) {
                auto* box=new QComboBox(f);
                box->setMinimumContentsLength(1);
                box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                for (const auto& pair:items) box->addItem(QString::fromUtf8(pair.second),QString::fromLatin1(pair.first));
                boxes.insert(key,box);
                field(f,box,key,title,tip);
                connect(box,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,box,key](int i) {
                    if (i>=0 && ready()) change(key,box->currentData().toString());
                });
            }
            void syncChoice(const QString& key) {
                auto* box=boxes.value(key);
                const auto x=value(key).toString();
                const QSignalBlocker guard(box);
                int i=box->findData(x);
                if (i<0) {box->addItem("未知选项 "+x,x);i=box->count()-1;}
                box->setCurrentIndex(i);
            }
            void number(Fold* f,const QString& key,const QString& title,const QString& unit,
                        Range range=Nonnegative,const QString& tip={}) {
                const auto mode=range==Positive ? Number::CalcMode::NoEmptyAndPositive :
                    range==Nonnegative ? Number::CalcMode::NonNegative : Number::CalcMode::Standard;
                auto* w=new Number(mode,f);
                w->setUnit(unit);
                if (key=="poissonRatio") w->setMaximum(std::nextafter(.5,0.));
                numbers.insert(key,w);
                field(f,w,key,title,tip);
                connect(w,&QLineEdit::editingFinished,this,[this,w,key] {
                    if (!ready() || (key=="materialStation" && w->isReadOnly()) || !w->isValid() || w->text().trimmed().isEmpty()) return;
                    const double x=w->value();
                    if (!std::isfinite(x) || x==value(key).toDouble()) return;
                    if (key=="referenceLength") {
                        auto proposed=row;
                        proposed[key]=x;
                        MotionOcc::FlexibleCableLengths lengths;
                        const auto why=MotionOcc::flexibleCableLengths(proposed,lengths);
                        if (!why.isEmpty()) {
                            const QSignalBlocker guard(w);
                            w->setValue(value(key).toDouble());
                            QToolTip::showText(w->mapToGlobal(w->rect().bottomLeft()),why,w);
                            note(why);
                            return;
                        }
                    }
                    if (key=="restLengthScale" && x<=.05) {
                        const QSignalBlocker guard(w);
                        w->setValue(value(key).toDouble());
                        note("原长比须大于 0.05，已保留原值。");
                        return;
                    }
                    change(key,x);
                });
            }
            void body(Fold* f,const QString& key,const QString& title,BodyPickerRole role) {
                auto* b=new Body(wb.data(),role,"大地",value(key).toInt(-1),false,f);
                b->setComboObjectName("mxCable_"+key+"Combo");
                field(f,b,key,title,"选择安装体，再拾取安装点。大地固定在全局坐标系。");
                bodies.insert(key,b);
                connect(b,&Body::bodyIdChanged,this,[this,key](int bid) {
                    if (ready() && bid!=value(key).toInt(-1)) change(key,bid);
                });
            }
            void syncBody(const QString& key) {
                auto* body=bodies.value(key);
                const int bid=value(key).toInt(-1);
                const QSignalBlocker guard(body);
                auto* box=body->comboBox();
                const QSignalBlocker guardBox(box);
                if (box->findData(bid)<0) box->addItem(bodyName(bid),bid);
                body->setBodyId(bid,false);
            }

            static QStringList parts(QString text) {
                text=text.trimmed().replace("，",",").replace("；",",").replace(';',',');
                return text.contains(',') ? text.split(',') : text.simplified().split(' ');
            }
            // 用传给复合控件的原始文本读双精度坐标，不用 QVector3D 的单精度值反写旧工程。
            static bool parsePoint(const QString& text,QJsonObject& result) {
                const auto tokens=parts(text);
                if (tokens.size()!=3) return false;
                double a[3]={};
                for (int j=0;j<3;++j) {
                    QString error;
                    const auto token=tokens[j].trimmed();
                    if (token.isEmpty() || (!Number::calculate(token,a[j]) &&
                            !MotionOcc::parsePhysicalValue(token,"mm",a[j],error))) return false;
                    if (!std::isfinite(a[j]) || std::abs(a[j])>std::numeric_limits<float>::max()) return false;
                }
                result=makeVec3Json(a[0],a[1],a[2]);
                return true;
            }
            static QJsonObject position(const QJsonValue& src) {
                if (src.isObject()) return src.toObject();
                const auto a=src.toArray();
                return a.size()==3 ? makeVec3Json(a[0].toDouble(),a[1].toDouble(),a[2].toDouble()) :
                                     makeVec3Json(0.,0.,0.);
            }
            static void displayPoint(Point* w,const QJsonObject& p) {
                w->setPreciseCoordinate(p.value("x").toDouble(),p.value("y").toDouble(),p.value("z").toDouble());
            }
            void applyPoint(const QString& key,const QJsonObject& xyz) {
                const auto old=position(value(key));
                auto next=old;
                for (const auto* k:{"x","y","z"}) next[k]=xyz.value(k);
                if (next!=old) change(key,next);
            }
            bool eventFilter(QObject* obj,QEvent* event) override {
                auto* line=qobject_cast<QLineEdit*>(obj);
                if (busy || closed || !line || !line->isModified()) return false;
                if (event->type()==QEvent::KeyPress) {
                    const int k=static_cast<QKeyEvent*>(event)->key();
                    if (k!=Qt::Key_Return && k!=Qt::Key_Enter) return false;
                } else if (event->type()!=QEvent::FocusOut) return false;
                if (auto* p=coordinates.value(line)) {
                    if (!ready()) return false;
                    const auto key=points.key(p);
                    QJsonObject xyz;
                    if (!parsePoint(line->text(),xyz)) {
                        displayPoint(p,position(value(key)));
                        note("坐标未修改。请输入三个有限长度，用逗号分隔，默认单位为 mm。");
                    } else {
                        // setText 会清除输入框的编辑状态。在焦点转移前完成毫米换算和写入。
                        displayPoint(p,xyz);
                        p->clearPickBadge();
                        QPointer<QLineEdit> alive(line);
                        applyPoint(key,xyz);
                        if (!alive) return true;
                    }
                }
                return false;
            }
            void point(Fold* f,const QString& key,const QString& title) {
                auto* p=new Point(title+" (mm)","拾取",f);
                field(f,p,key,{},"初始安装姿态的全局坐标。用逗号分隔 X、Y、Z，拾点不改变安装体。");
                points.insert(key,p);
                connect(p,&Point::pickerActivated,this,[this]{if (edgePreview) edgePreview->reset();});
                auto* input=p->findChild<QLineEdit*>();
                if (input) {coordinates.insert(input,p);input->installEventFilter(this);}
                connect(p,&Point::coordinateChanged,this,[this,key,input](const QVector3D& v) {
                    if (!ready()) return;
                    QJsonObject xyz;
                    if (!finite(v) || (input && !parsePoint(input->text(),xyz))) {
                        displayPoint(points.value(key),position(value(key)));
                        note("坐标无效，请重新输入或拾取。");
                        return;
                    }
                    if (!input) xyz=makeVec3Json(v);
                    applyPoint(key,xyz);
                });
            }
            void axis(Fold* f,const QString& key,const QString& title,const QString& tip) {
                auto* w=new Axis(title,false,QString(),QString(),f);
                field(f,w,key,{},tip);
                axes.insert(key,w);
                if (auto* reverse=w->findChild<QToolButton*>()) {
                    connect(reverse,&QToolButton::pressed,w,[w]{w->setProperty("axisFlip",true);});
                    connect(reverse,&QToolButton::released,w,[w]{w->setProperty("axisFlip",false);});
                }
                connect(w,&Axis::directionChanged,this,[this,w,key](const QVector3D& v) {
                    if (!ready()) return;
                    if (!finite(v) || v.lengthSquared()<=1.e-8f) {note("方向不能为零。");return;}
                    auto xyz=position(value(key));
                    if (w->property("axisFlip").toBool() && !readVec3Json(xyz).isNull()) {
                        for (const auto* k:{"x","y","z"}) xyz[k]=-xyz.value(k).toDouble();
                    } else {
                        if (readVec3Json(value(key)).normalized()==v.normalized()) return;
                        xyz["x"]=v.x();xyz["y"]=v.y();xyz["z"]=v.z();
                    }
                    change(key,xyz);
                });
            }
            void syncAxis(const QString& key) {
                auto* w=axes.value(key);
                const QSignalBlocker guard(w);
                const auto d=readVec3Json(value(key),key=="sectionYDirection" ? QVector3D(0,1,0) : QVector3D(0,0,1));
                w->setProperty("mxDirectionReference",QVariant::fromValue(d));
                const int components=int(d.x()!=0.f)+int(d.y()!=0.f)+int(d.z()!=0.f);
                if (components>1) w->setDirectionVectorMode(d); else w->setDirection(d);
            }

            QWidget* buttons(Fold* f,const QString& key) {
                auto* strip=new QWidget(f);
                auto* h=new QHBoxLayout(strip);
                h->setContentsMargins(0,0,0,0);h->setSpacing(Metrics::baseG());
                field(f,strip,key);
                return strip;
            }
            QPushButton* button(QWidget* strip,const QString& key,const QString& title,const QString& hint) {
                auto* b=new QPushButton(title,strip);
                MxMotionExt::styleCableRowAction(b);
                b->setObjectName("mxCable_"+key);b->setToolTip(hint);
                static_cast<QHBoxLayout*>(strip->layout())->addWidget(b,1);
                return b;
            }
            void buildRouting(Fold* f) {
                using namespace MxMotionExt;
                using V=CableRoutingView::Vec;
                using Marks=CableRoutingView::Marks;
                CableRouting::Services service;
                QPointer<MxRender::MxBgfxViewport> vp=wb->m_host.primaryViewport;
                service.view.surface=vp.data();
                service.view.project=[vp](const V& p,QPointF& at) {
                    if (!vp) return false;
                    const auto ratio=vp->devicePixelRatioF();
                    if (!vp->camera().worldToScreen(QVector3D(float(p[0]),float(p[1]),float(p[2])),
                            qRound(vp->width()*ratio),qRound(vp->height()*ratio),at,nullptr,
                            MxRender::MxBgfxContext::instance().homogeneousDepth())) return false;
                    at/=ratio;
                    return std::isfinite(at.x()) && std::isfinite(at.y());
                };
                service.view.ray=[vp](const QPointF& at,V& eye,V& dir) {
                    if (!vp) return false;
                    const auto ratio=vp->devicePixelRatioF();
                    QVector3D o,d;
                    vp->camera().screenRay(float(at.x()*ratio),float(at.y()*ratio),
                        qRound(vp->width()*ratio),qRound(vp->height()*ratio),o,d,
                        MxRender::MxBgfxContext::instance().homogeneousDepth());
                    eye={o.x(),o.y(),o.z()};dir={d.x(),d.y(),d.z()};
                    return true;
                };
                service.view.parts=[this](const std::vector<int>& parts,QString& issue) {
                    if (closed || !ownsEntity() || wb->isAnimationPlaying()) {
                        issue="请切回当前装配后再布线。";return CableRoutingView::Parts{};
                    }
                    return MxMotionCore::MxNextMotionBridge::cableRoutingParts(wb->m_host.assemblyDoc,wb->m_motionDoc,parts,issue);
                };
                service.view.scenarios=[this] {
                    return !closed && ownsEntity()?wb->m_motionDoc.collection("scenarios"):QJsonArray{};
                };
                service.view.draw=[this](const QJsonObject& draft,const Marks& points,int selected,const Marks& warning,
                                         const CableRoutingView::Shape& solved,CableRoutingView::Layer layer) {
                    if (!ownsEntity() || closed || (!draft.isEmpty() && wb->isAnimationPlaying())) return;
                    wb->m_cableRouteDraft=draft;
                    wb->m_cableRouteShape=solved;
                    wb->m_cableRouteBendWarning=layer==CableRoutingView::Layer::BendWarning;
                    wb->m_cableRouteEnvelope=layer==CableRoutingView::Layer::ToleranceEnvelope;
                    wb->syncViewportSymbolsAndPostFrame();
                    if (draft.isEmpty()) {
                        if (!busy && !wb->isAnimationPlaying()) evaluate({});
                        return;
                    }
                    std::vector<MxRender::TransientPointMarker3D> marks;
                    for (int i=0;i<points.size();++i) {
                        const bool endpoint=i==0 || i+1==points.size();
                        const auto color=i==selected?QColor(0,158,172):i==0?QColor(232,55,53):
                                         endpoint?QColor(43,107,219):QColor(47,92,157);
                        marks.push_back({points[i],color,i==selected?8.f:endpoint?6.f:5.f});
                    }
                    for (const auto& p:warning) marks.push_back({p,QColor(219,51,38),6.f});
                    wb->setPanelTransientMarkers(marks,{});
                };
                auto* picker=new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly,true,false,false,f);
                picker->bindSceneSelection(wb->m_host.selectionState);
                picker->setPromptText("选取避让零件");
                service.picker=picker;
                service.selected=[picker] {
                    std::vector<int> parts;
                    for (const auto& hit:picker->hits()) if (hit.instanceNodeId) parts.push_back(int(hit.instanceNodeId));
                    return parts;
                };
                service.picking=[picker]{return MxUi::MxPickTargetHub::instance().isActiveOwner(picker);};
                service.pick=[picker](bool on) {
                    if (on) picker->activatePick();
                    else if (MxUi::MxPickTargetHub::instance().isActiveOwner(picker)) picker->deactivatePick();
                };
                service.number=[](QWidget* parent,bool nonnegative) {
                    auto* w=new Number(nonnegative?Number::CalcMode::NonNegative:Number::CalcMode::Standard,parent);
                    w->setMinimumWidth(0);
                    w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
                    w->setUnit("mm");
                    return w;
                };
                service.set=[](QLineEdit* w,double x){static_cast<Number*>(w)->setValue(x);};
                service.value=[](QLineEdit* w,double& x) {
                    auto* e=static_cast<Number*>(w);x=e->value();return e->isValid();
                };
                service.current=[this, vp]()->QJsonObject {
                    if (closed || busy || !ownsEntity() || wb->isAnimationPlaying() || wb->m_host.primaryViewport!=vp.data()) return {};
                    return wb->m_motionDoc.entity(group,id)==row?row:QJsonObject{};
                };
                service.verify=[this](const QJsonObject& next)->QString {
                    if (closed || !ownsEntity() || wb->isAnimationPlaying()) return "请在建模视口重新打开线缆。";
                    return MotionOcc::flexibleMountIssue(next,wb->m_motionDoc);
                };
                service.replace=[this](const QJsonObject& next) {
                    if (!ready()) return;
                    index=next.value("waypoints").toArray().isEmpty()?-1:0;
                    commit(next,true,true);
                };
                service.coupledIssue=[this]()->QString {
                    const auto lines=wb->m_motionDoc.collection(group);
                    if (MotionOcc::Harness::coupled(row,lines))
                        return "该线参与分支、导向或接触。请用整机求解查看受载形状和夹具力。单线试算需先解除相关连接。";
                    return {};
                };
                service.focus=[this,f](bool on) {
                    if (on) {
                        edgePreview->reset();sectionPicker->reset();
                        MxUi::MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(panel);
                        wb->clearPanelTransientHighlights();
                        for (auto* w:panel->bodyWidget()->findChildren<Fold*>()) if (w!=f && !w->isHidden()) {
                            pausedSections.append(w);w->hide();
                        }
                    } else {
                        for (auto& w:pausedSections) if (w) w->show();
                        pausedSections.clear();
                    }
                };
                routing=new CableRouting::Editor(f,std::move(service));
                connect(picker,&MxUi::MxTopoPickRowWidget::hitsChanged,routing,&CableRouting::Editor::partsChanged);
            }

            void build() {
                buildRouting(section("路径设计"));
                auto* base=section("柔性线缆");
                enabled=new QCheckBox("参与求解",base);
                field(base,enabled,"enabled");
                connect(enabled,&QCheckBox::toggled,this,[this](bool on){if (ready()) change("enabled",on);});
                health=label(base,"health");
                number(base,"minimumBendRadius","半径下限","mm",Nonnegative,"零表示未设限值。按中心线最小弯曲半径检查。");
                message=label(base,"issue");
                for (const QString s:{QString("I"),QString("J")}) {
                    const auto name=s=="I" ? QString("首端") : QString("末端");
                    auto* f=section(name+" "+s);
                    choice(f,"endCondition"+s,"连接方式",{{"Clamped","固接"},{"Pinned","铰接"},{"Free","自由"}},
                           "固接约束位置和姿态，索单元仅附加切向约束。铰接只固定位置，自由端不连接运动体。");
                    body(f,"body"+s+"Id","安装体",s=="I"?BodyPickerRole::ActionPrimary:BodyPickerRole::BaseSecondary);
                    point(f,"local"+s,name+"位置");
                }
                auto* route=section("布线路径");
                choice(route,"routeMode","路径形式",{{"Straight","直线"},{"Arch","拱形"},{"Waypoints","经路径点"}});
                number(route,"archHeight","拱高","mm",Signed,"负值使弯拱反向。");
                axis(route,"archDirection","拱起方向","使用垂直于首尾连线的分量。不能与连线平行。");
                if (row.contains("archOffsetMid")) {
                    number(route,"archOffsetI","1/4 处偏移","mm",Signed,"相对原始拱形，沿拱起方向的增量。位置按首尾连线的比例确定，端部切向不变。");
                    number(route,"archOffsetMid","中点偏移","mm",Signed,"中点实际拱高等于拱高与中点偏移之和。");
                    number(route,"archOffsetJ","3/4 处偏移","mm",Signed,"相对原始拱形，沿拱起方向的增量。三项均设为零可恢复原始拱形。");
                }
                buildEdge(route);
                buildStations(route);
                auto* sec=section("截面与材料",false);
                sectionPicker=new MxMotionExt::MotionCableSectionPicker(sec,id,[this]()->QJsonObject {
                    if (closed || !ownsEntity()) return {};
                    QJsonArray materials;
                    if (wb->m_host.assemblyDoc) {
                        for (const auto& mat:wb->m_host.assemblyDoc->materials()) {
                            const auto item=MotionOcc::CableSectionUse::material(int(mat.materialId),mat.name,
                                mat.youngModulusMPa,mat.poissonRatio,mat.densityKgPerMm3);
                            if (!item.isEmpty()) materials.append(item);
                        }
                    }
                    return {{"flexibleCables",wb->m_motionDoc.collection(group)},{"materials",materials}};
                },[this](const QJsonObject& before,const QJsonObject& next) {
                    if (!ready() || row!=before || next==before) return false;
                    QPointer<Editor> guard(this);
                    commit(next);
                    return guard && !closed && row==next;
                },[sec]{sec->refreshLayout();});
                sec->addRow(sectionPicker);
                choice(sec,"sectionMode","截面定义",{{"Circular","圆形"},{"Rectangular","矩形"},{"DirectRigidity","直接输入刚度"}});
                number(sec,"outerDiameter","外径","mm",Positive);
                number(sec,"innerDiameter","内径","mm",Nonnegative,"实心填零，内径须小于外径。");
                number(sec,"widthY","宽度 Y","mm",Positive);
                number(sec,"thicknessZ","厚度 Z","mm",Positive);
                number(sec,"visualDiameter","显示直径","mm",Positive,"用于绘制截面。启用接触时请核对接触半径。");
                number(sec,"inspectionDiameter","检查外径","mm",Nonnegative,"含护套的圆形外径，用于净距和运动包络。填 0 表示未指定。接触力仍按接触半径计算。");
                choice(sec,"orientation","截面方向",{{"Auto","自动"},{"User","指定 Y 轴"}});
                axis(sec,"sectionYDirection","首端 Y 方向","X 沿首端切向，Y 的法平面投影为宽向。反向不交换首末端。");
                number(sec,"youngModulus","弹性模量","MPa",Positive);
                number(sec,"poissonRatio","泊松比","1",Nonnegative,"允许范围为 0 至小于 0.5。");
                number(sec,"density","密度","kg/m³",Positive);
                number(sec,"axialRigidityEA","轴向 EA","N",Positive);
                number(sec,"bendingRigidityEIy","抗弯 EIy","N·mm²",Nonnegative,"索单元同步设置两个方向的抗弯刚度。");
                number(sec,"bendingRigidityEIz","抗弯 EIz","N·mm²");
                number(sec,"torsionRigidityGJ","抗扭 GJ","N·mm²",Positive);
                number(sec,"massPerLength","线密度","kg/m",Positive);
                auto* mesh=section("单元与离散",false);
                choice(mesh,"formulation","单元类型",{{"CorotationalBeam","共旋梁"},{"ANCFCable","ANCF 索"}},
                       "共旋梁考虑弯扭。索单元不传扭矩，要求两个方向抗弯刚度相同。");
                choice(mesh,"discretizationMode","单元分布",{{"Uniform","均匀"},{"CurvatureAdaptive","曲率自适应"}});
                count=new QSpinBox(mesh);count->setRange(2,64);count->setKeyboardTracking(false);
                field(mesh,count,"elementCount","单元数","每个夹持点使用一个独立的内部节点。");
                connect(count,qOverload<int>(&QSpinBox::valueChanged),this,[this](int n){if (ready()) change("elementCount",n);});
                auto* stress=section("初始状态与阻尼",false);
                choice(stress,"dynamicStart","动力学初态",{{"Installed","安装姿态"},{"Equilibrium","自重平衡"}},
                       MotionOcc::cableDynamicStartHint());
                choice(stress,"stressFreeState","自然形状",{{"Assembled","安装形状"},{"Straight","直线"}},
                       "选择安装形状时，以安装曲率为无弯曲应力的基准。选择直线时，初始弯曲会产生弯矩。");
                choice(stress,"stretchMode","原长定义",{{"Force","按预张力"},{"Scale","按原长比"},{"Length","按原长"}},
                       "切换方式时保留无应力原长。改线后要保持总原长，请选按原长。原长大于换算基准时不能切为按预张力。");
                number(stress,"preloadForce","预张力","N");
                number(stress,"restLengthScale","原长比","1",Positive,"原长除以换算基准。须大于 0.05。");
                number(stress,"referenceLength","原长","mm",Positive,"无应力时各单元原长之和。移动端点或夹具后保持总长，按新的单元弦长比例分配。");
                lengthBase=new QLabel(stress);
                field(stress,lengthBase,"lengthBase","换算基准");
                equivalentScale=new QLabel(stress);
                field(stress,equivalentScale,"equivalentRatio","等效原长比","当前无应力原长除以换算基准。");
                number(stress,"rayleighAlpha","质量系数 α","1/s");
                number(stress,"rayleighBeta","刚度系数 β","s");
                buildContact();
                buildHarness();
            }

            void buildStations(Fold* f) {
                table=new QTableWidget(0,3,f);
                table->setHorizontalHeaderLabels({"序号","约束","安装体"});
                table->setSelectionMode(QAbstractItemView::SingleSelection);
                table->setSelectionBehavior(QAbstractItemView::SelectRows);
                table->setEditTriggers(QAbstractItemView::NoEditTriggers);
                table->setWordWrap(false);table->verticalHeader()->hide();
                table->horizontalHeader()->setMinimumSectionSize(Metrics::baseH());
                table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
                table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
                table->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Stretch);
                table->verticalHeader()->setDefaultSectionSize(Metrics::baseH());
                field(f,table,"waypoints",{},"按首端到末端排列。选择一行后可拾取位置、设置约束和安装体。");
                operations=buttons(f,"stationTools");
                auto* insert=button(operations,"insert","插入","在所选点与下一点之间插入路径点");
                erase=button(operations,"erase","删除","仅删除当前行。删完最后一点后使用直线。");
                up=button(operations,"up","上移","向首端移动一行");
                down=button(operations,"down","下移","向末端移动一行");
                point(f,"point","路径点");
                choice(f,"clampMode","约束",{{"Free","无约束"},{"Pinned","铰接"},{"Clamped","固接"}},
                       "无约束仅影响初始路线。铰接约束位置，固接另约束截面姿态或索的切向。");
                body(f,"bodyId","安装体",BodyPickerRole::ReferenceAux);
                choice(f,"materialMode","材料位置",{{"Auto","按比例分配"},{"Fixed","按原长指定"}},MotionOcc::cableMaterialHint(row));
                number(f,"materialStation","距首端原长","mm",Nonnegative,MxMotionExt::CableStation::manualHint);
                connect(table,&QTableWidget::currentCellChanged,this,[this](int i,int,int,int) {
                    if (i<0 || i==index || !ready() || i>=stations().size()) return;
                    busy=true;index=i;syncStation();refresh();busy=false;
                });
                connect(insert,&QPushButton::clicked,this,[this] {if (ready()) insertPoint();});
                connect(erase,&QPushButton::clicked,this,[this] {
                    if (!ready()) return;
                    auto list=stations();
                    if (index<0 || index>=list.size()) return;
                    list.removeAt(index);
                    replace(list,std::min(index,list.size()-1));
                });
                connect(up,&QPushButton::clicked,this,[this]{movePoint(-1);});
                connect(down,&QPushButton::clicked,this,[this]{movePoint(1);});
            }
            void insertPoint() {
                auto list=stations();
                const int at=std::clamp(index+1,0,list.size());
                const auto left=position(at==0 ? value("localI") : list.at(at-1).toObject().value("point"));
                const auto right=position(at==list.size() ? value("localJ") : list.at(at).toObject().value("point"));
                QJsonObject mid;
                for (const auto* k:{"x","y","z"}) mid[k]=.5*left.value(k).toDouble()+.5*right.value(k).toDouble();
                list.insert(at,QJsonObject{{"point",mid},{"bodyId",-1},{"clampMode","Free"}});
                replace(list,at);
            }
            void movePoint(int delta) {
                if (!ready()) return;
                auto list=stations();
                const int to=index+delta;
                if (index<0 || index>=list.size() || to<0 || to>=list.size()) return;
                const auto entry=list.takeAt(index);
                list.insert(to,entry);
                replace(list,to);
            }
            void replace(const QJsonArray& list,int target) {
                auto next=row;
                next["waypoints"]=list;
                next["routeMode"]=list.isEmpty() ? "Straight" : "Waypoints";
                const auto why=MotionOcc::stationDefinitionIssue(next);
                if (!why.isEmpty()) {note(why);QToolTip::showText(table->mapToGlobal(table->rect().bottomLeft()),why,table);return;}
                index=target;
                commit(next,true);
            }
            void writeRow(int i) {
                const auto item=stations().at(i).toObject();
                const auto mode=item.value("clampMode").toString("Free");
                const auto title=mode=="Free" ? QString("无约束") : mode=="Pinned" ? QString("铰接") :
                                 mode=="Clamped" ? QString("固接") : QString("未知");
                const auto p=position(item.value("point"));
                auto tip=QString("路径点 %1  (%2, %3, %4) mm").arg(i+1)
                    .arg(fmt(p.value("x").toDouble()),fmt(p.value("y").toDouble()),fmt(p.value("z").toDouble()));
                if (item.contains("materialStation"))
                    tip+=QString("\n距首端原长 %1 mm").arg(QString::number(item.value("materialStation").toDouble(),'g',15));
                const QStringList cells={QString::number(i+1),title,mode=="Free" ? QString("—") : bodyName(item.value("bodyId").toInt(-1))};
                for (int j=0;j<cells.size();++j) {
                    auto* cell=table->item(i,j);
                    if (!cell) {cell=new QTableWidgetItem;table->setItem(i,j,cell);}
                    cell->setText(cells[j]);cell->setToolTip(tip+"\n"+cells[j]);
                }
            }
            void syncPoint(const QString& key) {
                auto* widget=points.value(key);
                widget->deactivatePick();
                widget->clearPickBadge();
                displayPoint(widget,position(value(key)));
            }
            void syncStation() {
                MxUi::MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(bodies["bodyId"]);
                syncPoint("point");syncChoice("clampMode");syncChoice("materialMode");syncBody("bodyId");
            }
            void syncRows() {
                const QSignalBlocker guard(table);
                table->setRowCount(stations().size());
                table->setFixedHeight(table->horizontalHeader()->sizeHint().height()+table->verticalHeader()->defaultSectionSize()*
                                      std::clamp(table->rowCount(),1,4)+2*table->frameWidth()+2);
                for (int i=0;i<table->rowCount();++i) writeRow(i);
                if (index>=0) table->setCurrentCell(index,0);
                syncStation();
            }

            void buildEdge(Fold* f) {
                using Preview=MxMotionExt::MotionCableEdgePreview;
                pickEdge=new QPushButton("从 CAD 边线提取路径",f);
                pickEdge->setCheckable(true);
                Preview::Services service;
                service.current=[this]()->QJsonObject {
                    if (closed || !ownsEntity() || wb->isAnimationPlaying()) return {};
                    return wb->m_motionDoc.entity(group,id)==row ? row : QJsonObject{};
                };
                service.verify=[this](const QJsonObject& next)->QString {
                    if (closed || !ownsEntity() || wb->isAnimationPlaying()) return "请在建模状态重新选择边线。";
                    return MotionOcc::flexibleMountIssue(next,wb->m_motionDoc);
                };
                service.mark=[this](const Preview::Path& path) {
                    candidate.clear();
                    for (const auto& p:path) candidate.emplace_back(float(p[0]),float(p[1]),float(p[2]));
                    if (!closed && !busy && ownsEntity()) evaluate({});
                };
                service.release=[this] {
                    ++edgeEpoch;
                    MxUi::MxPickTargetHub::instance().deactivateReceiver(pickEdge);
                };
                service.relayout=[f]{f->refreshLayout();};
                service.replace=[this](const QJsonObject& next) {
                    if (!ready()) return;
                    index=0;
                    commit(next,true,true);
                };
                edgePreview=new Preview(f,pickEdge,"mxCable_",std::move(service));
                field(f,edgePreview,"edgePreview");
                connect(f,&Fold::foldExpandChanged,this,[this](bool on){if (!on) edgePreview->reset();});
                connect(wb,&MxMotionWorkbench::playbackPositionChanged,this,[this] {
                    if (!closed && wb && wb->isAnimationPlaying()) {
                        if (routing) routing->reset();
                        edgePreview->reset();
                    }
                });
                connect(pickEdge,&QPushButton::toggled,this,[this](bool on) {
                    auto& hub=MxUi::MxPickTargetHub::instance();
                    if (!on) {edgePreview->reset();return;}
                    if (!ready()) {pickEdge->setChecked(false);return;}
                    if (sectionPicker) sectionPicker->reset();
                    edgePreview->begin();
                    hub.activateReceiver(pickEdge,[this](const MxGeo::MxAssemblyDocument& doc,
                                                          const MxGeo::SmartPickHit& hit,float) {
                        if (closed || !ownsEntity() || !wb->m_host.assemblyDoc || wb->m_host.assemblyDoc!=&doc ||
                            !hit.isValid() || hit.topoKind!=MxGeo::TopoKind::Edge) return false;
                        const auto epoch=++edgeEpoch;
                        // 拾取回调返回后再注销，避免销毁执行中的回调对象。
                        QTimer::singleShot(0,this,[this,epoch,hit,assembly=&doc] {
                            auto& hub=MxUi::MxPickTargetHub::instance();
                            if (epoch!=edgeEpoch || !hub.isActiveOwner(pickEdge) || !ready()) return;
                            edgePreview->picked([this,hit,assembly](int n,Preview::Path& out)->QString {
                                if (closed || !ownsEntity() || wb->m_host.assemblyDoc!=assembly)
                                    return "当前装配已变化，请重新选择边线。";
                                std::vector<QVector3D> display;
                                QString reason;
                                if (MxMotionCore::MxNextMotionBridge::extractCableWaypointsFromPickedEdge(
                                    *assembly,wb->m_motionDoc,hit,n,display,nullptr,&reason,&out)) return {};
                                return reason.isEmpty()?QStringLiteral("边线无效，请重新选择。"):reason;
                            });
                            hub.deactivateReceiver(pickEdge);
                        });
                        return true;
                    },[this]{
                        ++edgeEpoch;
                        const QSignalBlocker guard(pickEdge);
                        pickEdge->setChecked(false);
                        edgePreview->released();
                    },MxRender::PickFilterMode::EdgeOnly);
                });
            }

            void buildHarness() {
                MxMotionExt::CableHarness::Services ui;
                ui.fold=[this](const QString& name,const QString& title) {
                    auto* f=section(title,false);
                    f->setObjectName("mxCable_section_"+name);
                    return f;
                };
                ui.row=[this]{return row;};
                ui.project=[this]()->QJsonObject {
                    return {{"flexibleCables",wb->m_motionDoc.collection(group)},{"bodies",wb->m_motionDoc.collection("bodies")}};
                };
                ui.current=[this]{return ready() && !wb->isAnimationPlaying();};
                ui.apply=[this](const QJsonObject& next){
                    const bool rewire=next.value("harnessBranch")!=row.value("harnessBranch");
                    commit(next,false,rewire);
                };
                ui.number=[](QWidget* f,const QString& unit) {
                    auto* w=new Number(Number::CalcMode::Standard,f);
                    if (!unit.isEmpty()) w->setUnit(unit);
                    return w;
                };
                ui.setNumber=[](QLineEdit* w,double x){static_cast<Number*>(w)->setValue(x);};
                ui.readNumber=[](QLineEdit* w,double& x) {
                    auto* e=static_cast<Number*>(w);x=e->value();
                    return !e->text().trimmed().isEmpty() && e->isValid();
                };
                ui.makeAxis=[this](Fold* f) {
                    axis(f,"guideAxis","导向轴","初始全局方向，求解时随支承转动。沿该轴为正滑程。");
                    return axes.value("guideAxis");
                };
                ui.setAxis=[this](const QJsonObject& v) {guideAxis=v;syncAxis("guideAxis");};
                ui.axis=[this]{return guideAxis;};
                ui.makeBody=[this](Fold* f) {
                    body(f,"guideBodyId","支承",BodyPickerRole::ReferenceAux);
                    auto* b=bodies.value("guideBodyId");
                    b->setToolTip("夹具原点取自所选材料节点，导向轴随支承转动。");
                    return b;
                };
                ui.setBody=[this](int i){guideBody=i;syncBody("guideBodyId");};
                ui.body=[this]{return guideBody;};
                ui.highlight=[this](const motion::MotionVector<>* p){
                    if (closed || busy || !ownsEntity() || wb->isAnimationPlaying()) return;
                    candidate.clear();
                    if (p) candidate.emplace_back(float(p->x()),float(p->y()),float(p->z()));
                    evaluate({});
                };
                harness=new MxMotionExt::CableHarness::Panel(this,std::move(ui));
            }
            void buildContact() {
                auto* f=section("接触",false);
                contact=new QCheckBox("与运动体接触",f);
                field(f,contact,"contactEnabled",{},"按当前运动体的三角面计算接触。细小零件宜采用沿线分布，并逐步减小间距和时间步复核。");
                connect(contact,&QCheckBox::toggled,this,[this](bool on){if (ready()) change("contactEnabled",on);});
                targets=new QListWidget(f);
                targets->setSelectionMode(QAbstractItemView::NoSelection);
                targets->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                field(f,targets,"contactBodyIds",{},"自动选择跳过端座和夹具。手动勾选指定接触体，清空后恢复自动。");
                connect(targets,&QListWidget::itemChanged,this,[this](QListWidgetItem* item){
                    if (!item || !ready()) return;
                    QJsonArray ids;
                    if (item!=targets->item(0) || item->checkState()!=Qt::Checked)
                        for (int i=1;i<targets->count();++i) {
                            auto* t=targets->item(i);
                            if (t->checkState()==Qt::Checked) ids.append(t->data(Qt::UserRole).toInt());
                        }
                    change("contactBodyIds",ids);
                });
                choice(f,"contactMethod","接触方式",{{"Node","自由节点"},{"Distributed","沿线分布"}},
                    "自由节点仅在未安装的节点计算接触。沿线分布在各段内部取样，载荷按初始弦长分配至两端。");
                number(f,"contactRadius","接触半径","mm",Positive,"中心线至接触表面的距离。矩形截面同样采用等效圆，需按接触方向单独设定。");
                lockRadius=new QPushButton("固定当前接触半径",f);
                field(f,lockRadius,"fixContactRadius",{},"沿用当前数值。固定后，修改显示直径或截面不再改变节点接触球。");
                connect(lockRadius,&QPushButton::clicked,this,[this]{
                    if (ready() && MotionOcc::followsCableDisplay(row)) change("contactRadius",value("contactRadius"));
                });
                number(f,"contactStiffness","法向刚度","N/mm",Positive);
                number(f,"contactDamping","法向阻尼","N·s/mm");
                number(f,"contactMaxSpacing","最大间距","mm",Positive,"按安装弦长等分，在小段中点求积。间距宜小于最窄接触区域，使用更小间距复核。");
                number(f,"contactLineStiffness","单位长度刚度","N/mm²",Positive,"每毫米初始弦长、每毫米压入的法向力。请用试验值或经核对的等效参数。");
                number(f,"contactLineDamping","单位长度阻尼","N·s/mm²",Nonnegative,"每毫米初始弦长对应的法向阻尼。压入深度不足时平滑减小。");
                number(f,"contactDampingDepth","过渡深度","mm",Positive);
                number(f,"contactFriction","摩擦系数","1");
                number(f,"contactTransitionSpeed","过渡速度","mm/s",Positive);
            }
            void syncTargets(bool rebuild) {
                const QSignalBlocker guard(targets);
                const auto ids=row.value("contactBodyIds").toArray();
                if (rebuild) {
                    targets->clear();
                    auto add=[this](int bid) {
                        auto* item=new QListWidgetItem(bid<0 ? QString("自动选择") : bodyName(bid),targets);
                        item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsUserCheckable);
                        item->setData(Qt::UserRole,bid);item->setToolTip(item->text());
                    };
                    add(-1);
                    for (const auto& b:wb->m_motionDoc.collection("bodies")) {
                        const int bid=b.toObject().value("id").toInt(-1);
                        if (bid>=0) add(bid);
                    }
                    for (auto v:ids) if (wb->m_motionDoc.entity("bodies",v.toInt()).isEmpty()) add(v.toInt());
                    targets->setFixedHeight(std::min(5,targets->count())*Metrics::baseH()+2*targets->frameWidth());
                }
                for (int i=0;i<targets->count();++i) {
                    auto* item=targets->item(i);
                    const bool selected=i==0 ? ids.isEmpty() : ids.contains(item->data(Qt::UserRole).toInt());
                    item->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
                }
            }

            bool compatible(const QJsonObject& def) const {
                const auto p=MotionOcc::computeCableSectionProps(def);
                return p.sectionMode!="Rectangular" &&
                    std::abs(p.EIy_Nmm2-p.EIz_Nmm2)<=1.e-10*std::max(p.EIy_Nmm2,p.EIz_Nmm2);
            }
            void switchSection(QJsonObject& next,const QString& kind) {
                const auto p=MotionOcc::computeCableSectionProps(row);
                auto fill=[&](const QString& key,double v) {if (!next.contains(key)) next.insert(key,v);};
                if (kind=="DirectRigidity") {
                    fill("axialRigidityEA",p.EA_N);fill("bendingRigidityEIy",p.EIy_Nmm2);
                    fill("bendingRigidityEIz",p.EIz_Nmm2);fill("torsionRigidityGJ",p.GJ_Nmm2);
                    fill("massPerLength",p.massPerLengthKgM);fill("visualDiameter",2.*p.visualRadiusMm);
                } else {
                    for (const auto* k:{"youngModulus","poissonRatio","density"}) fill(k,value(k).toDouble());
                    if (kind=="Rectangular") {
                        for (const auto* k:{"widthY","thicknessZ"}) fill(k,value(k).toDouble());
                    } else {
                        for (const auto* k:{"outerDiameter","innerDiameter"}) fill(k,value(k).toDouble());
                    }
                }
                next["sectionMode"]=kind;
            }
            void change(const QString& key,const QJsonValue& v) {
                if (key=="guideAxis") {guideAxis=v.toObject();return;}
                if (key=="guideBodyId") {guideBody=v.toInt(-1);return;}
                if (MotionOcc::followsCableDisplay(row) && MotionOcc::editsCableDisplay(key) && v!=value(key)) {
                    if (key=="sectionMode") syncChoice(key);
                    else {
                        const QSignalBlocker block(numbers[key]);
                        numbers[key]->setValue(value(key).toDouble());
                    }
                    note(MotionOcc::cableContactHint());
                    return;
                }
                auto next=row;
                QString feedback;
                if (MotionOcc::hasCableMaterialStations(row) &&
                    ((key=="routeMode" && v!="Waypoints") || (key=="formulation" && v=="ANCFCable"))) {
                    syncChoice(key);note(MxMotionExt::CableStation::fixedHint);return;
                }
                if (key=="materialMode" || key=="materialStation") {
                    const bool setting=key=="materialMode";
                    const auto issue=setting?MotionOcc::setCableStationMode(next,index,v=="Fixed"):
                        MxMotionExt::CableStation::changePosition(next,index,v.toDouble());
                    QWidget* field=setting?static_cast<QWidget*>(boxes[key]):static_cast<QWidget*>(numbers[key]);
                    if (!issue.isEmpty()) {
                        if (setting) syncChoice(key);
                        else {const QSignalBlocker guard(field);numbers[key]->setValue(value(key).toDouble());}
                        note(issue);
                        QToolTip::showText(field->mapToGlobal(field->rect().bottomLeft()),issue,field);
                        return;
                    }
                    feedback=MxMotionExt::CableStation::modeChangeHint(row,next);
                    if (!feedback.isEmpty()) QToolTip::showText(field->mapToGlobal(field->rect().bottomLeft()),feedback,field);
                } else if (key=="bodyId" || key=="point" || key=="clampMode") {
                    auto list=stations();
                    if (index<0 || index>=list.size()) return;
                    auto item=list.at(index).toObject();
                    if (key=="clampMode" && v=="Free") item.remove("materialStation");
                    item[key]=v;
                    list.replace(index,item);
                    next["waypoints"]=list;
                } else if (key=="routeMode" && v=="Waypoints" && stations().isEmpty()) {
                    insertPoint();return;
                } else if (key=="sectionMode") {
                    switchSection(next,v.toString());
                    if (next.value("formulation")=="ANCFCable" && !compatible(next)) {
                        next["formulation"]="CorotationalBeam";
                        feedback="此截面需要区分抗弯方向，已切换为共旋梁。";
                    }
                } else if (key=="formulation" && v=="ANCFCable" && !compatible(next)) {
                    syncChoice(key);note("矩形截面或两个抗弯刚度不同时，请使用共旋梁。");return;
                } else if (key=="stretchMode") {
                    const auto issue=MotionOcc::switchFlexibleCableDefinition(next,v.toString());
                    if (!issue.isEmpty()) {syncChoice(key);note(issue);return;}
                } else if (key=="orientation") {
                    if (v=="Auto") {
                        savedY=row.value("sectionYDirection").toObject();
                        next.remove("sectionYDirection");
                    }
                } else {
                    next[key]=v;
                    if ((key=="restLengthScale" || key=="preloadForce") && v!=row.value(key))
                        next["stretchMode"]=MotionOcc::flexibleCableDefinition(row);
                    if (key=="bendingRigidityEIy" && value("sectionMode")=="DirectRigidity" &&
                        value("formulation")=="ANCFCable") next["bendingRigidityEIz"]=v;
                    if ((key=="contactMethod" && v=="Distributed") ||
                        (key=="contactEnabled" && v.toBool() && next.value("contactMethod")=="Distributed")) {
                        for (const auto* k:{"contactMaxSpacing","contactLineStiffness","contactLineDamping"})
                            if (!next.contains(k)) next.insert(k,value(k));
                    }
                    if (key=="contactEnabled" && v.toBool()) {
                        for (const auto* k:{"contactRadius","contactStiffness"})
                            if (!next.contains(k)) next.insert(k,value(k));
                    }
                }

                // 旧工程只打开、改直径或改路径时不补轴。显式进入定向截面时按求解器同源首帧锁定。
                if ((key=="sectionMode" || key=="formulation" || (key=="orientation" && v=="User"))
                        && MotionOcc::automaticCableSection(next)) {
                    auto y=savedY.isEmpty() ? MotionOcc::initialCableSectionY(next) : savedY;
                    if (y.isEmpty()) {
                        syncChoice(key);
                        note("当前路线无法确定首端截面方向，请先检查端点、路径和单元数。");
                        return;
                    }
                    next["sectionYDirection"]=y;
                }
                commit(next,false,false,feedback);
            }

            void commit(const QJsonObject& next,bool rebuild=false,bool endpoints=false,const QString& feedback={}) {
                if (!ownsEntity() || closed || busy) return;
                const auto old=row;
                busy=true;
                if (next!=old) {
                    edgePreview->reset();
                    QPointer<Editor> self(this);
                    wb->upsertMotionEntityLive(group,next);
                    if (!self || closed || !ownsEntity()) return;
                    row=wb->m_motionDoc.entity(group,id);
                    if (row.isEmpty()) {panel->notifyTeardown();return;}
                }
                defaults=MotionOcc::cableFieldDefaults(group,row);
                for (const auto& k:boxes.keys()) syncChoice(k);
                if (rebuild) syncRows();
                else if (old.value("waypoints")!=row.value("waypoints") && index>=0) writeRow(index);
                if (endpoints) {
                    syncPoint("localI");syncPoint("localJ");
                    syncBody("bodyIId");syncBody("bodyJId");
                }
                if (old.value("sectionYDirection")!=row.value("sectionYDirection") &&
                        row.contains("sectionYDirection")) {
                    savedY=row.value("sectionYDirection").toObject();
                    if (!old.contains("sectionYDirection")) syncAxis("sectionYDirection");
                }
                for (auto it=numbers.cbegin();it!=numbers.cend();++it) {
                    const double x=value(it.key()).toDouble();
                    if (it.value()->value()!=x) it.value()->setValue(x);
                }
                syncTargets(false);
                refresh(feedback);
                busy=false;
            }
            void reload() {
                busy=true;
                edgePreview->reset();
                MxUi::MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(panel);
                defaults=MotionOcc::cableFieldDefaults(group,row);
                enabled->setChecked(row.value("enabled").toBool(true));
                contact->setChecked(row.value("contactEnabled").toBool(false));
                count->setValue(value("elementCount").toInt(10));
                for (const auto& k:boxes.keys()) syncChoice(k);
                for (const auto& k:numbers.keys()) numbers[k]->setValue(value(k).toDouble());
                for (const auto& k:bodies.keys()) {
                    bodies[k]->refreshCandidates(value(k).toInt(-1));
                    syncBody(k);
                }
                for (const auto& k:axes.keys()) syncAxis(k);
                syncPoint("localI");syncPoint("localJ");syncRows();syncTargets(true);
                refresh();busy=false;
            }
            void refresh(const QString& feedback={}) {
                if (harness) harness->sync();
                const auto branchEnd=row.value("harnessBranch").toObject().value("end").toString();
                for (const auto& side:{QStringLiteral("I"),QStringLiteral("J")}) {
                    const bool editable=side!=branchEnd;
                    points.value("local"+side)->setEnabled(editable);
                    boxes.value("endCondition"+side)->setEnabled(editable);
                }
                if (sectionPicker) sectionPicker->reset();
                const bool arch=value("routeMode")=="Arch", wp=value("routeMode")=="Waypoints";
                const bool active=wp && index>=0 && index<stations().size();
                showField(numbers["archHeight"],arch);showField(axes["archDirection"],arch);
                for (const auto* key:{"archOffsetI","archOffsetMid","archOffsetJ"})
                    if (numbers.contains(key)) showField(numbers[key],arch);
                showField(table,wp);showField(operations,wp);
                showField(points["point"],active);showField(boxes["clampMode"],active);
                auto needsMount=[this](const QString& key,const QString& mode) {
                    const int bid=value(key).toInt(-1);
                    return value(mode)!="Free" || (bid!=-1 && wb->m_motionDoc.entity("bodies",bid).isEmpty());
                };
                showField(bodies["bodyId"],active && needsMount("bodyId","clampMode"));
                const bool clamped=active && value("clampMode")!="Free";
                showField(boxes["materialMode"],clamped);
                showField(numbers["materialStation"],clamped);
                MxMotionExt::CableStation::syncChoices(row,boxes["materialMode"],boxes["stretchMode"],boxes["routeMode"]);
                erase->setEnabled(active);up->setEnabled(active && index>0);
                down->setEnabled(active && index+1<stations().size());
                showField(bodies["bodyIId"],needsMount("bodyIId","endConditionI"));
                showField(bodies["bodyJId"],needsMount("bodyJId","endConditionJ"));
                const auto kind=value("sectionMode").toString();
                const bool circle=kind=="Circular", flat=kind=="Rectangular", direct=kind=="DirectRigidity";
                const bool ancf=value("formulation")=="ANCFCable";
                const bool oriented=(direct || flat) && !ancf;
                for (const auto* k:{"outerDiameter","innerDiameter"}) showField(numbers[k],circle);
                for (const auto* k:{"widthY","thicknessZ"}) showField(numbers[k],flat);
                for (const auto* k:{"youngModulus","poissonRatio","density"}) showField(numbers[k],!direct);
                for (const auto* k :{"visualDiameter","inspectionDiameter","massPerLength","axialRigidityEA","bendingRigidityEIy"})
                    showField(numbers[k],direct);
                showField(numbers["bendingRigidityEIz"],direct && !ancf);
                showField(numbers["torsionRigidityGJ"],direct && !ancf);
                showField(boxes["orientation"],oriented);
                showField(axes["sectionYDirection"],oriented && row.contains("sectionYDirection"));
                const auto definition=MotionOcc::flexibleCableDefinition(row);
                showField(numbers["preloadForce"],definition=="Force");
                showField(numbers["restLengthScale"],definition=="Scale");
                showField(numbers["referenceLength"],definition=="Length");
                showField(equivalentScale,definition=="Length");
                const bool on=contact->isChecked();
                showField(lockRadius,MotionOcc::followsCableDisplay(row));
                showField(targets,on);
                const bool distributed=value("contactMethod")=="Distributed";
                showField(boxes["contactMethod"],on);
                for (const auto* k:{"contactRadius","contactFriction"}) showField(numbers[k],on);
                for (const auto* k:{"contactStiffness","contactDamping"}) showField(numbers[k],on && !distributed);
                for (const auto* k:{"contactMaxSpacing","contactLineStiffness","contactLineDamping"})
                    showField(numbers[k],on && distributed);
                showField(numbers["contactDampingDepth"],on && value(distributed?"contactLineDamping":"contactDamping").toDouble()>0.);
                showField(numbers["contactTransitionSpeed"],on && value("contactFriction").toDouble()>0.);
                auto* form=boxes["formulation"];
                if (auto* model=qobject_cast<QStandardItemModel*>(form->model()))
                    if (auto* option=model->item(form->findData("ANCFCable"))) {
                        const bool pinned=MotionOcc::hasCableMaterialStations(row);
                        option->setEnabled(!pinned && compatible(row));
                        option->setToolTip(pinned?MxMotionExt::CableStation::fixedHint:QStringLiteral("仅适用于圆截面或两个方向抗弯刚度相同的直接刚度截面。"));
                    }
                evaluate(feedback);
            }

            void evaluate(const QString& feedback) {
                QString error=MotionOcc::flexibleMountIssue(row,wb->m_motionDoc);
                if (error.isEmpty()) error=MotionOcc::cableDynamicStartIssue(row);
                if (error.isEmpty()) error=MotionOcc::Harness::issue(wb->m_motionDoc.collection(group),
                    wb->m_motionDoc.collection("bodies"),row);
                if (error.isEmpty()) error=wb->computeEntityValidationIssue(group,row);
                if (error.isEmpty() && value("sectionMode")=="Circular" &&
                        value("innerDiameter").toDouble()>=value("outerDiameter").toDouble())
                    error="内径必须小于外径。";
                if (error.isEmpty() && (!value("minimumBendRadius").isDouble() ||
                        !std::isfinite(value("minimumBendRadius").toDouble()) || value("minimumBendRadius").toDouble()<0.))
                    error="半径下限须为非负长度。";
                if (error.isEmpty()) error=MotionOcc::cableAnalysisIssue(row);
                MotionOcc::FlexibleCableLengths lengths;
                const auto issue=MotionOcc::flexibleCableLengths(row,lengths);
                if (value("routeMode")=="Waypoints" && index>=0 && value("clampMode")!="Free") {
                    auto* w=numbers.value("materialStation");
                    const bool fixed=station().contains("materialStation");
                    const QSignalBlocker guard(w);
                    w->setReadOnly(!fixed);
                    w->setToolTip(fixed?MxMotionExt::CableStation::manualHint:MotionOcc::cableMaterialHint(row));
                    if (fixed) w->setValue(value("materialStation").toDouble());
                    else if (issue.isEmpty() && lengths.materialStationMm.contains(index))
                        w->setValue(lengths.materialStationMm.value(index));
                    else w->clear();
                }
                lengthBase->setText(issue.isEmpty()?fmt(lengths.baseMm)+" mm":QStringLiteral("—"));
                lengthBase->setToolTip(issue.isEmpty()?QString::number(lengths.baseMm,'g',15)+" mm\n"+MotionOcc::cableLengthBaseTip(row):issue);
                equivalentScale->setText(issue.isEmpty()?fmt(lengths.ratio):QStringLiteral("—"));
                equivalentScale->setToolTip(issue.isEmpty()?QString::number(lengths.ratio,'g',15)+"\n当前无应力原长除以换算基准。":issue);
                QStringList info;
                if (!feedback.isEmpty()) info<<feedback;
                if (MotionOcc::followsCableDisplay(row)) info<<MotionOcc::cableContactHint();
                if (MotionOcc::automaticCableSection(row)) info<<MotionOcc::cableOrientationHint();

                wb->highlightDualBodiesInViewport(value("bodyIId").toInt(-1),value("bodyJId").toInt(-1));
                std::vector<MxRender::TransientPointMarker3D> marks;
                auto mark=[&](const QVector3D& v,QColor color,float size) {
                    if (finite(v)) marks.push_back({v,color,size});
                };
                mark(readVec3Json(value("localI")),QColor(242,52,52),6.f);
                mark(readVec3Json(value("localJ")),QColor(56,102,225),6.f);
                if (value("routeMode")=="Waypoints" && index>=0)
                    mark(readVec3Json(value("point")),QColor(0,158,172),9.f);
                if (candidate.size()==1) {
                    marks.clear();
                    mark(candidate.front(),QColor(0,158,172),7.f);
                } else if (candidate.size()>=3) {
                    marks.clear();
                    for (std::size_t i=1;i+1<candidate.size();++i) mark(candidate[i],QColor(232,145,49),7.f);
                    mark(candidate.front(),QColor(232,55,53),10.f);
                    mark(candidate.back(),QColor(43,107,219),10.f);
                }

                if (error.isEmpty()) {
                    const auto h=MotionOcc::computeCableGeometricHealth(row);
                    if (h.minSegmentTooShort || !std::isfinite(h.arcLengthMm) || h.arcLengthMm<=0. ||
                        !std::isfinite(h.minBendRadiusMm) || h.bendLimitMm<0.) {
                        error=h.warningMessage.isEmpty() ? QString("请检查路径和半径下限。") : h.warningMessage;
                    } else {
                        auto text=QString("安装长度 %1 mm\n无应力原长 %2 mm").arg(fmt(h.arcLengthMm),fmt(lengths.restMm));
                        if (h.minBendRadiusMm>0.)
                            text+=QString("\n初始最小半径 %1 mm").arg(fmt(h.minBendRadiusMm));
                        else text+="\n直线，无有限弯曲半径";
                        if (h.bendLimitMm<=0.) text+="\n未设下限，未检查";
                        else text+=QString("\n下限 %1 mm，%2").arg(fmt(h.bendLimitMm),h.bendRadiusTooTight?"超限":"满足");
                        if (h.bendRadiusTooTight)
                            mark(QVector3D(float(h.bendPointMm[0]),float(h.bendPointMm[1]),float(h.bendPointMm[2])),
                                 QColor(219,51,38),11.f);
                        health->setText(text);
                        auto tip=QString("相邻单元长度最大比 %1\n无应力原长 %2 mm，可在初始状态与阻尼中设定。")
                            .arg(fmt(h.maxAdjacentGradingRatio),QString::number(lengths.restMm,'g',15));
                        if (h.minBendRadiusMm>0.) tip+=QString("\n最小半径位置距首端 %1 mm\nR/D = %2，仅供几何对照").arg(fmt(h.stationMm),fmt(h.bendRatioRtoD));
                        health->setToolTip(tip);
                    }
                }
                if (!error.isEmpty()) {
                    health->setText("参数无效，未检查");health->setToolTip(error);
                    info.prepend(error);
                }
                wb->setPanelTransientMarkers(marks,{});
                note(info.join("\n"));
            }
        };

        auto* panel=new MxUi::MxActionPanelFrame(QStringLiteral("柔性线缆"),false);
        panel->setObjectName(QStringLiteral("mMotionFlexibleCablePanel"));
        panel->setCommitBarVisible(false);
        new Editor(this,panel,cableId,original);
        host->setMainWidget(panel);
        host->activatePanelDock();
    }

    void MxMotionWorkbench::openPulleyCableEditorPanel(int cableId)
    {
        using Section = MechMainWindow::FoldSection;
        using Point = MxUi::MxPointPickerWidget;
        using Axis = MxUi::MxDirectionPickerWidget;
        using Body = MxMotionBodyPickerWidget;
        using Number = MxFunctions::mCalcLineEdit;
        const QString kind = QStringLiteral("pulleyCables");
        auto* host = MechCommon::panelHostRef();
        if (!host || m_motionDoc.entity(kind, cableId).isEmpty()) return;
        host->unEditInfoWindow();
        const auto row = m_motionDoc.entity(kind, cableId);
        if (row.isEmpty()) return;
        m_activeEditCollection = kind;
        m_activeEditEntityId = cableId;
        m_activePanelPickReceiver = nullptr;
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("滑轮拉索"), false);
        panel->setObjectName("mMotionPulleyCablePanel");
        panel->setCommitBarVisible(false);
        const auto section = [panel](const QString& title) {
            auto* f = new Section(title, panel->bodyWidget());
            panel->addSection(f);
            return f;
        };
        const auto label = [](Section* f, const QString& key) {
            auto* l = new QLabel(f);
            l->setObjectName(key);
            l->setWordWrap(true);
            l->setTextFormat(Qt::PlainText);
            l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            f->addRow(l);
            return l;
        };
        const auto combo = [](Section* f, const QString& key, const QString& title) {
            auto* c = new QComboBox(f);
            c->setObjectName("native_" + key);
            c->setProperty("motionField", key);
            MxMotionExt::makeComboCompactShrinkable(c, 4);
            f->addRow(title, c);
            return c;
        };
        const auto defaults = MotionOcc::cableFieldDefaults(kind, row);
        const auto number = [=](Section* f, const QString& key, const QString& title, const QString& unit) {
            auto* e = makeCalcEdit(row.value(key).toDouble(defaults.value(key).toDouble()), unit, true, f);
            e->setObjectName("native_" + key);
            e->setProperty("motionField", key);
            e->setMinimumWidth(0);
            e->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            f->addRow(title, e);
            return e;
        };
        const auto showPoint = [](Point* p, const QJsonValue& v, const QVector3D& fallback) {
            if (v.isObject()) {
                const auto o = v.toObject();
                p->setPreciseCoordinate(o.value("x").toDouble(fallback.x()), o.value("y").toDouble(fallback.y()),
                                        o.value("z").toDouble(fallback.z()));
            } else if (v.isArray() && v.toArray().size() >= 3) {
                const auto a = v.toArray();
                p->setPreciseCoordinate(a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble());
            } else p->setCoordinate(fallback);
        };
        auto* ends = section(QStringLiteral("锚点与绳路"));
        auto* enabled = new QCheckBox(QStringLiteral("参与求解"), ends);
        enabled->setChecked(row.value("enabled").toBool(true));
        ends->addRow(enabled);
        auto* length = label(ends, "native_pulleyLength");
        auto* first = new Body(this, BodyPickerRole::ActionPrimary, QStringLiteral("大地"),
                               row.value("bodyIId").toInt(-1), false, ends);
        auto* last = new Body(this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"),
                              row.value("bodyJId").toInt(-1), false, ends);
        first->setComboObjectName("native_bodyIId");
        last->setComboObjectName("native_bodyJId");
        auto* start = new Point(QStringLiteral("首端锚点"), QStringLiteral("拾取"), ends);
        auto* finish = new Point(QStringLiteral("末端锚点"), QStringLiteral("拾取"), ends);
        start->setObjectName("native_localI");
        finish->setObjectName("native_localJ");
        showPoint(start, row.value("localI"), {});
        showPoint(finish, row.value("localJ"), {100, 0, 0});
        ends->addRow(QStringLiteral("首端体"), first);
        ends->addRow(start);
        ends->addRow(QStringLiteral("末端体"), last);
        ends->addRow(finish);

        auto* guide = section(QStringLiteral("滑轮与导向孔"));
        auto* tension = combo(guide, "tensionMode", QStringLiteral("张力模型"));
        tension->addItem(QStringLiteral("等张力"), "EqualTension");
        tension->addItem(QStringLiteral("绕绳摩擦"), "CapstanFriction");
        tension->setCurrentIndex(tension->findData(row.value("tensionMode").toString("EqualTension")));
        auto* pick = new QPushButton(QStringLiteral("拾取圆柱或轮槽"), guide);
        pick->setCheckable(true);
        pick->setObjectName("native_pickPulley");
        guide->addRow(pick);
        auto* stations = combo(guide, "station", QStringLiteral("当前导向"));
        auto* tools = new QWidget(guide);
        auto* bar = new QHBoxLayout(tools);
        bar->setContentsMargins(0, 0, 0, 0);
        bar->setSpacing(MxFunctions::UiMetrics::baseG());
        tools->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        const auto action = [=](const QString& id, const QString& text) {
            auto* b = new QPushButton(text, tools);
            b->setObjectName("native_station" + id);
            MxMotionExt::styleCableRowAction(b);
            bar->addWidget(b, 1);
            return b;
        };
        auto* add = action("Add", QStringLiteral("添加"));
        auto* remove = action("Remove", QStringLiteral("删除"));
        auto* up = action("Up", QStringLiteral("上移"));
        auto* down = action("Down", QStringLiteral("下移"));
        guide->addRow(tools);
        auto* mount = new Body(this, BodyPickerRole::ActionPrimary, QStringLiteral("大地"), -1, false, guide);
        mount->setObjectName("native_station_bodyId");
        mount->setMinimumWidth(0);
        mount->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        guide->addRow(QStringLiteral("挂载体"), mount);
        auto* center = new Point(QStringLiteral("轮心或孔心"), QStringLiteral("拾取"), guide);
        center->setObjectName("native_station_center");
        guide->addRow(center);
        auto* radius = number(guide, "station_radius", QStringLiteral("节圆半径"), "mm");
        radius->setToolTip(QStringLiteral("轮轴到绳索中心线的距离。填 0 表示导向孔。"));
        // 每次换轮创建独立的方向拾取状态，避免上一轮的两点或拓扑被带到下一轮。
        struct AxisHost : QWidget {
            using QWidget::QWidget;
            Axis* editor = nullptr;
            std::function<void(const QVector3D&, bool)> apply;
        };
        auto* axisHost = new AxisHost(guide);
        auto* axisLayout = new QVBoxLayout(axisHost);
        axisLayout->setContentsMargins(0, 0, 0, 0);
        axisHost->setMinimumWidth(0);
        axisHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        guide->addRow(axisHost);
        const auto loadAxis = [=](const QVector3D& d) {
            if (auto* old = axisHost->editor) {
                axisHost->editor = nullptr;
                axisLayout->removeWidget(old);
                old->setObjectName({});
                old->hide();
                old->deleteLater();
            }
            auto* axis = new Axis(QStringLiteral("轮轴方向"), false, {}, {}, axisHost);
            axis->setProperty("mxDirectionReference",QVariant::fromValue(d));
            axis->setObjectName("native_station_axis");
            axisLayout->addWidget(axis);
            axisHost->editor = axis;
            // 通用控件会把接近坐标轴的输入吸附到坐标轴，斜轴保持向量输入模式。
            if ((d.x() != 0) + (d.y() != 0) + (d.z() != 0) > 1) axis->setDirectionVectorMode(d);
            else axis->setDirection(d);
            // 向量模式的反向按钮在发信号前已自动弹起，不能只读 isReversed()。
            auto* reverseButton = axis->findChild<QToolButton*>();
            if (reverseButton) {
                connect(reverseButton, &QToolButton::pressed, axis, [axis] { axis->setProperty("axisFlip", true); });
                connect(reverseButton, &QToolButton::released, axis, [axis] { axis->setProperty("axisFlip", false); });
            }
            connect(axis, &Axis::directionChanged, axisHost, [=](const QVector3D& v) {
                if (axis==axisHost->editor && v.lengthSquared()>1.e-8f)
                    axisHost->apply(v,axis->property("axisFlip").toBool());
            });
        };
        auto* side = combo(guide, "station_wrapSide", QStringLiteral("绕向"));
        side->addItem(QStringLiteral("正向"), 1);
        side->addItem(QStringLiteral("反向"), -1);
        side->setToolTip(QStringLiteral("从首端到尾端，正向遵循绕轮轴的右手定则。反转轮轴也会改变绕向。"));
        auto* wrap = combo(guide, "station_keepWrap", QStringLiteral("绕行方式"));
        wrap->addItem(QStringLiteral("允许脱离"), false);
        wrap->addItem(QStringLiteral("保持包绕"), true);
        auto* mu = number(guide, "station_frictionCoeff", QStringLiteral("摩擦系数"), {});
        auto* angle = label(guide, "native_wrapAngle");

        auto* elastic = section(QStringLiteral("原长与弹性"));
        auto* mode = combo(elastic, "preloadMode", QStringLiteral("原长定义"));
        mode->addItem(QStringLiteral("初张力与松弛量"), "PreloadForce");
        mode->addItem(QStringLiteral("自由长度"), "FreeLength");
        mode->setCurrentIndex(mode->findData(row.value("preloadMode").toString("PreloadForce")));
        auto* force = number(elastic, "preloadForce", QStringLiteral("初张力"), "N");
        auto* slack = number(elastic, "initialSlack", QStringLiteral("松弛量"), "mm");
        auto* freeLen = number(elastic, "freeLength", QStringLiteral("自由长度"), "mm");
        auto* stiffness = number(elastic, "stiffness", QStringLiteral("轴向刚度"), "N/mm");
        auto* damping = number(elastic, "damping", QStringLiteral("轴向阻尼"), QStringLiteral("N·s/mm"));
        auto* width = number(elastic, "engagementWidth", QStringLiteral("接合宽度"), "mm");
        stiffness->setMinimum(std::numeric_limits<double>::min());
        freeLen->setMinimum(std::nextafter(1.e-3, 1.));
        force->setToolTip(QStringLiteral("自由长度等于安装长度加松弛量，再减去初张力除以刚度。"));
        width->setToolTip(QStringLiteral("在绳索由松到紧时平滑加载，填 0 关闭平滑。"));

        auto* winch = section(QStringLiteral("卷筒收放"));
        auto* interpolation = combo(winch, "winchInterpolation", QStringLiteral("插值"));
        interpolation->addItem(QStringLiteral("分段保形"), "ShapePreserving");
        interpolation->addItem(QStringLiteral("三次样条"), "CubicSpline");
        interpolation->setCurrentIndex(interpolation->findData(row.value("winchInterpolation").toString("ShapePreserving")));
        interpolation->setToolTip(QStringLiteral("三次样条可能超出表中数值范围。正值放绳，负值收绳。"));
        auto* range = label(winch, "native_winchRange");
        auto* sectionArea = section(QStringLiteral("截面与应力"));
        auto* diameter = number(sectionArea, "visualDiameter", QStringLiteral("显示直径"), "mm");
        diameter->setMinimum(std::numeric_limits<double>::min());
        auto* area = number(sectionArea, "stressArea", QStringLiteral("受力面积"), QStringLiteral("mm²"));
        area->setToolTip(QStringLiteral("用于计算轴向应力。填 0 不输出应力。显示直径不决定受力面积。"));
        const auto alarm = attachDynamicAlarmSection(panel);

        // 使用文档原值，未改动字段绝不经显示文本和单精度向量往返。
        struct State {
            bool active = true;
            bool loading = false;
            int index = 0;
            QJsonObject shown;
        };
        auto state = std::make_shared<State>();
        state->shown = row;
        const auto current = [=]() -> QJsonObject {
            if (!state->active || state->loading || m_activeEditCollection != kind ||
                m_activeEditEntityId != cableId) return {};
            const auto o = m_motionDoc.entity(kind, cableId);
            if (o != state->shown) {
                alarm(QStringLiteral("拉索已更改，请重新打开参数面板。"));
                return {};
            }
            return o;
        };
        const auto releaseGuide = [=] {
            auto& hub = MxUi::MxPickTargetHub::instance();
            hub.deactivateReceiver(center);
            hub.deactivateReceiver(mount);
            for (auto* w : guide->findChildren<QWidget*>())
                if (hub.isActiveOwner(w)) hub.deactivateReceiver(w);
        };
        const auto render = [=](const QJsonObject& o, bool reload) {
            state->loading = true;
            const auto list = o.value("pulleys").toArray();
            const int count = int(list.size());
            state->index = count ? std::clamp(state->index, 0, count - 1) : -1;
            const int i = state->index;
            const auto p = i >= 0 ? list.at(i).toObject() : QJsonObject{};
            const double r = p.value("radius").toDouble(10.);
            const bool wheel = i >= 0 && r > 0.;
            if (reload) {
                releaseGuide();
                QSignalBlocker b(stations), c(center), body(mount);
                stations->clear();
                for (int j = 0; j < count; ++j)
                    stations->addItem(QStringLiteral("%1 / %2").arg(j + 1).arg(count), j);
                stations->setCurrentIndex(i);
                if (!mount->setBodyId(p.value("bodyId").toInt(-1)))
                    mount->comboBox()->setCurrentIndex(-1);
                center->clearPickBadge();
                center->setProperty("mxCadReferenceAction", 0);
                showPoint(center, p.value("center"), start->coordinate());
                loadAxis(readVec3Json(p.value("axis"), {0, 0, 1}));
                radius->setValue(r);
                side->setCurrentIndex(side->findData(p.value("wrapSide").toInt(1)));
                wrap->setCurrentIndex(p.value("keepWrap").toBool() ? 1 : 0);
                mu->setValue(p.value("frictionCoeff").toDouble());
            }
            add->setEnabled(count < 16);
            pick->setEnabled(count < 16);
            remove->setEnabled(count > 1);
            up->setEnabled(i > 0);
            down->setEnabled(i >= 0 && i + 1 < count);
            stations->setEnabled(count > 0);
            guide->setRowVisible(mount, i >= 0);
            guide->setRowVisible(center, i >= 0);
            guide->setRowVisible(radius, i >= 0);
            if (!wheel && axisHost->editor)
                MxUi::MxPickTargetHub::instance().deactivateReceiver(axisHost->editor);
            guide->setRowVisible(axisHost, wheel);
            guide->setRowVisible(side, wheel);
            guide->setRowVisible(wrap, wheel);
            guide->setRowVisible(mu, wheel && tension->currentData().toString() == "CapstanFriction");
            const bool byLength = mode->currentData().toString() == "FreeLength";
            elastic->setRowVisible(freeLen, byLength);
            elastic->setRowVisible(force, !byLength);
            elastic->setRowVisible(slack, !byLength);
            const auto path = MotionOcc::evaluatePulleyPreviewChain(o);
            const double installed = path.totalLengthMm;
            const bool valid = std::isfinite(installed) && installed > 0.;
            const double initial = MotionOcc::cableInstalledFreeLength(o, installed, true);
            QString issue = valid ? QString{} : MotionOcc::pulleyPathIssue(o);
            if (!valid && issue.isEmpty()) issue = QStringLiteral("无法确定安装长度，请检查导向位置。");
            if (valid && (!std::isfinite(initial) || initial <= 1.e-3))
                issue = QStringLiteral("初始自由长度须大于 0.001 mm，请检查预紧与原长。");
            length->setText(valid ? QStringLiteral("安装长度 %1 mm\n初始自由长度 %2 mm")
                .arg(installed, 0, 'g', 9).arg(initial, 0, 'g', 9) : QStringLiteral("安装长度待校核"));
            if (valid && byLength && !o.contains("freeLength")) freeLen->setValue(initial);
            const bool haveAngle = wheel && i < int(path.wrapAngleRad.size());
            guide->setRowVisible(angle, haveAngle);
            if (haveAngle)
                angle->setText(QStringLiteral("安装包角 %1°").arg(path.wrapAngleRad[i] * 180. / std::acos(-1.), 0, 'f', 3));

            MotionOcc::NativeWinchCurve curve;
            auto error = curve.configure(o);
            const bool on = o.value("winchPayoutEnabled").toBool(!o.value("winchPayout").toArray().isEmpty());
            winch->setRowVisible(interpolation, on);
            winch->setRowVisible(range, on);
            range->clear();
            if (on && error.isEmpty()) {
                if (curve.empty()) error = QStringLiteral("请填写收放曲线或取消收放。");
                else {
                    range->setText(QStringLiteral("收放范围 %1 ～ %2 mm")
                        .arg(curve.minimumPayout(), 0, 'g', 9).arg(curve.maximumPayout(), 0, 'g', 9));
                    if (valid && initial + curve.minimumPayout() <= 1.e-3)
                        error = QStringLiteral("收绳后自由长度须大于 0.001 mm，请检查插值和收绳量。");
                }
            }
            if (!error.isEmpty()) range->setText(error);
            if (issue.isEmpty()) issue = error;
            if (issue.isEmpty()) issue = computeEntityValidationIssue(kind, o);
            alarm(issue);
            highlightDualBodiesInViewport(first->bodyId(-1), last->bodyId(-1));
            setPanelTransientMarkers({{start->coordinate(), QColor(255, 128, 0), 6.0f},
                                      {finish->coordinate(), QColor(255, 0, 255), 6.0f}}, {});
            state->loading = false;
        };
        const auto commit = [=](const QJsonObject& next, bool reload = false) {
            const auto old = current();
            if (old.isEmpty() || next.isEmpty()) return;
            if (old != next) {
                state->loading = true;
                upsertMotionEntityLive(kind, next);
                state->loading = false;
                if (!state->active || m_activeEditCollection != kind || m_activeEditEntityId != cableId) return;
                state->shown = m_motionDoc.entity(kind, cableId);
                if (state->shown.isEmpty()) return;
            }
            render(state->shown, reload);
        };
        const auto write = [=](const QString& key, const QJsonValue& value) {
            auto o = current();
            if (o.isEmpty()) return;
            if (key.startsWith("station_")) {
                auto list = o.value("pulleys").toArray();
                const int i = state->index;
                if (i < 0 || i >= list.size() || !list.at(i).isObject()) return;
                auto p = list.at(i).toObject();
                p[key.mid(8)] = value;
                list[i] = p;
                o["pulleys"] = list;
            } else o[key] = value;
            commit(o);
        };

        // 旧表可能含有缺列，不能直接交给假设每行有两个数字的表格控件。
        auto tableRow = row;
        const auto rawTable = row.value("winchPayout");
        const bool malformed = !MotionOcc::NativeWinchCurve{}.read(rawTable).isEmpty() ||
            (row.value("winchPayoutEnabled").toBool() && rawTable.toArray().isEmpty());
        QLabel* repair = nullptr;
        if (malformed) {
            tableRow.remove("winchPayout");
            tableRow["winchPayoutEnabled"] = false;
            repair = label(winch, "native_winchRepair");
            repair->setText(QStringLiteral("原收放表无效。重新开启收放会替换原表。"));
        }
        auto* table = new MxMotionExt::MotionWinchTable(winch, tableRow, [=](bool on, const QJsonArray& data) {
            auto o = current();
            if (o.isEmpty()) return;
            o["winchPayoutEnabled"] = on;
            o["winchPayout"] = data;
            if (repair) winch->setRowVisible(repair, false);
            commit(o);
        }, [interpolation] { return interpolation->currentData() == "CubicSpline"; });
        winch->addRow(table);

        connect(enabled, &QCheckBox::toggled, panel, [=](bool on) { write("enabled", on); });
        connect(first, &Body::bodyIdChanged, panel, [=](int id) { write("bodyIId", id); });
        connect(last, &Body::bodyIdChanged, panel, [=](int id) { write("bodyJId", id); });
        connect(mount, &Body::bodyIdChanged, panel, [=](int id) { write("station_bodyId", id); });
        const auto bindEnd = [=](Point* pt, const QString& key) {
            connect(pt, &Point::coordinateChanged, panel, [=](const QVector3D& v) {
                auto o = current();
                if (o.isEmpty()) return;
                o[key] = makeVec3Json(v);
                rememberPickedPoint(o, key, m_host.assemblyDoc, m_motionDoc, pt);
                commit(o);
            });
        };
        bindEnd(start, "localI");
        bindEnd(finish, "localJ");
        connect(center, &Point::coordinateChanged, panel, [=](const QVector3D& v) {
            write("station_center", makeVec3Json(v));
        });
        axisHost->apply = [=](const QVector3D& v, bool flip) {
            // 通用方向框显示三位小数。仅反向时直接对原轴取反，保留斜轴精度。
            const auto list = current().value("pulleys").toArray();
            if (state->index < 0 || state->index >= list.size()) return;
            const auto original = list.at(state->index).toObject().value("axis");
            if (flip && original.isObject()) {
                auto o = original.toObject();
                for (const auto* key : {"x", "y", "z"}) o[key] = -o.value(key).toDouble();
                write("station_axis", o);
            } else if (flip && original.isArray() && original.toArray().size() >= 3) {
                auto a = original.toArray();
                for (int j = 0; j < 3; ++j) a[j] = -a.at(j).toDouble();
                write("station_axis", a);
            } else write("station_axis", makeVec3Json(v.normalized()));
        };
        for (auto* cb : {side, wrap, tension, interpolation}) {
            connect(cb, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int index) {
                if (index >= 0) write(cb->property("motionField").toString(), QJsonValue::fromVariant(cb->currentData()));
            });
        }
        for (Number* e : {radius, mu, force, slack, freeLen, stiffness, damping, width, diameter, area}) {
            connect(e, &QLineEdit::editingFinished, panel, [=] {
                if (current().isEmpty()) return;
                if (!e->isValid() || !std::isfinite(e->value()) || e->value() < 0. ||
                    ((e == stiffness || e == diameter) && e->value() <= 0.) ||
                    (e == freeLen && e->value() <= 1.e-3)) {
                    alarm(e == freeLen ? QStringLiteral("自由长度须大于 0.001 mm，未保存本次输入。") :
                        (e == stiffness || e == diameter) ? QStringLiteral("请输入正数，未保存本次输入。") :
                        QStringLiteral("请输入非负数，未保存本次输入。"));
                    return;
                }
                write(e->property("motionField").toString(), e->value());
            });
        }
        connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int index) {
            auto o = current();
            if (o.isEmpty() || index < 0) return;
            const auto old = o.value("preloadMode").toString("PreloadForce");
            const auto path = MotionOcc::evaluatePulleyPreviewChain(o);
            const double installed = path.totalLengthMm;
            if (!stiffness->isValid() || !(stiffness->value() > 0.) ||
                (old == "FreeLength" ? !freeLen->isValid() || freeLen->value() <= 1.e-3 :
                                        !force->isValid() || !slack->isValid()) ||
                !MotionOcc::switchCableLengthMode(o, mode->currentData().toString(), installed, true) ||
                !std::isfinite(o.value("preloadForce").toDouble())) {
                QSignalBlocker b(mode);
                mode->setCurrentIndex(mode->findData(old));
                alarm(QStringLiteral("无法换算，请检查绳路、原长和轴向刚度。"));
                return;
            }
            force->setValue(o.value("preloadForce").toDouble());
            slack->setValue(o.value("initialSlack").toDouble());
            freeLen->setValue(o.value("freeLength").toDouble(installed));
            commit(o);
        });
        connect(stations, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int i) {
            const auto o = current();
            if (o.isEmpty() || i < 0) return;
            state->index = i;
            render(o, true);
        });
        const auto append = [=](int bodyId, const QVector3D& pos, const QVector3D& dir, double r) {
            auto o = current();
            if (o.isEmpty() || !(r >= 0.) || !std::isfinite(r) || !(dir.lengthSquared() > 1.e-8f)) return false;
            auto list = o.value("pulleys").toArray();
            if (list.size() >= 16) return false;
            state->index = int(list.size());
            list.append(QJsonObject{{"bodyId", bodyId}, {"center", makeVec3Json(pos)},
                {"axis", makeVec3Json(dir.normalized())}, {"radius", r}, {"wrapSide", 1},
                {"keepWrap", false}, {"frictionCoeff", .15}});
            o["pulleys"] = list;
            commit(o, true);
            return true;
        };
        connect(add, &QPushButton::clicked, panel, [=] {
            // 默认落在末跨所在平面内。仅构造可编辑初值，仍由绳路算法校核。
            const auto list = current().value("pulleys").toArray();
            const auto prev = list.isEmpty() ? QJsonObject{} : list.last().toObject();
            const auto a = readVec3Json(prev.value("center"), start->coordinate());
            const auto b = finish->coordinate();
            auto d = readVec3Json(prev.value("axis"), {0, 1, 0}).normalized();
            if (d.isNull()) d = QVector3D(0, 1, 0);
            auto normal = QVector3D::crossProduct(b - a, d).normalized();
            if (normal.isNull()) normal = QVector3D(0, 0, 1);
            append(-1, .5f * (a + b) + 30.f * normal, d, 12.);
        });
        for (auto* button : {remove, up, down}) {
            connect(button, &QPushButton::clicked, panel, [=] {
                auto o = current();
                auto list = o.value("pulleys").toArray();
                const int i = state->index;
                const int j = i + (button == up ? -1 : button == down ? 1 : 0);
                if (list.size() <= 1 || i < 0 || i >= list.size() || j < 0 || j >= list.size()) return;
                const auto item = list.takeAt(i);
                if (button != remove) list.insert(j, item);
                state->index = j;
                o["pulleys"] = list;
                commit(o, true);
            });
        }
        connect(pick, &QPushButton::toggled, panel, [=](bool on) {
            auto& hub = MxUi::MxPickTargetHub::instance();
            if (!on) { hub.deactivateReceiver(pick); return; }
            hub.activateReceiver(pick,
                [=](const MxGeo::MxAssemblyDocument& doc, const MxGeo::SmartPickHit& hit, float) {
                    if (current().isEmpty()) return false;
                    const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToPulleySeed(doc, m_motionDoc, hit);
                    if (!seed.valid) return false;
                    // 先结束拾取，再换轮，避免调用仍在执行的接收器。
                    const auto addSeed = append;
                    auto* wb = this;
                    MxUi::MxPickTargetHub::instance().deactivateReceiver(pick);
                    if (!addSeed(seed.bodyId, seed.centerMm, seed.axisDir, seed.radiusMm)) return false;
                    if (wb->m_host.setStatusBanner) wb->m_host.setStatusBanner(seed.summary);
                    return true;
                },
                [pick] { QSignalBlocker b(pick); pick->setChecked(false); },
                MxRender::PickFilterMode::SmartAll);
        });
        render(row, true);
        panel->setTeardownCallback([this, panel, state] {
            state->active = false;
            auto& hub = MxUi::MxPickTargetHub::instance();
            for (auto* w : panel->findChildren<QWidget*>())
                if (hub.isActiveOwner(w)) hub.deactivateReceiver(w);
            hub.deactivateReceiver(panel);
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });
        host->setMainWidget(panel);
        host->activatePanelDock();
    }
} // namespace MxMotionUi
