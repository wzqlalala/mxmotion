#pragma once

#include "Foundation/MxUndoStack.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshEngine.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "RenderBgfx/MxPostOverlayTypes.h"
#include "RenderBgfx/MxTransformGizmo.h"
#include "Sketch/MxSketchDocument.h"

#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace MxUi
{
    // =========================================================================
    // 工作区文档与场景共享会话层（解耦 MxMainWindow 与各业务 Workbench 的单一数据源）
    // =========================================================================
    class MxWorkspaceSession final : public QObject
    {
        Q_OBJECT
    public:
        explicit MxWorkspaceSession(QObject* parent = nullptr)
            : QObject(parent)
        {
            selectionState.allSketches            = &sketches;
            selectionState.transformGizmo         = &transformGizmo;
            selectionState.instanceMeshes         = &instanceMeshes;
            selectionState.prototypeMeshes        = &prototypeMeshes;
            selectionState.protoMeshExcludedNodes = &protoMeshExcludedNodes;
            selectionState.postState              = &postRenderState;
        }

        // 查询指定装配零件节点关联的有限元网格（单实例独立网格优先，未单独排除时回退至全装配享元网格）
        const MxMesh::PartMeshData* resolveNodeMesh(uint32_t nodeId) const
        {
            const auto* nd = document.node(nodeId);
            if (!nd || nd->isSubAssembly)
                return nullptr;
            return MxMesh::resolveNodeMesh(
                nd->nodeId, nd->protoId, &instanceMeshes, &prototypeMeshes, &protoMeshExcludedNodes);
        }

        // 写时复制获取指定零件节点的独立可修改网格（保证对单颗螺栓加 RBE 连接或光顺修复绝不污染其他同规格螺栓）
        MxMesh::PartMeshData* ensureMutableInstanceMesh(uint32_t nodeId)
        {
            const auto* nd = document.node(nodeId);
            if (!nd || nd->isSubAssembly)
                return nullptr;
            auto itInst = instanceMeshes.find(nodeId);
            if (itInst != instanceMeshes.end() && !itInst->second.isEmpty())
                return &itInst->second;
            const auto* cur = resolveNodeMesh(nodeId);
            if (!cur)
                return nullptr;
            auto inserted = instanceMeshes.insert_or_assign(nodeId, *cur);
            return &inserted.first->second;
        }

        // 仅删除单个部件实例的网格（不影响共享同一几何原型的其他部件）
        bool removeNodeMesh(uint32_t nodeId)
        {
            const auto* nd = document.node(nodeId);
            if (!nd || nd->isSubAssembly)
                return false;
            const bool hadMesh = (resolveNodeMesh(nodeId) != nullptr);
            instanceMeshes.erase(nodeId);
            if (prototypeMeshes.count(nd->protoId) > 0)
            {
                protoMeshExcludedNodes.insert(nodeId);
                bool anyRemainingUsingProto = false;
                for (const auto& cand : document.nodes())
                {
                    if (!cand.isSubAssembly && cand.protoId == nd->protoId &&
                        instanceMeshes.count(cand.nodeId) == 0 &&
                        protoMeshExcludedNodes.count(cand.nodeId) == 0)
                    {
                        anyRemainingUsingProto = true;
                        break;
                    }
                }
                if (!anyRemainingUsingProto)
                {
                    prototypeMeshes.erase(nd->protoId);
                    for (const auto& cand : document.nodes())
                    {
                        if (cand.protoId == nd->protoId)
                            protoMeshExcludedNodes.erase(cand.nodeId);
                    }
                }
            }
            return hadMesh;
        }

        bool hasAnyMesh() const
        {
            for (const auto& nd : document.nodes())
            {
                if (!nd.isSubAssembly && resolveNodeMesh(nd.nodeId) != nullptr)
                    return true;
            }
            return !instanceMeshes.empty() || !prototypeMeshes.empty();
        }

        void clearAllMeshesDirect()
        {
            instanceMeshes.clear();
            prototypeMeshes.clear();
            protoMeshExcludedNodes.clear();
        }

        MxSketch::MxSketchDocument* activeSketch() const
        {
            if (activeSketchIndex < 0 || activeSketchIndex >= static_cast<int>(sketches.size()))
                return nullptr;
            return sketches[static_cast<std::size_t>(activeSketchIndex)].get();
        }

        float currentExplosionFactor() const
        {
            return primaryViewport ? primaryViewport->renderSettings().explosionFactor : 0.0f;
        }

        uint32_t selectedTreeNodeId() const
        {
            return querySelectedTreeNodeId ? querySelectedTreeNodeId() : 0u;
        }

        void selectTreeNode(uint32_t nodeId)
        {
            if (onSelectTreeNode)
                onSelectTreeNode(nodeId);
        }

        void notifyTreeChanged()
        {
            emit treeRefreshRequested();
        }

        void notifyPrototypesChanged()
        {
            emit prototypeRefreshRequested();
        }

        void notifyInspectorChanged()
        {
            emit inspectorRefreshRequested();
        }

        void notifyAllViewsChanged()
        {
            emit treeRefreshRequested();
            emit prototypeRefreshRequested();
            emit inspectorRefreshRequested();
            MxRender::MxBgfxContext::instance().requestFrame();
        }

        void log(const QString& msg)
        {
            emit logMessageEmitted(msg);
        }

        void setStatus(const QString& text)
        {
            emit statusBannerEmitted(text);
        }

        // 核心领域文档与渲染状态
        MxGeo::MxAssemblyDocument document;
        MxFound::MxUndoStack undoStack;
        MxRender::SceneSelectionState selectionState;
        MxRender::MxTransformGizmo transformGizmo;
        std::vector<std::unique_ptr<MxSketch::MxSketchDocument>> sketches;
        int activeSketchIndex = -1;
        std::unordered_map<uint32_t, MxMesh::PartMeshData> instanceMeshes;  // 按部件实例 nodeId 独立绑定的网格（默认）
        std::unordered_map<uint32_t, MxMesh::PartMeshData> prototypeMeshes; // 全装配并行剖分或显式勾选同步时的享元网格池
        std::unordered_set<uint32_t> protoMeshExcludedNodes;                // 单件删除享元网格后的实例排除标记
        MxRender::UnifiedPostRenderState postRenderState;

        // 视口引用（由壳层初始化注入）
        MxRender::MxBgfxViewport* primaryViewport   = nullptr;
        MxRender::MxBgfxViewport* secondaryViewport = nullptr;
        MxRender::MxBgfxViewport* activeViewport    = nullptr;

        // 树当前选中查询与定位桥接
        std::function<uint32_t()> querySelectedTreeNodeId;
        std::function<void(uint32_t)> onSelectTreeNode;

    signals:
        void treeRefreshRequested();
        void prototypeRefreshRequested();
        void inspectorRefreshRequested();
        void logMessageEmitted(const QString& message);
        void statusBannerEmitted(const QString& statusText);
    };
} // namespace MxUi
