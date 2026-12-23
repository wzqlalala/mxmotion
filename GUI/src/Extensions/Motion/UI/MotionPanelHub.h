#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionExtendedPanels.h"
#include "MultiphysicsSchematicDialog.h"
#include "mMotionContact.h"
#include "mMotionDriveBase.h"
#include "mMotionForceElement.h"
#include "mMotionSensorType.h"
#include "mMotionSpringBase.h"
#include "mPhysicalFieldEnum.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <memory>

namespace MechMainWindow
{
    class mMotionBodyPanel;
    class mMotionBodyBatchPanel;
    class mMotionAssemblyJointPanel;
    class mMotionContactBatchPanel;
    class mMotionQuickWizardPanel;
    class mMotionAutoFlexPanel;
    class mMotionMarkerPanel;
    class mMotionJointPanel;
    class mMotionCouplingPanel;
    class mMotionDrivePanel;
    class mMotionSpringPanel;
    class mMotionVectorForcePanel;
    class mMotionContactPanel;
    class mMotionSensorPanel;
    class mMotionControllerPanel;
    class mMotionControlInputPanel;
    class mMotionScenarioPanel;
    class mMotionBatchScenarioPanel;
    class mMotionTemplateLibraryPanel;
    class mMotionScriptAutomationPanel;
    class mMotionLinearizationPanel;
    class mMotionAnimationPanel;
    class mMotionClearancePanel;
    class mMotionCurvePanel;
    class mMotionLoadExportPanel;
    class mMotionLoadImportPanel;
    class mMotionElectroImportPanel;
    class mMotionElectroExportPanel;
    class mMotionHydraulicPanel;
    class mMotionRLPanel;
    class mMotionMechanismPanel;
    class mMotionOptimizationPanel;
    class mMotionTransmissionPanel;
    class mMotionMechElecHydPanel;
}

namespace MxMotionExt
{
    // 多体参数面板与机电液回路原理图调度中枢（替代原本耦合在底座 mInfoWindow 中的多体面板成员）
    class MotionPanelHub final : public QObject
    {
        Q_OBJECT
    public:
        MX_EXT_MOTION_EXPORT static MotionPanelHub* instance();

        MX_EXT_MOTION_EXPORT void uneditAll(bool clearPicked = true);

        // 运动体与柔性体
        MX_EXT_MOTION_EXPORT void openQuickWizardPanel(int stepIndex = 0);
        MX_EXT_MOTION_EXPORT void openNewBody();
        MX_EXT_MOTION_EXPORT void openEditBody(int id);
        MX_EXT_MOTION_EXPORT void openBodyBatch();
        MX_EXT_MOTION_EXPORT void createBodiesOneKey(bool isFixed = false, const std::vector<int>& partIds = {});
        MX_EXT_MOTION_EXPORT void openNewAutoFlex(int preferredBodyId = -1);
        MX_EXT_MOTION_EXPORT void openEditAutoFlex(int id);
        MX_EXT_MOTION_EXPORT void importMnf(const QString& requestedPath = {}, int existingBindingId = -1);
        MX_EXT_MOTION_EXPORT void openNewMarker();
        MX_EXT_MOTION_EXPORT void openEditMarker(int id);

        // 运动副、耦合副与驱动
        MX_EXT_MOTION_EXPORT void openAssemblyJointPanel();
        MX_EXT_MOTION_EXPORT MechMainWindow::mMotionAssemblyJointPanel* activeAssemblyJointPanel() const { return m_assemblyJointPanel.get(); }
        MX_EXT_MOTION_EXPORT void openNewJoint(MxFunctions::JointType type);
        MX_EXT_MOTION_EXPORT void openEditJoint(int id);
        MX_EXT_MOTION_EXPORT void openNewCoupling(MxFunctions::CouplingType type);
        MX_EXT_MOTION_EXPORT void openEditCoupling(int id);
        MX_EXT_MOTION_EXPORT void openNewDrive(MxFunctions::DriveTargetType targetType,
                          MechMotionData::DriveControlMode mode = MechMotionData::DriveControlMode::Velocity);
        MX_EXT_MOTION_EXPORT void openEditDrive(int id);

