#include "UiShell/MxFeatureModelingPanel.h"

#include "UiShell/MxMainWindow.h"
#include "UiShell/MxParamWidgets.h"

#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFramelessMessageBox.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <unordered_map>

using namespace MxFunctions;

namespace MxUi
{
    namespace
    {
        constexpr int kBoolModeAutoInfer = -1;

        QComboBox* makeBoolModeCombo(MxGeo::FeatureBoolMode defaultMode, QWidget* parent, bool allowAutoInfer = false, bool defaultAutoInfer = false)
        {
            auto* cmb = new QComboBox(parent);
            if (allowAutoInfer)
                cmb->addItem(QStringLiteral("自动推断"), kBoolModeAutoInfer);
            cmb->addItem(QStringLiteral("新建独立部件"), int(MxGeo::FeatureBoolMode::CreateNew));
            cmb->addItem(QStringLiteral("布尔求和"),     int(MxGeo::FeatureBoolMode::Unite));
            cmb->addItem(QStringLiteral("布尔求差"),     int(MxGeo::FeatureBoolMode::Subtract));
            cmb->addItem(QStringLiteral("布尔求交"),     int(MxGeo::FeatureBoolMode::Intersect));
            const int targetVal = (allowAutoInfer && defaultAutoInfer) ? kBoolModeAutoInfer : int(defaultMode);
            const int idx = cmb->findData(targetVal);
            if (idx >= 0)
                cmb->setCurrentIndex(idx);
            return cmb;
        }

        MxGeo::FeatureBoolMode resolveEffectiveBoolMode(QComboBox* boolCombo,
                                                        uint32_t targetNodeId,
                                                        bool inferSubtractCondition = false)
        {
            if (!boolCombo)
                return MxGeo::FeatureBoolMode::CreateNew;
            const int raw = boolCombo->currentData().toInt();
            if (raw == kBoolModeAutoInfer)
            {
                if (targetNodeId == 0)
                    return MxGeo::FeatureBoolMode::CreateNew;
                return inferSubtractCondition ? MxGeo::FeatureBoolMode::Subtract : MxGeo::FeatureBoolMode::Unite;
            }
            return static_cast<MxGeo::FeatureBoolMode>(raw);
        }

        int populateSketchSelectorCombo(QComboBox* cmb, MxMainWindow* mw, bool want3D)
        {
            if (!cmb || !mw)
                return 0;
            cmb->clear();
            int selectedIdx = -1;
            int count = 0;
            const auto* activeSk = mw->activeSketch();
            const int selFinSkIdx = mw->sceneSelection().selectedFinishedSketchIndex;
            const auto& allSketches = mw->sketches();
            for (size_t i = 0; i < allSketches.size(); ++i)
            {
                const auto* sk = allSketches[i].get();
                if (!sk || sk->is3DSketch() != want3D)
                    continue;
                const bool isPickedFin = (!activeSk && static_cast<int>(i) == selFinSkIdx);
                const QString suffix = (sk == activeSk)
                    ? QStringLiteral(" · 当前激活")
                    : (isPickedFin ? QStringLiteral(" · 当前选中") : QString());
                cmb->addItem(sk->name() + suffix, static_cast<int>(i));
                if (sk == activeSk || isPickedFin)
                    selectedIdx = count;
                ++count;
            }
            if (count > 0)
                cmb->setCurrentIndex(selectedIdx >= 0 ? selectedIdx : (count - 1));
            else
                cmb->addItem(want3D ? QStringLiteral("暂无已创建三维草图") : QStringLiteral("暂无已创建二维草图"), -1);
            return count;
        }

        MxSketch::MxSketchDocument* resolvePickedSketch(MxMainWindow* mw, QComboBox* sketchCombo, bool want3D)
        {
            if (!mw)
                return nullptr;
            if (sketchCombo)
            {
                const int idx = sketchCombo->currentData().toInt();
                const auto& allSketches = mw->sketches();
                if (idx >= 0 && static_cast<size_t>(idx) < allSketches.size())
                {
                    auto* sk = allSketches[static_cast<size_t>(idx)].get();
                    if (sk && sk->is3DSketch() == want3D)
                        return sk;
                }
            }
            if (mw->activeSketch() && mw->activeSketch()->is3DSketch() == want3D)
                return mw->activeSketch();
            return nullptr;
        }

        // 实时特征预览期间将源部件临时置为半透明透视态，关闭/提交/切换目标时自动无损还原原透明度
        struct TempPartSeeThroughGuard
        {
            MxMainWindow* mw = nullptr;
            std::unordered_map<uint32_t, int> savedTransparency;

            explicit TempPartSeeThroughGuard(MxMainWindow* w) : mw(w) {}
            ~TempPartSeeThroughGuard() { restoreAll(); }

            void restoreAll()
            {
                if (!mw || savedTransparency.empty())
                    return;
                auto& d = mw->assemblyDocument();
                for (const auto& kv : savedTransparency)
                {
                    if (auto* n = d.mutableNode(kv.first))
                        n->transparencyPercent = kv.second;
                }
                savedTransparency.clear();
                d.bumpRevision();
            }

            void setSeeThroughNodes(std::initializer_list<uint32_t> nodeIds, int minTransparencyPct = 72)
            {
                if (!mw)
                    return;
                restoreAll();
                auto& d = mw->assemblyDocument();
                bool touched = false;
                for (uint32_t nid : nodeIds)
                {
                    if (nid == 0)
                        continue;
                    if (auto* n = d.mutableNode(nid))
                    {
                        savedTransparency[nid] = n->transparencyPercent;
                        n->transparencyPercent = std::max(n->transparencyPercent, minTransparencyPct);
                        touched = true;
                    }
                }
                if (touched)
                    d.bumpRevision();
            }
        };

        int previewStyleForBoolMode(MxGeo::FeatureBoolMode m)
        {
            if (m == MxGeo::FeatureBoolMode::Subtract)  return 1; // 珊瑚红切除预览
            if (m == MxGeo::FeatureBoolMode::Intersect) return 2; // 琥珀金求交预览
            return 0;                                             // 翡翠青新建/合并预览
        }

        // 绑定数值输入框 90ms 防抖键入实时三维预览（无需失焦或回车即实时刷新半透明特征体与手柄胶丸！）
        void bindLiveCalcEdits(QWidget* owner,
                               std::initializer_list<mCalcLineEdit*> edits,
                               std::function<void()> onRefresh)
        {
            if (!owner || !onRefresh)
                return;
            auto* debounce = new QTimer(owner);
            debounce->setSingleShot(true);
            debounce->setInterval(90);
            QObject::connect(debounce, &QTimer::timeout, owner, onRefresh);
            for (auto* ed : edits)
            {
                if (!ed) continue;
                QObject::connect(ed, &QLineEdit::editingFinished, owner, onRefresh);
                QObject::connect(ed, &QLineEdit::textChanged, owner, [debounce](const QString& txt) {
                    bool ok = false;
                    (void)txt.trimmed().toDouble(&ok);
                    if (ok)
                        debounce->start();
                });
            }
        }

