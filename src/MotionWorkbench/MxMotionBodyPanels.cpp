#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MxMotionCadPicking.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLocale>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace MxMotionUi
{
    using namespace Detail;

    namespace
    {
        std::array<double, 3> bodyComponents(const QJsonValue& source)
        {
            if (source.isArray()) {
                const auto a = source.toArray();
                if (a.size() >= 3)
                    return {a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble()};
            }
            const auto o = source.toObject();
            return {o.value("x").toDouble(), o.value("y").toDouble(), o.value("z").toDouble()};
        }

        class BodyCalcEdit final : public MxFunctions::mCalcLineEdit
        {
        public:
            BodyCalcEdit(double initial, const QString& unit, bool nonNegative, QWidget* parent)
                : mCalcLineEdit(parent), m_unitText(unit)
            {
                setNonNegative(nonNegative);
                setUnit(unit);
                setValue(initial);
                // 基类先完成单位换算。保留换算后的表达式，避免再次失焦时提交舍入值。
                connect(this, &QLineEdit::editingFinished, this, [this] {
                    if (!isValid())
                        return;
                    // 基类提交精度为 16 位。仅切换焦点时保留可往返原始 double 的末位。
                    if (expression() == QString::number(m_previousValue, 'g', 16)) {
                        setValue(m_previousValue);
                    } else {
                        m_previousValue = value();
                        setText(expression());
                        setCursorPosition(0);
                    }
                });
            }

            void setValue(double value)
            {
                m_previousValue = value;
                const QString full = QString::number(value, 'g', QLocale::FloatingPointShortest);
                setExpression(full);
                setText(full);
                setCursorPosition(0);
            }

        protected:
            void paintEvent(QPaintEvent* event) override
            {
                QStyleOptionFrame frame;
                initStyleOption(&frame);
                if (!MxUi::paintFittedNumbers(this, frame, {text()}))
                    mCalcLineEdit::paintEvent(event);
            }

            bool event(QEvent* event) override
            {
                if (event->type() == QEvent::ToolTip && isValid() && !isModified()) {
                    QString tip = expression() + QStringLiteral(" ") + m_unitText;
                    if (!toolTip().isEmpty())
                        tip += QStringLiteral("\n") + toolTip();
                    QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(), tip, this);
                    return true;
                }
                return mCalcLineEdit::event(event);
            }

        private:
            QString m_unitText;
            double m_previousValue = 0;
        };

        QString cleanCadEntityName(const QString& rawName)
        {
            QString s = rawName.trimmed();
            s.remove(QRegularExpression(QStringLiteral("^NAUO\\d+_"), QRegularExpression::CaseInsensitiveOption));
            s.remove(QRegularExpression(QStringLiteral("_(SOLID|BREP|BODY)$"), QRegularExpression::CaseInsensitiveOption));
            return s.trimmed();
        }
    } // namespace

    // =========================================================================
    // 1. 运动体创建 / 编辑面板（1:1 还原原版 mMotionBodyPanel）
    //    分组结构（无多余内部标题栏、无名称/状态行）：
    //    1) 运动体对象（多选列表 + 4 竖排图标按钮 + 暖橙/亮青蓝双色面与 PartAABB 高亮）
    //    2) 质量和惯性矩（由几何体自动计算 / 用户自定义 + 质心单行坐标拾取 + 质量与六分量惯量）
    //    3) 设置（不使用运动副而固定运动体 + 初速度 X/Y/Z + 初角速度 X/Y/Z）
    //    4) 刚柔耦合切换（耦合模式状态 + 切换为柔性体… / 柔性参数…）
    // =========================================================================
    void MxMotionWorkbench::openBodyEditorPanel(int bodyId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("bodies"), bodyId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        if (m_host.selectionState)
            m_host.selectionState->selectedHits.clear();

        m_activeEditCollection = QStringLiteral("bodies");
        m_activeEditEntityId = bodyId;
        m_activePanelPickReceiver = nullptr;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("bodies"), m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑运动体"), false);
        panel->setObjectName(QStringLiteral("mMotionBodyPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        // 1. 运动体对象
        auto* foldObject = new MechMainWindow::FoldSection(QStringLiteral("运动体对象"), panel->bodyWidget());
        auto* partAssign = new MxUi::MxPartAssignmentWidget(m_host.assemblyDoc, m_host.selectionState, foldObject);
        partAssign->setObjectName(QStringLiteral("mxPartAssignmentWidget"));

        std::vector<uint32_t> initialAssigned;
        for (int pid : m_motionDoc.bodyPartBindings.value(bodyId))
        {
            if (pid > 0)
                initialAssigned.push_back(static_cast<uint32_t>(pid));
        }
        partAssign->setAssignedNodeIds(initialAssigned);
        foldObject->addRow(partAssign);
        panel->addSection(foldObject);

        // 2. 质量和惯性矩
        auto* foldMass = new MechMainWindow::FoldSection(QStringLiteral("质量和惯性矩"), panel->bodyWidget());
        auto* cmbMassOpt = new QComboBox(foldMass);
        cmbMassOpt->setObjectName(QStringLiteral("mxBodyMassOptionCombo"));
        cmbMassOpt->addItem(QStringLiteral("由几何体自动计算"));
        cmbMassOpt->addItem(QStringLiteral("用户自定义"));
        const bool initCustom = row.contains(QStringLiteral("useCustomMass"))
            ? row.value(QStringLiteral("useCustomMass")).toBool(false)
            : row.value(QStringLiteral("isCustomMassProps")).toBool(false);
        cmbMassOpt->setCurrentIndex(initCustom ? 1 : 0);
        foldMass->addRow(QStringLiteral("属性选项:"), cmbMassOpt);

        auto* cmPicker = new MxUi::MxPointPickerWidget(
            QStringLiteral("质心坐标 · mm"), QStringLiteral("模型拾取"), foldMass);
        cmPicker->setObjectName(QStringLiteral("mxBodyComPicker"));
        cmPicker->setApplyButtonVisible(false);
        const auto initialCom = bodyComponents(row.value(QStringLiteral("centerOfMass")));
        cmPicker->setPreciseCoordinate(initialCom[0], initialCom[1], initialCom[2]);
        foldMass->addRow(cmPicker);

        auto* leMass = new BodyCalcEdit(row.value(QStringLiteral("mass")).toDouble(1.0), QStringLiteral("kg"), true, foldMass);
        leMass->setObjectName(QStringLiteral("mxMotionBodyMass"));
        leMass->setToolTip(QStringLiteral("质量须大于零。可输入 225000 g，按 kg 保存。"));
        leMass->setMinimum(std::numeric_limits<double>::min());
        const QJsonArray initIner = row.value(QStringLiteral("inertia")).toArray();
        auto inerAt = [&](int idx, double fb) {
            return (idx < initIner.size()) ? initIner[idx].toDouble(fb) : fb;
        };
        auto* leIxx = new BodyCalcEdit(inerAt(0, 100.0), QStringLiteral("kg·mm²"), false, foldMass);
        auto* leIyy = new BodyCalcEdit(inerAt(1, 100.0), QStringLiteral("kg·mm²"), false, foldMass);
        auto* leIzz = new BodyCalcEdit(inerAt(2, 100.0), QStringLiteral("kg·mm²"), false, foldMass);
        auto* leIxy = new BodyCalcEdit(inerAt(3, 0.0),   QStringLiteral("kg·mm²"), false, foldMass);
        auto* leIxz = new BodyCalcEdit(inerAt(4, 0.0),   QStringLiteral("kg·mm²"), false, foldMass);
        auto* leIyz = new BodyCalcEdit(inerAt(5, 0.0),   QStringLiteral("kg·mm²"), false, foldMass);

        foldMass->addRow(QStringLiteral("质量:"),       leMass);
        foldMass->addRow(QStringLiteral("惯性矩 Ixx:"), leIxx);
        foldMass->addRow(QStringLiteral("Iyy:"),        leIyy);
        foldMass->addRow(QStringLiteral("Izz:"),        leIzz);
        foldMass->addRow(QStringLiteral("Ixy:"),        leIxy);
        foldMass->addRow(QStringLiteral("Ixz:"),        leIxz);
        foldMass->addRow(QStringLiteral("Iyz:"),        leIyz);
        panel->addSection(foldMass);

        // 3. 设置：不使用运动副而固定运动体 + 初速度 + 初角速度（勾选固定时不禁用初速度框，与原版一致）
        auto* foldSettings = new MechMainWindow::FoldSection(QStringLiteral("设置"), panel->bodyWidget());
        auto* chkIsFixed = new QCheckBox(QStringLiteral("不使用运动副而固定运动体"), foldSettings);
        chkIsFixed->setObjectName(QStringLiteral("mxMotionBodyFixedChk"));
        chkIsFixed->setChecked(row.value(QStringLiteral("isFixed")).toBool(false));
        foldSettings->addRow(chkIsFixed);

        const auto initVel = bodyComponents(row.value(QStringLiteral("initialVelocity")));
        const auto initOmg = bodyComponents(row.value(QStringLiteral("initialAngularVelocity")));
        auto* leVx = new BodyCalcEdit(initVel[0], QStringLiteral("mm/s"), false, foldSettings);
        auto* leVy = new BodyCalcEdit(initVel[1], QStringLiteral("mm/s"), false, foldSettings);
        auto* leVz = new BodyCalcEdit(initVel[2], QStringLiteral("mm/s"), false, foldSettings);
        auto* leWx = new BodyCalcEdit(initOmg[0], QStringLiteral("°/s"), false, foldSettings);
        auto* leWy = new BodyCalcEdit(initOmg[1], QStringLiteral("°/s"), false, foldSettings);
        auto* leWz = new BodyCalcEdit(initOmg[2], QStringLiteral("°/s"), false, foldSettings);

        foldSettings->addRow(QStringLiteral("初速度 X:"),   leVx);
        foldSettings->addRow(QStringLiteral("初速度 Y:"),   leVy);
        foldSettings->addRow(QStringLiteral("初速度 Z:"),   leVz);
        foldSettings->addRow(QStringLiteral("初角速度 X:"), leWx);
        foldSettings->addRow(QStringLiteral("初角速度 Y:"), leWy);
        foldSettings->addRow(QStringLiteral("初角速度 Z:"), leWz);
        panel->addSection(foldSettings);

        // 4. 刚柔耦合切换
        auto* foldRigidFlex = new MechMainWindow::FoldSection(QStringLiteral("刚柔耦合切换"), panel->bodyWidget());
        auto* lblCouplingStatus = new QLabel(foldRigidFlex);
        lblCouplingStatus->setObjectName(QStringLiteral("mxBodyCouplingStatusLbl"));
        lblCouplingStatus->setWordWrap(true);
        foldRigidFlex->addRow(QStringLiteral("耦合模式:"), lblCouplingStatus);

        auto* rfBtnWrap = new QWidget(foldRigidFlex);
        auto* rfBtnLay = new QHBoxLayout(rfBtnWrap);
        rfBtnLay->setContentsMargins(0, 0, 0, 0);
        rfBtnLay->setSpacing(4);
        auto* btnToggleRigidFlex = new QPushButton(QStringLiteral("切换为柔性体…"), rfBtnWrap);
        btnToggleRigidFlex->setObjectName(QStringLiteral("mxBodyToggleRigidFlexBtn"));
        btnToggleRigidFlex->setFixedHeight(25);
        btnToggleRigidFlex->setToolTip(QStringLiteral("为当前运动体配置自动柔性体，保留既有运动副、驱动和力元连接"));
        auto* btnEditBoundFlex = new QPushButton(QStringLiteral("柔性参数…"), rfBtnWrap);
        btnEditBoundFlex->setObjectName(QStringLiteral("mxBodyEditBoundFlexBtn"));
        btnEditBoundFlex->setFixedHeight(25);
        btnEditBoundFlex->setToolTip(QStringLiteral("打开当前构件已绑定的柔性体参数编辑面板"));
        rfBtnLay->addWidget(btnToggleRigidFlex, 1);
        rfBtnLay->addWidget(btnEditBoundFlex, 1);
        foldRigidFlex->addRow(rfBtnWrap);
        panel->addSection(foldRigidFlex);

        auto refreshMassPointOverlay = [this, cmPicker, partAssign] {
            partAssign->refreshSurfaceHighlights();
            setPanelTransientMarkers({MxRender::TransientPointMarker3D{
                cmPicker->coordinate(), QColor(255, 128, 0), 4.8f}});
        };

        connect(cmPicker, &MxUi::MxPointPickerWidget::pickerActivated, panel, [=] {
            partAssign->deactivatePickSession();
            refreshMassPointOverlay();
        });
        connect(partAssign, &MxUi::MxPartAssignmentWidget::pickSessionActivated, panel, [cmPicker] {
            cmPicker->deactivatePick();
        });

        auto syncMassEditableAndCompute = [=] {
            const bool isCustom = (cmbMassOpt->currentIndex() == 1);
            cmPicker->setWidgetEnabled(isCustom);
            for (auto* ed : {leMass, leIxx, leIyy, leIzz, leIxy, leIxz, leIyz})
                ed->setEnabled(isCustom);

            if (!isCustom)
            {
                double massKg = 0.0;
                QVector3D comMm(0, 0, 0);
                std::array<double, 6> iner{};
                if (computeAssignedPartsMassProps(partAssign->assignedNodeIds(), massKg, comMm, iner))
                {
                    auto cleanNoise = [](double v, double refScale) {
                        return (std::abs(v) < std::max(1.0e-9, refScale * 1.0e-10)) ? 0.0 : v;
                    };
                    const QVector3D cleanCom(
                        static_cast<float>(cleanNoise(comMm.x(), 1.0)),
                        static_cast<float>(cleanNoise(comMm.y(), 1.0)),
                        static_cast<float>(cleanNoise(comMm.z(), 1.0)));
                    const double traceScale = std::abs(iner[0]) + std::abs(iner[1]) + std::abs(iner[2]);

                    leMass->setProperty("mxMassFromParts", true);
                    cmPicker->setCoordinate(cleanCom, false);
                    leMass->setValue(massKg);
                    leIxx->setValue(iner[0]);
                    leIyy->setValue(iner[1]);
                    leIzz->setValue(iner[2]);
                    leIxy->setValue(cleanNoise(iner[3], traceScale));
                    leIxz->setValue(cleanNoise(iner[4], traceScale));
                    leIyz->setValue(cleanNoise(iner[5], traceScale));
                }
            }
            refreshMassPointOverlay();
        };

        auto findBoundFlex = [this, bodyId](int& outAutoFlexId, bool& outAutoEnabled, QString& outName, QString& outSubKind,
                                            int& outMnfId, bool& outMnfEnabled) {
            outAutoFlexId = -1;
            outMnfId = -1;
            outAutoEnabled = false;
            outMnfEnabled = false;
            outName.clear();
            outSubKind = QStringLiteral("常规模态");
            for (const auto& v : m_motionDoc.collection(QStringLiteral("autoFlexBodies")))
            {
                const QJsonObject o = v.toObject();
                if (o.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId)
                {
                    outAutoFlexId = o.value(QStringLiteral("id")).toInt(-1);
                    outAutoEnabled = o.value(QStringLiteral("enabled")).toBool(true);
                    outName = o.value(QStringLiteral("name")).toString();
                    if (o.value(QStringLiteral("analysisMode")).toString() == QLatin1String("ResidualVector"))
                        outSubKind = QStringLiteral("残余矢量模态");
                    break;
                }
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("importedMnfBodies")))
            {
                const QJsonObject o = v.toObject();
                if (o.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId)
                {
                    outMnfId = o.value(QStringLiteral("id")).toInt(-1);
                    outMnfEnabled = o.value(QStringLiteral("enabled")).toBool(true);
                    if (outName.isEmpty() || outMnfEnabled)
                    {
                        outName = o.value(QStringLiteral("name")).toString();
                        outSubKind = QStringLiteral("外部MNF");
                    }
                    break;
                }
            }
        };

        auto refreshCouplingUi = [=] {
            const bool fixedNow = chkIsFixed->isChecked();
            int afId = -1, mnfId = -1;
            bool afOn = false, mnfOn = false;
            QString flexName, subKind;
            findBoundFlex(afId, afOn, flexName, subKind, mnfId, mnfOn);
            const bool hasActiveFlex = (!fixedNow) && ((afId >= 0 && afOn) || (mnfId >= 0 && mnfOn));
            const bool hasAnyFlex = (afId >= 0 || mnfId >= 0);

            if (hasActiveFlex)
            {
                lblCouplingStatus->setText(QStringLiteral("柔性耦合中 · %1 · %2").arg(flexName, subKind));
                lblCouplingStatus->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::successHex()));
                btnToggleRigidFlex->setText(QStringLiteral("切换为刚体"));
                btnToggleRigidFlex->setToolTip(QStringLiteral("一键停用柔性耦合退回刚体计算，保留全部运动副、载荷及柔性体参数不丢失"));
                btnEditBoundFlex->setVisible(true);
            }
            else if (hasAnyFlex)
            {
                lblCouplingStatus->setText(QStringLiteral("刚体构件 · 已挂起柔体 %1").arg(flexName));
                lblCouplingStatus->setStyleSheet(QString());
                btnToggleRigidFlex->setText(QStringLiteral("切换为柔性体"));
                btnToggleRigidFlex->setToolTip(QStringLiteral("重新启用当前运动体已绑定的柔性体耦合参数"));
                btnEditBoundFlex->setVisible(true);
            }
            else
            {
                lblCouplingStatus->setText(QStringLiteral("刚体构件"));
                lblCouplingStatus->setStyleSheet(QString());
                btnToggleRigidFlex->setText(QStringLiteral("切换为柔性体…"));
                btnToggleRigidFlex->setToolTip(QStringLiteral("为当前运动体配置自动柔性体，保留既有运动副、驱动和力元连接"));
                btnEditBoundFlex->setVisible(false);
            }
            btnToggleRigidFlex->setEnabled(!fixedNow || hasActiveFlex);
        };

        // 视图中的坐标和编辑框保留的有效位不同，单独调整质量时只回写修改过的分量。
        const auto initialComDisplay = makeVec3Json(cmPicker->coordinate());
        const auto initialVelDisplay = makeVec3Json(leVx->value(), leVy->value(), leVz->value());
        const auto initialOmgDisplay = makeVec3Json(leWx->value(), leWy->value(), leWz->value());
        const double initialMassDisplay = leMass->value();
        const auto inertiaValues = [=] {
            return QJsonArray{leIxx->value(), leIyy->value(), leIzz->value(),
                              leIxy->value(), leIxz->value(), leIyz->value()};
        };
        const QJsonArray initialInerDisplay = inertiaValues();
        auto applyDraftToDocument = [=](MotionOcc::NativeMotionDocument& nextDoc, QString* outErr) -> bool {
            const bool isCustom = (cmbMassOpt->currentIndex() == 1);
            for (auto* ed : {leMass, leIxx, leIyy, leIzz, leIxy, leIxz, leIyz,
                             leVx, leVy, leVz, leWx, leWy, leWz}) {
                if (ed->isEnabled() && !ed->isValid()) {
                    if (outErr) *outErr = ed->toolTip().isEmpty() ? QStringLiteral("请检查数值和单位。") : ed->toolTip();
                    return false;
                }
            }
            double massVal = leMass->value();
            if (isCustom && massVal <= 0.0)
            {
                if (outErr) *outErr = QStringLiteral("用户自定义质量必须大于 0 kg。");
                return false;
            }
            if (!isCustom && massVal <= 0.0)
                massVal = 1.0;

            QJsonObject updated = nextDoc.entity(QStringLiteral("bodies"), bodyId);
            if (updated.isEmpty())
                updated = row;

            updated[QStringLiteral("id")] = bodyId;
            if (updated.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                updated[QStringLiteral("name")] = QStringLiteral("运动体_%1").arg(bodyId + 1);
            updated[QStringLiteral("isFixed")] = chkIsFixed->isChecked();
            updated[QStringLiteral("useCustomMass")] = isCustom;
            updated[QStringLiteral("isCustomMassProps")] = isCustom;
            const bool retainCustom = initCustom && isCustom && !leMass->property("mxMassFromParts").toBool();
            updated[QStringLiteral("mass")] = retainCustom && massVal == initialMassDisplay
                ? row.value(QStringLiteral("mass")).toDouble(massVal) : massVal;
            const auto vectorValue = [&](const QString& key, const QJsonObject& initial, QJsonObject edited) {
                const auto source = row.value(key);
                const auto components = source.toObject();
                const auto array = source.toArray();
                int idx = 0;
                for (const auto& axis : {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z")}) {
                    const auto prior = source.isArray() ? array.at(idx) : components.value(axis);
                    if (edited.value(axis) == initial.value(axis) && prior.isDouble())
                        edited[axis] = prior;
                    ++idx;
                }
                return edited;
            };
            const auto com = makeVec3Json(cmPicker->coordinate());
            updated[QStringLiteral("centerOfMass")] = retainCustom
                ? vectorValue(QStringLiteral("centerOfMass"), initialComDisplay, com) : com;
            auto inertia = inertiaValues();
            if (retainCustom) {
                for (int i = 0; i < inertia.size(); ++i)
                    if (inertia.at(i) == initialInerDisplay.at(i) && initIner.at(i).isDouble())
                        inertia[i] = initIner.at(i);
            }
            updated[QStringLiteral("inertia")] = inertia;
            if (!retainCustom)
                updated[QStringLiteral("inertiaConvention")] = QStringLiteral("tensor");
            updated[QStringLiteral("initialVelocity")] = vectorValue(QStringLiteral("initialVelocity"),
                initialVelDisplay, makeVec3Json(leVx->value(), leVy->value(), leVz->value()));
            updated[QStringLiteral("initialAngularVelocity")] = vectorValue(QStringLiteral("initialAngularVelocity"),
                initialOmgDisplay, makeVec3Json(leWx->value(), leWy->value(), leWz->value()));

            MxMotionCore::MxNextMotionBridge::upsertEntity(nextDoc, QStringLiteral("bodies"), updated);

            const std::vector<uint32_t> assigned = partAssign->assignedNodeIds();
            QVector<int> partVec;
            partVec.reserve(static_cast<int>(assigned.size()));
            for (uint32_t nid : assigned)
            {
                const int pid = static_cast<int>(nid);
                for (auto it = nextDoc.bodyPartBindings.begin(); it != nextDoc.bodyPartBindings.end(); ++it)
                {
                    if (it.key() != bodyId)
                        it.value().removeAll(pid);
                }
                if (!partVec.contains(pid))
                    partVec.push_back(pid);
            }
            nextDoc.bodyPartBindings[bodyId] = partVec;

            if (chkIsFixed->isChecked())
            {
                for (const QString& flexCol : {QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies")})
                {
                    for (const auto& fv : nextDoc.collection(flexCol))
                    {
                        QJsonObject fo = fv.toObject();
                        if (fo.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId &&
                            fo.value(QStringLiteral("enabled")).toBool(true))
                        {
                            fo[QStringLiteral("enabled")] = false;
                            MxMotionCore::MxNextMotionBridge::upsertEntity(nextDoc, flexCol, fo);
                        }
                    }
                }
            }
            return true;
        };

        auto commitBodyLive = [=] {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            if (applyDraftToDocument(next, nullptr))
                commitMotionDocument(std::move(next), QStringLiteral("更新运动体"));
            refreshMassPointOverlay();
        };

        connect(cmbMassOpt, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncMassEditableAndCompute();
            commitBodyLive();
        });
        connect(partAssign, &MxUi::MxPartAssignmentWidget::assignedPartsChanged, panel, [=] {
            syncMassEditableAndCompute();
            commitBodyLive();
        });
        connect(cmPicker, &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) {
            if (cmbMassOpt->currentIndex() == 1)
                commitBodyLive();
            else
                refreshMassPointOverlay();
        });
        for (auto* massEd : {leMass, leIxx, leIyy, leIzz, leIxy, leIxz, leIyz})
        {
            connect(massEd, &QLineEdit::editingFinished, panel, [=] {
                if (cmbMassOpt->currentIndex() == 1)
                    commitBodyLive();
            });
        }
        connect(chkIsFixed, &QCheckBox::toggled, panel, [=](bool) {
            refreshCouplingUi();
            commitBodyLive();
        });
        for (auto* velEd : {leVx, leVy, leVz, leWx, leWy, leWz})
            connect(velEd, &QLineEdit::editingFinished, panel, commitBodyLive);

        connect(btnToggleRigidFlex, &QPushButton::clicked, panel, [=] {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            QString err;
            if (!applyDraftToDocument(next, &err))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("参数校验"), err);
                return;
            }
            int afId = -1, mnfId = -1;
            bool afOn = false, mnfOn = false;
            QString flexName, subKind;
            findBoundFlex(afId, afOn, flexName, subKind, mnfId, mnfOn);

            if (afId >= 0)
            {
                const bool enableNow = !afOn;
                QJsonObject fo = next.entity(QStringLiteral("autoFlexBodies"), afId);
                fo[QStringLiteral("enabled")] = enableNow;
                MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("autoFlexBodies"), fo);
                if (enableNow)
                    enforceFlexBodyMutualExclusion(next, QStringLiteral("autoFlexBodies"), afId, bodyId);
                commitMotionDocument(std::move(next), enableNow ? QStringLiteral("启用柔性体耦合") : QStringLiteral("切换为刚体构件"));
                if (enableNow)
                    generateAndPreviewAutoFlexMesh(afId, false);
                refreshCouplingUi();
            }
            else if (mnfId >= 0)
            {
                const bool enableNow = !mnfOn;
                QJsonObject mo = next.entity(QStringLiteral("importedMnfBodies"), mnfId);
                mo[QStringLiteral("enabled")] = enableNow;
                MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("importedMnfBodies"), mo);
                if (enableNow)
                    enforceFlexBodyMutualExclusion(next, QStringLiteral("importedMnfBodies"), mnfId, bodyId);
                commitMotionDocument(std::move(next), enableNow ? QStringLiteral("启用 MNF 柔性耦合") : QStringLiteral("切换为刚体构件"));
                refreshCouplingUi();
            }
            else
            {
                const QJsonObject bodyEntity = next.entity(QStringLiteral("bodies"), bodyId);
                const QString bodyName = bodyEntity
                    .value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(bodyId + 1));
                const double recElem = recommendAutoFlexElementSize(bodyId);
                QJsonObject newFlex = buildDefaultEntityObject(QStringLiteral("autoFlexBodies"), QString());
                newFlex[QStringLiteral("name")] = QStringLiteral("%1_柔性体").arg(bodyName);
                newFlex[QStringLiteral("targetBodyId")] = bodyId;
                newFlex[QStringLiteral("elementSize")] = recElem;
                newFlex[QStringLiteral("meshSize")] = recElem;
                if (bodyEntity.value(QStringLiteral("material")).isObject())
                {
                    const QJsonObject bMat = bodyEntity.value(QStringLiteral("material")).toObject();
                    newFlex[QStringLiteral("material")] = bMat;
                    if (bodyEntity.contains(QStringLiteral("materialId")))
                        newFlex[QStringLiteral("materialId")] = bodyEntity.value(QStringLiteral("materialId"));
                    if (bMat.contains(QStringLiteral("youngModulus")))
                        newFlex[QStringLiteral("youngModulus")] = bMat.value(QStringLiteral("youngModulus"));
                    if (bMat.contains(QStringLiteral("poissonRatio")))
                        newFlex[QStringLiteral("poissonRatio")] = bMat.value(QStringLiteral("poissonRatio"));
                    if (bMat.contains(QStringLiteral("density")))
                        newFlex[QStringLiteral("density")] = bMat.value(QStringLiteral("density"));
                }
                const int createdFlexId = MxMotionCore::MxNextMotionBridge::upsertEntity(
                    next, QStringLiteral("autoFlexBodies"), newFlex);
                commitMotionDocument(std::move(next), QStringLiteral("切换构件为自动柔性体"));
                generateAndPreviewAutoFlexMesh(createdFlexId, false);
                if (m_ribbonHost)
                    m_ribbonHost->switchToPage(QStringLiteral("柔性体"));
                openAutoFlexEditorPanel(createdFlexId);
            }
        });

        connect(btnEditBoundFlex, &QPushButton::clicked, panel, [=] {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            if (applyDraftToDocument(next, nullptr))
                commitMotionDocument(std::move(next), QStringLiteral("保存运动体并编辑柔性参数"));

            int afId = -1, mnfId = -1;
            bool afOn = false, mnfOn = false;
            QString flexName, subKind;
            findBoundFlex(afId, afOn, flexName, subKind, mnfId, mnfOn);
            if (afId >= 0)
            {
                generateAndPreviewAutoFlexMesh(afId, false);
                if (m_ribbonHost)
                    m_ribbonHost->switchToPage(QStringLiteral("柔性体"));
                openAutoFlexEditorPanel(afId);
            }
            else if (mnfId >= 0)
            {
                openImportedMnfPanel(mnfId);
            }
        });

        panel->setTeardownCallback([this, partAssign] {
            partAssign->clearSurfaceHighlights();
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            m_activePanelPickReceiver = nullptr;
            syncViewportSymbolsAndPostFrame();
        });

        syncMassEditableAndCompute();
        refreshCouplingUi();
        partAssign->activatePickSession();
        refreshMassPointOverlay();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 2. 批量定义运动体面板（1:1 还原原版 mMotionBodyBatchPanel）
    //    1) 选择部件：视口实时点选 + 4 枚竖排按钮（全选/增加补全/减少/清空）+ 双色高亮 + 统计提示
    //    2) CAD 属性与材料继承：建体粒度、继承 CAD 材料、自动固定基座/机架、缺省材质与缺省密度联动
    //    底部按钮：确定 | 取消（列表为空点确定时自动收纳全部有效 CAD 零件）
    // =========================================================================
    void MxMotionWorkbench::openBodyBatchPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost || !m_host.assemblyDoc)
            return;

        panelHost->unEditInfoWindow();
        if (m_host.selectionState)
            m_host.selectionState->selectedHits.clear();
        m_activeEditCollection = QStringLiteral("bodies");
        m_activeEditEntityId = -1;
        m_activeTreeFolderKey.clear();
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("批量定义运动体"), false);
        panel->setObjectName(QStringLiteral("mMotionBodyBatchPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        auto* foldParts = new MechMainWindow::FoldSection(QStringLiteral("选择部件"), panel->bodyWidget());
        auto* partPicker = new MxUi::MxPartAssignmentWidget(m_host.assemblyDoc, m_host.selectionState, foldParts);
        auto* lblPartSummary = new QLabel(QStringLiteral("已选 0 个部件"), foldParts);
        lblPartSummary->setWordWrap(true);
        lblPartSummary->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));
        foldParts->addRow(partPicker);
        foldParts->addRow(lblPartSummary);
        panel->addSection(foldParts);

        auto* foldInherit = new MechMainWindow::FoldSection(QStringLiteral("CAD 属性与材料继承"), panel->bodyWidget());
        auto* cmbGranularity = new QComboBox(foldInherit);
        cmbGranularity->addItem(QStringLiteral("按零件独立建刚体"),   0);
        cmbGranularity->addItem(QStringLiteral("按子装配体合并建刚体"), 1);

        auto* chkInheritCadMat = new QCheckBox(QStringLiteral("自动继承 CAD 绑定材料与密度"), foldInherit);
        chkInheritCadMat->setChecked(true);

        auto* chkAutoFixBase = new QCheckBox(QStringLiteral("自动固定基座/机架/地面零件"), foldInherit);
        chkAutoFixBase->setChecked(false);

        auto* cmbFallbackMat = new QComboBox(foldInherit);
        for (const auto& mat : m_host.assemblyDoc->materials())
            cmbFallbackMat->addItem(mat.name, mat.densityKgPerMm3);
        if (cmbFallbackMat->count() == 0)
            cmbFallbackMat->addItem(QStringLiteral("结构钢"), 7.85e-6);
        cmbFallbackMat->addItem(QStringLiteral("自定义密度"), -1.0);

        auto* btnManageFallbackMat = new QToolButton(foldInherit);
        btnManageFallbackMat->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/BrowserTree/cailiao3x.png")));
        btnManageFallbackMat->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
        btnManageFallbackMat->setToolTip(QStringLiteral("打开材料管理面板创建或编辑工程材料"));
        connect(btnManageFallbackMat, &QToolButton::clicked, panel, [this] {
            openMaterialManagerFromWorkbench(0);
        });

        auto* fallbackMatRow = new QWidget(foldInherit);
        fallbackMatRow->setMinimumWidth(0);
        fallbackMatRow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* fallbackMatLay = new QHBoxLayout(fallbackMatRow);
        fallbackMatLay->setContentsMargins(0, 0, 0, 0);
        fallbackMatLay->setSpacing(MxFunctions::UiMetrics::baseG());
        fallbackMatLay->addWidget(cmbFallbackMat, 1);
        fallbackMatLay->addWidget(btnManageFallbackMat, 0);

        const double initFallbackRho = (cmbFallbackMat->count() > 1)
            ? cmbFallbackMat->itemData(0).toDouble()
            : 7.85e-6;
        auto* leFallbackRho = makeCalcEdit(initFallbackRho, QStringLiteral("kg/mm³"), true, foldInherit);

        foldInherit->addRow(QStringLiteral("建体粒度:"), cmbGranularity);
        foldInherit->addRow(chkInheritCadMat);
        foldInherit->addRow(chkAutoFixBase);
        foldInherit->addRow(QStringLiteral("缺省材质:"), fallbackMatRow);
        foldInherit->addRow(QStringLiteral("缺省密度:"), leFallbackRho);
        panel->addSection(foldInherit);

        auto refreshSummary = [=] {
            const auto ids = partPicker->assignedNodeIds();
            if (ids.empty())
            {
                lblPartSummary->setText(QStringLiteral("已选 0 个部件"));
                return;
            }
            std::set<uint32_t> parentGroups;
            for (uint32_t nid : ids)
            {
                if (const auto* nd = m_host.assemblyDoc->node(nid))
                    parentGroups.insert(nd->parentNodeId);
            }
            lblPartSummary->setText(QStringLiteral("已选 %1 件 | 子装配 %2 组 | 材质: %3")
                .arg(ids.size())
                .arg(parentGroups.size())
                .arg(cmbFallbackMat->currentText()));
        };

        connect(partPicker, &MxUi::MxPartAssignmentWidget::assignedPartsChanged, panel, refreshSummary);
        connect(cmbFallbackMat, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            const double rho = cmbFallbackMat->currentData().toDouble();
            if (rho > 0.0)
            {
                QSignalBlocker b(leFallbackRho);
                leFallbackRho->setValue(rho);
            }
            refreshSummary();
        });
        connect(leFallbackRho, &QLineEdit::editingFinished, panel, [=] {
            const double v = leFallbackRho->value();
            const int customIdx = std::max(0, cmbFallbackMat->count() - 1);
            int matchedIdx = customIdx;
            for (int i = 0; i < customIdx; ++i)
            {
                if (std::abs(cmbFallbackMat->itemData(i).toDouble() - v) < 1.0e-9)
                {
                    matchedIdx = i;
                    break;
                }
            }
            QSignalBlocker b(cmbFallbackMat);
            cmbFallbackMat->setCurrentIndex(matchedIdx);
            refreshSummary();
        });

        auto isBaseFrameName = [](const QString& name) -> bool {
            static const QRegularExpression kBaseRe(
                QStringLiteral("(底座|基座|机架|下箱体|固定座|地面|跑道|大地|ground|base_frame|base|floor)"),
                QRegularExpression::CaseInsensitiveOption);
            return kBaseRe.match(name).hasMatch();
        };

        auto executeBatchCreate = [=]() -> bool {
            std::vector<uint32_t> pickedLeaves = partPicker->assignedNodeIds();
            if (pickedLeaves.empty())
            {
                for (const auto& nd : m_host.assemblyDoc->nodes())
                {
                    if (!nd.isSubAssembly && nd.protoId > 0)
                        pickedLeaves.push_back(nd.nodeId);
                }
            }
            if (pickedLeaves.empty())
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow, QStringLiteral("批量定义运动体"), QStringLiteral("当前场景没有有效几何部件。"));
                return false;
            }

            const bool groupBySubAsm = (cmbGranularity->currentData().toInt() == 1);
            const double fallbackRho = std::max(1.0e-12, leFallbackRho->value());
            const double rhoOverride = chkInheritCadMat->isChecked() ? 0.0 : fallbackRho;

            struct GroupBucket
            {
                QString title;
                std::vector<uint32_t> leafIds;
            };
            std::vector<GroupBucket> buckets;

            if (groupBySubAsm)
            {
                const uint32_t rootId = m_host.assemblyDoc->rootNodeId();
                std::map<uint32_t, std::vector<uint32_t>> byTopGroup;
                for (uint32_t lid : pickedLeaves)
                {
                    uint32_t cur = lid;
                    uint32_t topAncestor = lid;
                    while (const auto* nd = m_host.assemblyDoc->node(cur))
                    {
                        if (nd->parentNodeId == 0 || nd->parentNodeId == rootId)
                        {
                            topAncestor = cur;
                            break;
                        }
                        cur = nd->parentNodeId;
                    }
                    byTopGroup[topAncestor].push_back(lid);
                }
                for (auto& kv : byTopGroup)
                {
                    const auto* gnd = m_host.assemblyDoc->node(kv.first);
                    QString nm = cleanCadEntityName(gnd ? gnd->name : QString());
                    buckets.push_back({nm, std::move(kv.second)});
                }
            }
            else
            {
                for (uint32_t lid : pickedLeaves)
                {
                    const auto* nd = m_host.assemblyDoc->node(lid);
                    if (!nd) continue;
                    buckets.push_back({cleanCadEntityName(nd->name), {lid}});
                }
            }

            MotionOcc::NativeMotionDocument next = m_motionDoc;
            QSet<QString> existingNames;
            for (const auto& v : next.collection(QStringLiteral("bodies")))
                existingNames.insert(v.toObject().value(QStringLiteral("name")).toString());

            int createdCount = 0;
            for (const auto& bk : buckets)
            {
                if (bk.leafIds.empty())
                    continue;
                const int newId = MxMotionCore::MxNextMotionBridge::allocateEntityId(next, QStringLiteral("bodies"));
                QString baseName = bk.title.isEmpty() ? QStringLiteral("运动体_%1").arg(newId + 1) : bk.title;
                QString finalName = baseName;
                int suffix = 2;
                while (existingNames.contains(finalName))
                    finalName = QStringLiteral("%1_%2").arg(baseName).arg(suffix++);
                existingNames.insert(finalName);

                double massKg = 1.0;
                QVector3D comMm(0, 0, 0);
                std::array<double, 6> iner{100.0, 100.0, 100.0, 0.0, 0.0, 0.0};
                if (!computeAssignedPartsMassProps(bk.leafIds, massKg, comMm, iner, rhoOverride) || massKg <= 0.0)
                    computeAssignedPartsMassProps(bk.leafIds, massKg, comMm, iner, fallbackRho);

                const bool makeFixed = chkAutoFixBase->isChecked() && isBaseFrameName(finalName);
                QJsonArray ia;
                for (double v : iner) ia.append(v);
                QJsonObject row{
                    {QStringLiteral("id"), newId},
                    {QStringLiteral("name"), finalName},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("isFixed"), makeFixed},
                    {QStringLiteral("useCustomMass"), false},
                    {QStringLiteral("isCustomMassProps"), false},
                    {QStringLiteral("mass"), std::max(1.0e-6, massKg)},
                    {QStringLiteral("centerOfMass"), makeVec3Json(comMm)},
                    {QStringLiteral("inertia"), ia},
                    {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")},
                    {QStringLiteral("initialVelocity"), makeVec3Json(0, 0, 0)},
                    {QStringLiteral("initialAngularVelocity"), makeVec3Json(0, 0, 0)}
                };
                MotionOcc::completeNativeTypedRecord(row, QStringLiteral("bodies"), next);
                MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("bodies"), row);

                QVector<int> partIds;
                for (uint32_t lid : bk.leafIds)
                {
                    for (auto it = next.bodyPartBindings.begin(); it != next.bodyPartBindings.end(); ++it)
                        it.value().removeAll(static_cast<int>(lid));
                    partIds.push_back(static_cast<int>(lid));
                }
                next.bodyPartBindings[newId] = partIds;
                ++createdCount;
            }

            if (createdCount <= 0)
                return false;
            commitMotionDocument(std::move(next), QStringLiteral("批量创建 %1 个运动体").arg(createdCount));
            logMessage(QStringLiteral("[批量建体] 已成功创建 %1 个运动体").arg(createdCount));
            return true;
        };

        auto* actionRow = new QWidget(panel->bodyWidget());
        auto* actionLay = new QHBoxLayout(actionRow);
        actionLay->setContentsMargins(2, 6, 2, 2);
        actionLay->setSpacing(6);
        actionLay->addStretch(1);
        auto* btnOk     = new QPushButton(QStringLiteral("确定"), actionRow);
        btnOk->setObjectName(QStringLiteral("mxBodyBatchCreateBtn"));
        btnOk->setToolTip(QStringLiteral("按当前已选部件与密度规则批量生成运动体"));
        auto* btnCancel = new QPushButton(QStringLiteral("取消"), actionRow);
        btnCancel->setObjectName(QStringLiteral("mxBodyBatchCloseBtn"));
        btnCancel->setToolTip(QStringLiteral("取消批量创建并关闭面板"));
        btnOk->setFixedSize(64, 26);
        btnCancel->setFixedSize(64, 26);
        btnOk->setStyleSheet(QStringLiteral(
            "QPushButton { background-color:%1; color:#FFFFFF; border:1px solid %1; font-weight:600; }")
            .arg(MxFunctions::UiPalette::primaryHex()));
        actionLay->addWidget(btnOk);
        actionLay->addWidget(btnCancel);
        panel->bodyLayout()->insertWidget(std::max(0, panel->bodyLayout()->count() - 1), actionRow);

        connect(btnOk, &QPushButton::clicked, panel, [=] {
            if (executeBatchCreate())
            {
                if (auto* ph = MechCommon::panelHostRef())
                    ph->unEditInfoWindow();
            }
        });
        connect(btnCancel, &QPushButton::clicked, panel, [] {
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        });

        panel->setTeardownCallback([this, partPicker] {
            partPicker->clearSurfaceHighlights();
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });

        partPicker->activatePickSession();
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 3. 参考标记点面板（1:1 还原原版 mMotionMarkerPanel）
    //    分组 1：附着运动体（大地 / 运动体）
    //    分组 2：局部坐标（位置 mPointPickerWidget）
    //    三维高亮：附着体红色 PartAABB + 橙色标记点圆点
    // =========================================================================
    void MxMotionWorkbench::openMarkerEditorPanel(int markerId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("markers"), markerId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("markers");
        m_activeEditEntityId = markerId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("markers"), m_motionDoc);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑标记点"), false);
        panel->setObjectName(QStringLiteral("mMotionMarkerPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        auto* foldAttach = new MechMainWindow::FoldSection(QStringLiteral("附着运动体"), panel->bodyWidget());
        auto* cmbBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("大地"),
            row.value(QStringLiteral("bodyId")).toInt(-1), false, foldAttach);
        foldAttach->addRow(QStringLiteral("附着运动体:"), cmbBody);
        panel->addSection(foldAttach);

        auto* foldCoord = new MechMainWindow::FoldSection(QStringLiteral("初始装配坐标 · 随体运动"), panel->bodyWidget());
        auto* ptPos = new MxUi::MxPointPickerWidget(QStringLiteral("位置"), QStringLiteral("模型拾取"), foldCoord);
        ptPos->setApplyButtonVisible(false);
        ptPos->setCoordinate(readVec3Json(row.value(QStringLiteral("localPosition"))));
        foldCoord->addRow(ptPos);
        panel->addSection(foldCoord);

        auto refreshMarker3DHighlight = [=] {
            const int bid = comboInt(cmbBody, -1);
            highlightDualBodiesInViewport(bid, -1);
            const QVector3D worldPt = ptPos->coordinate();
            setPanelTransientMarkers({MxRender::TransientPointMarker3D{worldPt, QColor(255, 128, 0), 4.8f}});
        };

        auto commitMarkerLive = [=] {
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("markers"), markerId);
            if (updated.isEmpty()) updated = row;
            if (updated.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                updated[QStringLiteral("name")] = QStringLiteral("标记点_%1").arg(markerId + 1);
            updated[QStringLiteral("bodyId")] = comboInt(cmbBody, -1);
            updated[QStringLiteral("localPosition")] = makeVec3Json(ptPos->coordinate());
            rememberPickedPoint(updated,"localPosition",m_host.assemblyDoc,m_motionDoc,ptPos);
            upsertMotionEntityLive(QStringLiteral("markers"), updated);
            refreshMarker3DHighlight();
        };

        connect(cmbBody, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitMarkerLive(); });
        connect(ptPos, &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitMarkerLive(); });
        connect(ptPos, &MxUi::MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& hit, const QVector3D& worldPicked) {
            int resolvedBid = comboInt(cmbBody, -1);
            if (m_host.assemblyDoc)
            {
                const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(*m_host.assemblyDoc, m_motionDoc, hit);
                if (seed.valid && seed.bodyId >= 0)
                {
                    resolvedBid = seed.bodyId;
                    cmbBody->setBodyId(resolvedBid, false);
                }
            }
            if (resolvedBid >= 0)
            {
                const QVector3D com = readVec3Json(m_motionDoc.entity(QStringLiteral("bodies"), resolvedBid).value(QStringLiteral("centerOfMass")));
                ptPos->setCoordinate(worldPicked - com, false);
            }
            commitMarkerLive();
        });

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            m_activePanelPickReceiver = nullptr;
        });

        refreshMarker3DHighlight();
        ptPos->activatePick();
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }
} // namespace MxMotionUi
