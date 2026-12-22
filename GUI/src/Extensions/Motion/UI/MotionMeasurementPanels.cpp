#pragma execution_character_set("utf-8")
#include "MotionMeasurementPanels.h"
#include "../MotionViewportPixels.h"
#include "MotionViewportNavigation.h"
#include "MotionCurveTable.h"
#include "MotionUiHelpers.h"
#include "MotionPanelHub.h"
#include "MotionVelocityCurveForce.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include "MotionPickRay.h"
#include "mGeoPartManager.h"
#include "mxr/view/SelectionCaculator.h"
#include <QPointer>
#include <QLabel>
#include <QToolButton>
#include <QPainterPath>
#include <QTextEdit>
#include <QPainter>
#include <QFile>
#include <cmath>
#include "NativePhysicalInput.h"
#include "mFramelessDialog.h"

#include <QDialogButtonBox>
#include <QApplication>
#include <QEventLoop>
#include <QKeyEvent>
#include <QToolTip>
#include <QFileDialog>
#include "MotionFunctionInputs.h"
#include "motion/functions/Function_Expr.h"
#include <QJsonDocument>
#include <QInputDialog>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QValidator>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace MxMotionExt {
namespace {
using namespace MotionOcc;
using MxFunctions::UiMetrics;

bool validateFormula(const QString& expr,const QString& unit,const NativeMotionDocument& doc,
                     bool spring,bool permitState,QString* error,QStringList* used=nullptr) {
    if(used) used->clear();
    if(expr.trimmed().isEmpty()) { if(error) *error="请填写表达式"; return false; }
    if(usesPhysicalInput(expr))
        return checkPhysicalInput(expr,unit,doc,error,used,permitState,spring);
    if(!permitState && QRegularExpression(R"(\b(?:x|v)\b)",QRegularExpression::CaseInsensitiveOption).match(expr).hasMatch()) {
        if(error) *error="目标指令只能使用时间、常量和全局参数。";
        return false;
    }
    // 与求解时装配的普通表达式共用编译器。附加载荷曲线的局部语法只在其专用编辑器可用。
    const motion::MotionFunction_Expr plain(expr.toStdString());
    if(plain.IsValid()){
        if(used)for(const auto& key:QStringList{"x","v"})
            if(QRegularExpression("\\b"+key+"\\b").match(expr).hasMatch())used->append(key);
        return true;
    }
    if(error){
        *error=QRegularExpression(R"(\b(?:if_pos|clamp|lerp)\s*\()").match(expr).hasMatch()
            ?QStringLiteral("该函数需要带单位的常量或模型变量。请核对输入与输出量纲。")
            :QStringLiteral("请检查变量、函数参数和括号。");
    }
    return false;
}

QString numberText(double x) { return QString::number(x,'g',8); }

class FunctionGraph final : public QWidget {
public:
    explicit FunctionGraph(QWidget* parent):QWidget(parent) {
        setMinimumHeight(120);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setMouseTracking(true);
    }
    void plot(QVector<double> x,QVector<double> y,QString label,QString unit) {
        xs=std::move(x); ys=std::move(y);
        abscissa=std::move(label); ordinate=std::move(unit);
        cursor=-1; update();
    }
    void clear() { ys.clear(); update(); }
protected:
    void mouseMoveEvent(QMouseEvent* event) override {
        if(ys.isEmpty()) return;
        cursor=std::clamp(qRound((event->pos().x()-area.left())/std::max(area.width(),1.)*(ys.size()-1)),0,ys.size()-1);
        update();
    }
    void leaveEvent(QEvent*) override { cursor=-1; update(); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const auto fg=palette().color(QPalette::Text);
        const auto line=palette().color(QPalette::Mid);
        const auto accent=palette().color(QPalette::Highlight);
        p.fillRect(rect(),palette().base());
        p.setPen(line); p.drawRect(rect().adjusted(0,0,-1,-1));
        if(ys.isEmpty()) {
            p.setPen(palette().color(QPalette::PlaceholderText));
            p.drawText(rect(),Qt::AlignCenter,QStringLiteral("设置输入后，按所选变量扫描曲线"));
            return;
        }
        const auto extremes=std::minmax_element(ys.cbegin(),ys.cend());
        double lo=*extremes.first,hi=*extremes.second;
        if(lo==hi) {const double pad=std::max(1.,std::abs(hi)*.1); lo-=pad; hi+=pad;}
        auto fmt=[](double x){return QString::number(x,'g',5);};
        const int gutter=std::max(fontMetrics().horizontalAdvance(fmt(lo)),fontMetrics().horizontalAdvance(fmt(hi)))+16;
        area=QRectF(gutter,25,width()-gutter-14,height()-50);
        if(area.isEmpty()) return;
        for(int k=0;k<=2;++k) {
            const auto y=area.top()+area.height()*.5*k;
            p.setPen(line); p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));
            p.setPen(fg); p.drawText(QRectF(2,y-10,area.left()-9,20),Qt::AlignRight|Qt::AlignVCenter,fmt(hi-(hi-lo)*.5*k));
        }
        p.drawText(QRectF(gutter,area.bottom()+2,area.width(),20),Qt::AlignLeft|Qt::AlignVCenter,fmt(xs.first()));
        p.drawText(QRectF(gutter,area.bottom()+2,area.width(),20),Qt::AlignRight|Qt::AlignVCenter,fmt(xs.last()));
        p.drawText(QRectF(gutter,area.bottom()+2,area.width(),20),Qt::AlignCenter,abscissa);
        p.drawText(8,17,ordinate);
        const auto pt=[&](int k) {
            return QPointF(area.left()+area.width()*k/(ys.size()-1),area.bottom()-(ys[k]-lo)*area.height()/(hi-lo));
        };
        QPainterPath path(pt(0));
        for(int i=1;i<ys.size();++i) path.lineTo(pt(i));
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(accent,1.8)); p.drawPath(path);
        if(cursor>=0) {
            p.setBrush(accent); p.drawEllipse(pt(cursor),3.5,3.5);
            p.setPen(fg);
            p.drawText(QRectF(50,2,width()-62,20),Qt::AlignRight|Qt::AlignVCenter,
                       numberText(xs[cursor])+"   →   "+numberText(ys[cursor])+" "+ordinate);
        }
    }
