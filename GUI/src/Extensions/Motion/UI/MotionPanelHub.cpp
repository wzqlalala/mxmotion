#include "MotionPanelHub.h"
#include "MotionJsonBridge.h"
#include "MotionModeInspectorDialog.h"
#include "MotionModelStore.h"
#include "MotionSolverController.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMnfPreview.h"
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
#include "mMotionAutoFlexPanel.h"
#include "mMotionBodyBatchPanel.h"
#include "mMotionBodyPanel.h"
#include "mMotionContactPanel.h"
#include "mMotionControlInputPanel.h"
#include "mMotionControllerPanel.h"
#include "mMotionCouplingPanel.h"
#include "mMotionCurvePanel.h"
#include "mMotionDrivePanel.h"
#include "mMotionElectroExportPanel.h"
#include "mMotionElectroImportPanel.h"
#include "mMotionHydraulicPanel.h"
#include "mMotionJointPanel.h"
#include "mMotionLoadExportPanel.h"
#include "mMotionLoadImportPanel.h"
#include "mMotionMarkerPanel.h"
#include "mMotionMechElecHydPanel.h"
#include "mMotionMechanismPanel.h"
#include "mMotionRLPanel.h"
#include "mMotionScenarioPanel.h"
#include "mMotionSensorPanel.h"
#include "mMotionSpringPanel.h"
#include "mMotionTransmissionPanel.h"
#include "mMotionVectorForcePanel.h"
#include "mCurveWindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QMainWindow>
#include <QMessageBox>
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
            if (!holder)
                holder = std::make_unique<PanelT>(nullptr);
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

    MotionPanelHub::~MotionPanelHub()
    {
        // 所有被 mInfoWindow 临时收养过父指针的面板在析构前先解绑，避免双重释放
        const auto detach = [](QWidget* w) {
            if (w && w->parentWidget())
                w->setParent(nullptr);
        };
        detach(m_bodyPanel.get());
        detach(m_bodyBatchPanel.get());
        detach(m_autoFlexPanel.get());
        detach(m_markerPanel.get());
        detach(m_jointPanel.get());
        detach(m_couplingPanel.get());
        detach(m_drivePanel.get());
        detach(m_springPanel.get());
        detach(m_vectorForcePanel.get());
        detach(m_contactPanel.get());
        detach(m_sensorPanel.get());
        detach(m_controllerPanel.get());
        detach(m_controlInputPanel.get());
        detach(m_scenarioPanel.get());
        detach(m_animationPanel.get());
        detach(m_curvePanel.get());
        detach(m_loadExportPanel.get());
        detach(m_loadImportPanel.get());
        detach(m_electroImportPanel.get());
        detach(m_electroExportPanel.get());
        detach(m_hydraulicPanel.get());
        detach(m_rlPanel.get());
        detach(m_mechanismPanel.get());
        detach(m_transmissionPanel.get());
        detach(m_mechElecHydPanel.get());
        detach(m_extendedPanel.get());
        detach(m_fluidPanel.get());
        detach(m_nativeLoadExportPanel.get());
    }

    void MotionPanelHub::uneditAll(bool clearPicked)
    {
        if (m_inUnedit || QCoreApplication::closingDown())
            return;
        m_inUnedit = true;

        if (m_schematicDialog && m_schematicDialog->isPortPicking())
            m_schematicDialog->cancelPortPick(true);

        if (m_bodyPanel) m_bodyPanel->uneditMotionBodyPanel();
        if (m_bodyBatchPanel) m_bodyBatchPanel->uneditBatchPanel();
        if (m_autoFlexPanel) m_autoFlexPanel->uneditMotionAutoFlexPanel();
        if (m_markerPanel) m_markerPanel->uneditMotionMarkerPanel();
        if (m_jointPanel) m_jointPanel->uneditMotionJointPanel();
        if (m_couplingPanel) m_couplingPanel->uneditMotionCouplingPanel();
        if (m_drivePanel) m_drivePanel->uneditMotionDrivePanel();
        if (m_springPanel) m_springPanel->uneditMotionSpringPanel();
        if (m_vectorForcePanel) m_vectorForcePanel->uneditMotionVectorForcePanel();
        if (m_contactPanel) m_contactPanel->uneditMotionContactPanel();
        if (m_sensorPanel) m_sensorPanel->uneditMotionSensorPanel();
        if (m_controllerPanel) m_controllerPanel->uneditMotionControllerPanel();
        if (m_controlInputPanel) m_controlInputPanel->uneditControlInputPanel();
        if (m_scenarioPanel) m_scenarioPanel->uneditMotionScenarioPanel();
        if (m_animationPanel) m_animationPanel->uneditAnimationPanel();
        if (m_curvePanel) m_curvePanel->uneditMotionCurvePanel();
        if (m_loadExportPanel) m_loadExportPanel->uneditLoadExportPanel();
        if (m_loadImportPanel) m_loadImportPanel->deactivatePickAndCommit();
        if (m_electroImportPanel) m_electroImportPanel->uneditElectroImportPanel();
        if (m_electroExportPanel) m_electroExportPanel->uneditElectroExportPanel();
        if (m_hydraulicPanel) m_hydraulicPanel->uneditHydraulicPanel();
        if (m_rlPanel) m_rlPanel->uneditRLPanel();
        if (m_mechanismPanel) m_mechanismPanel->uneditMechanismPanel();
        if (m_transmissionPanel) m_transmissionPanel->uneditTransmissionPanel();
        if (m_mechElecHydPanel) m_mechElecHydPanel->uneditMechElecHydPanel();
        if (m_extendedPanel) m_extendedPanel->uneditExtendedPanel();
        if (m_fluidPanel) m_fluidPanel->uneditFluidPanel();
        if (m_nativeLoadExportPanel) m_nativeLoadExportPanel->uneditExportPanel();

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

    void MotionPanelHub::mountPanel(QWidget* panel)
    {
        if (!panel || QCoreApplication::closingDown())
            return;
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
        case MxFunctions::Physical_MotionScenario:
            if (m_scenarioPanel) m_scenarioPanel->onMotionScenarioDataAboutToBeDestroyed(id);
            if (m_animationPanel)
            {
                if (m_animationPanel->isEditing())
                    m_animationPanel->uneditAnimationPanel();
                m_animationPanel->onScenarioDataAboutToBeDestroyed(id);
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

        QSet<int> ownedParts;
        QStringList usedNames;
        for (int bodyId : rec.bodies.getAllIDs())
        {
            usedNames << rec.bodies.getNameByID(bodyId);
            const auto owned = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bodyId, MxFunctions::Physical_Part);
            for (int pid : owned)
                ownedParts.insert(pid);
        }

        QStringList skippedNames;
        QVector<int> createdIds;
        constexpr double kSteelDensityKgMm3 = 7.85e-6;
        for (int pid : candidates)
        {
            if (pid <= 0)
                continue;
            if (ownedParts.contains(pid))
            {
                skippedNames << meshData->getPartNameByPartId(pid);
                continue;
            }

            QString baseName = meshData->getPartNameByPartId(pid);
            if (baseName.isEmpty())
                baseName = md->getNameByPhyID(MxFunctions::Physical_Part, pid);
            if (baseName.isEmpty())
                baseName = QStringLiteral("运动体_%1").arg(pid);

            QString bodyName = baseName;
            int suffix = 1;
            while (usedNames.contains(bodyName))
                bodyName = QStringLiteral("%1-%2").arg(baseName).arg(++suffix);
            usedNames << bodyName;

            const int bid = rec.bodies.createID();
            auto* body = new MechMotionData::mMotionBody(bid, bodyName);
            body->setIsFixed(isFixed);
            body->setIsCustomMassProps(false);

            bool hasMass = false;
            if (auto* geoMgr = md->getGeoEngineDataMgr())
            {
                const GeoNeutralData::GeoSolidMass geoProps = geoMgr->engine().calcCalculatePartMass(std::vector<int>{pid}, kSteelDensityKgMm3);
                if (geoProps.mass > 1e-12)
                {
                    body->setMass(geoProps.mass);
                    body->setCenterOfMass(geoProps.centroid);
                    body->setInertia({geoProps.Ixx, geoProps.Iyy, geoProps.Izz,
                                      geoProps.Ixy, geoProps.Ixz, geoProps.Iyz});
                    hasMass = true;
                }
            }
            if (!hasMass)
            {
                body->setMass(1.0);
                body->setInertia({100.0, 100.0, 100.0, 0.0, 0.0, 0.0});
            }

            rec.bodies.addData(body);
            proxy->getMapRelationManager().appendMapRelation(
                {MxFunctions::Physical_MotionBody, bid},
                {MxFunctions::Physical_Part, pid});
            ownedParts.insert(pid);
            createdIds.append(bid);
        }

        QString msg = QStringLiteral("一键生成 %1 个运动体（部件同名，重名自动加 -x 后缀）").arg(createdIds.size());
        if (!skippedNames.isEmpty())
            msg += QStringLiteral("；跳过已归属部件：%1").arg(skippedNames.join(QStringLiteral(", ")));
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(msg);

        if (!createdIds.isEmpty())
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

    void MotionPanelHub::openNewSensor(MechMotionData::SensorType type)
    {
        int modelId = 0;
        if (!activeModelData(&modelId))
            return;
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_sensorPanel);
        mountPanel(p);
        p->newMotionSensorPanel(type);
        const auto ids = MotionModelStore::instance().ensure(modelId).sensors.getAllIDs();
        if (!ids.empty())
        {
            const int newId = ids.back();
            p->editMotionSensorPanel(newId);
            appendMotionEngineExtensions(p, QStringLiteral("sensors"), newId);
        }
    }

    void MotionPanelHub::openEditSensor(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_sensorPanel);
        mountPanel(p);
        p->editMotionSensorPanel(id);
        appendMotionEngineExtensions(p, QStringLiteral("sensors"), id);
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

    void MotionPanelHub::openLoadExportPanel(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_loadExportPanel);
        mountPanel(p);
        p->editLoadExportPanel(std::max(0, scenarioId));
    }

    void MotionPanelHub::openNativeLoadExportPanel(int scenarioId)
    {
        if (scenarioId < 0)
            scenarioId = defaultScenarioId();
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_nativeLoadExportPanel);
        mountPanel(p);
        p->openExportPanel(scenarioId);
    }

    void MotionPanelHub::openLoadImportPanel(const QString& path)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_loadImportPanel);
        mountPanel(p);
        p->openWithFile(path);
    }

    void MotionPanelHub::openElectroImport(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_electroImportPanel);
        mountPanel(p);
        if (id >= 0) p->editElectroImportPanel(id);
        else p->newElectroImportPanel();
    }

    void MotionPanelHub::openElectroExport(int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_electroExportPanel);
        mountPanel(p);
        if (id >= 0) p->editElectroExportPanel(id);
        else p->newElectroExportPanel();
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
        mountPanel(p);
        p->openNewEntity(collection, subType);
    }

    void MotionPanelHub::openEditExtendedEntity(const QString& collection, int id)
    {
        if (auto* host = MechCommon::panelHostRef()) host->unEditInfoWindow();
        auto* p = ensurePanelPtr(m_extendedPanel);
        mountPanel(p);
        p->openEditEntity(collection, id);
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
            QString candidateStep;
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
                    if (!MotionOcc::readMnfModePreview(mnfPath, preview, pErr))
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

    void MotionPanelHub::importMotionJsonInteractive(const QString& filePath)
    {
        if (m_importingMotionJson)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                1, QStringLiteral("当前正在后台导入运动数据与几何模型，请等待当前导入完成。"), true);
            return;
        }

        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        QWidget* parent = findMainWindowWidget();
        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
            defaultDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();

        const QString path = filePath.isEmpty()
            ? QFileDialog::getOpenFileName(parent, QStringLiteral("导入运动数据"), defaultDir,
                                           QStringLiteral("多体运动数据 (*.motion.json *.mxmotion *.json)"))
            : filePath;
        if (path.isEmpty())
            return;

        if (filePath.isEmpty())
            MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(path).absolutePath();

        int modelId = 0;
        ModelData::mModelData* md = activeModelData(&modelId);
        if (!md)
            return;

        if (auto* host = MechCommon::panelHostRef())
            host->unEditInfoWindow();

        m_importingMotionJson = true;
        MxFunctions::mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(true);
        MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(2);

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

        auto finalizeMotionLoad = [this, path, silentUi, modelId, lookupTargetModel, releaseBusy](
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
            if (!loadDocumentIntoRecord(job->imported, curMd, rec, &warning))
            {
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
            releaseBusy(true);
        };

        auto payload = std::make_shared<ParsedMotionImportPayload>();
        auto* reader = new MotionJsonReadThread(path, payload, this);
        QObject::connect(reader, &QThread::finished, this, [=]() {
            reader->deleteLater();
            if (!payload->readOk)
            {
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

            if (curMd->getMeshData() && curMd->getMeshData()->getAllPartIds().empty() && curMd->getGeoManager())
            {
                if (!payload->candidateStep.isEmpty())
                {
                    // 走底座多线程异步导入管线（slotImportGeoFiles）：后台线程池并行解析离散 STEP，
                    // 状态栏实时推进 0%~96%~100% 几何导入进度条，分片收尾零卡顿后再挂载多体模型树与符号
                    auto* geoMgr = curMd->getGeoManager();
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                    {
                        if (auto* pre = vm->getPreRenderWidget())
                        {
                            auto rendFitConn = std::make_shared<QMetaObject::Connection>();
                            *rendFitConn = QObject::connect(
                                pre, &mxr::CCSMRendWidget::importGeoModelRenderFinished, this,
                                [pre, rendFitConn]() {
                                    QObject::disconnect(*rendFitConn);
                                    QTimer::singleShot(30, pre, [pre]() {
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
                                    releaseBusy(true);
                                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                                        1, QStringLiteral("导入运动数据关联几何文件失败：%1")
                                               .arg(QFileInfo(payload->candidateStep).fileName()), true);
                                    return;
                                }
                                finalizeMotionLoad(payload);
                            });
                        });
                    geoMgr->slotImportGeoFiles(payload->candidateStep,
                                               QFileInfo(payload->candidateStep).fileName(),
                                               /*autoDisplay=*/true);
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
            }

            MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(80);
            finalizeMotionLoad(payload);
        });

        reader->start();
        if (silentUi && !*doneFlag)
            syncLoop->exec();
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

        QString path = filePath.isEmpty()
            ? QFileDialog::getSaveFileName(parent, QStringLiteral("导出运动数据"), QStringLiteral("model.motion.json"),
                                           QStringLiteral("多体运动数据 (*.motion.json *.json)"))
            : filePath;
        if (path.isEmpty())
            return;
        if (!path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            path += QStringLiteral(".motion.json");

        QString error;
        if (!MotionOcc::writeNativeMotionDocument(path, rec.extDoc, error))
        {
            MechMainWindow::mFramelessMessageBox::warning(parent, QStringLiteral("导出运动数据失败"), error);
            return;
        }
        // 若工程引用了同目录随附的 STEP 几何文件且导出到了新目录，自动将随附 STEP 拷贝到目标目录以便开箱重导
        const QString gxStep = rec.extDoc.root.value(QStringLiteral("geometryExchange")).toObject()
                                   .value(QStringLiteral("stepFile")).toString();
        if (!gxStep.isEmpty() && QFileInfo(gxStep).isRelative())
        {
            const QString srcStep = rec.extDoc.assetPath(gxStep);
            const QString dstStep = QFileInfo(path).absoluteDir().filePath(QFileInfo(gxStep).fileName());
            if (QFileInfo::exists(srcStep) && !QFileInfo::exists(dstStep))
                QFile::copy(srcStep, dstStep);
        }
    }
}
