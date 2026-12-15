#include "MeshWorkbench/MxMeshWorkbench.h"

#include "UiShell/MxAsyncTaskRunner.h"
#include "UiShell/MxFeatureModelingPanel.h"
#include "UiShell/MxMainWindow.h"
#include "mRibbonWidget.h"

#include <QFileDialog>
#include <QToolButton>

#include <algorithm>

namespace MxUi
{
    MxMeshWorkbench::MxMeshWorkbench(MxWorkspaceSession& session,
                                     MxMainWindow* hostWindow,
                                     QObject* parent)
        : QObject(parent)
        , m_session(session)
        , m_hostWindow(hostWindow)
    {
    }

    void MxMeshWorkbench::onMainWindowCreated(QMainWindow* mainWindow,
                                              MechMainWindow::IRibbonHost* ribbonHost)
    {
        if (!ribbonHost)
            return;

        auto addBtn = [this, ribbonHost](MechMainWindow::mGroupWidget* grp,
                                         const QString& text,
                                         const char* iconRel,
                                         int row,
                                         int col,
                                         bool large,
                                         std::function<void()> onClick,
                                         const QString& tip = QString()) {
            if (!grp)
                return;
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, large ? 2 : 1, 1, large ? QSize(28, 28) : QSize(18, 18));
            const QString imgPath = QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(iconRel);
            ribbonHost->setQToolButton(btn, text, imgPath, tip.isEmpty() ? text : tip,
                                       large ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
            QObject::connect(btn, &QToolButton::clicked, this, std::move(onClick));
        };

        auto baseCfg = [this] {
            return recommendedConfigForTarget();
        };

        ribbonHost->createRibbonPage(QStringLiteral("网格"));

        if (auto* gGen = ribbonHost->addGroup(QStringLiteral("网格"), QStringLiteral("网格生成")))
        {
            addBtn(gGen, QStringLiteral("网格划分面板"), "Mesh/ti.png", 0, 0, true, [this] {
                if (m_hostWindow) openFeatureModelingPanel(m_hostWindow, ModelingCommandKind::MeshGeneration);
            }, QStringLiteral("打开有限元网格尺寸、阶次与曲率加密参数面板"));
            addBtn(gGen, QStringLiteral("四面体网格"), "Mesh/ti.png", 0, 1, true, [this, baseCfg] {
                auto cfg = baseCfg();
                cfg.generateVolumeTetMesh = true;
                cfg.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;
                meshSelectedPart(cfg);
            }, QStringLiteral("对所选部件划分一阶四面体实体网格 Tet4"));
            addBtn(gGen, QStringLiteral("二阶曲边Tet10"), "Mesh/changeOrder.png", 0, 2, true, [this, baseCfg] {
                auto cfg = baseCfg();
                cfg.generateVolumeTetMesh = true;
                cfg.elementOrder = MxMesh::MeshElementOrder::QuadraticSecondOrder;
                meshSelectedPart(cfg);
            }, QStringLiteral("对所选部件划分贴合曲面的二阶十节点四面体网格 Tet10"));
            addBtn(gGen, QStringLiteral("全装配并行"), "Mesh/shengcheng.png", 0, 3, true, [this, baseCfg] {
                auto cfg = baseCfg();
                cfg.generateVolumeTetMesh = true;
                cfg.autoScalePerPrototype = true;
                meshEntireAssemblyParallel(cfg);
            }, QStringLiteral("多线程并行剖分装配体全部享元零件网格"));
            addBtn(gGen, QStringLiteral("三角形面网格"), "Mesh/mian.png", 0, 4, false, [this, baseCfg] {
                auto cfg = baseCfg();
                cfg.generateVolumeTetMesh = false;
                cfg.surfacePolicy = MxMesh::SurfaceMeshPolicy::PureTriangle;
                meshSelectedPart(cfg);
            }, QStringLiteral("对所选部件表面划分三角形壳网格"));
            addBtn(gGen, QStringLiteral("四边形面网格"), "Mesh/04.png", 1, 4, false, [this, baseCfg] {
                auto cfg = baseCfg();
                cfg.generateVolumeTetMesh = false;
                cfg.surfacePolicy = MxMesh::SurfaceMeshPolicy::QuadDominant;
                meshSelectedPart(cfg);
            }, QStringLiteral("对所选部件表面划分四边形占优壳网格"));
            gGen->updateLayout();
        }

        if (auto* gCtrl = ribbonHost->addGroup(QStringLiteral("网格"), QStringLiteral("控制与显示样式")))
        {
            addBtn(gCtrl, QStringLiteral("局部面加密"), "Mesh/jubuchicun.png", 0, 0, true, [this] {
                if (m_hostWindow) openFeatureModelingPanel(m_hostWindow, ModelingCommandKind::MeshLocalRefine);
            }, QStringLiteral("在选定局部孔面、圆角面或接触面上施加网格局部加密尺寸"));
            addBtn(gCtrl, QStringLiteral("质量光顺自愈"), "Mesh/meshSmooth.png", 0, 1, true, [this] {
                if (m_hostWindow) openFeatureModelingPanel(m_hostWindow, ModelingCommandKind::MeshQualityAndSmooth);
            }, QStringLiteral("检查单元雅可比与长宽比并执行网格质量光顺优化"));
            addBtn(gCtrl, QStringLiteral("质量云图"), "Mesh/check.png", 0, 2, false, [this] {
                const bool cur = m_session.primaryViewport
                    ? m_session.primaryViewport->renderSettings().meshQualityColorMode : false;
                setMeshQualityColorMode(!cur);
            }, QStringLiteral("在三维视口切换部件材质着色与单元质量分布云图"));
            addBtn(gCtrl, QStringLiteral("删除网格"), "Mesh/shanchu.png", 1, 2, false, [this] {
                clearAllMeshes();
            }, QStringLiteral("清除当前工作区全部有限元网格数据"));
            addBtn(gCtrl, QStringLiteral("仅特征边"), "CenterMainWindow/lunkuoxian.png", 0, 3, false, [this] {
                const bool isFeat = m_session.primaryViewport &&
                    (m_session.primaryViewport->renderSettings().femEdgeMode == MxRender::FemEdgeDisplayMode::FeatureEdgesOnly);
                setMeshEdgeDisplayMode(isFeat
                    ? MxRender::FemEdgeDisplayMode::ElementAndFeatureEdges
                    : MxRender::FemEdgeDisplayMode::FeatureEdgesOnly);
            }, QStringLiteral("切换显示全部单元边或仅显示网格几何特征折边"));
            addBtn(gCtrl, QStringLiteral("单元内缩"), "CenterMainWindow/wanggemoxing.png", 1, 3, false, [this] {
                const bool cur = m_session.primaryViewport
                    ? m_session.primaryViewport->renderSettings().meshShrinkEnabled : false;
                setMeshShrinkEnabled(!cur);
            }, QStringLiteral("开启或关闭有限元单元向心内缩检视效果"));
            gCtrl->updateLayout();
        }

        if (auto* gFlex = ribbonHost->addGroup(QStringLiteral("网格"), QStringLiteral("多体耦合与导出")))
        {
            addBtn(gFlex, QStringLiteral("多点约束连接"), "Connector/gangxinglianjie.png", 0, 0, true, [this] {
                if (m_hostWindow) openFeatureModelingPanel(m_hostWindow, ModelingCommandKind::MeshRbeSpider);
            }, QStringLiteral("打开刚性 RBE2 / 柔性分布 RBE3 多点约束蜘蛛网连接面板"));
            addBtn(gFlex, QStringLiteral("刚性连接RBE2"), "Connector/gangxinglianjie.png", 0, 1, false, [this] {
                addRbeSpiderOnSelectedFace(false);
            }, QStringLiteral("在当前所选孔面或配合面上自动生成中心参考点刚性 RBE2 连接"));
            addBtn(gFlex, QStringLiteral("柔性耦合RBE3"), "Connector/rouxinglianjie.png", 1, 1, false, [this] {
                addRbeSpiderOnSelectedFace(true);
            }, QStringLiteral("在当前所选承载面上自动生成中心参考点载荷分布 RBE3 连接"));
            addBtn(gFlex, QStringLiteral("导出 .inp"), "homepage/daochu3x.png", 0, 2, true, [this, mainWindow] {
                const QString p = QFileDialog::getSaveFileName(
                    mainWindow, QStringLiteral("导出有限元网格"), QStringLiteral("flexible_part_mesh.inp"),
                    QStringLiteral("FEA Input (*.inp)"));
                if (!p.isEmpty())
                    exportSelectedPartMeshInp(p);
            }, QStringLiteral("将所选部件有限元网格与耦合单元导出为 .inp 网格文件"));
            gFlex->updateLayout();
        }
    }