private:
    QVector<double> xs,ys;
    QString abscissa,ordinate;
    QRectF area;
    int cursor=-1;
};

// 只读拾取，屏蔽拾取完成广播，避免写入当前参数面板和全局选择集。
class VariablePick final : public QObject {
    QPointer<mxr::CCSMRendWidget> viewport;
    const NativeMotionDocument* document=nullptr;
    int dimension=3;
    int topologicalIndex=-1;
    QVector3D intersection;
    MotionPickRay* ray=nullptr;
    void savePickRay(const QPoint& point) {
        if(!ray || !viewport)return;
        const auto camera=viewport->getCameraController();
        if(!camera)return;
        const MotionViewportPixels scale(viewport,camera->getCameraState());
        const auto pixel=scale.point(point);
        const auto viewRay=camera->makeRay(pixel.x(),pixel.y());
        ray->origin={viewRay.origin.x,viewRay.origin.y,viewRay.origin.z};
        ray->direction={viewRay.dir.x,viewRay.dir.y,viewRay.dir.z};
        const auto o=camera->worldToScreen({intersection.x(),intersection.y(),intersection.z()});
        const auto q=camera->screenToWorld(o.x+float(scale.xScale),o.y,o.z);
        ray->pixelMm=glm::length(q-glm::vec3(intersection.x(),intersection.y(),intersection.z()));
        if(auto* pose=MotionDisplayedPose::find(viewport)){
            for(auto it=document->bodyPartBindings.cbegin();it!=document->bodyPartBindings.cend();++it) {
                if(!it.value().contains(body))continue;
                const auto current=pose->matrices.find(it.key());
                if(current!=pose->matrices.end())ray->bodyPose=current->second;
                break;
            }
        }
    }
    void pickPart(const QPoint& point) {
        auto* calc=viewport->getSelectionCaculator();
        const auto camera=viewport->getCameraController();
        if(!calc || !camera || !viewport->rect().contains(point))return;
        const auto pixel=MotionViewportPixels(viewport,camera->getCameraState()).point(point);
        QSignalBlocker block(calc);
        if(dimension>=0 && dimension<=2) {
            const bool edge=dimension==1,pointHit=dimension==0;
            mxr::SelectionCaculator::CaculateExternArg request{pointHit?mxr::PickFilter::PickGeoPoint:edge?mxr::PickFilter::PickGeoLine:mxr::PickFilter::PickGeoFace,
                mxr::PickMode::SoloPick,mxr::MultiplyPickMode::NoPick,0.f};
            calc->startPick({pixel},request);
            const auto hits=calc->getGeoSelectInfo()[pointHit?mxr::SelectionInfoType::GeoPoint:edge?mxr::SelectionInfoType::GeoEdge:mxr::SelectionInfoType::GeoFace];
            auto* mgr=viewport->getModelData().getGeoPartMgr();
            if(mgr && !hits.empty()) {
                for(const int partId:mgr->getPartList()) {
                    auto* part=mgr->getPartPtrById(partId);
                    if(!part) continue;
                    const auto& topology=part->getTopologyByDimension(dimension);
                    const auto pos=std::find(topology.begin(),topology.end(),hits.front().id);
                    if(pos==topology.end()) continue;
                    // 多实例中只有唯一定位成功才接受。拓扑编号按零件内部序号，从 1 开始。
                    if(topologicalIndex>=0) {
                        body=topologicalIndex=-1;
                        if(document)QToolTip::showText(QCursor::pos(),"该几何属于多个实例，请重新选择。",viewport);
                        return;
                    }
                    body=partId;
                    topologicalIndex=1+static_cast<int>(pos-topology.begin());
                }
                if(topologicalIndex>=0) {intersection=hits.front().intersection_point;savePickRay(point);wait.quit();return;}
            }
            if(document)QToolTip::showText(QCursor::pos(),pointHit?"请选择几何顶点。":edge?"请选择几何边。":"请选择几何面。",viewport);
            return;
        }
        const auto flags=static_cast<mxr::PickFilter>(static_cast<quint64>(mxr::PickFilter::PickGeoPart) |
                                                       static_cast<quint64>(mxr::PickFilter::PickMeshPart));
        mxr::SelectionCaculator::CaculateExternArg request{flags,mxr::PickMode::SoloPick,mxr::MultiplyPickMode::NoPick,0.f};
        calc->startPick({pixel},request);
        const auto geo=calc->getGeoSelectInfo()[mxr::SelectionInfoType::GeoPart];
        const auto mesh=calc->getMeshSelectComputeData()[mxr::SelectionInfoType::MeshPart];
        const int part=!geo.empty()?geo.front().id:!mesh.empty()?mesh.front().part_id:-1;
        if(dimension==5 && part>=0){body=part;wait.quit();return;}
        if(!document)return;
        for(auto it=document->bodyPartBindings.cbegin();it!=document->bodyPartBindings.cend();++it) {
            if(part<0 || !it.value().contains(part)) continue;
            body=dimension==4?part:it.key();wait.quit();return;
        }
        QToolTip::showText(QCursor::pos(),"未选中已绑定的零件。请重选，按 Esc 返回。",viewport);
    }
    QEventLoop wait;
    int body=-1;
    bool eventFilter(QObject* item,QEvent* ev) override {
        if(!viewport) {wait.quit();return false;}
        if(routeViewNavigation(item,ev)) return true;
        const auto t=ev->type();
        // 视口和主窗口都可注册 Esc 快捷键。先声明本次拾取拥有按键，避免 Qt 把按键转换成随后被屏蔽的快捷键事件。
        if(t==QEvent::ShortcutOverride && static_cast<QKeyEvent*>(ev)->key()==Qt::Key_Escape) {
            ev->accept();
            return true;
        }
        if(t==QEvent::KeyPress) {
            const auto key=static_cast<QKeyEvent*>(ev)->key();
            if(key==Qt::Key_Escape) wait.quit();
            return key!=Qt::Key_Shift && key!=Qt::Key_Control;
        }
        if(t==QEvent::Shortcut) return true;
        if(t==QEvent::Close && item==viewport->window()) {wait.quit();ev->ignore();return true;}
        if(t==QEvent::MouseButtonPress || t==QEvent::MouseButtonDblClick) {
            auto* widget=qobject_cast<QWidget*>(item);
            if(widget && widget!=viewport && !viewport->isAncestorOf(widget)) {wait.quit();return true;}
            auto* click=static_cast<QMouseEvent*>(ev);
            if(click->button()==Qt::LeftButton) {
                pickPart(viewport->mapFromGlobal(click->globalPos()));
                return true;
            }
        }
        return false;
    }
public:
    explicit VariablePick(mxr::CCSMRendWidget* view,MotionPickRay* r=nullptr):viewport(view),ray(r) {}
    int topologyAt(const QPoint& p,int dim,int& index,const NativeMotionDocument* doc=nullptr) {
        document=doc;
        dimension=dim;
        pickPart(p);
        index=topologicalIndex;
        return body;
    }
    int partAt(const QPoint& p) {
        dimension=5;
        pickPart(p);
        return body;
    }
    int select(const NativeMotionDocument& doc,int dim=3,int* topology=nullptr,QVector3D* at=nullptr) {
        dimension=dim;
        if(!viewport || !viewport->isVisible()) return -1;
        document=&doc;
        connect(viewport.data(),&QObject::destroyed,&wait,&QEventLoop::quit);
        viewport->setFocus();
        const QString hint=dim==5?"选择零件，按 Esc 返回。":dim==4?"选择已绑定的零件，按 Esc 返回。":dim==3?"选择一个运动体以查看变量，按 Esc 返回函数编辑器。":
            dim==0?"选择几何顶点，按 Esc 取消。":dim==1?"选择几何边，按 Esc 取消。":"选择几何面，按 Esc 取消。";
        QToolTip::showText(viewport->mapToGlobal(QPoint(15,18)),hint,viewport,{},60000);
        const auto prior=qApp->property("mxTrialPicking");
        qApp->setProperty("mxTrialPicking",true);
        qApp->installEventFilter(this);
        wait.exec();
        qApp->removeEventFilter(this);
        qApp->setProperty("mxTrialPicking",prior);
        if(at && topologicalIndex>=0)*at=intersection;
        QToolTip::hideText();
        if(topology) *topology=topologicalIndex;
        return body;
    }
};

