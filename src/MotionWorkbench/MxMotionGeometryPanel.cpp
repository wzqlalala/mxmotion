#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MotionCore/MxMotionGeometry.h"
#include "MotionCore/Engine/NativeCableStudy.h"
#include "MotionCore/MxSweepDisplay.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "Foundation/MxUndoStack.h"
#include "RenderBgfx/MxBgfxContext.h"
#include <QCheckBox>
#include <QMenu>
#include <QSignalBlocker>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <QFileDialog>
#include <QFileInfo>
#include <QScrollArea>
#include <QTimer>
#include <QJsonDocument>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStackedWidget>
#include <TopLoc_Location.hxx>

namespace MxMotionUi {
namespace {
using namespace Detail;
using namespace MxMotionCore;
using namespace MotionOcc;
struct GeneratedGeometry {
    PathGeometry path;
    SweepResult sweep;
    Vector3d refCenter{};
    int ref=-1,body=-1;
    bool envelope=false,preview=false;
    QString label;
    uint64_t revision=0;
    const TopoDS_Shape& shape() const {return envelope?sweep.shape:path.shape;}
};
QVector3D xyz(const Vector3d& v) {return QVector3D(float(v[0]),float(v[1]),float(v[2]));}
}

void MxMotionWorkbench::openMotionGeometryPanel(bool startWithEnvelope) {
    auto* host=MechCommon::panelHostRef();
    if(!host) return;
    const QString title=startWithEnvelope?"运动包络":"测点轨迹";
    if(!m_hasSolvedResult || m_lastResult.frames.size()<2) {
        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,title,"请先计算或打开至少有两帧的运动结果。");
        return;
    }
    // 拾取与回填统一使用装配初始位姿，导出的坐标仍由所选随动参考系决定。
    const bool wasPlayback=m_postPlaybackViewActive;
    enterPreProcessingViewportMode();syncViewportSymbolsAndPostFrame();
    auto* panel=new MxUi::MxActionPanelFrame(title,false);
    panel->setObjectName("mxMotionGeometryPanel");
    panel->setCommitBarVisible(false);
    using Fold=MechMainWindow::FoldSection;
    auto* scope=new Fold("结果与范围",panel->bodyWidget());
    const auto run=m_lastResult.runId;
    const int count=int(m_lastResult.frames.size());
    auto current=[=] {
        return m_hasSolvedResult && m_lastResult.runId==run && m_lastResult.frames.size()==size_t(count);
    };
    auto* reference=new MxMotionBodyPickerWidget(this,BodyPickerRole::ReferenceAux,"世界",-1,false,scope);
    reference->setAutoCreateBodyFromUnboundPart(false);
    reference->setComboObjectName("mxGeometryReference");
    reference->setToolTip("默认使用世界坐标系。选择运动体后，以质心为原点，坐标轴随该体转动。");
    scope->addRow("参考系",reference);
    auto* start=new QSpinBox(scope);auto* end=new QSpinBox(scope);
    start->setObjectName("mxGeometryFirst");end->setObjectName("mxGeometryLast");
    start->setRange(1,count-1);end->setRange(2,count);end->setValue(count);
    auto* times=new QLabel(scope);times->setWordWrap(true);
    auto updateTime=[=] {
        if(!current()) {times->setText("结果已切换，请重新打开。");return;}
        times->setText(QString("%1 · %2 至 %3 s").arg(m_lastResult.complete()?"完整结果":"部分结果")
            .arg(m_lastResult.frames[start->value()-1].seconds,0,'g',7).arg(m_lastResult.frames[end->value()-1].seconds,0,'g',7));
    };
    auto* bounds=new QWidget(scope);
    auto* range=new QHBoxLayout(bounds);range->setContentsMargins(0,0,0,0);range->setSpacing(6);
    range->addWidget(start);range->addWidget(new QLabel("至",bounds));range->addWidget(end);
    scope->addRow("帧范围",bounds);
    scope->addRow(times);updateTime();


