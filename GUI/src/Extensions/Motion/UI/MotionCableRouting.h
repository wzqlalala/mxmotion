#pragma once
#pragma execution_character_set("utf-8")

#include "MotionCableRouteCursor.h"
#include "MotionCableControls.h"
#include "MotionCableWeightPreview.h"
#include "MotionCableFitStudy.h"
#include "NativeCableRouteSearch.h"
#include "NativeCableHarness.h"
#include "NativePhysicalInput.h"
#include "mFoldSection.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QCursor>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMouseEvent>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <memory>
#include <utility>

namespace MxMotionExt::CableRouting {
using Fold=MechMainWindow::FoldSection;
using Marks=CableRoutingView::Marks;

struct Services {
    CableRoutingView view;
    QWidget* picker=nullptr;
    std::function<std::vector<int>()> selected;
    std::function<void(bool)> pick,focus;
    std::function<bool()> picking;
    std::function<QLineEdit*(QWidget*,bool)> number;
    std::function<bool(QLineEdit*,double&)> value;
    std::function<void(QLineEdit*,double)> set;
    std::function<QJsonObject()> current;
    std::function<QString(const QJsonObject&)> verify;
    std::function<void(const QJsonObject&)> replace;
    // 由宿主按当前工程的全部线缆查询，覆盖其他支线或接触对的反向引用。
    std::function<QString()> coupledIssue;
};

// 工作线程只访问快照，绝不持有文档、拾取器、渲染器或几何内核。
class Search final : public QThread {
public:
    std::shared_ptr<const Route::Space> world;
    Route::Limits limits;
    Route::Proposal proposal;
    QJsonObject input;
    std::atomic_bool stop{false};
    void run() override {
        try {proposal=Route::optimize(input,*world,limits,&stop);}
        catch (...) {proposal.issue="路径计算中断，请缩小避让范围。";}
    }
    ~Search() override {stop.store(true);wait();}
};

class Editor final : public QObject {
    Fold* fold;
    Services svc;
    enum Mode {Idle,Manual,Automatic};
    Mode mode=Idle;
    Cursor cursor;
    bool holdingCursor=false,explicitCursor=false;
    QCursor savedCursor;
    std::unique_ptr<Search> job;
    QJsonObject original,draft;
    Route::Review initial,live;
    Route::Limits limits;
    std::shared_ptr<Route::Space> world;
    QByteArray signature;
    QMap<int,QString> names;
    QString geometryError;
    int active=-1;
    struct Step {QJsonObject row;int index;};
    std::vector<Step> history;
    bool changing=false;
    QList<QWidget*> common,manual,automatic;
    QComboBox *axis=nullptr,*point=nullptr,*range=nullptr,*goal=nullptr;
    QCheckBox *keep=nullptr,*nearest=nullptr;
    QLineEdit *clearance=nullptr,*radius=nullptr,*budget=nullptr;
    QLineEdit* xyz[3]{};
    QPushButton *drag=nullptr,*optimize=nullptr,*compute=nullptr,*apply=nullptr,*undo=nullptr;
    QPushButton *insert=nullptr,*remove=nullptr,*donePicking=nullptr;
    QLabel *status=nullptr,*closest=nullptr;
    QLabel* values[2][4]{};
    QLabel* marginTitle=nullptr;
    QLabel* heading[2]{};
    QComboBox* preview=nullptr;
    WeightReadout* weight=nullptr;
    QComboBox* task=nullptr;
    FitPanel* fit=nullptr;
    int previousPreview=0;
    QWidget* undoRow=nullptr;
    QElapsedTimer lastDraw;
    QWidget* compare=nullptr;
    QTimer* refreshParts=nullptr;
    static QString fmt(double x) {return QString::number(x,'g',6);}
    static QVector3D toMark(const Vec& p) {return {float(p[0]),float(p[1]),float(p[2])};}
    static QString coord(const Vec& p) {
        return QString("(%1, %2, %3) mm").arg(fmt(p[0]),fmt(p[1]),fmt(p[2]));
    }
    static QHBoxLayout* line(QWidget* w) {
        auto* box=new QHBoxLayout(w);
        box->setContentsMargins(0,0,0,0);
        box->setSpacing(MxFunctions::UiMetrics::rowGap());
        return box;
    }
    static QPushButton* action(QWidget* parent,const QString& title,const QString& name,const QString& tip) {
        auto* b=new QPushButton(title,parent);
        b->setObjectName("mxCable"+name);b->setToolTip(tip);
        styleCableRowAction(b,2,name=="RouteApply");
        return b;
    }
    QWidget* pair(QPushButton* a,QPushButton* b) {
        auto* group=new QWidget(fold);
        auto* row=line(group);row->addWidget(a,1,Qt::AlignTop);row->addWidget(b,1,Qt::AlignTop);
        group->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        group->setMinimumHeight(std::max(a->minimumHeight(),b->minimumHeight()));
        fold->addRow(group);
        return group;
    }
    QComboBox* choice(const QString& title,const QString& name,const QStringList& options,const QString& hint) {
        auto* w=new QComboBox(fold);
        w->setObjectName("mxCableRoute"+name);w->addItems(options);
        makeComboCompactShrinkable(w);w->setToolTip(hint);
        fold->addRow(title,w);
        return w;
    }
    QLabel* text(QWidget* parent,const QString& name) {
        auto* w=new QLabel(parent);
        w->setTextFormat(Qt::PlainText);w->setObjectName("mxCableRoute"+name);
        w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        return w;
    }
    QLineEdit* length(const QString& title,const QString& name,const QString& hint) {
        auto* w=svc.number(fold,true);
        w->setObjectName("mxCableRoute"+name);w->setToolTip(hint);
        fold->addRow(title,w);
        connect(w,&QLineEdit::editingFinished,this,[this,w] {
            if (changing || !running() || job || !w->isVisible()) return;
            double x=0.;
            if (!svc.value(w,x) || !std::isfinite(x) || x<0.) {
                message("请输入非负长度。");apply->setEnabled(false);compute->setEnabled(false);return;
            }
            redraw();
        });
        return w;
    }
    QWidget* comparison() {
        auto* box=new QWidget(fold);
        auto* grid=new QGridLayout(box);
        grid->setContentsMargins(0,0,0,0);
        grid->setHorizontalSpacing(MxFunctions::UiMetrics::rowGap());
        grid->setVerticalSpacing(MxFunctions::UiMetrics::rowGap()/2);
        for (int i=0;i<5;++i) grid->setRowMinimumHeight(i,box->fontMetrics().lineSpacing());
        box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        int row=0;
        for (const auto& label:{"单位 (mm)","路径长度","最小半径","最小净距"})
            grid->addWidget(new QLabel(label,box),row++,0);
        marginTitle=new QLabel("线长变化",box);
        grid->addWidget(marginTitle,row,0);
        for (int col=0;col<2;++col) {
            grid->setColumnStretch(col+1,1);
            heading[col]=new QLabel(col?"预览":"原路径",box);
            grid->addWidget(heading[col],0,col+1,Qt::AlignRight);
            int r=0;
            for (const auto& name:{"Length","Radius","Clearance","Margin"}) {
                auto* w=text(box,(col?QString("After"):QString("Before"))+name);
                values[col][r]=w;w->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
                w->setTextInteractionFlags(Qt::TextSelectableByMouse);
                grid->addWidget(w,++r,col+1);
            }
        }
        box->setMinimumHeight(grid->minimumSize().height());
        fold->addRow(box);return box;
    }
    void build() {
        fold->setObjectName("mxCableRouteSection");
        drag=action(fold,"交互布线","DragRoute","拖动端点或自由点。按住线段拖出新点，Delete 删除当前自由点。");
        optimize=action(fold,"路径优化","OptimizeRoute","优化布线路径，或调整原长与夹点并检查安装公差。");
        pair(drag,optimize);
        connect(drag,&QPushButton::clicked,this,[this]{start(Manual);});
        connect(optimize,&QPushButton::clicked,this,[this]{start(Automatic);});
        axis=choice("移动方向","Axis",{"视图平面","全局 XY 平面","全局 YZ 平面","全局 ZX 平面","全局 X 轴","全局 Y 轴","全局 Z 轴"},
                    "在通过当前点的平面或直线上拖动。视图平面始终平行于屏幕。");
        point=choice("当前点","Point",{},"选择要移动的端点或路径点，也可在视口单击。夹持点保持不动。");
        manual<<axis<<point;
        for (int i=0;i<3;++i) {
            const auto letter=QString("XYZ").mid(i,1);
            auto* e=xyz[i]=svc.number(fold,false);
            e->setObjectName("mxCableRoute"+letter);
            e->setAccessibleName("全局 "+letter+" 坐标");
            e->setToolTip("安装位置的全局 "+letter+" 坐标 (mm)");
            fold->addRow("全局 "+letter,e);
            manual<<e;
            connect(e,&QLineEdit::editingFinished,this,[this,i]{editCoordinate(i);});
        }
        insert=action(fold,"插入点","RouteInsert","在当前点与下一点之间插入自由点。选择末端时插到末端之前。");
        remove=action(fold,"移除点","RouteRemove","移除当前自由点，保留两端和夹具。");
        manual<<pair(insert,remove);
        connect(point,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){
            if (mode==Manual && !changing && i>=0 && !cursor.held()) {active=i;redraw();}
        });
        connect(insert,&QPushButton::clicked,this,[this]{addPoint();});
        connect(remove,&QPushButton::clicked,this,[this]{removePoint();});
        task=choice("优化对象","Task",{"布线路径","原长与夹点"},
                    "布线路径保持夹具和端点不动。原长与夹点按自重平衡检查名义设计和安装偏差。");
        connect(task,qOverload<int>(&QComboBox::currentIndexChanged),this,[this] {
            if (mode==Automatic && !changing) switchTask();
        });
        range=choice("避让范围","Scope",{"全部零件","指定零件","不避让零件"},
                     "按安装姿态检查线缆外表面与零件的净距。全部零件包含隐藏件。不避让时仍检查自身和弯曲半径。");
        svc.picker->setObjectName("mxCableRouteParts");
        fold->addRow(svc.picker);
        donePicking=action(fold,"完成选择","RoutePickDone","保留所选零件并恢复拖动。拾取时按 Esc 也可结束选择。");
        fold->addRow(donePicking);
        connect(donePicking,&QPushButton::clicked,this,[this] {
            svc.pick(false);
            if (refreshParts->isActive()) loadAndDraw();
            else redraw();
        });
        refreshParts=new QTimer(this);refreshParts->setSingleShot(true);
        connect(refreshParts,&QTimer::timeout,this,[this]{if (running() && !job) loadAndDraw();});
        connect(range,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){
            if (!changing && running()) {
                if (fitting()) fit->clear();
                svc.pick(false);showRows();loadAndDraw();if (specified()) svc.pick(true);
            }
        });
        clearance=length("净距下限","Gap","线缆外表面到所选零件表面的最小允许距离。矩形截面按外接圆检查。");
        radius=length("半径下限","Bend","安装中心线的最小允许弯曲半径。应用路径时同步线缆的半径下限。零表示不限。");
        budget=cableLimitEdit(fold,"mxCableRouteMaxLength",
            "本次布线允许的最大安装中心线长度。可输入 250 mm 或 0.25 m，留空不限。不会改动线缆原长。","不限 (mm)");
        fold->addRow("线长上限",budget);