class FunctionDialog final : public MechMainWindow::mFramelessDialog {
public:
    static constexpr int PickBody=3;
    bool editWithViewport(mxr::CCSMRendWidget* view) {
        for(;;) {
            const int result=exec();
            if(result!=PickBody) return result==Accepted;
            const int id=VariablePick(view).select(doc);
            if(id<0) continue;
            const QString prefix="B"+QString::number(id)+"_";
            findChild<QLineEdit*>("mxVariableFilter")->setText(prefix);
            const auto rows=tree->findItems(prefix+"P_X",Qt::MatchExactly|Qt::MatchRecursive,1);
            if(!rows.isEmpty()) {
                tree->setCurrentItem(rows.front());
                tree->scrollToItem(rows.front());
            }
        }
    }
    FunctionDialog(QWidget* parent,const NativeMotionDocument& model,const QString& expr,
                   const QString& unit,bool spring,bool allowState,double duration,bool acceptedFrame=false)
        :mFramelessDialog(parent),doc(model),output(unit),isSpring(spring),permitState(allowState),accepted(acceptedFrame),endTime(duration) {
        setObjectName("mxMeasurementFunction");
        setWindowTitle(QStringLiteral("函数编辑器   ·   输出 %1").arg(unit));
        resize(940,620);
        auto* root=new QVBoxLayout;
        const int pad=UiMetrics::windowInset();
        root->setContentsMargins(pad,pad,pad,pad);
        root->setSpacing(UiMetrics::rowGap());
        auto* panes=new QSplitter(Qt::Horizontal);
        panes->setChildrenCollapsible(false);
        root->addWidget(panes,1);
        auto* left=new QWidget;
        auto* side=new QVBoxLayout(left);
        side->setContentsMargins(0,0,6,0);
        panes->addWidget(left);
        auto* filter=new QLineEdit;
        filter->setObjectName("mxVariableFilter");
        filter->setClearButtonEnabled(true);
        filter->setPlaceholderText("按名称、标识或单位查找");
        filter->setToolTip("多个关键词用空格分隔。");
        auto* search=new QHBoxLayout;
        search->setSpacing(UiMetrics::rowGap());
        search->addWidget(filter,1);
        auto* pick=new QPushButton("拾取体");
        pick->setObjectName("mxPickFunctionBody");
        pick->setToolTip("在视口中选择运动体，双击所需变量插入函数。");
        pick->setVisible(!qobject_cast<QDialog*>(parent) && !QApplication::activeModalWidget());
        search->addWidget(pick);
        side->addLayout(search);
        connect(pick,&QPushButton::clicked,this,[this]{done(PickBody);});
        tree=new QTreeWidget;
        tree->setObjectName("mxFunctionVariables");
        tree->setHeaderLabels({"模型变量","标识","单位"});
        tree->setUniformRowHeights(true);
        tree->setAlternatingRowColors(true);
        tree->setIndentation(14);
        tree->header()->setStretchLastSection(false);
        tree->header()->setMinimumSectionSize(56);
        tree->header()->setSectionResizeMode(0,QHeaderView::Stretch);
        tree->header()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
        tree->header()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
        side->addWidget(tree,1);
        auto* insert=new QPushButton("插入变量");
        insert->setObjectName("mxInsertFunctionVariable");
        insert->setEnabled(false);
        tree->setToolTip("双击变量插入到光标处。悬停在灰色项上查看原因。");
        auto* hint=new QLabel;
        hint->setTextFormat(Qt::PlainText);
        hint->setWordWrap(true);
        hint->hide();
        side->addWidget(hint);
        auto* delayed=new QPushButton("插入上一步");
        auto* seed=new QLineEdit;
        seed->setObjectName("mxPreviousSeed");
        seed->setToolTip("仿真首步的输入值。可填写带单位的数值。");
        seed->setMinimumWidth(45);
        seed->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        seed->hide();
        delayed->setObjectName("mxInsertPreviousVariable");
        delayed->setToolTip("读取上个已接受结果帧的值。首次求解前使用您指定的初始值。");
        delayed->setEnabled(false);
        delayed->setVisible(!accepted && permitState);
        auto* variableButtons=new QHBoxLayout;
        variableButtons->addWidget(insert);variableButtons->addWidget(seed,1);variableButtons->addWidget(delayed);
        side->addLayout(variableButtons);
        auto* right=new QWidget;
        panes->addWidget(right);
        auto* work=new QVBoxLayout(right);
        work->setContentsMargins(6,0,0,0);
        auto* bar=new QHBoxLayout;
        auto* examples=new QComboBox;examples->setObjectName("mxFunctionTemplates");
        examples->addItem("插入函数…");
        examples->addItem("最小值","min(, )");
        examples->addItem("最大值","max(0, )");
        examples->addItem("限幅","clamp(, 0, 1["+unit+"])");
        examples->addItem("条件分支","if_pos(, 1["+unit+"], 0)");
        examples->addItem("线性过渡","lerp(t, 0s, 0, 1s, 1["+unit+"])");
        examples->addItem("平滑过渡","step(t, 0s, 0, 1s, 1["+unit+"])");
        if(unit=="N" && permitState) {
            examples->addItem("压缩弹簧","20[N/mm] * max(0mm, 100mm - )");
            examples->addItem("分级弹簧","10[N/mm] * max(0mm, 100mm - ) + 30[N/mm] * max(0mm, 80mm - )");
        }
        examples->addItem("两分量方向角","atan2(, )");
        examples->addItem("平方根","sqrt( )");
        examples->addItem("绝对值","abs( )");
        examples->addItem("正弦","sin( )");
        examples->addItem("余弦","cos( )");
        auto* curveButton=new QPushButton("试验曲线…");
        curveButton->setObjectName("mxMeasuredCurve");
        auto* readButton=new QPushButton("载入公式…");
        auto* saveButton=new QPushButton("保存公式…");
        bar->addWidget(new QLabel("表达式"));
        bar->addWidget(examples,1);
        bar->addWidget(curveButton);
        bar->addWidget(readButton);
        bar->addWidget(saveButton);
        work->addLayout(bar);
        edit=new QPlainTextEdit;
        edit->setObjectName("mxFunctionExpression");
        MxFormulaUi::usePanelFont(edit);
        edit->setPlaceholderText("输入表达式");
        edit->setToolTip("t 表示时间，单位为秒。带单位的常量可写成 20[N/mm]。");
        edit->setMinimumHeight(68); edit->setMaximumHeight(114);
        work->addWidget(edit,1);
        status=new QLabel;
        status->setObjectName("mxFunctionStatus");
        status->setWordWrap(true);
        status->setTextFormat(Qt::PlainText);
        work->addWidget(status);
        inputs=new QTableWidget(0,4);
        inputs->setObjectName("mxFunctionInputs");
        inputs->setHorizontalHeaderLabels({"输入","标识","单位","试算值"});
        inputs->verticalHeader()->hide();
        inputs->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        inputs->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        inputs->setColumnWidth(1,80); inputs->setColumnWidth(2,65); inputs->setColumnWidth(3,100);
        inputs->setMinimumHeight(90); inputs->setMaximumHeight(165);
        work->addWidget(inputs,1);
        auto* trial=new QHBoxLayout;
        auto* evaluate=new QPushButton("单点试算");
        evaluate->setObjectName("mxTryFunction");
        result=new QLabel;
        result->setObjectName("mxFunctionOutput");
        result->setTextInteractionFlags(Qt::TextSelectableByMouse);
        result->setTextFormat(Qt::PlainText);
        result->setWordWrap(true);
        trial->addWidget(evaluate);
        trial->addWidget(result,1);
        work->addLayout(trial);
        auto* scanBar=new QHBoxLayout;
        axis=new QComboBox;
        axis->setObjectName("mxScanAxis");
        from=new QLineEdit("0"); to=new QLineEdit(numberText(endTime));
        from->setObjectName("mxScanMinimum");to->setObjectName("mxScanMaximum");
        from->setMinimumWidth(48); to->setMinimumWidth(48);
        auto* scan=new QPushButton("扫描曲线");
        scan->setObjectName("mxScanFunction");
        scanBar->addWidget(axis,2);scanBar->addWidget(from,1);
        scanBar->addWidget(new QLabel("至")); scanBar->addWidget(to,1);scanBar->addWidget(scan);
        work->addLayout(scanBar);
        graph=new FunctionGraph(right);
        work->addWidget(graph,2);
        panes->setSizes({345,535});
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        ok=buttons->button(QDialogButtonBox::Ok);
        ok->setText("确定"); ok->setObjectName("mxAcceptFunction");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        root->addWidget(buttons);
        setExternalLayout(root);
        for(auto* b:findChildren<QPushButton*>()) b->setAutoDefault(false);
        populateTree();
        connect(filter,&QLineEdit::textChanged,this,[this](const QString& text){
            MxFormulaUi::filterInputs(tree,text);
        });
        connect(tree,&QTreeWidget::itemCollapsed,this,[this](QTreeWidgetItem* group){
            if(tree->currentItem() && tree->currentItem()->parent()==group)tree->setCurrentItem(group);
        });
        connect(tree,&QTreeWidget::currentItemChanged,this,[=](QTreeWidgetItem* row){
            const auto info=variables.value(row?row->text(1):QString());
            delayed->setEnabled(info.canDelay);
            seed->clear();
            seed->setVisible(info.canDelay && !accepted && permitState);
            seed->setPlaceholderText("初值 ("+(info.unit.isEmpty()?QStringLiteral("1"):info.unit)+")");
            insert->setEnabled(!info.key.isEmpty() && info.unavailable.isEmpty());
            // 树中已有名称、标识和单位，只在选择常量或不可用项时补充信息。
            const auto detail=!info.unavailable.isEmpty()?info.unavailable:
                              (info.constant && !info.key.isEmpty()?info.key+" = "+numberText(info.value)+" "+info.unit:QString());
            hint->setText(detail);
            hint->setVisible(!detail.isEmpty());
        });
        connect(delayed,&QPushButton::clicked,this,[this,seed]{
            auto* row=tree->currentItem();
            if(!MxFormulaUi::selectable(row))return;
            const auto info=variables.value(row?row->text(1):QString());
            if(!info.canDelay) return;
            const auto u=info.unit.isEmpty()?QStringLiteral("1"):info.unit;
            double value=0;
            QString error;
            if(!parsePhysicalValue(seed->text(),u,value,error)){
                result->setText(seed->text().trimmed().isEmpty()?QStringLiteral("请输入初值。"):error);
                seed->setFocus();seed->selectAll();return;
            }
            insertText("prev("+info.key+", "+QString::number(value,'g',17)+"["+u+"])");
        });
        connect(curveButton,&QPushButton::clicked,this,[this]{insertTable();});
        connect(insert,&QPushButton::clicked,this,[this]{
            auto* row=tree->currentItem();
            if(MxFormulaUi::selectable(row) && variables.value(row->text(1)).unavailable.isEmpty())insertText(row->text(1));
        });
        connect(tree,&QTreeWidget::itemDoubleClicked,this,[this](QTreeWidgetItem* row) {
            const auto info=variables.value(row->text(1));
            if(!info.key.isEmpty() && info.unavailable.isEmpty()) insertText(info.key);
        });
        connect(examples,qOverload<int>(&QComboBox::activated),this,[=](int index){
            if(index>0) MxFormulaUi::insertTemplate(edit,examples->itemData(index).toString());
            examples->setCurrentIndex(0);
        });
        connect(edit,&QPlainTextEdit::textChanged,this,[this]{ refresh(); });
        connect(inputs,&QTableWidget::cellChanged,this,[this](int,int){clearPreview();});
        connect(axis,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{resetAxis();});
        for(auto* line:{from,to}) connect(line,&QLineEdit::textChanged,this,[this]{clearPreview();});
        connect(evaluate,&QPushButton::clicked,this,[this]{preview(false);});
        connect(scan,&QPushButton::clicked,this,[this]{preview(true);});
        connect(saveButton,&QPushButton::clicked,this,[this]{formulaFile(true);});
        connect(readButton,&QPushButton::clicked,this,[this]{formulaFile(false);});
        connect(buttons,&QDialogButtonBox::accepted,this,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        edit->setPlainText(expr);
        refresh();
        if(expr.isEmpty() || expr=="0") edit->selectAll();
        else edit->moveCursor(QTextCursor::End);
        edit->setFocus();
    }
    QString expression() const {return edit->toPlainText().trimmed();}
    void preview(bool scan) {
        if(!ok->isEnabled()) return;
        clearPreview();
        QMap<QString,double> test;
        QString error;
        const auto horizontal=axis->currentData().toString();
        for(int i=0;i<inputs->rowCount();++i) {
            const auto key=inputs->item(i,1)->text();
            if(variables[key].constant || (scan && key==horizontal)) continue;
            double value=0;
            if(!parsePhysicalValue(inputs->item(i,3)->text(),variables[key].unit,value,error)) {
                inputs->setCurrentCell(i,3);
                result->setText(QString("请给 %1 输入试算值（%2）").arg(variables[key].title,variables[key].unit));
                return;
            }
            test[key]=value;
        }
        QVector<double> xs,ys;
        if(scan) {
            double start=0,end=0;
            if(!parsePhysicalValue(from->text(),variables[horizontal].unit,start,error) ||
               !parsePhysicalValue(to->text(),variables[horizontal].unit,end,error) || start>=end) {
                result->setText("请填写单位相符且递增的扫描范围");return;
            }
            for(int i=0;i<=200;++i) xs.push_back(start+(end-start)*i/200.);
        } else xs.push_back(test["t"]);
        if(accepted || usesPhysicalInput(expression())) {
            if(!scanPhysicalInput(expression(),output,doc,test,test["t"],scan?horizontal:"t",xs,ys,error,
                                  permitState,isSpring,accepted)) {
                graph->clear(); result->setText(error);return;
            }
        } else {
            // 旧工程的纯数字表达式沿用字段单位及原有时间求值器。
            const motion::MotionFunction_Expr plain(expression().toStdString());
            if(!plain.IsValid())return;
            for(double sample:xs){
                if(scan)test[horizontal]=sample;
                try{
                    const auto y=plain.Evaluate(test.value("t"),test.value("x"),test.value("v"));
                    if(!std::isfinite(y))throw std::domain_error("non-finite");
                    ys.append(y);
                }catch(const std::exception&){
                    graph->clear();
                    result->setText(QString("在 %1 = %2 %3 处无法求值，请检查分母和函数定义域。")
                        .arg(scan?horizontal:"t",numberText(sample),variables.value(scan?horizontal:"t").unit));
                    return;
                }
            }
        }
        if(!scan) result->setText("结果   "+numberText(ys[0])+" "+output);
        else {
            graph->plot(xs,ys,axis->currentText(),output);
            auto bounds=std::minmax_element(ys.cbegin(),ys.cend());
            result->setText("最小 "+numberText(*bounds.first)+"   最大 "+numberText(*bounds.second)+" "+output+"   ·   201 点试算");
        }
    }
private:
    NativeMotionDocument doc;
    QString output;
    bool isSpring,permitState,accepted;
    double endTime;
    QTreeWidget* tree=nullptr;
    QPlainTextEdit* edit=nullptr;
    QTableWidget* inputs=nullptr;
    QComboBox* axis=nullptr;
    QLineEdit *from=nullptr,*to=nullptr;
    QLabel *result=nullptr,*status=nullptr;
    QPushButton* ok=nullptr;
    FunctionGraph* graph=nullptr;
    QMap<QString,PhysicalInputVariable> variables;
    QMap<QString,QString> testValues;

    void populateTree() {
        auto vars=physicalInputVariables(doc,accepted);
        if(accepted)vars.prepend({"tau","局部时间","s","本元件",{}});
        vars.prepend({"t",accepted?"全局时间":"时间","s","本元件",{}});
        if(isSpring) {
            vars.prepend({"v","变形速度",output=="N"?"mm/s":"°/s","本元件",{}});
            vars.prepend({"x","变形量",output=="N"?"mm":"°","本元件",{}});
        }
        QStringList groups{"本元件","测量","全局参数","运动体","标记点","运动副","驱动"};
        for(const auto& item:vars) if(!groups.contains(item.category)) groups<<item.category;
        for(const auto& group:groups) {
            QTreeWidgetItem* parent=nullptr;
            for(auto item:vars) {
                if(item.category!=group) continue;
                if(!permitState && item.key!="t") {
                    item.canDelay=false;
                    if(!item.constant)
                        item.unavailable="目标指令只能使用时间、常量或参数。需要实时反馈时请使用控制器或时序条件。";
                }
                variables.insert(item.key,item);
                if(!parent) {
                    parent=new QTreeWidgetItem(tree,QStringList{group});
                    parent->setFirstColumnSpanned(true);
                    parent->setExpanded(group=="本元件" || group=="测量");
                }
                auto* row=new QTreeWidgetItem(parent,{item.title,item.key,item.unit});
                for(int i=0;i<3;++i) {
                    row->setToolTip(i,item.unavailable.isEmpty()?item.title+"\n双击插入变量":item.unavailable);
                    if(!item.unavailable.isEmpty()) row->setForeground(i,palette().brush(QPalette::Disabled,QPalette::Text));
                }
            }
        }
    }
    void insertText(const QString& text) {
        QTextCursor cursor=edit->textCursor();
        cursor.insertText(text);
        edit->setTextCursor(cursor);edit->setFocus();
    }
    void clearPreview() {
        graph->clear();result->clear();
    }
    void resetAxis() {
        from->setText("0");
        to->setText(axis->currentData().toString()=="t"?numberText(endTime):QString());
        to->setPlaceholderText(variables[axis->currentData().toString()].unit);
        clearPreview();
    }
    void refresh() {
        QStringList used;
        QString error;
        const auto expr=expression();
        const bool typed=accepted || usesPhysicalInput(expr);
        const bool valid=accepted?checkAcceptedCondition(expr,output,doc,&error,&used):validateFormula(expr,output,doc,isSpring,permitState,&error,&used);
        ok->setEnabled(valid);
        status->setStyleSheet(valid?"":"color:#bb3326;");
        status->setText(valid?(typed?"量纲正确   ·   输出 "+output:"输出单位   "+output):error);
        QList<QTextEdit::ExtraSelection> selections;
        if(!valid) {
            const auto pos=QRegularExpression(" @(\\d+)$").match(error);
            if(pos.hasMatch()) {
                QTextEdit::ExtraSelection sel;
                sel.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                sel.format.setUnderlineColor(QColor(195,45,35));
                sel.cursor=edit->textCursor();
                const int idx=QString::fromUtf8(expr.toUtf8().left(pos.captured(1).toInt()-1)).size();
                sel.cursor.setPosition(std::min(idx,expr.size()));
                sel.cursor.movePosition(QTextCursor::PreviousWord,QTextCursor::KeepAnchor);
                selections.append(sel);
            }
        }
        edit->setExtraSelections(selections);
        clearPreview();
        QSignalBlocker tableBlock(inputs),axisBlock(axis);
        for(int i=0;i<inputs->rowCount();++i)
            testValues[inputs->item(i,1)->text()]=inputs->item(i,3)->text();
        const QString oldAxis=axis->currentData().toString();
        axis->clear();
        if(!used.contains("t")) used.prepend("t");
        // 旧式标量力与力矩的相对位移和速率由载荷回调提供。试算中明确要求输入，不随时间臆设。
        if(!isSpring && !typed){
            const bool torque=output=="N·mm" || output=="N*mm";
            if(used.contains("x"))variables["x"]={"x",torque?"相对转角":"相对位移",torque?"rad":"mm","本元件",{}};
            if(used.contains("v"))variables["v"]={"v",torque?"相对角速度":"相对速度",torque?"rad/s":"mm/s","本元件",{}};
        }
        inputs->setRowCount(0);
        for(const auto& key:used) {
            auto it=variables.constFind(key);
            if(it==variables.cend()) continue;
            auto& v=it.value();
            if(!v.constant) axis->addItem(key+"  ("+v.unit+")",key);
            const int row=inputs->rowCount();
            inputs->insertRow(row);
            const QString val=v.constant?numberText(v.value):testValues.value(key,key=="t"?"0":"");
            QStringList text{v.title,key,v.unit,val};
            for(int col=0;col<4;++col) {
                auto* cell=new QTableWidgetItem(text[col]);
                cell->setToolTip(text[col]);
                if(col<3 || v.constant) cell->setFlags(cell->flags()&~Qt::ItemIsEditable);
                else cell->setBackground(palette().alternateBase());
                inputs->setItem(row,col,cell);
            }
        }
        int previous=axis->findData(oldAxis);
        if(previous<0 || (oldAxis=="t" && axis->count()==2 && !expr.contains(QRegularExpression("\\b(t|time)\\b"))))
            previous=axis->count()>1?1:0;
        axis->setCurrentIndex(previous);
        if(axis->currentData().toString()!=oldAxis) resetAxis();
    }
    void insertTable() {
        QStringList choices{"t   ·   时间  (s)"},keys{"t"};
        int start=0;
        for(const auto& info:variables) {
            if(info.constant || info.key=="t" || !info.unavailable.isEmpty()) continue;
            if(tree->currentItem() && tree->currentItem()->text(1)==info.key) start=choices.size();
            choices<<info.key+"   ·   "+info.title+"  ("+info.unit+")";
            keys<<info.key;
        }
        bool confirmed=false;
        auto pick=QInputDialog::getItem(this,"试验曲线","请选择横坐标。文件首行示例为 位移[mm],载荷[N]。",
                                       choices,start,false,&confirmed);
        if(!confirmed) return;
        const auto key=keys[choices.indexOf(pick)];
        QStringList policies{"超过范围时报错","保持两端值"};
        pick=QInputDialog::getItem(this,"线性插值","超出试验区间时",policies,0,false,&confirmed);
        if(!confirmed) return;
        const auto path=QFileDialog::getOpenFileName(this,"导入两列试验数据","","试验曲线 (*.csv *.tsv *.txt)");
        if(path.isEmpty()) return;
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)) {result->setText(file.errorString());return;}
        QString expr,err;
        if(!MxMotionExt::reviewMeasuredCurve(this,file.read(4*1024*1024+1),key,variables.value(key).unit,
                                    pick==policies.last(),expr,err)) {result->setText(err);return;}
        insertText(expr);
    }
    void formulaFile(bool save) {
        const QString filter="函数文件 (*.json)";
        const auto path=save?QFileDialog::getSaveFileName(this,"保存公式","",filter)
                            :QFileDialog::getOpenFileName(this,"载入公式","",filter);
        if(path.isEmpty()) return;
        if(save) {
            if(!ok->isEnabled()) {result->setText("请先修正表达式");return;}
            QJsonObject names;
            for(int i=0;i<inputs->rowCount();++i)
                names[inputs->item(i,1)->text()]=inputs->item(i,0)->text();
            const auto bytes=QJsonDocument(QJsonObject{{"kind","MotionFunction/1"},{"unit",output},
                {"expression",expression()},{"variables",names}}).toJson();
            QSaveFile file(path);
            if(!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
                result->setText(file.errorString());
            else result->setText("公式已保存");
        } else {
            QFile file(path);
            if(!file.open(QIODevice::ReadOnly)) {result->setText(file.errorString());return;}
            const auto data=QJsonDocument::fromJson(file.read(3*1024*1024)).object();
            if(data.value("kind")!="MotionFunction/1" || data.value("unit").toString()!=output) {
                result->setText("文件无效或输出单位与当前字段不同");return;
            }
            auto expr=data.value("expression").toString();
            const auto names=data.value("variables").toObject();
            QStringList replaced;
            for(const auto& key:names.keys()) {
                if(variables.value(key).title==names.value(key).toString()) continue;
                expr.replace(QRegularExpression("\\b"+QRegularExpression::escape(key)+"\\b"),"UNBOUND_"+key);
                replaced.append(names.value(key).toString());
            }
            edit->selectAll(); edit->insertPlainText(expr);
            if(!replaced.isEmpty()) result->setText("请重新选择变量   "+replaced.join("、"));
        }
    }
};
} // namespace


