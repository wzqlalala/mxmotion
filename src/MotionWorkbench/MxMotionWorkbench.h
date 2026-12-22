#pragma once

#include "Foundation/MxUndoStack.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"
#include "MotionCore/MxFlexStressRecovery.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "PluginBridge/MxHostProviders.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "RenderBgfx/MxPostOverlayTypes.h"

#include "MultiphysicsSchematicDialog.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <atomic>
#include <map>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class QTreeWidget;
namespace MotionOcc { struct NativeCablePolylineSample; }
namespace MxUi { class MxExprBuilderWidget; }
class QTreeWidgetItem;

namespace ads
{
    class CDockManager;
    class CDockWidget;
}

namespace MxMotionUi
{
    // 模型树自定义角色：存储多体集合名称、实体 ID 与合法性告警提示
    inline constexpr int kMotionTreeCollectionRole = Qt::UserRole + 31;
    inline constexpr int kMotionTreeEntityIdRole   = Qt::UserRole + 32;
    inline constexpr int kMotionTreeWarnTextRole   = Qt::UserRole + 33;

    class MxMotionResultMonitor;
    struct SurfaceClearanceSummary
    {
        bool valid = false;
        int worstFrame = 0;
        double worstTimeSec = 0.0;
        double minDistanceMm = 0.0;     // >0 最小净空距离；<0 表示发生穿透干涉
        double maxPenetrationMm = 0.0;  // >=0 最大干涉穿透深度
        int bodyAId = -1;
        int bodyBId = -1;
        QVector3D worldPtA{0.0f, 0.0f, 0.0f};
        QVector3D worldPtB{0.0f, 0.0f, 0.0f};
        QVector<double> timesSec;
        QVector<double> signedDistancesMm;
    };

    struct HostWorkspaceBindings
    {
        QMainWindow* mainWindow = nullptr;
        MxGeo::MxAssemblyDocument* assemblyDoc = nullptr;
        MxRender::SceneSelectionState* selectionState = nullptr;
        std::unordered_map<uint32_t, MxMesh::PartMeshData>* instanceMeshes = nullptr;
        std::unordered_map<uint32_t, MxMesh::PartMeshData>* prototypeMeshes = nullptr;
        std::unordered_set<uint32_t>* protoMeshExcludedNodes = nullptr;
        MxFound::MxUndoStack* undoStack = nullptr;

        const MxMesh::PartMeshData* resolveNodeMesh(uint32_t nodeId, uint32_t protoId) const
        {
            return MxMesh::resolveNodeMesh(
                nodeId, protoId, instanceMeshes, prototypeMeshes, protoMeshExcludedNodes);
        }

        void clearAllMeshes() const
        {
            if (instanceMeshes)
                instanceMeshes->clear();
            if (prototypeMeshes)
                prototypeMeshes->clear();
            if (protoMeshExcludedNodes)
                protoMeshExcludedNodes->clear();
        }
        MxRender::MxBgfxViewport* primaryViewport = nullptr;
        MxRender::MxBgfxViewport* secondaryViewport = nullptr;
        MxRender::UnifiedPostRenderState* postRenderState = nullptr;
        ads::CDockManager* dockManager = nullptr;
        ads::CDockWidget* centralViewportDock = nullptr;
        ads::CDockWidget* logDock = nullptr;
        std::function<void(const QString&)> appendLog;
        std::function<void()> requestTreeRefresh;
        std::function<void(const QString&)> setStatusBanner;
    };