    bool MxMeshWorkbench::meshSelectedPart(const MxMesh::MeshSizingConfig& cfg,
                                           uint32_t explicitNodeId,
                                           bool syncSamePrototype)
    {
        uint32_t targetId = explicitNodeId;
        if (targetId == 0 && !m_session.selectionState.selectedHits.empty())
            targetId = m_session.selectionState.selectedHits.back().instanceNodeId;
        if (targetId == 0)
            targetId = m_session.selectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_session.document.node(targetId);
        if (!n || n->isSubAssembly)
            return meshEntireAssemblyParallel(cfg);

        const MxGeo::PartPrototype* proto = m_session.document.prototype(n->protoId);
        if (!proto)
            return false;

        const QString partName = n->name;
        const uint32_t nodeId  = n->nodeId;
        const uint32_t protoId = proto->protoId;
        const MxGeo::PartPrototype protoSnap = *proto;

        MxMesh::PartMeshData newMesh;
        QString err;
        bool wasCancelled = false;

        AsyncTaskOptions meshOpts;
        meshOpts.title = QStringLiteral("三维有限元网格剖分");
        meshOpts.initialStage = QStringLiteral("正在后台对 %1 执行三维约束 Delaunay 网格剖分...").arg(partName);
        meshOpts.cancellable = true;
        meshOpts.indeterminate = true;
        meshOpts.parent = m_hostWindow;

        const bool ok = runAsyncWithProgress(meshOpts, [&](AsyncTaskContext& ctx) -> bool {
            return MxMesh::MxMeshEngine::generatePrototypeMesh(protoSnap, cfg, newMesh, err, ctx.cancelFlag);
        }, &wasCancelled);

        if (!ok)
        {
            if (wasCancelled && err.isEmpty())
                err = QStringLiteral("网格剖分已由用户中止");
            m_session.log(QStringLiteral("[网格剖分失败] %1 — %2").arg(partName, err));
            return false;
        }

        if (syncSamePrototype)
        {
            const auto prevInst  = m_session.instanceMeshes;
            const auto prevProto = m_session.prototypeMeshes;
            const auto prevExcl  = m_session.protoMeshExcludedNodes;
            m_session.undoStack.push(
                QStringLiteral("同步同原型网格剖分: %1").arg(partName),
                [this, protoId, newMesh] {
                    m_session.prototypeMeshes[protoId] = newMesh;
                    for (const auto& cand : m_session.document.nodes())
                    {
                        if (!cand.isSubAssembly && cand.protoId == protoId)
                        {
                            m_session.instanceMeshes.erase(cand.nodeId);
                            m_session.protoMeshExcludedNodes.erase(cand.nodeId);
                        }
                    }
                    m_session.notifyTreeChanged();
                    m_session.notifyInspectorChanged();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [this, prevInst, prevProto, prevExcl] {
                    m_session.instanceMeshes         = prevInst;
                    m_session.prototypeMeshes        = prevProto;
                    m_session.protoMeshExcludedNodes = prevExcl;
                    m_session.notifyTreeChanged();
                    m_session.notifyInspectorChanged();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });

            m_session.log(QStringLiteral("[有限元网格剖分] %1 · 同步同原型 ×%2 -> %3")
                          .arg(partName)
                          .arg(m_session.document.prototypeInstanceCount(protoId))
                          .arg(newMesh.report.summaryLine()));
        }
        else
        {
            const bool hadPrevInst = (m_session.instanceMeshes.count(nodeId) > 0);
            const MxMesh::PartMeshData prevInstMesh = hadPrevInst
                ? m_session.instanceMeshes.at(nodeId)
                : MxMesh::PartMeshData{};
            const bool wasExcluded = (m_session.protoMeshExcludedNodes.count(nodeId) > 0);

            m_session.undoStack.push(
                QStringLiteral("网格剖分: %1").arg(partName),
                [this, nodeId, newMesh] {
                    m_session.instanceMeshes[nodeId] = newMesh;
                    m_session.protoMeshExcludedNodes.erase(nodeId);
                    m_session.notifyTreeChanged();
                    m_session.notifyInspectorChanged();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [this, nodeId, hadPrevInst, prevInstMesh, wasExcluded] {
                    if (hadPrevInst)
                        m_session.instanceMeshes[nodeId] = prevInstMesh;
                    else
                        m_session.instanceMeshes.erase(nodeId);
                    if (wasExcluded)
                        m_session.protoMeshExcludedNodes.insert(nodeId);
                    else
                        m_session.protoMeshExcludedNodes.erase(nodeId);
                    m_session.notifyTreeChanged();
                    m_session.notifyInspectorChanged();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });

            m_session.log(QStringLiteral("[有限元网格剖分] %1 -> %2")
                          .arg(partName)
                          .arg(newMesh.report.summaryLine()));
        }
        return true;
    }

    bool MxMeshWorkbench::meshEntireAssemblyParallel(const MxMesh::MeshSizingConfig& cfg)
    {
        const MxGeo::MxAssemblyDocument docSnap = m_session.document;
        std::unordered_map<uint32_t, MxMesh::PartMeshData> newMeshes;
        QString err;
        bool wasCancelled = false;

        AsyncTaskOptions asmOpts;
        asmOpts.title = QStringLiteral("全装配并行享元网格剖分");
        asmOpts.initialStage = QStringLiteral("正在后台多线程并行剖分 %1 份享元几何原型，驱动 %2 个实例...")
            .arg(docSnap.uniquePrototypeCount())
            .arg(docSnap.totalLeafInstanceCount());
        asmOpts.cancellable = true;
        asmOpts.indeterminate = true;
        asmOpts.parent = m_hostWindow;

        const bool ok = runAsyncWithProgress(asmOpts, [&](AsyncTaskContext& ctx) -> bool {
            return MxMesh::MxMeshEngine::generateAssemblyMeshesParallel(docSnap, cfg, newMeshes, err, ctx.cancelFlag);
        }, &wasCancelled);

        if (!ok)
        {
            if (wasCancelled && err.isEmpty())
                err = QStringLiteral("全装配网格剖分已由用户中止");
            m_session.log(QStringLiteral("[全装配并行剖分失败] %1").arg(err));
            return false;
        }

        const auto prevInst   = m_session.instanceMeshes;
        const auto prevMeshes = m_session.prototypeMeshes;
        const auto prevExcl   = m_session.protoMeshExcludedNodes;
        m_session.undoStack.push(
            QStringLiteral("全装配并行网格剖分"),
            [this, newMeshes] {
                m_session.instanceMeshes.clear();
                m_session.protoMeshExcludedNodes.clear();
                m_session.prototypeMeshes = newMeshes;
                m_session.notifyTreeChanged();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, prevInst, prevMeshes, prevExcl] {
                m_session.instanceMeshes         = prevInst;
                m_session.prototypeMeshes        = prevMeshes;
                m_session.protoMeshExcludedNodes = prevExcl;
                m_session.notifyTreeChanged();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        uint32_t sumNodes = 0, sumTets = 0, sumFreeEdges = 0, sumInverted = 0;
        for (const auto& kv : newMeshes)
        {
            sumNodes     += kv.second.report.nodeCount;
            sumTets      += kv.second.report.tetCount;
            sumFreeEdges += kv.second.report.freeBoundaryEdgeCount;
            sumInverted  += kv.second.report.invertedElementCount;
        }
        m_session.log(QStringLiteral("[并行享元剖分] 完成 %1 份原型网格，驱动 %2 个部件：总节点=%3，总四面体=%4，自由边=%5，反转单元=%6")
                      .arg(newMeshes.size())
                      .arg(m_session.document.totalLeafInstanceCount())
                      .arg(sumNodes).arg(sumTets).arg(sumFreeEdges).arg(sumInverted));
        return true;
    }

    bool MxMeshWorkbench::refineSelectedFacesAndRemesh(double localFaceSizeMm)
    {
        uint32_t targetNodeId = 0;
        MxMesh::MeshSizingConfig cfg;
        cfg.globalMaxSizeMm = m_defaultMaxSizeMm;
        cfg.globalMinSizeMm = std::min(localFaceSizeMm, m_defaultMinSizeMm);
        cfg.generateVolumeTetMesh = true;

        for (const auto& h : m_session.selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (targetNodeId == 0)
                targetNodeId = h.instanceNodeId;
            if (h.instanceNodeId == targetNodeId && h.topoKind == MxGeo::TopoKind::Face && h.subShapeIndex > 0)
                cfg.localFaceSizesMm[h.subShapeIndex] = localFaceSizeMm;
        }

        if (targetNodeId == 0 || cfg.localFaceSizesMm.empty())
        {
            m_session.log(QStringLiteral("[局部面加密提示] 请先在零件上拾取 1 个或多个目标曲面"));
            return false;
        }

        m_session.log(QStringLiteral("[局部尺寸场加密] 对 %1 个选中曲面施加 h=%2 mm 加密重剖分...")
                      .arg(cfg.localFaceSizesMm.size()).arg(localFaceSizeMm, 0, 'f', 2));
        return meshSelectedPart(cfg, targetNodeId);
    }

    int MxMeshWorkbench::autoFixSelectedPartPoorElements(double qualityThreshold)
    {
        uint32_t nid = m_session.selectedTreeNodeId();
        if (nid == 0 && !m_session.selectionState.selectedHits.empty())
            nid = m_session.selectionState.selectedHits.back().instanceNodeId;
        const MxGeo::AssemblyNode* n = m_session.document.node(nid);
        const MxMesh::PartMeshData* curMesh = n ? m_session.resolveNodeMesh(n->nodeId) : nullptr;
        if (!n || n->isSubAssembly || !curMesh)
        {
            m_session.log(QStringLiteral("[网格质量优化提示] 请先选中一个已完成网格剖分的零件"));
            return 0;
        }

        const QString partName = n->name;
        MxMesh::PartMeshData workMesh = *curMesh;
        const double minBefore = workMesh.report.minTetMeanRatio;
        int fixed = 0;

        AsyncTaskOptions fixOpts;
        fixOpts.title = QStringLiteral("劣质有限元单元自愈优化");
        fixOpts.initialStage = QStringLiteral("正在后台对 %1 执行三维内部顶点质量门控松弛...").arg(partName);
        fixOpts.cancellable = false;
        fixOpts.indeterminate = true;
        fixOpts.parent = m_hostWindow;

        runAsyncWithProgress(fixOpts, [&](AsyncTaskContext&) -> bool {
            fixed = MxMesh::MxMeshEngine::autoFixPoorElements(workMesh, qualityThreshold);
            return true;
        });

        const double minAfter = workMesh.report.minTetMeanRatio;
        m_session.instanceMeshes[n->nodeId] = std::move(workMesh);
        m_session.protoMeshExcludedNodes.erase(n->nodeId);
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(QStringLiteral("[劣质单元自愈] %1 优化 %2 处节点，最差均值比：%3 -> %4")
                      .arg(partName).arg(fixed).arg(minBefore, 0, 'f', 3).arg(minAfter, 0, 'f', 3));
        return fixed;
    }

    bool MxMeshWorkbench::addRbeSpiderOnSelectedFace(bool isRbe3, const QString& customName)
    {
        MxGeo::SmartPickHit faceHit;
        for (auto it = m_session.selectionState.selectedHits.rbegin();
             it != m_session.selectionState.selectedHits.rend(); ++it)
        {
            if (it->isValid() && it->topoKind == MxGeo::TopoKind::Face && it->subShapeIndex > 0)
            {
                faceHit = *it;
                break;
            }
        }
        if (!faceHit.isValid() && m_session.selectionState.hoveredHit.isValid() &&
            m_session.selectionState.hoveredHit.topoKind == MxGeo::TopoKind::Face)
        {
            faceHit = m_session.selectionState.hoveredHit;
        }
        if (!faceHit.isValid())
        {
            m_session.log(QStringLiteral("[多点连接提示] 请先在零件上拾取一个安装孔或配合曲面"));
            return false;
        }

        const MxGeo::AssemblyNode* n = m_session.document.node(faceHit.instanceNodeId);
        const MxGeo::PartPrototype* proto = n ? m_session.document.prototype(n->protoId) : nullptr;
        if (!n || !proto)
            return false;

        if (!m_session.resolveNodeMesh(n->nodeId))
        {
            MxMesh::MeshSizingConfig autoCfg;
            autoCfg.globalMaxSizeMm = m_defaultMaxSizeMm;
            autoCfg.globalMinSizeMm = m_defaultMinSizeMm;
            meshSelectedPart(autoCfg, n->nodeId, false);
        }

        MxMesh::PartMeshData* targetMesh = m_session.ensureMutableInstanceMesh(n->nodeId);
        if (!targetMesh)
            return false;

        QString err;
        if (!MxMesh::MxMeshEngine::createRbeSpiderOnFace(
                *targetMesh, *proto, faceHit.subShapeIndex, isRbe3, customName, err))
        {
            m_session.log(QStringLiteral("[多点连接失败] %1").arg(err));
            return false;
        }

        const auto& rbe = targetMesh->rbeSpiders.back();
        m_session.notifyTreeChanged();
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(QStringLiteral("[多点约束连接] 已在 %1 生成 %2 %3，耦合 %4 个表面节点")
                      .arg(n->name, isRbe3 ? QStringLiteral("RBE3 分布耦合") : QStringLiteral("RBE2 刚性耦合"), rbe.name)
                      .arg(rbe.slaveNodeIds.size()));
        return true;
    }

    bool MxMeshWorkbench::exportSelectedPartMeshInp(const QString& filePath, uint32_t explicitNodeId)
    {
        uint32_t nid = explicitNodeId;
        if (nid == 0 && !m_session.selectionState.selectedHits.empty())
            nid = m_session.selectionState.selectedHits.back().instanceNodeId;
        if (nid == 0)
            nid = m_session.selectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_session.document.node(nid);
        const MxMesh::PartMeshData* curMesh = n ? m_session.resolveNodeMesh(n->nodeId) : nullptr;
        if (!n || n->isSubAssembly || !curMesh)
        {
            m_session.log(QStringLiteral("[网格导出提示] 请先选中一个已完成有限元网格剖分的零件"));
            return false;
        }

        const QString partName = n->name;
        const MxMesh::PartMeshData meshSnap = *curMesh;
        const QMatrix4x4 worldMtx = m_session.document.effectiveWorldMatrix(n->nodeId, 0.0f);
        QString err;

        AsyncTaskOptions expOpts;
        expOpts.title = QStringLiteral("导出有限元网格 · inp");
        expOpts.initialStage = QStringLiteral("正在后台写出 %1 有限元节点与单元卡片...").arg(partName);
        expOpts.cancellable = false;
        expOpts.indeterminate = true;
        expOpts.parent = m_hostWindow;

        const bool ok = runAsyncWithProgress(expOpts, [&](AsyncTaskContext&) -> bool {
            return MxMesh::MxMeshEngine::exportPartMeshToInp(meshSnap, worldMtx, partName, filePath, err);
        });
        if (!ok)
        {
            m_session.log(QStringLiteral("[.inp 导出失败] %1").arg(err));
            return false;
        }
        m_session.log(QStringLiteral("[网格导出] 已将 %1 网格与多点连接写入 %2").arg(partName, filePath));
        return true;
    }

    MxMesh::MeshSizingConfig MxMeshWorkbench::recommendedConfigForTarget(uint32_t explicitNodeId) const
    {
        MxMesh::MeshSizingConfig cfg;
        cfg.globalMaxSizeMm = m_defaultMaxSizeMm;
        cfg.globalMinSizeMm = m_defaultMinSizeMm;

        uint32_t targetId = explicitNodeId;
        if (targetId == 0 && !m_session.selectionState.selectedHits.empty())
            targetId = m_session.selectionState.selectedHits.back().instanceNodeId;
        if (targetId == 0)
            targetId = m_session.selectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_session.document.node(targetId);
        if (n && !n->isSubAssembly)
        {
            if (const MxGeo::PartPrototype* proto = m_session.document.prototype(n->protoId))
                MxMesh::MxMeshEngine::recommendPartSizing(*proto, cfg.globalMaxSizeMm, cfg.globalMinSizeMm);
        }
        else
        {
            cfg.autoScalePerPrototype = true;
        }
        return cfg;
    }

    void MxMeshWorkbench::setMeshQualityColorMode(bool enabled)
    {
        if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().meshQualityColorMode = enabled;
        if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().meshQualityColorMode = enabled;
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(enabled
            ? QStringLiteral("[网格质量云图] 已开启单元质量染色显示")
            : QStringLiteral("[网格质量云图] 已恢复按部件外观颜色显示网格"));
    }

    void MxMeshWorkbench::setMeshEdgeDisplayMode(MxRender::FemEdgeDisplayMode mode)
    {
        if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().femEdgeMode = mode;
        if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().femEdgeMode = mode;
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        const QString desc = (mode == MxRender::FemEdgeDisplayMode::FeatureEdgesOnly)
            ? QStringLiteral("仅显示特征轮廓边")
            : (mode == MxRender::FemEdgeDisplayMode::NoMeshEdges
                ? QStringLiteral("隐藏全部网格边线")
                : QStringLiteral("显示全部单元边与特征轮廓边"));
        m_session.log(QStringLiteral("[网格显示样式] %1").arg(desc));
    }

    void MxMeshWorkbench::setMeshShrinkEnabled(bool enabled)
    {
        if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().meshShrinkEnabled = enabled;
        if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().meshShrinkEnabled = enabled;
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(enabled
            ? QStringLiteral("[单元内缩检视] 已开启 0.86 向心内缩视图")
            : QStringLiteral("[单元内缩检视] 已恢复连续水密网格视图"));
    }

    void MxMeshWorkbench::setShowFiniteElementMesh(bool visible)
    {
        if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().showFiniteElementMesh = visible;
        if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().showFiniteElementMesh = visible;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMeshWorkbench::clearAllMeshes()
    {
        if (!m_session.hasAnyMesh())
            return;
        const auto prevInst  = m_session.instanceMeshes;
        const auto prevProto = m_session.prototypeMeshes;
        const auto prevExcl  = m_session.protoMeshExcludedNodes;
        m_session.undoStack.push(
            QStringLiteral("清空全部有限元网格"),
            [this] {
                m_session.clearAllMeshesDirect();
                m_session.notifyTreeChanged();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, prevInst, prevProto, prevExcl] {
                m_session.instanceMeshes         = prevInst;
                m_session.prototypeMeshes        = prevProto;
                m_session.protoMeshExcludedNodes = prevExcl;
                m_session.notifyTreeChanged();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
        m_session.log(QStringLiteral("[有限元网格] 已清空当前网格缓存"));
    }
} // namespace MxUi