int placementTopologyAt(mxr::CCSMRendWidget* view,const QPoint& p,int dim,int& index) {
    index=-1;
    if(!view || dim<0 || dim>2)return -1;
    return VariablePick(view).topologyAt(p,dim,index);
}
int motionAnchorAt(mxr::CCSMRendWidget* view,const QPoint& point,const NativeMotionDocument& doc,int dim,int& index,MotionPickRay& ray) {
    index=-1;
    if(!view || dim<0 || dim>2)return -1;
    return VariablePick(view,&ray).topologyAt(point,dim,index,&doc);
}
int placementPartAt(mxr::CCSMRendWidget* view,const QPoint& point) {
    if(!view)return -1;
    return VariablePick(view).partAt(point);
}
int pickTrialTopology(const NativeMotionDocument& doc,int dimension,int& index,QVector3D* hit) {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm) return -1;
    return VariablePick(vm->getPreRenderWidget()).select(doc,dimension,&index,hit);
}

int pickMotionAnchor(const NativeMotionDocument& doc,int dimension,int& index,MotionPickRay& ray) {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    if(!vm)return -1;
    return VariablePick(vm->getPreRenderWidget(),&ray).select(doc,dimension,&index);
}

int pickMeasurementFeature(const NativeMotionDocument& doc,bool edge,int& index) {
    return pickTrialTopology(doc,edge?1:2,index);
}

