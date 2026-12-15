#pragma once

#include "Foundation/MxGcsTypes.h"
#include "PluginBridge/MxHostProviders.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "Sketch/MxSketchDocument.h"
#include "UiShell/MxWorkspaceSession.h"

#include <QObject>

namespace MxUi
{
    class MxMainWindow;

    // =========================================================================
    // 独立二维/三维约束草图工作台模块（实现 MechCommon::IWorkbenchModule）
    // 负责注册“草图”功能区页签、视口交互式草图工具、GCS 几何/尺寸约束与草图面板
    // =========================================================================
    class MxSketchWorkbench final : public QObject,
                                    public MechCommon::IWorkbenchModule
    {
        Q_OBJECT
    public:
        explicit MxSketchWorkbench(MxWorkspaceSession& session,
                                   MxMainWindow* hostWindow,
                                   QObject* parent = nullptr);
        ~MxSketchWorkbench() override = default;

        QString moduleId() const override { return QStringLiteral("MxSim.Sketch.Workbench"); }
        void onMainWindowCreated(QMainWindow* mainWindow,
                                 MechMainWindow::IRibbonHost* ribbonHost) override;

        static QString formatCustomerSketchStatus(const MxSketch::MxSketchDocument& sk);

        MxSketch::MxSketchDocument* createNew2DSketch(int fallbackDatumIndex = 0, bool alignCamera = true);
        MxSketch::MxSketchDocument* createNew2DSketchOnDatum(uint32_t datumId, bool alignCamera = true);
        MxSketch::MxSketchDocument* createNew3DSpatialSketch();
        void activateSketchByIndex(int sketchIndex);
        void deleteSketchByIndex(int sketchIndex);
        void clearAllSketches();
        void exitActiveSketch();
        void orientCameraToActiveSketch();
        MxGcs::SolveDiagnosis solveActiveSketch();
        bool runGcsProtocolSelfCheck();

        void activateInteractiveSketchTool(MxRender::SketchDrawTool tool, bool ensure2DSketchIfNone = true);
        void applyInteractiveSketchConstraint(int constraintMode);
        void onViewportSketchEntityPicked();
        void openCreateSketchWizardPanel(bool reattachExisting = false);
        void openSketchToolPanel(MxRender::SketchDrawTool tool);
        void openSketchOffsetPanel();
        void openSketchMirrorPanel();
        void openSketchPatternPanel();
        void openGeometricConstraintPanel();
        void openInteractiveSketchPanel(bool armFaceReattach = false);
        void openSketchFeaturePanel(int featureMode /*0=Extrude, 1=Revolve, 2=SweepPipe*/);
        void toggleSketchPlaneSectionClip();
        bool isSketchPlaneSectionClipped() const { return m_sketchSectionClipActive; }

        uint32_t extrudeActiveSketch(double depthMm, bool symmetricMidplane = false, const QString& partName = QString());
        uint32_t revolveActiveSketch(double angleDeg = 360.0, MxGcs::EntityId axisLineId = 0, const QString& partName = QString());
        uint32_t sweepActive3DSketchPipe(double outerRadiusMm,
                                         double innerRadiusMm,
                                         double bendFilletRadiusMm,
                                         const QString& partName = QString());

    private:
        MxWorkspaceSession& m_session;
        MxMainWindow* m_hostWindow = nullptr;
        MechMainWindow::IRibbonHost* m_ribbonHost = nullptr;
        int m_pendingSketchConstraintMode = -1;
        bool m_sketchSectionClipActive = false;
    };
} // namespace MxUi
