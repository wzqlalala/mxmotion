#include "Physics/TireDynamics.h"
#include <QSaveFile>
#include "UI/VehiclePanels.h"

#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QMenu>
#include <QToolButton>
#include <QPushButton>
#include <memory>

namespace MxVehiclePlugin
{
    namespace
    {
        QLabel* createSummaryCardLabel(MxPluginSdk::IMxPluginHost* host, QWidget* parent)
        {
            const auto tok = host->uiTokens();
            auto* lbl = new QLabel(parent);
            lbl->setWordWrap(true);
            lbl->setStyleSheet(QStringLiteral(
                "QLabel { background-color:%1; color:%2; border:1px solid %3;"
                " border-radius:%4px; padding:4px 6px; font-size:%5px; }")
                .arg(tok.panelHex, tok.textHex, tok.borderHex)
                .arg(tok.zoneRadius)
                .arg(std::max(12, tok.bodyFontSize)));
            return lbl;
        }

    } // namespace

    VehiclePanelController::VehiclePanelController(MxPluginSdk::IMxPluginHost* host,
                                                   VehicleModelStore* store)
        : m_host(host)
        , m_store(store)
    {
    }

    void VehiclePanelController::attachEntityList(QToolButton* button,VehicleEntityKind kind,const QString& defaultType)
    {
        if(!button)return;
        auto* menu=new QMenu(button);
        button->setMenu(menu);button->setPopupMode(QToolButton::MenuButtonPopup);
        QObject::connect(menu,&QMenu::aboutToShow,menu,[this,menu,button,kind,defaultType]{
            menu->clear();
            menu->addAction("新建"+button->text()+"…",button,[this,kind,defaultType]{openNewEntityPanel(kind,defaultType);});
            bool listed=false;
            for(const auto& item:m_store->entities(1)) {
                if(item.kind!=kind)continue;
                if(!listed){menu->addSeparator();listed=true;}
                auto* action=menu->addAction(QString("编辑 %1　#%2").arg(QString(item.name).replace("&","&&")).arg(item.id),
                    button,[this,id=item.id]{openEditorForEntity(1,id);});
                action->setData(item.id);
            }
        });
    }

    void VehiclePanelController::openNewEntityPanel(VehicleEntityKind kind, const QString& subType)
    {
        if (!m_host || !m_store)
            return;
        const int modelId = 1;
        const VehicleEntity draft = m_store->buildDefaultEntity(
            modelId, kind, subType, m_host->listMotionBodies());
        switch (kind)
        {
        case VehicleEntityKind::Suspension:
            openSuspensionOrSteeringPanel(modelId, draft, true);
            break;
        case VehicleEntityKind::TireModel:
            openTireModelPanel(modelId, draft, true);
            break;
        case VehicleEntityKind::RoadProfile:
            openRoadProfilePanel(modelId, draft, true);
            break;
        case VehicleEntityKind::ManeuverCase:
            openManeuverWizardPanel(modelId, draft, true);
            break;
        }
    }

    void VehiclePanelController::openEditorForEntity(int modelId, int entityId)
    {
        if (!m_host || !m_store)
            return;
        const VehicleEntity* found = m_store->findEntity(modelId, entityId);
        if (!found)
            return;
        switch (found->kind)
        {
        case VehicleEntityKind::Suspension:
            openSuspensionOrSteeringPanel(modelId, *found, false);
            break;
        case VehicleEntityKind::TireModel:
            openTireModelPanel(modelId, *found, false);
            break;
        case VehicleEntityKind::RoadProfile:
            openRoadProfilePanel(modelId, *found, false);
            break;
        case VehicleEntityKind::ManeuverCase:
            openManeuverWizardPanel(modelId, *found, false);
            break;
        }
    }

