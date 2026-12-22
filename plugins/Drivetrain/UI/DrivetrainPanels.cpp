#include "UI/DrivetrainPanels.h"

#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <cmath>
#include <memory>

namespace MxDrivetrainPlugin
{
    namespace
    {
        QLabel* createStatusSummaryLabel(MxPluginSdk::IMxPluginHost* host, QWidget* parent)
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

    DrivetrainPanelController::DrivetrainPanelController(MxPluginSdk::IMxPluginHost* host,
                                                         DrivetrainModelStore* store)
        : m_host(host)
        , m_store(store)
    {
    }

    void DrivetrainPanelController::openNewEntityPanel(DrivetrainEntityKind kind, const QString& subType)
    {
        if (!m_host || !m_store)
            return;
        const int modelId = 1;
        const DrivetrainEntity draft = m_store->buildDefaultEntity(
            modelId, kind, subType, m_host->listMotionBodies());
        if (kind == DrivetrainEntityKind::GearSet)
            openGearSubsystemPanel(modelId, draft, true);
        else if (kind == DrivetrainEntityKind::BeltChain)
            openBeltChainPanel(modelId, draft, true);
        else
            openBearingSupportPanel(modelId, draft, true);
    }

    void DrivetrainPanelController::openEditorForEntity(int modelId, int entityId)
    {
        if (!m_host || !m_store)
            return;
        const DrivetrainEntity* found = m_store->findEntity(modelId, entityId);
        if (!found)
            return;
        if (found->kind == DrivetrainEntityKind::GearSet)
            openGearSubsystemPanel(modelId, *found, false);
        else if (found->kind == DrivetrainEntityKind::BeltChain)
            openBeltChainPanel(modelId, *found, false);
        else
            openBearingSupportPanel(modelId, *found, false);
    }

    bool DrivetrainPanelController::commitEntityFromPanel(int modelId,
                                                          const DrivetrainEntity& draft,
                                                          bool isCreateNew,
                                                          int& inOutTrackedId)
    {
        if (!m_host || !m_store)
            return false;

        const QString cleanName = draft.name.trimmed();
        if (cleanName.isEmpty())
        {
            m_host->showFramelessWarning(QStringLiteral("参数校验"), QStringLiteral("传动对象名称不能为空。"));
            return false;
        }
        for (const auto& existing : m_store->entities(modelId))
        {
            if (existing.id != inOutTrackedId && existing.name.compare(cleanName, Qt::CaseInsensitive) == 0)
            {
                m_host->showFramelessWarning(
                    QStringLiteral("参数校验"),
                    QStringLiteral("当前工程中已存在同名传动对象：%1").arg(cleanName));
                return false;
            }
        }
        if (draft.actionBodyId >= 0 && draft.actionBodyId == draft.baseBodyId)
        {
            m_host->showFramelessWarning(
                QStringLiteral("参数校验"),
                QStringLiteral("主动端与从动端不能绑定同一个运动体，请重新选择构件。"));
            return false;
        }

        const DrivetrainModelSnapshot before = m_store->captureSnapshot(modelId);
        DrivetrainEntity toSave = draft;
        toSave.name = cleanName;
        if (inOutTrackedId > 0)
            toSave.id = inOutTrackedId;

        const bool existedBefore = (inOutTrackedId > 0 && m_store->findEntity(modelId, inOutTrackedId) != nullptr);
        const int savedId = m_store->upsertEntity(modelId, toSave);
        inOutTrackedId   = savedId;
        m_activeEntityId = savedId;

        const DrivetrainEntity* savedPtr = m_store->findEntity(modelId, savedId);
        const int tType     = savedPtr ? savedPtr->treeType() : toSave.treeType();
        const QString badge = savedPtr ? m_store->formatTreeBadge(*savedPtr) : QString();
        const QString warn  = savedPtr ? m_store->computeValidationWarning(*savedPtr, m_host->listMotionBodies()) : QString();
        const int chk       = (savedPtr && savedPtr->enabled) ? 1 : 0;
        const DrivetrainModelSnapshot after = m_store->captureSnapshot(modelId);

        const QString undoTitle = (!existedBefore && isCreateNew)
            ? QStringLiteral("新建传动单元: %1").arg(cleanName)
            : QStringLiteral("更新传动单元: %1").arg(cleanName);

        // 先恢复至 before，再通过 pushUndoCommand 统一执行 redo 并压入撤销栈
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

        m_host->appendLog(QStringLiteral("传动模块：%1 已提交").arg(cleanName));
        return true;
    }