        void pushProtoSwapUndo(MxMainWindow* mw,
                               uint32_t nodeId,
                               uint32_t oldProtoId,
                               uint32_t newProtoId,
                               const QString& title)
        {
            if (!mw || nodeId == 0 || oldProtoId == 0 || newProtoId == 0 || oldProtoId == newProtoId)
                return;
            // push() 内部会执行一次 redoFn，此处直接登记切换闭包
            mw->undoStack().push(
                title,
                [mw, nodeId, newProtoId] {
                    mw->assemblyDocument().setNodePrototypeId(nodeId, newProtoId);
                    mw->refreshAssemblyTree();
                    mw->refreshPrototypeTable();
                    mw->refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [mw, nodeId, oldProtoId] {
                    mw->assemblyDocument().setNodePrototypeId(nodeId, oldProtoId);
                    mw->refreshAssemblyTree();
                    mw->refreshPrototypeTable();
                    mw->refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
        }

        void pushVisibilityToggleForNewNodesUndo(MxMainWindow* mw,
                                                 const std::vector<uint32_t>& createdNodeIds,
                                                 const QString& title)
        {
            if (!mw || createdNodeIds.empty())
                return;
            mw->undoStack().push(
                title,
                [mw, createdNodeIds] {
                    for (uint32_t nid : createdNodeIds)
                    {
                        if (auto* n = mw->assemblyDocument().mutableNode(nid))
                            n->visible = true;
                    }
                    mw->assemblyDocument().bumpRevision();
                    mw->refreshAssemblyTree();
                    mw->refreshPrototypeTable();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [mw, createdNodeIds] {
                    for (uint32_t nid : createdNodeIds)
                    {
                        if (auto* n = mw->assemblyDocument().mutableNode(nid))
                            n->visible = false;
                    }
                    mw->assemblyDocument().bumpRevision();
                    mw->refreshAssemblyTree();
                    mw->refreshPrototypeTable();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
        }

        std::vector<MxGeo::SmartPickHit> initialFilteredSelection(MxMainWindow* mw, MxRender::PickFilterMode mode)
        {
            std::vector<MxGeo::SmartPickHit> out;
            if (!mw)
                return out;
            for (const auto& h : mw->sceneSelection().selectedHits)
            {
                if (!h.isValid())
                    continue;
                if (mode == MxRender::PickFilterMode::FaceOnly && h.topoKind == MxGeo::TopoKind::Face)
                    out.push_back(h);
                else if (mode == MxRender::PickFilterMode::EdgeOnly && h.topoKind == MxGeo::TopoKind::Edge)
                    out.push_back(h);
                else if (mode == MxRender::PickFilterMode::PartOnly)
                {
                    MxGeo::SmartPickHit ph = h;
                    ph.topoKind = MxGeo::TopoKind::Part;
                    ph.subShapeIndex = 1;
                    out.push_back(ph);
                }
            }
            return out;
        }
    } // namespace

    MxActionPanelFrame* openFeatureModelingPanel(MxMainWindow* mainWin,
                                                 ModelingCommandKind kind)
    {
        if (!mainWin)
            return nullptr;

        switch (kind)
        {
        case ModelingCommandKind::DatumPlane:
        case ModelingCommandKind::DatumAxis:
        case ModelingCommandKind::DatumCsys:
        case ModelingCommandKind::SweptSection:
        case ModelingCommandKind::BoundedPatch:
        case ModelingCommandKind::BridgeSurface:
        case ModelingCommandKind::ExtendSheet:
        case ModelingCommandKind::TrimBodyOrSheet:
        case ModelingCommandKind::VarRadiusBlend:
        case ModelingCommandKind::FaceBlend:
        case ModelingCommandKind::RibFeature:
        case ModelingCommandKind::ThreadFeature:
        case ModelingCommandKind::AssemblyMate:
            return openAdvancedCadModelingPanel(mainWin, kind);
        default:
            break;
        }

        // 先同步终结上一活动面板（确保任何临时半透明透视、拾取会话与预览缓冲在读取新状态前完整复原）
        mainWin->unEditInfoWindow();

        auto& doc = mainWin->assemblyDocument();
        auto& sel = mainWin->sceneSelection();
        sel.featurePreview.clear();
        auto seeThroughGuard = std::make_shared<TempPartSeeThroughGuard>(mainWin);

        auto clearPreviewAndPick = [mainWin, seeThroughGuard] {
            seeThroughGuard->restoreAll();
            MxPickTargetHub::instance().clearActiveReceiver();
            mainWin->sceneSelection().featurePreview.clear();
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        auto finishUiRefresh = [mainWin, seeThroughGuard](const QString& logMsg) {
            seeThroughGuard->restoreAll();
            mainWin->sceneSelection().featurePreview.clear();
            mainWin->refreshAssemblyTree();
            mainWin->refreshPrototypeTable();
            mainWin->refreshPropertyAndSemanticPanels();
            if (!logMsg.isEmpty())
                mainWin->appendLog(logMsg);
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        // =====================================================================
        // A. 拉伸特征 (Extrude: 支持草图截面或直接拾取模型任意表面 + 拔模 + 薄壁 + 内嵌布尔)
        // =====================================================================
        if (kind == ModelingCommandKind::Extrude)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("拉伸特征"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* secProfile = new MechMainWindow::FoldSection(QStringLiteral("截面与方向"), panel);
            auto* srcCombo = new QComboBox(secProfile);
            srcCombo->addItem(QStringLiteral("模型表面 / 区域直接拉伸"), 0);
            srcCombo->addItem(QStringLiteral("二维草图闭合轮廓"),       1);

            auto* sketchPickCombo = new QComboBox(secProfile);
            const int sk2dCount = populateSketchSelectorCombo(sketchPickCombo, mainWin, false);
            if ((mainWin->activeSketch() && !mainWin->activeSketch()->is3DSketch()) ||
                (sk2dCount > 0 && initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly).empty()))
            {
                srcCombo->setCurrentIndex(1);
            }

            auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, secProfile);
            facePick->bindSceneSelection(&sel);
            facePick->setPromptText(QStringLiteral("点击视口拾取拉伸基准表面"));
            facePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);

            auto* dirPick = new MxDirectionPickerWidget(QStringLiteral("拉伸方向"), false, QString(), QString(), secProfile);
            if (srcCombo->currentData().toInt() == 1)
            {
                if (auto* sk = resolvePickedSketch(mainWin, sketchPickCombo, false))
                    dirPick->setDirection(sk->sketchPlane().normal, true);
            }
            else if (!facePick->hits().empty() && facePick->hits().front().hasAnalyticInference)
            {
                dirPick->setDirection(facePick->hits().front().worldFeature.axis, true);
            }

            secProfile->addRow(QStringLiteral("截面来源:"), srcCombo);
            secProfile->addRow(QStringLiteral("选择草图:"), sketchPickCombo);
            secProfile->addRow(QStringLiteral("截面表面:"), facePick);
            secProfile->addRow(dirPick);
            panel->addSection(secProfile);

            auto* secLimit = new MechMainWindow::FoldSection(QStringLiteral("限制尺寸"), panel);
            auto* limitModeCombo = new QComboBox(secLimit);
            limitModeCombo->addItem(QStringLiteral("给定深度值"), 0);
            limitModeCombo->addItem(QStringLiteral("对称拉伸值"), 1);
            limitModeCombo->addItem(QStringLiteral("贯通全部"),   2);

            auto* startEdit = new mCalcLineEdit(QStringLiteral("0"), secLimit);
            startEdit->setUnit(QStringLiteral("mm"));
            auto* depthEdit = new mCalcLineEdit(QStringLiteral("24"), secLimit);
            depthEdit->setUnit(QStringLiteral("mm"));

            secLimit->addRow(QStringLiteral("终止方式:"), limitModeCombo);
            secLimit->addRow(QStringLiteral("起始距离:"), startEdit);
            secLimit->addRow(QStringLiteral("终止距离:"), depthEdit);
            panel->addSection(secLimit);

            auto* secDraft = new MechMainWindow::FoldSection(QStringLiteral("拔模与偏置"), panel, QColor(), false);
            auto* draftEdit = new mCalcLineEdit(QStringLiteral("0"), secDraft);
            draftEdit->setUnit(QStringLiteral("°"));
            auto* wallEdit  = new mCalcLineEdit(QStringLiteral("0"), secDraft);
            wallEdit->setUnit(QStringLiteral("mm"));
            secDraft->addRow(QStringLiteral("侧面拔模角:"), draftEdit);
            secDraft->addRow(QStringLiteral("薄壁厚度:"),   wallEdit);
            panel->addSection(secDraft);

            auto* secBool = new MechMainWindow::FoldSection(QStringLiteral("布尔运算"), panel);
            auto* boolCombo = makeBoolModeCombo(MxGeo::FeatureBoolMode::CreateNew, secBool, true, !facePick->hits().empty());
            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secBool);
            targetPick->setPromptText(QStringLiteral("点击视口拾取布尔目标体，留空则新建"));
            if (!facePick->hits().empty())
                targetPick->setHits(facePick->hits(), &doc, false);

            auto* nameEdit = new QLineEdit(QStringLiteral("拉伸实体"), secBool);
            secBool->addRow(QStringLiteral("布尔模式:"), boolCombo);
            secBool->addRow(QStringLiteral("目标部件:"), targetPick);
            secBool->addRow(QStringLiteral("特征名称:"), nameEdit);
            panel->addSection(secBool);

            auto buildCurrentSpec = [=](MxGeo::ExtrudeFeatureSpec& outSpec, QVector3D& outArrowOrigin) -> bool {
                outSpec = MxGeo::ExtrudeFeatureSpec{};
                outSpec.directionWorld = dirPick->direction();
                outSpec.startOffsetMm  = startEdit->value();
                outSpec.endDepthMm     = depthEdit->value();
                const int lm = limitModeCombo->currentData().toInt();
                outSpec.symmetric      = (lm == 1);
                outSpec.throughAll     = (lm == 2);
                outSpec.draftAngleDeg  = draftEdit->value();
                outSpec.thinWallMm     = wallEdit->value();
                outSpec.targetNodeId   = targetPick->primaryNodeId();
                outSpec.featureName    = nameEdit->text().trimmed().isEmpty() ? QStringLiteral("拉伸特征") : nameEdit->text().trimmed();

                if (srcCombo->currentData().toInt() == 1)
                {
                    if (auto* sk = resolvePickedSketch(mainWin, sketchPickCombo, false))
                    {
                        QString skErr;
                        outSpec.sectionWorldShape = sk->buildPlanarProfileFace(skErr);
                        outArrowOrigin = sk->sketchPlane().origin;
                    }
                }
                else if (!facePick->hits().empty())
                {
                    const auto& h = facePick->hits().front();
                    outSpec.sectionWorldShape = mainWin->assemblyDocument().extractSubShapeInWorld(
                        h.instanceNodeId, MxGeo::TopoKind::Face, h.subShapeIndex, 0.0f);
                    outArrowOrigin = h.hasAnalyticInference ? h.worldFeature.origin : h.worldHitPoint;
                    if (outSpec.targetNodeId == 0)
                        outSpec.targetNodeId = h.instanceNodeId;
                }
                outSpec.boolMode = resolveEffectiveBoolMode(
                    boolCombo, outSpec.targetNodeId, (!outSpec.symmetric && outSpec.endDepthMm < -1e-4));
                return !outSpec.sectionWorldShape.IsNull();
            };

            auto refreshPreview = std::make_shared<std::function<void()>>();
            *refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                MxGeo::ExtrudeFeatureSpec spec;
                QVector3D arrowOrig;
                if (!buildCurrentSpec(spec, arrowOrig))
                {
                    MxRender::MxBgfxContext::instance().requestFrame();
                    return;
                }
                QString err;
                const TopoDS_Shape sh = mainWin->assemblyDocument().buildExtrudeToolShape(spec, err);
                if (!sh.IsNull())
                {
                    MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                        sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.45);
                    s.featurePreview.active = !s.featurePreview.solidTris.empty();
                    s.featurePreview.booleanPreviewStyle = previewStyleForBoolMode(spec.boolMode);
                    s.featurePreview.showDirectionArrow = true;
                    s.featurePreview.arrowOrigin = arrowOrig;
                    s.featurePreview.arrowPositiveAxis = spec.directionWorld;
                    s.featurePreview.arrowBaseValueMm = spec.endDepthMm;
                    s.featurePreview.arrowDirection = (spec.endDepthMm >= 0.0) ? spec.directionWorld : -spec.directionWorld;
                    s.featurePreview.arrowLengthMm = float(std::clamp(std::abs(spec.endDepthMm), 18.0, 95.0));
                    s.featurePreview.handleLabel = QStringLiteral("距离: %1 mm").arg(spec.endDepthMm, 0, 'f', 1);
                    s.featurePreview.onArrowDragged = [=](double newVal, bool) {
                        if (std::abs(newVal) < 0.5)
                            newVal = (newVal >= 0.0) ? 0.5 : -0.5;
                        depthEdit->setValue(newVal);
                        (*refreshPreview)();
                    };
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            auto syncExtrudeSourceVisibility = [=] {
                const bool useSketch = (srcCombo->currentData().toInt() == 1);
                secProfile->setRowVisible(sketchPickCombo, useSketch);
                secProfile->setRowVisible(facePick, !useSketch);
                if (useSketch)
                {
                    if (auto* sk = resolvePickedSketch(mainWin, sketchPickCombo, false))
                        dirPick->setDirection(sk->sketchPlane().normal, true);
                }
            };

            QObject::connect(facePick, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                if (!facePick->hits().empty())
                {
                    const auto& h = facePick->hits().front();
                    if (h.hasAnalyticInference && h.worldFeature.axis.lengthSquared() > 1e-6f)
                        dirPick->setDirection(h.worldFeature.axis, true);
                    if (targetPick->hits().empty())
                        targetPick->setHits({h}, &mainWin->assemblyDocument(), false);
                    if (boolCombo->currentData().toInt() == int(MxGeo::FeatureBoolMode::CreateNew))
                    {
                        const int autoIdx = boolCombo->findData(kBoolModeAutoInfer);
                        if (autoIdx >= 0)
                            boolCombo->setCurrentIndex(autoIdx);
                    }
                }
                (*refreshPreview)();
            });
            QObject::connect(srcCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                syncExtrudeSourceVisibility();
                if (srcCombo->currentData().toInt() == 0)
                    facePick->activatePick();
                else
                    MxPickTargetHub::instance().deactivateReceiver(facePick);
                (*refreshPreview)();
            });
            QObject::connect(sketchPickCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                if (auto* sk = resolvePickedSketch(mainWin, sketchPickCombo, false))
                    dirPick->setDirection(sk->sketchPlane().normal, true);
                (*refreshPreview)();
            });
            QObject::connect(limitModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                const int lm = limitModeCombo->currentData().toInt();
                secLimit->setRowEnabled(startEdit, lm == 0);
                secLimit->setRowEnabled(depthEdit, lm != 2);
                (*refreshPreview)();
            });
            QObject::connect(dirPick,    &MxDirectionPickerWidget::directionChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(targetPick, &MxTopoPickRowWidget::hitsChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(boolCombo,  qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { (*refreshPreview)(); });
            bindLiveCalcEdits(panel, {startEdit, depthEdit, draftEdit, wallEdit}, [=] { (*refreshPreview)(); });

            syncExtrudeSourceVisibility();
            if (srcCombo->currentData().toInt() == 0)
                facePick->activatePick();
            (*refreshPreview)();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                MxGeo::ExtrudeFeatureSpec spec;
                QVector3D arrowOrig;
                if (!buildCurrentSpec(spec, arrowOrig))
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        mainWin, QStringLiteral("拉伸特征"), QStringLiteral("请先拾取一个有效的拉伸表面或选择含闭合轮廓的二维草图。"));
                    return false;
                }
                const uint32_t oldProto = (spec.targetNodeId != 0 && mainWin->assemblyDocument().node(spec.targetNodeId))
                    ? mainWin->assemblyDocument().node(spec.targetNodeId)->protoId : 0u;
                QString err;
                uint32_t affectedNode = 0;
                const uint32_t newProto = mainWin->assemblyDocument().applyExtrudeFeature(spec, err, &affectedNode);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("拉伸特征"), err);
                    return false;
                }
                if (spec.boolMode == MxGeo::FeatureBoolMode::CreateNew && affectedNode != 0)
                    pushVisibilityToggleForNewNodesUndo(mainWin, {affectedNode}, QStringLiteral("创建拉伸特征"));
                else if (affectedNode != 0 && oldProto != 0)
                    pushProtoSwapUndo(mainWin, affectedNode, oldProto, newProto, QStringLiteral("布尔拉伸特征"));

                if (affectedNode != 0)
                {
                    MxGeo::PartFeatureRecord rec;
                    rec.targetNodeId = affectedNode;
                    rec.kind = MxGeo::FeatureRecordKind::Extrude;
                    rec.name = spec.featureName;
                    rec.preFeatureProtoId = (spec.boolMode == MxGeo::FeatureBoolMode::CreateNew) ? 0u : oldProto;
                    rec.resultProtoId = newProto;
                    rec.p1 = spec.endDepthMm;
                    rec.p2 = spec.startOffsetMm;
                    rec.p3 = spec.draftAngleDeg;
                    rec.p4 = spec.thinWallMm;
                    rec.modeA = static_cast<int>(spec.boolMode);
                    rec.flagA = spec.symmetric;
                    rec.flagB = spec.throughAll;
                    rec.vecDir = spec.directionWorld;
                    rec.sketchIndex = (srcCombo->currentData().toInt() == 1) ? sketchPickCombo->currentData().toInt() : -1;
                    rec.cachedSectionOrCurve = spec.sectionWorldShape;
                    mainWin->assemblyDocument().recordPartFeature(std::move(rec));
                }

                if (!isOk && srcCombo->currentData().toInt() == 0)
                {
                    facePick->clearHits(false);
                    facePick->activatePick();
                }
                finishUiRefresh(QStringLiteral("[几何特征] 已完成拉伸：%1 · 深度 %2 mm")
                    .arg(spec.featureName).arg(spec.endDepthMm));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // B. 旋转特征 (Revolve: 任意面/草图 + 轴点/轴向智能吸附 + 内嵌布尔 + 实时预览)
        // =====================================================================
        if (kind == ModelingCommandKind::Revolve)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("旋转特征"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* secProf = new MechMainWindow::FoldSection(QStringLiteral("旋转截面"), panel);
            auto* srcCombo = new QComboBox(secProf);
            srcCombo->addItem(QStringLiteral("拾取模型平面"), 0);
            srcCombo->addItem(QStringLiteral("二维草图轮廓"), 1);

            auto* sketchPickCombo = new QComboBox(secProf);
            const int sk2dCount = populateSketchSelectorCombo(sketchPickCombo, mainWin, false);
            if ((mainWin->activeSketch() && !mainWin->activeSketch()->is3DSketch()) ||
                (sk2dCount > 0 && initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly).empty()))
            {
                srcCombo->setCurrentIndex(1);
            }

            auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, secProf);
            facePick->bindSceneSelection(&sel);
            facePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);
            secProf->addRow(QStringLiteral("截面来源:"), srcCombo);
            secProf->addRow(QStringLiteral("选择草图:"), sketchPickCombo);
            secProf->addRow(QStringLiteral("截面表面:"), facePick);
            panel->addSection(secProf);

            auto* secAxis = new MechMainWindow::FoldSection(QStringLiteral("旋转轴与角度"), panel);
            auto* axisOriginPick = new MxPointPickerWidget(QStringLiteral("轴上基准点 · mm"), QStringLiteral("模型拾取"), secAxis);
            auto* axisDirPick    = new MxDirectionPickerWidget(QStringLiteral("旋转轴方向"), false, QString(), QString(), secAxis);
            axisDirPick->setDirection(QVector3D(0.0f, 1.0f, 0.0f), true);

            auto syncAxisFromSketchConstruction = [=] {
                if (srcCombo->currentData().toInt() != 1)
                    return;
                auto* sk = resolvePickedSketch(mainWin, sketchPickCombo, false);
                if (!sk)
                    return;
                for (const auto& e : sk->solver().entities())
                {
                    if (e.kind == MxGcs::SketchEntityKind::Line2D && e.isConstruction && e.subEntities.size() >= 2)
                    {
                        const QVector2D pA = sk->solver().getPoint2D(e.subEntities[0]);
                        const QVector2D pB = sk->solver().getPoint2D(e.subEntities[1]);
                        const QVector3D wA = sk->sketchPlane().toWorld(pA);
                        const QVector3D wB = sk->sketchPlane().toWorld(pB);
                        const QVector3D dir = wB - wA;
                        if (dir.lengthSquared() > 1e-6f)
                        {
                            axisOriginPick->setCoordinate(wA, false);
                            axisDirPick->setDirection(dir.normalized(), true);
                            return;
                        }
                    }
                }
                axisOriginPick->setCoordinate(sk->sketchPlane().origin, false);
                axisDirPick->setDirection(sk->sketchPlane().yAxis, true);
            };
            syncAxisFromSketchConstruction();

            auto* startAngEdit = new mCalcLineEdit(QStringLiteral("0"), secAxis);
            startAngEdit->setUnit(QStringLiteral("°"));
            auto* sweepAngEdit = new mCalcLineEdit(QStringLiteral("360"), secAxis);
            sweepAngEdit->setUnit(QStringLiteral("°"));

            secAxis->addRow(axisOriginPick);
            secAxis->addRow(axisDirPick);
            secAxis->addRow(QStringLiteral("起始角度:"), startAngEdit);
            secAxis->addRow(QStringLiteral("旋转角度:"), sweepAngEdit);
            panel->addSection(secAxis);

            auto* secBool = new MechMainWindow::FoldSection(QStringLiteral("布尔运算"), panel);
            auto* boolCombo = makeBoolModeCombo(MxGeo::FeatureBoolMode::CreateNew, secBool, true, false);
            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secBool);
            secBool->addRow(QStringLiteral("布尔模式:"), boolCombo);
            secBool->addRow(QStringLiteral("目标部件:"), targetPick);
            panel->addSection(secBool);

            auto buildRevSpec = [=](MxGeo::RevolveFeatureSpec& outSpec) -> bool {
                outSpec = MxGeo::RevolveFeatureSpec{};
                outSpec.axisOriginWorld = axisOriginPick->coordinate();
                outSpec.axisDirWorld    = axisDirPick->direction();
                outSpec.startAngleDeg   = startAngEdit->value();
                outSpec.sweepAngleDeg   = sweepAngEdit->value();
                outSpec.targetNodeId    = targetPick->primaryNodeId();
                if (srcCombo->currentData().toInt() == 1)
                {
                    if (auto* sk = resolvePickedSketch(mainWin, sketchPickCombo, false))
                    {
                        QString skErr;
                        outSpec.sectionWorldShape = sk->buildPlanarProfileFace(skErr);
                    }
                }
                else if (!facePick->hits().empty())
                {
                    const auto& h = facePick->hits().front();
                    outSpec.sectionWorldShape = mainWin->assemblyDocument().extractSubShapeInWorld(
                        h.instanceNodeId, MxGeo::TopoKind::Face, h.subShapeIndex, 0.0f);
                    if (outSpec.targetNodeId == 0)
                        outSpec.targetNodeId = h.instanceNodeId;
                }
                outSpec.boolMode = resolveEffectiveBoolMode(boolCombo, outSpec.targetNodeId, false);
                return !outSpec.sectionWorldShape.IsNull();
            };

            auto refreshPreview = std::make_shared<std::function<void()>>();
            *refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                MxGeo::RevolveFeatureSpec spec;
                if (buildRevSpec(spec))
                {
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildRevolveToolShape(spec, err);
                    if (!sh.IsNull())
                    {
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.55);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        s.featurePreview.booleanPreviewStyle = previewStyleForBoolMode(spec.boolMode);
                        s.featurePreview.showDirectionArrow = true;
                        s.featurePreview.arrowOrigin = spec.axisOriginWorld;
                        s.featurePreview.arrowDirection = spec.axisDirWorld;
                        s.featurePreview.arrowPositiveAxis = spec.axisDirWorld;
                        s.featurePreview.arrowBaseValueMm = spec.sweepAngleDeg;
                        s.featurePreview.arrowLengthMm = 45.0f;
                        s.featurePreview.handleLabel = QStringLiteral("角度: %1°").arg(spec.sweepAngleDeg, 0, 'f', 1);
                        s.featurePreview.onArrowDragged = [=](double newVal, bool) {
                            sweepAngEdit->setValue(std::clamp(std::abs(newVal), 1.0, 360.0));
                            (*refreshPreview)();
                        };
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            auto syncRevSourceRows = [=] {
                const bool useSk = (srcCombo->currentData().toInt() == 1);
                secProf->setRowVisible(sketchPickCombo, useSk);
                secProf->setRowVisible(facePick, !useSk);
                if (useSk)
                {
                    syncAxisFromSketchConstruction();
                    axisOriginPick->activatePick();
                }
                else
                {
                    facePick->activatePick();
                }
            };

            QObject::connect(axisOriginPick, &MxPointPickerWidget::pointPicked, panel,
                             [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
                if (hit.hasAnalyticInference && hit.worldFeature.hasInferredAxis())
                    axisDirPick->setDirection(hit.worldFeature.axis, true);
                (*refreshPreview)();
            });
            QObject::connect(srcCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                syncRevSourceRows();
                (*refreshPreview)();
            });
            QObject::connect(sketchPickCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                syncAxisFromSketchConstruction();
                (*refreshPreview)();
            });
            QObject::connect(facePick, &MxTopoPickRowWidget::hitsChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(targetPick, &MxTopoPickRowWidget::hitsChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(axisOriginPick, &MxPointPickerWidget::coordinateChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(axisDirPick,    &MxDirectionPickerWidget::directionChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(boolCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { (*refreshPreview)(); });
            bindLiveCalcEdits(panel, {startAngEdit, sweepAngEdit}, [=] { (*refreshPreview)(); });
            syncRevSourceRows();
            (*refreshPreview)();

            panel->setCommitCallbacks([=](bool) -> bool {
                MxGeo::RevolveFeatureSpec spec;
                if (!buildRevSpec(spec))
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        mainWin, QStringLiteral("旋转特征"), QStringLiteral("请先拾取有效的旋转截面。"));
                    return false;
                }
                const uint32_t oldProto = (spec.targetNodeId != 0 && mainWin->assemblyDocument().node(spec.targetNodeId))
                    ? mainWin->assemblyDocument().node(spec.targetNodeId)->protoId : 0u;
                QString err;
                uint32_t affected = 0;
                const uint32_t newProto = mainWin->assemblyDocument().applyRevolveFeature(spec, err, &affected);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("旋转特征"), err);
                    return false;
                }
                if (spec.boolMode == MxGeo::FeatureBoolMode::CreateNew && affected != 0)
                    pushVisibilityToggleForNewNodesUndo(mainWin, {affected}, QStringLiteral("创建旋转特征"));
                else if (affected != 0 && oldProto != 0)
                    pushProtoSwapUndo(mainWin, affected, oldProto, newProto, QStringLiteral("布尔旋转特征"));

                if (affected != 0)
                {
                    MxGeo::PartFeatureRecord rec;
                    rec.targetNodeId = affected;
                    rec.kind = MxGeo::FeatureRecordKind::Revolve;
                    rec.name = spec.featureName;
                    rec.preFeatureProtoId = (spec.boolMode == MxGeo::FeatureBoolMode::CreateNew) ? 0u : oldProto;
                    rec.resultProtoId = newProto;
                    rec.p1 = spec.sweepAngleDeg;
                    rec.p2 = spec.startAngleDeg;
                    rec.modeA = static_cast<int>(spec.boolMode);
                    rec.vecOrigin = spec.axisOriginWorld;
                    rec.vecDir = spec.axisDirWorld;
                    rec.sketchIndex = (srcCombo->currentData().toInt() == 1) ? sketchPickCombo->currentData().toInt() : -1;
                    rec.cachedSectionOrCurve = spec.sectionWorldShape;
                    mainWin->assemblyDocument().recordPartFeature(std::move(rec));
                }
                finishUiRefresh(QStringLiteral("[几何特征] 已生成旋转特征 · 角度 %1°").arg(spec.sweepAngleDeg));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // C. 工程孔特征 (Hole: 简单孔 / 沉头孔 / 埋头孔 + 118° 钻尖 + 珊瑚红半透明实时切除预览)
        // =====================================================================
        if (kind == ModelingCommandKind::Hole)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("孔特征"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* secPos = new MechMainWindow::FoldSection(QStringLiteral("类型与孔位"), panel);
            auto* formCombo = new QComboBox(secPos);
            formCombo->addItem(QStringLiteral("简单直孔"), int(MxGeo::HoleFormKind::Simple));
            formCombo->addItem(QStringLiteral("沉头孔"),   int(MxGeo::HoleFormKind::Counterbored));
            formCombo->addItem(QStringLiteral("埋头锥孔"), int(MxGeo::HoleFormKind::Countersunk));

            auto* stdPresetCombo = new QComboBox(secPos);
            stdPresetCombo->addItem(QStringLiteral("自定义规格"),  0.0);
            stdPresetCombo->addItem(QStringLiteral("M6 螺栓通孔 · Ø6.6 / 沉头 Ø11×6.4"), 6.6);
            stdPresetCombo->addItem(QStringLiteral("M8 螺栓通孔 · Ø9.0 / 沉头 Ø15×8.6"), 9.0);
            stdPresetCombo->addItem(QStringLiteral("M10 螺栓通孔 · Ø11.0 / 沉头 Ø18×10.6"), 11.0);
            stdPresetCombo->addItem(QStringLiteral("M12 螺栓通孔 · Ø13.5 / 沉头 Ø20×12.6"), 13.5);

            auto* posPick = new MxPointPickerWidget(QStringLiteral("孔口中心点 · mm"), QStringLiteral("拾取打孔表面"), secPos);
            posPick->setSnapCenterDefault(false);
            auto* dirPick = new MxDirectionPickerWidget(QStringLiteral("钻入方向"), false, QString(), QString(), secPos);
            dirPick->setDirection(QVector3D(0.0f, 0.0f, -1.0f), true);

            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secPos);
            targetPick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::PartOnly), &doc, false);

            // 若当前已拾取了某个表面，自动带入孔口点与反向内法线
            for (const auto& h : sel.selectedHits)
            {
                if (h.isValid() && h.topoKind == MxGeo::TopoKind::Face)
                {
                    posPick->setCoordinate(h.worldHitPoint, false);
                    if (h.hasAnalyticInference && h.worldFeature.axis.lengthSquared() > 1e-6f)
                        dirPick->setDirection(-h.worldFeature.axis, true);
                    break;
                }
            }

            secPos->addRow(QStringLiteral("孔成形:"),   formCombo);
            secPos->addRow(QStringLiteral("标准规格:"), stdPresetCombo);
            secPos->addRow(posPick);
            secPos->addRow(dirPick);
            secPos->addRow(QStringLiteral("目标实体:"), targetPick);
            panel->addSection(secPos);

            auto* secDim = new MechMainWindow::FoldSection(QStringLiteral("孔径与成形尺寸"), panel);
            auto* diaEdit      = new mCalcLineEdit(QStringLiteral("10"), secDim);   diaEdit->setUnit(QStringLiteral("mm"));
            auto* cboreDiaEdit = new mCalcLineEdit(QStringLiteral("18"), secDim);   cboreDiaEdit->setUnit(QStringLiteral("mm"));
            auto* cboreDepEdit = new mCalcLineEdit(QStringLiteral("6"),  secDim);   cboreDepEdit->setUnit(QStringLiteral("mm"));
            auto* csinkDiaEdit = new mCalcLineEdit(QStringLiteral("18"), secDim);   csinkDiaEdit->setUnit(QStringLiteral("mm"));
            auto* csinkAngEdit = new mCalcLineEdit(QStringLiteral("90"), secDim);   csinkAngEdit->setUnit(QStringLiteral("°"));

            auto* depthLimitCombo = new QComboBox(secDim);
            depthLimitCombo->addItem(QStringLiteral("给定盲孔深度"), 0);
            depthLimitCombo->addItem(QStringLiteral("贯通实体"),     1);
            auto* depthEdit  = new mCalcLineEdit(QStringLiteral("24"),  secDim);    depthEdit->setUnit(QStringLiteral("mm"));
            auto* tipAngEdit = new mCalcLineEdit(QStringLiteral("118"), secDim);    tipAngEdit->setUnit(QStringLiteral("°"));

            secDim->addRow(QStringLiteral("主孔直径:"), diaEdit);
            secDim->addRow(QStringLiteral("沉头直径:"), cboreDiaEdit);
            secDim->addRow(QStringLiteral("沉头深度:"), cboreDepEdit);
            secDim->addRow(QStringLiteral("埋头直径:"), csinkDiaEdit);
            secDim->addRow(QStringLiteral("埋头锥角:"), csinkAngEdit);
            secDim->addRow(QStringLiteral("深度限制:"), depthLimitCombo);
            secDim->addRow(QStringLiteral("主孔深度:"), depthEdit);
            secDim->addRow(QStringLiteral("钻尖顶角:"), tipAngEdit);
            panel->addSection(secDim);

            auto syncHoleFormRows = [=] {
                const auto f = static_cast<MxGeo::HoleFormKind>(formCombo->currentData().toInt());
                secDim->setRowVisible(cboreDiaEdit, f == MxGeo::HoleFormKind::Counterbored);
                secDim->setRowVisible(cboreDepEdit, f == MxGeo::HoleFormKind::Counterbored);
                secDim->setRowVisible(csinkDiaEdit, f == MxGeo::HoleFormKind::Countersunk);
                secDim->setRowVisible(csinkAngEdit, f == MxGeo::HoleFormKind::Countersunk);
                const bool blind = (depthLimitCombo->currentData().toInt() == 0);
                secDim->setRowEnabled(depthEdit,  blind);
                secDim->setRowEnabled(tipAngEdit, blind);
            };

            auto buildHoleSpec = [=]() -> MxGeo::HoleFeatureSpec {
                MxGeo::HoleFeatureSpec sp;
                sp.form            = static_cast<MxGeo::HoleFormKind>(formCombo->currentData().toInt());
                sp.positionWorld   = posPick->coordinate();
                sp.drillDirWorld   = dirPick->direction();
                sp.diameterMm      = diaEdit->value();
                sp.cboreDiameterMm = cboreDiaEdit->value();
                sp.cboreDepthMm    = cboreDepEdit->value();
                sp.csinkDiameterMm = csinkDiaEdit->value();
                sp.csinkAngleDeg   = csinkAngEdit->value();
                sp.throughAll      = (depthLimitCombo->currentData().toInt() == 1);
                sp.depthMm         = depthEdit->value();
                sp.tipAngleDeg     = tipAngEdit->value();
                sp.targetNodeId    = targetPick->primaryNodeId();
                return sp;
            };

            auto refreshPreview = std::make_shared<std::function<void()>>();
            *refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                const MxGeo::HoleFeatureSpec sp = buildHoleSpec();
                QString err;
                const TopoDS_Shape sh = mainWin->assemblyDocument().buildHoleToolShape(sp, err);
                if (!sh.IsNull())
                {
                    MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                        sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.35);
                    s.featurePreview.active = !s.featurePreview.solidTris.empty();
                    s.featurePreview.booleanPreviewStyle = 1; // 珊瑚红切除预览
                    s.featurePreview.showDirectionArrow = true;
                    s.featurePreview.arrowOrigin = sp.positionWorld;
                    s.featurePreview.arrowDirection = sp.drillDirWorld;
                    s.featurePreview.arrowPositiveAxis = sp.drillDirWorld;
                    s.featurePreview.arrowBaseValueMm = sp.depthMm;
                    s.featurePreview.arrowLengthMm = float(std::clamp(sp.depthMm, 16.0, 72.0));
                    s.featurePreview.handleLabel = sp.throughAll
                        ? QString::fromUtf8("贯通 \xC3\x98%1 mm").arg(sp.diameterMm, 0, 'f', 1)
                        : QString::fromUtf8("\xC3\x98%1 × 深 %2 mm").arg(sp.diameterMm, 0, 'f', 1).arg(sp.depthMm, 0, 'f', 1);
                    if (!sp.throughAll)
                    {
                        s.featurePreview.onArrowDragged = [=](double newVal, bool) {
                            depthEdit->setValue(std::max(1.0, std::abs(newVal)));
                            (*refreshPreview)();
                        };
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(posPick, &MxPointPickerWidget::pointPicked, panel,
                             [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
                if (hit.hasAnalyticInference && hit.worldFeature.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane)
                    dirPick->setDirection(-hit.worldFeature.axis, true);
                MxGeo::SmartPickHit ph = hit;
                ph.topoKind = MxGeo::TopoKind::Part;
                ph.subShapeIndex = 1;
                targetPick->setHits({ph}, &mainWin->assemblyDocument(), false);
                (*refreshPreview)();
            });
            QObject::connect(stdPresetCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
                if (idx == 1) { diaEdit->setValue(6.6);  cboreDiaEdit->setValue(11.0); cboreDepEdit->setValue(6.4);  csinkDiaEdit->setValue(13.4); }
                if (idx == 2) { diaEdit->setValue(9.0);  cboreDiaEdit->setValue(15.0); cboreDepEdit->setValue(8.6);  csinkDiaEdit->setValue(17.2); }
                if (idx == 3) { diaEdit->setValue(11.0); cboreDiaEdit->setValue(18.0); cboreDepEdit->setValue(10.6); csinkDiaEdit->setValue(21.5); }
                if (idx == 4) { diaEdit->setValue(13.5); cboreDiaEdit->setValue(20.0); cboreDepEdit->setValue(12.6); csinkDiaEdit->setValue(25.2); }
                (*refreshPreview)();
            });
            QObject::connect(formCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                syncHoleFormRows();
                (*refreshPreview)();
            });
            QObject::connect(depthLimitCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                syncHoleFormRows();
                (*refreshPreview)();
            });
            QObject::connect(posPick, &MxPointPickerWidget::coordinateChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(dirPick, &MxDirectionPickerWidget::directionChanged, panel, [=] { (*refreshPreview)(); });
            bindLiveCalcEdits(panel, {diaEdit, cboreDiaEdit, cboreDepEdit, csinkDiaEdit, csinkAngEdit, depthEdit, tipAngEdit},
                              [=] { (*refreshPreview)(); });

            syncHoleFormRows();
            posPick->activatePick();
            (*refreshPreview)();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                const MxGeo::HoleFeatureSpec sp = buildHoleSpec();
                if (sp.targetNodeId == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        mainWin, QStringLiteral("孔特征"), QStringLiteral("请先点击三维视口中目标零件的打孔表面。"));
                    return false;
                }
                const uint32_t oldProto = mainWin->assemblyDocument().node(sp.targetNodeId)
                    ? mainWin->assemblyDocument().node(sp.targetNodeId)->protoId : 0u;
                std::vector<MxGeo::PersistentTopoRef> holeFaceRefs;
                const auto& posHit = posPick->lastPickedHit();
                if (posHit.isValid() && posHit.instanceNodeId == sp.targetNodeId && posHit.topoKind == MxGeo::TopoKind::Face)
                    holeFaceRefs = mainWin->assemblyDocument().capturePersistentTopoRefs(sp.targetNodeId, MxGeo::TopoKind::Face, {posHit.subShapeIndex});

                QString err;
                uint32_t affected = 0;
                const uint32_t newProto = mainWin->assemblyDocument().applyHoleFeature(sp, err, &affected);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("孔特征"), err);
                    return false;
                }
                MxGeo::PartFeatureRecord rec;
                rec.targetNodeId = sp.targetNodeId;
                rec.kind = MxGeo::FeatureRecordKind::Hole;
                rec.name = QStringLiteral("孔特征 Ø%1").arg(sp.diameterMm, 0, 'g', 4);
                rec.preFeatureProtoId = oldProto;
                rec.resultProtoId = newProto;
                rec.p1 = sp.diameterMm;
                rec.p2 = sp.depthMm;
                rec.p3 = sp.cboreDiameterMm;
                rec.p4 = sp.cboreDepthMm;
                rec.p5 = sp.csinkDiameterMm;
                rec.p6 = sp.csinkAngleDeg;
                rec.modeA = static_cast<int>(sp.form);
                rec.modeB = static_cast<int>(std::round(sp.tipAngleDeg));
                rec.flagB = sp.throughAll;
                rec.vecOrigin = sp.positionWorld;
                rec.vecDir = sp.drillDirWorld;
                rec.topoRefs = std::move(holeFaceRefs);
                mainWin->assemblyDocument().recordPartFeature(std::move(rec));

                pushProtoSwapUndo(mainWin, sp.targetNodeId, oldProto, newProto, QStringLiteral("创建孔特征"));
                finishUiRefresh(QStringLiteral("[几何特征] 已加工孔特征 Ø%1 mm").arg(sp.diameterMm));
                if (!isOk)
                    posPick->activatePick(); // 应用后连续点选表面加工下一个孔！
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // D. 基本体素特征 (立方体 / 圆柱体 / 圆锥体 / 球体 / 圆环体 + 实时预览 + 内嵌布尔)
        // =====================================================================
        if (kind == ModelingCommandKind::PrimitiveBox ||
            kind == ModelingCommandKind::PrimitiveCylinder ||
            kind == ModelingCommandKind::PrimitiveCone ||
            kind == ModelingCommandKind::PrimitiveSphere ||
            kind == ModelingCommandKind::PrimitiveTorus)
        {
            MxGeo::PrimitiveKind pKind = MxGeo::PrimitiveKind::Box;
            QString title = QStringLiteral("立方体特征");
            QString defaultName = QStringLiteral("立方体");
            QString l1 = QStringLiteral("长度 X:"), l2 = QStringLiteral("宽度 Y:"), l3 = QStringLiteral("高度 Z:");
            double d1 = 50.0, d2 = 40.0, d3 = 30.0;
            int paramCount = 3;

            if (kind == ModelingCommandKind::PrimitiveCylinder)
            {
                pKind = MxGeo::PrimitiveKind::Cylinder;
                title = QStringLiteral("圆柱体特征"); defaultName = QStringLiteral("圆柱体");
                l1 = QStringLiteral("半径 R:"); l2 = QStringLiteral("高度 H:");
                d1 = 20.0; d2 = 45.0; paramCount = 2;
            }
            else if (kind == ModelingCommandKind::PrimitiveCone)
            {
                pKind = MxGeo::PrimitiveKind::Cone;
                title = QStringLiteral("圆锥体特征"); defaultName = QStringLiteral("圆锥体");
                l1 = QStringLiteral("底面半径 R1:"); l2 = QStringLiteral("顶面半径 R2:"); l3 = QStringLiteral("高度 H:");
                d1 = 24.0; d2 = 6.0; d3 = 40.0; paramCount = 3;
            }
            else if (kind == ModelingCommandKind::PrimitiveSphere)
            {
                pKind = MxGeo::PrimitiveKind::Sphere;
                title = QStringLiteral("球体特征"); defaultName = QStringLiteral("球体");
                l1 = QStringLiteral("球半径 R:"); d1 = 24.0; paramCount = 1;
            }
            else if (kind == ModelingCommandKind::PrimitiveTorus)
            {
                pKind = MxGeo::PrimitiveKind::Torus;
                title = QStringLiteral("圆环体特征"); defaultName = QStringLiteral("圆环体");
                l1 = QStringLiteral("主环半径 R:"); l2 = QStringLiteral("管截面半径 r:");
                d1 = 32.0; d2 = 8.0; paramCount = 2;
            }

            auto* panel = new MxActionPanelFrame(title, true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* secPose = new MechMainWindow::FoldSection(QStringLiteral("原点与方位"), panel);
            auto* originPick = new MxPointPickerWidget(QStringLiteral("基准原点 · mm"), QStringLiteral("模型拾取"), secPose);
            auto* axisPick   = new MxDirectionPickerWidget(QStringLiteral("高度/轴线方向"), false, QString(), QString(), secPose);
            secPose->addRow(originPick);
            secPose->addRow(axisPick);
            panel->addSection(secPose);

            auto* secDim = new MechMainWindow::FoldSection(QStringLiteral("几何尺寸"), panel);
            auto* e1 = new mCalcLineEdit(QString::number(d1), secDim); e1->setUnit(QStringLiteral("mm"));
            auto* e2 = new mCalcLineEdit(QString::number(d2), secDim); e2->setUnit(QStringLiteral("mm"));
            auto* e3 = new mCalcLineEdit(QString::number(d3), secDim); e3->setUnit(QStringLiteral("mm"));
            secDim->addRow(l1, e1);
            if (paramCount >= 2) secDim->addRow(l2, e2); else e2->hide();
            if (paramCount >= 3) secDim->addRow(l3, e3); else e3->hide();
            panel->addSection(secDim);

            auto* secBool = new MechMainWindow::FoldSection(QStringLiteral("布尔运算"), panel);
            auto* boolCombo  = makeBoolModeCombo(MxGeo::FeatureBoolMode::CreateNew, secBool);
            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secBool);
            targetPick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::PartOnly), &doc, false);
            auto* nameEdit   = new QLineEdit(defaultName, secBool);
            secBool->addRow(QStringLiteral("布尔模式:"), boolCombo);
            secBool->addRow(QStringLiteral("目标部件:"), targetPick);
            secBool->addRow(QStringLiteral("部件名称:"), nameEdit);
            panel->addSection(secBool);

            auto refreshPreview = std::make_shared<std::function<void()>>();
            *refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                MxGeo::ParametricPrimitiveSpec ps{pKind, e1->value(), e2->value(), e3->value()};
                QString err;
                const TopoDS_Shape sh = MxGeo::MxAssemblyDocument::buildPositionedPrimitiveWorldShape(
                    ps, originPick->coordinate(), axisPick->direction(), err);
                if (!sh.IsNull())
                {
                    MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                        sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.45);
                    s.featurePreview.active = !s.featurePreview.solidTris.empty();
                    const auto bm = static_cast<MxGeo::FeatureBoolMode>(boolCombo->currentData().toInt());
                    s.featurePreview.booleanPreviewStyle = previewStyleForBoolMode(bm);
                    mCalcLineEdit* primaryDragEdit = (paramCount == 3) ? e3 : ((paramCount == 2 && pKind == MxGeo::PrimitiveKind::Cylinder) ? e2 : e1);
                    const double curVal = primaryDragEdit->value();
                    s.featurePreview.showDirectionArrow = true;
                    s.featurePreview.arrowOrigin = originPick->coordinate();
                    s.featurePreview.arrowDirection = axisPick->direction();
                    s.featurePreview.arrowPositiveAxis = axisPick->direction();
                    s.featurePreview.arrowBaseValueMm = curVal;
                    s.featurePreview.arrowLengthMm = float(std::clamp(std::abs(curVal), 18.0, 85.0));
                    s.featurePreview.handleLabel = QStringLiteral("尺寸: %1 mm").arg(curVal, 0, 'f', 1);
                    s.featurePreview.onArrowDragged = [=](double newVal, bool) {
                        primaryDragEdit->setValue(std::max(1.0, std::abs(newVal)));
                        (*refreshPreview)();
                    };
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(originPick, &MxPointPickerWidget::pointPicked, panel,
                             [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
                if (hit.hasAnalyticInference && hit.worldFeature.axis.lengthSquared() > 1e-6f)
                    axisPick->setDirection(hit.worldFeature.axis, true);
                if (targetPick->hits().empty())
                {
                    MxGeo::SmartPickHit ph = hit;
                    ph.topoKind = MxGeo::TopoKind::Part;
                    ph.subShapeIndex = 1;
                    targetPick->setHits({ph}, &mainWin->assemblyDocument(), false);
                }
                (*refreshPreview)();
            });
            QObject::connect(originPick, &MxPointPickerWidget::coordinateChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(axisPick,   &MxDirectionPickerWidget::directionChanged, panel, [=] { (*refreshPreview)(); });
            QObject::connect(boolCombo,  qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { (*refreshPreview)(); });
            bindLiveCalcEdits(panel, {e1, e2, e3}, [=] { (*refreshPreview)(); });
            originPick->activatePick();
            (*refreshPreview)();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                const MxGeo::ParametricPrimitiveSpec ps{pKind, e1->value(), e2->value(), e3->value()};
                const auto bm = static_cast<MxGeo::FeatureBoolMode>(boolCombo->currentData().toInt());
                const uint32_t tNode = targetPick->primaryNodeId();
                const uint32_t oldProto = (tNode != 0 && mainWin->assemblyDocument().node(tNode))
                    ? mainWin->assemblyDocument().node(tNode)->protoId : 0u;

                QString err;
                uint32_t affected = 0;
                const QString fName = nameEdit->text().trimmed().isEmpty() ? defaultName : nameEdit->text().trimmed();
                const uint32_t newProto = mainWin->assemblyDocument().applyPositionedPrimitiveFeature(
                    ps, originPick->coordinate(), axisPick->direction(), bm, tNode,
                    fName, QColor(126, 174, 218), err, &affected);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, title, err);
                    return false;
                }
                if (bm == MxGeo::FeatureBoolMode::CreateNew && affected != 0)
                    pushVisibilityToggleForNewNodesUndo(mainWin, {affected}, QStringLiteral("创建") + fName);
                else if (affected != 0 && oldProto != 0)
                    pushProtoSwapUndo(mainWin, affected, oldProto, newProto, QStringLiteral("布尔组合") + fName);
                finishUiRefresh(QStringLiteral("[几何特征] 已完成 %1").arg(fName));
                if (!isOk)
                    originPick->activatePick();
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // E. 沿边管道扫掠 (TubeSweep: 支持相连边链或三维空间草图 + 内外径 + 实时预览)
        // =====================================================================
        if (kind == ModelingCommandKind::TubeSweep)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("管道与沿边扫掠"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* secPath = new MechMainWindow::FoldSection(QStringLiteral("引导路径"), panel);
            auto* srcCombo = new QComboBox(secPath);
            srcCombo->addItem(QStringLiteral("拾取模型相连拓扑边链"), 0);
            srcCombo->addItem(QStringLiteral("三维空间草图管路"),     1);

            auto* sketch3DCombo = new QComboBox(secPath);
            const int sk3dCount = populateSketchSelectorCombo(sketch3DCombo, mainWin, true);
            if ((mainWin->activeSketch() && mainWin->activeSketch()->is3DSketch()) ||
                (sk3dCount > 0 && initialFilteredSelection(mainWin, MxRender::PickFilterMode::EdgeOnly).empty()))
            {
                srcCombo->setCurrentIndex(1);
            }

            auto* edgePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, true, true, false, secPath);
            edgePick->bindSceneSelection(&sel);
            edgePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::EdgeOnly), &doc, false);
            secPath->addRow(QStringLiteral("路径来源:"), srcCombo);
            secPath->addRow(QStringLiteral("三维草图:"), sketch3DCombo);
            secPath->addRow(QStringLiteral("路径边链:"), edgePick);
            panel->addSection(secPath);

            auto* secSec = new MechMainWindow::FoldSection(QStringLiteral("管截面与布尔"), panel);
            auto* odEdit = new mCalcLineEdit(QStringLiteral("10"), secSec); odEdit->setUnit(QStringLiteral("mm"));
            auto* idEdit = new mCalcLineEdit(QStringLiteral("6"),  secSec); idEdit->setUnit(QStringLiteral("mm"));
            auto* bendEdit = new mCalcLineEdit(QStringLiteral("12"), secSec); bendEdit->setUnit(QStringLiteral("mm"));
            auto* boolCombo  = makeBoolModeCombo(MxGeo::FeatureBoolMode::CreateNew, secSec);
            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secSec);
            secSec->addRow(QStringLiteral("管道外径:"), odEdit);
            secSec->addRow(QStringLiteral("管道内径:"), idEdit);
            secSec->addRow(QStringLiteral("折角弯管R:"), bendEdit);
            secSec->addRow(QStringLiteral("布尔模式:"), boolCombo);
            secSec->addRow(QStringLiteral("目标部件:"), targetPick);
            panel->addSection(secSec);

            auto refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                TopoDS_Shape sh;
                QString err;
                if (srcCombo->currentData().toInt() == 1)
                {
                    if (auto* sk3 = resolvePickedSketch(mainWin, sketch3DCombo, true))
                        sh = sk3->sweep3DPipeToSolid(0.5 * odEdit->value(), 0.5 * idEdit->value(), bendEdit->value(), err);
                }
                else if (!edgePick->hits().empty())
                {
                    sh = mainWin->assemblyDocument().buildTubeAlongEdgesShape(
                        edgePick->primaryNodeId(), edgePick->subIndicesForPrimaryNode(),
                        odEdit->value(), idEdit->value(), err);
                }
                if (!sh.IsNull())
                {
                    MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                        sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.45);
                    s.featurePreview.active = !s.featurePreview.solidTris.empty();
                    s.featurePreview.booleanPreviewStyle = previewStyleForBoolMode(
                        static_cast<MxGeo::FeatureBoolMode>(boolCombo->currentData().toInt()));
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            auto syncTubeRows = [=] {
                const bool use3D = (srcCombo->currentData().toInt() == 1);
                secPath->setRowVisible(sketch3DCombo, use3D);
                secPath->setRowVisible(edgePick, !use3D);
                secSec->setRowVisible(bendEdit, use3D);
            };

            QObject::connect(srcCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                syncTubeRows();
                if (srcCombo->currentData().toInt() == 0)
                    edgePick->activatePick();
                else
                    MxPickTargetHub::instance().deactivateReceiver(edgePick);
                refreshPreview();
            });
            QObject::connect(sketch3DCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, refreshPreview);
            QObject::connect(edgePick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(odEdit, &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(idEdit, &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(bendEdit, &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(boolCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { refreshPreview(); });
            syncTubeRows();
            if (srcCombo->currentData().toInt() == 0)
                edgePick->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                const auto bm = static_cast<MxGeo::FeatureBoolMode>(boolCombo->currentData().toInt());
                if (srcCombo->currentData().toInt() == 1)
                {
                    auto* sk3 = resolvePickedSketch(mainWin, sketch3DCombo, true);
                    if (!sk3)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("管道扫掠"), QStringLiteral("请先创建并绘制三维空间草图管路。"));
                        return false;
                    }
                    QString err;
                    const TopoDS_Shape pipeSh = sk3->sweep3DPipeToSolid(0.5 * odEdit->value(), 0.5 * idEdit->value(), bendEdit->value(), err);
                    if (pipeSh.IsNull())
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("管道扫掠"), err);
                        return false;
                    }
                    const uint32_t tNode = targetPick->primaryNodeId();
                    const uint32_t oldProto = (tNode != 0 && mainWin->assemblyDocument().node(tNode))
                        ? mainWin->assemblyDocument().node(tNode)->protoId : 0u;
                    uint32_t affected = 0;
                    const uint32_t newProto = mainWin->assemblyDocument().commitFeatureToolShape(
                        pipeSh, bm, tNode, QStringLiteral("三维管路"), QColor(120, 178, 224), err, &affected);
                    if (newProto == 0)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("管道扫掠"), err);
                        return false;
                    }
                    if (bm == MxGeo::FeatureBoolMode::CreateNew && affected != 0)
                        pushVisibilityToggleForNewNodesUndo(mainWin, {affected}, QStringLiteral("创建三维管路"));
                    else if (affected != 0 && oldProto != 0)
                        pushProtoSwapUndo(mainWin, affected, oldProto, newProto, QStringLiteral("布尔三维管路"));
                    finishUiRefresh(QStringLiteral("[几何特征] 已沿三维草图生成管路 · 外径 %1 mm").arg(odEdit->value()));
                    return true;
                }
                QString err;
                uint32_t affected = 0;
                const uint32_t tNode = (targetPick->primaryNodeId() != 0) ? targetPick->primaryNodeId() : edgePick->primaryNodeId();
                const uint32_t oldProto = (tNode != 0 && mainWin->assemblyDocument().node(tNode))
                    ? mainWin->assemblyDocument().node(tNode)->protoId : 0u;
                const uint32_t newProto = mainWin->assemblyDocument().applyTubeAlongEdgesFeature(
                    edgePick->primaryNodeId(), edgePick->subIndicesForPrimaryNode(),
                    odEdit->value(), idEdit->value(), bm, tNode, QStringLiteral("沿边管道"), err, &affected);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("管道扫掠"), err);
                    return false;
                }
                if (bm == MxGeo::FeatureBoolMode::CreateNew && affected != 0)
                    pushVisibilityToggleForNewNodesUndo(mainWin, {affected}, QStringLiteral("创建沿边管道"));
                else if (affected != 0 && oldProto != 0)
                    pushProtoSwapUndo(mainWin, affected, oldProto, newProto, QStringLiteral("布尔沿边管道"));
                if (!isOk)
                {
                    edgePick->clearHits(false);
                    edgePick->activatePick();
                }
                finishUiRefresh(QStringLiteral("[几何特征] 已生成沿边管道 · 外径 %1 mm").arg(odEdit->value()));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // F. 多截面放样 (Loft Through Sections + 实时半透明预览)
        // =====================================================================
        if (kind == ModelingCommandKind::LoftSections)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("多截面放样"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* secFaces = new MechMainWindow::FoldSection(QStringLiteral("截面序列与连接"), panel);
            auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, false, secFaces);
            facePick->bindSceneSelection(&sel);
            facePick->setPromptText(QStringLiteral("依次拾取 2 个及以上不共面截面"));
            facePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);

            auto* ruledChk   = new QCheckBox(QStringLiteral("直纹线性放样过渡"), secFaces);
            auto* boolCombo  = makeBoolModeCombo(MxGeo::FeatureBoolMode::CreateNew, secFaces);
            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secFaces);

            secFaces->addRow(QStringLiteral("放样截面:"), facePick);
            secFaces->addRow(QStringLiteral("曲面形式:"), ruledChk);
            secFaces->addRow(QStringLiteral("布尔模式:"), boolCombo);
            secFaces->addRow(QStringLiteral("目标部件:"), targetPick);
            panel->addSection(secFaces);

            auto collectSections = [=]() -> std::vector<TopoDS_Shape> {
                std::vector<TopoDS_Shape> secs;
                for (const auto& h : facePick->hits())
                {
                    TopoDS_Shape f = mainWin->assemblyDocument().extractSubShapeInWorld(
                        h.instanceNodeId, MxGeo::TopoKind::Face, h.subShapeIndex, 0.0f);
                    if (!f.IsNull())
                        secs.push_back(f);
                }
                return secs;
            };

            auto refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                const auto secs = collectSections();
                if (secs.size() >= 2)
                {
                    QString err;
                    const TopoDS_Shape sh = MxGeo::MxAssemblyDocument::buildLoftThroughSectionsShape(
                        secs, ruledChk->isChecked(), err);
                    if (!sh.IsNull())
                    {
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.45);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        s.featurePreview.booleanPreviewStyle = previewStyleForBoolMode(
                            static_cast<MxGeo::FeatureBoolMode>(boolCombo->currentData().toInt()));
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(facePick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(ruledChk, &QCheckBox::toggled, panel, [=] { refreshPreview(); });
            QObject::connect(boolCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { refreshPreview(); });
            facePick->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool) -> bool {
                const auto secs = collectSections();
                QString err;
                uint32_t affected = 0;
                const auto bm = static_cast<MxGeo::FeatureBoolMode>(boolCombo->currentData().toInt());
                const uint32_t tNode = targetPick->primaryNodeId();
                const uint32_t oldProto = (tNode != 0 && mainWin->assemblyDocument().node(tNode))
                    ? mainWin->assemblyDocument().node(tNode)->protoId : 0u;
                const uint32_t newProto = mainWin->assemblyDocument().applyLoftThroughSectionsFeature(
                    secs, ruledChk->isChecked(), bm, tNode, QStringLiteral("截面放样体"), err, &affected);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("截面放样"), err);
                    return false;
                }
                if (bm == MxGeo::FeatureBoolMode::CreateNew && affected != 0)
                    pushVisibilityToggleForNewNodesUndo(mainWin, {affected}, QStringLiteral("创建截面放样体"));
                else if (affected != 0 && oldProto != 0)
                    pushProtoSwapUndo(mainWin, affected, oldProto, newProto, QStringLiteral("布尔截面放样"));
                finishUiRefresh(QStringLiteral("[几何特征] 已完成 %1 截面放样").arg(secs.size()));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // G. 细节特征：边倒圆 / 三模式倒斜角 / 薄壁抽壳 / 侧面拔模 / 偏置加厚
        // =====================================================================
        if (kind == ModelingCommandKind::EdgeBlend || kind == ModelingCommandKind::EdgeChamfer)
        {
            const bool isFillet = (kind == ModelingCommandKind::EdgeBlend);
            auto* panel = new MxActionPanelFrame(isFillet ? QStringLiteral("边倒圆特征") : QStringLiteral("边倒斜角特征"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(isFillet ? QStringLiteral("圆角边与半径") : QStringLiteral("倒角边与截面"), panel);
            auto* edgePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, true, true, false, sec);
            edgePick->bindSceneSelection(&sel);
            edgePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::EdgeOnly), &doc, false);

            QComboBox* chModeCombo = nullptr;
            auto* d1Edit = new mCalcLineEdit(isFillet ? QStringLiteral("3.0") : QStringLiteral("2.0"), sec);
            d1Edit->setUnit(QStringLiteral("mm"));
            auto* d2Edit = new mCalcLineEdit(QStringLiteral("2.0"), sec);
            d2Edit->setUnit(QStringLiteral("mm"));

            sec->addRow(QStringLiteral("目标边集:"), edgePick);
            if (!isFillet)
            {
                chModeCombo = new QComboBox(sec);
                chModeCombo->addItem(QStringLiteral("对称距离 D"),         int(MxGeo::ChamferMode::Symmetric));
                chModeCombo->addItem(QStringLiteral("非对称双距离 D1×D2"), int(MxGeo::ChamferMode::TwoDistances));
                chModeCombo->addItem(QStringLiteral("距离与角度 D×θ°"),    int(MxGeo::ChamferMode::OffsetAndAngle));
                sec->addRow(QStringLiteral("横截面:"), chModeCombo);
                sec->addRow(QStringLiteral("距离 D1:"), d1Edit);
                sec->addRow(QStringLiteral("距离2/角度:"), d2Edit);
                sec->setRowVisible(d2Edit, false);
                QObject::connect(chModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
                    sec->setRowVisible(d2Edit, idx != 0);
                    if (idx == 2) { d2Edit->setValue(45.0); d2Edit->setUnit(QStringLiteral("°")); }
                    else          { d2Edit->setValue(d1Edit->value()); d2Edit->setUnit(QStringLiteral("mm")); }
                });
            }
            else
            {
                sec->addRow(QStringLiteral("圆角半径 R:"), d1Edit);
                d2Edit->hide();
            }
            panel->addSection(sec);

            auto refreshPreview = std::make_shared<std::function<void()>>();
            *refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                seeThroughGuard->restoreAll();
                const uint32_t nid = edgePick->primaryNodeId();
                const auto eIds = edgePick->subIndicesForPrimaryNode();
                if (nid != 0 && !eIds.empty())
                {
                    QString err;
                    TopoDS_Shape sh;
                    if (isFillet)
                    {
                        sh = mainWin->assemblyDocument().buildEdgeFilletPreviewWorldShape(
                            nid, eIds, d1Edit->value(), err);
                    }
                    else
                    {
                        const auto cm = static_cast<MxGeo::ChamferMode>(chModeCombo->currentData().toInt());
                        sh = mainWin->assemblyDocument().buildAdvancedChamferPreviewWorldShape(
                            nid, eIds, cm, d1Edit->value(), d2Edit->value(), err);
                    }
                    if (!sh.IsNull())
                    {
                        seeThroughGuard->setSeeThroughNodes({nid}, 74);
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.35);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        s.featurePreview.booleanPreviewStyle = 0;

                        const auto& h0 = edgePick->hits().front();
                        const QVector3D partCenter = mainWin->assemblyDocument().computeSceneWorldBounds().center();
                        QVector3D dragAxis = (h0.worldHitPoint - partCenter);
                        if (dragAxis.lengthSquared() < 1e-4f)
                            dragAxis = QVector3D(0.0f, 0.0f, 1.0f);
                        else
                            dragAxis.normalize();
                        s.featurePreview.showDirectionArrow = true;
                        s.featurePreview.arrowOrigin = h0.worldHitPoint;
                        s.featurePreview.arrowDirection = dragAxis;
                        s.featurePreview.arrowPositiveAxis = dragAxis;
                        s.featurePreview.arrowBaseValueMm = d1Edit->value();
                        s.featurePreview.arrowLengthMm = float(std::clamp(d1Edit->value() * 3.0, 16.0, 52.0));
                        s.featurePreview.handleLabel = isFillet
                            ? QStringLiteral("圆角 R: %1 mm").arg(d1Edit->value(), 0, 'f', 2)
                            : QStringLiteral("倒角 D: %1 mm").arg(d1Edit->value(), 0, 'f', 2);
                        s.featurePreview.onArrowDragged = [=](double newVal, bool) {
                            d1Edit->setValue(std::clamp(std::abs(newVal), 0.2, 200.0));
                            (*refreshPreview)();
                        };
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(edgePick, &MxTopoPickRowWidget::hitsChanged, panel, [=] { (*refreshPreview)(); });
            bindLiveCalcEdits(panel, {d1Edit, d2Edit}, [=] { (*refreshPreview)(); });
            if (chModeCombo)
                QObject::connect(chModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { (*refreshPreview)(); });

            edgePick->activatePick();
            (*refreshPreview)();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                const uint32_t nid = edgePick->primaryNodeId();
                if (nid == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        mainWin, panel->windowTitle(), QStringLiteral("请先点击视口拾取一条或一组相切边。"));
                    return false;
                }
                const uint32_t oldProto = mainWin->assemblyDocument().node(nid)->protoId;
                const auto pickedEdgeIds = edgePick->subIndicesForPrimaryNode();
                const auto edgeRefs = mainWin->assemblyDocument().capturePersistentTopoRefs(
                    nid, MxGeo::TopoKind::Edge, pickedEdgeIds);
                QString err;
                uint32_t newProto = 0;
                if (isFillet)
                {
                    newProto = mainWin->assemblyDocument().applyEdgeFillet(
                        nid, pickedEdgeIds, d1Edit->value(), err);
                }
                else
                {
                    const auto cm = static_cast<MxGeo::ChamferMode>(chModeCombo->currentData().toInt());
                    newProto = mainWin->assemblyDocument().applyAdvancedChamfer(
                        nid, pickedEdgeIds, cm, d1Edit->value(), d2Edit->value(), err);
                }
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, panel->windowTitle(), err);
                    return false;
                }
                MxGeo::PartFeatureRecord rec;
                rec.targetNodeId = nid;
                rec.kind = isFillet ? MxGeo::FeatureRecordKind::EdgeFillet : MxGeo::FeatureRecordKind::EdgeChamfer;
                rec.name = isFillet
                    ? QStringLiteral("边倒圆 R%1").arg(d1Edit->value(), 0, 'g', 3)
                    : QStringLiteral("倒斜角 C%1").arg(d1Edit->value(), 0, 'g', 3);
                rec.preFeatureProtoId = oldProto;
                rec.resultProtoId = newProto;
                rec.p1 = d1Edit->value();
                rec.p2 = d2Edit->value();
                rec.modeA = chModeCombo ? chModeCombo->currentData().toInt() : 0;
                rec.topoRefs = edgeRefs;
                mainWin->assemblyDocument().recordPartFeature(std::move(rec));

                edgePick->clearHits(false);
                pushProtoSwapUndo(mainWin, nid, oldProto, newProto, panel->windowTitle());
                finishUiRefresh(QStringLiteral("[细节特征] 已应用 %1").arg(panel->windowTitle()));
                if (!isOk)
                    edgePick->activatePick();
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        if (kind == ModelingCommandKind::ShellHollow ||
            kind == ModelingCommandKind::DraftFaces ||
            kind == ModelingCommandKind::OffsetThicken)
        {
            const QString title = (kind == ModelingCommandKind::ShellHollow)   ? QStringLiteral("薄壁抽壳")
                                : (kind == ModelingCommandKind::DraftFaces)    ? QStringLiteral("侧面拔模")
                                                                               : QStringLiteral("曲面偏置加厚");
            auto* panel = new MxActionPanelFrame(title, true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(title + QStringLiteral("参数"), panel);
            const auto filter = (kind == ModelingCommandKind::OffsetThicken)
                ? MxRender::PickFilterMode::PartOnly
                : MxRender::PickFilterMode::FaceOnly;
            auto* topoPick = new MxTopoPickRowWidget(filter, kind != ModelingCommandKind::OffsetThicken, false, false, sec);
            topoPick->bindSceneSelection(&sel);
            topoPick->setHits(initialFilteredSelection(mainWin, filter), &doc, false);

            MxDirectionPickerWidget* pullDir = nullptr;
            MxPointPickerWidget* neutralPt = nullptr;
            auto* valEdit = new mCalcLineEdit(
                (kind == ModelingCommandKind::DraftFaces) ? QStringLiteral("5.0") : QStringLiteral("2.5"), sec);
            valEdit->setUnit((kind == ModelingCommandKind::DraftFaces) ? QStringLiteral("°") : QStringLiteral("mm"));

            sec->addRow((kind == ModelingCommandKind::ShellHollow)   ? QStringLiteral("穿透开口面:")
                      : (kind == ModelingCommandKind::DraftFaces)    ? QStringLiteral("待拔模侧面:")
                                                                     : QStringLiteral("目标部件:"), topoPick);
            if (kind == ModelingCommandKind::DraftFaces)
            {
                pullDir   = new MxDirectionPickerWidget(QStringLiteral("脱模方向"), false, QString(), QString(), sec);
                neutralPt = new MxPointPickerWidget(QStringLiteral("中性面基准点 · mm"), QStringLiteral("模型拾取"), sec);
                sec->addRow(pullDir);
                sec->addRow(neutralPt);
                sec->addRow(QStringLiteral("拔模斜度:"), valEdit);
            }
            else
            {
                sec->addRow((kind == ModelingCommandKind::ShellHollow) ? QStringLiteral("抽壳壁厚:") : QStringLiteral("偏置距离:"), valEdit);
            }
            panel->addSection(sec);

            auto refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                seeThroughGuard->restoreAll();
                const uint32_t nid = topoPick->primaryNodeId();
                if (nid != 0)
                {
                    QString err;
                    TopoDS_Shape sh;
                    if (kind == ModelingCommandKind::ShellHollow)
                        sh = mainWin->assemblyDocument().buildShellHollowPreviewWorldShape(nid, topoPick->subIndicesForPrimaryNode(), valEdit->value(), err);
                    else if (kind == ModelingCommandKind::DraftFaces)
                        sh = mainWin->assemblyDocument().buildDraftFacesPreviewWorldShape(nid, topoPick->subIndicesForPrimaryNode(), pullDir->direction(), neutralPt->coordinate(), valEdit->value(), err);
                    else
                        sh = mainWin->assemblyDocument().buildOffsetThickenPreviewWorldShape(nid, valEdit->value(), err);

                    if (!sh.IsNull())
                    {
                        seeThroughGuard->setSeeThroughNodes({nid}, 75);
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.42);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        s.featurePreview.booleanPreviewStyle = (valEdit->value() < 0.0 && kind == ModelingCommandKind::OffsetThicken) ? 1 : 0;
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(topoPick, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                if (kind == ModelingCommandKind::DraftFaces && !topoPick->hits().empty() && neutralPt)
                    neutralPt->setCoordinate(topoPick->hits().front().worldHitPoint, false);
                refreshPreview();
            });
            bindLiveCalcEdits(panel, {valEdit}, refreshPreview);
            if (pullDir)   QObject::connect(pullDir,   &MxDirectionPickerWidget::directionChanged, panel, [=] { refreshPreview(); });
            if (neutralPt) QObject::connect(neutralPt, &MxPointPickerWidget::coordinateChanged,    panel, [=] { refreshPreview(); });

            topoPick->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                const uint32_t nid = topoPick->primaryNodeId();
                if (nid == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, title, QStringLiteral("请先拾取目标几何对象。"));
                    return false;
                }
                const uint32_t oldProto = mainWin->assemblyDocument().node(nid)->protoId;
                const auto pickedFaceIds = topoPick->subIndicesForPrimaryNode();
                const auto faceRefs = (kind != ModelingCommandKind::OffsetThicken)
                    ? mainWin->assemblyDocument().capturePersistentTopoRefs(nid, MxGeo::TopoKind::Face, pickedFaceIds)
                    : std::vector<MxGeo::PersistentTopoRef>{};
                QString err;
                uint32_t newProto = 0;
                if (kind == ModelingCommandKind::ShellHollow)
                    newProto = mainWin->assemblyDocument().applyFaceShellHollow(nid, pickedFaceIds, valEdit->value(), err);
                else if (kind == ModelingCommandKind::DraftFaces)
                    newProto = mainWin->assemblyDocument().applyDraftFaces(nid, pickedFaceIds, pullDir->direction(), neutralPt->coordinate(), valEdit->value(), err);
                else
                    newProto = mainWin->assemblyDocument().applyOffsetOrThickenShape(nid, valEdit->value(), err);

                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, title, err);
                    return false;
                }
                MxGeo::PartFeatureRecord rec;
                rec.targetNodeId = nid;
                rec.kind = (kind == ModelingCommandKind::ShellHollow) ? MxGeo::FeatureRecordKind::ShellHollow
                         : (kind == ModelingCommandKind::DraftFaces)  ? MxGeo::FeatureRecordKind::DraftFaces
                                                                      : MxGeo::FeatureRecordKind::OffsetThicken;
                rec.name = QStringLiteral("%1 · %2").arg(title).arg(valEdit->value(), 0, 'g', 3);
                rec.preFeatureProtoId = oldProto;
                rec.resultProtoId = newProto;
                rec.p1 = valEdit->value();
                if (pullDir)   rec.vecDir = pullDir->direction();
                if (neutralPt) rec.vecOrigin = neutralPt->coordinate();
                rec.topoRefs = faceRefs;
                mainWin->assemblyDocument().recordPartFeature(std::move(rec));

                topoPick->clearHits(false);
                pushProtoSwapUndo(mainWin, nid, oldProto, newProto, title);
                finishUiRefresh(QStringLiteral("[细节特征] 已完成 %1").arg(title));
                if (!isOk)
                    topoPick->activatePick();
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // H. 三维布尔组合 / 线性阵列 / 圆周阵列 / 镜像体 / 平面拆分体
        // =====================================================================
        if (kind == ModelingCommandKind::BooleanUnite ||
            kind == ModelingCommandKind::BooleanSubtract ||
            kind == ModelingCommandKind::BooleanIntersect)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("布尔组合运算"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("目标体与工具体"), panel);
            auto* opCombo = new QComboBox(sec);
            opCombo->addItem(QStringLiteral("布尔求和"), int(MxGeo::BooleanOp::Fuse));
            opCombo->addItem(QStringLiteral("布尔求差"), int(MxGeo::BooleanOp::Cut));
            opCombo->addItem(QStringLiteral("布尔求交"), int(MxGeo::BooleanOp::Common));
            if (kind == ModelingCommandKind::BooleanSubtract)  opCombo->setCurrentIndex(1);
            if (kind == ModelingCommandKind::BooleanIntersect) opCombo->setCurrentIndex(2);

            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, sec);
            auto* toolPick   = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, sec);
            targetPick->setPromptText(QStringLiteral("拾取目标实体部件"));
            toolPick->setPromptText(QStringLiteral("拾取工具实体部件"));
            auto initParts = initialFilteredSelection(mainWin, MxRender::PickFilterMode::PartOnly);
            if (!initParts.empty()) targetPick->setHits({initParts[0]}, &doc, false);
            if (initParts.size() >= 2) toolPick->setHits({initParts[1]}, &doc, false);

            auto* keepToolChk = new QCheckBox(QStringLiteral("保留原工具体显示"), sec);
            sec->addRow(QStringLiteral("布尔方式:"), opCombo);
            sec->addRow(QStringLiteral("目标部件:"), targetPick);
            sec->addRow(QStringLiteral("工具部件:"), toolPick);
            sec->addRow(QStringLiteral("工具处理:"), keepToolChk);
            panel->addSection(sec);

            auto refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                seeThroughGuard->restoreAll();
                const uint32_t tId = targetPick->primaryNodeId();
                const uint32_t uId = toolPick->primaryNodeId();
                if (tId != 0 && uId != 0 && tId != uId)
                {
                    const auto op = static_cast<MxGeo::BooleanOp>(opCombo->currentData().toInt());
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildBooleanPreviewWorldShape(op, tId, uId, err);
                    if (!sh.IsNull())
                    {
                        seeThroughGuard->setSeeThroughNodes({tId, uId}, 78);
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.45);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        s.featurePreview.booleanPreviewStyle = (op == MxGeo::BooleanOp::Cut) ? 1 : ((op == MxGeo::BooleanOp::Common) ? 2 : 0);
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(opCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { refreshPreview(); });
            QObject::connect(targetPick, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                if (!targetPick->hits().empty() && toolPick->hits().empty())
                    toolPick->activatePick();
                refreshPreview();
            });
            QObject::connect(toolPick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);

            if (targetPick->hits().empty()) targetPick->activatePick();
            else toolPick->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool) -> bool {
                const auto op = static_cast<MxGeo::BooleanOp>(opCombo->currentData().toInt());
                const uint32_t tId = targetPick->primaryNodeId();
                const uint32_t uId = toolPick->primaryNodeId();
                if (tId == 0 || uId == 0 || tId == uId)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        mainWin, QStringLiteral("布尔组合"), QStringLiteral("请分别拾取两个不同的目标部件和工具部件。"));
                    return false;
                }
                const uint32_t oldProto = mainWin->assemblyDocument().node(tId)->protoId;
                QString err;
                const uint32_t newProto = mainWin->assemblyDocument().applyBooleanOperation(
                    op, tId, uId, !keepToolChk->isChecked(), err);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("布尔组合"), err);
                    return false;
                }
                pushProtoSwapUndo(mainWin, tId, oldProto, newProto, QStringLiteral("三维布尔运算"));
                finishUiRefresh(QStringLiteral("[布尔组合] 已对部件 #%1 与 #%2 完成布尔运算").arg(tId).arg(uId));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        if (kind == ModelingCommandKind::LinearPattern || kind == ModelingCommandKind::CircularPattern)
        {
            const bool isLinear = (kind == ModelingCommandKind::LinearPattern);
            auto* panel = new MxActionPanelFrame(isLinear ? QStringLiteral("线性几何阵列") : QStringLiteral("圆周几何阵列"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* secSrc = new MechMainWindow::FoldSection(QStringLiteral("阵列对象与输出"), panel);
            auto* srcPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secSrc);
            srcPick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::PartOnly), &doc, false);
            auto* outModeCombo = new QComboBox(secSrc);
            outModeCombo->addItem(QStringLiteral("关联装配实例"),       0);
            outModeCombo->addItem(QStringLiteral("布尔合并为单一实体"), 1);
            secSrc->addRow(QStringLiteral("源部件:"),   srcPick);
            secSrc->addRow(QStringLiteral("输出形式:"), outModeCombo);
            panel->addSection(secSrc);

            if (isLinear)
            {
                auto* secD1 = new MechMainWindow::FoldSection(QStringLiteral("方向 1 与方向 2"), panel);
                auto* dir1 = new MxDirectionPickerWidget(QStringLiteral("方向 1"), false, QString(), QString(), secD1);
                dir1->setDirection(QVector3D(1, 0, 0), true);
                auto* cnt1 = new QSpinBox(secD1); cnt1->setRange(1, 200); cnt1->setValue(3);
                auto* pit1 = new mCalcLineEdit(QStringLiteral("50"), secD1); pit1->setUnit(QStringLiteral("mm"));

                auto* useD2Chk = new QCheckBox(QStringLiteral("启用方向 2 矩阵阵列"), secD1);
                auto* dir2 = new MxDirectionPickerWidget(QStringLiteral("方向 2"), false, QString(), QString(), secD1);
                dir2->setDirection(QVector3D(0, 1, 0), true);
                auto* cnt2 = new QSpinBox(secD1); cnt2->setRange(1, 200); cnt2->setValue(2);
                auto* pit2 = new mCalcLineEdit(QStringLiteral("50"), secD1); pit2->setUnit(QStringLiteral("mm"));
                dir2->setWidgetEnabled(false); cnt2->setEnabled(false); pit2->setEnabled(false);
                QObject::connect(useD2Chk, &QCheckBox::toggled, panel, [=](bool on) {
                    dir2->setWidgetEnabled(on); cnt2->setEnabled(on); pit2->setEnabled(on);
                });

                secD1->addRow(dir1);
                secD1->addRow(QStringLiteral("方向 1 份数:"), cnt1);
                secD1->addRow(QStringLiteral("方向 1 节距:"), pit1);
                secD1->addRow(useD2Chk);
                secD1->addRow(dir2);
                secD1->addRow(QStringLiteral("方向 2 份数:"), cnt2);
                secD1->addRow(QStringLiteral("方向 2 节距:"), pit2);
                panel->addSection(secD1);

                auto refreshPreview = [=] {
                    auto& s = mainWin->sceneSelection();
                    s.featurePreview.clear();
                    const uint32_t sId = srcPick->primaryNodeId();
                    if (sId != 0)
                    {
                        QString err;
                        const TopoDS_Shape sh = mainWin->assemblyDocument().buildLinearPatternPreviewWorldShape(
                            sId, dir1->direction(), cnt1->value(), pit1->value(),
                            dir2->direction(), useD2Chk->isChecked() ? cnt2->value() : 1, pit2->value(), err);
                        if (!sh.IsNull())
                        {
                            MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                                sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.55);
                            s.featurePreview.active = !s.featurePreview.solidTris.empty();
                            s.featurePreview.booleanPreviewStyle = 0;
                        }
                    }
                    MxRender::MxBgfxContext::instance().requestFrame();
                };
                QObject::connect(srcPick,  &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
                QObject::connect(dir1,     &MxDirectionPickerWidget::directionChanged, panel, [=] { refreshPreview(); });
                QObject::connect(dir2,     &MxDirectionPickerWidget::directionChanged, panel, [=] { refreshPreview(); });
                QObject::connect(cnt1,     qOverload<int>(&QSpinBox::valueChanged), panel, [=] { refreshPreview(); });
                QObject::connect(cnt2,     qOverload<int>(&QSpinBox::valueChanged), panel, [=] { refreshPreview(); });
                QObject::connect(useD2Chk, &QCheckBox::toggled, panel, [=] { refreshPreview(); });
                QObject::connect(pit1,     &QLineEdit::editingFinished, panel, refreshPreview);
                QObject::connect(pit2,     &QLineEdit::editingFinished, panel, refreshPreview);
                refreshPreview();

                panel->setCommitCallbacks([=](bool) -> bool {
                    const uint32_t sId = srcPick->primaryNodeId();
                    QString err;
                    const bool unite = (outModeCombo->currentData().toInt() == 1);
                    const uint32_t oldProto = (sId != 0 && mainWin->assemblyDocument().node(sId))
                        ? mainWin->assemblyDocument().node(sId)->protoId : 0u;
                    const auto ids = mainWin->assemblyDocument().applyLinearPattern(
                        sId, dir1->direction(), cnt1->value(), pit1->value(),
                        dir2->direction(), useD2Chk->isChecked() ? cnt2->value() : 1, pit2->value(),
                        unite, err);
                    if (ids.empty())
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("线性阵列"), err);
                        return false;
                    }
                    if (!unite)
                        pushVisibilityToggleForNewNodesUndo(mainWin, ids, QStringLiteral("线性几何阵列"));
                    else if (oldProto != 0)
                        pushProtoSwapUndo(mainWin, sId, oldProto, mainWin->assemblyDocument().node(sId)->protoId, QStringLiteral("布尔线性阵列"));
                    finishUiRefresh(QStringLiteral("[关联复制] 已完成线性阵列 · %1 个实例").arg(ids.size()));
                    return true;
                });
            }
            else
            {
                auto* secAx = new MechMainWindow::FoldSection(QStringLiteral("旋转轴与分布"), panel);
                auto* axPt  = new MxPointPickerWidget(QStringLiteral("旋转中心点 · mm"), QStringLiteral("模型拾取"), secAx);
                auto* axDir = new MxDirectionPickerWidget(QStringLiteral("旋转轴方向"), false, QString(), QString(), secAx);
                QObject::connect(axPt, &MxPointPickerWidget::pointPicked, panel,
                                 [=](const MxGeo::SmartPickHit& h, const QVector3D&) {
                    if (h.hasAnalyticInference && h.worldFeature.hasInferredAxis())
                        axDir->setDirection(h.worldFeature.axis, true);
                });
                auto* cntSpin = new QSpinBox(secAx); cntSpin->setRange(2, 360); cntSpin->setValue(6);
                auto* spanEdit = new mCalcLineEdit(QStringLiteral("360"), secAx); spanEdit->setUnit(QStringLiteral("°"));
                secAx->addRow(axPt);
                secAx->addRow(axDir);
                secAx->addRow(QStringLiteral("总实例数:"), cntSpin);
                secAx->addRow(QStringLiteral("分布跨角:"), spanEdit);
                panel->addSection(secAx);

                auto refreshPreview = [=] {
                    auto& s = mainWin->sceneSelection();
                    s.featurePreview.clear();
                    const uint32_t sId = srcPick->primaryNodeId();
                    if (sId != 0)
                    {
                        QString err;
                        const TopoDS_Shape sh = mainWin->assemblyDocument().buildCircularPatternPreviewWorldShape(
                            sId, axPt->coordinate(), axDir->direction(), cntSpin->value(), spanEdit->value(), err);
                        if (!sh.IsNull())
                        {
                            MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                                sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.55);
                            s.featurePreview.active = !s.featurePreview.solidTris.empty();
                            s.featurePreview.booleanPreviewStyle = 0;
                            s.featurePreview.showDirectionArrow = true;
                            s.featurePreview.arrowOrigin = axPt->coordinate();
                            s.featurePreview.arrowDirection = axDir->direction();
                            s.featurePreview.arrowLengthMm = 48.0f;
                        }
                    }
                    MxRender::MxBgfxContext::instance().requestFrame();
                };
                QObject::connect(srcPick,  &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
                QObject::connect(axPt,     &MxPointPickerWidget::coordinateChanged, panel, [=] { refreshPreview(); });
                QObject::connect(axDir,    &MxDirectionPickerWidget::directionChanged, panel, [=] { refreshPreview(); });
                QObject::connect(cntSpin,  qOverload<int>(&QSpinBox::valueChanged), panel, [=] { refreshPreview(); });
                QObject::connect(spanEdit, &QLineEdit::editingFinished, panel, refreshPreview);
                refreshPreview();

                panel->setCommitCallbacks([=](bool) -> bool {
                    const uint32_t sId = srcPick->primaryNodeId();
                    QString err;
                    const bool unite = (outModeCombo->currentData().toInt() == 1);
                    const uint32_t oldProto = (sId != 0 && mainWin->assemblyDocument().node(sId))
                        ? mainWin->assemblyDocument().node(sId)->protoId : 0u;
                    const auto ids = mainWin->assemblyDocument().applyCircularPattern(
                        sId, axPt->coordinate(), axDir->direction(),
                        cntSpin->value(), spanEdit->value(), unite, err);
                    if (ids.empty())
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("圆周阵列"), err);
                        return false;
                    }
                    if (!unite)
                        pushVisibilityToggleForNewNodesUndo(mainWin, ids, QStringLiteral("圆周几何阵列"));
                    else if (oldProto != 0)
                        pushProtoSwapUndo(mainWin, sId, oldProto, mainWin->assemblyDocument().node(sId)->protoId, QStringLiteral("布尔圆周阵列"));
                    finishUiRefresh(QStringLiteral("[关联复制] 已完成圆周阵列 · 共 %1 份").arg(cntSpin->value()));
                    return true;
                });
            }

            srcPick->activatePick();
            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        if (kind == ModelingCommandKind::MirrorBody || kind == ModelingCommandKind::SplitBody)
        {
            const bool isMirror = (kind == ModelingCommandKind::MirrorBody);
            const QString title = isMirror ? QStringLiteral("平面镜像体") : QStringLiteral("平面拆分体");
            auto* panel = new MxActionPanelFrame(title, true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(title + QStringLiteral("基准"), panel);
            auto* partPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, sec);
            partPick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::PartOnly), &doc, false);

            auto* plnPt  = new MxPointPickerWidget(QStringLiteral("基准平面点 · mm"), QStringLiteral("点击平面自动对齐"), sec);
            auto* plnNrm = new MxDirectionPickerWidget(QStringLiteral("基准平面法向"), false, QString(), QString(), sec);
            plnNrm->setDirection(QVector3D(1, 0, 0), true);

            QObject::connect(plnPt, &MxPointPickerWidget::pointPicked, panel,
                             [=](const MxGeo::SmartPickHit& h, const QVector3D&) {
                if (h.hasAnalyticInference && h.worldFeature.axis.lengthSquared() > 1e-6f)
                    plnNrm->setDirection(h.worldFeature.axis, true);
            });

            QCheckBox* uniteChk = nullptr;
            sec->addRow(QStringLiteral("目标部件:"), partPick);
            sec->addRow(plnPt);
            sec->addRow(plnNrm);
            if (isMirror)
            {
                uniteChk = new QCheckBox(QStringLiteral("与原实体布尔合并"), sec);
                sec->addRow(QStringLiteral("合并选项:"), uniteChk);
            }
            panel->addSection(sec);

            auto refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                const uint32_t nid = partPick->primaryNodeId();
                if (nid != 0)
                {
                    QString err;
                    const TopoDS_Shape sh = isMirror
                        ? mainWin->assemblyDocument().buildMirrorBodyPreviewWorldShape(nid, plnPt->coordinate(), plnNrm->direction(), err)
                        : mainWin->assemblyDocument().buildSplitPlaneCutterPreviewWorldShape(nid, plnPt->coordinate(), plnNrm->direction());
                    if (!sh.IsNull())
                    {
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.45);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        s.featurePreview.booleanPreviewStyle = isMirror ? 0 : 2; // 拆分平面琥珀金半透明示踪片
                        s.featurePreview.showDirectionArrow = true;
                        s.featurePreview.arrowOrigin = plnPt->coordinate();
                        s.featurePreview.arrowDirection = plnNrm->direction();
                        s.featurePreview.arrowLengthMm = 42.0f;
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(partPick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(plnPt,    &MxPointPickerWidget::coordinateChanged, panel, [=] { refreshPreview(); });
            QObject::connect(plnNrm,   &MxDirectionPickerWidget::directionChanged, panel, [=] { refreshPreview(); });

            if (partPick->hits().empty())
                partPick->activatePick();
            else
                plnPt->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool) -> bool {
                const uint32_t nid = partPick->primaryNodeId();
                if (nid == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, title, QStringLiteral("请先拾取目标部件。"));
                    return false;
                }
                const uint32_t oldProto = mainWin->assemblyDocument().node(nid)->protoId;
                QString err;
                if (isMirror)
                {
                    const bool u = uniteChk && uniteChk->isChecked();
                    const uint32_t resNode = mainWin->assemblyDocument().applyMirrorBody(
                        nid, plnPt->coordinate(), plnNrm->direction(), u, err);
                    if (resNode == 0)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, title, err);
                        return false;
                    }
                    if (u) pushProtoSwapUndo(mainWin, nid, oldProto, mainWin->assemblyDocument().node(nid)->protoId, title);
                    else   pushVisibilityToggleForNewNodesUndo(mainWin, {resNode}, title);
                }
                else
                {
                    const auto splitIds = mainWin->assemblyDocument().applySplitBodyByPlane(
                        nid, plnPt->coordinate(), plnNrm->direction(), err);
                    if (splitIds.size() < 2)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, title, err);
                        return false;
                    }
                    pushProtoSwapUndo(mainWin, nid, oldProto, mainWin->assemblyDocument().node(nid)->protoId, title);
                }
                finishUiRefresh(QStringLiteral("[几何操作] 已完成 %1").arg(title));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // I. 无历史同步直接建模 (Synchronous Direct Modeling: 拉出/移动面、删除面愈合、无历史调整孔径)
        // =====================================================================
        if (kind == ModelingCommandKind::SyncPullFace)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("同步建模：移动 / 拉出面"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("目标面与位移"), panel);
            auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, false, sec);
            facePick->bindSceneSelection(&sel);
            facePick->setPromptText(QStringLiteral("点击任意 STEP/B-Rep 模型表面"));
            facePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);

            auto* distEdit = new mCalcLineEdit(QStringLiteral("10.0"), sec);
            distEdit->setUnit(QStringLiteral("mm"));
            auto* customDirChk = new QCheckBox(QStringLiteral("指定自定义移动矢量，默认沿面外法向"), sec);
            auto* customDirPick = new MxDirectionPickerWidget(QStringLiteral("移动矢量"), false, QString(), QString(), sec);
            customDirPick->setWidgetEnabled(false);

            sec->addRow(QStringLiteral("移动面集:"), facePick);
            sec->addRow(QStringLiteral("偏置位移:"), distEdit);
            sec->addRow(customDirChk);
            sec->addRow(customDirPick);
            panel->addSection(sec);

            auto refreshPreview = std::make_shared<std::function<void()>>();
            *refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                const uint32_t nid = facePick->primaryNodeId();
                const auto fIds = facePick->subIndicesForPrimaryNode();
                if (nid != 0 && !fIds.empty())
                {
                    bool isCut = false;
                    QString err;
                    const QVector3D cDir = customDirChk->isChecked() ? customDirPick->direction() : QVector3D(0, 0, 0);
                    const TopoDS_Shape tool = mainWin->assemblyDocument().buildSyncPullFacePreviewTool(
                        nid, fIds, distEdit->value(), cDir, isCut, err);
                    if (!tool.IsNull())
                    {
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            tool, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.45);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        s.featurePreview.booleanPreviewStyle = isCut ? 1 : 0;
                        const auto& h0 = facePick->hits().front();
                        const QVector3D nrm = (cDir.lengthSquared() > 1e-6f)
                            ? cDir
                            : (h0.hasAnalyticInference ? h0.worldFeature.axis : QVector3D(0, 0, 1));
                        s.featurePreview.showDirectionArrow = true;
                        s.featurePreview.arrowOrigin = h0.hasAnalyticInference ? h0.worldFeature.origin : h0.worldHitPoint;
                        s.featurePreview.arrowPositiveAxis = nrm;
                        s.featurePreview.arrowBaseValueMm = distEdit->value();
                        s.featurePreview.arrowDirection = (distEdit->value() >= 0.0) ? nrm : -nrm;
                        s.featurePreview.arrowLengthMm = float(std::clamp(std::abs(distEdit->value()) * 1.5, 18.0, 82.0));
                        s.featurePreview.handleLabel = QStringLiteral("位移: %1 mm").arg(distEdit->value(), 0, 'f', 2);
                        s.featurePreview.onArrowDragged = [=](double newVal, bool) {
                            if (std::abs(newVal) < 0.25)
                                newVal = (newVal >= 0.0) ? 0.25 : -0.25;
                            distEdit->setValue(newVal);
                            (*refreshPreview)();
                        };
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(customDirChk, &QCheckBox::toggled, panel, [=](bool on) {
                customDirPick->setWidgetEnabled(on);
                (*refreshPreview)();
            });
            QObject::connect(facePick, &MxTopoPickRowWidget::hitsChanged, panel, [=] { (*refreshPreview)(); });
            bindLiveCalcEdits(panel, {distEdit}, [=] { (*refreshPreview)(); });
            QObject::connect(customDirPick, &MxDirectionPickerWidget::directionChanged, panel, [=] { (*refreshPreview)(); });

            facePick->activatePick();
            (*refreshPreview)();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                const uint32_t nid = facePick->primaryNodeId();
                if (nid == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        mainWin, QStringLiteral("同步移动面"), QStringLiteral("请先拾取至少一个模型表面。"));
                    return false;
                }
                const uint32_t oldProto = mainWin->assemblyDocument().node(nid)->protoId;
                const QVector3D cDir = customDirChk->isChecked() ? customDirPick->direction() : QVector3D(0, 0, 0);
                QString err;
                const uint32_t newProto = mainWin->assemblyDocument().applySyncPullOrOffsetFaces(
                    nid, facePick->subIndicesForPrimaryNode(), distEdit->value(), cDir, err);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("同步移动面"), err);
                    return false;
                }
                facePick->clearHits(false);
                pushProtoSwapUndo(mainWin, nid, oldProto, newProto, QStringLiteral("同步移动/拉出面"));
                finishUiRefresh(QStringLiteral("[同步建模] 已移动表面 %1 mm").arg(distEdit->value()));
                if (!isOk)
                    facePick->activatePick();
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        if (kind == ModelingCommandKind::SyncDeleteFace)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("同步建模：删除面自动愈合"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("要移除并愈合的特征面"), panel);
            auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, true, sec);
            facePick->bindSceneSelection(&sel);
            facePick->setPromptText(QStringLiteral("拾取圆孔壁、圆角面、倒角面或凹槽面"));
            facePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);

            sec->addRow(QStringLiteral("待删除面:"), facePick);
            panel->addSection(sec);

            auto refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                seeThroughGuard->restoreAll();
                const uint32_t nid = facePick->primaryNodeId();
                const auto fIds = facePick->subIndicesForPrimaryNode();
                if (nid != 0 && !fIds.empty())
                {
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildSyncDeleteFacesPreviewWorldShape(nid, fIds, err);
                    if (!sh.IsNull())
                    {
                        seeThroughGuard->setSeeThroughNodes({nid}, 76);
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.42);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        s.featurePreview.booleanPreviewStyle = 0;
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };
            QObject::connect(facePick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);

            facePick->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                const uint32_t nid = facePick->primaryNodeId();
                if (nid == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        mainWin, QStringLiteral("删除面愈合"), QStringLiteral("请先点击视口拾取待移除的特征面。"));
                    return false;
                }
                const uint32_t oldProto = mainWin->assemblyDocument().node(nid)->protoId;
                QString err;
                const uint32_t newProto = mainWin->assemblyDocument().applySyncDeleteFacesAndHeal(
                    nid, facePick->subIndicesForPrimaryNode(), err);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("删除面愈合"), err);
                    return false;
                }
                facePick->clearHits(false);
                pushProtoSwapUndo(mainWin, nid, oldProto, newProto, QStringLiteral("同步删除面愈合"));
                finishUiRefresh(QStringLiteral("[同步建模] 已删除特征面并完成拓扑愈合"));
                if (!isOk)
                    facePick->activatePick();
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        if (kind == ModelingCommandKind::SyncResizeHole)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("同步建模：无历史调整孔径"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("圆孔面识别与新孔径"), panel);
            auto* holePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, true, sec);
            holePick->bindSceneSelection(&sel);
            holePick->setPromptText(QStringLiteral("点击视口中的圆柱孔内壁面"));
            holePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);

            auto* curDiaLbl  = new QLabel(QStringLiteral("未拾取圆柱孔面"), sec);
            auto* newDiaEdit = new mCalcLineEdit(QStringLiteral("12.0"), sec);
            newDiaEdit->setUnit(QStringLiteral("mm"));

            auto* presetCombo = new QComboBox(sec);
            presetCombo->addItem(QStringLiteral("手动输入新孔径"), 0.0);
            presetCombo->addItem(QStringLiteral("Ø6.0 mm"),  6.0);
            presetCombo->addItem(QStringLiteral("Ø8.0 mm"),  8.0);
            presetCombo->addItem(QStringLiteral("Ø10.0 mm"), 10.0);
            presetCombo->addItem(QStringLiteral("Ø12.0 mm"), 12.0);
            presetCombo->addItem(QStringLiteral("Ø16.0 mm"), 16.0);
            presetCombo->addItem(QStringLiteral("Ø20.0 mm"), 20.0);

            sec->addRow(QStringLiteral("目标孔面:"), holePick);
            sec->addRow(QStringLiteral("当前孔径:"), curDiaLbl);
            sec->addRow(QStringLiteral("快捷孔径:"), presetCombo);
            sec->addRow(QStringLiteral("新孔直径:"), newDiaEdit);
            panel->addSection(sec);

            auto refreshPreview = [=] {
                auto& s = mainWin->sceneSelection();
                s.featurePreview.clear();
                seeThroughGuard->restoreAll();
                const uint32_t nid = holePick->primaryNodeId();
                const auto fIds = holePick->subIndicesForPrimaryNode();
                if (nid != 0 && !fIds.empty())
                {
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildSyncResizeHolePreviewWorldShape(
                        nid, fIds, newDiaEdit->value(), err);
                    if (!sh.IsNull())
                    {
                        seeThroughGuard->setSeeThroughNodes({nid}, 76);
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(
                            sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.40);
                        s.featurePreview.active = !s.featurePreview.solidTris.empty();
                        double oldD = 0.0;
                        if (holePick->hits().front().hasAnalyticInference)
                            oldD = holePick->hits().front().worldFeature.radius * 2.0;
                        s.featurePreview.booleanPreviewStyle = (newDiaEdit->value() > oldD) ? 1 : 0;
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            auto syncDetectedHole = [=] {
                if (!holePick->hits().empty() && holePick->hits().front().hasAnalyticInference &&
                    holePick->hits().front().worldFeature.radius > 0.05)
                {
                    const double oldD = holePick->hits().front().worldFeature.radius * 2.0;
                    curDiaLbl->setText(QStringLiteral("Ø%1 mm · 共选中 %2 个孔面")
                        .arg(oldD, 0, 'f', 2).arg(holePick->hits().size()));
                }
                else
                {
                    curDiaLbl->setText(QStringLiteral("请拾取圆柱内孔表面"));
                }
                refreshPreview();
            };
            QObject::connect(holePick, &MxTopoPickRowWidget::hitsChanged, panel, syncDetectedHole);
            QObject::connect(newDiaEdit, &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(presetCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                const double d = presetCombo->currentData().toDouble();
                if (d > 0.1)
                {
                    newDiaEdit->setValue(d);
                    refreshPreview();
                }
            });
            syncDetectedHole();
            holePick->activatePick();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                const uint32_t nid = holePick->primaryNodeId();
                if (nid == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        mainWin, QStringLiteral("调整孔径"), QStringLiteral("请先点击视口中的圆柱孔内壁面。"));
                    return false;
                }
                const uint32_t oldProto = mainWin->assemblyDocument().node(nid)->protoId;
                QString err;
                const uint32_t newProto = mainWin->assemblyDocument().applySyncResizeHole(
                    nid, holePick->subIndicesForPrimaryNode(), newDiaEdit->value(), err);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("调整孔径"), err);
                    return false;
                }
                holePick->clearHits(false);
                pushProtoSwapUndo(mainWin, nid, oldProto, newProto, QStringLiteral("无历史调整孔径"));
                finishUiRefresh(QStringLiteral("[同步建模] 已将圆孔直径无历史调整为 Ø%1 mm").arg(newDiaEdit->value()));
                if (!isOk)
                    holePick->activatePick();
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // J. 自研有限元网格剖分、局部加密、质量诊断修复与 RBE2/RBE3 耦合面板
        // =====================================================================
        auto* panel = new MxActionPanelFrame(
            (kind == ModelingCommandKind::MeshLocalRefine)      ? QStringLiteral("局部曲面网格加密")
          : (kind == ModelingCommandKind::MeshQualityAndSmooth) ? QStringLiteral("网格质量诊断与光顺")
          : (kind == ModelingCommandKind::MeshRbeSpider)        ? QStringLiteral("多点约束连接 · RBE2 / RBE3")
                                                                : QStringLiteral("有限元网格剖分"),
            true);
        panel->setTeardownCallback(clearPreviewAndPick);

        if (kind == ModelingCommandKind::MeshGeneration)
        {
            auto* secTarget = new MechMainWindow::FoldSection(QStringLiteral("剖分范围与单元类型"), panel);
            auto* scopeCombo = new QComboBox(secTarget);
            scopeCombo->addItem(QStringLiteral("指定/当前选中部件"),   0);
            scopeCombo->addItem(QStringLiteral("全装配享元并行剖分"), 1);

            auto* partPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secTarget);
            partPick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::PartOnly), &doc, false);

            auto* elemTypeCombo = new QComboBox(secTarget);
            elemTypeCombo->addItem(QStringLiteral("三维实体四面体网格"),     0);
            elemTypeCombo->addItem(QStringLiteral("纯三角形壳/面网格"),      1);
            elemTypeCombo->addItem(QStringLiteral("四边形主导壳/面网格"),    2);

            auto* orderCombo = new QComboBox(secTarget);
            orderCombo->addItem(QStringLiteral("一阶线性单元 Tet4 / Tri3"),  int(MxMesh::MeshElementOrder::LinearFirstOrder));
            orderCombo->addItem(QStringLiteral("二阶曲边单元 Tet10 / Tri6"), int(MxMesh::MeshElementOrder::QuadraticSecondOrder));

            secTarget->addRow(QStringLiteral("剖分范围:"), scopeCombo);
            secTarget->addRow(QStringLiteral("目标部件:"), partPick);
            secTarget->addRow(QStringLiteral("网格拓扑:"), elemTypeCombo);
            secTarget->addRow(QStringLiteral("单元阶次:"), orderCombo);
            panel->addSection(secTarget);

            auto* secSize = new MechMainWindow::FoldSection(QStringLiteral("全局与曲率自适应尺寸"), panel);
            double initMax = 6.5, initMin = 1.8;
            if (const auto* initNode = doc.node(partPick->primaryNodeId()))
            {
                if (!initNode->isSubAssembly)
                {
                    if (const auto* proto = doc.prototype(initNode->protoId))
                        MxMesh::MxMeshEngine::recommendPartSizing(*proto, initMax, initMin);
                }
            }
            auto* maxSizeEdit = new mCalcLineEdit(QString::number(initMax, 'f', 2), secSize); maxSizeEdit->setUnit(QStringLiteral("mm"));
            auto* minSizeEdit = new mCalcLineEdit(QString::number(initMin, 'f', 2), secSize); minSizeEdit->setUnit(QStringLiteral("mm"));
            auto* growthEdit  = new mCalcLineEdit(QStringLiteral("1.30"), secSize);
            auto* autoScaleChk = new QCheckBox(QStringLiteral("全装配按各零件尺度自动匹配比例尺寸"), secSize);
            autoScaleChk->setChecked(true);
            autoScaleChk->setToolTip(QStringLiteral("全装配剖分时依据各部件包围盒尺度自动推荐匹配网格尺寸"));
            auto* syncProtoChk = new QCheckBox(QStringLiteral("同步至同原型实例"), secSize);
            syncProtoChk->setObjectName(QStringLiteral("mxMeshSyncSameProtoChk"));
            syncProtoChk->setChecked(false);
            syncProtoChk->setToolTip(QStringLiteral("勾选后将网格同步应用到共享同一几何原型的所有同规格零件，默认不勾选仅剖分当前选中部件"));
            auto* qualChk     = new QCheckBox(QStringLiteral("剖分后显示单元雅可比质量云图"), secSize);
            qualChk->setToolTip(QStringLiteral("剖分完成后以雅可比均值比质量云图着色显示有限元单元"));

            secSize->addRow(QStringLiteral("全局最大尺寸:"), maxSizeEdit);
            secSize->addRow(QStringLiteral("曲率最小尺寸:"), minSizeEdit);
            secSize->addRow(QStringLiteral("尺寸增长率:"),   growthEdit);
            secSize->addRow(syncProtoChk);
            secSize->addRow(autoScaleChk);
            secSize->addRow(qualChk);
            secSize->setRowVisible(autoScaleChk, false);
            panel->addSection(secSize);

            QObject::connect(partPick, &MxTopoPickRowWidget::hitsChanged, panel, [=, &doc] {
                if (const auto* selN = doc.node(partPick->primaryNodeId()))
                {
                    if (!selN->isSubAssembly)
                    {
                        if (const auto* proto = doc.prototype(selN->protoId))
                        {
                            double rMax = 6.5, rMin = 1.8;
                            MxMesh::MxMeshEngine::recommendPartSizing(*proto, rMax, rMin);
                            maxSizeEdit->setText(QString::number(rMax, 'f', 2));
                            minSizeEdit->setText(QString::number(rMin, 'f', 2));
                        }
                    }
                }
            });

            QObject::connect(scopeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
                secTarget->setRowEnabled(partPick, idx == 0);
                secSize->setRowVisible(syncProtoChk, idx == 0);
                secSize->setRowVisible(autoScaleChk, idx == 1);
                if (idx == 0)
                    partPick->activatePick();
                else
                    MxPickTargetHub::instance().deactivateReceiver(partPick);
            });
            partPick->activatePick();

            panel->setCommitCallbacks([=](bool) -> bool {
                MxMesh::MeshSizingConfig cfg;
                cfg.globalMaxSizeMm = std::max(0.4, maxSizeEdit->value());
                cfg.globalMinSizeMm = std::clamp(minSizeEdit->value(), 0.2, cfg.globalMaxSizeMm);
                cfg.growthRate      = std::clamp(growthEdit->value(), 1.05, 3.0);
                cfg.elementOrder    = static_cast<MxMesh::MeshElementOrder>(orderCombo->currentData().toInt());
                const int et = elemTypeCombo->currentData().toInt();
                cfg.generateVolumeTetMesh = (et == 0);
                cfg.surfacePolicy = (et == 2) ? MxMesh::SurfaceMeshPolicy::QuadDominant : MxMesh::SurfaceMeshPolicy::PureTriangle;

                bool ok = false;
                if (scopeCombo->currentData().toInt() == 1)
                {
                    cfg.autoScalePerPrototype = autoScaleChk->isChecked();
                    ok = mainWin->meshEntireAssemblyParallel(cfg);
                }
                else
                {
                    ok = mainWin->meshSelectedPart(cfg, partPick->primaryNodeId(), syncProtoChk->isChecked());
                }

                if (ok)
                    mainWin->setMeshQualityColorMode(qualChk->isChecked());
                return ok;
            });
        }
        else if (kind == ModelingCommandKind::MeshLocalRefine)
        {
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("局部曲面尺寸控制"), panel);
            auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, true, sec);
            facePick->bindSceneSelection(&sel);
            facePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);
            auto* localH = new mCalcLineEdit(QStringLiteral("1.5"), sec);
            localH->setUnit(QStringLiteral("mm"));
            sec->addRow(QStringLiteral("加密曲面:"), facePick);
            sec->addRow(QStringLiteral("局部尺寸:"), localH);
            panel->addSection(sec);
            facePick->activatePick();

            panel->setCommitCallbacks([=](bool) -> bool {
                mainWin->sceneSelection().selectedHits = facePick->hits();
                return mainWin->refineSelectedFacesAndRemesh(localH->value());
            });
        }
        else if (kind == ModelingCommandKind::MeshQualityAndSmooth)
        {
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("网格质量检查与坏单元光顺修复"), panel);
            auto* threshEdit = new mCalcLineEdit(QStringLiteral("0.32"), sec);
            auto* colorChk   = new QCheckBox(QStringLiteral("开启三维视口单元质量着色云图"), sec);
            colorChk->setChecked(mainWin->primaryViewport() && mainWin->primaryViewport()->renderSettings().meshQualityColorMode);
            QObject::connect(colorChk, &QCheckBox::toggled, panel, [=](bool on) {
                mainWin->setMeshQualityColorMode(on);
            });
            sec->addRow(QStringLiteral("修复质量阈值:"), threshEdit);
            sec->addRow(colorChk);
            panel->addSection(sec);

            panel->setCommitCallbacks([=](bool) -> bool {
                mainWin->autoFixSelectedPartPoorElements(std::clamp(threshEdit->value(), 0.05, 0.85));
                mainWin->setMeshQualityColorMode(colorChk->isChecked());
                return true;
            });
        }
        else // MeshRbeSpider
        {
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("运动副轴承孔界面多点耦合连接"), panel);
            auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, false, sec);
            facePick->bindSceneSelection(&sel);
            facePick->setHits(initialFilteredSelection(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);
            auto* typeCombo = new QComboBox(sec);
            typeCombo->addItem(QStringLiteral("刚性蜘蛛网连接 RBE2"), 0);
            typeCombo->addItem(QStringLiteral("柔性分布耦合连接 RBE3"), 1);
            auto* nameEdit = new QLineEdit(QStringLiteral("轴承孔耦合连接"), sec);

            sec->addRow(QStringLiteral("耦合孔/端面:"), facePick);
            sec->addRow(QStringLiteral("连接单元类型:"), typeCombo);
            sec->addRow(QStringLiteral("连接名称:"),     nameEdit);
            panel->addSection(sec);
            facePick->activatePick();

            panel->setCommitCallbacks([=](bool) -> bool {
                mainWin->sceneSelection().selectedHits = facePick->hits();
                return mainWin->addRbeSpiderOnSelectedFace(
                    typeCombo->currentData().toInt() == 1, nameEdit->text().trimmed());
            });
        }

        mainWin->setMainWidget(panel);
        mainWin->activatePanelDock();
        return panel;
    }
} // namespace MxUi