        connect(budget,&QLineEdit::textChanged,this,[this]{
            if (!changing && running() && !job) {
                if (fitting() && (fit->complete() || fit->busy())) {fit->clear();showRows();}
                redraw();
            }
        });
        goal=choice("优化目标","Goal",{"缩短路径","平缓转弯"},"平缓转弯会同时考虑路径长度和最大曲率。");
        keep=new QCheckBox("保留自由路径点",fold);keep->setObjectName("mxCableRouteKeep");
        keep->setToolTip("保留原顺序和位置，允许在点间新增绕障点。首尾端和夹持点始终保留。");
        fold->addRow(keep);
        compute=action(fold,"计算路径","RouteCompute","从当前预览路径继续搜索。计算完成后可以切回交互布线微调。");
        fold->addRow(compute);
        automatic<<goal<<keep<<compute;
        connect(compute,&QPushButton::clicked,this,[this]{if (job) stopSearch();else search();});
        connect(goal,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){if (!changing && running()) redraw();});
        connect(keep,&QCheckBox::toggled,this,[this](bool){if (!changing && running()) redraw();});
        preview=choice("形状预览","Preview",{"安装路径"},
            "工程重力取自所选方案。标准自重沿全局 −Z。拖动时按固定夹具计算静平衡。应用只写入安装路径。");
        compare=comparison();
        common<<preview<<compare;
        weight=new WeightReadout(fold,preview,this);
        weight->scenarios=svc.view.scenarios;
        weight->changed=[this]{
            if (!current()) {reset();return;}
            redraw();
        };
        weight->current=[this]{
            return current() && !fitting() && !job && !cursor.held() && !refreshParts->isActive() &&
                (!svc.picking || !svc.picking()) && singleLineIssue().isEmpty();
        };
        weight->report=[this](const QString& issue){message(issue);};
        fold->addRow(weight);
        fit=new FitPanel(fold,this);
        fit->calculate=[this]{runFit();};
        fit->fresh=[this]{return freshFit();};
        fit->notify=[this](const QString& comment){message(comment);};
        fit->changed=[this](const QString& feedback) {
            if (changing || !fitting()) return;
            if (!current()) {reset();return;}
            showRows();redraw(feedback);
        };
        connect(preview,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){
            if (changing || !running()) return;
            if (fitting()) fit->clear();
            weight->invalidate();showRows();redraw();
        });
        for (auto* w:{radius,clearance})
            connect(w,&QLineEdit::textChanged,this,[this] {
                if (!changing && fitting()) {
                    if (fit->complete() || fit->busy()) {fit->clear();showRows();}
                    redraw();
                }
            });
        for (auto* w:{xyz[0],xyz[1],xyz[2],radius,clearance})
            connect(w,&QLineEdit::textEdited,this,[this]{
                if (!changing && running() && !fitting() && weight->active()) {
                    weight->invalidate();apply->setEnabled(false);
                    updateColumn(1,{});paint();
                }
            });
        nearest=new QCheckBox("标记最近处",fold);
        nearest->setObjectName("mxCableRouteNearest");
        nearest->setToolTip("在视口标出净距最小处的中心线点和零件表面点。");
        closest=text(fold,"PartName");
        auto* info=new QWidget(fold);info->setObjectName("mxCableRouteInfo");
        auto* row=line(info);row->addWidget(nearest);row->addWidget(closest,1);
        fold->addRow(info);
        connect(nearest,&QCheckBox::toggled,this,[this](bool){if (running()) paint();});
        status=text(fold,"Status");status->setWordWrap(true);
        fold->addRow(status);
        undo=action(fold,"撤回一步","RouteUndo","撤回上一次拖动、编辑或优化 (Ctrl+Z)。");
        auto* revert=action(fold,"恢复原路径","RouteRestore","恢复进入布线前的路径。保留当前检查要求。");
        undoRow=pair(undo,revert);
        connect(undo,&QPushButton::clicked,this,[this]{back();});
        connect(revert,&QPushButton::clicked,this,[this]{if (!job && running()) change(original,1);});
        apply=action(fold,"应用路径","RouteApply","重新核对零件和约束，将预览路径作为一次修改写入工程。");
        auto* cancel=action(fold,"取消","RouteCancel","放弃本次布线并恢复原路径 (Esc)。");
        common<<pair(apply,cancel);
        connect(apply,&QPushButton::clicked,this,[this]{accept();});
        connect(cancel,&QPushButton::clicked,this,[this]{reset();});
        connect(fold,&Fold::foldExpandChanged,this,[this](bool open){if (!open) reset();});
        showRows();
    }
    bool fitting() const {return mode==Automatic && task->currentIndex()==1;}
    void switchTask() {
        fit->clear();weight->invalidate();svc.pick(false);
        QSignalBlocker block(preview);
        if (fitting()) {
            previousPreview=preview->currentIndex();
            if (!weight->active()) preview->setCurrentIndex(preview->count()>2?2:1);
            fit->initialize(draft);
        } else preview->setCurrentIndex(previousPreview);
        showRows();redraw();
    }
    QString singleLineIssue() const {
        if (svc.coupledIssue) return svc.coupledIssue();
        if (MotionOcc::Harness::coupled(original,{}))
            return "这条线缆参与分支、导向或接触，请用整机求解查看受载形状和夹具力。";
        return {};
    }
    QString captureFit(Fit::Input& input) {
        if (!current()) return "装配已变化，请重新打开线缆。";
        if (const auto issue=singleLineIssue();!issue.isEmpty()) return issue;
        if (!geometryError.isEmpty()) return geometryError;
        if (!world || refreshParts->isActive()) return "请完成零件选择。";
        QString issue;
        if (!readLimits(issue)) return issue;
        if (!weight->caseGravity(input.gravity,input.scenarioId)) return "请在形状预览中选择标准自重或有效的工程重力。";
        input.row=target();input.limits=limits;
        if (svc.verify) issue=svc.verify(input.row);
        return issue.isEmpty()?fit->parse(input):issue;
    }
    bool freshFit() {
        if (!fitting() || !current() || refreshParts->isActive()) return false;
        prepareSpace();
        Fit::Input input;
        return captureFit(input).isEmpty() && fit->matches(input,signature);
    }
    void runFit() {
        if (!fitting() || job || fit->busy()) return;
        if (!current()) {reset();return;}
        svc.pick(false);
        prepareSpace();
        Fit::Input input;
        const auto issue=captureFit(input);
        if (!issue.isEmpty()) {redraw(issue);return;}
        fit->run(input,signature,world);
        showRows();redraw();
    }
    void redrawFit(const QString& feedback) {
        Fit::Input input;
        auto error=captureFit(input);
        if (fit->complete() && (!error.isEmpty() || !fit->matches(input,signature))) {
            fit->clear();showRows();
            if (error.isEmpty()) error="计算条件已变化，请重新计算。";
        }
        fit->availability(input,error);
        const auto* d=fit->selectedDesign();
        const auto* s=fit->selectedSample();
        if (d && fit->viewingEnvelope()) {
            live={};
            if (fit->busy()) error="正在生成公差包络，按 Esc 停止。";
            else if (!d->feasible) error="含未通过的偏差组合，不能应用。";
            else if (fit->occupied().rectangular) error="矩形截面按外接圆估算。";
            else error="包络只包含已计算的偏差组合。";
        } else if (d && s) {
            live=s->shape?s->loaded:d->installed;
            if (!fit->hasChoice()) error="没有通过全部样本的方案。";
            else if (!d->feasible && s->passed) error="当前样本通过，其他偏差组合未通过。";
            if (!s->issue.isEmpty()) error+=s->issue;
            else if (error.isEmpty() && fit->canApply()) error="应用时写入名义原长与夹点。";
        } else live=Route::inspect(draft,world.get());
        if (!feedback.isEmpty()) error=feedback;
        updateClosest(live);
        apply->setEnabled(fit->canApply() && current());
        message(error);
        paint();
    }
    void applyFit() {
        if (!fit->canApply()) return;
        if (!freshFit()) {
            fit->clear();showRows();redraw("计算条件已变化，请重新计算。");return;
        }
        const auto next=fit->selectedDesign()->nominal;
        if (const auto issue=svc.verify(next);!issue.isEmpty()) {message(issue);return;}
        if (next==original || !current()) return;
        QPointer<Editor> guard(this);
        reset();
        if (guard) svc.replace(next);
    }
    bool specified() const {return range->currentIndex()==1;}
    bool avoid() const {return range->currentIndex()!=2;}
    void showRows() {
        const bool on=running(),manualMode=mode==Manual;
        for (auto* row:common) fold->setRowVisible(row,on);
        for (auto* row:manual) fold->setRowVisible(row,manualMode);
        const bool adjust=fitting(),busy=job || fit->busy();
        for (auto* row:automatic) fold->setRowVisible(row,mode==Automatic && !adjust);
        fit->setActive(adjust);
        fold->setRowVisible(task,mode==Automatic);
        task->setEnabled(!busy);
        fold->setRowVisible(undoRow,on && !adjust);
        fold->setRowVisible(compare,on && !adjust);
        apply->setText(adjust?"应用方案":"应用路径");
        apply->setToolTip(adjust?"只写名义原长、安装位置和当前检查下限，保留夹持关系。公差与平衡形状不写入工程。":
                               "重新核对零件和约束，将预览路径作为一次修改写入工程。");
        // 查看公差时先让出结果和操作区。修改条件后显示原来的范围和限值。
        const bool editing=on && !(adjust && fit->complete());
        for (auto* w:{static_cast<QWidget*>(range),static_cast<QWidget*>(radius),static_cast<QWidget*>(budget)})
            fold->setRowVisible(w,editing);
        fold->setRowVisible(svc.picker,editing && specified());
        fold->setRowVisible(donePicking,editing && (manualMode || adjust) && specified());
        donePicking->setEnabled(!busy);
        fold->setRowVisible(clearance,editing && avoid());
        fold->setRowVisible(weight,on && !adjust && weight->active());
        preview->setEnabled(!busy);
        fold->setRowVisible(nearest->parentWidget(),on && avoid() && !(adjust && fit->viewingEnvelope()));
        fold->setRowVisible(status,on && !status->text().isEmpty());
        fold->setTitle(!on?"路径设计":manualMode?"交互布线":"路径优化");
        drag->setEnabled(!busy && mode!=Manual);
        optimize->setEnabled(!job && mode!=Automatic);
        for (auto* w:{static_cast<QWidget*>(goal),static_cast<QWidget*>(keep),static_cast<QWidget*>(range),
                      svc.picker,static_cast<QWidget*>(budget),static_cast<QWidget*>(radius),static_cast<QWidget*>(clearance)}) w->setEnabled(!busy);
        compute->setText(job?"停止计算":"计算路径");
        compute->setEnabled(true);
        fold->refreshLayout();
    }
    void message(const QString& msg) {
        if (status->text()==msg) return;
        const bool layout=status->text().isEmpty()!=msg.isEmpty();
        status->setText(msg);
        if (layout) fold->setRowVisible(status,!msg.isEmpty());
        if (layout || status->heightForWidth(status->width())>status->height()) fold->refreshLayout();
    }
    bool readLimits(QString& error) {
        auto read=[&](QLineEdit* w,double& x) {
            return !w->text().trimmed().isEmpty() && svc.value(w,x) && std::isfinite(x) && x>=0.;
        };
        if (!read(radius,limits.minRadiusMm) || (avoid() && !read(clearance,limits.gapMm))) {
            error="请输入非负的长度。";return false;
        }
        if (!avoid()) limits.gapMm=0.;
        limits.maximumLengthMm=0.;
        const auto text=budget->text().trimmed();
        if (!text.isEmpty()) {
            double maxLength=0.;
            QString why;
            if (!MotionOcc::parsePhysicalValue(text,"mm",maxLength,why) || !std::isfinite(maxLength) || maxLength<=0.) {
                error="线长上限须为正长度，留空不限。";return false;
            }
            limits.maximumLengthMm=maxLength;
        }
        limits.keepVia=keep->isChecked();limits.smooth=goal->currentIndex()==1;
        return true;
    }
    QJsonObject target() const {
        auto row=draft;
        if (row.value("minimumBendRadius").toDouble()!=limits.minRadiusMm)
            row["minimumBendRadius"]=limits.minRadiusMm;
        if (avoid() && row.value("routingClearance").toDouble()!=limits.gapMm)
            row["routingClearance"]=limits.gapMm;
        return row;
    }
    void prepareSpace() {
        refreshParts->stop();
        world.reset();signature.clear();names.clear();geometryError.clear();
        std::vector<int> ids;
        if (avoid()) {
            if (!svc.view.parts) {geometryError="当前装配不支持选取零件。";return;}
            if (specified()) ids=svc.selected();
            else {
                const auto catalog=svc.view.parts({},geometryError);
                if (!geometryError.isEmpty()) return;
                for (const auto& p:catalog) ids.push_back(p.partId);
            }
            std::sort(ids.begin(),ids.end());
            ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
            if (ids.empty()) {
                geometryError=specified()?"请在视口选取避让零件。":"未找到装配零件，请检查模型或选择不避让零件。";
                return;
            }
        }
        auto space=std::make_shared<Route::Space>();
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!ids.empty()) {
            auto parts=svc.view.parts(ids,geometryError);
            if (!geometryError.isEmpty()) return;
            if (parts.size()!=ids.size()) {geometryError="避让零件已变化，请重新选择。";return;}
            std::sort(parts.begin(),parts.end(),[](const auto& a,const auto& b){return a.partId<b.partId;});
            for (size_t i=0;i<parts.size();++i) {
                const auto& p=parts[i];
                if (!p.problem.isEmpty()) {geometryError=p.name+"  "+p.problem;return;}
                if (ids[i]!=p.partId || !space->add(p.partId,p.nodes,p.triangles)) {
                    geometryError="无法检查零件 "+p.name+"，请检查几何或减少选择。";return;
                }
                names.insert(p.partId,p.name);
                const int header[]={p.partId,int(p.nodes.size()),int(p.triangles.size())};
                hash.addData(reinterpret_cast<const char*>(header),sizeof(header));
                hash.addData(reinterpret_cast<const char*>(p.nodes.data()),int(p.nodes.size()*sizeof(double)));
                hash.addData(reinterpret_cast<const char*>(p.triangles.data()),int(p.triangles.size()*sizeof(int)));
            }
        }
        if (!space->build()) {geometryError="无法建立零件的距离索引，请减少避让零件。";return;}
        signature=hash.result();
        world=std::move(space);
    }
    void loadAndDraw() {
        prepareSpace();
        initial=Route::inspect(original,world.get());
        redraw();
    }
    void refreshPoint() {
        if (mode!=Manual) return;
        QScopedValueRollback<bool> lock(changing,true);
        const auto k=Route::controls(draft);
        const int n=int(k.size());
        active=std::clamp(active,0,n-1);
        const QSignalBlocker guard(point);
        if (point->count()!=n) {
            point->clear();
            for (int i=0;i<n;++i)
                point->addItem(i==0?QString("首端 I"):i+1==n?QString("末端 J"):
                               QString(k[i].attached()?"夹持点 %1":"路径点 %1").arg(i));
        }
        point->setCurrentIndex(active);
        const auto& v=k[active];
        const bool fixed=v.attached();
        remove->setEnabled(!fixed && active>0 && active+1<n);
        insert->setEnabled(n<258);
        for (int i=0;i<3;++i) {
            auto* w=xyz[i];
            const QSignalBlocker g(w);
            // 文本只作显示。用户未改动时不可将舍入值倒写回双精度坐标。
            const auto label=QString::number(v.p[i],'g',9);
            if (label!=w->property("routeDisplay").toString() || w->text()!=label) {
                svc.set(w,label.toDouble());
                w->setCursorPosition(0);
                w->setProperty("routeDisplay",w->text());
            }
            w->setToolTip(QString("全局 %1 = %2 mm").arg(QString("XYZ").mid(i,1),QString::number(v.p[i],'g',16)));
            w->setReadOnly(fixed);
        }
    }
    static QString value(double x) {
        if (std::abs(x)<1.e-9) x=0.;
        return QString::number(x,'g',6);
    }
    void updateColumn(int col,const Route::Review& r) {
        const bool hasGeometry=r.nodes.size()>1 && r.bend.lengthMm>0.;
        const auto display=[&](int row,double x,const QString& fallback,const QString& tip) {
            auto* w=values[col][row];
            const bool valid=hasGeometry && std::isfinite(x);
            w->setText(valid?value(x):(hasGeometry?fallback:QString("—")));
            w->setProperty("mm",valid?QVariant(x):QVariant());
            w->setToolTip(valid?QString::number(x,'g',15)+" mm\n"+tip:tip);
        };
        const bool loaded=col==1 && weight->active();
        display(0,r.bend.lengthMm,"—",loaded?"静平衡后的中心线长度。":"安装姿态中心线长度。");
        const bool bounded=limits.maximumLengthMm>0.;
        const auto delta=bounded?limits.maximumLengthMm-r.bend.lengthMm:r.bend.lengthMm-initial.bend.lengthMm;
        const bool reference=initial.bend.lengthMm>0.;
        marginTitle->setText(bounded?"剩余线长":"线长变化");
        display(3,!loaded && (bounded || reference)?delta:std::numeric_limits<double>::quiet_NaN(),"—",
                loaded?"线长限制只检查安装路径。":
                bounded?"线长上限减去安装长度，负值表示超限。":"当前安装长度减去原路径长度，正值表示增加。");
        const auto tip=limits.minRadiusMm>0. && std::isfinite(r.bendRadius())?
            QString("比半径下限%1 %2 mm。").arg(r.bendRadius()<limits.minRadiusMm?"小":"大")
                .arg(fmt(std::abs(r.bendRadius()-limits.minRadiusMm))):QStringLiteral("沿中心线的最小弯曲半径。直线无有限半径。");
        display(1,r.bendRadius(),"直线",tip);
        display(2,r.lowerGapMm,"—","按装配三角面估算净距，同时检查单元弦和弯曲中心线。负值表示可能干涉。");
    }
    const Route::Review& visibleRoute() const {
        return !fitting() && weight->ready()?weight->state().loaded:live;
    }
    void paint() {
        if (!running() || !svc.view.draw) return;
        // 短计算等本次物理帧完成再刷新，避免安装态和平衡态交替闪烁。
        if (cursor.held() && weight->active() && weight->pending() &&
            lastDraw.isValid() && lastDraw.elapsed()<32) return;
        lastDraw.start();
        Marks points,warnings;
        const auto* d=fitting()?fit->selectedDesign():nullptr;
        const auto* s=fitting()?fit->selectedSample():nullptr;
        const auto row=d?d->nominal:target();
        if (d && fit->envelopeReady()) {
            svc.view.draw(row,{},-1,{},fit->occupied().shape,CableRoutingView::Layer::ToleranceEnvelope);
            return;
        }
        // 安装公差结果只读。预成形控制点不是受载节点，避免把它们画在错位的空间位置。
        if (!fitting()) for (const auto& k:Route::controls(row)) points.push_back(toMark(k.p));
        const auto& shown=visibleRoute();
        if (shown.closest.part>=0 && (nearest->isChecked() || !shown.outside || shown.lowerGapMm<limits.gapMm))
            warnings<<toMark(shown.closest.onRoute)<<toMark(shown.closest.onPart);
        const bool bend=shown.bend.violates(limits.minRadiusMm);
        if (bend) warnings<<toMark(Route::pack(shown.bend.point));
        const auto shape=s?s->shape:!fitting() && weight->ready()?weight->state().shape:CableRoutingView::Shape{};
        const auto layer=bend?CableRoutingView::Layer::BendWarning:CableRoutingView::Layer::Cable;
        svc.view.draw(row,points,mode==Manual?active:-1,warnings,shape,layer);
    }
    void updateClosest(const Route::Review& shown) {
        const auto name=names.value(shown.closest.part);
        const auto shortName=closest->fontMetrics().elidedText(name,Qt::ElideRight,
                               std::max(closest->width(),closest->fontMetrics().averageCharWidth()*8));
        closest->setText(shortName);
        closest->setToolTip(name.isEmpty()?QString():QString("%1\n中心线 %2\n零件表面 %3")
                            .arg(name,coord(shown.closest.onRoute),coord(shown.closest.onPart)));
        nearest->setEnabled(!name.isEmpty());
    }
    void redraw(const QString& feedback={}) {
        if (!running()) return;
        if (fitting()) {redrawFit(feedback);return;}
        QString error=geometryError;
        const bool inputs=readLimits(error);
        live=Route::inspect(draft,world.get());
        refreshPoint();
        const bool viable=world && inputs && !job && !refreshParts->isActive();
        const bool check=weight->active();
        if (check) {
            // 通过原有预览失效路径撤回旧结果并停止后台计算。安装路径仍可独立检查。
            QString why=singleLineIssue();
            if (why.isEmpty()) why=error;
            if (why.isEmpty() && !live.legalShape()) why=live.reason(limits);
            if (why.isEmpty() && !viable) why="装配更新后重新计算静平衡。";
            if (why.isEmpty() && svc.picking && svc.picking()) why="完成零件选择后更新静平衡。";
            if (why.isEmpty() && svc.verify) why=svc.verify(target());
            weight->request(draft,signature,world,why,cursor.held());
        }
        heading[0]->setText(check?"安装":"原路径");
        heading[1]->setText(check?"平衡":"预览");
        updateColumn(0,check?live:initial);
        updateColumn(1,check?weight->state().loaded:live);
        const auto& shown=visibleRoute();
        updateClosest(shown);
        if (!job) compute->setEnabled(viable);
        Route::Limits loadedLimits=limits;
        loadedLimits.maximumLengthMm=0.;
        if (error.isEmpty()) {
            error=live.reason(limits);
            if (!error.isEmpty() && check) error.prepend("安装时");
        }
        if (check && !weight->ready()) {
            const auto issue=cursor.held() && weight->pending()?QString():weight->feedback();
            if (!issue.isEmpty() && (error.isEmpty() || !weight->state().issue.isEmpty())) error=issue;
        }
        if (error.isEmpty() && check && !shown.passes(loadedLimits))
            error="静平衡后"+shown.reason(loadedLimits);
        if (error.isEmpty() && !feedback.isEmpty()) error=feedback;
        if (error.isEmpty() && mode==Manual && draft==original && !specified() && !check)
            error="拖动端点或自由点，拖动线段可插入点。";
        if (error.isEmpty() && !cursor.held() && original.value("routeMode")=="Arch" && draft.value("routeMode")!="Arch")
            error="应用后将按路径点定义原拱形。";
        message(error);
        undo->setEnabled(!job && !history.empty());
        apply->setEnabled(viable && live.passes(limits) && target()!=original && !cursor.held() &&
                          (!check || (weight->ready() && shown.passes(loadedLimits))));
        paint();
    }
    void remember(const QJsonObject& previous,int index) {
        if (previous==draft) return;
        if (history.size()>=64) history.erase(history.begin());
        history.push_back({previous,index});
    }
    void change(const QJsonObject& row,int index,const QString& feedback={}) {
        if (job || !running() || row.isEmpty()) return;
        const auto previous=draft;
        draft=row;remember(previous,active);
        active=index;redraw(feedback);
    }
    void editCoordinate(int axisIndex) {
        if (changing || mode!=Manual || cursor.held() || !xyz[axisIndex]->isVisible()) return;
        const auto k=Route::controls(draft);
        if (active<0 || active>=int(k.size()) || k[active].attached()) return;
        auto p=k[active].p;
        auto* w=xyz[axisIndex];
        if (w->text()==w->property("routeDisplay").toString()) {
            if (weight->active() && !weight->ready()) redraw();
            return;
        }
        double x=0.;
        if (w->text().trimmed().isEmpty() || !svc.value(w,x) || !std::isfinite(x) || std::abs(x)>1.e12) {
            refreshPoint();redraw("请输入有效的坐标。");return;
        }
        if (std::abs(x-p[axisIndex])<=1.e-10*std::max(1.,std::abs(p[axisIndex]))) {
            if (weight->active()) redraw();
            return;
        }
        p[axisIndex]=x;
        change(Route::moved(draft,k,active,p),active);
    }
    void addPoint() {
        if (mode!=Manual || cursor.held()) return;
        auto k=Route::controls(draft);
        if (k.size()>=258) return;
        const int i=std::clamp(active+1,1,int(k.size())-1);
        const auto p=Route::mix(k[i-1].p,k[i].p,.5);
        k.insert(k.begin()+i,Route::freePoint(p));
        change(Route::replaceControls(draft,k),i);
    }
    void removePoint() {
        if (mode!=Manual || cursor.held()) return;
        auto k=Route::controls(draft);
        if (active<=0 || active+1>=int(k.size()) || k[active].attached()) return;
        k.erase(k.begin()+active);
        change(Route::replaceControls(draft,k),std::min(active,int(k.size())-1));
    }
    void back() {
        if (job || !running() || history.empty()) return;
        if (cursor.held()) {endGesture(true);return;}
        const auto step=history.back();history.pop_back();
        draft=step.row;active=step.index;redraw();
    }
    bool current() const {
        return running() && svc.view.surface && svc.view.surface->isVisible() &&
               svc.current && svc.current()==original;
    }
    void start(Mode choice) {
        if (job || fit->busy() || changing || mode==choice) return;
        QScopedValueRollback<bool> lock(changing,true);
        if (running() && !current()) {reset();return;}
        const bool first=!running();
        if (first) {
            original=svc.current();
            if (original.isEmpty() || !svc.view.surface || !svc.view.surface->isVisible()) {
                message("请在建模视口打开需要布线的柔性线缆。");return;
            }
            draft=original;
            weight->initialize();
            active=Route::controls(draft).size()>2 ? 1:0;
            svc.focus(true);
            qApp->installEventFilter(this);
            QSignalBlocker a(range),b(radius),c(clearance),d(budget);
            budget->clear();
            QString issue;
            const auto parts=svc.view.parts({},issue);
            const bool empty=parts.empty() && (issue.isEmpty() || issue==QStringLiteral("尚未载入装配几何。"));
            range->setCurrentIndex(empty?2:0);
            range->setItemText(0,parts.empty()?QString("全部零件"):QString("全部零件 (%1)").arg(parts.size()));
            svc.set(radius,original.value("minimumBendRadius").toDouble());
            svc.set(clearance,original.value("routingClearance").toDouble());
        } else {
            endGesture(true);
            svc.pick(false);
        }
        if (fitting()) {
            fit->clear();QSignalBlocker b(preview);
            preview->setCurrentIndex(previousPreview);
        }
        task->setCurrentIndex(0);
        mode=choice;
        showRows();
        if (first || refreshParts->isActive()) loadAndDraw();else redraw();
    }
    void search() {
        if (mode!=Automatic || job) return;
        if (!current()) {reset();return;}
        svc.pick(false);
        prepareSpace();
        initial=Route::inspect(original,world.get());
        QString issue=geometryError;
        if (!readLimits(issue) || !issue.isEmpty() || !world) {redraw(issue);return;}
        job=std::make_unique<Search>();
        job->input=draft;
        job->limits=limits;
        job->world=world;
        const QPointer<Search> token(job.get());
        connect(job.get(),&QThread::finished,this,[this,token]{
            if (!token || job.get()!=token.data()) return;
            job->wait();
            auto proposal=std::move(job->proposal);
            const bool cancelled=job->stop.load() || job->input!=draft;
            job.reset();
            if (!current()) {reset();return;}
            showRows();
            if (cancelled) {redraw("已停止计算。");return;}
            if (!proposal.available()) {
                redraw();
                message(proposal.issue);
                return;
            }
            const double diff=initial.bend.lengthMm-proposal.result.bend.lengthMm;
            const QString feedback=initial.bend.lengthMm<=0.?QString("已找到可行路径。"):
                std::abs(diff)<.001?QString("已调整转弯。"):
                QString(diff>0.?"路径缩短 %1 mm。":"路径增加 %1 mm。").arg(fmt(std::abs(diff)));
            change(proposal.row,1,feedback);
        },Qt::QueuedConnection);
        showRows();
        apply->setEnabled(false);undo->setEnabled(false);
        if (weight->active()) {weight->invalidate();updateColumn(1,{});paint();}
        message("正在搜索可行路径…");
        job->start();
    }
    void stopSearch() {
        if (!job) return;
        job->stop.store(true);compute->setEnabled(false);
        message("正在停止计算…");
    }
    void accept() {
        if (!running() || job || cursor.held()) return;
        if (!current()) {reset();return;}
        svc.pick(false);
        if (fitting()) {applyFit();return;}
        const auto previous=signature;
        prepareSpace();
        initial=Route::inspect(original,world.get());
        redraw();
        if (!world || !apply->isEnabled()) return;
        if (previous!=signature) {message("装配表面已变化，请复核净距后再应用。");return;}
        const auto next=target();
        if (const auto err=svc.verify(next);!err.isEmpty()) {message(err);return;}
        if (next==original || !current()) return;
        QPointer<Editor> guard(this);
        reset();
        if (guard) svc.replace(next);
    }
    void restoreCursor() {
        if (!holdingCursor) return;
        holdingCursor=false;
        if (!svc.view.surface) return;
        if (explicitCursor) svc.view.surface->setCursor(savedCursor);
        else svc.view.surface->unsetCursor();
    }
    void endGesture(bool cancel) {
        if (!cursor.held()) return;
        restoreCursor();
        const auto feedback=cursor.blocked && !cancel ? status->text():QString();
        if (cancel) {draft=cursor.before;active=cursor.previous;}
        else if (cursor.changed) remember(cursor.before,cursor.previous);
        cursor.end();
        redraw(feedback);
    }
    bool key(QEvent* event) {
        auto* key=static_cast<QKeyEvent*>(event);
        const bool escape=key->key()==Qt::Key_Escape;
        const bool edit=qobject_cast<QLineEdit*>(QApplication::focusWidget())!=nullptr;
        const bool undoKey=!edit && key->matches(QKeySequence::Undo);
        const bool del=!edit && key->key()==Qt::Key_Delete;
        if (!escape && !undoKey && !del) return false;
        key->accept();
        if (event->type()==QEvent::KeyPress && !key->isAutoRepeat()) {
            if (escape) {
                if (cursor.held()) endGesture(true);
                else if (job) stopSearch();
                else if (fit->busy()) fit->stop();
                else if (svc.picking && svc.picking()) svc.pick(false);
                else reset();
            } else if (fitting()) return true;
            else if (undoKey) back();
            else if (del) removePoint();
        }
        return true;
    }
    bool eventFilter(QObject* receiver,QEvent* event) override {
        if (!running() || changing) return false;
        const auto type=event->type();
        if (type==QEvent::Hide && (receiver==fold || receiver==svc.view.surface)) {reset();return false;}
        if (type==QEvent::WindowDeactivate && cursor.held()) {endGesture(true);return false;}
        if (type!=QEvent::KeyPress && type!=QEvent::ShortcutOverride && type!=QEvent::MouseButtonPress &&
            type!=QEvent::MouseButtonRelease && type!=QEvent::MouseMove && type!=QEvent::MouseButtonDblClick &&
            type!=QEvent::Wheel) return false;
        auto* w=qobject_cast<QWidget*>(receiver);
        auto* surface=svc.view.surface.data();
        if (!w || !surface || !fold->isVisible()) return false;
        if (type==QEvent::KeyPress || type==QEvent::ShortcutOverride) {
            if (QApplication::activePopupWidget() || QApplication::activeModalWidget() ||
                (w->window()!=fold->window() && w->window()!=surface->window())) return false;
            return key(event);
        }
        if (mode!=Manual || (w!=surface && !surface->isAncestorOf(w) && !cursor.held())) return false;
        if (type==QEvent::Wheel) return cursor.held();
        auto* m=static_cast<QMouseEvent*>(event);
        const QPointF pos=w==surface?m->localPos():QPointF(surface->mapFromGlobal(m->globalPos()));
        if (type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick) {
            if (cursor.held()) return true;
            if (m->button()!=Qt::LeftButton || m->buttons()!=Qt::LeftButton || m->modifiers()!=Qt::NoModifier ||
                QApplication::activePopupWidget() || QApplication::activeModalWidget()) return false;
            if (!current()) {reset();return false;}
            if (svc.picking && svc.picking()) return false;
            QString issue;
            if (!cursor.begin(svc.view,pos,draft,live,active,axis->currentIndex(),issue,
                              weight->ready()?&weight->state().loaded.nodes:nullptr)) return false;
            if (cursor.newVia() && point->count()>=258) {
                cursor.end();message("路径点已达 256 个，请先移除多余的点。");return true;
            }
            svc.pick(false);
            surface->setFocus(Qt::MouseFocusReason);
            if (!cursor.newVia()) active=cursor.index;
            if (!cursor.blocked) {
                savedCursor=surface->cursor();explicitCursor=surface->testAttribute(Qt::WA_SetCursor);
                surface->setCursor(Qt::ClosedHandCursor);holdingCursor=true;
            }
            redraw(issue);
            if (!issue.isEmpty()) message(issue);
            return true;
        }
        if (!cursor.held()) return false;
        const bool release=type==QEvent::MouseButtonRelease;
        if (release && m->button()!=Qt::LeftButton) return true;
        if (!release && !(m->buttons()&Qt::LeftButton)) {endGesture(true);return false;}
        QJsonObject next;
        if (cursor.move(svc.view,pos,next) && next!=draft) {
            active=cursor.index;draft=next;
            if (!release) redraw();
        }
        if (release) endGesture(false);
        return true;
    }
