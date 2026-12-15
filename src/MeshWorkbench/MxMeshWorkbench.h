#pragma once

#include "MeshKernel/MxMeshEngine.h"
#include "PluginBridge/MxHostProviders.h"
#include "UiShell/MxWorkspaceSession.h"

#include <QObject>

namespace MxUi
{
    class MxMainWindow;

    // =========================================================================
    // 独立自研有限元网格剖分与多点耦合工作台模块（实现 MechCommon::IWorkbenchModule）
    // 负责注册“网格”功能区页签、体/面网格生成、局部面加密、质量光顺自愈、RBE2/RBE3 与导出
    // =========================================================================
    class MxMeshWorkbench final : public QObject,
                                  public MechCommon::IWorkbenchModule
    {
        Q_OBJECT
    public:
        explicit MxMeshWorkbench(MxWorkspaceSession& session,
                                 MxMainWindow* hostWindow,
                                 QObject* parent = nullptr);
        ~MxMeshWorkbench() override = default;

        QString moduleId() const override { return QStringLiteral("MxSim.Mesh.Workbench"); }
        void onMainWindowCreated(QMainWindow* mainWindow,
                                 MechMainWindow::IRibbonHost* ribbonHost) override;

        bool meshSelectedPart(const MxMesh::MeshSizingConfig& cfg,
                              uint32_t explicitNodeId = 0,
                              bool syncSamePrototype = false);
        bool meshEntireAssemblyParallel(const MxMesh::MeshSizingConfig& cfg);
        bool refineSelectedFacesAndRemesh(double localFaceSizeMm);
        int  autoFixSelectedPartPoorElements(double qualityThreshold = 0.30);
        bool addRbeSpiderOnSelectedFace(bool isRbe3, const QString& customName = QString());
        bool exportSelectedPartMeshInp(const QString& filePath, uint32_t explicitNodeId = 0);
        MxMesh::MeshSizingConfig recommendedConfigForTarget(uint32_t explicitNodeId = 0) const;
        void setMeshQualityColorMode(bool enabled);
        void setMeshEdgeDisplayMode(MxRender::FemEdgeDisplayMode mode);
        void setMeshShrinkEnabled(bool enabled);
        void setShowFiniteElementMesh(bool visible);
        void clearAllMeshes();

        double defaultMaxSizeMm() const { return m_defaultMaxSizeMm; }
        double defaultMinSizeMm() const { return m_defaultMinSizeMm; }
        void setDefaultMeshSizes(double maxMm, double minMm)
        {
            m_defaultMaxSizeMm = maxMm;
            m_defaultMinSizeMm = minMm;
        }

    private:
        MxWorkspaceSession& m_session;
        MxMainWindow* m_hostWindow = nullptr;
        double m_defaultMaxSizeMm = 6.5;
        double m_defaultMinSizeMm = 1.8;
    };
} // namespace MxUi