    void DrivetrainPanelController::openGearSubsystemPanel(int modelId,
                                                           const DrivetrainEntity& initial,
                                                           bool isCreateNew)
    {
        auto* panel = m_host->createActionPanel(
            QStringLiteral("齿轮与行星轮系定义"),
            QStringLiteral("mDrivetrainGearPanel"),
            false, true, true);
        if (!panel)
            return;

        auto trackedId = std::make_shared<int>(isCreateNew ? -1 : initial.id);
        m_activeEntityId = *trackedId;

        // 1. 基本信息与齿轮构型
        auto* secBase = panel->addFoldSection(QStringLiteral("构型与标识"), true);
        auto* edName  = m_host->createCompactLineEdit(initial.name, QStringLiteral("输入齿轮副或轮系名称"), secBase->widget());
        edName->setObjectName(QStringLiteral("mxDtGearNameEdit"));

        auto* cmbType = m_host->createCompactCombo(secBase->widget());
        cmbType->setObjectName(QStringLiteral("mxDtGearSubTypeCombo"));
        cmbType->addItem(QStringLiteral("平行轴外啮合"), QStringLiteral("ParallelExternal"));
        cmbType->addItem(QStringLiteral("平行轴斜齿轮"), QStringLiteral("Helical"));
        cmbType->addItem(QStringLiteral("齿轮齿条传动"), QStringLiteral("GearRack"));
        cmbType->addItem(QStringLiteral("精密行星轮系"), QStringLiteral("Planetary"));
        const int typeIdx = cmbType->findData(initial.subType);
        if (typeIdx >= 0)
            cmbType->setCurrentIndex(typeIdx);

        auto* chkEnabled = new QCheckBox(QStringLiteral("启用此齿轮传动单元"), secBase->widget());
        chkEnabled->setChecked(initial.enabled);

        secBase->addRow(QStringLiteral("单元名称:"), edName);
        secBase->addRow(QStringLiteral("齿轮构型:"), cmbType);
        secBase->addRow(chkEnabled);

        // 2. 关联构件与啮合轴线拾取（复用宿主双色三维表面高亮与圆心吸附）
        auto* secBodies = panel->addFoldSection(QStringLiteral("关联构件与啮合轴线"), true);
        auto* pickAction = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::ActionPrimary,
            QStringLiteral("未选择主动轮"),
            initial.actionBodyId, true, secBodies->widget());
        auto* pickBase = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::BaseSecondary,
            QStringLiteral("未选择从动轮或齿圈"),
            initial.baseBodyId, false, secBodies->widget());
        auto* pickCarrier = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::ReferenceAux,
            QStringLiteral("大地或固定箱体"),
            initial.carrierBodyId, false, secBodies->widget());
        pickAction->pairWithBasePicker(pickBase, false);

        auto* pickOrigin = m_host->createPointPicker(QStringLiteral("啮合基准中心"), QStringLiteral("模型拾取"), secBodies->widget());
        pickOrigin->setCoordinate(initial.mountOrigin, false);
        auto* pickAxis = m_host->createDirectionPicker(QStringLiteral("主旋转轴方向"), secBodies->widget());
        pickAxis->setDirection(initial.axisDir);

        secBodies->addRow(QStringLiteral("主动轮体:"), pickAction->widget());
        secBodies->addRow(QStringLiteral("从动轮体:"), pickBase->widget());
        secBodies->addRow(QStringLiteral("行星架体:"), pickCarrier->widget());
        secBodies->addRow(pickOrigin->widget());
        secBodies->addRow(pickAxis->widget());

        // 3. 啮合几何与接触刚度参数（传动团队后续可在此挂载时变啮合刚度与修形求解器接口）
        auto* secMesh = panel->addFoldSection(QStringLiteral("几何参数与啮合刚度"), true);
        auto* numModule   = m_host->createNumberEdit(initial.params.value(QStringLiteral("normalModuleMm")).toDouble(2.0),     QStringLiteral("mm"),     true,  secMesh->widget());
        auto* numZ1       = m_host->createNumberEdit(initial.params.value(QStringLiteral("pinionTeeth")).toDouble(20.0),       QString(),                true,  secMesh->widget());
        auto* numZ2       = m_host->createNumberEdit(initial.params.value(QStringLiteral("wheelTeeth")).toDouble(50.0),        QString(),                true,  secMesh->widget());
        auto* numZRing    = m_host->createNumberEdit(initial.params.value(QStringLiteral("ringTeeth")).toDouble(72.0),         QString(),                true,  secMesh->widget());
        auto* numAlpha    = m_host->createNumberEdit(initial.params.value(QStringLiteral("pressureAngleDeg")).toDouble(20.0),  QStringLiteral("°"),      true,  secMesh->widget());
        auto* numBeta     = m_host->createNumberEdit(initial.params.value(QStringLiteral("helixAngleDeg")).toDouble(0.0),      QStringLiteral("°"),      false, secMesh->widget());
        auto* numFaceW    = m_host->createNumberEdit(initial.params.value(QStringLiteral("faceWidthMm")).toDouble(18.0),       QStringLiteral("mm"),     true,  secMesh->widget());
        auto* numStiff    = m_host->createNumberEdit(initial.params.value(QStringLiteral("meshStiffnessNmm")).toDouble(185000.0), QStringLiteral("N/mm"),  true,  secMesh->widget());
        auto* numDamp     = m_host->createNumberEdit(initial.params.value(QStringLiteral("meshDampingNsmm")).toDouble(12.0),   QStringLiteral("N·s/mm"), true,  secMesh->widget());
        auto* numBacklash = m_host->createNumberEdit(initial.params.value(QStringLiteral("backlashMm")).toDouble(0.04),        QStringLiteral("mm"),     true,  secMesh->widget());

        auto* lblRatioInfo = createStatusSummaryLabel(m_host, secMesh->widget());
        lblRatioInfo->setObjectName(QStringLiteral("mxDtGearSummaryLbl"));

        secMesh->addRow(QStringLiteral("法向模数:"), numModule->widget());
        secMesh->addRow(QStringLiteral("主动齿数:"), numZ1->widget());
        secMesh->addRow(QStringLiteral("从动齿数:"), numZ2->widget());
        secMesh->addRow(QStringLiteral("内齿圈齿数:"), numZRing->widget());
        secMesh->addRow(QStringLiteral("压力角:"),   numAlpha->widget());
        secMesh->addRow(QStringLiteral("螺旋角:"),   numBeta->widget());
        secMesh->addRow(QStringLiteral("有效齿宽:"), numFaceW->widget());
        secMesh->addRow(QStringLiteral("啮合刚度:"), numStiff->widget());
        secMesh->addRow(QStringLiteral("啮合阻尼:"), numDamp->widget());
        secMesh->addRow(QStringLiteral("齿侧间隙:"), numBacklash->widget());
        secMesh->addRow(lblRatioInfo);

        // 4. 快速生成三维样机骨架（供无外部 CAD 时一键构建三维齿轮副/齿条/行星减速器并自动绑体）
        auto* secProto = panel->addFoldSection(QStringLiteral("三维参数化样机生成"), false);
        auto* btnBuild3D = new QPushButton(QStringLiteral("生成三维传动样机并自动绑体"), secProto->widget());
        btnBuild3D->setObjectName(QStringLiteral("mxDtBuild3DPrototypeBtn"));
        btnBuild3D->setToolTip(QStringLiteral("按当前模数与齿数自动生成三维齿轮几何装配、旋转副与驱动并回填关联运动体"));
        m_host->styleActionButton(btnBuild3D, true);
        secProto->addRow(btnBuild3D);

        auto syncViewportPreview = [=] {
            const QString st = cmbType->currentData().toString();
            const bool isPlanetary = (st == QLatin1String("Planetary"));
            m_host->highlightBodiesInViewport(
                pickAction->bodyId(-1),
                pickBase->bodyId(-1),
                isPlanetary ? pickCarrier->bodyId(-1) : -1);

            MxPluginSdk::PluginPointMarker3D pt;
            pt.worldPos = pickOrigin->coordinate();
            pt.color    = QColor(228, 58, 58);
            pt.label    = edName->text().trimmed();

            MxPluginSdk::PluginDirectionMarker3D dir;
            dir.worldOrigin = pt.worldPos;
            dir.worldDir    = pickAxis->direction();
            dir.color       = QColor(36, 128, 255);
            dir.label       = QStringLiteral("轴线");
            m_host->setViewportTransientMarkers({pt}, {dir});
        };

        auto syncDynamicRowsAndSummary = [=] {
            const QString st = cmbType->currentData().toString();
            const bool isRack      = (st == QLatin1String("GearRack"));
            const bool isPlanetary = (st == QLatin1String("Planetary"));
            const bool isHelical   = (st == QLatin1String("Helical"));

            secBodies->setRowVisible(pickCarrier->widget(), isPlanetary);
            secBodies->refreshLayout();

            secMesh->setRowVisible(numZ2->widget(), !isRack);
            secMesh->setRowVisible(numZRing->widget(), isPlanetary);
            secMesh->setRowVisible(numBeta->widget(), isHelical || !isRack);
            secMesh->refreshLayout();

            const double mn = std::max(0.2, numModule->value());
            const int z1    = std::max(5, static_cast<int>(std::round(numZ1->value())));
            const int z2    = std::max(5, static_cast<int>(std::round(numZ2->value())));
            const int zr    = std::max(z1 + 6, static_cast<int>(std::round(numZRing->value())));
            const double betaRad = numBeta->value() * 3.14159265358979323846 / 180.0;
            const double cosB = std::max(0.2, std::cos(betaRad));

            if (isPlanetary)
            {
                const double ratio = 1.0 + static_cast<double>(zr) / static_cast<double>(z1);
                const double centerA = 0.5 * mn * static_cast<double>(z1 + z2) / cosB;
                lblRatioInfo->setText(QStringLiteral("行星减速比 i = %1 · 太阳轮至行星轮中心距 a = %2 mm")
                    .arg(ratio, 0, 'f', 3).arg(centerA, 0, 'f', 2));
            }
            else if (isRack)
            {
                const double pitchD = mn * static_cast<double>(z1) / cosB;
                const double leadPerRev = 3.14159265358979323846 * pitchD;
                lblRatioInfo->setText(QStringLiteral("小轮节圆直径 d = %1 mm · 每转直线行程 = %2 mm")
                    .arg(pitchD, 0, 'f', 2).arg(leadPerRev, 0, 'f', 2));
            }
            else
            {
                const double ratio = static_cast<double>(z2) / static_cast<double>(z1);
                const double centerA = 0.5 * mn * static_cast<double>(z1 + z2) / cosB;
                lblRatioInfo->setText(QStringLiteral("理论传动比 i = %1 · 标准中心距 a = %2 mm")
                    .arg(ratio, 0, 'f', 3).arg(centerA, 0, 'f', 2));
            }
        };

        QObject::connect(cmbType, qOverload<int>(&QComboBox::currentIndexChanged), panel->widget(), [=](int) {
            syncDynamicRowsAndSummary();
            syncViewportPreview();
        });
        numModule->onValueChanged([=](double) { syncDynamicRowsAndSummary(); });
        numZ1->onValueChanged([=](double) { syncDynamicRowsAndSummary(); });
        numZ2->onValueChanged([=](double) { syncDynamicRowsAndSummary(); });
        numZRing->onValueChanged([=](double) { syncDynamicRowsAndSummary(); });
        numBeta->onValueChanged([=](double) { syncDynamicRowsAndSummary(); });
        pickAction->onBodyChanged([=](int) { syncViewportPreview(); });
        pickBase->onBodyChanged([=](int) { syncViewportPreview(); });
        pickCarrier->onBodyChanged([=](int) { syncViewportPreview(); });
        pickOrigin->onCoordinateChanged([=](const QVector3D&) { syncViewportPreview(); });
        pickAxis->onDirectionChanged([=](const QVector3D&) { syncViewportPreview(); });

        QObject::connect(btnBuild3D, &QPushButton::clicked, panel->widget(), [=] {
            const QString st = cmbType->currentData().toString();
            const double mn  = std::max(0.5, numModule->value());
            const int z1     = std::max(6, static_cast<int>(std::round(numZ1->value())));
            const int z2     = std::max(6, static_cast<int>(std::round(numZ2->value())));
            const double fw  = std::max(6.0, numFaceW->value());

            int tplKind = 0;
            QVector<double> tplArgs;
            if (st == QLatin1String("Planetary"))
            {
                tplKind = 2;
                tplArgs = {double(z1), double(z2), mn, 60.0, -500.0};
            }
            else if (st == QLatin1String("GearRack"))
            {
                tplKind = 1;
                tplArgs = {mn * z1, std::max(120.0, mn * z1 * 2.5), fw, 180.0, 0.0};
            }
            else
            {
                tplKind = 0;
                tplArgs = {mn * z1, mn * z2, fw, 180.0, 0.0};
            }

            QString err;
            if (!m_host->buildParameterizedDrivetrainTemplate(tplKind, tplArgs, &err))
            {
                m_host->showFramelessWarning(QStringLiteral("生成样机失败"), err);
                return;
            }
            const auto bodies = m_host->listMotionBodies();
            int firstMov = -1, secondMov = -1, fixedB = -1;
            for (const auto& b : bodies)
            {
                if (b.isFixed && fixedB < 0) fixedB = b.bodyId;
                else if (!b.isFixed && firstMov < 0) firstMov = b.bodyId;
                else if (!b.isFixed && secondMov < 0) secondMov = b.bodyId;
            }
            pickAction->refreshCandidates(firstMov);
            pickBase->refreshCandidates(secondMov >= 0 ? secondMov : fixedB);
            pickCarrier->refreshCandidates(fixedB);
            if (tplKind == 0)
                pickOrigin->setCoordinate(QVector3D(static_cast<float>(0.5 * mn * z1), 0.0f, static_cast<float>(0.5 * fw)), false);
            else if (tplKind == 1)
                pickOrigin->setCoordinate(QVector3D(0.0f, 0.0f, static_cast<float>(0.5 * fw)), false);
            syncViewportPreview();
        });

        panel->setCommitCallbacks(
            [=](bool /*isOkClose*/) -> bool {
                DrivetrainEntity draft;
                draft.id            = *trackedId;
                draft.kind          = DrivetrainEntityKind::GearSet;
                draft.subType       = cmbType->currentData().toString();
                draft.name          = edName->text();
                draft.enabled       = chkEnabled->isChecked();
                draft.actionBodyId  = pickAction->bodyId(-1);
                draft.baseBodyId    = pickBase->bodyId(-1);
                draft.carrierBodyId = pickCarrier->bodyId(-1);
                draft.mountOrigin   = pickOrigin->coordinate();
                draft.axisDir       = pickAxis->direction();
                draft.params = QJsonObject{
                    {QStringLiteral("normalModuleMm"),   numModule->value()},
                    {QStringLiteral("pinionTeeth"),      static_cast<int>(std::round(numZ1->value()))},
                    {QStringLiteral("wheelTeeth"),       static_cast<int>(std::round(numZ2->value()))},
                    {QStringLiteral("ringTeeth"),        static_cast<int>(std::round(numZRing->value()))},
                    {QStringLiteral("pressureAngleDeg"), numAlpha->value()},
                    {QStringLiteral("helixAngleDeg"),    numBeta->value()},
                    {QStringLiteral("faceWidthMm"),      numFaceW->value()},
                    {QStringLiteral("meshStiffnessNmm"), numStiff->value()},
                    {QStringLiteral("meshDampingNsmm"),  numDamp->value()},
                    {QStringLiteral("backlashMm"),       numBacklash->value()}
                };
                return commitEntityFromPanel(modelId, draft, isCreateNew, *trackedId);
            },
            [this] {
                clearActiveEditingState();
            });

        panel->setTeardownCallback([this] {
            clearActiveEditingState();
            if (m_host)
                m_host->clearViewportTransientHighlights();
        });

        syncDynamicRowsAndSummary();
        m_host->showPanelInInspectorDock(panel);
        syncViewportPreview();
        if (pickAction->bodyId(-1) < 0)
            pickAction->activatePick();
    }

    void DrivetrainPanelController::openBeltChainPanel(int modelId,
                                                       const DrivetrainEntity& initial,
                                                       bool isCreateNew)
    {
        auto* panel = m_host->createActionPanel(
            QStringLiteral("带链柔性传动定义"),
            QStringLiteral("mDrivetrainBeltChainPanel"),
            false, true, true);
        if (!panel)
            return;

        auto trackedId = std::make_shared<int>(isCreateNew ? -1 : initial.id);
        m_activeEntityId = *trackedId;

        auto* secBase = panel->addFoldSection(QStringLiteral("传动类型与标识"), true);
        auto* edName  = m_host->createCompactLineEdit(initial.name, QStringLiteral("输入带链传动名称"), secBase->widget());
        auto* cmbType = m_host->createCompactCombo(secBase->widget());
        cmbType->addItem(QStringLiteral("同步齿形带"), QStringLiteral("TimingBelt"));
        cmbType->addItem(QStringLiteral("多楔摩擦带"), QStringLiteral("PolyVBelt"));
        cmbType->addItem(QStringLiteral("精密滚子链"), QStringLiteral("RollerChain"));
        const int idx = cmbType->findData(initial.subType);
        if (idx >= 0) cmbType->setCurrentIndex(idx);
        auto* chkEnabled = new QCheckBox(QStringLiteral("启用此带链传动单元"), secBase->widget());
        chkEnabled->setChecked(initial.enabled);

        secBase->addRow(QStringLiteral("单元名称:"), edName);
        secBase->addRow(QStringLiteral("传动形式:"), cmbType);
        secBase->addRow(chkEnabled);

        auto* secBodies = panel->addFoldSection(QStringLiteral("主动轮与从动轮拾取"), true);
        auto* pickDriver = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::ActionPrimary, QStringLiteral("未选择主动轮"), initial.actionBodyId, true, secBodies->widget());
        auto* pickDriven = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::BaseSecondary, QStringLiteral("未选择从动轮"), initial.baseBodyId, true, secBodies->widget());
        pickDriver->pairWithBasePicker(pickDriven, false);
        auto* pickAxis = m_host->createDirectionPicker(QStringLiteral("轮系传动平面法向"), secBodies->widget());
        pickAxis->setDirection(initial.axisDir);

        secBodies->addRow(QStringLiteral("主动带轮:"), pickDriver->widget());
        secBodies->addRow(QStringLiteral("从动带轮:"), pickDriven->widget());
        secBodies->addRow(pickAxis->widget());

        auto* secParam = panel->addFoldSection(QStringLiteral("节距张紧与等效刚度"), true);
        auto* numPitch   = m_host->createNumberEdit(initial.params.value(QStringLiteral("pitchMm")).toDouble(8.0),          QStringLiteral("mm"),     true, secParam->widget());
        auto* numZ1      = m_host->createNumberEdit(initial.params.value(QStringLiteral("driverTeeth")).toDouble(24.0),     QString(),                true, secParam->widget());
        auto* numZ2      = m_host->createNumberEdit(initial.params.value(QStringLiteral("drivenTeeth")).toDouble(48.0),     QString(),                true, secParam->widget());
        auto* numStiff   = m_host->createNumberEdit(initial.params.value(QStringLiteral("spanStiffnessNmm")).toDouble(4200.0), QStringLiteral("N/mm"), true, secParam->widget());
        auto* numDamp    = m_host->createNumberEdit(initial.params.value(QStringLiteral("spanDampingNsmm")).toDouble(3.5),  QStringLiteral("N·s/mm"), true, secParam->widget());
        auto* numPreload = m_host->createNumberEdit(initial.params.value(QStringLiteral("preloadForceN")).toDouble(180.0),  QStringLiteral("N"),      true, secParam->widget());

        secParam->addRow(QStringLiteral("带链节距:"), numPitch->widget());
        secParam->addRow(QStringLiteral("主动轮齿数:"), numZ1->widget());
        secParam->addRow(QStringLiteral("从动轮齿数:"), numZ2->widget());
        secParam->addRow(QStringLiteral("跨段刚度:"), numStiff->widget());
        secParam->addRow(QStringLiteral("跨段阻尼:"), numDamp->widget());
        secParam->addRow(QStringLiteral("初张紧力:"), numPreload->widget());

        auto syncPreview = [=] {
            m_host->highlightBodiesInViewport(pickDriver->bodyId(-1), pickDriven->bodyId(-1));
        };
        pickDriver->onBodyChanged([=](int) { syncPreview(); });
        pickDriven->onBodyChanged([=](int) { syncPreview(); });

        panel->setCommitCallbacks(
            [=](bool /*isOkClose*/) -> bool {
                DrivetrainEntity draft;
                draft.id           = *trackedId;
                draft.kind         = DrivetrainEntityKind::BeltChain;
                draft.subType      = cmbType->currentData().toString();
                draft.name         = edName->text();
                draft.enabled      = chkEnabled->isChecked();
                draft.actionBodyId = pickDriver->bodyId(-1);
                draft.baseBodyId   = pickDriven->bodyId(-1);
                draft.axisDir      = pickAxis->direction();
                draft.params = QJsonObject{
                    {QStringLiteral("pitchMm"),          numPitch->value()},
                    {QStringLiteral("driverTeeth"),      static_cast<int>(std::round(numZ1->value()))},
                    {QStringLiteral("drivenTeeth"),      static_cast<int>(std::round(numZ2->value()))},
                    {QStringLiteral("spanStiffnessNmm"), numStiff->value()},
                    {QStringLiteral("spanDampingNsmm"),  numDamp->value()},
                    {QStringLiteral("preloadForceN"),    numPreload->value()}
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
    }

    void DrivetrainPanelController::openBearingSupportPanel(int modelId,
                                                            const DrivetrainEntity& initial,
                                                            bool isCreateNew)
    {
        auto* panel = m_host->createActionPanel(
            QStringLiteral("滚动轴承五自由度支承"),
            QStringLiteral("mDrivetrainBearingPanel"),
            false, true, true);
        if (!panel)
            return;

        auto trackedId = std::make_shared<int>(isCreateNew ? -1 : initial.id);
        m_activeEntityId = *trackedId;

        auto* secBase = panel->addFoldSection(QStringLiteral("轴承类型与标识"), true);
        auto* edName  = m_host->createCompactLineEdit(initial.name, QStringLiteral("输入轴承支承名称"), secBase->widget());
        auto* cmbType = m_host->createCompactCombo(secBase->widget());
        cmbType->addItem(QStringLiteral("深沟球轴承"),   QStringLiteral("DeepGrooveBall"));
        cmbType->addItem(QStringLiteral("角接触球轴承"), QStringLiteral("AngularContactBall"));
        cmbType->addItem(QStringLiteral("圆柱滚子轴承"), QStringLiteral("CylindricalRoller"));
        cmbType->addItem(QStringLiteral("圆锥滚子轴承"), QStringLiteral("TaperedRoller"));
        const int idx = cmbType->findData(initial.subType);
        if (idx >= 0) cmbType->setCurrentIndex(idx);
        auto* chkEnabled = new QCheckBox(QStringLiteral("启用此滚动轴承支承"), secBase->widget());
        chkEnabled->setChecked(initial.enabled);

        secBase->addRow(QStringLiteral("单元名称:"), edName);
        secBase->addRow(QStringLiteral("轴承构型:"), cmbType);
        secBase->addRow(chkEnabled);

        auto* secBodies = panel->addFoldSection(QStringLiteral("内圈轴系与外圈轴承座"), true);
        auto* pickShaft = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::ActionPrimary, QStringLiteral("未选择内圈转轴"), initial.actionBodyId, true, secBodies->widget());
        auto* pickHousing = m_host->createBodyPicker(
            MxPluginSdk::PluginBodyRole::BaseSecondary, QStringLiteral("大地或轴承座"), initial.baseBodyId, false, secBodies->widget());
        pickShaft->pairWithBasePicker(pickHousing, false);
        auto* pickCenter = m_host->createPointPicker(QStringLiteral("轴承安装中心"), QStringLiteral("模型拾取"), secBodies->widget());
        pickCenter->setCoordinate(initial.mountOrigin, false);
        auto* pickAxis = m_host->createDirectionPicker(QStringLiteral("转轴中心线方向"), secBodies->widget());
        pickAxis->setDirection(initial.axisDir);

        secBodies->addRow(QStringLiteral("内圈轴体:"), pickShaft->widget());
        secBodies->addRow(QStringLiteral("外圈座体:"), pickHousing->widget());
        secBodies->addRow(pickCenter->widget());
        secBodies->addRow(pickAxis->widget());

        auto* secStiff = panel->addFoldSection(QStringLiteral("支承刚度与径轴向游隙"), true);
        auto* numKr   = m_host->createNumberEdit(initial.params.value(QStringLiteral("radialStiffnessNmm")).toDouble(240000.0), QStringLiteral("N/mm"),    true,  secStiff->widget());
        auto* numKa   = m_host->createNumberEdit(initial.params.value(QStringLiteral("axialStiffnessNmm")).toDouble(85000.0),  QStringLiteral("N/mm"),    true,  secStiff->widget());
        auto* numKt   = m_host->createNumberEdit(initial.params.value(QStringLiteral("tiltStiffnessNmDeg")).toDouble(16000.0), QStringLiteral("N·mm/°"),  true,  secStiff->widget());
        auto* numClr  = m_host->createNumberEdit(initial.params.value(QStringLiteral("radialClearanceMm")).toDouble(0.015),    QStringLiteral("mm"),      true,  secStiff->widget());
        auto* numPre  = m_host->createNumberEdit(initial.params.value(QStringLiteral("axialPreloadMm")).toDouble(0.0),         QStringLiteral("mm"),      false, secStiff->widget());
        auto* numDamp = m_host->createNumberEdit(initial.params.value(QStringLiteral("viscousDampingNsmm")).toDouble(8.0),     QStringLiteral("N·s/mm"),  true,  secStiff->widget());

        secStiff->addRow(QStringLiteral("径向刚度:"), numKr->widget());
        secStiff->addRow(QStringLiteral("轴向刚度:"), numKa->widget());
        secStiff->addRow(QStringLiteral("抗倾刚度:"), numKt->widget());
        secStiff->addRow(QStringLiteral("径向游隙:"), numClr->widget());
        secStiff->addRow(QStringLiteral("轴向预紧:"), numPre->widget());
        secStiff->addRow(QStringLiteral("粘性阻尼:"), numDamp->widget());

        auto syncPreview = [=] {
            m_host->highlightBodiesInViewport(pickShaft->bodyId(-1), pickHousing->bodyId(-1));
            MxPluginSdk::PluginPointMarker3D pt;
            pt.worldPos = pickCenter->coordinate();
            pt.color    = QColor(228, 58, 58);
            pt.label    = edName->text().trimmed();
            MxPluginSdk::PluginDirectionMarker3D dir;
            dir.worldOrigin = pt.worldPos;
            dir.worldDir    = pickAxis->direction();
            dir.color       = QColor(36, 128, 255);
            dir.label       = QStringLiteral("轴承轴向");
            m_host->setViewportTransientMarkers({pt}, {dir});
        };
        pickShaft->onBodyChanged([=](int) { syncPreview(); });
        pickHousing->onBodyChanged([=](int) { syncPreview(); });
        pickCenter->onCoordinateChanged([=](const QVector3D&) { syncPreview(); });
        pickAxis->onDirectionChanged([=](const QVector3D&) { syncPreview(); });

        panel->setCommitCallbacks(
            [=](bool /*isOkClose*/) -> bool {
                DrivetrainEntity draft;
                draft.id           = *trackedId;
                draft.kind         = DrivetrainEntityKind::Bearing;
                draft.subType      = cmbType->currentData().toString();
                draft.name         = edName->text();
                draft.enabled      = chkEnabled->isChecked();
                draft.actionBodyId = pickShaft->bodyId(-1);
                draft.baseBodyId   = pickHousing->bodyId(-1);
                draft.mountOrigin  = pickCenter->coordinate();
                draft.axisDir      = pickAxis->direction();
                draft.params = QJsonObject{
                    {QStringLiteral("radialStiffnessNmm"), numKr->value()},
                    {QStringLiteral("axialStiffnessNmm"),  numKa->value()},
                    {QStringLiteral("tiltStiffnessNmDeg"), numKt->value()},
                    {QStringLiteral("radialClearanceMm"),  numClr->value()},
                    {QStringLiteral("axialPreloadMm"),     numPre->value()},
                    {QStringLiteral("viscousDampingNsmm"), numDamp->value()}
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
    }

    void DrivetrainPanelController::openTransmissionErrorAnalysisPanel(int modelId)
    {
        if (!m_host || !m_store)
            return;

        auto* panel = m_host->createActionPanel(
            QStringLiteral("传动传递误差与阶次分析"),
            QStringLiteral("mDrivetrainTeAnalysisPanel"),
            false, false, false);
        if (!panel)
            return;

        auto* secCfg = panel->addFoldSection(QStringLiteral("分析目标与工况范围"), true);
        auto* cmbTarget = m_host->createCompactCombo(secCfg->widget());
        for (const auto& e : m_store->entities(modelId))
        {
            if (e.kind == DrivetrainEntityKind::GearSet)
                cmbTarget->addItem(e.name, e.id);
        }
        if (cmbTarget->count() == 0)
            cmbTarget->addItem(QStringLiteral("请先创建齿轮传动单元"), -1);

        auto* numRpmStart = m_host->createNumberEdit(300.0,  QStringLiteral("rpm"),  true, secCfg->widget());
        auto* numRpmEnd   = m_host->createNumberEdit(3000.0, QStringLiteral("rpm"),  true, secCfg->widget());
        auto* numTorque   = m_host->createNumberEdit(120.0,  QStringLiteral("N·m"),  true, secCfg->widget());
        auto* numHarmonic = m_host->createNumberEdit(3.0,    QString(),              true, secCfg->widget());

        secCfg->addRow(QStringLiteral("目标齿轮副:"), cmbTarget);
        secCfg->addRow(QStringLiteral("起始转速:"),   numRpmStart->widget());
        secCfg->addRow(QStringLiteral("终止转速:"),   numRpmEnd->widget());
        secCfg->addRow(QStringLiteral("负载扭矩:"),   numTorque->widget());
        secCfg->addRow(QStringLiteral("啮合阶次:"),   numHarmonic->widget());

        auto* lblStatus = createStatusSummaryLabel(m_host, secCfg->widget());
        lblStatus->setText(QStringLiteral("参数配置就绪，点击执行传递误差预评估可输出峰峰值角度误差与啮合基频。"));
        secCfg->addRow(lblStatus);

        auto* btnRun = new QPushButton(QStringLiteral("执行传递误差预评估"), secCfg->widget());
        btnRun->setToolTip(QStringLiteral("基于当前齿轮啮合刚度与负载扭矩评估准静态传递误差峰峰值与啮合激励基频"));
        m_host->styleActionButton(btnRun, true);
        secCfg->addRow(btnRun);

        QObject::connect(btnRun, &QPushButton::clicked, panel->widget(), [=] {
            const QVariant targetData = cmbTarget->currentData();
            const int targetId = targetData.isValid() ? targetData.toInt() : -1;
            const DrivetrainEntity* gear = m_store->findEntity(modelId, targetId);
            if (!gear)
            {
                m_host->showFramelessWarning(QStringLiteral("传递误差分析"), QStringLiteral("请先在传动页签下创建至少一个齿轮传动副。"));
                return;
            }
            const double mn = std::max(0.5, gear->params.value(QStringLiteral("normalModuleMm")).toDouble(2.0));
            const int z1    = std::max(6, gear->params.value(QStringLiteral("pinionTeeth")).toInt(20));
            const double km = std::max(1000.0, gear->params.value(QStringLiteral("meshStiffnessNmm")).toDouble(185000.0));
            const double rBaseMm = 0.5 * mn * z1 * std::cos(20.0 * 3.14159265358979323846 / 180.0);
            const double ftN = (numTorque->value() * 1000.0) / std::max(5.0, rBaseMm);
            const double deltaUm = (ftN / km) * 1000.0;
            const double meshFreqHz = (numRpmEnd->value() / 60.0) * z1;

            const QString msg = QStringLiteral("齿轮副 %1 · 切向啮合力 %2 N · 准静态线传递误差 %3 μm · 最高转速啮合基频 %4 Hz")
                .arg(gear->name)
                .arg(ftN, 0, 'f', 1)
                .arg(deltaUm, 0, 'f', 2)
                .arg(meshFreqHz, 0, 'f', 1);
            lblStatus->setText(msg);
            m_host->appendLog(QStringLiteral("传动分析：") + msg);
            m_host->setStatusBanner(msg);
        });

        m_host->showPanelInInspectorDock(panel);
    }

    void DrivetrainPanelController::promptImportDrivetrainTemplateJson(int modelId)
    {
        if (!m_host || !m_store)
            return;
        const QString path = QFileDialog::getOpenFileName(
            m_host->mainWindow(),
            QStringLiteral("导入传动子系统参数文件"),
            QString(),
            QStringLiteral("传动参数文件 (*.dt.json *.json)"));
        if (path.isEmpty())
            return;

        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
        {
            m_host->showFramelessWarning(QStringLiteral("导入失败"), QStringLiteral("无法读取文件：%1").arg(path));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        if (!doc.isObject())
        {
            m_host->showFramelessWarning(QStringLiteral("导入失败"), QStringLiteral("JSON 格式无效：%1").arg(path));
            return;
        }

        const DrivetrainModelSnapshot before = m_store->captureSnapshot(modelId);
        m_store->importModelJson(modelId, doc.object());
        const DrivetrainModelSnapshot after = m_store->captureSnapshot(modelId);
        m_store->restoreSnapshot(modelId, before);

        m_host->pushUndoCommand(
            QStringLiteral("导入传动子系统参数"),
            [this, modelId, after] {
                m_store->restoreSnapshot(modelId, after);
                m_host->requestTreeRefresh();
            },
            [this, modelId, before] {
                m_store->restoreSnapshot(modelId, before);
                m_host->requestTreeRefresh();
            });
        m_host->appendLog(QStringLiteral("传动模块：已导入 %1").arg(QFileInfo(path).fileName()));
    }

    void DrivetrainPanelController::promptExportDrivetrainTemplateJson(int modelId)
    {
        if (!m_host || !m_store)
            return;
        if (!m_store->hasModelData(modelId))
        {
            m_host->showFramelessWarning(QStringLiteral("导出传动参数"), QStringLiteral("当前工程尚无已创建的传动子系统单元。"));
            return;
        }
        const QString path = QFileDialog::getSaveFileName(
            m_host->mainWindow(),
            QStringLiteral("导出传动子系统参数文件"),
            QStringLiteral("drivetrain_subsystem.dt.json"),
            QStringLiteral("传动参数文件 (*.dt.json)"));
        if (path.isEmpty())
            return;

        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            m_host->showFramelessWarning(QStringLiteral("导出失败"), QStringLiteral("无法写入文件：%1").arg(path));
            return;
        }
        f.write(QJsonDocument(m_store->exportModelJson(modelId)).toJson(QJsonDocument::Indented));
        f.close();
        m_host->appendLog(QStringLiteral("传动模块：已导出 %1").arg(QFileInfo(path).fileName()));
    }
} // namespace MxDrivetrainPlugin