    bool VehiclePanelController::commitEntityFromPanel(int modelId,
                                                       const VehicleEntity& draft,
                                                       bool isCreateNew,
                                                       int& inOutTrackedId)
    {
        if (!m_host || !m_store)
            return false;

        const auto* current = m_store->findEntity(modelId, inOutTrackedId);
        const QString cleanName = (current && draft.hasViewportSymbol() ? current->name : draft.name).trimmed();
        if (cleanName.isEmpty())
        {
            m_host->showFramelessWarning(QStringLiteral("参数校验"), QStringLiteral("车辆对象名称不能为空。"));
            return false;
        }
        for (const auto& existing : m_store->entities(modelId))
        {
            if (existing.id != inOutTrackedId && existing.name.compare(cleanName, Qt::CaseInsensitive) == 0)
            {
                m_host->showFramelessWarning(
                    QStringLiteral("参数校验"),
                    QStringLiteral("当前工程中已存在同名车辆对象：%1").arg(cleanName));
                return false;
            }
        }
        if ((draft.kind == VehicleEntityKind::Suspension || draft.kind == VehicleEntityKind::TireModel) &&
            draft.primaryBodyId >= 0 && draft.primaryBodyId == draft.secondaryBodyId)
        {
            m_host->showFramelessWarning(
                QStringLiteral("参数校验"),
                QStringLiteral("轮端构件与车架支承端不能绑定同一个运动体。"));
            return false;
        }

        if (const auto* previous=m_store->findEntity(modelId,inOutTrackedId)) {
            if ((previous->enabled && !draft.enabled) ||
                (previous->params.value("attachToBody").toBool() && !draft.params.value("attachToBody").toBool())) {
                if (!canDetach(modelId,*previous)) return false;
            }
        }
        const VehicleModelSnapshot before = m_store->captureSnapshot(modelId);
        VehicleEntity toSave = draft;
        if (current) toSave.visible = current->visible;
        toSave.name = cleanName;
        if (inOutTrackedId > 0)
            toSave.id = inOutTrackedId;

        const bool existedBefore = (inOutTrackedId > 0 && m_store->findEntity(modelId, inOutTrackedId) != nullptr);
        const int savedId = m_store->upsertEntity(modelId, toSave);
        inOutTrackedId   = savedId;
        m_activeEntityId = savedId;

        const VehicleEntity* savedPtr = m_store->findEntity(modelId, savedId);
        const int tType     = savedPtr ? savedPtr->treeType() : toSave.treeType();
        const QString badge = savedPtr ? m_store->formatTreeBadge(*savedPtr) : QString();
        const QString warn  = savedPtr ? m_store->computeValidationWarning(*savedPtr, m_host->listMotionBodies()) : QString();
        const int chk = savedPtr && (savedPtr->hasViewportSymbol() && m_store->refreshDisplay
            ? savedPtr->visible : savedPtr->enabled) ? 1 : 0;
        const VehicleModelSnapshot after = m_store->captureSnapshot(modelId);

        const QString undoTitle = (!existedBefore && isCreateNew)
            ? QStringLiteral("新建车辆单元: %1").arg(cleanName)
            : QStringLiteral("更新车辆单元: %1").arg(cleanName);

        m_store->restoreSnapshot(modelId, before);
        m_host->pushUndoCommand(
            undoTitle,
            [this, modelId, after, existedBefore, tType, savedId, cleanName, badge, warn, chk] {
                m_store->restoreSnapshot(modelId, after);
                if (existedBefore && m_host->updatePluginTreeItemInPlace(tType, savedId, cleanName, badge, warn, chk))
                    return;
                m_host->requestTreeRefresh();
                m_host->selectPluginTreeItem(tType, savedId);
            },
            [this, modelId, before] {
                m_store->restoreSnapshot(modelId, before);
                m_host->requestTreeRefresh();
            });

        m_host->appendLog(QStringLiteral("车辆模块：%1 已提交").arg(cleanName));
        return true;
    }