        // 弹簧、力元与接触
        MX_EXT_MOTION_EXPORT void openNewSpring(MechMotionData::SpringType type);
        MX_EXT_MOTION_EXPORT void openEditSpring(int id);
        void mountMotionEditor(QWidget* panel);
        MX_EXT_MOTION_EXPORT void openAssemblyPlacement(bool gizmo = false);
        MX_EXT_MOTION_EXPORT void openCustomForce(const QString& collection = {}, int id = -1);
        MX_EXT_MOTION_EXPORT void openNewVectorForce(MechMotionData::VectorLoadType type);
        MX_EXT_MOTION_EXPORT void openEditVectorForce(int id);
        MX_EXT_MOTION_EXPORT void openNewContact(MechMotionData::MotionContactType type = MechMotionData::MotionContactType::CADContact);
        MX_EXT_MOTION_EXPORT void openEditContact(int id);
        MX_EXT_MOTION_EXPORT void openBatchContactPanel();

        // 传感与控制
        MX_EXT_MOTION_EXPORT void openActionSequence(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openGlobalParameters();
        MX_EXT_MOTION_EXPORT void openMeasurement(int sensorId = -1);
        MX_EXT_MOTION_EXPORT void openNewSensor(MechMotionData::SensorType type);
        MX_EXT_MOTION_EXPORT void openEditSensor(int id);
        MX_EXT_MOTION_EXPORT void openNewController();
        MX_EXT_MOTION_EXPORT void openEditController(int id);
        MX_EXT_MOTION_EXPORT void openNewControlInput();
        MX_EXT_MOTION_EXPORT void openEditControlInput(int id);

        // 求解与结果
        MX_EXT_MOTION_EXPORT void openNewScenario();
        MX_EXT_MOTION_EXPORT void openEditScenario(int id);
        MX_EXT_MOTION_EXPORT void openKinematicScenario(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openQuasiStaticScenario(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openBatchScenarioPanel(int modePage = 0);
        MX_EXT_MOTION_EXPORT void openTemplateLibraryPanel(int preferredTemplateIndex = 0);
        MX_EXT_MOTION_EXPORT void openScriptAutomationPanel(int focusSection = 0);
        MX_EXT_MOTION_EXPORT void openLinearizationPanel(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openSystemModalPanel(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openAnimation(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT bool openCableInspection(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT bool openCableDynamics(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openStressContour(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openClearancePanel(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openCurvePanel(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openCurveSpectrumAnalysis(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openCurveTestCsvCompare(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void exportAnalysisReportInteractive(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void exportViewportImageInteractive();
        MX_EXT_MOTION_EXPORT void exportAnimationInteractive(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void exportCurveImageInteractive(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT MechMainWindow::mMotionAnimationPanel* activeAnimationPanel() const { return m_animationPanel.get(); }
        MX_EXT_MOTION_EXPORT MechMainWindow::mMotionCurvePanel* activeCurvePanel() const { return m_curvePanel.get(); }
        MX_EXT_MOTION_EXPORT MechMainWindow::mMotionBatchScenarioPanel* activeBatchScenarioPanel() const { return m_batchScenarioPanel.get(); }
        MX_EXT_MOTION_EXPORT MechMainWindow::mMotionTemplateLibraryPanel* activeTemplateLibraryPanel() const { return m_templateLibraryPanel.get(); }
        MX_EXT_MOTION_EXPORT MechMainWindow::mMotionScriptAutomationPanel* activeScriptAutomationPanel() const { return m_scriptAutomationPanel.get(); }
        MX_EXT_MOTION_EXPORT void openLoadExportPanel(int scenarioId = -1);
        MX_EXT_MOTION_EXPORT void openNativeLoadExportPanel(int scenarioId = -1, const QString& preferredVendor = {});
        MX_EXT_MOTION_EXPORT void openLoadImportPanel(const QString& path = {});

        // 协同与行业面板
        MX_EXT_MOTION_EXPORT void openOptimizationPanel(int pageIndex = 0);
        MX_EXT_MOTION_EXPORT void openElectroImport(int id = -1);
        MX_EXT_MOTION_EXPORT void openElectroExport(int id = -1, bool forceNew = false);
        MX_EXT_MOTION_EXPORT MechMainWindow::mMotionElectroImportPanel* activeElectroImportPanel() const { return m_electroImportPanel.get(); }
        MX_EXT_MOTION_EXPORT MechMainWindow::mMotionElectroExportPanel* activeElectroExportPanel() const { return m_electroExportPanel.get(); }
        MX_EXT_MOTION_EXPORT void openLegacyHydraulic(int id = -1);
        MX_EXT_MOTION_EXPORT void openRLPanel(int id = -1);
        MX_EXT_MOTION_EXPORT void openMechanismPanel(int id = -1);
        MX_EXT_MOTION_EXPORT void openTransmissionPanel(int id = -1);
        MX_EXT_MOTION_EXPORT void openMechElecHydPanel(int id = -1);

        // 扩展集合与机电液原理图
        MX_EXT_MOTION_EXPORT void openNewExtendedEntity(const QString& collection, const QString& subType = {});
        MX_EXT_MOTION_EXPORT void openEditExtendedEntity(const QString& collection, int id);
        MX_EXT_MOTION_EXPORT void openEntityByCollection(const QString& collection, int id);
        MX_EXT_MOTION_EXPORT void openHydraulicFluidPanel();

        MX_EXT_MOTION_EXPORT void showMultiphysicsSchematic(bool centerSelection = false);
        MX_EXT_MOTION_EXPORT void refreshMultiphysicsSchematic();
        MX_EXT_MOTION_EXPORT void syncSchematicSelection(const QString& collection, int id, bool centerInView = false);
        MX_EXT_MOTION_EXPORT void beginSchematicPick(MotionOcc::MultiphysicsSchematicDialog::PickRequest request);
        MX_EXT_MOTION_EXPORT void cancelSchematicPick();
        MotionOcc::MultiphysicsSchematicDialog* activeSchematicDialog() const { return m_schematicDialog.data(); }

        // 运动数据 JSON 与独立结果库 (*.mxmres) 导入导出
        void importExternalModelInteractive();
        void editImportedDesignInteractive();
        MX_EXT_MOTION_EXPORT void importMotionJsonInteractive(const QString& filePath = {});
        // 命令入口等待本次导入结束，成功时返回空串。
        QString importMotionJsonSync(const QString& filePath);
        MX_EXT_MOTION_EXPORT void exportMotionJsonInteractive(const QString& filePath = {});
        MX_EXT_MOTION_EXPORT void importMotionResultInteractive(const QString& filePath = {});
        MX_EXT_MOTION_EXPORT void exportMotionResultInteractive(const QString& filePath = {}, int onlyScenarioId = -1);
        MX_EXT_MOTION_EXPORT bool isImportingMotionJson() const { return m_importingMotionJson; }

        MX_EXT_MOTION_EXPORT void notifyBodyAboutToBeDestroyed(int id);
        MX_EXT_MOTION_EXPORT void notifyEntityAboutToBeDestroyed(MxFunctions::PhysicalFieldType physType, int id = -1);
        MX_EXT_MOTION_EXPORT int defaultScenarioId() const;

    private:
        QString importMotionJsonImpl(const QString& filePath, bool silentUi);
        MotionPanelHub();
        ~MotionPanelHub() override;

        void mountPanel(QWidget* panel);

        std::unique_ptr<MechMainWindow::mMotionBodyPanel> m_bodyPanel;
        std::unique_ptr<MechMainWindow::mMotionBodyBatchPanel> m_bodyBatchPanel;
        std::unique_ptr<MechMainWindow::mMotionAssemblyJointPanel> m_assemblyJointPanel;
        std::unique_ptr<MechMainWindow::mMotionContactBatchPanel> m_contactBatchPanel;
        std::unique_ptr<MechMainWindow::mMotionQuickWizardPanel> m_quickWizardPanel;
        std::unique_ptr<MechMainWindow::mMotionAutoFlexPanel> m_autoFlexPanel;
        std::unique_ptr<MechMainWindow::mMotionMarkerPanel> m_markerPanel;
        std::unique_ptr<MechMainWindow::mMotionJointPanel> m_jointPanel;
        std::unique_ptr<MechMainWindow::mMotionCouplingPanel> m_couplingPanel;
        std::unique_ptr<MechMainWindow::mMotionDrivePanel> m_drivePanel;
        std::unique_ptr<MechMainWindow::mMotionSpringPanel> m_springPanel;
        std::unique_ptr<MechMainWindow::mMotionVectorForcePanel> m_vectorForcePanel;
        std::unique_ptr<MechMainWindow::mMotionContactPanel> m_contactPanel;
        QPointer<QWidget> m_measurementPanel;
        std::unique_ptr<MechMainWindow::mMotionSensorPanel> m_sensorPanel;
        std::unique_ptr<MechMainWindow::mMotionControllerPanel> m_controllerPanel;
        std::unique_ptr<MechMainWindow::mMotionControlInputPanel> m_controlInputPanel;
        std::unique_ptr<MechMainWindow::mMotionScenarioPanel> m_scenarioPanel;
        std::unique_ptr<MechMainWindow::mMotionBatchScenarioPanel> m_batchScenarioPanel;
        std::unique_ptr<MechMainWindow::mMotionTemplateLibraryPanel> m_templateLibraryPanel;
        std::unique_ptr<MechMainWindow::mMotionScriptAutomationPanel> m_scriptAutomationPanel;
        std::unique_ptr<MechMainWindow::mMotionLinearizationPanel> m_linearizationPanel;
        std::unique_ptr<MechMainWindow::mMotionAnimationPanel> m_animationPanel;
        std::unique_ptr<MechMainWindow::mMotionClearancePanel> m_clearancePanel;
        std::unique_ptr<MechMainWindow::mMotionCurvePanel> m_curvePanel;
        std::unique_ptr<MechMainWindow::mMotionLoadExportPanel> m_loadExportPanel;
        std::unique_ptr<MechMainWindow::mMotionLoadImportPanel> m_loadImportPanel;
        std::unique_ptr<MechMainWindow::mMotionElectroImportPanel> m_electroImportPanel;
        std::unique_ptr<MechMainWindow::mMotionElectroExportPanel> m_electroExportPanel;
        std::unique_ptr<MechMainWindow::mMotionHydraulicPanel> m_hydraulicPanel;
        std::unique_ptr<MechMainWindow::mMotionRLPanel> m_rlPanel;
        std::unique_ptr<MechMainWindow::mMotionMechanismPanel> m_mechanismPanel;
        std::unique_ptr<MechMainWindow::mMotionOptimizationPanel> m_optimizationPanel;
        std::unique_ptr<MechMainWindow::mMotionTransmissionPanel> m_transmissionPanel;
        std::unique_ptr<MechMainWindow::mMotionMechElecHydPanel> m_mechElecHydPanel;

        std::unique_ptr<MotionExtendedEntityPanel> m_extendedPanel;
        std::unique_ptr<MotionHydraulicFluidPanel> m_fluidPanel;
        std::unique_ptr<MotionNativeLoadExportPanel> m_nativeLoadExportPanel;

        QPointer<MotionOcc::MultiphysicsSchematicDialog> m_schematicDialog;
        int m_schematicModelId = 0;
        int m_activeHubModelId = 0;
        int m_lastPlaybackFrame = 0;
        int m_lastScenarioId = -1;
        bool m_inUnedit = false;
        bool m_inSchematicCommit = false;
        bool m_importingMotionJson = false;
    };
}