    // 多体动力学 + 机电液多物理场 + 前后处理云图变形动画大一统工作台模块
    // 标准实现 IWorkbenchModule + IModelStreamParticipant 插件门面契约
    class MxMotionWorkbench final : public QObject,
                                    public MechCommon::IWorkbenchModule,
                                    public MechCommon::IModelStreamParticipant
    {
        Q_OBJECT
    public:
        explicit MxMotionWorkbench(QObject* parent = nullptr);
        ~MxMotionWorkbench() override;

        void bindHostWorkspace(const HostWorkspaceBindings& bindings);

        // --- MechCommon::IWorkbenchModule ---
        QString moduleId() const override { return QStringLiteral("MxSim.Motion.Unified"); }
        QString splashImagePath() const override { return QStringLiteral(":/mMainWidgets/Icon/start_Motion.png"); }
        void onMainWindowCreated(QMainWindow* mainWindow,
                                 MechMainWindow::IRibbonHost* ribbonHost) override;

        // --- MechCommon::IModelStreamParticipant (.mxstudio / MXEX 扩展工程块读写) ---
        QString participantId() const override { return QStringLiteral("MxSim.Motion.NativeDocument.v2"); }
        QByteArray serializeModel(int modelID) const override;
        void deserializeModel(int modelID, const QByteArray& payload) override;
        void clearModel(int modelID) override;

        // --- 文档与求解/后处理直接访问接口（供界面与自动化回归测试统一驱动） ---
        MotionOcc::NativeMotionDocument& motionDocument() { return m_motionDoc; }
        const MotionOcc::NativeMotionDocument& motionDocument() const { return m_motionDoc; }
        void commitMotionDocument(MotionOcc::NativeMotionDocument nextDoc, const QString& undoTitle);
        void applyMotionDocumentDirect(const MotionOcc::NativeMotionDocument& snapDoc);
        static bool unbindRemovedAssemblyNodes(MotionOcc::NativeMotionDocument& doc,
                                               const std::vector<uint32_t>& removedNodeIds);
        void upsertMotionEntityLive(const QString& collection,
                                    const QJsonObject& updatedRow,
                                    const QString& undoTitle = {});
        void syncMaterialsFromAssemblyAndPropagate();
        void openMaterialManagerFromWorkbench(uint32_t focusMaterialId = 0);

        // 自动柔性体推荐网格尺寸计算、内存四面体网格 + RBE 蜘蛛束生成与三维视口高亮预览
        double recommendAutoFlexElementSize(int bodyId) const;
        bool generateAndPreviewAutoFlexMesh(int autoFlexId,
                                            bool forceRemesh = false,
                                            QString* outError = nullptr);
        void highlightBodyPartsInViewport(const std::vector<int>& bodyIds,
                                          bool clearWhenEmpty = true);
        void highlightDualBodiesInViewport(int actionBodyId,
                                           int baseBodyId = -1,
                                           const QColor& actionBoxCol = QColor(228, 58, 58, 122),
                                           const QColor& baseBoxCol   = QColor(36, 128, 255, 122),
                                           int extraBaseBodyId = -1);
        void setPanelTransientMarkers(const std::vector<MxRender::TransientPointMarker3D>& points,
                                      const std::vector<MxRender::TransientDirectionMarker3D>& directions = {});
        void clearPanelTransientHighlights();
        QVector3D bodyLocalToWorldPoint(int bodyId, const QVector3D& localOrWorldPt, bool subtractComWhenSaving = false) const;
        double activeScenarioEndTimeSec(double fallbackSec = 10.0) const;

        const MotionOcc::RigidResult* lastSolvedResult() const
        {
            return m_hasSolvedResult ? &m_lastResult : nullptr;
        }
        const MotionOcc::NativeMotionInput* lastPreparedInput() const
        {
            return m_hasSolvedResult ? &m_lastPreparedInput : nullptr;
        }
        // 只有方案、输入快照、运行结果成对匹配时，才可用于回放或写出。
        const MotionOcc::RigidResult* solvedResultForScenario(int scenarioId) const
        {
            const auto result=m_resultsByScenario.find(scenarioId);
            const auto input=m_inputsByScenario.find(scenarioId);
            if (scenarioId<0 || result==m_resultsByScenario.end() || input==m_inputsByScenario.end() ||
                result->second.scenarioId!=scenarioId || input->second.scenario.id!=scenarioId ||
                result->second.frames.empty()) return nullptr;
            return &result->second;
        }
        bool hasScenarioSolvedResult(int scenarioId) const
        {
            return solvedResultForScenario(scenarioId)!=nullptr;
        }
        bool ensureScenarioResult(int scenarioId,const QString& requiredRun={});
        const std::map<int, MotionOcc::RigidResult>& allSolvedScenarioResults() const
        {
            return m_resultsByScenario;
        }
        bool activateScenarioResult(int scenarioId);
        bool activateResultRun(const QString& runId);
        void openResultHistory();
        int createScenarioFromFrame(int frame,bool velocities,bool repeatActions,QString* error=nullptr);
        int savedRunCount() const { return int(m_resultsByScenario.size()+m_pastRuns.size()); }
        int activeScenarioId() const noexcept { return m_activeScenarioId; }

        MxMotionPlotDockWidget* plotDockWidget() const { return m_plotWidget; }
        ads::CDockWidget* plotDock() const { return m_plotDock; }
        const HostWorkspaceBindings& hostBindings() const noexcept { return m_host; }

        // --- 多体模型、仿真结果 (.mxmres)、模态中性文件 (.mnf)、外部有限元网格 (.inp/.cdb/.bdf) 与 FMI 联合仿真包读写 ---
        bool importMotionModelFile(const QString& filePath, QString* outError = nullptr);
        bool exportMotionModelFile(const QString& filePath, QString* outError = nullptr);
        bool exportMotionResultArchive(const QString& filePath, int scenarioId = -1, QString* outError = nullptr);
        bool importMotionResultArchive(const QString& filePath, QString* outError = nullptr);
        bool exportAutoFlexToMnfFile(int autoFlexId, const QString& filePath, QString* outError = nullptr);
        int  importMnfFlexBodyFile(const QString& filePath, int targetBodyId = -1, bool openPanel = true, QString* outError = nullptr);
        int  importExternalFeMeshToAutoFlex(const QString& filePath, int targetBodyId = -1, bool openPanel = true, QString* outError = nullptr);
        bool exportFmiAndSimulinkCoSimBundle(const QString& outputDir, const QJsonObject& exportSpec, QString* outError = nullptr);

        // 一键建体 / 指定部件建体 / 智能同轴建副 / 新建与编辑任意集合实体
        int createBodiesOneKey(bool groupBySubAssembly = false);
        int createBodyFromPartNode(uint32_t partNodeId, bool openPanel = true);
        int createCoaxialJointsOneKey(const QString& defaultJointType = QStringLiteral("Revolute"));
        void openMateJointRecommendations();
        int createDefaultEntity(const QString& collection, const QString& subType = {}, bool openPanel = true);
        bool computeAssignedPartsMassProps(const std::vector<uint32_t>& nodeIds,
                                           double& outMassKg,
                                           QVector3D& outComMm,
                                           std::array<double, 6>& outInertiaKgMm2,
                                           double overrideDensityKgMm3 = 0.0) const;

        // 按领域模块化的 1:1 原生 mPanelBase 参数面板入口
        void openEntityEditorPanel(const QString& collection, int id);
        void openBodyEditorPanel(int bodyId);
        void openBodyBatchPanel();
        void openMarkerEditorPanel(int markerId);
        void openJointEditorPanel(int jointId);
        void openCouplingEditorPanel(int couplingId);
        void openDriveEditorPanel(int driveId);
        void openBodyDriveEditorPanel(int bodyDriveId);
        void openSpringEditorPanel(int springId);
        void openStopOrCableEditorPanel(const QString& collection, int id);
        void openFlexibleCableEditorPanel(int cableId);
        void openPulleyCableEditorPanel(int cableId);
        void openVectorForceOrBushingPanel(int forceId, const QString& forceCollection = QStringLiteral("vectorForces"));
        void openContactEditorPanel(int contactId);
        void openContactBatchPanel();
        void openAutoFlexEditorPanel(int autoFlexId);
        void inspectFlexInterfaceGroups(int autoFlexId=-1);
        void openFlexDeckDialog(int autoFlexId=-1);
        void openImportedMnfPanel(int mnfId);
        void openSensorEditorPanel(int sensorId);
        void openControllerEditorPanel(int controllerId);
        void openControlInputEditorPanel(int inputId);
        void openMultiphysicsEntityPanel(const QString& collection, int id);
        void openHydraulicFluidPanel();
        void locateInMultiphysicsSchematic(const QString& collection, int id);
        void openScenarioEditorPanel(int scenarioId);
        void openQuickModelingWizardPanel();
        void openClearanceAnalysisPanel();
        void openMotionGeometryPanel(bool startWithEnvelope=false);
        void openElectroImportPanel(int importId = -1);
        void openCoSimExportPanel(int exportId = -1);
        void openLoadExportPanel(int preselectedFormat = -1);
        void openCurveConfigPanel(int scenarioId = -1);
        void openLinearizationAndFrfPanel(bool focusEigenModesOnly = false);
        void showLinearizationInspectorDialog(const MotionOcc::LinearizedStateSpaceResult& ss,
                                              const MotionOcc::FrequencyResponseResult& frf,
                                              int initialTab = 0);
        void openBatchScenarioPanel();
        void openOptimizationPanel(int initialMode = 0);
        void openTemplateLibraryPanel(int category = 0);
        bool buildParameterizedDrivetrainTemplate(int drivetrainKind,
                                                  const QVector<double>& params,
                                                  QString* outError = nullptr);
        void openScriptAutomationPanel(int initialTab = 0);
        void showDiagnosticsDialog(int scenarioId = -1);
        void openVideoExportDialog();
        void openReportBuilderDialog();
        void openAnimationAndContourPanel(bool defaultToVonMisesStress = false, bool inspectCables = false, bool dynamics = false);
        void openModalInspectorPanel(int autoFlexId = -1);
        void openMultiphysicsSchematicDialog();
        void showCurvePlotDock(bool fftSpectrumMode = false);
        void showMeasurementMonitor();
        void openActionSequence(int scenarioId=-1,int actionId=-1);
        bool editAcceptedCondition(QWidget* owner,const QString& unit,QString& expression);
        bool isHistoricalResult() const noexcept { return m_resultIsHistorical; }
        bool exportMeasurementCsv(const QString& filePath, QString* error=nullptr);
        bool exportMeasurementSelectionCsv(const QString& path,bool currentFrame,QString* error=nullptr);
    bool exportMeasurementGeometryCsv(const QString& filePath, QString* error=nullptr);

        // 三维视口几何拾取联动与三维多体符号射线点选
        bool onViewportPickForActivePanel(const MxGeo::SmartPickHit& hit);
        bool hasActivePanelPickReceiver() const noexcept { return static_cast<bool>(m_activePanelPickReceiver); }
        bool pickAndActivateMotionGlyphAtRay(const QVector3D& rayOrigin,
                                             const QVector3D& rayDir,
                                             float pickRadiusMm = 14.0f);

        // 模型树合法性校验、生命周期操作（重命名防重、安全克隆、级联清理删除、刚柔切换）与树节点填充
        QString computeEntityValidationIssue(const QString& collection, const QJsonObject& row) const;
        bool renameMotionEntity(const QString& collection, int id, const QString& newName, QString* outError = nullptr);
        int  cloneMotionEntity(const QString& collection, int id, bool openPanel = true);
        bool deleteMotionEntityWithCleanup(const QString& collection, int id);
        bool switchBodyFlexCouplingState(int bodyId, bool enableFlex);
        void enforceFlexBodyMutualExclusion(MotionOcc::NativeMotionDocument& doc,
                                            const QString& activeFlexCollection,
                                            int activeFlexId,
                                            int targetBodyId) const;

        void populateMotionTreeNodes(QTreeWidgetItem* rootItem, const QString& textFilter, int sortMode = 0);
        bool handleMotionTreeItemClicked(QTreeWidgetItem* item);
        void notifyNonMotionTreeSelected();
        bool handleMotionTreeItemDoubleClicked(QTreeWidgetItem* item);
        bool toggleMotionTreeItemEnabled(QTreeWidgetItem* item);
        bool buildMotionTreeContextMenu(QTreeWidgetItem* item, QMenu* menu);
        bool handleMotionTreeKeyShortcut(QTreeWidgetItem* item, int qtKey);

        // 求解、模态检查、诊断、状态空间线性化与跨软件载荷导出
        bool runSolveScenario(int scenarioId = -1, QString* outError = nullptr);
        bool runKinematicScenario(double durationSec = 1.0, double stepSec = 0.01, QString* outError = nullptr);
        bool runQuasiStaticScenario(double durationSec = 1.0, double stepSec = 0.05, QString* outError = nullptr);
        bool inspectAutoFlexModes(int autoFlexId, MotionOcc::RigidFlexResult& outModalRes, QString* outError = nullptr);
        MotionOcc::MotionDiagnosticReport runFullDiagnostics(int scenarioId = -1);
        bool runLinearizationAndFrf(MotionOcc::LinearizedStateSpaceResult& outStateSpace,
                                    MotionOcc::FrequencyResponseResult& outFrf,
                                    QString* outError = nullptr);
        bool exportJointLoadsToFile(const QString& filePath,
                                    int jointId,
                                    MotionOcc::NativeLoadFormat format,
                                    QString* outError = nullptr);
        bool exportMxStructuralLoadCases(const QString& filePath,
                                         int bodyId,
                                         QString* outError = nullptr);

        // 后处理动画帧定位、物理量云图切换、变形放大倍率控制与三维符号同步
        void setContourQuantity(MxMotionCore::FlexDynamicQuantity quantity);
        MxMotionCore::FlexDynamicQuantity contourQuantity() const noexcept { return m_contourQuantity; }
        void setContourAdaptiveScale(bool adaptive) { m_contourAdaptiveScale = adaptive; syncViewportSymbolsAndPostFrame(); }
        bool contourAdaptiveScale() const noexcept { return m_contourAdaptiveScale; }
        void setContourFlexScope(int scope);
        int  contourFlexScope() const noexcept { return m_contourFlexScope; }
        void setContourColormap(MxRender::ContourColormapKind cmap, bool discreteBands = true);
        void setDeformationScale(double scale);
        double deformationScale() const noexcept { return m_deformScale; }
        void seekAnimationTime(double timeSec);
        void seekAnimationFrame(int frameIndex);
        int  currentAnimationFrameIndex() const;
        double currentAnimationTimeSec() const noexcept { return m_currentAnimTimeSec; }
        bool jumpToPeakFlexHotspotFrame();
        bool setFlexEnvelopeVisible(bool enabled);
        bool flexEnvelopeVisible() const { return m_showFlexEnvelope; }
        bool exportFlexEnvelope(const QString& path, QString& error);
        const MxMotionCore::VirtualStrainGaugeReport& flexPeak() const { return m_latestHotspotReport; }
        void setAnimationPlaying(bool playing);
        bool isAnimationPlaying() const noexcept { return m_animTimer.isActive(); }
        void setAnimationLoopEnabled(bool loop) noexcept { m_animLoop = loop; }
        bool isAnimationLoopEnabled() const noexcept { return m_animLoop; }
        void setAnimationPlaySpeed(double speed) noexcept { m_playSpeed = std::clamp(speed, 0.001, 1000.0); }
        double animationPlaySpeed() const noexcept { return m_playSpeed; }
        void setAnimationFollowBodyId(int bodyId) noexcept { m_followBodyId = bodyId; m_followHasAnchor = false; }
        int  animationFollowBodyId() const noexcept { return m_followBodyId; }
        void setAnimationSymbolsVisible(bool visible);
        bool isAnimationSymbolsVisible() const noexcept { return m_animShowSymbols; }
        void setShowTrajectories(bool show) { m_showTrajectories = show; syncViewportSymbolsAndPostFrame(); }
        bool showTrajectories() const noexcept { return m_showTrajectories; }

        // 真实表面三角网格对最小距离与穿透深度时程扫描、最近点三维连线及虚拟应变片三维测点覆盖
        SurfaceClearanceSummary computeSurfaceMeshClearanceSeries(
            const std::vector<int>& groupABodyIds,
            const std::vector<int>& groupBBodyIds,
            int frameStride = 1) const;
        void setClearanceClosestSegmentOverlay(bool visible,
                                               const QVector3D& ptA = {},
                                               const QVector3D& ptB = {},
                                               double signedDistMm = 0.0);
        void applyClearanceLayeredOpacity(bool enabled, int bodyAId, int bodyBId);
        void setClearanceVisualOverlay(const MxRender::ClearanceVisualOverlay& overlay);
        void clearClearanceVisualOverlays();
        void setVirtualStrainGaugeProbeOverlay(bool visible,
                                               int flexBodyId = -1,
                                               int nodeIdx = -1,
                                               const QVector3D& worldPos = {});
        bool evaluateFlexNodeTimeSeries(int flexBodyIndex,
                                        int zeroBasedNodeIndex,
                                        MxMotionCore::FlexDynamicQuantity quantity,
                                        QVector<double>& outTimesSec,
                                        QVector<double>& outValues,
                                        QString* outUnit = nullptr,
                                        int* outPeakFrame = nullptr) const;

        // 同步前/后处理三维多体符号（运动副、动态螺旋弹簧、外力箭头、轨迹线与变形云图）到 D3D11 视口
        void syncViewportSymbolsAndPostFrame();
        void applyTemporaryFlexFocusGhosting(int targetBodyId);
        void restoreTemporaryFlexFocusGhosting();

    Q_SIGNALS:
        void playbackPositionChanged();

    private:
        QJsonObject buildDefaultEntityObject(const QString& collection, const QString& subType) const;
        QJsonObject buildDefaultMultiphysicsOrExtendedEntity(const QString& collection, const QString& subType) const;
        void enterPreProcessingViewportMode();
        void rebuildFlexEvaluatorsAndTrajectories();
        void ensurePlotDockCreated();
        void refreshMeasurementMonitor(bool rebuild=true);
        void synchronizeResultMeasurements();
        void recordResultSource(int scenarioId,const MotionOcc::NativeMotionDocument& source);
        bool m_resultIsHistorical=false;
        QMap<int,QByteArray> m_resultSources;
        struct SavedRun {
            MotionOcc::RigidResult result;
            MotionOcc::NativeMotionInput input;
            QByteArray fingerprint;
        };
        std::vector<SavedRun> m_pastRuns;
        void retainPreviousRun(int scenarioId,const QString& replacingId);
        ads::CDockWidget* m_monitorDock=nullptr;
        MxMotionResultMonitor* m_monitorWidget=nullptr;
        void attachModelFunctionEditor(MxUi::MxExprBuilderWidget* editor, bool spring = false, bool drive = false);
        void logMessage(const QString& msg) const;

        HostWorkspaceBindings m_host;
        MechMainWindow::IRibbonHost* m_ribbonHost = nullptr;

        MotionOcc::NativeMotionDocument m_motionDoc;
        void updatePlaybackBounds();
        MotionOcc::NativeMotionInput    m_lastPreparedInput;
        MotionOcc::RigidResult          m_lastResult;
        std::map<int, MotionOcc::RigidResult>       m_resultsByScenario;
        std::map<int, MotionOcc::NativeMotionInput> m_inputsByScenario;
        int  m_activeScenarioId = -1;
        bool m_hasSolvedResult = false;
        bool m_postPlaybackViewActive = false;
        std::atomic<bool> m_stopRequested{false};

        // 柔性体动应力/应变高速评估器缓存（flexIndex -> Evaluator）
        std::vector<MxMotionCore::MxFlexStressEvaluator> m_flexEvaluators;
        MxMotionCore::VirtualStrainGaugeReport m_latestHotspotReport;
        MxMotionCore::FlexFieldEnvelope m_flexEnvelope;
        bool m_showFlexEnvelope = false;
        int m_peakScope = -1;
        void updateFlexPeak();

        // 模态振型实时预览态
        bool m_modalPreviewActive = false;
        MotionOcc::RigidFlexResult m_modalPreviewData;
        int m_modalPreviewModeIdx = 0;
        double m_modalPreviewPhase = 1.0;

        // 统一动画与云图控制参数（真实墙钟 dt 物理同步回放）
        QTimer m_animTimer;
        QElapsedTimer m_animWallClock;
        qint64 m_lastTickNs = 0;
        double m_currentAnimTimeSec = 0.0;
        double m_playSpeed = 1.0;
        double m_deformScale = 20.0;
        bool   m_animLoop = false;
        int    m_followBodyId = -1;
        QVector3D m_followLastBodyPos{0.0f, 0.0f, 0.0f};
        bool   m_followHasAnchor = false;
        MxMotionCore::FlexDynamicQuantity m_contourQuantity = MxMotionCore::FlexDynamicQuantity::DisplacementElastic;
        bool   m_contourAdaptiveScale = true;
        int    m_contourFlexScope = -1; // -1=全部统一量程, -2=各柔体/线缆独立归一化, -3=仅结构柔体, -4=仅线缆与拉索, >=0=指定单个索引
        std::map<std::pair<int, int>, std::pair<float, float>> m_cachedFlexAllFrameRange;
        MxRender::ContourColormapKind m_colormapKind = MxRender::ContourColormapKind::CaeRainbow;
        bool m_discreteIsoBands = true;
        bool m_animShowSymbols = false;
        bool m_showTrajectories = false;

        // 干涉最近点三维连线与虚拟应变片三维红色探针叠加态
        bool m_clearanceOverlayVisible = false;
        QVector3D m_clearancePtA{0.0f, 0.0f, 0.0f};
        QVector3D m_clearancePtB{0.0f, 0.0f, 0.0f};
        double m_clearanceSignedDistMm = 0.0;

        bool m_strainProbeVisible = false;
        int  m_strainProbeFlexBodyId = -1;
        int  m_strainProbeNodeIdx = -1;
        QVector3D m_strainProbeWorldPos{0.0f, 0.0f, 0.0f};

        // 最近一次状态空间线性化与频响缓存（供检视器与报告复用）
        MotionOcc::LinearizedStateSpaceResult m_lastStateSpace;
        MotionOcc::FrequencyResponseResult    m_lastFrf;

        // 当前激活参数面板与模型树分组选中过滤态
        QString m_activeEditCollection;
        int m_activeEditEntityId = -1;
        // 布线视图只持有临时安装草稿与平衡外形。求解输入和存盘不读取。
        QJsonObject m_cableRouteDraft;
        std::shared_ptr<const MotionOcc::NativeCablePolylineSample> m_cableRouteShape;
        bool m_cableRouteBendWarning=false;
        bool m_cableRouteEnvelope=false;
        QString m_activeTreeFolderKey;
        float m_lastSymbolCamSpan = 0.0f;
        std::function<bool(const MxMotionCore::MxNextMotionBridge::SmartJointPickSeed&)> m_activePanelPickReceiver;

        // 停靠结果曲线窗与二维机电液原理图弹窗
        int chooseAutoFlexBody(int requested);
        bool prepareModalBody(int autoFlexId,MotionOcc::NativeMotionInput& prepared,QString& error) const;
        void presentExercise(const QString& filePath,bool stepAssembly);
        ads::CDockWidget* m_exerciseDock = nullptr;
        ads::CDockWidget* m_plotDock = nullptr;
        MxMotionPlotDockWidget* m_plotWidget = nullptr;
        QPointer<QWidget> m_optimizationResults;
        QPointer<MotionOcc::MultiphysicsSchematicDialog> m_schematicDlg;
        std::unordered_map<uint32_t, int> m_savedFlexFocusTransparency;
        std::vector<std::shared_ptr<QTemporaryDir>> m_keptArchiveDirs;
    };
}