ModelData::mModelData* activeMeasurementModel() {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    return vm?vm->getModelData():nullptr;
}

MotionOcc::NativeMotionDocument measurementDocument() {
    auto* model=activeMeasurementModel();
    if(!model) return {};
    auto& rec=MotionModelStore::instance().ensure(model);
    syncRecordToDocument(model,rec);
    return rec.extDoc;
}

void replaceMeasurementRow(MotionOcc::NativeMotionDocument& doc,const QString& collection,const QJsonObject& row) {
    auto data=doc.root.value("motionData").toObject();
    auto list=data.value(collection).toArray();
    int i=0;
    for(;i<list.size();++i) if(list.at(i).toObject().value("id")==row.value("id")) break;
    if(i<list.size()) list.replace(i,row);
    else list.append(row);
    data[collection]=list;
    doc.root["motionData"]=data;
}

bool checkModelFormula(const QString& expr,const QString& unit,bool spring,bool timeOnly,QString& error) {
    // 普通公式输入不遍历整个模型。模型变量在打开编辑器和接受表达式时按当前模型解析。
    const auto doc=MotionOcc::usesPhysicalInput(expr)?measurementDocument():MotionOcc::NativeMotionDocument{};
    return validateFormula(expr,unit,doc,spring,!timeOnly,&error);
}