public:
    Editor(Fold* f,Services services):QObject(f),fold(f),svc(std::move(services)) {build();}
    ~Editor() override {
        restoreCursor();
        if (running() && qApp) qApp->removeEventFilter(this);
        if (job) job->stop.store(true);
    }
    bool running() const {return mode!=Idle;}
    void partsChanged() {
        if (changing || !running() || !specified() || job) return;
        if (fitting()) {fit->clear();showRows();}
        apply->setEnabled(false);compute->setEnabled(false);
        if (weight->active()) {weight->invalidate();updateColumn(1,{});paint();}
        refreshParts->start(80);
    }
    void reset() {
        if (!running()) return;
        QScopedValueRollback<bool> lock(changing,true);
        mode=Idle;
        qApp->removeEventFilter(this);
        restoreCursor();cursor.end();refreshParts->stop();
        if (job) {job->stop.store(true);job.reset();}
        fit->clear();
        svc.pick(false);
        weight->invalidate();
        if (svc.view.draw) svc.view.draw({}, {},-1,{},{},CableRoutingView::Layer::Cable);
        history.clear();world.reset();names.clear();signature.clear();geometryError.clear();
        active=-1;original={};draft={};initial={};live={};
        status->clear();point->clear();
        showRows();
        svc.focus(false);
    }
};
} // namespace MxMotionExt::CableRouting
