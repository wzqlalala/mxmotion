#pragma execution_character_set("utf-8")

#include "MotionPanelHub.h"
#include "MotionImportDialog.h"
#include "MotionMigrationVisuals.h"
#include <QScopedValueRollback>
#include "MotionExtentFit.h"
#include <QActionGroup>
#include "MotionTrialGuide.h"
#include "TrialAdvanced.h"
#include "TrialAssemblyMap.h"
#include "MotionJsonBridge.h"
#include "MotionMeasurementPanels.h"
#include "MotionMediaExporter.h"
#include "MotionModeInspectorDialog.h"
#include "MotionModelStore.h"
#include "MotionResultArchive.h"
#include "MotionSolverController.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMnfPreview.h"
#include "NativeMnfSelection.h"
#include "mMotionFlexBridge.h"
#include "mMotionRefMap.h"

#include "mCurveWindow.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mMechGlobalSignals.h"
#include "mPanelHostProvider.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/label/mSymbolController.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/HighlightController.h"
#include "mMotionJointSymbolHelper.h"

#include "mMeshData.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoManager.h"

#include "mMotionAnimationPanel.h"
#include "mFoldSection.h"
#include "NativeMotionSolver.h"
#include "mMotionClearancePanel.h"
#include "mMotionAutoFlexPanel.h"
#include "mMotionBodyBatchPanel.h"
#include "mMotionBodyPanel.h"
#include "mMotionAssemblyJointPanel.h"
#include "mMotionContactBatchPanel.h"
#include "mMotionContactPanel.h"
#include "mMotionQuickWizardPanel.h"
#include "mMotionControlInputPanel.h"
#include "mMotionControllerPanel.h"
#include "mMotionCouplingPanel.h"
#include "mMotionCurvePanel.h"
#include "mMotionDrivePanel.h"
#include "mMotionElectroExportPanel.h"
#include "mMotionElectroImportPanel.h"
#include "mMotionHydraulicPanel.h"
#include "mMotionJointPanel.h"
#include "mMotionLinearizationPanel.h"
#include "mMotionLoadExportPanel.h"
#include "mMotionLoadImportPanel.h"
#include "mMotionMarkerPanel.h"
#include "mMotionMechElecHydPanel.h"
#include "mMotionMechanismPanel.h"
#include "mMotionOptimizationPanel.h"
#include "mMotionRLPanel.h"
#include "mMotionScenarioPanel.h"
#include "mMotionBatchScenarioPanel.h"
#include "mMotionTemplateLibraryPanel.h"
#include "mMotionScriptAutomationPanel.h"
#include "mMotionSensorPanel.h"
#include "mMotionSpringPanel.h"
#include "mMotionTransmissionPanel.h"
#include "mMotionVectorForcePanel.h"
#include "mCurveWindow.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QMainWindow>
#include <QMessageBox>
#include <QRadioButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

namespace MxMotionExt
{
    namespace
    {
        template <typename PanelT>
        PanelT* ensurePanelPtr(std::unique_ptr<PanelT>& holder)
        {
            if (!holder) {
                holder = std::make_unique<PanelT>(nullptr);
                auto* panel=holder.get();
                // 宿主切换布局时也可能析构已挂载的面板。同步清空缓存，禁止退出时访问已销毁的父窗口。
                QObject::connect(panel,&QObject::destroyed,MotionPanelHub::instance(),
                    [slot=&holder,panel]{if(slot->get()==panel)slot->release();},Qt::DirectConnection);
                // 未挂载的面板也要在 Qt 仍可用时释放，不能等到插件静态对象析构。
                QObject::connect(qApp,&QCoreApplication::aboutToQuit,panel,
                    [slot=&holder,panel]{if(slot->get()==panel)slot->reset();},Qt::DirectConnection);
            }
            return holder.get();
        }

        QWidget* findMainWindowWidget()
        {
            const auto top = QApplication::topLevelWidgets();
            for (QWidget* w : top)
            {
                if (qobject_cast<QMainWindow*>(w))
                    return w;
            }
            return QApplication::activeWindow();
        }