bool editModelFormula(QWidget* owner,QString& expression,const QString& unit,bool spring,bool timeOnly,
                      bool accepted,bool preview,const MotionOcc::NativeMotionDocument* document) {
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    const auto doc=document?*document:measurementDocument();
    const int sid=MotionPanelHub::instance()->defaultScenarioId();
    auto duration=doc.entity("scenarios",sid).value("endTime").toDouble(1.);
    FunctionDialog dialog(motionDialogParent(owner),doc,expression,unit,spring,!timeOnly,duration,accepted);
    if(preview) dialog.preview(true);
    if(!dialog.editWithViewport(vm?vm->getPreRenderWidget():nullptr)) return false;
    expression=dialog.expression();
    return true;
}
namespace {
// 数值框来自公用控件库。只在提交带单位的固定量之前换算，避免旧数值解析把非法输入写为零。
class QuantityFilter final : public QValidator {
    QString previous;
    QPointer<const QValidator> numeric;
    MxFunctions::mCalcLineEdit* field;
    static bool hasUnits(const QString& text) {
        // 未知或尚未输入完的单位也要交给量纲解析器，不能被截断成前面的数字。
        static const QRegularExpression suffix(QStringLiteral(R"([0-9.]\s*[a-zA-Z°%µμΩ])"));
        return MotionOcc::usesPhysicalInput(text) || suffix.match(text).hasMatch();
    }
public:
    explicit QuantityFilter(MxFunctions::mCalcLineEdit* edit)
        :QValidator(edit),previous(edit->text()),numeric(edit->validator()),field(edit) {}
    State validate(QString& text,int& pos) const override {
        if(!field->property("mxQuantityUnit").toString().isEmpty() && hasUnits(text))return Acceptable;
        return numeric?numeric->validate(text,pos):Acceptable;
    }
    bool eventFilter(QObject* obj,QEvent* event) override {
        auto* edit=static_cast<MxFunctions::mCalcLineEdit*>(obj);
        if(event->type()==QEvent::FocusIn && !hasUnits(edit->text())) previous=edit->text();
        if ((event->type()==QEvent::ShortcutOverride || event->type()==QEvent::KeyPress) &&
            static_cast<QKeyEvent*>(event)->key()==Qt::Key_Escape && !edit->isReadOnly() &&
            edit->text()!=previous && hasUnits(edit->text())) {
            event->accept();
            if (event->type()==QEvent::KeyPress) {
                edit->setExpression(previous);
                edit->setModified(false);
                edit->selectAll();
                QToolTip::hideText();
            }
            return true;
        }
        const bool enter=event->type()==QEvent::KeyPress &&
            (static_cast<QKeyEvent*>(event)->key()==Qt::Key_Enter || static_cast<QKeyEvent*>(event)->key()==Qt::Key_Return);
        if((enter || event->type()==QEvent::FocusOut) && !edit->isReadOnly()) {
            const auto text=edit->text().trimmed();
            const auto unit=edit->property("mxQuantityUnit").toString();
            if(!unit.isEmpty() && hasUnits(text)) {
                QString issue;
                double value=0;
                if(!MotionOcc::parsePhysicalValue(text,unit,value,issue) || !std::isfinite(value)) {
                    QToolTip::showText(edit->mapToGlobal(QPoint(0,edit->height())),issue,edit);
                    if(enter) {edit->selectAll();return true;}
                    // 需要显式执行的检查须保留错误输入。旧控件失焦时会把文本替换成上次的值。
                    if(edit->property("mxKeepInvalidQuantity").toBool()) return true;
                    edit->setExpression(previous);
                } else {
                    previous=QString::number(value,'g',15);
                    edit->setExpression(previous);
                }
            } else if(!text.isEmpty()) previous=text;
        }
        return false;
    }
};
}
void setMotionQuantityUnit(MxFunctions::mCalcLineEdit* edit,const QString& unit) {
    if(!edit) return;
    if(!edit->property("mxQuantityUnit").isValid()) {
        auto* filter=new QuantityFilter(edit);
        edit->setValidator(filter);
        edit->installEventFilter(filter);
    }
    edit->setProperty("mxQuantityUnit",unit);
    edit->setUnit(unit);
}
} // namespace MxMotionExt