    void VehiclePanelController::openSuspensionOrSteeringPanel(int modelId,
                                                               const VehicleEntity& initial,
                                                               bool isCreateNew)
    {
        auto* panel = m_host->createActionPanel(
            QStringLiteral("悬架与转向子系统"),
            QStringLiteral("mVehicleSuspensionPanel"),
            false, true, true);
        if (!panel)
            return;

        auto trackedId = std::make_shared<int>(isCreateNew ? -1 : initial.id);
        m_activeEntityId = *trackedId;

        auto* secBase = panel->addFoldSection(QStringLiteral("拓扑构型与标识"), true);

        auto* cmbTopo = m_host->createCompactCombo(secBase->widget());
        cmbTopo->setObjectName(QStringLiteral("mxVehSuspTopoCombo"));
        cmbTopo->addItem(QStringLiteral("双叉臂悬架"),   QStringLiteral("DoubleWishbone"));
        cmbTopo->addItem(QStringLiteral("麦弗逊悬架"),   QStringLiteral("MacPherson"));
        cmbTopo->addItem(QStringLiteral("五连杆后悬架"), QStringLiteral("MultiLink5"));
        cmbTopo->addItem(QStringLiteral("钢板弹簧悬架"), QStringLiteral("LeafSpringSolidAxle"));
        cmbTopo->addItem(QStringLiteral("齿轮齿条转向"), QStringLiteral("RackPinionSteering"));
        const int topoIdx = cmbTopo->findData(initial.subType);
        if (topoIdx >= 0) cmbTopo->setCurrentIndex(topoIdx);

        auto* chkEnabled = new QCheckBox(QStringLiteral("启用此底盘子系统"), secBase->widget());
        chkEnabled->setChecked(initial.enabled);

        secBase->addRow(QStringLiteral("拓扑构型:"), cmbTopo);
        secBase->addRow(chkEnabled);

        auto* secBodies = panel->addFoldSection(QStringLiteral("关联底盘构件与硬点"), true);
        auto* pickKnuckle = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::ActionPrimary, QStringLiteral("未选择转向节或轮架"), initial.primaryBodyId, true, secBodies->widget());
        auto* pickSubframe = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::BaseSecondary, QStringLiteral("车身或副车架"), initial.secondaryBodyId, false, secBodies->widget());
        auto* pickTieRod = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::ReferenceAux, QStringLiteral("可选横拉杆或对侧轮端"), initial.auxBodyId, false, secBodies->widget());
        pickKnuckle->pairWithBasePicker(pickSubframe, false);

        auto* pickWheelCenter = m_host->createPointPicker(QStringLiteral("轮心安装硬点"), QStringLiteral("模型拾取"), secBodies->widget());
        pickWheelCenter->setCoordinate(initial.hardpointOrigin, false);

        secBodies->addRow(QStringLiteral("轮端构件:"), pickKnuckle->widget());
        secBodies->addRow(QStringLiteral("车架支承:"), pickSubframe->widget());
        secBodies->addRow(QStringLiteral("转向连杆:"), pickTieRod->widget());
        secBodies->addRow(pickWheelCenter->widget());

        auto* secElastic = panel->addFoldSection(QStringLiteral("弹性元件与定位参数"), true);
        auto* numTrack  = m_host->createNumberEdit(initial.params.value(QStringLiteral("trackWidthMm")).toDouble(1580.0),       QStringLiteral("mm"),      true,  secElastic->widget());
        auto* numSpring = m_host->createNumberEdit(initial.params.value(QStringLiteral("springStiffnessNmm")).toDouble(38.0),   QStringLiteral("N/mm"),    true,  secElastic->widget());
        auto* numDamper = m_host->createNumberEdit(initial.params.value(QStringLiteral("damperRateNsmm")).toDouble(2.6),        QStringLiteral("N·s/mm"),  true,  secElastic->widget());
        auto* numArb    = m_host->createNumberEdit(initial.params.value(QStringLiteral("antiRollStiffNmDeg")).toDouble(820.0),  QStringLiteral("N·m/°"),   true,  secElastic->widget());
        auto* numToe    = m_host->createNumberEdit(initial.params.value(QStringLiteral("staticToeDeg")).toDouble(0.15),         QStringLiteral("°"),       false, secElastic->widget());
        auto* numCamber = m_host->createNumberEdit(initial.params.value(QStringLiteral("staticCamberDeg")).toDouble(-0.8),      QStringLiteral("°"),       false, secElastic->widget());

        secElastic->addRow(QStringLiteral("轮距基准:"), numTrack->widget());
        secElastic->addRow(QStringLiteral("主簧刚度:"), numSpring->widget());
        secElastic->addRow(QStringLiteral("减振阻尼:"), numDamper->widget());
        secElastic->addRow(QStringLiteral("稳定杆刚度:"), numArb->widget());
        secElastic->addRow(QStringLiteral("静态前束角:"), numToe->widget());
        secElastic->addRow(QStringLiteral("静态外倾角:"), numCamber->widget());

        auto syncPreview = [=] {
            m_host->highlightBodiesInViewport(
                pickKnuckle->bodyId(-1),
                pickSubframe->bodyId(-1),
                pickTieRod->bodyId(-1));
            MxPluginSdk::PluginPointMarker3D pt;
            pt.worldPos = pickWheelCenter->coordinate();
            pt.color    = QColor(228, 58, 58);
            pt.label = initial.name;
            m_host->setViewportTransientMarkers({pt}, {});
        };
        pickKnuckle->onBodyChanged([=](int) { syncPreview(); });
        pickSubframe->onBodyChanged([=](int) { syncPreview(); });
        pickTieRod->onBodyChanged([=](int) { syncPreview(); });
        pickWheelCenter->onCoordinateChanged([=](const QVector3D&) { syncPreview(); });

        panel->setCommitCallbacks(
            [=](bool /*isOkClose*/) -> bool {
                VehicleEntity draft;
                draft.id              = *trackedId;
                draft.kind            = VehicleEntityKind::Suspension;
                draft.subType         = cmbTopo->currentData().toString();
                draft.name = initial.name;
                draft.enabled         = chkEnabled->isChecked();
                draft.primaryBodyId   = pickKnuckle->bodyId(-1);
                draft.secondaryBodyId = pickSubframe->bodyId(-1);
                draft.auxBodyId       = pickTieRod->bodyId(-1);
                draft.hardpointOrigin = pickWheelCenter->coordinate();
                draft.params = QJsonObject{
                    {QStringLiteral("trackWidthMm"),       numTrack->value()},
                    {QStringLiteral("springStiffnessNmm"), numSpring->value()},
                    {QStringLiteral("damperRateNsmm"),     numDamper->value()},
                    {QStringLiteral("antiRollStiffNmDeg"), numArb->value()},
                    {QStringLiteral("staticToeDeg"),       numToe->value()},
                    {QStringLiteral("staticCamberDeg"),    numCamber->value()}
                };
                return commitEntityFromPanel(modelId, draft, isCreateNew, *trackedId);
            },
            [this] { clearActiveEditingState(); });

        panel->setTeardownCallback([this] {
            clearActiveEditingState();
            if (m_host)
                m_host->clearViewportTransientHighlights();
        });

        m_host->showPanelInInspectorDock(panel);
        syncPreview();
        if (pickKnuckle->bodyId(-1) < 0)
            pickKnuckle->activatePick();
    }

    void VehiclePanelController::openManeuverWizardPanel(int modelId,
                                                         const VehicleEntity& initial,
                                                         bool isCreateNew)
    {
        auto* panel = m_host->createActionPanel(
            QStringLiteral("悬架台架与整车工况配置"),
            QStringLiteral("mVehicleManeuverPanel"),
            false, true, true);
        if (!panel)
            return;

        auto trackedId = std::make_shared<int>(isCreateNew ? -1 : initial.id);
        m_activeEntityId = *trackedId;

        auto* secBase = panel->addFoldSection(QStringLiteral("标准试验工况选择"), true);
        auto* cmbCase = m_host->createCompactCombo(secBase->widget());
        cmbCase->addItem(QStringLiteral("悬架K与C台架"), QStringLiteral("KnCTestRig"));
        cmbCase->addItem(QStringLiteral("角阶跃操稳"),   QStringLiteral("StepSteer"));
        cmbCase->addItem(QStringLiteral("双移线避障"),   QStringLiteral("DoubleLaneChange"));
        cmbCase->addItem(QStringLiteral("随机路平顺性"), QStringLiteral("RideComfort"));
        cmbCase->addItem(QStringLiteral("直线紧急制动"), QStringLiteral("StraightBraking"));
        const int cIdx = cmbCase->findData(initial.subType);
        if (cIdx >= 0) cmbCase->setCurrentIndex(cIdx);

        auto* chkEnabled = new QCheckBox(QStringLiteral("纳入整车多工况求解队列"), secBase->widget());
        chkEnabled->setChecked(initial.enabled);

        secBase->addRow(QStringLiteral("试验标准:"), cmbCase);
        secBase->addRow(chkEnabled);

        auto* secInput = panel->addFoldSection(QStringLiteral("车速与台架激励幅值"), true);
        auto* pickChassis = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::ActionPrimary, QStringLiteral("可选车身参考刚体"), initial.primaryBodyId, false, secInput->widget());
        auto* numSpeed  = m_host->createNumberEdit(initial.params.value(QStringLiteral("vehicleSpeedKmh")).toDouble(80.0),  QStringLiteral("km/h"), true, secInput->widget());
        auto* numTravel = m_host->createNumberEdit(initial.params.value(QStringLiteral("wheelTravelAmpMm")).toDouble(60.0), QStringLiteral("mm"),   true, secInput->widget());
        auto* numSteer  = m_host->createNumberEdit(initial.params.value(QStringLiteral("steerWheelAmpDeg")).toDouble(90.0), QStringLiteral("°"),    false, secInput->widget());
        auto* numDur    = m_host->createNumberEdit(initial.params.value(QStringLiteral("durationSec")).toDouble(6.0),       QStringLiteral("s"),    true, secInput->widget());
        auto* numFreq   = m_host->createNumberEdit(initial.params.value(QStringLiteral("sampleFreqHz")).toDouble(100.0),    QStringLiteral("Hz"),   true, secInput->widget());

        secInput->addRow(QStringLiteral("车身刚体:"), pickChassis->widget());
        secInput->addRow(QStringLiteral("试验车速:"), numSpeed->widget());
        secInput->addRow(QStringLiteral("轮跳幅值:"), numTravel->widget());
        secInput->addRow(QStringLiteral("转角幅值:"), numSteer->widget());
        secInput->addRow(QStringLiteral("仿真时长:"), numDur->widget());
        secInput->addRow(QStringLiteral("采样频率:"), numFreq->widget());

        auto* lblHint = createSummaryCardLabel(m_host, secInput->widget());
        lblHint->setText(QStringLiteral("当前保存工况参数。轮胎受力请使用单轮试验台或在轮胎模型中启用整机求解。"));
        secInput->addRow(lblHint);

        panel->setCommitCallbacks(
            [=](bool /*isOkClose*/) -> bool {
                VehicleEntity draft;
                draft.id            = *trackedId;
                draft.kind          = VehicleEntityKind::ManeuverCase;
                draft.subType       = cmbCase->currentData().toString();
                draft.name = initial.name;
                draft.enabled       = chkEnabled->isChecked();
                draft.primaryBodyId = pickChassis->bodyId(-1);
                draft.params = QJsonObject{
                    {QStringLiteral("vehicleSpeedKmh"),  numSpeed->value()},
                    {QStringLiteral("wheelTravelAmpMm"), numTravel->value()},
                    {QStringLiteral("steerWheelAmpDeg"), numSteer->value()},
                    {QStringLiteral("durationSec"),      numDur->value()},
                    {QStringLiteral("sampleFreqHz"),     numFreq->value()}
                };
                return commitEntityFromPanel(modelId, draft, isCreateNew, *trackedId);
            },
            [this] { clearActiveEditingState(); });

        panel->setTeardownCallback([this] {
            clearActiveEditingState();
            if (m_host)
                m_host->clearViewportTransientHighlights();
        });

        m_host->showPanelInInspectorDock(panel);
    }

    bool VehiclePanelController::canDetach(int modelId,const VehicleEntity& entity) const
    {
        QStringList users;
        if (entity.kind==VehicleEntityKind::RoadProfile) {
            for (const auto& row:m_store->entities(modelId)) if (row.kind==VehicleEntityKind::TireModel &&
                row.params.value("roadId").toInt()==entity.id) users<<row.name;
        }
        if (entity.kind==VehicleEntityKind::TireModel) users=m_host->motionReferenceUsers("tires",entity.id);
        if (users.isEmpty()) return true;
        m_host->showFramelessWarning("对象正在使用",entity.name+" 仍被以下对象引用，请先修改绑定。\n"+users.join("、"));
        return false;
    }

    void VehiclePanelController::promptImportTireOrRoadFile(int modelId)
    {
        if (!m_host || !m_store) return;
        QString filter;
        const auto path=QFileDialog::getOpenFileName(m_host->mainWindow(),"导入轮胎参数或道面",{},
             "轮胎参数 (*.json);;纵向不平度 (*.csv);;三维高程网格 (*.csv);;车辆子系统 (*.veh.json)",&filter);
        if (path.isEmpty()) return;
        const QFileInfo info(path);
        QString error;
        if (path.endsWith(".veh.json",Qt::CaseInsensitive) || filter.startsWith("车辆")) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly) || file.size()>64*1024*1024) {m_host->showFramelessWarning("导入失败","请使用小于 64 MiB 的车辆参数文件。");return;}
            const auto section=QJsonDocument::fromJson(file.readAll()).object();
            if (!section.value("entities").isArray() || section.value("schemaVersion").toInt()<1 ||
                section.value("schemaVersion").toInt()>2 || section.value("entities").toArray().isEmpty()) {
                m_host->showFramelessWarning("导入失败","车辆文件的版本或对象表无效。");return;
            }
            VehicleModelStore incoming;
            incoming.importModelJson(modelId,section);
            const auto before=m_store->captureSnapshot(modelId);
            QHash<int,int> mapping;
            int next=before.nextId;
            for (const auto& row:incoming.entities(modelId)) {
                if (mapping.contains(row.id)) {m_host->showFramelessWarning("导入失败","车辆对象编号重复。");return;}
                mapping[row.id]=next++;
            }
            for (auto row:incoming.entities(modelId)) {
                if (row.kind==VehicleEntityKind::TireModel) {
                    const int road=row.params["roadId"].toInt();
                    if (road && !mapping.contains(road)) {m_store->restoreSnapshot(modelId,before);
                        m_host->showFramelessWarning("导入失败","轮胎引用的道面不存在。");return;}
                    row.params["roadId"]=mapping.value(road,0);
                    row.params["attachToBody"]=false;
                }
                row.id=mapping.value(row.id);
                row.name=m_store->makeUniqueName(modelId,row.name);
                m_store->upsertEntity(modelId,row);
            }
            auto after=m_store->captureSnapshot(modelId);
            m_store->restoreSnapshot(modelId,before);
            auto apply=[this,modelId](const VehicleModelSnapshot& snap){m_store->restoreSnapshot(modelId,snap);m_host->requestTreeRefresh();};
            m_host->pushUndoCommand("导入车辆参数",[apply,after]{apply(after);},[apply,before]{apply(before);});
            m_host->appendLog("已追加车辆参数。请为新轮胎确认轮毂并启用整机载荷。");
            return;
        }
        const bool tire=info.suffix().toLower()=="json";
        auto entity=m_store->buildDefaultEntity(modelId,tire?VehicleEntityKind::TireModel:VehicleEntityKind::RoadProfile,
            tire?"Linear":filter.startsWith("三维")?"Grid":"Profile",m_host->listMotionBodies());
        entity.name=m_store->makeUniqueName(modelId,info.completeBaseName());
        const bool ok=tire?readTireFile(path,entity,error):readRoadFile(path,entity,error);
        if (!ok) {m_host->showFramelessWarning("导入失败",error);return;}
        int id=-1;
        if (commitEntityFromPanel(modelId,entity,true,id)) openEditorForEntity(modelId,id);
    }

    void VehiclePanelController::promptExportVehicleTemplateJson(int modelId)
    {
        if (!m_host || !m_store)
            return;
        if (!m_store->hasModelData(modelId))
        {
            m_host->showFramelessWarning(QStringLiteral("导出车辆参数"), QStringLiteral("当前工程尚无已创建的车辆子系统单元。"));
            return;
        }
        const QString path = QFileDialog::getSaveFileName(
            m_host->mainWindow(),
            QStringLiteral("导出车辆子系统参数文件"),
            QStringLiteral("vehicle_subsystem.veh.json"),
            QStringLiteral("车辆参数文件 (*.veh.json)"));
        if (path.isEmpty())
            return;

        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly))
        {
            m_host->showFramelessWarning(QStringLiteral("导出失败"), QStringLiteral("无法写入文件：%1").arg(path));
            return;
        }
        const auto bytes=QJsonDocument(m_store->exportModelJson(modelId)).toJson(QJsonDocument::Indented);
        if (f.write(bytes)!=bytes.size() || !f.commit()) {m_host->showFramelessWarning("导出失败",f.errorString());return;}
        m_host->appendLog(QStringLiteral("车辆模块：已导出 %1").arg(QFileInfo(path).fileName()));
    }
} // namespace MxVehiclePlugin