    auto* curve=new Fold("测点与拟合",panel->bodyWidget());
    auto* source=new QComboBox(curve);
    source->setObjectName("mxPathPoint");
    MxMotionExt::makeComboCompactShrinkable(source,4);
    for(const auto& m:m_lastPreparedInput.document.collection("markers")) {
        auto row=m.toObject();
        if(row.value("enabled").toBool(true)) source->addItem(row.value("name").toString(),row.value("id").toInt());
    }
    source->addItem("运动体上的指定点",-1);
    for(const auto& v:m_lastPreparedInput.document.collection("joints")) {
        const auto joint=v.toObject();
        const int id=joint["id"].toInt(-1);
        if(id<0 || id>1000000000 || !joint["enabled"].toBool(true))continue;
        source->addItem(QString("运动副  %1").arg(joint["name"].toString()),-id-2);
    }
    curve->addRow("测点",source);
    auto* pickPoint=new QPushButton("从模型拾取测点…",curve);
    pickPoint->setObjectName("mxPathPick");pickPoint->setCheckable(true);
    pickPoint->setToolTip("点击点、边或面。自动查找所属运动体，并计算相对质心的坐标。");
    auto* snap=new QCheckBox("圆边和轴面取中心",curve);
    snap->setObjectName("mxPathSnap");snap->setChecked(true);
    curve->addRow(pickPoint);curve->addRow(snap);
    auto* part=new Fold(startWithEnvelope?"包络源":"运动体",panel->bodyWidget());
    int firstBody=-1;
    for(const auto& b:m_lastPreparedInput.bodies) if(!b.body.fixed) {firstBody=b.body.id;break;}
    auto* body=new MxMotionBodyPickerWidget(this,BodyPickerRole::ActionPrimary,"请选择",firstBody,false,part);
    body->setAutoCreateBodyFromUnboundPart(false);body->setComboObjectName("mxGeometryBody");
    auto* sourceKind=new QComboBox(part);sourceKind->setObjectName("mxSweepSource");
    sourceKind->addItems({"单个运动体","选择零件","全部运动体"});
    auto* cableSource=new QComboBox;
    cableSource->setObjectName("mxSweepCable");
    cableSource->setToolTip("按线缆中心线生成安装空间。圆形用外径，矩形用外接圆，直接刚度用检查外径。");
    for (const auto& v:m_lastPreparedInput.document.collection("flexibleCables")) {
        const auto item=v.toObject();
        const int cableId=item.value("id").toInt(-1);
        if (!item.value("enabled").toBool(true) || cableId<0 || cableId>=10000) continue;
        QString label=item.value("name").toString().trimmed();
        if (label.isEmpty()) label=QString("线缆 %1").arg(cableId);
        cableSource->addItem(label,cableId);
    }
    if(cableSource->count()>0) sourceKind->addItem("柔性线缆");
    auto* cableAccuracy=new QComboBox;
    cableAccuracy->setObjectName("mxCableSweepAccuracy");
    cableAccuracy->addItem("快速  1/4",.25);
    cableAccuracy->addItem("常规  1/8",.125);
    cableAccuracy->addItem("精细  1/12",1./12.);
    cableAccuracy->addItem("指定尺寸",0.);
    cableAccuracy->setCurrentIndex(1);
    cableAccuracy->setToolTip("网格边长按检查尺寸的比例设置。保留全部结果帧，按需要在帧间补采。");
    sourceKind->setToolTip("可指定运动体、拾取已绑定的零件，或选择已求解的柔性线缆。");
    auto* pickParts=new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly,true,false,false,part);
    pickParts->setObjectName("mxSweepParts");pickParts->bindSceneSelection(m_host.selectionState);
    pickParts->setPromptText("在模型中多选零件");
    auto* showOnly=new QCheckBox("仅计算可见零件",part);
    showOnly->setObjectName("mxSweepVisibleOnly");showOnly->setChecked(true);
    showOnly->setToolTip("取消后，隐藏的已绑定零件也将参与包络计算。");
    part->addRow("选择方式",sourceKind);
    part->addRow("运动体",body);
    part->addRow("线缆",cableSource);
    part->addRow(pickParts);part->addRow(showOnly);
    auto* offsets=new QWidget(part);
    auto* values=new QVBoxLayout(offsets);values->setContentsMargins(0,0,0,0);values->setSpacing(6);
    std::array<MxFunctions::mCalcLineEdit*,3> pos{};
    for(int k=0;k<3;++k) {
        auto* row=new QHBoxLayout;row->setSpacing(6);
        row->addWidget(new QLabel("质心偏置 "+QString("XYZ").mid(k,1),offsets));
        pos[k]=makeCalcEdit(0.,"mm",false,offsets);
        pos[k]->setObjectName("mxPathOffset"+QString::number(k));
        row->addWidget(pos[k],1);values->addLayout(row);
    }
    part->addRow(offsets);
    auto* stride=new QSpinBox(curve);stride->setRange(1,count-1);
    stride->setToolTip("间隔 1 使用每一帧。无论间隔多少，始终保留最后一帧。");
    curve->addRow("采样间隔",stride);
    auto* fit=new QComboBox(curve);fit->addItems({"圆弧与直线","逐点折线"});
    curve->addRow("几何类型",fit);
    auto* tolerance=makeCalcEdit(.01,"mm",true,curve);
    tolerance->setToolTip("控制保留采样点到拟合圆弧的最大偏差。");
    curve->addRow("拟合容差",tolerance);
    panel->addSection(curve);panel->addSection(part);panel->addSection(scope);

    auto* solid=new Fold("包络精度",panel->bodyWidget());
    auto* accuracy=new QComboBox(solid);
    accuracy->setObjectName("mxSweepAccuracy");
    for(const auto& choice:QList<QPair<QString,double>>{{"快速  4%",.04},{"常规  2%",.02},{"精细  1%",.01},{"指定尺寸",0.}})
        accuracy->addItem(choice.first,choice.second);
    accuracy->setCurrentIndex(2);
    accuracy->setToolTip("按参与包络的运动体最大边长换算网格尺寸，跳过相对静止的底座。也可直接指定边长。");
    auto* skip=new QSpinBox(solid);skip->setRange(1,std::min(count-1,500));skip->setValue(std::min(count-1,10));
    skip->setObjectName("mxSweepStride");
    skip->setToolTip("仅合并运动路程不超过一格的相邻帧。1 使用每一帧。干涉检查会自动使用每一帧。");
    auto* cell=makeCalcEdit(5.,"mm",true,solid);cell->setMinimum(.001);
    auto* gap=makeCalcEdit(0.,"mm",true,solid);
    cell->setObjectName("mxSweepCell");gap->setObjectName("mxSweepClearance");
    auto* check=new QCheckBox("检查与参考体的干涉",solid);
    check->setObjectName("mxSweepCheck");
    auto* seal=new QCheckBox("封合边角",solid);
    seal->setObjectName("mxSweepSeal");
    seal->setToolTip("填补只在棱或顶点相接的网格，得到连续的外表面。补入部分计入体积和干涉检查。");
    auto* extraOptions=new QWidget(solid);
    auto* checkRow=new QHBoxLayout(extraOptions);
    checkRow->setContentsMargins(0,0,0,0);checkRow->setSpacing(12);
    checkRow->addWidget(check);checkRow->addWidget(seal);checkRow->addStretch();
    solid->addRow("计算精度",accuracy);solid->addRow("计算精度",cableAccuracy);
    solid->addRow("网格边长",cell);
    solid->addRow("最大帧间隔",skip);solid->addRow("预留间隙",gap);solid->addRow(extraOptions);
    auto* viewSweep=new QCheckBox("显示包络",solid);
    viewSweep->setObjectName("mxSweepPreview");viewSweep->setChecked(true);
    auto* smooth=new QCheckBox("平滑显示",solid);
    smooth->setObjectName("mxSweepSmooth");smooth->setChecked(true);
    smooth->setToolTip("仅调整显示，顶点最大移动 0.35 倍网格边长。关闭可查看干涉检查与导出使用的原始网格。");
    auto* ghostMode=new QCheckBox("半透明",solid);
    ghostMode->setObjectName("mxSweepTransparent");ghostMode->setChecked(true);
    ghostMode->setToolTip("透过包络面查看源零件。");
    auto* displayRow=new QWidget(solid);auto* displayBox=new QHBoxLayout(displayRow);
    displayBox->setContentsMargins(0,0,0,0);displayBox->setSpacing(6);
    displayBox->addWidget(viewSweep);displayBox->addWidget(ghostMode);displayBox->addWidget(smooth);
    displayBox->addStretch(1);solid->addRow(displayRow);
    connect(viewSweep,&QCheckBox::toggled,smooth,&QCheckBox::setEnabled);
    connect(viewSweep,&QCheckBox::toggled,ghostMode,&QCheckBox::setEnabled);
    panel->addSection(solid);
    auto* actions=new Fold("生成与导出",panel->bodyWidget());
    auto* build=new QPushButton("生成轨迹",actions);build->setObjectName("mxBuildMotionGeometry");
    build->setToolTip(startWithEnvelope?"按所选帧计算刚性实体或线缆的占用空间。导出使用含采样余量的外包网格。":"按所选帧范围和参考系提取测点轨迹。");
    auto* details=new QLabel(actions);details->setWordWrap(true);details->setMinimumHeight(64);
    details->setTextInteractionFlags(Qt::TextSelectableByMouse);details->setObjectName("mxGeometryDetails");
    auto* into=new QPushButton("添加至装配",actions);into->setObjectName("mxInsertMotionGeometry");
    if(startWithEnvelope)into->setToolTip("添加未平滑的外包实体作为参考几何，不分配至运动体。");
    auto* exportRow=new QWidget(actions);auto* row=new QHBoxLayout(exportRow);
    row->setContentsMargins(0,0,0,0);row->setSpacing(6);
    auto* step=new QPushButton("导出 STEP",exportRow);
    auto* table=new QPushButton("导出 CSV",exportRow);
    step->setObjectName("mxGeometryStep");table->setObjectName("mxGeometryTable");
    row->addWidget(step);row->addWidget(table);
    actions->addRow(build);actions->addRow(details);actions->addRow(exportRow);actions->addRow(into);
    panel->addSection(actions);
    auto made=std::make_shared<GeneratedGeometry>();
    auto saved=std::make_shared<std::vector<MxRender::TrajectoryTrail3D>>();
    if(m_host.postRenderState) *saved=m_host.postRenderState->trajectories;
    auto hideSweep=[=] {
        if(made->preview && m_host.selectionState) {
            m_host.selectionState->featurePreview.clear();made->preview=false;
            MxRender::MxBgfxContext::instance().requestFrame();
        }
    };
    auto previewSweep=[=] {
        hideSweep();
        if(!viewSweep->isChecked() || !current() || !m_host.selectionState || made->sweep.quads.empty())return;
        auto& ghost=m_host.selectionState->featurePreview;
        ghost.clear();ghost.active=true;ghost.booleanPreviewStyle=ghostMode->isChecked()?3:5;
        const auto& sweep=made->sweep;
        auto surface=std::make_shared<MxRender::IndexedPreviewSurface>();
        const auto center=xyz(made->refCenter);
        auto append=[&](const QVector3D& point,const QVector3D& normal) {
            const auto v=point+center;
            if(surface->vertices.empty())surface->minimum=surface->maximum=v;
            else for(int i=0;i<3;++i) {
                surface->minimum[i]=std::min(surface->minimum[i],v[i]);
                surface->maximum[i]=std::max(surface->maximum[i],v[i]);
            }
            surface->vertices.push_back({v.x(),v.y(),v.z(),normal.x(),normal.y(),normal.z(),0xFFFFFFFF,0.f,0.f});
        };
        surface->indices.reserve(sweep.quads.size()*6);
        if(smooth->isChecked()) {
            const SweepDisplay display(sweep);
            surface->vertices.reserve(display.points.size());
            for(size_t i=0;i<display.points.size();++i)append(xyz(display.points[i]),xyz(display.normals[i]));
            for(const auto& q:sweep.quads)
                surface->indices.insert(surface->indices.end(),{q[0],q[1],q[2],q[0],q[2],q[3]});
        } else {
            surface->vertices.reserve(sweep.quads.size()*4);
            for(const auto& q:sweep.quads) {
                const auto origin=xyz(sweep.vertices[q[0]]);
                const auto normal=QVector3D::normal(xyz(sweep.vertices[q[1]])-origin,xyz(sweep.vertices[q[2]])-origin);
                const auto i=uint32_t(surface->vertices.size());
                for(auto v:q)append(xyz(sweep.vertices[v]),normal);
                surface->indices.insert(surface->indices.end(),{i,i+1,i+2,i,i+2,i+3});
            }
        }
        ghost.indexedSurface=std::move(surface);
        made->preview=true;MxRender::MxBgfxContext::instance().requestFrame();
    };
    for(auto* box:{viewSweep,smooth,ghostMode})connect(box,&QCheckBox::toggled,panel,previewSweep);
    auto restore=[=] {
        hideSweep();
        if(current() && m_host.postRenderState) m_host.postRenderState->trajectories=*saved;
        MxRender::MxBgfxContext::instance().requestFrame();
    };
    // 连续另存多种格式时，状态文本不能将“添加至装配”推到原有导出按钮的位置。
    auto savedFile=[=](const QString& file) {
        const auto summary=details->property("computedSummary").toString();
        const auto header=details->fontMetrics().elidedText("已保存 "+QFileInfo(file).fileName(),
                                                            Qt::ElideMiddle,std::max(48,details->width()-8));
        const int next=summary.indexOf(QChar(10));
        details->setText(next<0?header:header+summary.mid(next));
        details->setToolTip("已保存 "+file+QChar(10)+summary);
        logMessage("[轨迹与包络] 已保存 "+file);
    };
    auto report=[=](const QString& text) {
        details->setProperty("computedSummary",text);
        details->setText(text);details->setToolTip(text);
        const int w=std::max(168,details->width());
        const auto rect=details->fontMetrics().boundingRect(QRect(0,0,w,2000),Qt::TextWordWrap,text);
        details->setFixedHeight(std::max(44,rect.height()+12));
        actions->refreshLayout();
        if(!text.isEmpty()) logMessage("[轨迹与包络] "+text);
    };
    auto clear=[=] {
        if(!made->path.points.empty() || made->preview)restore();
        *made=GeneratedGeometry{};
        const bool envelope=startWithEnvelope;
        curve->setVisible(!envelope);solid->setVisible(envelope);
        part->setVisible(envelope || source->currentData().toInt()==-1);
        part->setRowVisible(sourceKind,envelope);
        part->setRowVisible(body,!envelope || sourceKind->currentIndex()==0);
        part->setRowVisible(pickParts,envelope && sourceKind->currentIndex()==1);
        const bool cable=envelope && sourceKind->currentIndex()==3;
        part->setRowVisible(showOnly,envelope && !cable);
        part->setRowVisible(cableSource,cable);
        solid->setRowVisible(accuracy,!cable);
        solid->setRowVisible(cableAccuracy,cable);
        solid->setRowVisible(skip,!cable);
        check->setVisible(!cable);
        solid->setRowVisible(cell,(cable?cableAccuracy:accuracy)->currentData().toDouble()==0.);
        part->refreshLayout();solid->refreshLayout();
        skip->setEnabled(!check->isChecked());
        if(envelope)MxUi::MxPickTargetHub::instance().deactivateReceiver(pickPoint);
        if(!envelope || sourceKind->currentIndex()!=1)pickParts->deactivatePick();
        if (envelope ? sourceKind->currentIndex()!=0 : source->currentData().toInt()!=-1)
            body->deactivatePick();
        MxUi::MxPickTargetHub::instance().syncViewportPickerHighlights();
        MxRender::MxBgfxContext::instance().requestFrame();
        offsets->setVisible(!envelope);
        check->setEnabled(!cable && reference->bodyId()>=0);
        if(!check->isEnabled()) check->setChecked(false);
        build->setText(envelope?"生成包络":"生成轨迹");
        tolerance->setEnabled(fit->currentIndex()==0);
        step->setEnabled(false);into->setEnabled(false);table->setEnabled(false);
        table->setText(envelope?"导出数据…":"导出 CSV");
        step->setText(envelope?"导出几何…":"导出 STEP");
        details->setFixedHeight(envelope?65:45);
        MotionOcc::CableStudy::SectionSize dims;
        const auto issue=cable?MotionOcc::CableStudy::sectionSize(m_lastResult,cableSource->currentData().toInt(),dims):QString();
        build->setEnabled(issue.isEmpty());
        details->setText(!issue.isEmpty()?issue: dims.visual?
            QString("检查外径 %1 mm，显示直径 %2 mm").arg(dims.mm(),0,'g',7).arg(dims.display(),0,'g',7):
            cable ? "按线缆外径生成包络，矩形截面取外接圆。"
                               : envelope ? "仅计算闭合刚体。临界间隙请用原始几何复核。"
                                          : "按初始装配位置选点，按所选参考系导出。");
        details->setToolTip(details->text());
        updateTime();
    };
    for(auto* b:{source,fit,sourceKind,accuracy,cableSource,cableAccuracy}) connect(b,qOverload<int>(&QComboBox::currentIndexChanged),panel,clear);
    for(auto* s:{start,end,stride,skip}) connect(s,qOverload<int>(&QSpinBox::valueChanged),panel,clear);
    for(auto* ed:{pos[0],pos[1],pos[2],cell,gap,tolerance}) connect(ed,&QLineEdit::textChanged,panel,clear);
    for(auto* selector:{body,reference}) connect(selector,&MxMotionBodyPickerWidget::bodyIdChanged,panel,clear);
    connect(check,&QCheckBox::toggled,panel,clear);
    connect(seal,&QCheckBox::toggled,panel,clear);
    connect(showOnly,&QCheckBox::toggled,panel,clear);
    connect(pickParts,&MxUi::MxTopoPickRowWidget::hitsChanged,panel,clear);
    connect(sourceKind,qOverload<int>(&QComboBox::activated),panel,[=](int index){
        if(index==1)pickParts->activatePick();
    });
    clear();

    auto centerOf=[=](int id,Vector3d& com) {
        com={};
        if(id<0) return true;
        for(const auto& item:m_lastPreparedInput.bodies) if(item.body.id==id) {com=item.properties.centerMm;return true;}
        return false;
    };
    connect(pickPoint,&QPushButton::clicked,panel,[=](bool checked){
        auto& hub=MxUi::MxPickTargetHub::instance();
        if(!checked){hub.deactivateReceiver(pickPoint);return;}
        if(!current() || m_resultIsHistorical){pickPoint->setChecked(false);report("请使用与当前装配一致的求解结果。");return;}
        report("在模型上选择测点，按 Esc 取消。");
        hub.activateReceiver(pickPoint,[=](const MxGeo::MxAssemblyDocument&,const MxGeo::SmartPickHit& hit,float explosion) {
            if(!current() || m_resultIsHistorical || !hit.instanceNodeId)return false;
            if(explosion>1.e-6f){report("请先收拢爆炸视图，再拾取实际位置。");return false;}
            int owner=-1;
            const auto& doc=m_lastPreparedInput.document;
            for(auto it=doc.bodyPartBindings.cbegin();it!=doc.bodyPartBindings.cend();++it)if(it.value().contains(int(hit.instanceNodeId))) {
                if(owner>=0 && owner!=it.key()){report("该零件绑定了多个运动体，请先检查归属。");return false;}
                owner=it.key();
            }
            Vector3d center{};
            if(owner<0 || !centerOf(owner,center)){report("该零件未绑定到本次求解中的运动体。");return false;}
            for(const auto& group:{"autoFlexBodies","flexBodies","mnfFlexBodies"})
                for(const auto& item:doc.collection(group)) {
                    const auto row=item.toObject();
                    if(row["enabled"].toBool(true) && row["targetBodyId"].toInt(row["bodyId"].toInt(-1))==owner) {
                        report("柔性体请选已求解的标记点或接口，不能用刚体偏置替代变形。");return false;
                    }
                }
            const auto at=snap->isChecked() && hit.hasAnalyticInference?hit.snappedWorldCenter:hit.worldHitPoint;
            source->setCurrentIndex(source->findData(-1));body->setBodyId(owner,true);
            if(body->bodyId()!=owner){report("无法匹配该运动体。");return false;}
            for(int i=0;i<3;++i)pos[i]->setValue(double(at[i])-center[i]);
            clear();report(QString("已拾取 B%1 上的点  (%2, %3, %4) mm。").arg(owner).arg(at.x()).arg(at.y()).arg(at.z()));
            QTimer::singleShot(0,panel,[=]{MxUi::MxPickTargetHub::instance().deactivateReceiver(pickPoint);});
            return true;
        },[=]{pickPoint->setChecked(false);});
    });
    auto active=[=] {
        if(!current()) {report("结果已切换，请重新打开轨迹与包络。");return false;}
        if(m_resultIsHistorical) {report("模型已更新。请恢复原模型或重新求解，再提取几何。");return false;}
        if(start->value()>=end->value()) {report("终止帧需要大于起始帧。");return false;}
        return true;
    };
    connect(build,&QPushButton::clicked,panel,[=] {
        clear();
        if(!active()) return;
        const bool envelope=startWithEnvelope;
        const int id=body->bodyId(),ref=reference->bodyId(),marker=source->currentData().toInt();
        const bool needsBody=envelope?sourceKind->currentIndex()==0:marker==-1;
        if(id<0 && needsBody) {report("请指定运动体。");return;}
        Vector3d initial{};
        if(!centerOf(ref,made->refCenter) || (needsBody && !centerOf(id,initial))) {
            report("当前结果缺少所选运动体的初始质心。");return;
        }
        made->ref=ref;made->body=id;made->envelope=envelope;
        const auto first=size_t(start->value()-1),last=size_t(end->value()-1);
        const QString axes=ref<0?QString("世界坐标系"):QString("B%1 随动系").arg(ref);
        QString error;
        made->revision=m_host.assemblyDoc?m_host.assemblyDoc->revision():0;
        MxUi::AsyncTaskOptions options;
        options.title=envelope?"生成包络":"生成轨迹曲线";options.parent=m_host.mainWindow;
        options.initialStage=envelope?"正在补采姿态和计算占用范围…":"正在提取运动结果…";
        options.cancellable=envelope;
        if(envelope) {
            const bool cable=sourceKind->currentIndex()==3;
            const auto ratio=(cable?cableAccuracy:accuracy)->currentData().toDouble();
            if((ratio<=0. && !cell->isValid()) || !gap->isValid() || (!cable && !m_host.assemblyDoc) || (needsBody && id==ref)) {
                report("请检查运动体、参考系、网格边长及预留间隙。");return;
            }
            const auto& doc=m_lastPreparedInput.document;
            QSet<int> flex;
            for(const auto& kind:QStringList{"autoFlexBodies","flexBodies","mnfFlexBodies"})
                for(const auto& v:doc.collection(kind)) {
                    const auto o=v.toObject();
                    if(o["enabled"].toBool(true))flex.insert(o.value("targetBodyId").toInt(o.value("bodyId").toInt(-2)));
                }
            if(flex.contains(ref)){report("请选择刚性参考系。");return;}
            SweepOptions spec;
            spec.body=needsBody?id:-1;spec.reference=ref;spec.first=first;spec.last=last;spec.safetyMm=gap->value();
            spec.maxStride=check->isChecked()?1:skip->value();spec.skipStationary=true;spec.closeContacts=seal->isChecked();
            const auto method=sourceKind->currentIndex();
            spec.cellRatio=ratio;
            if(ratio<=0.)spec.cellMm=cell->value();
            QStringList ignored;
            std::vector<SweepSource> inputs;
            const int cableId=cableSource->currentData().toInt();
            if(cable) {
                made->body=-1;
                options.initialStage="正在计算线缆占用范围…";
            } else {
                const auto& assembly=*m_host.assemblyDoc;
                QMap<int,QVector<int>> groups;
                QSet<int> selected;
                if(method==1) {
                    for(const auto& hit:pickParts->hits())if(hit.instanceNodeId)selected.insert(int(hit.instanceNodeId));
                    if(selected.isEmpty()){report("请点击选择栏，在模型上选取一个或多个零件。");return;}
                }
                auto visible=[&](int nodeId) {
                    auto* node=assembly.node(uint32_t(nodeId));
                    while(node) {
                        if(!node->visible)return false;
                        node=node->parentNodeId?assembly.node(node->parentNodeId):nullptr;
                    }
                    return true;
                };
                QSet<int> bound;
                for(auto it=doc.bodyPartBindings.cbegin();it!=doc.bodyPartBindings.cend();++it) {
                    if(method==0 && it.key()!=id)continue;
                    for(int nodeId:it.value()) {
                        if(method==1 && !selected.contains(nodeId))continue;
                        if(bound.contains(nodeId)){report(QString("零件 #%1 同时属于多个运动体。").arg(nodeId));return;}
                        bound.insert(nodeId);
                        if(it.key()==ref) {ignored<<QString("#%1（参考体）").arg(nodeId);continue;}
                        if(!assembly.node(nodeId)){report(QString("零件 #%1 已删除。").arg(nodeId));return;}
                        if(showOnly->isChecked() && !visible(nodeId)){ignored<<QString("#%1（隐藏）").arg(nodeId);continue;}
                        if(flex.contains(it.key())){ignored<<QString("#%1（柔性）").arg(nodeId);continue;}
                        groups[it.key()].append(nodeId);
                    }
                }
                for(int nodeId:selected-bound)ignored<<QString("#%1（未绑定）").arg(nodeId);
                if(groups.isEmpty()) {
                    report("没有可计算的刚性零件。"+ignored.join("、"));return;
                }
                for(auto it=groups.cbegin();it!=groups.cend();++it) {
                    Vector3d origin{};
                    if(!centerOf(it.key(),origin)){report(QString("B%1 缺少本次结果中的初始质心。").arg(it.key()));return;}
                    auto slice=doc;slice.bodyPartBindings[it.key()]=it.value();
                    SweepSource input;input.body=it.key();
                    QStringList parts;
                    for(int pid:it.value())parts<<QString::number(pid);
                    input.name=QString("B%1 [%2]").arg(it.key()).arg(parts.join(","));
                    if(!bodyLocalShape(assembly,slice,it.key(),origin,input.local,error)){report(input.name+"  "+error);return;}
                    inputs.push_back(std::move(input));
                }
                made->body=inputs.size()==1?inputs.front().body:-1;
                if(check->isChecked() && !bodyLocalShape(assembly,doc,ref,made->refCenter,spec.obstacle,error)) {report(error);return;}
            }
            bool stopped=false;
            const bool ok=MxUi::runAsyncWithProgress(options,[&](MxUi::AsyncTaskContext& ctx) {
                int percent=-1;
                const auto reportProgress=[&](int n){
                    if(n!=percent) {percent=n;ctx.setProgress(n);}
                    return !ctx.isCancelRequested();
                };
                return cable?buildCableSweep(m_lastResult,doc,cableId,spec,made->sweep,error,reportProgress)
                            :buildMotionSweep(inputs,m_lastResult,spec,made->sweep,error,reportProgress);
            },&stopped);
            if(!ok || stopped){report(stopped?"已取消生成。":error);return;}
            if(!ignored.isEmpty()) {
                made->sweep.skipped+=ignored;
                made->sweep.notes+=QString("另跳过 %1 个零件，详见包络说明。").arg(ignored.size());
            }
            made->label=cable?QString("运动包络 · %1 · %2").arg(cableSource->currentText(),axes):
                QString("运动包络 · %1 个运动体 · %2").arg(made->sweep.included.size()).arg(axes);
            previewSweep();
            if(m_host.primaryViewport)m_host.primaryViewport->fitAll();
            const QString summary=cable ?
                QString("%1 帧，区间采样 %2 次\n网格边长  %3 mm\n估算体积  %4 mm³")
                    .arg(last-first+1).arg(made->sweep.poses).arg(made->sweep.cellMm,0,'g',6).arg(made->sweep.volumeMm3,0,'g',7) :
                QString("%1\n%2 个姿态，网格 %3 mm\n估算体积  %4 mm³").arg(made->label).arg(made->sweep.poses)
                    .arg(made->sweep.cellMm,0,'g',6).arg(made->sweep.volumeMm3,0,'g',7);
            report(summary+
                (made->sweep.cableCircumscribed?QString("\n矩形按外接圆估算。"):QString())+
                (made->sweep.cableVisualDiameterMm>0.?QString("\n检查外径  %1 mm").arg(made->sweep.cableDiameterMm,0,'g',7):QString())+
                (made->sweep.filledCells?QString("\n已封合边角，补入 %1 格。").arg(made->sweep.filledCells):
                    (made->sweep.edgeContacts || made->sweep.cornerContacts)?QString("\n外表面有边角接触，可勾选封合边角。"):QString())+
                (made->sweep.skipped.isEmpty()?QString():QString("\n已跳过 %1 项，请查看详情。").arg(made->sweep.skipped.size()))+
                (made->sweep.checked?made->sweep.intersection?QString("\n在 %1 s 确认干涉。").arg(made->sweep.witnessTime,0,'g',7):
                    made->sweep.possible?QString("\n可能干涉，请复核临界间隙。"):QString("\n未检出体积干涉。"):QString()));
            details->setToolTip(made->sweep.notes+"\n"+made->sweep.skipped.join("、"));
            logMessage("[运动包络] "+made->sweep.notes);
        } else {
            if(!tolerance->isValid() && fit->currentIndex()==0) {report("请检查圆弧拟合容差。");return;}
            PointTrack intent;
            intent.body=id;intent.relativeTo=ref;
            if(marker>=0)intent.marker=marker;
            if(marker<-1)intent.joint=-marker-2;
            if(marker==-1) for(int k=0;k<3;++k) {
                if(!pos[k]->isValid()) {report("请检查质心偏置。");return;}
                intent.localMm[k]=pos[k]->value();
            }
            PathOptions opt;opt.first=first;opt.last=last;opt.fitArcs=fit->currentIndex()==0;
            opt.stride=stride->value();opt.fitToleranceMm=tolerance->value();
            if(!MxUi::runAsyncWithProgress(options,[&](MxUi::AsyncTaskContext& ctx) {
                ctx.setProgress(20);
                return buildMotionPath(m_lastResult,intent,opt,made->path,error);
            })) {report(error);return;}
            // 面板显示测点与参考系，完整的双精度坐标保留在导出文件中。
            const auto pointName=marker==-1?QString("B%1 指定点").arg(id):source->currentText();
            made->label=QString("轨迹 %1 · %2").arg(pointName,axes);
            if(!made->shape().IsNull() && m_host.postRenderState) {
                MxRender::TrajectoryTrail3D trail;
                for(const auto& p:made->path.points) trail.points.push_back(xyz(p.positionMm)+xyz(made->refCenter));
                trail.color=QColor(10,120,192);
                m_host.postRenderState->trajectories.push_back(std::move(trail));
                MxRender::MxBgfxContext::instance().requestFrame();
            }
            report(made->shape().IsNull()?"该点在所选参考系内静止，可导出 CSV。":
                QString("%1\n%2 个点，%3 段圆弧，%4 段直线。圆弧采样点最大偏差 %5 mm。")
                .arg(made->label).arg(made->path.points.size()).arg(made->path.arcs)
                .arg(made->path.segments).arg(made->path.maxFitErrorMm,0,'g',5));
        }
        table->setEnabled(true);
        step->setEnabled(!made->shape().IsNull());into->setEnabled(step->isEnabled() && m_host.assemblyDoc);
        // 点选模型后会展开三个分量。生成完毕让用户立即看见结果判据和导出按钮。
        QTimer::singleShot(0,panel,[exportRow] {
            for(auto* w=exportRow->parentWidget();w;w=w->parentWidget()) {
                if(auto* area=qobject_cast<QScrollArea*>(w)) {
                    area->ensureWidgetVisible(exportRow,0,42);
                    break;
                }
            }
        });
    });
    auto saveMesh=[=](SweepFile format,const QString& name,const QString& filter) {
        if(!active() || !made->envelope || made->sweep.quads.empty())return;
        auto file=QFileDialog::getSaveFileName(m_host.mainWindow,"导出"+made->label,name,filter);
        if(file.isEmpty())return;
        QString error;
        MxUi::AsyncTaskOptions options;options.title="导出包络";options.parent=m_host.mainWindow;options.cancellable=true;
        options.initialStage="正在写入包络数据…";bool stopped=false;
        const auto ok=MxUi::runAsyncWithProgress(options,[&](MxUi::AsyncTaskContext& task){
            return exportSweepFile(made->sweep,file,format,error,[&](int n){task.setProgress(n);return !task.isCancelRequested();});
        },&stopped);
        if(ok)savedFile(file);
        else report(stopped?"已取消导出。":error);
    };
    auto saveTable=[=]{
        if(!active()) return;
        const bool env=made->envelope;
        auto file=QFileDialog::getSaveFileName(m_host.mainWindow,"导出"+made->label,
            env?"运动包络说明.json":"测点轨迹.csv",env?"包络说明 (*.json)":"轨迹表 (*.csv)");
        if(file.isEmpty()) return;
        QString error;
        if(env) {
            const auto& s=made->sweep;
            QJsonObject info{{"runId",run},{"partial",s.partial},{"bodyId",made->body},{"referenceBodyId",made->ref},
                {"firstFrame",start->value()},{"lastFrame",end->value()},{"frameBase",1},{"firstTime_s",s.firstTime},{"lastTime_s",s.lastTime},
                {"poses",int(s.poses)},{"blocks",int(s.boxes)},{"approximate",true},{"cell_mm",s.cellMm},
                {"safety_mm",s.safetyMm},{"chord_mm",s.chordMm},{"stepBound_mm",s.stepBoundMm},{"volume_mm3",s.volumeMm3},
                {"checked",s.checked},{"notes",s.notes},{"vertices",int(s.vertices.size())},{"triangles",int(2*s.quads.size())},
                {"closeContacts",s.closeContacts},{"rawEdgeContacts",int(s.rawEdgeContacts)},
                {"rawCornerContacts",int(s.rawCornerContacts)},{"edgeContacts",int(s.edgeContacts)},
                {"cornerContacts",int(s.cornerContacts)},{"filledCells",int(s.filledCells)},{"occupiedCells",double(s.voxels)},
                {"mergedFrames",int(s.skippedFrames)},{"sources",QJsonArray::fromStringList(s.included)},
                {"skipped",QJsonArray::fromStringList(s.skipped)}};
            if(s.cableId>=0) {
                info["cableId"]=s.cableId;
                info["diameter_mm"]=s.cableDiameterMm;
                info["circumscribed"]=s.cableCircumscribed;
                if(s.cableVisualDiameterMm>0.) {
                    info["diameter_source"]="InspectionDiameter";
                    info["visual_diameter_mm"]=s.cableVisualDiameterMm;
                }
            }
            if(s.checked) {info["possible"]=s.possible;info["intersection"]=s.intersection;}
            if(s.intersection) {info["witnessTime_s"]=s.witnessTime;info["witnessBodyId"]=s.witnessBody;}
            QSaveFile f(file);
            auto bytes=QJsonDocument(info).toJson();
            if(!f.open(QIODevice::WriteOnly) || f.write(bytes)!=bytes.size() || !f.commit()) error=f.errorString();
        } else exportPathCsv(made->path,file,error);
        if(error.isEmpty())savedFile(file);else report(error);
    };
    auto saveStep=[=]{
        if(!active()) return;
        const auto file=QFileDialog::getSaveFileName(m_host.mainWindow,"导出 STEP",
            made->envelope?"近似运动包络.stp":"轨迹曲线.stp","STEP 几何 (*.stp *.step)");
        if(file.isEmpty()) return;
        QString error;
        MxUi::AsyncTaskOptions options;options.parent=m_host.mainWindow;options.cancellable=false;
        options.title="导出几何";options.initialStage="正在写入 STEP…";
        if(MxUi::runAsyncWithProgress(options,[&](MxUi::AsyncTaskContext&){return writeMotionStep(made->shape(),file,error);}))
            savedFile(file);
        else report(error);
    };
    auto* geomMenu=new QMenu(step);
    geomMenu->addAction("STEP  组合实体…",panel,saveStep);
    geomMenu->addAction("STL  外表面…",panel,[=]{
        saveMesh(SweepFile::Stl,"运动包络.stl","STL 三角面 (*.stl)");
    });
    auto* tableMenu=new QMenu(table);
    tableMenu->addAction("外表面顶点与三角片  CSV…",panel,[=]{
        saveMesh(SweepFile::SurfaceCsv,"包络外表面.csv","外表坐标表 (*.csv)");
    });
    auto* samples=tableMenu->addAction("逐帧与补采姿态  CSV…",panel,[=]{
        if(made->sweep.cableId>=0) saveMesh(SweepFile::PoseCsv,"线缆包络采样.csv","采样点 (*.csv)");
        else saveMesh(SweepFile::PoseCsv,"包络姿态.csv","姿态表 (*.csv)");
    });
    connect(tableMenu,&QMenu::aboutToShow,panel,[=]{
        samples->setText(made->sweep.cableId>=0?"线缆采样点  CSV…":"逐帧与补采姿态  CSV…");
    });
    tableMenu->addAction("包络说明  JSON…",panel,saveTable);
    tableMenu->addSeparator();
    tableMenu->addAction("查看计算详情",panel,[=]{
        const auto& s=made->sweep;
        auto* box=new QDialog(m_host.mainWindow);box->setAttribute(Qt::WA_DeleteOnClose);
        box->setObjectName("mxSweepDetails");box->setWindowTitle("运动包络详情");
        auto* l=new QVBoxLayout(box);auto* text=new QPlainTextEdit(box);
        text->setReadOnly(true);
        text->setPlainText(made->label+"\n"+s.notes+"\n\n源运动体与零件编号\n"+s.included.join("\n")+
            (s.skipped.empty()?QString():"\n\n跳过的对象\n"+s.skipped.join("\n"))+
            "\n\n坐标以 mm 计。外包网格含离散与补采余量，不能代替原始曲面间的精确间隙测量。");
        l->addWidget(text);box->resize(540,330);box->show();
    });
    auto updateExports=[=] {
        const bool env=startWithEnvelope;
        step->setMenu(env?geomMenu:nullptr);table->setMenu(env?tableMenu:nullptr);
    };
    updateExports();
    connect(step,&QPushButton::clicked,panel,[=]{if(!startWithEnvelope)saveStep();});
    connect(table,&QPushButton::clicked,panel,[=]{if(!startWithEnvelope)saveTable();});
    connect(into,&QPushButton::clicked,panel,[=] {
        if(!active() || !m_host.assemblyDoc || made->shape().IsNull()) return;
        auto& assembly=*m_host.assemblyDoc;
        if(made->revision!=assembly.revision()) {report("装配已更新，请重新生成。");return;}
        auto before=std::make_shared<MxGeo::MxAssemblyDocument>(assembly);
        auto after=std::make_shared<MxGeo::MxAssemblyDocument>(assembly);
        QMatrix4x4 world;world.translate(xyz(made->refCenter));
        if(const auto* root=assembly.node(assembly.rootNodeId())) world=root->worldTransform.inverted()*world;
        const auto name=made->label+QString(" · %1").arg(run.left(8));
        const auto node=after->addCustomShapePart(after->rootNodeId(),name,made->shape(),world,
            made->envelope?QColor(47,132,193):QColor(33,122,218),made->envelope?68:0);
        if(!node){report("装配未能接收该几何。");return;}
        auto install=[this](const auto& snap) {
            if(!m_host.assemblyDoc) return;
            *m_host.assemblyDoc=*snap;
            m_host.assemblyDoc->bumpRevision();
            if(m_host.requestTreeRefresh) m_host.requestTreeRefresh();
            MxRender::MxBgfxContext::instance().requestFrame();
        };
        if(m_host.undoStack) m_host.undoStack->push("添加"+name,[=]{install(after);},[=]{install(before);});
        else install(after);
        hideSweep();into->setEnabled(false);
        report("已添加至装配 · "+name+"。辅助几何未分配至运动体。");
    });
    panel->setTeardownCallback([=]{
        MxUi::MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(panel);
        restore();clearPanelTransientHighlights();
        if(wasPlayback && current() && !m_resultIsHistorical) {
            m_postPlaybackViewActive=true;syncViewportSymbolsAndPostFrame();
        }
    });
    host->setMainWidget(panel);host->activatePanelDock();
}
}