        ModelData::mModelData* activeModelData(int* outId = nullptr)
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            ModelData::mModelData* md = vm ? vm->getModelData() : nullptr;
            if (outId)
                *outId = md ? md->getModelDataID() : 0;
            return md;
        }
    } // namespace

    MotionPanelHub* MotionPanelHub::instance()
    {
        static MotionPanelHub s_hub;
        return &s_hub;
    }

    MotionPanelHub::MotionPanelHub()
    {
        auto* bus = MotionWorkbenchSignals::instance();
        const auto syncOnChange = [this] {
            int modelId = 0;
            if (auto* md = activeModelData(&modelId))
            {
                auto& rec = MotionModelStore::instance().ensure(modelId);
                syncRecordToDocument(md, rec);
            }
            refreshMultiphysicsSchematic();
        };

        connect(bus, &MotionWorkbenchSignals::createUpdateMotionBodySig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionBodyBatchSig, this, [=](const QVector<int>&) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionJointSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionCouplingSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionDriveSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionMarkerSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionVectorForceSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionContactSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionSpringSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionControlInputSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionSensorSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionControllerSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionAutoFlexSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateMotionScenarioSig, this, [=](bool, int) { syncOnChange(); });
        connect(bus, &MotionWorkbenchSignals::createUpdateExtendedEntitySig, this, [=](const QString&, int, bool) { refreshMultiphysicsSchematic(); });
        connect(bus, &MotionWorkbenchSignals::extendedDocumentChangedSig, this, [=](int) { refreshMultiphysicsSchematic(); });
        connect(bus, &MotionWorkbenchSignals::solveFinishedSig, this, [this](int scenarioId, bool success) {
            if (success)
            {
                m_lastScenarioId = scenarioId;
                const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
                if (!silentUi)
                {
                    if (m_curvePanel && m_curvePanel->isEditing())
                    {
                        m_curvePanel->editMotionCurvePanel(scenarioId);
                    }
                    else if (m_animationPanel && m_animationPanel->isEditing())
                    {
                        m_animationPanel->editAnimationPanel(scenarioId);
                    }
                    else if (m_clearancePanel && m_clearancePanel->isEditing())
                    {
                        m_clearancePanel->editClearancePanel(scenarioId);
                    }
                    else if (m_quickWizardPanel && m_quickWizardPanel->isEditing())
                    {
                        m_quickWizardPanel->refreshWizardState();
                    }
                    else
                    {
                        int modelId = 0;
                        if (activeModelData(&modelId))
                        {
                            auto& rec = MotionModelStore::instance().ensure(modelId);
                            auto* sc = rec.scenarios.getData(scenarioId);
                            if (sc && !sc->getCurveRequests().empty())
                                MechMainWindow::mMotionCurvePanel::displayScenarioCurves(scenarioId);
                        }
                    }
                }
            }
            refreshMultiphysicsSchematic();
        });
        connect(bus, &MotionWorkbenchSignals::animationFrameChangedSig, this, [this](int scenarioId, int frameIndex, double) {
            m_lastScenarioId = scenarioId;
            m_lastPlaybackFrame = frameIndex;
            if (m_schematicDialog && m_schematicDialog->isVisible())
                m_schematicDialog->setPlaybackFrame(frameIndex);
        });

        connect(MechPreData::mViewportModelManager::getInstance(),
                &MechPreData::mViewportModelManager::currentViewportChanged,
                this,
                [this](int) {
                    int newModelId = 0;
                    activeModelData(&newModelId);
                    if (newModelId == m_activeHubModelId)
                        return;
                    const int prevModelId = m_activeHubModelId;
                    m_activeHubModelId = newModelId;
                    if (prevModelId != 0)
                    {
                        if (auto* host = MechCommon::panelHostRef())
                            host->unEditInfoWindow();
                        m_lastScenarioId = -1;
                        if (auto* cw = MechMainWindow::mCurveWindow::getInstance())
                            cw->clearAllPlot();
                        if (m_schematicDialog && m_schematicDialog->isVisible() && newModelId > 0)
                        {
                            m_schematicModelId = newModelId;
                            refreshMultiphysicsSchematic();
                        }
                    }
                });
    }

    MotionPanelHub::~MotionPanelHub() = default;

    void MotionPanelHub::uneditAll(bool clearPicked)
    {
        if (m_inUnedit || QCoreApplication::closingDown())
            return;
        m_inUnedit = true;

        if (m_schematicDialog && m_schematicDialog->isPortPicking())
            m_schematicDialog->cancelPortPick(true);

        if (m_bodyPanel) m_bodyPanel->uneditMotionBodyPanel();
        if (m_bodyBatchPanel) m_bodyBatchPanel->uneditBatchPanel();
        if (m_assemblyJointPanel) m_assemblyJointPanel->closeAssemblyJointPanel();
        if (m_contactBatchPanel) m_contactBatchPanel->closeBatchContactPanel();
        if (m_quickWizardPanel) m_quickWizardPanel->closeWizardPanel();
        if (m_autoFlexPanel) m_autoFlexPanel->uneditMotionAutoFlexPanel();
        if (m_markerPanel) m_markerPanel->uneditMotionMarkerPanel();
        if (m_jointPanel) m_jointPanel->uneditMotionJointPanel();
        if (m_couplingPanel) m_couplingPanel->uneditMotionCouplingPanel();
        if (m_drivePanel) m_drivePanel->uneditMotionDrivePanel();
        if (m_springPanel) m_springPanel->uneditMotionSpringPanel();
        if (m_vectorForcePanel) m_vectorForcePanel->uneditMotionVectorForcePanel();
        if (m_contactPanel) m_contactPanel->uneditMotionContactPanel();
        if (m_sensorPanel) m_sensorPanel->uneditMotionSensorPanel();
        if (m_measurementPanel) {
            m_measurementPanel->hide();
            m_measurementPanel->deleteLater();
            m_measurementPanel=nullptr;
        }
        if (m_controllerPanel) m_controllerPanel->uneditMotionControllerPanel();
        if (m_controlInputPanel) m_controlInputPanel->uneditControlInputPanel();
        if (m_scenarioPanel) m_scenarioPanel->uneditMotionScenarioPanel();
        if (m_linearizationPanel) m_linearizationPanel->uneditLinearizationPanel();
        if (m_animationPanel) m_animationPanel->uneditAnimationPanel();
        if (m_clearancePanel) m_clearancePanel->uneditClearancePanel();
        if (m_curvePanel) m_curvePanel->uneditMotionCurvePanel();
        if (m_loadExportPanel) m_loadExportPanel->uneditLoadExportPanel();
        if (m_loadImportPanel) m_loadImportPanel->deactivatePickAndCommit();
        if (m_electroImportPanel) m_electroImportPanel->uneditElectroImportPanel();
        if (m_electroExportPanel) m_electroExportPanel->uneditElectroExportPanel();
        if (m_hydraulicPanel) m_hydraulicPanel->uneditHydraulicPanel();
        if (m_rlPanel) m_rlPanel->uneditRLPanel();
        if (m_mechanismPanel) m_mechanismPanel->uneditMechanismPanel();
        if (m_optimizationPanel) m_optimizationPanel->uneditOptimizationPanel();
        if (m_transmissionPanel) m_transmissionPanel->uneditTransmissionPanel();
        if (m_mechElecHydPanel) m_mechElecHydPanel->uneditMechElecHydPanel();
        if (m_extendedPanel) m_extendedPanel->uneditExtendedPanel();
        if (m_fluidPanel) m_fluidPanel->uneditFluidPanel();
        if (m_nativeLoadExportPanel) m_nativeLoadExportPanel->uneditExportPanel();
        if (m_batchScenarioPanel) m_batchScenarioPanel->setEditing(false);
        if (m_templateLibraryPanel) m_templateLibraryPanel->uneditTemplatePanel();
        if (m_scriptAutomationPanel) m_scriptAutomationPanel->uneditAutomationPanel();

        // 对齐原版 mInfoWindow::unEditInfoWindow(clearPicked)：退出多体面板时清理 "red"/"blue" 等额外部件高亮层
        if (clearPicked)
        {
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    if (auto* hc = pre->getHighlightController())
                    {
                        hc->deleteExtraPreMeshHighLightRender(hc->getExtraPreMeshHighLightRenderName());
                        hc->deleteExtraPreMeshFaceHighLightRender(hc->getExtraPreMeshFaceHighLightRenderName());
                        hc->deleteExtraPreGeoHighLightRender(hc->getExtraPreGeoHighLightRenderName());
                    }
                    if (auto* sc = pre->GetSymbolController())
                    {
                        std::vector<QString> motionSyms;
                        for (const auto& kv : sc->getAllSymbols())
                        {
                            const QString sName = QString::fromStdString(kv.first);
                            if (sName.startsWith(QStringLiteral("motionJoint_"))
                                || sName.startsWith(QStringLiteral("motionDrive_"))
                                || sName.startsWith(QStringLiteral("motionGravity_"))
                                || sName.startsWith(QStringLiteral("motionCoupling_"))
                                || sName.startsWith(QStringLiteral("motionSpring_"))
                                || sName.startsWith(QStringLiteral("vectorForce_"))
                                || sName.startsWith(QStringLiteral("scalarForce_"))
                                || sName.startsWith(QStringLiteral("scalarTorque_"))
                                || sName.startsWith(QStringLiteral("threePointForce_"))
                                || sName.startsWith(QStringLiteral("threePointTorque_")))
                            {
                                motionSyms.push_back(sName);
                            }
                        }
                        if (!motionSyms.empty())
                        {
                            sc->setSymbolShowState(motionSyms, false);
                            sc->UpdateAllSymbol();
                        }
                    }
                    MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(pre);
                    pre->updatePaint();
                }
            }
        }

        m_inUnedit = false;
    }

    void MotionPanelHub::mountMotionEditor(QWidget* panel)
    {
        mountPanel(panel);
        m_measurementPanel=panel;
    }

    void MotionPanelHub::mountPanel(QWidget* panel)
    {
        if (!panel || QCoreApplication::closingDown())
            return;

        // 对齐 mPostInfoHub::mountToHost 窄参数栏通用“只降不升”适配，释放全局 QSS width:80 / 长下拉条目对 <=250px 参数栏的撑宽
        const auto effectiveMin = [](QWidget* w) { return qMax(w->minimumWidth(), w->minimumSizeHint().width()); };
        for (QComboBox* combo : panel->findChildren<QComboBox*>())
            combo->setMinimumWidth(qMin(50, effectiveMin(combo)));
        for (QPushButton* btn : panel->findChildren<QPushButton*>())
        {
            if (btn->property("mxBtnNoMinCap").toBool())
                continue;
            if (btn->isCheckable() && qobject_cast<MechMainWindow::FoldWidget*>(
                    btn->parentWidget() ? btn->parentWidget()->parentWidget() : nullptr))
                continue;
            const int curExplicitMin = btn->minimumWidth();
            const int targetCap = (curExplicitMin > 0) ? qMin(52, curExplicitMin) : qMin(52, effectiveMin(btn));
            btn->setMinimumWidth(qMin(targetCap, btn->maximumWidth()));
        }
        for (QSpinBox* spin : panel->findChildren<QSpinBox*>())
            spin->setMinimumWidth(qMin(50, effectiveMin(spin)));
        for (QDoubleSpinBox* dspin : panel->findChildren<QDoubleSpinBox*>())
            dspin->setMinimumWidth(qMin(50, effectiveMin(dspin)));
        for (QLineEdit* edit : panel->findChildren<QLineEdit*>())
        {
            QWidget* pw = edit->parentWidget();
            if (qobject_cast<QAbstractSpinBox*>(pw) != nullptr || qobject_cast<QComboBox*>(pw) != nullptr)
                continue;
            edit->setMinimumWidth(qMin(40, effectiveMin(edit)));
        }

        if (auto* host = MechCommon::panelHostRef())
        {
            host->activatePanelDock();
            host->setMainWidget(panel);
        }
    }

    int MotionPanelHub::defaultScenarioId() const
    {
        int modelId = 0;
        if (auto* md = activeModelData(&modelId))
        {
            auto& rec = MotionModelStore::instance().ensure(modelId);
            if (m_lastScenarioId >= 0 && rec.scenarios.getData(m_lastScenarioId))
                return m_lastScenarioId;
            const auto ids = rec.scenarios.getAllIDs();
            if (!ids.empty())
                return ids.front();
        }
        return -1;
    }

    void MotionPanelHub::notifyBodyAboutToBeDestroyed(int id)
    {
        if (m_bodyPanel)
            m_bodyPanel->onMotionBodyDataAboutToBeDestroyed(id);
    }

    void MotionPanelHub::notifyEntityAboutToBeDestroyed(MxFunctions::PhysicalFieldType physType, int id)
    {
        switch (physType)
        {
        case MxFunctions::Physical_MotionBody:
            if (m_bodyPanel) m_bodyPanel->onMotionBodyDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionAutoFlex:
            if (m_autoFlexPanel) m_autoFlexPanel->onMotionAutoFlexDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionJoint:
            if (m_jointPanel) m_jointPanel->onMotionJointDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionCoupling:
            if (m_couplingPanel) m_couplingPanel->onMotionCouplingDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionDrive:
            if (m_drivePanel) m_drivePanel->onMotionDriveDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionSpring:
            if (m_springPanel) m_springPanel->onMotionSpringDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionVectorForce:
            if (m_vectorForcePanel) m_vectorForcePanel->onForceElementDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionContact:
            if (m_contactPanel) m_contactPanel->onMotionContactDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionMarker:
            if (m_markerPanel) m_markerPanel->onMotionMarkerDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionSensor:
            if (m_sensorPanel) m_sensorPanel->onMotionSensorDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionController:
            if (m_controllerPanel) m_controllerPanel->onMotionControllerDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionControlInput:
            if (m_controlInputPanel) m_controlInputPanel->onMotionControlInputDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionElectroImport:
            if (m_electroImportPanel) m_electroImportPanel->onMotionElectroImportDataAboutToBeDestroyed(id);
            break;
        case MxFunctions::Physical_MotionScenario:
            if (m_scenarioPanel) m_scenarioPanel->onMotionScenarioDataAboutToBeDestroyed(id);
            if (m_linearizationPanel)
            {
                if (m_linearizationPanel->isEditing())
                    m_linearizationPanel->uneditLinearizationPanel();
                m_linearizationPanel->onScenarioDataAboutToBeDestroyed(id);
            }
            if (m_animationPanel)
            {
                if (m_animationPanel->isEditing())
                    m_animationPanel->uneditAnimationPanel();
                m_animationPanel->onScenarioDataAboutToBeDestroyed(id);
            }
            if (m_clearancePanel)
            {
                if (m_clearancePanel->isEditing())
                    m_clearancePanel->uneditClearancePanel();
                m_clearancePanel->onScenarioDataAboutToBeDestroyed(id);
            }
            if (m_curvePanel && m_curvePanel->isEditing())
                m_curvePanel->uneditMotionCurvePanel();
            if (m_loadExportPanel && m_loadExportPanel->isEditing())
                m_loadExportPanel->uneditLoadExportPanel();
            if (m_nativeLoadExportPanel && m_nativeLoadExportPanel->isEditing())
                m_nativeLoadExportPanel->uneditExportPanel();
            if (auto* cw = MechMainWindow::mCurveWindow::getInstance())
                cw->clearAllPlot();
            if (m_lastScenarioId == id)
                m_lastScenarioId = -1;
            break;
        default:
            break;
        }
    }

    // 注意：所有持久型数据面板在 new*() 创建实体后立即衔接 edit*(newId) + appendMotionEngineExtensions(p, col, newId)，
    // 确保下拉候选、默认类型布局、三维拾取会话与引擎扩展分组首次进入即完整就绪，零旧值残留。
    void MotionPanelHub::openQuickWizardPanel(int stepIndex)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_quickWizardPanel);
        mountPanel(p);
        p->openWizardPanel(stepIndex);
    }

    void MotionPanelHub::openNewBody()
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_bodyPanel);
        mountPanel(p);
        p->newMotionBodyPanel();
        const auto ids = MotionModelStore::instance().ensure(modelId).bodies.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            p->editMotionBodyPanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("bodies"), newId);
        }
    }

    void MotionPanelHub::openEditBody(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_bodyPanel);
        mountPanel(p);
        p->editMotionBodyPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("bodies"), id);
    }

    void MotionPanelHub::openBodyBatch()
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_bodyBatchPanel);
        mountPanel(p);
        p->newBatchPanel();
    }

    void MotionPanelHub::createBodiesOneKey(bool isFixed, const std::vector<int>& explicitPartIds)
    {
        auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        if (!vm || !vm->getModelData() || !vm->getModelData()->getMeshData())
            return;
        ModelData::mModelData* md = vm->getModelData();
        auto* meshData = md->getMeshData();
        auto proxy = mxMotionModel(md);
        auto& rec = MotionModelStore::instance().ensure(md->getModelDataID());

        std::vector<int> candidates = explicitPartIds;
        if (candidates.empty())
        {
            for (const QString& name : meshData->getAllPartNames())
            {
                const int pid = meshData->getPartIdByPartName(name);
                if (pid != -1)
                    candidates.push_back(pid);
            }
            if (candidates.empty())
                candidates = meshData->getAllPartIds();
        }
        if (candidates.empty())
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                QStringLiteral("当前模型没有部件，无法生成运动体"));
            return;
        }

        QStringList skippedNames;
        MechMainWindow::BodyBatchInheritOptions inhOpts;
        inhOpts.groupMode = MechMainWindow::BodyBatchInheritOptions::GroupMode::PerPart;
        inhOpts.inheritCadMaterial = true;
        inhOpts.inheritAssemblyTag = true;
        inhOpts.skipEmptyAssemblyShell = explicitPartIds.empty();
        inhOpts.autoFixBaseFrame = false;

        std::vector<int> createdVec;
        MechMainWindow::mMotionBodyBatchPanel::batchCreateMotionBodiesEx(
            md, candidates, inhOpts, &skippedNames, &createdVec);

        QVector<int> createdIds;
        createdIds.reserve(static_cast<int>(createdVec.size()));
        for (int bid : createdVec)
        {
            if (isFixed)
            {
                if (auto* b = rec.bodies.getData(bid))
                    b->setIsFixed(true);
            }
            createdIds.append(bid);
        }

        QString msg = QStringLiteral("一键生成 %1 个运动体（自动继承 CAD 装配与材料属性）").arg(createdIds.size());
        if (!skippedNames.isEmpty())
            msg += QStringLiteral("；跳过已归属部件：%1").arg(skippedNames.join(QStringLiteral(", ")));
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(msg);

        if (isFixed && !createdIds.isEmpty())
        {
            syncRecordToDocument(md, rec);
            emit MotionWorkbenchSignals::instance()->createUpdateMotionBodyBatchSig(createdIds);
        }
    }

    void MotionPanelHub::openNewAutoFlex(int preferredBodyId)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_autoFlexPanel);
        mountPanel(p);
        p->newMotionAutoFlexPanel(preferredBodyId);
        appendMotionEngineExtensions(p, QStringLiteral("autoFlexBodies"), -1);
    }

    void MotionPanelHub::openEditAutoFlex(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_autoFlexPanel);
        mountPanel(p);
        p->editMotionAutoFlexPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("autoFlexBodies"), id);
    }

    void MotionPanelHub::importMnf(const QString& requestedPath, int existingBindingId)
    {
        importAndBindMnfInteractive(findMainWindowWidget(), requestedPath, existingBindingId);
    }

    void MotionPanelHub::openNewMarker()
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_markerPanel);
        mountPanel(p);
        p->newMotionMarkerPanel();
        const auto ids = MotionModelStore::instance().ensure(modelId).markers.getAllIDs();
        if (!ids.empty())
            p->editMotionMarkerPanel(ids.back());
    }

    void MotionPanelHub::openEditMarker(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_markerPanel);
        mountPanel(p);
        p->editMotionMarkerPanel(id);
    }

    void MotionPanelHub::openAssemblyJointPanel()
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_assemblyJointPanel);
        mountPanel(p);
        p->openAssemblyJointPanel();
    }

    void MotionPanelHub::openNewJoint(MxFunctions::JointType type)
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_jointPanel);
        mountPanel(p);
        p->newMotionJointPanel(type);
        const auto ids = MotionModelStore::instance().ensure(modelId).joints.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            p->editMotionJointPanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("joints"), newId);
        }
    }

    void MotionPanelHub::openEditJoint(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_jointPanel);
        mountPanel(p);
        p->editMotionJointPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("joints"), id);
    }

    void MotionPanelHub::openNewCoupling(MxFunctions::CouplingType type)
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_couplingPanel);
        mountPanel(p);
        p->newMotionCouplingPanel(type);
        const auto ids = MotionModelStore::instance().ensure(modelId).couplings.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            p->editMotionCouplingPanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("couplings"), newId);
        }
    }

    void MotionPanelHub::openEditCoupling(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_couplingPanel);
        mountPanel(p);
        p->editMotionCouplingPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("couplings"), id);
    }

    void MotionPanelHub::openNewDrive(MxFunctions::DriveTargetType targetType, MechMotionData::DriveControlMode mode)
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_drivePanel);
        mountPanel(p);
        p->newMotionDrivePanel(targetType, mode);
        const auto ids = MotionModelStore::instance().ensure(modelId).drives.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            p->editMotionDrivePanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("drives"), newId);
        }
    }

    void MotionPanelHub::openEditDrive(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_drivePanel);
        mountPanel(p);
        p->editMotionDrivePanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("drives"), id);
    }

    void MotionPanelHub::openNewSpring(MechMotionData::SpringType type)
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_springPanel);
        mountPanel(p);
        p->newMotionSpringPanel(type);
        const auto ids = MotionModelStore::instance().ensure(modelId).springs.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            p->editMotionSpringPanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("springs"), newId);
        }
    }

    void MotionPanelHub::openEditSpring(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_springPanel);
        mountPanel(p);
        p->editMotionSpringPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("springs"), id);
    }

    void MotionPanelHub::openNewVectorForce(MechMotionData::VectorLoadType type)
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_vectorForcePanel);
        mountPanel(p);
        p->newMotionVectorForcePanel(type);
        const auto ids = MotionModelStore::instance().ensure(modelId).forceElements.getAllIDs();
        if (!ids.empty())
            p->editMotionVectorForcePanel(ids.back());
    }

    void MotionPanelHub::openEditVectorForce(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        if(auto* md=activeModelData()) {
            const auto& rec=MotionModelStore::instance().ensure(md);
            for(const auto* kind:{"scalarForces","scalarTorques","threePointForces","threePointTorques"})
                if(rec.extDoc.entity(kind,id).value("customFormula").toBool()) {
                    openCustomForce(kind,id);
                    return;
                }
            if(rec.extDoc.entity("vectorForces",id)["loadType"]=="Aerodynamic"){
                openAdvanced("aero:"+QString::number(id),findMainWindowWidget());
                return;
            }
            if(rec.extDoc.entity("vectorForces",id).contains("pressureFace")) {
                openAdvanced("pressure:"+QString::number(id),findMainWindowWidget());
                return;
            }
        }
        auto* p = ensurePanelPtr(m_vectorForcePanel);
        mountPanel(p);
        p->editMotionVectorForcePanel(id);
    }

    void MotionPanelHub::openNewContact(MechMotionData::MotionContactType type)
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_contactPanel);
        mountPanel(p);
        p->newMotionContactPanel(type);
        const auto ids = MotionModelStore::instance().ensure(modelId).contacts.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            p->editMotionContactPanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("contacts"), newId);
        }
    }

    void MotionPanelHub::openEditContact(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_contactPanel);
        mountPanel(p);
        p->editMotionContactPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("contacts"), id);
    }

    void MotionPanelHub::openBatchContactPanel()
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_contactBatchPanel);
        mountPanel(p);
        p->openBatchContactPanel();
    }

    void MotionPanelHub::openEditSensor(int id)
    {
        openMeasurement(id);
    }

    void MotionPanelHub::openNewController()
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_controllerPanel);
        mountPanel(p);
        p->newMotionControllerPanel();
        const auto ids = MotionModelStore::instance().ensure(modelId).controllers.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            p->editMotionControllerPanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("controllers"), newId);
        }
    }

    void MotionPanelHub::openEditController(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_controllerPanel);
        mountPanel(p);
        p->editMotionControllerPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("controllers"), id);
    }

    void MotionPanelHub::openNewControlInput()
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_controlInputPanel);
        mountPanel(p);
        p->newControlInputPanel();
        const auto ids = MotionModelStore::instance().ensure(modelId).controlInputs.getAllIDs();
        if (!ids.empty())
            p->editControlInputPanel(ids.back());
    }

    void MotionPanelHub::openEditControlInput(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_controlInputPanel);
        mountPanel(p);
        p->editControlInputPanel(id);
    }

    void MotionPanelHub::openNewScenario()
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_scenarioPanel);
        mountPanel(p);
        p->newMotionScenarioPanel();
        const auto ids = MotionModelStore::instance().ensure(modelId).scenarios.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            m_lastScenarioId = newId;
            p->editMotionScenarioPanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("scenarios"), newId);
        }
    }

    void MotionPanelHub::openEditScenario(int id)
    {
        m_lastScenarioId = id;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_scenarioPanel);
        mountPanel(p);
        p->editMotionScenarioPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("scenarios"), id);
    }

    void MotionPanelHub::openKinematicScenario(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (scenarioId < 0) {
            openNewScenario();
            scenarioId = m_lastScenarioId;
        } else {
            openEditScenario(scenarioId);
        }
        if (m_scenarioPanel && scenarioId >= 0)
            m_scenarioPanel->setAnalysisType(QStringLiteral("Kinematic"));
    }

    void MotionPanelHub::openQuasiStaticScenario(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (scenarioId < 0) {
            openNewScenario();
            scenarioId = m_lastScenarioId;
        } else {
            openEditScenario(scenarioId);
        }
        if (m_scenarioPanel && scenarioId >= 0)
            m_scenarioPanel->setAnalysisType(QStringLiteral("QuasiStatic"));
    }

    void MotionPanelHub::openBatchScenarioPanel(int modePage)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_batchScenarioPanel);
        mountPanel(p);
        p->openBatchPanel(modePage);
    }

    void MotionPanelHub::openTemplateLibraryPanel(int preferredTemplateIndex)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_templateLibraryPanel);
        mountPanel(p);
        p->openTemplatePanel(preferredTemplateIndex);
    }

    void MotionPanelHub::openScriptAutomationPanel(int focusSection)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_scriptAutomationPanel);
        mountPanel(p);
        p->openAutomationPanel(focusSection);
    }

    void MotionPanelHub::openLinearizationPanel(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (scenarioId >= 0)
            m_lastScenarioId = scenarioId;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_linearizationPanel);
        mountPanel(p);
        p->openLinearizationPanel(scenarioId);
    }

    void MotionPanelHub::openSystemModalPanel(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (scenarioId >= 0)
            m_lastScenarioId = scenarioId;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_linearizationPanel);
        mountPanel(p);
        p->openSystemModalPanel(scenarioId);
    }

    void MotionPanelHub::openAnimation(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (scenarioId < 0)
            return;
        m_lastScenarioId = scenarioId;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_animationPanel);
        mountPanel(p);
        p->editAnimationPanel(scenarioId);
    }

    bool MotionPanelHub::openCableInspection(int scenarioId)
    {
        if (scenarioId < 0) scenarioId = defaultScenarioId();
        int modelId = 0;
        if (scenarioId < 0 || !activeModelData(&modelId)) return false;
        const auto* record = MotionModelStore::instance().findRecord(modelId);
        if (!record) return false;
        const auto it = record->solvedResults.find(scenarioId);
        if (it == record->solvedResults.end() || !it->second || it->second->frames.empty()) return false;
        const auto& flex = it->second->flexBodies;
        if (std::none_of(flex.begin(),flex.end(),[](const auto& f){return f.bodyId<=-10000 && f.bodyId>-20000;}))
            return false;
        openAnimation(scenarioId);
        auto* panel=activeAnimationPanel();
        if (!panel) return false;
        if (auto* scope=panel->findChild<QComboBox*>("originalMotionFlexScope")) {
            int index=scope->findData(-4);
            if (index<0) index=scope->findData(-1);
            if (index>=0) scope->setCurrentIndex(index);
        }
        auto* group=dynamic_cast<MechMainWindow::FoldSection*>(panel->findChild<QWidget*>("motionCableStudy"));
        if (!group) return false;
        group->setExpanded(true);
        return true;
    }

    bool MotionPanelHub::openCableDynamics(int scenarioId)
    {
        if (!openCableInspection(scenarioId)) return false;
        auto* panel=activeAnimationPanel();
        auto* mode=panel?panel->findChild<QComboBox*>("mxCableStudyMode"):nullptr;
        if (!mode) return false;
        mode->setCurrentIndex(4);
        return true;
    }

    void MotionPanelHub::openStressContour(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (scenarioId < 0)
            return;
        m_lastScenarioId = scenarioId;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_animationPanel);
        mountPanel(p);
        p->editStressContourPanel(scenarioId);
    }

    void MotionPanelHub::openClearancePanel(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (scenarioId >= 0)
            m_lastScenarioId = scenarioId;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_clearancePanel);
        mountPanel(p);
        p->editClearancePanel(scenarioId);
    }

    void MotionPanelHub::openCurvePanel(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_curvePanel);
        mountPanel(p);
        if (scenarioId >= 0)
            p->editMotionCurvePanel(scenarioId);
        else
            p->newMotionCurvePanel();
    }

    void MotionPanelHub::openCurveSpectrumAnalysis(int scenarioId)
    {
        openCurvePanel(scenarioId);
        if (m_curvePanel)
            m_curvePanel->onPlotFftSpectrum();
    }

    void MotionPanelHub::openCurveTestCsvCompare(int scenarioId)
    {
        openCurvePanel(scenarioId);
        if (m_curvePanel)
            m_curvePanel->onImportTestCsvInteractive();
    }

    void MotionPanelHub::exportAnalysisReportInteractive(int scenarioId)
    {
        openCurvePanel(scenarioId);
        if (m_curvePanel)
            m_curvePanel->onExportAnalysisReportInteractive();
    }

    void MotionPanelHub::exportViewportImageInteractive()
    {
        if (m_animationPanel && m_animationPanel->isEditing())
        {
            m_animationPanel->onExportImageClicked();
            return;
        }
        MotionMediaExporter::exportViewportImageInteractive(nullptr, QStringLiteral("motion_viewport"));
    }

    void MotionPanelHub::exportAnimationInteractive(int scenarioId)
    {
        if (!m_animationPanel || !m_animationPanel->isEditing() || scenarioId >= 0)
            openAnimation(scenarioId);
        if (m_animationPanel)
            m_animationPanel->onExportAnimationClicked();
    }

    void MotionPanelHub::exportCurveImageInteractive(int scenarioId)
    {
        if (!m_curvePanel || !m_curvePanel->isEditing() || scenarioId >= 0)
            openCurvePanel(scenarioId);
        if (m_curvePanel)
            m_curvePanel->onExportCurveImage();
    }

    void MotionPanelHub::openLoadExportPanel(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        // 树和功能区统一按方案查找求解快照。未求解或归档不完整时仍保留方案名，禁止引用其他结果。
        openNativeLoadExportPanel(scenarioId,QString());
    }

    void MotionPanelHub::openNativeLoadExportPanel(int scenarioId, const QString& preferredVendor)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_nativeLoadExportPanel);
        p->openExportPanel(scenarioId, preferredVendor);
        mountPanel(p);
    }

    void MotionPanelHub::openLoadImportPanel(const QString& path)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_loadImportPanel);
        mountPanel(p);
        p->openWithFile(path);
    }

    void MotionPanelHub::openOptimizationPanel(int pageIndex)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_optimizationPanel);
        mountPanel(p);
        p->openOptimizationPanelByIndex(pageIndex);
    }

    void MotionPanelHub::openElectroImport(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_electroImportPanel);
        mountPanel(p);
        if (id >= 0) p->editElectroImportPanel(id);
        else p->newElectroImportPanel();
    }

    void MotionPanelHub::openElectroExport(int id, bool forceNew)
    {
        int modelId = 0;
        ModelData::mModelData* md = activeModelData(&modelId);
        if (!md)
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_electroExportPanel);
        mountPanel(p);
        if (id >= 0)
        {
            p->editElectroExportPanel(id);
            return;
        }
        if (!forceNew)
        {
            auto& rec = MotionModelStore::instance().ensure(modelId);
            const auto ids = rec.electroExports.getAllIDs();
            if (!ids.empty())
            {
                p->editElectroExportPanel(ids.back());
                return;
            }
        }
        p->newElectroExportPanel();
    }

    void MotionPanelHub::openLegacyHydraulic(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_hydraulicPanel);
        mountPanel(p);
        if (id >= 0) p->editHydraulicPanel(id);
        else p->newHydraulicPanel();
    }

    void MotionPanelHub::openRLPanel(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_rlPanel);
        mountPanel(p);
        if (id >= 0) p->editRLPanel(id);
        else p->newRLPanel();
    }

    void MotionPanelHub::openMechanismPanel(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_mechanismPanel);
        mountPanel(p);
        if (id >= 0) p->editMechanismPanel(id);
        else p->newMechanismPanel();
    }

    void MotionPanelHub::openTransmissionPanel(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_transmissionPanel);
        mountPanel(p);
        if (id >= 0) p->editTransmissionPanel(id);
        else p->newTransmissionPanel();
    }

    void MotionPanelHub::openMechElecHydPanel(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_mechElecHydPanel);
        mountPanel(p);
        if (id >= 0) p->editMechElecHydPanel(id);
        else p->newMechElecHydPanel();
    }

    void MotionPanelHub::openNewExtendedEntity(const QString& collection, const QString& subType)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_extendedPanel);
        p->openNewEntity(collection, subType);
        mountPanel(p);
    }

    void MotionPanelHub::openEditExtendedEntity(const QString& collection, int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_extendedPanel);
        p->openEditEntity(collection, id);
        mountPanel(p);
        syncSchematicSelection(collection, id, false);
    }

    void MotionPanelHub::openEntityByCollection(const QString& collection, int id)
    {
        if (id < 0)
            return;
        if (collection == QLatin1String("bodies")) openEditBody(id);
        else if (collection == QLatin1String("autoFlexBodies")) openEditAutoFlex(id);
        else if (collection == QLatin1String("markers")) openEditMarker(id);
        else if (collection == QLatin1String("joints")) openEditJoint(id);
        else if (collection == QLatin1String("couplings")) openEditCoupling(id);
        else if (collection == QLatin1String("drives")) openEditDrive(id);
        else if (collection == QLatin1String("springs")) openEditSpring(id);
        else if (collection == QLatin1String("vectorForces") || collection == QLatin1String("scalarForces")
                 || collection == QLatin1String("scalarTorques") || collection == QLatin1String("threePointForces")
                 || collection == QLatin1String("threePointTorques"))
            openEditVectorForce(id);
        else if (collection == QLatin1String("contacts")) openEditContact(id);
        else if (collection == QLatin1String("sensors")) openEditSensor(id);
        else if (collection == QLatin1String("controllers")) openEditController(id);
        else if (collection == QLatin1String("controlInputs")) openEditControlInput(id);
        else if (collection == QLatin1String("electroImports")) openElectroImport(id);
        else if (collection == QLatin1String("electroExports")) openElectroExport(id);
        else if (collection == QLatin1String("scenarios")) openEditScenario(id);
        else openEditExtendedEntity(collection, id);
    }

    void MotionPanelHub::openHydraulicFluidPanel()
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_fluidPanel);
        p->openFluidPanel();
        mountPanel(p);
    }

    void MotionPanelHub::showMultiphysicsSchematic(bool centerSelection)
    {
        int modelId = 0;
        ModelData::mModelData* md = activeModelData(&modelId);
        if (!md)
            return;
        m_schematicModelId = modelId;
        m_activeHubModelId = modelId;
        auto& rec = MotionModelStore::instance().ensure(modelId);
        syncRecordToDocument(md, rec);

        const int scenId = defaultScenarioId();
        const MotionOcc::RigidResult* solvedPtr = nullptr;
        auto it = rec.solvedResults.find(scenId);
        if (it != rec.solvedResults.end() && it->second)
            solvedPtr = it->second.get();

        if (!m_schematicDialog)
        {
            MotionOcc::MultiphysicsSchematicDialog::Callbacks cb;
            cb.commitDocument = [this](MotionOcc::NativeMotionDocument&& nextDoc) -> bool {
                int targetId = m_schematicModelId;
                ModelData::mModelData* liveMd = nullptr;
                if (targetId >= 0)
                {
                    if (auto* targetVm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(targetId))
                        liveMd = targetVm->getModelData();
                }
                if (!liveMd)
                    liveMd = activeModelData(&targetId);
                if (!liveMd)
                    return false;
                targetId = liveMd->getModelDataID();
                m_schematicModelId = targetId;

                struct SchematicCommitGuard
                {
                    bool& flag;
                    explicit SchematicCommitGuard(bool& f) : flag(f) { flag = true; }
                    ~SchematicCommitGuard() { flag = false; }
                } guard(m_inSchematicCommit);

                auto& liveRec = MotionModelStore::instance().ensure(targetId);
                syncRecordToDocument(liveMd, liveRec);
                if (!liveRec.extDoc.root.contains(QStringLiteral("formatVersion")))
                    liveRec.extDoc.root.insert(QStringLiteral("formatVersion"), 1);

                QJsonObject liveData = liveRec.extDoc.root.value(QStringLiteral("motionData")).toObject();
                const QJsonObject nextData = nextDoc.root.value(QStringLiteral("motionData")).toObject();

                static const QStringList kSchematicCols{
                    QStringLiteral("hydraulicNodes"),
                    QStringLiteral("hydraulicComponents"),
                    QStringLiteral("hydraulicCylinders"),
                    QStringLiteral("hydraulicMotors"),
                    QStringLiteral("powerSupplies"),
                    QStringLiteral("inverters"),
                    QStringLiteral("electricMotors"),
                    QStringLiteral("ehaActuators"),
                    QStringLiteral("emaActuators")
                };

                const auto stripSchematicCoords = [](QJsonObject o) {
                    o.remove(QStringLiteral("schemX"));
                    o.remove(QStringLiteral("schemY"));
                    return o;
                };

                QVector<QPair<QString, int>> createdEntities;
                QVector<QPair<QString, int>> updatedTopologyEntities;

                for (const QString& col : kSchematicCols)
                {
                    QMap<int, QJsonObject> prevById;
                    for (const auto& v : liveData.value(col).toArray())
                    {
                        const QJsonObject row = v.toObject();
                        const int id = row.value(QStringLiteral("id")).toInt(-1);
                        if (id >= 0)
                            prevById.insert(id, row);
                    }

                    const QJsonArray nextArr = nextData.value(col).toArray();
                    for (const auto& v : nextArr)
                    {
                        const QJsonObject row = v.toObject();
                        const int id = row.value(QStringLiteral("id")).toInt(-1);
                        if (id < 0)
                            continue;
                        if (!prevById.contains(id))
                        {
                            createdEntities.push_back({col, id});
                        }
                        else if (stripSchematicCoords(prevById.value(id)) != stripSchematicCoords(row))
                        {
                            updatedTopologyEntities.push_back({col, id});
                        }
                    }

                    if (nextData.contains(col) || liveData.contains(col))
                        liveData.insert(col, nextArr);
                }

                liveRec.extDoc.root.insert(QStringLiteral("motionData"), liveData);

                for (const auto& item : createdEntities)
                    emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(item.first, item.second, true);
                for (const auto& item : updatedTopologyEntities)
                    emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(item.first, item.second, false);

                if (m_extendedPanel && m_extendedPanel->isEditing())
                {
                    const QString editCol = m_extendedPanel->currentCollection();
                    const int editId = m_extendedPanel->currentEntityId();
                    for (const auto& item : updatedTopologyEntities)
                    {
                        if (item.first == editCol && item.second == editId)
                        {
                            m_extendedPanel->openEditEntity(editCol, editId);
                            break;
                        }
                    }
                }

                emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(targetId);
                return true;
            };
            cb.openEntityEditor = [this](const QString& col, int eid) {
                if (m_schematicModelId > 0)
                {
                    auto* vmm = MechPreData::mViewportModelManager::getInstance();
                    if (auto* cur = vmm->getCurrentViewportModel(); !cur || !cur->getModelData() || cur->getModelData()->getModelDataID() != m_schematicModelId)
                    {
                        vmm->setCurrentViewportModel(m_schematicModelId);
                        vmm->activatePreViewport();
                    }
                }
                openEntityByCollection(col, eid);
                if (eid >= 0)
                    emit MotionWorkbenchSignals::instance()->selectEntityInTreeRequestedSig(col, eid);
            };
            cb.onEntitySelected = [this](const QString& col, int eid) {
                if (eid >= 0)
                {
                    if (m_schematicModelId > 0)
                    {
                        auto* vmm = MechPreData::mViewportModelManager::getInstance();
                        if (auto* cur = vmm->getCurrentViewportModel(); !cur || !cur->getModelData() || cur->getModelData()->getModelDataID() != m_schematicModelId)
                        {
                            vmm->setCurrentViewportModel(m_schematicModelId);
                            vmm->activatePreViewport();
                        }
                    }
                    openEntityByCollection(col, eid);
                    emit MotionWorkbenchSignals::instance()->selectEntityInTreeRequestedSig(col, eid);
                }
            };
            cb.onFrameScrubbed = [this](int frameIndex) {
                m_lastPlaybackFrame = frameIndex;
            };
            cb.runDiagnostics = [this](const MotionOcc::NativeMotionDocument&) {
                int targetId = m_schematicModelId;
                ModelData::mModelData* liveMd = nullptr;
                if (targetId > 0)
                {
                    if (auto* targetVm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(targetId))
                        liveMd = targetVm->getModelData();
                }
                if (!liveMd)
                    liveMd = activeModelData(&targetId);
                return MotionSolverController::instance()->buildDiagnostics(liveMd, defaultScenarioId());
            };
            cb.createDefaultEntity = [](const MotionOcc::NativeMotionDocument& doc, const QString& col, const QString& type) {
                return createDefaultExtendedEntity(doc, col, type);
            };

            m_schematicDialog = new MotionOcc::MultiphysicsSchematicDialog(
                rec.extDoc, solvedPtr, m_lastPlaybackFrame, std::move(cb), findMainWindowWidget());
            m_schematicDialog->setAttribute(Qt::WA_DeleteOnClose, true);
        }
        else
        {
            m_schematicDialog->syncDocument(rec.extDoc, solvedPtr, m_lastPlaybackFrame);
        }

        m_schematicDialog->show();
        m_schematicDialog->raise();
        m_schematicDialog->activateWindow();
        if (centerSelection && m_extendedPanel && m_extendedPanel->isEditing())
            m_schematicDialog->syncSelection(m_extendedPanel->currentCollection(), m_extendedPanel->currentEntityId(), true);
    }

    void MotionPanelHub::refreshMultiphysicsSchematic()
    {
        if (!m_schematicDialog || m_inSchematicCommit)
            return;
        int modelId = m_schematicModelId;
        ModelData::mModelData* md = nullptr;
        if (modelId >= 0)
        {
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId))
                md = vm->getModelData();
        }
        if (!md)
            md = activeModelData(&modelId);
        if (!md)
            return;
        m_schematicModelId = modelId;
        auto& rec = MotionModelStore::instance().ensure(modelId);
        const int scenId = defaultScenarioId();
        const MotionOcc::RigidResult* solvedPtr = nullptr;
        auto it = rec.solvedResults.find(scenId);
        if (it != rec.solvedResults.end() && it->second)
            solvedPtr = it->second.get();
        m_schematicDialog->syncDocument(rec.extDoc, solvedPtr, m_lastPlaybackFrame);
    }

    void MotionPanelHub::syncSchematicSelection(const QString& collection, int id, bool centerInView)
    {
        if (m_schematicDialog && m_schematicDialog->isVisible())
            m_schematicDialog->syncSelection(collection, id, centerInView);
    }

    void MotionPanelHub::beginSchematicPick(MotionOcc::MultiphysicsSchematicDialog::PickRequest request)
    {
        if (!m_schematicDialog || !m_schematicDialog->isVisible())
            showMultiphysicsSchematic(false);
        else
            m_schematicDialog->raise();
        if (m_schematicDialog)
            m_schematicDialog->beginPortPick(std::move(request));
    }

    void MotionPanelHub::cancelSchematicPick()
    {
        if (m_schematicDialog && m_schematicDialog->isPortPicking())
            m_schematicDialog->cancelPortPick(false);
    }

    namespace
    {
        struct ParsedMotionImportPayload
        {
            struct StagedPart
            {
                QString filePath;
                QString wantName;
            };

            struct PrewarmedMnfPreview
            {
                int entityId = -1;
                QString mnfPath;
                std::vector<double> referenceNodes;
                std::vector<int> surfaceTriangles;
            };

            bool readOk = false;
            QString error;
            MotionOcc::NativeMotionDocument imported;
            QJsonArray mxParts;
            std::shared_ptr<Migration::PreparedSolids> migratedGeometry;
            QString candidateStep;
            bool sourceJustImported = false;
            std::shared_ptr<QTemporaryDir> tmpBrepDir;
            std::vector<StagedPart> stagedParts;
            std::vector<PrewarmedMnfPreview> prewarmedMnfPreviews;
        };

        class MotionJsonReadThread final : public QThread
        {
        public:
            MotionJsonReadThread(const QString& jsonPath,
                                 std::shared_ptr<ParsedMotionImportPayload> payload,
                                 QObject* parent = nullptr)
                : QThread(parent), m_path(jsonPath), m_payload(std::move(payload))
            {
            }

        protected:
            void run() override
            {
                if (!m_payload)
                    return;
                auto& out = *m_payload;
                out.readOk = MotionOcc::readNativeMotionDocument(m_path, out.imported, out.error);
                if (!out.readOk)
                    return;

                out.mxParts = out.imported.root.value(QStringLiteral("_mxmotionParts")).toArray();
                out.imported.root.remove(QStringLiteral("_mxmotionParts"));
                if (!out.mxParts.isEmpty())
                {
                    QJsonArray partMeta;
                    for (const auto& pv : out.mxParts)
                    {
                        const QJsonObject pObj = pv.toObject();
                        QJsonObject mObj;
                        mObj.insert(QStringLiteral("id"), pObj.value(QStringLiteral("id")));
                        mObj.insert(QStringLiteral("name"), pObj.value(QStringLiteral("name")));
                        mObj.insert(QStringLiteral("sourceName"), pObj.value(QStringLiteral("sourceName")));
                        if (pObj.contains(QStringLiteral("transparencyPercent")))
                            mObj.insert(QStringLiteral("transparencyPercent"), pObj.value(QStringLiteral("transparencyPercent")));
                        partMeta.append(mObj);
                    }
                    out.imported.root.insert(QStringLiteral("_mxmotionPartMeta"), partMeta);
                }

                // 仅对独立迁移文件使用随文档保存的几何。原生部件、明确的 CAD 引用仍优先。
                // 在后台完成校验，禁止误取恰巧同名的外部 STEP。
                const auto meta=out.imported.root.value("modelMigration").toObject();
                if (out.mxParts.isEmpty() && !meta.isEmpty() && meta.contains("shapes") &&
                    out.imported.root.value("geometryExchange").toObject().isEmpty() &&
                    out.imported.root.value("generatorNotes").toObject().isEmpty()) {
                    if (!meta.value("shapes").isArray() || meta.value("version").toInt()>2 ||
                        meta.value("files").toArray().isEmpty()) {
                        out.readOk=false;
                        out.error=QStringLiteral("迁移信息不完整或版本超出支持范围，请重新导出模型");
                        return;
                    }
                    out.migratedGeometry=std::make_shared<Migration::PreparedSolids>();
                    out.readOk=Migration::prepareImportedSolids(out.imported,*out.migratedGeometry,out.error);
                    return;
                }
                const auto tryResolveStepRef = [&](const QString& stepRef) -> QString {
                    if (stepRef.trimmed().isEmpty())
                        return {};
                    const QString direct = out.imported.assetPath(stepRef);
                    if (QFileInfo::exists(direct))
                        return direct;
                    const QString parentCandidate = QDir(out.imported.baseDirectory).filePath(QStringLiteral("../") + stepRef);
                    if (QFileInfo::exists(parentCandidate))
                        return QFileInfo(parentCandidate).absoluteFilePath();
                    return {};
                };

                out.candidateStep = tryResolveStepRef(
                    out.imported.root.value(QStringLiteral("geometryExchange")).toObject()
                        .value(QStringLiteral("stepFile")).toString());
                if (out.candidateStep.isEmpty())
                {
                    out.candidateStep = tryResolveStepRef(
                        out.imported.root.value(QStringLiteral("geometryExchange")).toObject()
                            .value(QStringLiteral("sourceCadHint")).toString());
                }
                if (out.candidateStep.isEmpty())
                {
                    out.candidateStep = tryResolveStepRef(
                        out.imported.root.value(QStringLiteral("generatorNotes")).toObject()
                            .value(QStringLiteral("geometryBinding")).toObject()
                            .value(QStringLiteral("stepFile")).toString());
                }
                if (out.candidateStep.isEmpty())
                {
                    out.candidateStep = tryResolveStepRef(
                        out.imported.root.value(QStringLiteral("generatorNotes")).toObject()
                            .value(QStringLiteral("requiredCadFile")).toString());
                }
                if (out.candidateStep.isEmpty())
                {
                    QString baseName = QFileInfo(m_path).fileName();
                    if (baseName.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                        baseName.chop(12);
                    else if (baseName.endsWith(QStringLiteral(".mxmotion"), Qt::CaseInsensitive))
                        baseName.chop(9);
                    else if (baseName.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
                        baseName.chop(5);

                    const QDir dir(out.imported.baseDirectory);
                    for (const QString& ext : {QStringLiteral(".step"), QStringLiteral(".stp"), QStringLiteral(".STEP"), QStringLiteral(".STP")})
                    {
                        const QString p = dir.filePath(baseName + ext);
                        if (QFileInfo::exists(p))
                        {
                            out.candidateStep = p;
                            break;
                        }
                    }
                    if (out.candidateStep.isEmpty())
                    {
                        const QStringList steps = dir.entryList({QStringLiteral("*.step"), QStringLiteral("*.stp")}, QDir::Files);
                        if (steps.size() == 1)
                            out.candidateStep = dir.filePath(steps.front());
                    }
                    if (out.candidateStep.isEmpty())
                    {
                        for (const QString& relSub : {QStringLiteral(".."), QStringLiteral("../stp"), QStringLiteral("../step")})
                        {
                            const QDir subDir(dir.filePath(relSub));
                            if (!subDir.exists())
                                continue;
                            const QStringList subSteps = subDir.entryList({QStringLiteral("*.step"), QStringLiteral("*.stp")}, QDir::Files);
                            if (subSteps.size() == 1)
                            {
                                out.candidateStep = subDir.filePath(subSteps.front());
                                break;
                            }
                            for (const QString& sf : subSteps)
                            {
                                const QString stem = QFileInfo(sf).completeBaseName();
                                if (!stem.isEmpty() && baseName.contains(stem, Qt::CaseInsensitive))
                                {
                                    out.candidateStep = subDir.filePath(sf);
                                    break;
                                }
                            }
                            if (!out.candidateStep.isEmpty())
                                break;
                        }
                    }
                }

                // 若无外置 STEP 而工程内嵌了 _mxmotionParts 离散 BREP/STEP 数据，亦在后台线程解码落盘至临时目录
                if (out.candidateStep.isEmpty() && !out.mxParts.isEmpty())
                {
                    out.tmpBrepDir = std::make_shared<QTemporaryDir>();
                    if (out.tmpBrepDir->isValid())
                    {
                        for (int idx = 0; idx < out.mxParts.size(); ++idx)
                        {
                            const QJsonObject pObj = out.mxParts[idx].toObject();
                            QByteArray rawCad;
                            QString ext = QStringLiteral("brep");
                            const QString brepText = pObj.value(QStringLiteral("brep")).toString();
                            if (!brepText.isEmpty())
                            {
                                rawCad = brepText.contains(QLatin1String("CASCADE Topology"))
                                    ? brepText.toUtf8()
                                    : QByteArray::fromBase64(brepText.toLatin1());
                            }
                            else if (pObj.value(QStringLiteral("cad")).isObject())
                            {
                                const QJsonObject cadObj = pObj.value(QStringLiteral("cad")).toObject();
                                const QString dataStr = cadObj.value(QStringLiteral("data")).toString();
                                const QString fmt = cadObj.value(QStringLiteral("format")).toString().toLower();
                                if (fmt == QLatin1String("step") || fmt == QLatin1String("stp"))
                                    ext = QStringLiteral("step");
                                rawCad = (cadObj.value(QStringLiteral("encoding")).toString() == QLatin1String("base64"))
                                    ? QByteArray::fromBase64(dataStr.toLatin1())
                                    : dataStr.toUtf8();
                            }
                            if (rawCad.isEmpty())
                                continue;
                            const QString wantName = pObj.value(QStringLiteral("name")).toString();
                            const QString partPath = out.tmpBrepDir->filePath(QStringLiteral("part_%1.%2").arg(idx + 1).arg(ext));
                            QFile bf(partPath);
                            if (bf.open(QIODevice::WriteOnly))
                            {
                                bf.write(rawCad);
                                bf.close();
                                out.stagedParts.push_back({partPath, wantName});
                            }
                        }
                    }
                }

                // 后台顺带预热外部 MNF 柔性体表面网格缓存，使首次点击柔性体树节点亦零磁盘解析卡顿
                const auto mnfArr = out.imported.collection(QStringLiteral("importedMnfBodies"));
                for (const auto& mv : mnfArr)
                {
                    const QJsonObject mObj = mv.toObject();
                    const int entId = mObj.value(QStringLiteral("id")).toInt(-1);
                    const QString mnfRef = mObj.value(QStringLiteral("mnfFile")).toString().trimmed();
                    if (entId < 0 || mnfRef.isEmpty())
                        continue;
                    QString mnfPath = out.imported.assetPath(mnfRef);
                    if (!QFileInfo::exists(mnfPath))
                    {
                        const QString parentMnf = QDir(out.imported.baseDirectory).filePath(QStringLiteral("../") + mnfRef);
                        if (QFileInfo::exists(parentMnf))
                            mnfPath = QFileInfo(parentMnf).absoluteFilePath();
                    }
                    if (!QFileInfo::exists(mnfPath))
                        continue;
                    MotionOcc::RigidFlexResult preview;
                    QString pErr;
                    if (!MotionOcc::readMnfSelection(mnfPath, mObj, preview, pErr))
                        continue;
                    std::vector<int> srcTris = std::move(preview.surfaceTriangles);
                    if (srcTris.empty() && mObj.contains(QStringLiteral("fallbackSurfaceTriangles")))
                    {
                        for (const auto& tv : mObj.value(QStringLiteral("fallbackSurfaceTriangles")).toArray())
                            srcTris.push_back(tv.toInt(-1));
                        MotionOcc::orientSurfaceTrianglesOutward(preview.referenceNodes, srcTris);
                    }
                    if (!preview.referenceNodes.empty() && srcTris.size() >= 3)
                    {
                        out.prewarmedMnfPreviews.push_back(
                            {entId, mnfPath, std::move(preview.referenceNodes), std::move(srcTris)});
                    }
                }
            }

        private:
            QString m_path;
            std::shared_ptr<ParsedMotionImportPayload> m_payload;
        };
    } // namespace

    void MotionPanelHub::editImportedDesignInteractive()
    {
        if (m_importingMotionJson) return;
        QScopedValueRollback<bool> guard(m_importingMotionJson,true);
        Migration::editImportedDesign(motionDialogParent(findMainWindowWidget()));
    }

    void MotionPanelHub::importExternalModelInteractive()
    {
        if (m_importingMotionJson) {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
                QStringLiteral("请等待当前模型导入完成。"),true);
            return;
        }
        QScopedValueRollback<bool> guard(m_importingMotionJson,true);
        Migration::importExternalModel(motionDialogParent(findMainWindowWidget()));
    }

    void MotionPanelHub::importMotionJsonInteractive(const QString& filePath)
    {
        importMotionJsonImpl(filePath, qApp && qApp->property("mxmotion_silent_ui").toBool());
    }

    QString MotionPanelHub::importMotionJsonSync(const QString& filePath)
    {
        if (filePath.isEmpty())
            return QStringLiteral("请选择运动数据文件。");
        return importMotionJsonImpl(filePath, true);
    }

    QString MotionPanelHub::importMotionJsonImpl(const QString& filePath, bool silentUi)
    {
        if (m_importingMotionJson)
        {
            const auto message = QStringLiteral("当前正在后台导入运动数据与几何模型，请等待当前导入完成。");
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1, message, true);
            return message;
        }

        QWidget* parent = findMainWindowWidget();
        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
            defaultDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();
        defaultDir = MotionModelStore::resolveRealPath(defaultDir);

        const QString path = filePath.isEmpty()
            ? QFileDialog::getOpenFileName(parent, QStringLiteral("导入运动数据"), defaultDir,
                                           QStringLiteral("多体运动数据 (*.motion.json *.mxmotion *.json)"))
            : filePath;
        if (path.isEmpty())
            return {};

        if (filePath.isEmpty())
            MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(path).absolutePath();

        int modelId = 0;
        ModelData::mModelData* md = activeModelData(&modelId);
        if (!md)
            return QStringLiteral("没有可导入运动数据的活动模型。");

        if (auto* host = MechCommon::panelHostRef())
            host->unEditInfoWindow();

        m_importingMotionJson = true;
        MxFunctions::mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(true);
        MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(2);

        // 结果与本次调用一起存活。解析失败或目标被关闭时，不得继续求解旧模型。
        auto importError = std::make_shared<QString>(QStringLiteral("导入中止，目标模型已关闭。"));
        auto doneFlag = std::make_shared<bool>(false);
        auto syncLoop = silentUi ? std::make_shared<QEventLoop>() : std::shared_ptr<QEventLoop>();

        auto releaseBusy = [this, doneFlag, syncLoop](bool finishBarTo100) {
            if (*doneFlag)
                return;
            *doneFlag = true;
            m_importingMotionJson = false;
            if (finishBarTo100)
                MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(100);
            MxFunctions::mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
            if (syncLoop && syncLoop->isRunning())
                syncLoop->quit();
        };

        auto lookupTargetModel = [modelId]() -> ModelData::mModelData* {
            if (auto* targetVm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId))
            {
                if (targetVm->getModelData())
                    return targetVm->getModelData();
            }
            return activeModelData();
        };

        auto finalizeMotionLoad = [this, path, silentUi, modelId, lookupTargetModel, releaseBusy, importError](
                                      const std::shared_ptr<ParsedMotionImportPayload>& job) {
            ModelData::mModelData* curMd = lookupTargetModel();
            if (!curMd)
            {
                releaseBusy(true);
                return;
            }
            const int curModelId = curMd->getModelDataID();
            auto& rec = MotionModelStore::instance().ensure(curModelId);
            QString warning;
            const auto prior=job->sourceJustImported ? MotionOcc::NativeMotionDocument{} : rec.extDoc;
            if (!loadDocumentIntoRecord(job->imported, curMd, rec, &warning))
            {
                *importError = warning.isEmpty() ? QStringLiteral("运动数据无法应用到当前模型。") : warning;
                releaseBusy(true);
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                    1, QStringLiteral("导入运动数据失败：%1").arg(warning), true);
                if (!silentUi)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        MxMotionExt::motionDialogParent(findMainWindowWidget()),
                        QStringLiteral("导入运动数据失败"), warning);
                }
                return;
            }

            for (const auto& pre : job->prewarmedMnfPreviews)
            {
                mMotionFlexBridge::cacheMnfSurfacePreview(
                    curModelId, pre.entityId, pre.mnfPath, pre.referenceNodes, pre.surfaceTriangles);
            }

            // 若 .mxmotion 工程携带部件级透明度预设（如透明机匣演示），同步应用到对应部件渲染通道
            if (!job->mxParts.isEmpty() && curMd->getMeshData())
            {
                auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(curModelId);
                if (!vm)
                    vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                std::vector<int> alphaUpdatedIds;
                const auto allPids = curMd->getMeshData()->getAllPartIds();
                for (const auto& pv : job->mxParts)
                {
                    const QJsonObject pObj = pv.toObject();
                    if (!pObj.contains(QStringLiteral("transparencyPercent")))
                        continue;
                    const double tp = pObj.value(QStringLiteral("transparencyPercent")).toDouble(0.0);
                    if (tp <= 0.0)
                        continue;
                    QString want = pObj.value(QStringLiteral("name")).toString().trimmed();
                    if (want.isEmpty())
                        continue;
                    QString wantNorm = want;
                    wantNorm.replace(QRegularExpression(QStringLiteral("\\s*\\((\\d+)\\)$")), QStringLiteral("_\\1"));
                    for (int pid : allPids)
                    {
                        const QString curName = curMd->getNameByPhyID(MxFunctions::Physical_Part, pid).trimmed();
                        if (curName.compare(want, Qt::CaseInsensitive) == 0
                            || curName.compare(wantNorm, Qt::CaseInsensitive) == 0)
                        {
                            if (mPartData* part = curMd->getMeshData()->getPartData(pid))
                            {
                                const int alphaByte = std::clamp(static_cast<int>(std::lround(255.0 * (1.0 - tp / 100.0))), 0, 255);
                                part->setPartAlpha(static_cast<ushort>(alphaByte));
                                alphaUpdatedIds.push_back(pid);
                            }
                            break;
                        }
                    }
                }
                if (vm && !alphaUpdatedIds.empty())
                {
                    if (auto* pre = vm->getPreRenderWidget())
                    {
                        if (pre->getPreRender())
                            pre->getPreRender()->setTransparent(true, 1.0f);
                    }
                    vm->updatePartShowColor(vm->getPartType(), alphaUpdatedIds);
                }
            }

            // 恢复 geometryExchange.parts 中携带的 AP214 CAD 零件工程配色，避免底层 STEP 随机粉彩覆盖
            const QJsonArray gxParts = rec.extDoc.root.value(QStringLiteral("geometryExchange")).toObject()
                                           .value(QStringLiteral("parts")).toArray();
            if (!gxParts.isEmpty() && curMd->getMeshData())
            {
                auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(curModelId);
                if (!vm)
                    vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                const auto allPids = curMd->getMeshData()->getAllPartIds();
                auto normPartName = [](QString s) {
                    s = s.trimmed();
                    s.replace(QRegularExpression(QStringLiteral("\\s*\\((\\d+)\\)$")), QStringLiteral("_\\1"));
                    return s.toLower();
                };
                QMap<QString, QList<int>> normToPids;
                for (int pid : allPids)
                {
                    const QString curName = curMd->getNameByPhyID(MxFunctions::Physical_Part, pid).trimmed();
                    if (!curName.isEmpty())
                        normToPids[normPartName(curName)].append(pid);
                }
                QSet<int> coloredUsed;
                std::vector<int> colorUpdatedIds;
                for (int gi = 0; gi < gxParts.size(); ++gi)
                {
                    const QJsonObject pObj = gxParts.at(gi).toObject();
                    const QJsonValue colVal = pObj.value(QStringLiteral("color"));
                    QColor partCol;
                    if (colVal.isArray())
                    {
                        const QJsonArray arr = colVal.toArray();
                        if (arr.size() >= 3)
                        {
                            double r = arr.at(0).toDouble(-1.0);
                            double g = arr.at(1).toDouble(-1.0);
                            double b = arr.at(2).toDouble(-1.0);
                            if (r >= 0.0 && g >= 0.0 && b >= 0.0)
                            {
                                const double scale = (std::max({r, g, b}) <= 1.001) ? 255.0 : 1.0;
                                partCol = QColor(
                                    std::clamp(static_cast<int>(std::lround(r * scale)), 0, 255),
                                    std::clamp(static_cast<int>(std::lround(g * scale)), 0, 255),
                                    std::clamp(static_cast<int>(std::lround(b * scale)), 0, 255));
                            }
                        }
                    }
                    else if (colVal.isString())
                    {
                        partCol = QColor(colVal.toString().trimmed());
                    }
                    if (!partCol.isValid())
                        continue;

                    int matchedPid = -1;
                    for (const QString& cand : {
                             pObj.value(QStringLiteral("occurrence")).toString(),
                             pObj.value(QStringLiteral("name")).toString()
                         })
                    {
                        const QString key = normPartName(cand);
                        if (key.isEmpty())
                            continue;
                        for (int pid : normToPids.value(key))
                        {
                            if (!coloredUsed.contains(pid))
                            {
                                matchedPid = pid;
                                break;
                            }
                        }
                        if (matchedPid > 0)
                            break;
                    }
                    if (matchedPid <= 0 && gxParts.size() == static_cast<int>(allPids.size()))
                    {
                        const int seqPid = pObj.value(QStringLiteral("partId")).toInt(-1);
                        if (seqPid >= 1 && seqPid <= static_cast<int>(allPids.size()))
                        {
                            const int candPid = allPids[static_cast<std::size_t>(seqPid - 1)];
                            if (!coloredUsed.contains(candPid))
                                matchedPid = candPid;
                        }
                    }
                    if (matchedPid > 0)
                    {
                        coloredUsed.insert(matchedPid);
                        if (mPartData* part = curMd->getMeshData()->getPartData(matchedPid))
                        {
                            part->setPartColor(partCol);
                            part->setPartInnerColor(partCol);
                            colorUpdatedIds.push_back(matchedPid);
                        }
                    }
                }
                if (vm && !colorUpdatedIds.empty())
                    vm->updatePartShowColor(vm->getPartType(), colorUpdatedIds);
            }

            rec.lastProjectOrJsonPath = path;
            if(auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                if(auto* pre=vm->getPreRenderWidget())
                    pre->setProperty("mxLoadedDocument",pre->property("mxLoadedDocument").toULongLong()+1);
            if (!job->candidateStep.isEmpty() && QFileInfo::exists(job->candidateStep))
                rec.sourceCadFilePath = QFileInfo(job->candidateStep).absoluteFilePath();
            else if (rec.sourceCadFilePath.isEmpty())
                rec.sourceCadFilePath = MotionModelStore::resolveSourceCadPath(rec);

            // 新读入 STEP 以源姿态为准。已载入相同实例时只应用新旧配合之差。
            if (!job->candidateStep.isEmpty() && (!rec.extDoc.root["assemblyOffsets"].toArray().isEmpty()
                || !prior.root["assemblyOffsets"].toArray().isEmpty()
                || !rec.extDoc.root["assemblyPositions"].toArray().isEmpty()
                || !prior.root["assemblyPositions"].toArray().isEmpty()
                || !rec.extDoc.root["geometryExchange"].toObject()["jointPlacements"].toArray().isEmpty()
                || !prior.root["geometryExchange"].toObject()["jointPlacements"].toArray().isEmpty())) applyAdvancedAssembly(curMd,rec.extDoc,prior);
            QVector<int> autoMountedScenarioIds;
            if (MotionModelStore::instance().mountCompanionResultsAndRebind(curModelId, path, &autoMountedScenarioIds)
                && !autoMountedScenarioIds.isEmpty())
            {
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                    0, QStringLiteral("已自动挂载同名结果数据库 %1（共 %2 个求解方案结果就绪）。")
                           .arg(QFileInfo(MotionResultArchive::companionResultPath(path)).fileName())
                           .arg(autoMountedScenarioIds.size()), false);
            }

            emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(curModelId);
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    pre->SetRotateCenterToModelCenter();
                    pre->FitView();
                    if (auto cam = pre->getCameraController())
                        cam->immediateToTargetState();
                    pre->updatePaint();
                }
            }
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                QStringLiteral("运动数据导入完成：%1").arg(QFileInfo(path).fileName()), false);
            if (!warning.isEmpty())
            {
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0, warning, true);
                if (!silentUi)
                {
                    MechMainWindow::mFramelessMessageBox::information(
                        findMainWindowWidget(), QStringLiteral("导入提示"), warning);
                }
            }
            if (curMd == activeModelData()) {
                const auto exchange=rec.extDoc.root["geometryExchange"].toObject();
                const auto v=exchange["initialViewDirection"].toArray();
                // 轻量分面壳首屏可隐藏密集三角边。走当前视口的显示命令，保持工具栏与实际显示一致。
                const auto mode=exchange["initialDisplayMode"].toString();
                if (job->sourceJustImported && (mode=="ShadedOnly" || mode=="ShadedWithEdges")) {
                    if (auto* win=findMainWindowWidget()) {
                        for (auto* group:win->findChildren<QActionGroup*>()) {
                            const auto actions=group->actions();
                            if (actions.size()!=4 || !group->isExclusive() ||
                                actions[0]->property("ttTitle")!="轮廓线" || actions[1]->property("ttTitle")!="线框模型" ||
                                actions[2]->property("ttTitle")!="隐藏线模型" || actions[3]->property("ttTitle")!="网格模型") continue;
                            auto* a=actions[mode=="ShadedOnly"?2:3];
                            if (a->isEnabled() && a->isCheckable() && !a->isChecked()) a->setChecked(true);
                            break;
                        }
                    }
                }
                if (job->sourceJustImported && v.size()==3 && v[0].isDouble() && v[1].isDouble() && v[2].isDouble())
                    MxMotionExt::fitExerciseGeometry(v[0].toDouble(),v[1].toDouble(),v[2].toDouble());
                MxMotionExt::guideImportedExercise(path);
            }
            importError->clear();
            releaseBusy(true);
        };

        auto payload = std::make_shared<ParsedMotionImportPayload>();
        auto* reader = new MotionJsonReadThread(path, payload, this);
        QObject::connect(reader, &QThread::finished, this, [=]() {
            reader->deleteLater();
            if (!payload->readOk)
            {
                *importError = payload->error.isEmpty() ? QStringLiteral("无法读取运动数据。") : payload->error;
                releaseBusy(true);
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                    1, QStringLiteral("导入运动数据失败：%1").arg(payload->error), true);
                if (!silentUi)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        findMainWindowWidget(), QStringLiteral("导入运动数据失败"), payload->error);
                }
                return;
            }

            ModelData::mModelData* curMd = lookupTargetModel();
            if (!curMd)
            {
                releaseBusy(true);
                return;
            }

            if (payload->migratedGeometry) {
                if (curMd!=md || curMd!=activeModelData() || curMd->getModelDataID()!=modelId)
                    *importError=QStringLiteral("当前模型已切换，请重新打开文件");
                else
                    *importError=Migration::reopenMigratedModel(curMd,payload->imported,path,*payload->migratedGeometry);
                releaseBusy(true);
                if (!importError->isEmpty()) {
                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,*importError,true);
                    if (!silentUi)
                        MechMainWindow::mFramelessMessageBox::warning(
                            findMainWindowWidget(),QStringLiteral("打开运动模型失败"),*importError);
                }
                return;
            }

            if (curMd->getMeshData() && curMd->getMeshData()->getAllPartIds().empty() && curMd->getGeoManager())
            {
                auto launchStepImportAndFinalize = [=](const QString& stepToLoad) {
                    payload->candidateStep = stepToLoad;
                    payload->sourceJustImported = true;
                    // 走底座多线程异步导入管线（slotImportGeoFiles）：后台线程池并行解析离散 STEP，
                    // 状态栏实时推进 0%~96%~100% 几何导入进度条，分片收尾零卡顿后再挂载多体模型树与符号
                    auto* geoMgr = curMd->getGeoManager();
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                    {
                        if (auto* pre = vm->getPreRenderWidget())
                        {
                            pre->setProperty("mxImportFitApplied",false);
                            pre->setProperty("mxTrialViewApplied",QString());
                            auto rendFitConn = std::make_shared<QMetaObject::Connection>();
                            *rendFitConn = QObject::connect(
                                pre, &mxr::CCSMRendWidget::importGeoModelRenderFinished, this,
                                [pre, rendFitConn]() {
                                    QObject::disconnect(*rendFitConn);
                                    QTimer::singleShot(30, pre, [pre]() {
                                        // A late CAD upload must not undo a project-specific fit already applied for this load.
                                        if(pre->property("mxImportFitApplied").toBool())return;
                                        pre->SetRotateCenterToModelCenter();
                                        pre->FitView();
                                        if (auto cam = pre->getCameraController())
                                            cam->immediateToTargetState();
                                        pre->updatePaint();
                                    });
                                });
                        }
                    }
                    auto geoConn = std::make_shared<QMetaObject::Connection>();
                    *geoConn = QObject::connect(
                        geoMgr, &MGeoManager::GeoManager::geoImportFinished, this,
                        [=](bool success, const QString&, const std::set<int>&) {
                            QObject::disconnect(*geoConn);
                            QTimer::singleShot(0, this, [=]() {
                                if (!success)
                                {
                                    *importError = QStringLiteral("导入运动数据关联几何文件失败：%1")
                                        .arg(QFileInfo(stepToLoad).fileName());
                                    releaseBusy(true);
                                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                                        1, QStringLiteral("导入运动数据关联几何文件失败：%1")
                                               .arg(QFileInfo(stepToLoad).fileName()), true);
                                    return;
                                }
                                finalizeMotionLoad(payload);
                            });
                        });
                    geoMgr->slotImportGeoFiles(stepToLoad,
                                               QFileInfo(stepToLoad).fileName(),
                                               /*autoDisplay=*/true);
                };

                if (!payload->candidateStep.isEmpty())
                {
                    launchStepImportAndFinalize(payload->candidateStep);
                    return;
                }
                else if (!payload->stagedParts.empty())
                {
                    auto allImportedPartIds = std::make_shared<std::set<int>>();
                    auto stepNext = std::make_shared<std::function<void(std::size_t)>>();
                    *stepNext = [=](std::size_t idx) {
                        ModelData::mModelData* stepMd = lookupTargetModel();
                        if (!stepMd || !stepMd->getGeoManager())
                        {
                            releaseBusy(true);
                            return;
                        }
                        if (idx >= payload->stagedParts.size())
                        {
                            if (!allImportedPartIds->empty())
                                stepMd->getGeoManager()->showImportedParts(*allImportedPartIds);
                            QTimer::singleShot(0, this, [=]() { finalizeMotionLoad(payload); });
                            return;
                        }
                        const auto& sp = payload->stagedParts[idx];
                        const int pct = 5 + static_cast<int>((85 * (idx + 1)) / payload->stagedParts.size());
                        MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(pct);
                        auto partConn = std::make_shared<QMetaObject::Connection>();
                        *partConn = QObject::connect(
                            stepMd->getGeoManager(), &MGeoManager::GeoManager::geoImportFinished, this,
                            [=](bool success, const QString&, const std::set<int>& partIds) {
                                QObject::disconnect(*partConn);
                                ModelData::mModelData* doneMd = lookupTargetModel();
                                if (success && doneMd && !sp.wantName.isEmpty())
                                {
                                    for (int pid : partIds)
                                    {
                                        if (allImportedPartIds->count(pid))
                                            continue;
                                        const QString oldName = doneMd->getNameByPhyID(MxFunctions::Physical_Part, pid);
                                        if (!oldName.isEmpty() && oldName != sp.wantName)
                                            doneMd->partReName(oldName, sp.wantName);
                                    }
                                }
                                if (success)
                                    allImportedPartIds->insert(partIds.begin(), partIds.end());
                                QTimer::singleShot(0, this, [=]() { (*stepNext)(idx + 1); });
                            });
                        stepMd->getGeoManager()->slotImportGeoFiles(sp.filePath, sp.wantName, /*autoDisplay=*/false);
                    };
                    (*stepNext)(0);
                    return;
                }
                else if (!silentUi)
                {
                    // 第三段兜底：视口为空且未找到外部 STEP 时，若模型包含几何绑定需求则主动提示用户定位几何文件
                    const QJsonObject mdObj = payload->imported.root.value(QStringLiteral("motionData")).toObject();
                    bool expectsGeometry = !payload->imported.bodyPartBindings.isEmpty()
                        || !mdObj.value(QStringLiteral("assemblyBindingSignatures")).toObject().isEmpty();
                    if (!expectsGeometry)
                    {
                        for (const auto& bv : mdObj.value(QStringLiteral("bodies")).toArray())
                        {
                            const QJsonObject bo = bv.toObject();
                            if (!bo.value(QStringLiteral("geoEntityIds")).toArray().isEmpty()
                                || !bo.value(QStringLiteral("geoEntityNames")).toArray().isEmpty())
                            {
                                expectsGeometry = true;
                                break;
                            }
                        }
                    }
                    if (expectsGeometry)
                    {
                        const QString rawStepRef = payload->imported.root.value(QStringLiteral("geometryExchange")).toObject()
                                                       .value(QStringLiteral("stepFile")).toString().trimmed();
                        const QString promptMsg = rawStepRef.isEmpty()
                            ? QStringLiteral("当前视口尚无几何部件，且该运动模型文件未包含有效的几何文件路径。\n\n是否立即浏览选择对应的几何文件（STEP/STP/IGES/BREP）后再完成导入？")
                            : QStringLiteral("当前视口尚无几何部件，且未找到关联几何文件：\n%1\n\n是否立即浏览指定几何文件后再完成导入？").arg(rawStepRef);
                        const auto choice = MechMainWindow::mFramelessMessageBox::question(
                            MxMotionExt::motionDialogParent(findMainWindowWidget()),
                            QStringLiteral("未找到关联几何模型"),
                            promptMsg,
                            QMessageBox::Yes | QMessageBox::No,
                            QMessageBox::Yes);
                        if (choice == QMessageBox::Yes)
                        {
                            const QString chosenCad = QFileDialog::getOpenFileName(
                                findMainWindowWidget(),
                                QStringLiteral("选择关联几何模型"),
                                QFileInfo(path).absolutePath(),
                                QStringLiteral("几何模型 (*.step *.stp *.STEP *.STP *.iges *.igs *.brep)"));
                            if (!chosenCad.isEmpty() && QFileInfo::exists(chosenCad))
                            {
                                launchStepImportAndFinalize(chosenCad);
                                return;
                            }
                        }
                        releaseBusy(true);
                        return;
                    }
                }
            }

            MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(80);
            finalizeMotionLoad(payload);
        });

        reader->start();
        if (silentUi && !*doneFlag)
            syncLoop->exec();
        return silentUi ? *importError : QString();
    }

    void MotionPanelHub::exportMotionJsonInteractive(const QString& filePath)
    {
        QWidget* parent = findMainWindowWidget();
        int modelId = 0;
        ModelData::mModelData* md = activeModelData(&modelId);
        if (!md)
            return;
        auto& rec = MotionModelStore::instance().ensure(modelId);
        syncRecordToDocument(md, rec);

        QString defaultExportDir = !rec.lastProjectOrJsonPath.isEmpty()
            ? QFileInfo(rec.lastProjectOrJsonPath).absolutePath()
            : MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        if (defaultExportDir.isEmpty() || !QFileInfo::exists(defaultExportDir))
            defaultExportDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();
        defaultExportDir = MotionModelStore::resolveRealPath(defaultExportDir);

        QString path = filePath.isEmpty()
            ? QFileDialog::getSaveFileName(parent, QStringLiteral("导出运动数据"),
                                           QDir(defaultExportDir).filePath(QStringLiteral("model.motion.json")),
                                           QStringLiteral("多体运动数据 (*.motion.json *.json)"))
            : filePath;
        if (path.isEmpty())
            return;
        if (!path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            path += QStringLiteral(".motion.json");

        // 菜单导出模式（便携分享）：自动将关联 STEP 拷贝（或将当前自建几何导出为同名 .step）至目标目录，并把 stepFile 写为同目录文件名
        QString geometryIssue;
        if (!prepareAddedAssemblyParts(md, geometryIssue))
        {
            MechMainWindow::mFramelessMessageBox::warning(parent, QStringLiteral("导出运动数据失败"), geometryIssue);
            return;
        }
        MotionOcc::NativeMotionDocument savedDocBackup = rec.extDoc;
        // 仅在导出时标记时间。同步模型、预检或打开其他文件不应改动当前工程。
        rec.extDoc.root.insert("exportTime",QDateTime::currentDateTime().toString(Qt::ISODate));
        MotionModelStore::prepareCompanionCadReference(md, rec, path, /*portableCopyOrExport=*/true);

        QString error;
        if((!savedDocBackup.root.value("geometryExchange").toObject().value("stepFile").toString().isEmpty() ||
            savedDocBackup.root.value("geometryExchange").toObject().value("instanceOrder")=="step") &&
           rec.extDoc.root.value("geometryExchange").toObject().value("stepFile").toString().isEmpty())
            error="无法复制配套几何文件，请检查源文件和目标目录。";
        if (!error.isEmpty() || !MotionOcc::writeNativeMotionDocument(path, rec.extDoc, error, /*copyExchangeAssets=*/true))
        {
            rec.extDoc = std::move(savedDocBackup);
            MechMainWindow::mFramelessMessageBox::warning(parent, QStringLiteral("导出运动数据失败"), error);
            return;
        }
        // 便携导出会改写相对路径、装配实例和颜色。只将这些信息写入副本，
        // 保留活动装配的源坐标、资源基准目录和撤销快照之间的一致性。
        if(savedDocBackup.root.contains("assemblyOffsets") || savedDocBackup.root.contains("assemblyPositions") ||
           savedDocBackup.root.value("geometryExchange").toObject().value("instanceOrder")=="step")
            rec.extDoc=std::move(savedDocBackup);
        else rec.extDoc.baseDirectory = QFileInfo(path).absolutePath();
        rec.lastProjectOrJsonPath = path;
        // 若当前模型包含已求解结果，导出显式交互保存时（filePath 为空）同步写出同目录伴生 *.mxmres
        if (filePath.isEmpty() && MotionResultArchive::hasSolvedResults(rec))
        {
            const QString resPath = MotionResultArchive::companionResultPath(path);
            if (!resPath.isEmpty() && MotionResultArchive::saveToFile(resPath, md, rec))
            {
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                    0, QStringLiteral("已同步导出伴生运动结果文件：%1").arg(resPath), false);
            }
        }
    }

    void MotionPanelHub::importMotionResultInteractive(const QString& filePath)
    {
        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        QWidget* parent = findMainWindowWidget();
        int modelId = 0;
        ModelData::mModelData* md = activeModelData(&modelId);
        if (!md)
            return;
        auto& rec = MotionModelStore::instance().ensure(modelId);

        QString defaultDir = !rec.lastProjectOrJsonPath.isEmpty()
            ? QFileInfo(rec.lastProjectOrJsonPath).absolutePath()
            : MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
            defaultDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();
        defaultDir = MotionModelStore::resolveRealPath(defaultDir);

        const QString path = filePath.isEmpty()
            ? QFileDialog::getOpenFileName(parent, QStringLiteral("导入运动结果文件"), defaultDir,
                                           QStringLiteral("多体运动结果数据库 (*.mxmres)"))
            : filePath;
        if (path.isEmpty())
            return;

        QVector<int> loadedScenarioIds;
        QString error;
        if (!MotionResultArchive::loadFromFile(path, md, rec, &loadedScenarioIds, &error))
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                1, QStringLiteral("导入运动结果失败：%1").arg(error), true);
            if (!silentUi)
                MechMainWindow::mFramelessMessageBox::warning(parent, QStringLiteral("导入运动结果失败"), error);
            return;
        }

        for (int scId : loadedScenarioIds)
            emit MotionWorkbenchSignals::instance()->solveFinishedSig(scId, true);
        emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
            0, QStringLiteral("成功加载运动结果文件 %1（共恢复 %2 个求解方案结果）。")
                   .arg(path).arg(loadedScenarioIds.size()), false);
    }

    void MotionPanelHub::exportMotionResultInteractive(const QString& filePath, int onlyScenarioId)
    {
        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        QWidget* parent = findMainWindowWidget();
        int modelId = 0;
        ModelData::mModelData* md = activeModelData(&modelId);
        if (!md)
            return;
        auto& rec = MotionModelStore::instance().ensure(modelId);
        syncRecordToDocument(md, rec);

        if (!MotionResultArchive::hasSolvedResults(rec))
        {
            if (!silentUi)
            {
                MechMainWindow::mFramelessMessageBox::information(
                    parent, QStringLiteral("导出运动结果"),
                    QStringLiteral("当前模型尚无已完成的求解结果，请先运行求解方案后再导出。"));
            }
            return;
        }

        QString defaultPath = MotionResultArchive::companionResultPath(rec.lastProjectOrJsonPath);
        if (defaultPath.isEmpty())
        {
            QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
            if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
                defaultDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();
            defaultDir = MotionModelStore::resolveRealPath(defaultDir);
            defaultPath = QDir(defaultDir).filePath(QStringLiteral("model.mxmres"));
        }

        QString path = filePath.isEmpty()
            ? QFileDialog::getSaveFileName(parent, QStringLiteral("导出运动结果文件"), defaultPath,
                                           QStringLiteral("多体运动结果数据库 (*.mxmres)"))
            : filePath;
        if (path.isEmpty())
            return;
        if (!path.endsWith(QStringLiteral(".mxmres"), Qt::CaseInsensitive))
            path += QStringLiteral(".mxmres");

        QString error;
        if (!MotionResultArchive::saveToFile(path, md, rec, &error, onlyScenarioId))
        {
            if (!silentUi)
                MechMainWindow::mFramelessMessageBox::warning(parent, QStringLiteral("导出运动结果失败"), error);
            return;
        }
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
            0, QStringLiteral("运动结果数据库已保存：%1").arg(path), false);
    }
}
