#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MxMotionCadPicking.h"
#include "MotionCore/MxMeasurementSurface.h"
#include "NativeMeasurementReplay.h"
#include "NativePhysicalInput.h"
#include "NativeAerodynamics.h"
#include "NativeAeroPolar.h"
#include "Engine/NativeMotionCables.h"
#include "Engine/NativeFlexSettings.h"
#include "MxMotionFlexInterfaceDialog.h"
#include "Engine/NativeFlexInterfaces.h"
#include "Engine/NativeFlexExchange.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "Engine/NativeMotionSolver.h"
#include "NativeMnfPreview.h"
#include "mFramelessDialog.h"

#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace MxMotionUi
{
    using namespace Detail;

    namespace
    {
        QString springDirIndexToJson(int idx)
        {
            if (idx == 1) return QStringLiteral("PositiveOnly");
            if (idx == 2) return QStringLiteral("NegativeOnly");
            return QStringLiteral("Bidirectional");
        }

        int springDirJsonToIndex(const QString& mode)
        {
            if (mode == QLatin1String("PositiveOnly")) return 1;
            if (mode == QLatin1String("NegativeOnly")) return 2;
            return 0;
        }

        bool jointMatchesSpringType(const QString& jointType, const QString& springType)
        {
            if (springType == QLatin1String("Translational"))
            {
                return jointType == QLatin1String("Translational") ||
                       jointType == QLatin1String("Cylindrical") ||
                       jointType == QLatin1String("Screw") ||
                       jointType == QLatin1String("Planar");
            }
            if (springType == QLatin1String("Torsional"))
            {
                return jointType == QLatin1String("Revolute") ||
                       jointType == QLatin1String("Cylindrical") ||
                       jointType == QLatin1String("Screw") ||
                       jointType == QLatin1String("Planar") ||
                       jointType == QLatin1String("Universal") ||
                       jointType == QLatin1String("Hooke") ||
                       jointType == QLatin1String("ConstantVelocity") ||
                       jointType == QLatin1String("Spherical");
            }
            return true;
        }

        void populateFilteredSpringJointCombo(QComboBox* cmb,
                                              const MotionOcc::NativeMotionDocument& doc,
                                              const QString& springType,
                                              int selectedId)
        {
            if (!cmb)
                return;
            cmb->clear();
            cmb->addItem(QStringLiteral("未选择"), -1);
            for (const auto& v : doc.collection(QStringLiteral("joints")))
            {
                const QJsonObject o = v.toObject();
                const int jid = o.value(QStringLiteral("id")).toInt(-1);
                const QString jt = o.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute"));
                if (!jointMatchesSpringType(jt, springType))
                    continue;
                const QString name = o.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid + 1));
                cmb->addItem(name, jid);
            }
            const int idx = cmb->findData(selectedId);
            if (idx >= 0)
                cmb->setCurrentIndex(idx);
            else if (cmb->count() > 1)
                cmb->setCurrentIndex(1);
            else
                cmb->setCurrentIndex(0);
        }

        QJsonArray makeJsonArray3(double x, double y, double z)
        {
            return QJsonArray{x, y, z};
        }

        QJsonArray makeJsonArray6(const MxFunctions::mCalcLineEdit* const arr[6])
        {
            QJsonArray out;
            for (int i = 0; i < 6; ++i)
                out.append(arr[i] ? arr[i]->value() : 0.0);
            return out;
        }
    } // namespace

    // =========================================================================
    // 1. 弹簧阻尼器面板（1:1 还原 mMotionSpringPanel：拉压弹簧 / 扭转弹簧 / 体点弹簧）
    // =========================================================================
    void MxMotionWorkbench::openSpringEditorPanel(int springId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("springs"), springId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("springs");
        m_activeEditEntityId = springId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("springs"), m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑弹簧阻尼器"), false);
        panel->setObjectName(QStringLiteral("mMotionSpringPanel"));
        panel->setCommitBarVisible(false);

        // 1. 基本属性
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基本属性"), panel->bodyWidget());
        auto* cmbType = new QComboBox(foldBasic);
        cmbType->addItem(iconRes("Motion/conn_spring_axial.svg"),   QStringLiteral("拉压弹簧"), QStringLiteral("Translational"));
        cmbType->addItem(iconRes("Motion/conn_spring_torsion.svg"), QStringLiteral("扭转弹簧"), QStringLiteral("Torsional"));
        cmbType->addItem(iconRes("Motion/conn_spring_point.svg"),   QStringLiteral("体点弹簧"), QStringLiteral("BodyPoint"));
        MxMotionExt::makeComboCompactShrinkable(cmbType, 4);
        const QString initSt = row.value(QStringLiteral("springType")).toString(QStringLiteral("BodyPoint"));
        const int stIdx = cmbType->findData(initSt);
        if (stIdx >= 0) cmbType->setCurrentIndex(stIdx);

        auto* cmbJoint = new QComboBox(foldBasic);
        MxMotionExt::makeComboCompactShrinkable(cmbJoint, 4);
        populateFilteredSpringJointCombo(cmbJoint, m_motionDoc, initSt, row.value(QStringLiteral("jointId")).toInt(-1));
        if (initSt != QLatin1String("BodyPoint"))
        {
            const int resolvedJid = comboInt(cmbJoint, -1);
            if (resolvedJid >= 0 && resolvedJid != row.value(QStringLiteral("jointId")).toInt(-1))
            {
                row[QStringLiteral("jointId")] = resolvedJid;
                MxMotionCore::MxNextMotionBridge::upsertEntity(m_motionDoc, QStringLiteral("springs"), row);
                syncViewportSymbolsAndPostFrame();
            }
        }

        foldBasic->addRow(QStringLiteral("弹簧类型:"), cmbType);
        foldBasic->addRow(QStringLiteral("关联运动副:"), cmbJoint);
        panel->addSection(foldBasic);

        // 2. 动作（体点弹簧端点 I）
        auto* foldAction = new MechMainWindow::FoldSection(QStringLiteral("动作"), panel->bodyWidget());
        auto* cmbBodyI = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("未选择"),
            row.value(QStringLiteral("bodyIId")).toInt(0), false, foldAction);
        auto* ptI = new MxUi::MxPointPickerWidget(QStringLiteral("点坐标"), QStringLiteral("模型拾取"), foldAction);
        ptI->setCoordinate(readVec3Json(row.value(QStringLiteral("localI"))));
        foldAction->addRow(QStringLiteral("运动体:"), cmbBodyI);
        foldAction->addRow(ptI);
        panel->addSection(foldAction);

        // 3. 基本（体点弹簧端点 J）
        auto* foldBase = new MechMainWindow::FoldSection(QStringLiteral("基本"), panel->bodyWidget());
        auto* cmbBodyJ = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"),
            row.value(QStringLiteral("bodyJId")).toInt(-1), false, foldBase);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbBodyI, cmbBodyJ);
        auto* ptJ = new MxUi::MxPointPickerWidget(QStringLiteral("点坐标"), QStringLiteral("模型拾取"), foldBase);
        ptJ->setCoordinate(readVec3Json(row.value(QStringLiteral("localJ")), QVector3D(0, 0, -40)));
        foldBase->addRow(QStringLiteral("运动体:"), cmbBodyJ);
        foldBase->addRow(ptJ);
        panel->addSection(foldBase);

        // 4. 弹簧参数
        auto* foldSpring = new MechMainWindow::FoldSection(QStringLiteral("弹簧参数"), panel->bodyWidget());
        auto* leK = makeCalcEdit(row.value(QStringLiteral("stiffness")).toDouble(25.0), QStringLiteral("N/mm"), true, foldSpring);
        const double initDist = static_cast<double>((ptI->coordinate() - ptJ->coordinate()).length());
        auto* leFreeVal = makeCalcEdit(row.value(QStringLiteral("freeValue")).toDouble(initDist > 1e-6 ? initDist : 40.0),
                                       QStringLiteral("mm"), true, foldSpring);
        auto* leInstallVal = makeCalcEdit(row.value(QStringLiteral("installValue")).toDouble(initDist > 1e-6 ? initDist : 40.0),
                                          QStringLiteral("mm"), true, foldSpring);
        auto* lePreload = makeCalcEdit(row.value(QStringLiteral("preload")).toDouble(0.0), QStringLiteral("N"), false, foldSpring);
        auto* cmbSpringDir = new QComboBox(foldSpring);
        cmbSpringDir->addItems({QStringLiteral("双向"), QStringLiteral("仅正方向"), QStringLiteral("仅反方向")});
        cmbSpringDir->setCurrentIndex(springDirJsonToIndex(
            row.value(QStringLiteral("springDirectionMode")).toString(QStringLiteral("Bidirectional"))));
        MxMotionExt::makeComboCompactShrinkable(cmbSpringDir, 4);

        auto* lblFreeVal = new QLabel(QStringLiteral("自由长度:"), foldSpring);
        auto* lblInstallVal = new QLabel(QStringLiteral("安装长度:"), foldSpring);
        auto* lblPreload = new QLabel(QStringLiteral("预紧力:"), foldSpring);

        foldSpring->addRow(QStringLiteral("刚度:"), leK);
        foldSpring->addRow(lblFreeVal, leFreeVal);
        foldSpring->addRow(lblInstallVal, leInstallVal);
        foldSpring->addRow(lblPreload, lePreload);
        foldSpring->addRow(QStringLiteral("方向:"), cmbSpringDir);
        panel->addSection(foldSpring);

        // 5. 阻尼参数
        auto* foldDamping = new MechMainWindow::FoldSection(QStringLiteral("阻尼参数"), panel->bodyWidget());
        const double rawC = row.value(QStringLiteral("damping")).toDouble(0.35);
        const bool initDampOn = row.contains(QStringLiteral("dampingEnabled"))
            ? row.value(QStringLiteral("dampingEnabled")).toBool(rawC > 0.0)
            : (rawC > 0.0);
        auto* chkEnableDamp = new QCheckBox(QStringLiteral("启用阻尼"), foldDamping);
        chkEnableDamp->setChecked(initDampOn);
        auto* leC = makeCalcEdit(initDampOn ? rawC : 0.0, QStringLiteral("N·s/mm"), true, foldDamping);
        auto* cmbDampDir = new QComboBox(foldDamping);
        cmbDampDir->addItems({QStringLiteral("双向"), QStringLiteral("仅正方向"), QStringLiteral("仅反方向")});
        cmbDampDir->setCurrentIndex(springDirJsonToIndex(
            row.value(QStringLiteral("dampingDirectionMode")).toString(QStringLiteral("Bidirectional"))));
        MxMotionExt::makeComboCompactShrinkable(cmbDampDir, 4);
        leC->setEnabled(initDampOn);
        cmbDampDir->setEnabled(initDampOn);

        foldDamping->addRow(chkEnableDamp);
        foldDamping->addRow(QStringLiteral("阻尼系数:"), leC);
        foldDamping->addRow(QStringLiteral("方向:"), cmbDampDir);
        panel->addSection(foldDamping);

        // 6. 速度相关刚度与阻尼曲线
        auto* foldVelCurve = new MechMainWindow::FoldSection(QStringLiteral("速度相关刚度与阻尼曲线"), panel->bodyWidget());
        const QJsonObject rawVelObj = row.value(QStringLiteral("velocityCurve")).isObject()
            ? row.value(QStringLiteral("velocityCurve")).toObject()
            : row.value(QStringLiteral("velocityCurveLaw")).toObject();
        const auto initVelLaw = MxMotionExt::SpringVelocityCurveLaw::fromJson(rawVelObj);

        auto* chkVelLaw = new QCheckBox(QStringLiteral("启用速度关系曲线"), foldVelCurve);
        chkVelLaw->setObjectName(QStringLiteral("mxSpringVelLawChk"));
        chkVelLaw->setChecked(initVelLaw.enabled);
        foldVelCurve->addRow(chkVelLaw);

        auto* velBody = new QWidget(foldVelCurve);
        auto* velLay = new QVBoxLayout(velBody);
        velLay->setContentsMargins(0, 2, 0, 2);
        velLay->setSpacing(6);

        auto* chkUnilateral = new QCheckBox(QStringLiteral("单向受压缓冲支承"), velBody);
        chkUnilateral->setChecked(initVelLaw.unilateralCompressionOnly);
        velLay->addWidget(chkUnilateral);

        auto* velStiffEditor = new MxMotionExt::VelocityCurveMiniEditorWidget(
            QStringLiteral("速度—刚度特性"),
            QStringLiteral("速度 / mm/s"),
            QStringLiteral("刚度 / N/mm"),
            MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::SpringStiffness,
            velBody);
        velStiffEditor->setCurve(initVelLaw.stiffnessCurve);
        velLay->addWidget(velStiffEditor);

        auto* dampAxisRow = new QHBoxLayout();
        dampAxisRow->setContentsMargins(0, 2, 0, 0);
        dampAxisRow->setSpacing(4);
        auto* lblDampAxis = new QLabel(QStringLiteral("阻尼纵轴:"), velBody);
        auto* cmbDampCurveOut = new QComboBox(velBody);
        cmbDampCurveOut->addItem(QStringLiteral("阻尼系数"), false);
        cmbDampCurveOut->addItem(QStringLiteral("阻尼力"), true);
        cmbDampCurveOut->setCurrentIndex(initVelLaw.dampingCurveIsForce ? 1 : 0);
        MxMotionExt::makeComboCompactShrinkable(cmbDampCurveOut, 4);
        dampAxisRow->addWidget(lblDampAxis, 0);
        dampAxisRow->addWidget(cmbDampCurveOut, 1);
        velLay->addLayout(dampAxisRow);

        auto* velDampEditor = new MxMotionExt::VelocityCurveMiniEditorWidget(
            initVelLaw.dampingCurveIsForce ? QStringLiteral("速度—阻尼力特性") : QStringLiteral("速度—阻尼特性"),
            QStringLiteral("速度 / mm/s"),
            initVelLaw.dampingCurveIsForce ? QStringLiteral("阻尼力 / N") : QStringLiteral("阻尼 / N·s/mm"),
            initVelLaw.dampingCurveIsForce
                ? MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::SpringDampingForce
                : MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::SpringDampingCoeff,
            velBody);
        velDampEditor->setCurve(initVelLaw.dampingCurve);
        velLay->addWidget(velDampEditor);

        velBody->setVisible(initVelLaw.enabled);
        foldVelCurve->addRow(velBody);
        panel->addSection(foldVelCurve);

        // 7. 高级（力函数 / 阻尼函数）
        auto* foldAdv = new MechMainWindow::FoldSection(QStringLiteral("高级"), panel->bodyWidget());
        const QString initForceFn = row.value(QStringLiteral("forceFunction")).toString().trimmed();
        const QString initDampFn  = row.value(QStringLiteral("dampingFunction")).toString().trimmed();
        auto* chkUseForceFn = new QCheckBox(QStringLiteral("使用力函数"), foldAdv);
        chkUseForceFn->setChecked(!initForceFn.isEmpty());
        auto* forceFnBuilder = new MxUi::MxExprBuilderWidget(initForceFn, foldAdv, QStringLiteral("N"), true);
        attachModelFunctionEditor(forceFnBuilder, true);
        forceFnBuilder->setEnabled(chkUseForceFn->isChecked());

        auto* chkUseDampFn = new QCheckBox(QStringLiteral("使用阻尼函数"), foldAdv);
        chkUseDampFn->setChecked(!initDampFn.isEmpty());
        auto* dampFnBuilder = new MxUi::MxExprBuilderWidget(initDampFn, foldAdv, QStringLiteral("N"), true);
        attachModelFunctionEditor(dampFnBuilder, true);
        dampFnBuilder->setEnabled(chkUseDampFn->isChecked());

        foldAdv->addRow(chkUseForceFn);
        foldAdv->addRow(forceFnBuilder);
        foldAdv->addRow(chkUseDampFn);
        foldAdv->addRow(dampFnBuilder);
        panel->addSection(foldAdv);

        // 8. 非线性刚度查表
        const bool initTblOn = row.value(QStringLiteral("useStiffnessTable")).toBool(
            row.value(QStringLiteral("hasTable")).toBool(false));
        auto* foldTable = new MechMainWindow::FoldSection(
            QStringLiteral("非线性刚度查表"), panel->bodyWidget(), QColor(), initTblOn);
        auto* chkUseTable = new QCheckBox(QStringLiteral("启用非线性变形-恢复力查表曲线"), foldTable);
        chkUseTable->setObjectName(QStringLiteral("mxSpringUseTableChk"));
        chkUseTable->setChecked(initTblOn);
        auto* tblStiff = new MxTwoColumnCurveWidget(
            QStringLiteral("变形量 · mm / °"), QStringLiteral("恢复力 · N / N·mm"), foldTable);
        tblStiff->setObjectName(QStringLiteral("mxSpringTableWidget"));
        tblStiff->setFromJsonArrays(row.value(QStringLiteral("tableX")).toArray(),
                                    row.value(QStringLiteral("tableY")).toArray(),
                                    {-20.0, 0.0, 20.0}, {-500.0, 0.0, 500.0});
        tblStiff->setVisible(initTblOn);
        foldTable->addRow(chkUseTable);
        foldTable->addRow(tblStiff);
        panel->addSection(foldTable);

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto syncSpringViewportHighlights = [=] {
            const QString st = cmbType->currentData().toString();
            if (st == QLatin1String("BodyPoint"))
            {
                const int bI = comboInt(cmbBodyI, -1);
                const int bJ = comboInt(cmbBodyJ, -1);
                highlightDualBodiesInViewport(bI, bJ);
                // 1:1 原版 mMotionSpringPanel ("springActionPoint" 255,128,0 + "springBasePoint" 255,0,255)：两端连接点始终清晰呈现，切换激活端点即切拾取亮蓝态
                std::vector<MxRender::TransientPointMarker3D> pts{
                    {ptI->coordinate(), QColor(255, 128, 0), 5.0f},
                    {ptJ->coordinate(), QColor(255, 0, 255), 5.0f}
                };
                setPanelTransientMarkers(pts, {});
            }
            else
            {
                const int jid = comboInt(cmbJoint, -1);
                const QJsonObject jObj = m_motionDoc.entity(QStringLiteral("joints"), jid);
                if (!jObj.isEmpty())
                {
                    highlightDualBodiesInViewport(jObj.value(QStringLiteral("actionBodyId")).toInt(-1),
                                                  jObj.value(QStringLiteral("baseBodyId")).toInt(-1));
                    setPanelTransientMarkers({}, {});
                }
                else
                {
                    highlightDualBodiesInViewport(-1, -1);
                    setPanelTransientMarkers({}, {});
                }
            }
        };

        auto syncSpringTypeUi = [=] {
            const QString st = cmbType->currentData().toString();
            const bool isPoint = (st == QLatin1String("BodyPoint"));
            const bool isTorsion = (st == QLatin1String("Torsional"));

            foldBasic->setRowVisible(cmbJoint, !isPoint);
            foldBasic->refreshLayout();
            foldAction->setVisible(isPoint);
            foldBase->setVisible(isPoint);

            lblFreeVal->setText(isTorsion ? QStringLiteral("自由角度:") : QStringLiteral("自由长度:"));
            lblInstallVal->setText(isTorsion ? QStringLiteral("安装角度:") : QStringLiteral("安装长度:"));
            lblPreload->setText(isTorsion ? QStringLiteral("预紧力矩:") : QStringLiteral("预紧力:"));

            const QString fUnit = isTorsion ? QStringLiteral("N·mm") : QStringLiteral("N");
            const QString lUnit = isTorsion ? QStringLiteral("°") : QStringLiteral("mm");
            const QString kUnit = isTorsion ? QStringLiteral("N·mm/°") : QStringLiteral("N/mm");
            const QString cUnit = isTorsion ? QStringLiteral("N·mm·s/°") : QStringLiteral("N·s/mm");
            const QString vAxis = isTorsion ? QStringLiteral("角速度 / °/s") : QStringLiteral("速度 / mm/s");

            leK->setUnit(kUnit);
            leC->setUnit(cUnit);
            leFreeVal->setUnit(lUnit);
            leInstallVal->setUnit(lUnit);
            lePreload->setUnit(fUnit);
            leInstallVal->setReadOnly(isPoint);
            tblStiff->setHeaders("变形量 / "+lUnit,"恢复力 / "+fUnit);
            forceFnBuilder->setUnit(fUnit, true);
            dampFnBuilder->setUnit(fUnit, true);

            velStiffEditor->setAxisLabels(vAxis, QStringLiteral("刚度 / %1").arg(kUnit));
            const bool dampIsForce = cmbDampCurveOut->currentData().toBool();
            velDampEditor->setTitle(dampIsForce ? QStringLiteral("速度—阻尼力特性") : QStringLiteral("速度—阻尼特性"));
            velDampEditor->setPresetDomain(dampIsForce
                ? MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::SpringDampingForce
                : MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::SpringDampingCoeff);
            velDampEditor->setAxisLabels(vAxis, dampIsForce
                ? QStringLiteral("阻尼力 / %1").arg(fUnit)
                : QStringLiteral("阻尼 / %1").arg(cUnit));

            leC->setEnabled(chkEnableDamp->isChecked());
            cmbDampDir->setEnabled(chkEnableDamp->isChecked());
            forceFnBuilder->setEnabled(chkUseForceFn->isChecked());
            dampFnBuilder->setEnabled(chkUseDampFn->isChecked());
            velBody->setVisible(chkVelLaw->isChecked());
            foldVelCurve->refreshLayout();
            tblStiff->setVisible(chkUseTable->isChecked());
            foldTable->refreshLayout();
        };

        auto commitSpringLive = [=] {
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("springs"), springId);
            if (updated.isEmpty()) updated = row;

            const QString st = cmbType->currentData().toString();
            if (st == QLatin1String("BodyPoint"))
            {
                const double curDist = static_cast<double>((ptI->coordinate() - ptJ->coordinate()).length());
                QSignalBlocker bi(leInstallVal);
                leInstallVal->setValue(curDist);
            }

            updated[QStringLiteral("springType")]           = st;
            updated[QStringLiteral("bodyIId")]              = comboInt(cmbBodyI, -1);
            updated[QStringLiteral("bodyJId")]              = comboInt(cmbBodyJ, -1);
            updated[QStringLiteral("jointId")]              = comboInt(cmbJoint, -1);
            updated[QStringLiteral("localI")]               = makeVec3Json(ptI->coordinate());
            updated[QStringLiteral("localJ")]               = makeVec3Json(ptJ->coordinate());
            rememberPickedPoint(updated,"localI",m_host.assemblyDoc,m_motionDoc,ptI);
            rememberPickedPoint(updated,"localJ",m_host.assemblyDoc,m_motionDoc,ptJ);
            updated[QStringLiteral("stiffness")]            = leK->value();
            updated[QStringLiteral("freeValue")]            = leFreeVal->value();
            updated[QStringLiteral("installValue")]         = std::max(0.0, leInstallVal->value());
            updated[QStringLiteral("preload")]              = lePreload->value();
            updated[QStringLiteral("springDirectionMode")]  = springDirIndexToJson(cmbSpringDir->currentIndex());
            updated[QStringLiteral("dampingEnabled")]       = chkEnableDamp->isChecked();
            updated[QStringLiteral("damping")]              = chkEnableDamp->isChecked() ? leC->value() : 0.0;
            updated[QStringLiteral("dampingDirectionMode")] = springDirIndexToJson(cmbDampDir->currentIndex());

            updated[QStringLiteral("forceFunction")] =
                (chkUseForceFn->isChecked()) ? forceFnBuilder->expression() : QString();
            updated[QStringLiteral("dampingFunction")] =
                (chkUseDampFn->isChecked()) ? dampFnBuilder->expression() : QString();

            const bool tblOn = chkUseTable->isChecked();
            updated[QStringLiteral("useStiffnessTable")] = tblOn;
            updated[QStringLiteral("hasTable")]          = tblOn;
            if(tblOn && !tblStiff->writeToJsonArrays(updated,"tableX","tableY")) return;

            MxMotionExt::SpringVelocityCurveLaw law;
            law.enabled = chkVelLaw->isChecked();
            law.unilateralCompressionOnly = chkUnilateral->isChecked();
            law.dampingCurveIsForce = cmbDampCurveOut->currentData().toBool();
            if(law.enabled && (!velStiffEditor->tableValid() || !velDampEditor->tableValid())) return;
            law.stiffnessCurve = velStiffEditor->curve();
            law.dampingCurve = velDampEditor->curve();
            const QJsonObject lawJson = law.toJson();
            updated[QStringLiteral("velocityCurve")]    = lawJson;
            updated[QStringLiteral("velocityCurveLaw")] = lawJson;

            upsertMotionEntityLive(QStringLiteral("springs"), updated);
            updateAlarm(computeEntityValidationIssue(QStringLiteral("springs"), updated));
            syncSpringViewportHighlights();
        };

        connect(cmbType, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            const QString st = cmbType->currentData().toString();
            {
                QSignalBlocker bj(cmbJoint);
                populateFilteredSpringJointCombo(cmbJoint, m_motionDoc, st, comboInt(cmbJoint, -1));
            }
            syncSpringTypeUi();
            if (st == QLatin1String("BodyPoint"))
                ptI->activatePick();
            else
            {
                MxUi::MxPickTargetHub::instance().deactivateReceiver(ptI);
                MxUi::MxPickTargetHub::instance().deactivateReceiver(ptJ);
            }
            commitSpringLive();
        });
        connect(cmbJoint, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitSpringLive(); });
        connect(cmbBodyI, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitSpringLive(); });
        connect(cmbBodyJ, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitSpringLive(); });
        connect(ptI, &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitSpringLive(); });
        connect(ptJ, &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitSpringLive(); });
        connect(ptI, &MxUi::MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
            if (m_host.assemblyDoc)
            {
                const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(*m_host.assemblyDoc, m_motionDoc, hit);
                if (seed.valid && seed.bodyId >= 0)
                    cmbBodyI->setBodyId(seed.bodyId, false);
            }
            commitSpringLive();
        });
        connect(ptJ, &MxUi::MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
            if (m_host.assemblyDoc)
            {
                const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(*m_host.assemblyDoc, m_motionDoc, hit);
                if (seed.valid && seed.bodyId >= 0)
                    cmbBodyJ->setBodyId(seed.bodyId, false);
            }
            commitSpringLive();
        });

        for (auto* ed : {leK, leFreeVal, leInstallVal, lePreload, leC})
            connect(ed, &QLineEdit::editingFinished, panel, commitSpringLive);
        connect(cmbSpringDir, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitSpringLive(); });
        connect(cmbDampDir,   qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitSpringLive(); });
        connect(chkEnableDamp, &QCheckBox::toggled, panel, [=](bool on) {
            if (!on) { QSignalBlocker b(leC); leC->setValue(0.0); }
            syncSpringTypeUi();
            commitSpringLive();
        });
        connect(chkVelLaw, &QCheckBox::toggled, panel, [=](bool) { syncSpringTypeUi(); commitSpringLive(); });
        connect(chkUnilateral, &QCheckBox::toggled, panel, [=](bool) { commitSpringLive(); });
        connect(cmbDampCurveOut, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncSpringTypeUi();
            commitSpringLive();
        });
        connect(velStiffEditor, &MxMotionExt::VelocityCurveMiniEditorWidget::curveChanged, panel, commitSpringLive);
        connect(velDampEditor,  &MxMotionExt::VelocityCurveMiniEditorWidget::curveChanged, panel, commitSpringLive);

        connect(chkUseForceFn, &QCheckBox::toggled, panel, [=](bool) { syncSpringTypeUi(); commitSpringLive(); });
        connect(chkUseDampFn,  &QCheckBox::toggled, panel, [=](bool) { syncSpringTypeUi(); commitSpringLive(); });
        connect(forceFnBuilder, &MxUi::MxExprBuilderWidget::expressionChanged, panel, [=](const QString&) { commitSpringLive(); });
        connect(dampFnBuilder,  &MxUi::MxExprBuilderWidget::expressionChanged, panel, [=](const QString&) { commitSpringLive(); });

        connect(chkUseTable, &QCheckBox::toggled, panel, [=](bool) { syncSpringTypeUi(); commitSpringLive(); });
        tblStiff->onPointsMutated = commitSpringLive;

        syncSpringTypeUi();
        updateAlarm(computeEntityValidationIssue(QStringLiteral("springs"), row));
        syncSpringViewportHighlights();

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });

        if (cmbType->currentData().toString() == QLatin1String("BodyPoint"))
            ptI->activatePick();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 2. 机械止挡与只拉柔性绳索面板（1:1 还原 MotionExtendedEntityPanel）
    // =========================================================================
    void MxMotionWorkbench::openStopOrCableEditorPanel(const QString& collection, int id)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(collection, id);
        if (row.isEmpty())
            return;
        panelHost->unEditInfoWindow();
        m_activeEditCollection = collection;
        m_activeEditEntityId = id;
        MotionOcc::completeNativeTypedRecord(row, collection, m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        const bool isCable = (collection == QLatin1String("tensionCables"));
        auto* panel = new MxUi::MxActionPanelFrame(
            isCable ? QStringLiteral("只拉绳索参数设置") : QStringLiteral("单边止挡参数设置"), false);
        panel->setObjectName(isCable ? QStringLiteral("mMotionTensionCablePanel")
                                     : QStringLiteral("mMotionSoftStopPanel"));
        panel->setCommitBarVisible(false);

        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基本信息"), panel->bodyWidget());
        auto* chkEnabled = new QCheckBox(QStringLiteral("参与求解计算"), foldBasic);
        chkEnabled->setChecked(row.value(QStringLiteral("enabled")).toBool(true));
        foldBasic->addRow(QStringLiteral("状态:"), chkEnabled);
        panel->addSection(foldBasic);

        auto* actSec = new MechMainWindow::FoldSection(QStringLiteral("动作端 I 与基本端 J"), panel->bodyWidget());
        auto* cmbBodyI = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QString(),
            row.value(QStringLiteral("bodyIId")).toInt(0), false, actSec);
        auto* cmbBodyJ = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"),
            row.value(QStringLiteral("bodyJId")).toInt(-1), false, actSec);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbBodyI, cmbBodyJ);
        auto* ptI = new MxUi::MxPointPickerWidget(QStringLiteral("动作点坐标"), QStringLiteral("模型拾取"), actSec);
        ptI->setCoordinate(readVec3Json(row.value(QStringLiteral("localI"))));
        auto* ptJ = new MxUi::MxPointPickerWidget(QStringLiteral("基本点坐标"), QStringLiteral("模型拾取"), actSec);
        ptJ->setCoordinate(readVec3Json(row.value(QStringLiteral("localJ")), QVector3D(0, 0, -100)));

        actSec->addRow(QStringLiteral("动作体 1:"), cmbBodyI);
        actSec->addRow(ptI);
        actSec->addRow(QStringLiteral("基本体 2:"), cmbBodyJ);
        actSec->addRow(ptJ);

        QComboBox* cmbDirMode = nullptr;
        MxUi::MxDirectionPickerWidget* dirStop = nullptr;
        QComboBox* cmbSide = nullptr;
        MxFunctions::mCalcLineEdit* leStopPos = nullptr;
        MxFunctions::mCalcLineEdit* leExp = nullptr;
        MxFunctions::mCalcLineEdit* leDampDepth = nullptr;
        QComboBox* cmbPreloadMode = nullptr;
        MxFunctions::mCalcLineEdit* leFreeLen = nullptr;
        MxFunctions::mCalcLineEdit* lePreloadForce = nullptr;
        MxFunctions::mCalcLineEdit* leInitialSlack = nullptr;
        MxFunctions::mCalcLineEdit* leEngWidth = nullptr;

        if (!isCable)
        {
            cmbDirMode = new QComboBox(actSec);
            cmbDirMode->addItem(QStringLiteral("全局固定方向"), 1);
            cmbDirMode->addItem(QStringLiteral("随运动体 1 转动"), 2);
            cmbDirMode->addItem(QStringLiteral("随运动体 2 转动"), 3);
            cmbDirMode->setCurrentIndex(std::max(0, cmbDirMode->findData(row.value(QStringLiteral("directionMode")).toInt(1))));
            MxMotionExt::makeComboCompactShrinkable(cmbDirMode, 4);
            actSec->addRow(QStringLiteral("方向参考系:"), cmbDirMode);

            dirStop = new MxUi::MxDirectionPickerWidget(QStringLiteral("止挡投影方向"), false, QString(), QString(), actSec);
            dirStop->setDirection(readVec3Json(row.value(QStringLiteral("direction")), QVector3D(0, 0, 1)));
            actSec->addRow(dirStop);
        }
        panel->addSection(actSec);

        auto* foldParams = new MechMainWindow::FoldSection(
            isCable ? QStringLiteral("只拉绳索特性") : QStringLiteral("单边止挡刚度与阻尼"), panel->bodyWidget());
        auto* leK = makeCalcEdit(row.value(QStringLiteral("stiffness")).toDouble(isCable ? 10.0 : 100.0),
                                 isCable ? QStringLiteral("N/mm") : QStringLiteral("N/mmⁿ"), true, foldParams);
        auto* leC = makeCalcEdit(row.value(QStringLiteral("damping")).toDouble(isCable ? 0.1 : 1.0),
                                 QStringLiteral("N·s/mm"), true, foldParams);

        if (isCable)
        {
            cmbPreloadMode = new QComboBox(foldParams);
            cmbPreloadMode->addItem(QStringLiteral("按无应力自由长度"), QStringLiteral("FreeLength"));
            cmbPreloadMode->addItem(QStringLiteral("按初始预张力加载"), QStringLiteral("PreloadForce"));
            const QString initPreloadMode = row.value(QStringLiteral("preloadMode")).toString(QStringLiteral("FreeLength"));
            cmbPreloadMode->setCurrentIndex(std::max(0, cmbPreloadMode->findData(initPreloadMode)));
            MxMotionExt::makeComboCompactShrinkable(cmbPreloadMode, 4);

            leFreeLen  = makeCalcEdit(row.value(QStringLiteral("freeLength")).toDouble(100.0), QStringLiteral("mm"), true, foldParams);
            lePreloadForce = makeCalcEdit(row.value(QStringLiteral("preloadForce")).toDouble(20.0), QStringLiteral("N"), true, foldParams);
            leInitialSlack = makeCalcEdit(row.value(QStringLiteral("initialSlack")).toDouble(0.0), QStringLiteral("mm"), true, foldParams);
            leEngWidth = makeCalcEdit(row.value(QStringLiteral("engagementWidth")).toDouble(0.1), QStringLiteral("mm"), true, foldParams);
            foldParams->addRow(QStringLiteral("预紧模式:"),   cmbPreloadMode);
            foldParams->addRow(QStringLiteral("自由长度:"),   leFreeLen);
            foldParams->addRow(QStringLiteral("初始预张力:"), lePreloadForce);
            foldParams->addRow(QStringLiteral("初始松弛量:"), leInitialSlack);
            foldParams->addRow(QStringLiteral("拉伸刚度:"),   leK);
            foldParams->addRow(QStringLiteral("拉伸阻尼:"),   leC);
            foldParams->addRow(QStringLiteral("张紧过渡宽:"), leEngWidth);

            const bool forcePre = (initPreloadMode == QLatin1String("PreloadForce"));
            foldParams->setRowVisible(leFreeLen, !forcePre);
            foldParams->setRowVisible(lePreloadForce, forcePre);
            foldParams->setRowVisible(leInitialSlack, forcePre);
        }
        else
        {
            cmbSide = new QComboBox(foldParams);
            cmbSide->addItem(QStringLiteral("正向止挡"), 1);
            cmbSide->addItem(QStringLiteral("反向止挡"), -1);
            cmbSide->setCurrentIndex(std::max(0, cmbSide->findData(row.value(QStringLiteral("side")).toInt(1))));
            MxMotionExt::makeComboCompactShrinkable(cmbSide, 4);
            leStopPos   = makeCalcEdit(row.value(QStringLiteral("stopPosition")).toDouble(110.0), QStringLiteral("mm"), false, foldParams);
            leExp       = makeCalcEdit(row.value(QStringLiteral("exponent")).toDouble(1.0), QString(), true, foldParams);
            leDampDepth = makeCalcEdit(row.value(QStringLiteral("dampingDepth")).toDouble(0.1), QStringLiteral("mm"), true, foldParams);

            foldParams->addRow(QStringLiteral("止挡方向侧:"), cmbSide);
            foldParams->addRow(QStringLiteral("触发位置:"),   leStopPos);
            foldParams->addRow(QStringLiteral("接触刚度:"),   leK);
            foldParams->addRow(QStringLiteral("非线性指数:"), leExp);
            foldParams->addRow(QStringLiteral("阻尼系数:"),   leC);
            foldParams->addRow(QStringLiteral("过渡深度:"),   leDampDepth);
        }

        QCheckBox* chkStopTable = nullptr;
        MxTwoColumnCurveWidget* tblStopForce = nullptr;
        if (!isCable)
        {
            chkStopTable = new QCheckBox(QStringLiteral("启用非线性穿透力查表曲线"), foldParams);
            chkStopTable->setChecked(row.value(QStringLiteral("useForceTable")).toBool(false));
            tblStopForce = new MxTwoColumnCurveWidget(
                QStringLiteral("穿透深度 / mm"), QStringLiteral("止挡反力 / N"), foldParams);
            tblStopForce->setFromJsonArrays(row.value(QStringLiteral("tableX")).toArray(),
                                            row.value(QStringLiteral("tableY")).toArray(),
                                            {0.0, 0.5, 2.0}, {0.0, 120.0, 800.0});
            tblStopForce->setVisible(chkStopTable->isChecked());
            foldParams->addRow(chkStopTable);
            foldParams->addRow(tblStopForce);
        }
        panel->addSection(foldParams);

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto syncStopCableHighlights = [=] {
            highlightDualBodiesInViewport(comboInt(cmbBodyI, -1), comboInt(cmbBodyJ, -1));
            std::vector<MxRender::TransientPointMarker3D> pts{
                {ptI->coordinate(), QColor(255, 128, 0), 6.0f},
                {ptJ->coordinate(), QColor(255, 0, 255), 6.0f}
            };
            std::vector<MxRender::TransientDirectionMarker3D> dirs;
            if (!isCable && dirStop)
            {
                const QVector3D sd = dirStop->direction().lengthSquared() > 1e-6f ? dirStop->direction().normalized() : QVector3D(0, 0, 1);
                dirs.push_back({ptI->coordinate(), ptI->coordinate() + sd * 26.0f, QColor(0, 128, 0), true});
            }
            setPanelTransientMarkers(pts, dirs);
        };

        auto commitStopCableLive = [=] {
            QJsonObject updated = m_motionDoc.entity(collection, id);
            if (updated.isEmpty()) updated = row;
            updated[QStringLiteral("enabled")]   = chkEnabled->isChecked();
            updated[QStringLiteral("bodyIId")]   = comboInt(cmbBodyI, -1);
            updated[QStringLiteral("bodyJId")]   = comboInt(cmbBodyJ, -1);
            updated[QStringLiteral("localI")]    = makeVec3Json(ptI->coordinate());
            updated[QStringLiteral("localJ")]    = makeVec3Json(ptJ->coordinate());
            rememberPickedPoint(updated,"localI",m_host.assemblyDoc,m_motionDoc,ptI);
            rememberPickedPoint(updated,"localJ",m_host.assemblyDoc,m_motionDoc,ptJ);
            updated[QStringLiteral("stiffness")] = leK->value();
            updated[QStringLiteral("damping")]   = leC->value();
            if (isCable)
            {
                const QString pMode = cmbPreloadMode->currentData().toString();
                updated[QStringLiteral("preloadMode")]     = pMode;
                updated[QStringLiteral("freeLength")]      = leFreeLen->value();
                updated[QStringLiteral("slackLength")]     = leFreeLen->value();
                updated[QStringLiteral("preloadForce")]    = lePreloadForce->value();
                updated[QStringLiteral("initialSlack")]    = leInitialSlack->value();
                updated[QStringLiteral("engagementWidth")] = leEngWidth->value();
            }
            else
            {
                updated[QStringLiteral("directionMode")] = cmbDirMode->currentData().toInt();
                updated[QStringLiteral("direction")]     = makeVec3Json(dirStop->direction());
                updated[QStringLiteral("side")]          = cmbSide->currentData().toInt();
                updated[QStringLiteral("stopPosition")]  = leStopPos->value();
                updated[QStringLiteral("exponent")]      = leExp->value();
                updated[QStringLiteral("dampingDepth")]  = leDampDepth->value();
                updated[QStringLiteral("useForceTable")] = chkStopTable->isChecked();
                if(chkStopTable->isChecked() && !tblStopForce->writeToJsonArrays(updated,"tableX","tableY")) return;
            }
            upsertMotionEntityLive(collection, updated);
            updateAlarm(computeEntityValidationIssue(collection, updated));
            syncStopCableHighlights();
        };

        connect(chkEnabled, &QCheckBox::toggled, panel, [=](bool) { commitStopCableLive(); });
        connect(cmbBodyI,   &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitStopCableLive(); });
        connect(cmbBodyJ,   &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitStopCableLive(); });
        connect(ptI,        &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitStopCableLive(); });
        connect(ptJ,        &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitStopCableLive(); });
        connect(ptI, &MxUi::MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
            if (m_host.assemblyDoc)
            {
                const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(*m_host.assemblyDoc, m_motionDoc, hit);
                if (seed.valid && seed.bodyId >= 0)
                    cmbBodyI->setBodyId(seed.bodyId, false);
            }
            commitStopCableLive();
        });
        connect(ptJ, &MxUi::MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
            if (m_host.assemblyDoc)
            {
                const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(*m_host.assemblyDoc, m_motionDoc, hit);
                if (seed.valid && seed.bodyId >= 0)
                    cmbBodyJ->setBodyId(seed.bodyId, false);
            }
            commitStopCableLive();
        });
        connect(leK, &QLineEdit::editingFinished, panel, commitStopCableLive);
        connect(leC, &QLineEdit::editingFinished, panel, commitStopCableLive);
        if (isCable)
        {
            connect(cmbPreloadMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
                const bool forcePre = (cmbPreloadMode->currentData().toString() == QLatin1String("PreloadForce"));
                foldParams->setRowVisible(leFreeLen, !forcePre);
                foldParams->setRowVisible(lePreloadForce, forcePre);
                foldParams->setRowVisible(leInitialSlack, forcePre);
                commitStopCableLive();
            });
            connect(leFreeLen,      &QLineEdit::editingFinished, panel, commitStopCableLive);
            connect(lePreloadForce, &QLineEdit::editingFinished, panel, commitStopCableLive);
            connect(leInitialSlack, &QLineEdit::editingFinished, panel, commitStopCableLive);
            connect(leEngWidth,     &QLineEdit::editingFinished, panel, commitStopCableLive);
        }
        else
        {
            connect(cmbDirMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitStopCableLive(); });
            connect(dirStop,    &MxUi::MxDirectionPickerWidget::directionChanged, panel, [=](const QVector3D&) { commitStopCableLive(); });
            connect(cmbSide,    qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitStopCableLive(); });
            connect(leStopPos,  &QLineEdit::editingFinished, panel, commitStopCableLive);
            connect(leExp,      &QLineEdit::editingFinished, panel, commitStopCableLive);
            connect(leDampDepth,&QLineEdit::editingFinished, panel, commitStopCableLive);
            connect(chkStopTable, &QCheckBox::toggled, panel, [=](bool on) {
                tblStopForce->setVisible(on);
                foldParams->refreshLayout();
                commitStopCableLive();
            });
            tblStopForce->onPointsMutated = commitStopCableLive;
        }

        updateAlarm(computeEntityValidationIssue(collection, row));
        syncStopCableHighlights();

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });
        ptI->activatePick();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 3. 七合一载荷与六自由度衬套面板（1:1 还原 mMotionVectorForcePanel）
    // =========================================================================
    void MxMotionWorkbench::openVectorForceOrBushingPanel(int forceId, const QString& forceCollection)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        const QString initCol = forceCollection.isEmpty() ? QStringLiteral("vectorForces") : forceCollection;
        QJsonObject row = m_motionDoc.entity(initCol, forceId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        auto activeCol = std::make_shared<QString>(initCol);
        auto activeId  = std::make_shared<int>(forceId);
        m_activeEditCollection = *activeCol;
        m_activeEditEntityId   = *activeId;
        m_activePanelPickReceiver = nullptr;
        MotionOcc::completeNativeTypedRecord(row, *activeCol, m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        auto resolveLoadKeyFromRecord = [](const QString& colName, const QJsonObject& rec) -> QString {
            if (colName == QLatin1String("scalarForces"))      return QStringLiteral("ScalarForce");
            if (colName == QLatin1String("scalarTorques"))     return QStringLiteral("ScalarTorque");
            if (colName == QLatin1String("threePointForces"))  return QStringLiteral("TriForce");
            if (colName == QLatin1String("threePointTorques")) return QStringLiteral("TriTorque");
            if(rec["loadType"]=="Aerodynamic") return QStringLiteral("Aerodynamic");
            if(rec.contains("pressureFace")) return QStringLiteral("Pressure");
            const QString lt = rec.value(QStringLiteral("loadType")).toString(QStringLiteral("Force"));
            if (lt == QLatin1String("Torque") || lt == QLatin1String("UniTorque")) return QStringLiteral("Torque");
            if (lt == QLatin1String("Bushing"))      return QStringLiteral("Bushing");
            if (lt == QLatin1String("TriForce"))     return QStringLiteral("TriForce");
            if (lt == QLatin1String("TriTorque"))    return QStringLiteral("TriTorque");
            if (lt == QLatin1String("ScalarForce"))  return QStringLiteral("ScalarForce");
            if (lt == QLatin1String("ScalarTorque")) return QStringLiteral("ScalarTorque");
            return QStringLiteral("Force");
        };

        auto targetCollectionForLoadKey = [](const QString& lk) -> QString {
            if (lk == QLatin1String("ScalarForce"))  return QStringLiteral("scalarForces");
            if (lk == QLatin1String("ScalarTorque")) return QStringLiteral("scalarTorques");
            if (lk == QLatin1String("TriForce"))     return QStringLiteral("threePointForces");
            if (lk == QLatin1String("TriTorque"))    return QStringLiteral("threePointTorques");
            return QStringLiteral("vectorForces");
        };

        const QString initLoadKey = resolveLoadKeyFromRecord(*activeCol, row);

        const bool isCustom=initLoadKey=="ScalarForce" && !row.value("forceFunction").toString().trimmed().isEmpty();
        auto* panel = new MxUi::MxActionPanelFrame(isCustom ? QStringLiteral("自定义力") : QStringLiteral("载荷与衬套"), false);
        panel->setObjectName(QStringLiteral("mMotionVectorForcePanel"));
        panel->setCommitBarVisible(false);

        // 1. 基础信息
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基础信息"), panel->bodyWidget());
        auto* cmbLoadType = new QComboBox(foldBasic);
        cmbLoadType->setObjectName("mxLoadKind");
        cmbLoadType->addItem(iconRes("Motion/load_vector_force.svg"),  QStringLiteral("矢量力"),   QStringLiteral("Force"));
        cmbLoadType->addItem(iconRes("Motion/load_vector_torque.svg"), QStringLiteral("矢量力矩"), QStringLiteral("Torque"));
        cmbLoadType->addItem(iconRes("Motion/load_tri_force.svg"),     QStringLiteral("三点力"),   QStringLiteral("TriForce"));
        cmbLoadType->addItem(iconRes("Motion/load_tri_torque.svg"),    QStringLiteral("三点力矩"), QStringLiteral("TriTorque"));
        cmbLoadType->addItem(iconRes("Motion/load_scalar_force.svg"), isCustom?QStringLiteral("自定义力"):QStringLiteral("标量力"), QStringLiteral("ScalarForce"));
        cmbLoadType->addItem(iconRes("Motion/load_scalar_torque.svg"), QStringLiteral("标量力矩"), QStringLiteral("ScalarTorque"));
        cmbLoadType->addItem(iconRes("Motion/conn_bushing.svg"),       QStringLiteral("衬套力"),   QStringLiteral("Bushing"));
        cmbLoadType->addItem(iconRes("Motion/load_vector_force.svg"),"平面压力","Pressure");
        cmbLoadType->addItem(iconRes("Motion/load_vector_force.svg"),"气动力","Aerodynamic");
        MxMotionExt::makeComboCompactShrinkable(cmbLoadType, 4);
        const int ltIdx = cmbLoadType->findData(initLoadKey);
        if (ltIdx >= 0) cmbLoadType->setCurrentIndex(ltIdx);
        foldBasic->addRow(QStringLiteral("载荷类型:"), cmbLoadType);
        auto* aeroAreaMode=new QComboBox(foldBasic);
        aeroAreaMode->setObjectName("mxAeroAreaMode");
        aeroAreaMode->addItems({"指定面积与力心","拾取受力面"});
        aeroAreaMode->setToolTip("拾取平面时按净面积、形心和外法向计算。切回手动输入可恢复本次编辑的作用体、面积、作用点和法向。");
        aeroAreaMode->setCurrentIndex(row.contains("pressureFace")?1:0);
        foldBasic->addRow("参考面积",aeroAreaMode);
        panel->addSection(foldBasic);

        // 2. 作用对象
        auto* foldTarget = new MechMainWindow::FoldSection(QStringLiteral("作用对象"), panel->bodyWidget());
        const bool pairLoad=initCol!="vectorForces";
        const int initActBody = row.value(pairLoad?"bodyIId":"bodyId").toInt(
            row.value(pairLoad?"bodyId":"bodyIId").toInt(row.value("actionBodyId").toInt(-1)));
        auto* cmbActionBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("未选择"), initActBody, false, foldTarget);
        auto* lblActionBody = new QLabel(
            (initLoadKey == QLatin1String("TriForce") || initLoadKey == QLatin1String("TriTorque"))
                ? QStringLiteral("应用体:") : QStringLiteral("作用体:"),
            foldTarget);
        lblActionBody->setObjectName(QStringLiteral("mxVectorForceActionBodyLabel"));
        foldTarget->addRow(lblActionBody, cmbActionBody);

        const auto pointKey=pairLoad?"localI":"actionPoint";
        const auto fallbackKey=pairLoad?"actionPoint":"localI";
        const QVector3D initActPt = readVec3Json(row.contains(pointKey)?row.value(pointKey):
            (row.contains(fallbackKey)?row.value(fallbackKey):row.value("origin")));
        auto* ptAction = new MxUi::MxPointPickerWidget(QStringLiteral("作用点"), QStringLiteral("模型拾取"), foldTarget);
        ptAction->setCoordinate(initActPt);
        foldTarget->addRow(ptAction);
        auto* pointMode = new QComboBox(foldTarget);
        pointMode->setObjectName(QStringLiteral("mxVectorActionPointMode"));
        pointMode->addItem(QStringLiteral("世界固定"), QStringLiteral("GlobalFixed"));
        pointMode->addItem(QStringLiteral("随作用体"), QStringLiteral("BodyFixed"));
        pointMode->setToolTip(QStringLiteral("世界固定时，作用点停在初始空间位置。随作用体时，作用点与安装体一起移动和旋转。力的方向由方向模式设置。"));
        pointMode->setCurrentIndex(row.value("actionPointMode")=="BodyFixed" ? 1 : 0);
        MxMotionExt::makeComboCompactShrinkable(pointMode,4);
        foldTarget->addRow(QStringLiteral("作用点模式:"),pointMode);
        panel->addSection(foldTarget);

        // 3. 方向定义
        auto* foldDirection = new MechMainWindow::FoldSection(QStringLiteral("方向定义"), panel->bodyWidget());
        auto* dirForce = new MxUi::MxDirectionPickerWidget(QString(), false, QString(), QString(), foldDirection);
        const QVector3D initDir = readVec3Json(
            pairLoad && row.contains("fixedDirection")?row.value("fixedDirection"):
                (row.contains("direction")?row.value("direction"):row.value("fixedDirection")),
            QVector3D(0, 0, -1));
        dirForce->setDirection(initDir);
        foldDirection->addRow(dirForce);

        auto* cmbDirMode = new QComboBox(foldDirection);
        cmbDirMode->addItem(QStringLiteral("全局固定"), QStringLiteral("GlobalFixed"));
        cmbDirMode->addItem(QStringLiteral("体固定"),   QStringLiteral("BodyFixed"));
        MxMotionExt::makeComboCompactShrinkable(cmbDirMode, 4);
        if (row.value(QStringLiteral("directionMode")).isString())
        {
            const int dmIdx = cmbDirMode->findData(row.value(QStringLiteral("directionMode")).toString());
            if (dmIdx >= 0) cmbDirMode->setCurrentIndex(dmIdx);
        }
        foldDirection->addRow(QStringLiteral("方向模式:"), cmbDirMode);
        panel->addSection(foldDirection);

        // 4. 基本体（衬套专属：基本体 / 应用偏置 / 偏置 X Y Z）
        auto* foldBaseBody = new MechMainWindow::FoldSection(QStringLiteral("基本体"), panel->bodyWidget());
        const int initBaseBody = row.value(pairLoad?"bodyJId":"baseBodyId").toInt(
            row.value(pairLoad?"baseBodyId":"bodyJId").toInt(-1));
        auto* cmbBushBase = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"), initBaseBody, false, foldBaseBody);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbActionBody, cmbBushBase);
        foldBaseBody->addRow(QStringLiteral("基本体:"), cmbBushBase);

        const QVector3D initOff = readVec3Json(row.value(QStringLiteral("offset")));
        const bool initApplyOff = row.value(QStringLiteral("applyOffset")).toBool(initOff.lengthSquared() > 1e-8f);
        auto* cmbBaseOffset = new QComboBox(foldBaseBody);
        cmbBaseOffset->addItems({QStringLiteral("否"), QStringLiteral("是")});
        cmbBaseOffset->setCurrentIndex(initApplyOff ? 1 : 0);
        MxMotionExt::makeComboCompactShrinkable(cmbBaseOffset, 4);
        foldBaseBody->addRow(QStringLiteral("应用偏置:"), cmbBaseOffset);

        MxFunctions::mCalcLineEdit* bushOffset[3] = {};
        const float offInitVals[3] = {initOff.x(), initOff.y(), initOff.z()};
        const char* axChars[3] = {"X", "Y", "Z"};
        for (int i = 0; i < 3; ++i)
        {
            bushOffset[i] = makeCalcEdit(offInitVals[i], QStringLiteral("mm"), false, foldBaseBody);
            bushOffset[i]->setEnabled(initApplyOff);
            foldBaseBody->addRow(QStringLiteral("偏置 %1:").arg(QLatin1String(axChars[i])), bushOffset[i]);
        }
        panel->addSection(foldBaseBody);

        // 5. 载荷大小（矢量力 / 矢量力矩）
        auto* foldMagnitude = new MechMainWindow::FoldSection(QStringLiteral("载荷大小"), panel->bodyWidget());
        auto* cmbMagMode = new QComboBox(foldMagnitude);
        cmbMagMode->addItem(QStringLiteral("常量"),   QStringLiteral("Constant"));
        cmbMagMode->addItem(QStringLiteral("表达式"), QStringLiteral("Expression"));
        MxMotionExt::makeComboCompactShrinkable(cmbMagMode, 4);
        const QString initExprStr = row.value(QStringLiteral("expression")).toString().trimmed();
        const QString initMagMode = row.value(QStringLiteral("magnitudeMode")).toString(
            !initExprStr.isEmpty() ? QStringLiteral("Expression") : QStringLiteral("Constant"));
        const int mmIdx = cmbMagMode->findData(initMagMode);
        if (mmIdx >= 0) cmbMagMode->setCurrentIndex(mmIdx);
        foldMagnitude->addRow(QStringLiteral("大小模式:"), cmbMagMode);

        const double initMagVal = row.value(QStringLiteral("magnitude")).toDouble(50.0);
        auto* lblVecMag = new QLabel(QStringLiteral("大小数值:"), foldMagnitude);
        auto* leVecMag  = makeCalcEdit(initMagVal, QStringLiteral("N"), false, foldMagnitude);
        auto* vecExprBuilder = new MxUi::MxExprBuilderWidget(
            initExprStr.isEmpty() ? QString::number(initMagVal, 'g', 6) : initExprStr,
            foldMagnitude, QStringLiteral("N"), false);
        attachModelFunctionEditor(vecExprBuilder);
        foldMagnitude->addRow(lblVecMag, leVecMag);
        foldMagnitude->addRow(vecExprBuilder);
        panel->addSection(foldMagnitude);
        auto* foldPressure=new MechMainWindow::FoldSection("平面均布压力",panel->bodyWidget());
        auto* pressurePick=new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly,false,false,false,foldPressure);
        pressurePick->setObjectName("mxPressureFace");
        pressurePick->bindSceneSelection(m_host.selectionState);
        pressurePick->setPromptText("选择一个刚体平面");
        auto pressureRef=std::make_shared<QJsonObject>(row.value("pressureFace").toObject());
        if(!pressureRef->isEmpty() && m_host.assemblyDoc) {
            MxGeo::SmartPickHit hit;
            hit.instanceNodeId=pressureRef->value("nodeId").toInt();
            hit.subShapeIndex=pressureRef->value("faceId").toInt();
            hit.topoKind=MxGeo::TopoKind::Face;
            if(const auto* node=m_host.assemblyDoc->node(hit.instanceNodeId)) {
                hit.protoId=node->protoId;
                if(MxMotionCore::measurementSurfaceReference(*m_host.assemblyDoc,hit)==*pressureRef)
                    pressurePick->setHits({hit},m_host.assemblyDoc,false);
            }
        }
        foldPressure->addRow(pressurePick);
        auto* pressureFlip=new QCheckBox("反向（沿面法向）",foldPressure);
        pressureFlip->setObjectName("mxPressureReverse");
        pressureFlip->setChecked(row.value("pressureReverse").toBool());
        pressureFlip->setToolTip("正压力默认与面的定向法向相反。勾选后反向，负的函数值会再次反向。");
        foldPressure->addRow(pressureFlip);
        auto* pressureMode=new QComboBox(foldPressure);
        pressureMode->setObjectName("mxPressureMode");
        pressureMode->addItem("常量","Constant");pressureMode->addItem("函数","Expression");
        pressureMode->setCurrentIndex(row.contains("pressureFace") && row.value("magnitudeMode")=="Expression"?1:0);
        foldPressure->addRow("压力来源:",pressureMode);
        auto* pressureValue=makeCalcEdit(row.value("pressureMPa").toDouble(0.),"MPa",true,foldPressure);
        pressureValue->setObjectName("mxPressureValue");
        foldPressure->addRow("均布压力:",pressureValue);
        auto* pressureFn=new MxUi::MxExprBuilderWidget(row.value("pressureExpression").toString("0[MPa]"),foldPressure,"MPa",false);
        pressureFn->setObjectName("mxPressureExpression");
        attachModelFunctionEditor(pressureFn);
        foldPressure->addRow(pressureFn);
        auto* pressureSummary=new QLabel(foldPressure);
        pressureSummary->setObjectName("mxPressureSummary");
        pressureSummary->setWordWrap(true);
        pressureSummary->setTextFormat(Qt::PlainText);
        pressureSummary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        pressureSummary->setMinimumHeight(pressureSummary->fontMetrics().lineSpacing()*4+4);
        foldPressure->addRow(pressureSummary);
        panel->addSection(foldPressure);
        const auto aero=row.value("aerodynamics").toObject();
        auto* air=new MechMainWindow::FoldSection("来流与气动系数",panel->bodyWidget());
        auto* density=makeCalcEdit(aero.value("densityKgM3").toDouble(1.225),"kg/m³",true,air);
        density->setObjectName("mxAeroDensity");
        auto* area=makeCalcEdit(aero.value("referenceAreaM2").toDouble(.1),"m²",true,air);
        area->setObjectName("mxAeroArea");
        air->addRow("参考面积",area);air->addRow("空气密度",density);
        const auto flow=aero.value("windMS").toObject();
        auto* airX=makeCalcEdit(flow.value("x").toDouble(20.),"m/s",false,air);
        auto* airY=makeCalcEdit(flow.value("y").toDouble(),"m/s",false,air);
        auto* airZ=makeCalcEdit(flow.value("z").toDouble(),"m/s",false,air);
        airX->setObjectName("mxAeroWindX");airY->setObjectName("mxAeroWindY");airZ->setObjectName("mxAeroWindZ");
        air->addRow("全局来流 X",airX);air->addRow("全局来流 Y",airY);air->addRow("全局来流 Z",airZ);
        auto* windFn=new MxUi::MxExprBuilderWidget(aero.value("windScale").toString("1"),air,"1",false);
        windFn->setObjectName("mxAeroWindScale");
        windFn->setToolTip("三个分量共同乘以无量纲倍率。可用 t 描述阵风，例如 step(t,0s,0,0.5s,1)。");
        attachModelFunctionEditor(windFn,false,true);
        auto* windMode=new QComboBox(air);windMode->setObjectName("mxAeroWindMode");
        windMode->addItems({"固定","时间函数"});
        windMode->setCurrentIndex(aero.value("windScale").toString("1").trimmed()=="1"?0:1);
        air->addRow("来流倍率",windMode);air->addRow(windFn);
        auto* coeffMode=new QComboBox(air);coeffMode->setObjectName("mxAeroCoefficients");
        coeffMode->addItems({"常系数","按攻角查表"});
        auto* lift=makeCalcEdit(aero.value("cl").toDouble(),"1",false,air);
        auto* drag=makeCalcEdit(aero.value("cd").toDouble(1.),"1",true,air);
        lift->setObjectName("mxAeroCl");drag->setObjectName("mxAeroCd");
        air->addRow("数据来源",coeffMode);air->addRow("升力系数 CL",lift);air->addRow("阻力系数 CD",drag);
        auto* coeffTable=new QTableWidget(0,3,air);coeffTable->setObjectName("mxAeroPolar");
        coeffTable->setHorizontalHeaderLabels({"攻角 / °","CL","CD"});
        coeffTable->horizontalHeader()->setMinimumSectionSize(32);
        coeffTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        coeffTable->setMinimumWidth(0);
        coeffTable->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        coeffTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        coeffTable->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
        coeffTable->setMinimumHeight(148);
        auto* polarTools=new QWidget(air);
        auto* toolsRow=new QHBoxLayout(polarTools);toolsRow->setContentsMargins(0,0,0,0);
        auto* addPolar=new QPushButton("添加行",polarTools);
        auto* deletePolar=new QPushButton("移除行",polarTools);
        auto* loadPolar=new QPushButton("导入 CSV…",polarTools);
        loadPolar->setObjectName("mxAeroImport");
        loadPolar->setToolTip("有表头时按列名读取，攻角支持 deg 或 rad。无表头时依次填写攻角（度）、升力系数 CL、阻力系数 CD。");
        toolsRow->setSpacing(4);
        for(auto* b:{addPolar,deletePolar,loadPolar}) {
            b->setMinimumWidth(0);b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            toolsRow->addWidget(b,b==loadPolar?5:4);
        }
        polarTools->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        air->addRow(coeffTable);air->addRow(polarTools);
        auto* airSummary=new QLabel(air);airSummary->setObjectName("mxAeroSummary");
        airSummary->setWordWrap(true);airSummary->setTextFormat(Qt::PlainText);
        airSummary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        airSummary->setMinimumHeight(airSummary->fontMetrics().lineSpacing()*3+4);
        airSummary->setToolTip("计算时按作用点相对来流更新。");
        air->addRow(airSummary);
        panel->addSection(air);
        auto setPolar=[=](const QJsonArray& table) {
            QSignalBlocker block(coeffTable);
            coeffTable->setRowCount(table.size());
            for(int i=0;i<table.size();++i) for(int j=0;j<3;++j) {
                const auto data=table[i].toArray();
                auto* cell=new QTableWidgetItem(data.size()==3?QString::number(data.at(j).toDouble(),'g',15):QString());
                cell->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
                coeffTable->setItem(i,j,cell);
            }
        };
        const auto polar=aero.value("polar").toArray();
        coeffMode->setCurrentIndex(polar.isEmpty()?0:1);
        setPolar(polar.isEmpty()?QJsonArray{QJsonArray{-90,0.,drag->value()},QJsonArray{0.,lift->value(),drag->value()},
             QJsonArray{90,0.,drag->value()}}:polar);
        auto aeroReport=[=](const QJsonObject& item) {
            const auto issue=MotionOcc::aerodynamicIssue(m_motionDoc,item);
            if(!issue.isEmpty()) {airSummary->setText(issue);return;}
            const auto cfg=item["aerodynamics"].toObject();
            const auto v=readVec3Json(cfg["windMS"]);
            double scale=1.;QString why;
            if(!MotionOcc::previewPhysicalInput(cfg["windScale"].toString("1"),"1",m_motionDoc,{},0.,scale,why,false)) {
                airSummary->setText("初始来流倍率无效。"+why);return;
            }
            const auto q=.5*cfg["densityKgM3"].toDouble()*v.lengthSquared()*scale*scale;
            const auto qa=q*cfg["referenceAreaM2"].toDouble();
            QString brief=QString("静止估算   动压 %1 Pa").arg(q,0,'g',6);
            if(coeffMode->currentIndex()==0) brief+=QString("\n升力 %1 N    阻力 %2 N")
                .arg(qa*cfg["cl"].toDouble(),0,'g',6).arg(qa*cfg["cd"].toDouble(),0,'g',6);
            else brief+=QString("\n按 %1 个攻角插值，超出范围时停止。").arg(coeffTable->rowCount());
            airSummary->setText(brief);
        };
        const auto pressureReport=[=](const QJsonObject& item,const QString& issue) {
            if(!issue.isEmpty()) {
                pressureSummary->setText(issue);
                pressureSummary->setStyleSheet("color:"+MxFunctions::UiPalette::errorHex());
            } else {
                pressureSummary->setStyleSheet("color:"+MxFunctions::UiPalette::textHex());
                const auto vec=[](QVector3D point) {
                    return QString("%1, %2, %3").arg(point.x(),0,'g',6).arg(point.y(),0,'g',6).arg(point.z(),0,'g',6);
                };
                const auto result=item.value("magnitudeMode")=="Expression"?QString("合力 = 压力函数 × 面积"):
                    QString("合力  %1 N").arg(item.value("magnitude").toDouble(),0,'g',8);
                if(item.value("loadType")=="Aerodynamic")
                    pressureSummary->setText(QString("参考面积  %1 m²\n力心  (%2) mm\n随体升力参考法向  (%3)")
                        .arg(item["pressureAreaMm2"].toDouble()*1e-6,0,'g',8)
                        .arg(vec(readVec3Json(item["actionPoint"])),vec(readVec3Json(item["direction"]))));
                else pressureSummary->setText(QString("净面积  %1 mm²\n%2\n形心  (%3) mm\n正压方向  (%4)")
                    .arg(item.value("pressureAreaMm2").toDouble(),0,'g',8)
                    .arg(result,vec(readVec3Json(item.value("actionPoint"))),vec(readVec3Json(item.value("direction")))));
            }
            pressureSummary->setToolTip(issue.isEmpty() && item.value("loadType")!="Aerodynamic"?
                QStringLiteral("压力方向随刚体转动，按形心合力求解。"):pressureSummary->text());
            pressureSummary->setMinimumHeight(std::max(pressureSummary->fontMetrics().lineSpacing()*4+4,
                pressureSummary->heightForWidth(std::max(150,pressureSummary->width()))));
            foldPressure->refreshLayout();
        };

        // 6. 刚度（衬套六分量刚度：N/mm 与 N·mm/rad）
        auto* foldStiffness = new MechMainWindow::FoldSection(QStringLiteral("刚度"), panel->bodyWidget());
        MxFunctions::mCalcLineEdit* bushK[6] = {};
        const QJsonArray stiff6 = row.value(QStringLiteral("stiffness")).toArray();
        const QJsonArray kt3    = row.value(QStringLiteral("translationalStiffness")).toArray();
        const QJsonArray kr3    = row.value(QStringLiteral("rotationalStiffness")).toArray();
        auto readBushK = [&](int i) -> double {
            if (i < stiff6.size()) return stiff6[i].toDouble(i < 3 ? 1500.0 : 5000.0);
            if (i < 3 && i < kt3.size()) return kt3[i].toDouble(1500.0);
            if (i >= 3 && (i - 3) < kr3.size()) return kr3[i - 3].toDouble(5000.0);
            return (i < 3) ? 1500.0 : 5000.0;
        };
        const QString kLabels[6] = {
            QStringLiteral("平动刚度 Kxx:"), QStringLiteral("平动刚度 Kyy:"), QStringLiteral("平动刚度 Kzz:"),
            QStringLiteral("转动刚度 Krx:"), QStringLiteral("转动刚度 Kry:"), QStringLiteral("转动刚度 Krz:")
        };
        for (int i = 0; i < 6; ++i)
        {
            bushK[i] = makeCalcEdit(readBushK(i), i < 3 ? QStringLiteral("N/mm") : QStringLiteral("N·mm/rad"), true, foldStiffness);
            foldStiffness->addRow(kLabels[i], bushK[i]);
        }
        panel->addSection(foldStiffness);

        // 7. 阻尼（衬套六分量阻尼：N·s/mm 与 N·mm·s/rad）
        auto* foldDamping = new MechMainWindow::FoldSection(QStringLiteral("阻尼"), panel->bodyWidget());
        MxFunctions::mCalcLineEdit* bushC[6] = {};
        const QJsonArray damp6 = row.value(QStringLiteral("damping")).toArray();
        const QJsonArray ct3   = row.value(QStringLiteral("translationalDamping")).toArray();
        const QJsonArray cr3   = row.value(QStringLiteral("rotationalDamping")).toArray();
        auto readBushC = [&](int i) -> double {
            if (i < damp6.size()) return damp6[i].toDouble(i < 3 ? 2.5 : 10.0);
            if (i < 3 && i < ct3.size()) return ct3[i].toDouble(2.5);
            if (i >= 3 && (i - 3) < cr3.size()) return cr3[i - 3].toDouble(10.0);
            return (i < 3) ? 2.5 : 10.0;
        };
        const QString cLabels[6] = {
            QStringLiteral("平动阻尼 Cxx:"), QStringLiteral("平动阻尼 Cyy:"), QStringLiteral("平动阻尼 Czz:"),
            QStringLiteral("转动阻尼 Crx:"), QStringLiteral("转动阻尼 Cry:"), QStringLiteral("转动阻尼 Crz:")
        };
        for (int i = 0; i < 6; ++i)
        {
            bushC[i] = makeCalcEdit(readBushC(i), i < 3 ? QStringLiteral("N·s/mm") : QStringLiteral("N·mm·s/rad"), true, foldDamping);
            foldDamping->addRow(cLabels[i], bushC[i]);
        }
        panel->addSection(foldDamping);

        // 8. 预载（衬套六向预载力与预载矩）
        auto* foldPreload = new MechMainWindow::FoldSection(QStringLiteral("预载"), panel->bodyWidget());
        MxFunctions::mCalcLineEdit* bushPreF[3] = {};
        MxFunctions::mCalcLineEdit* bushPreT[3] = {};
        const QVector3D initPf = readVec3Json(row.value(QStringLiteral("preloadForce")));
        const QVector3D initPt = readVec3Json(row.value(QStringLiteral("preloadTorque")));
        const float pfArr[3] = {initPf.x(), initPf.y(), initPf.z()};
        const float ptArr[3] = {initPt.x(), initPt.y(), initPt.z()};
        for (int i = 0; i < 3; ++i)
        {
            bushPreF[i] = makeCalcEdit(pfArr[i], QStringLiteral("N"), false, foldPreload);
            foldPreload->addRow(QStringLiteral("预载力 F0%1:").arg(QLatin1String(axChars[i])), bushPreF[i]);
        }
        for (int i = 0; i < 3; ++i)
        {
            bushPreT[i] = makeCalcEdit(ptArr[i], QStringLiteral("N·mm"), false, foldPreload);
            foldPreload->addRow(QStringLiteral("预载矩 T0%1:").arg(QLatin1String(axChars[i])), bushPreT[i]);
        }
        panel->addSection(foldPreload);

        // 9. 标量力
        auto* foldScalarForce = new MechMainWindow::FoldSection(isCustom?QStringLiteral("载荷函数"):QStringLiteral("标量力"), panel->bodyWidget());
        auto* cmbScalarBodyJ = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"), initBaseBody, false, foldScalarForce);
        auto* ptScalarBase = new MxUi::MxPointPickerWidget(QStringLiteral("基本点"), QStringLiteral("模型拾取"), foldScalarForce);
        ptScalarBase->setCoordinate(readVec3Json(
            row.contains(QStringLiteral("localJ")) ? row.value(QStringLiteral("localJ")) : row.value(QStringLiteral("basePoint")),
            QVector3D(0, 0, -40)));

        auto* cmbScalarDirMode = new QComboBox(foldScalarForce);
        cmbScalarDirMode->addItems({
            QStringLiteral("两点连线"),
            QStringLiteral("全局固定"),
            QStringLiteral("作用体局部固定"),
            QStringLiteral("基本体局部固定")
        });
        cmbScalarDirMode->setCurrentIndex(std::clamp(row.value(QStringLiteral("directionMode")).toInt(0), 0, 3));
        MxMotionExt::makeComboCompactShrinkable(cmbScalarDirMode, 4);

        const QString initForceFn = row.value(QStringLiteral("forceFunction")).toString(initExprStr).trimmed();
        auto* cmbScalarInMode = new QComboBox(foldScalarForce);
        cmbScalarInMode->addItems({QStringLiteral("常量"), QStringLiteral("函数")});
        cmbScalarInMode->setCurrentIndex(!initForceFn.isEmpty() ? 1 : 0);
        MxMotionExt::makeComboCompactShrinkable(cmbScalarInMode, 4);

        auto* leScalarMag = makeCalcEdit(initMagVal, QStringLiteral("N"), false, foldScalarForce);
        auto* scalarFnBuilder = new MxUi::MxExprBuilderWidget(
            initForceFn.isEmpty() ? QString::number(initMagVal, 'g', 6) : initForceFn,
            foldScalarForce, QStringLiteral("N"), false);
        attachModelFunctionEditor(scalarFnBuilder);
        scalarFnBuilder->setObjectName("mxCustomForceExpression");
        scalarFnBuilder->setProperty("mxPreferVariables",isCustom);
        cmbScalarInMode->setObjectName("mxScalarForceInput");
        auto* chkScalarActionOnly = new QCheckBox(QStringLiteral("仅作用在基本体"), foldScalarForce);
        chkScalarActionOnly->setChecked(row.value(QStringLiteral("actionOnly")).toBool(false));

        foldScalarForce->addRow(QStringLiteral("基本体:"), cmbScalarBodyJ);
        foldScalarForce->addRow(ptScalarBase);
        foldScalarForce->addRow(QStringLiteral("方向模式:"), cmbScalarDirMode);
        foldScalarForce->addRow(QStringLiteral("输入模式:"), cmbScalarInMode);
        foldScalarForce->addRow(QStringLiteral("载荷大小:"), leScalarMag);
        foldScalarForce->addRow(scalarFnBuilder);
        foldScalarForce->addRow(chkScalarActionOnly);
        panel->addSection(foldScalarForce);

        // 10. 标量力矩
        auto* foldScalarTorque = new MechMainWindow::FoldSection(QStringLiteral("标量力矩"), panel->bodyWidget());
        auto* cmbTorqueBodyJ = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"), initBaseBody, false, foldScalarTorque);
        auto* ptTorqueBase = new MxUi::MxPointPickerWidget(QStringLiteral("基本点"), QStringLiteral("模型拾取"), foldScalarTorque);
        ptTorqueBase->setCoordinate(ptScalarBase->coordinate());

        auto* cmbTorqueAxisMode = new QComboBox(foldScalarTorque);
        cmbTorqueAxisMode->addItems({
            QStringLiteral("两点连线"),
            QStringLiteral("全局固定轴"),
            QStringLiteral("作用体固定轴"),
            QStringLiteral("基本体固定轴")
        });
        int initTorqueAxisIdx = 0;
        if (row.value(QStringLiteral("axisMode")).isDouble())
            initTorqueAxisIdx = std::clamp(row.value(QStringLiteral("axisMode")).toInt(0), 0, 3);
        else if (row.value(QStringLiteral("axisMode")).toString() == QLatin1String("FixedAxis"))
            initTorqueAxisIdx = 1;
        cmbTorqueAxisMode->setCurrentIndex(initTorqueAxisIdx);
        MxMotionExt::makeComboCompactShrinkable(cmbTorqueAxisMode, 4);

        auto* dirTorqueAxis = new MxUi::MxDirectionPickerWidget(QStringLiteral("固定轴方向"), false, QString(), QString(), foldScalarTorque);
        dirTorqueAxis->setDirection(readVec3Json(
            row.contains(QStringLiteral("fixedAxis")) ? row.value(QStringLiteral("fixedAxis")) : row.value(QStringLiteral("direction")),
            QVector3D(0, 0, 1)));

        const QString initTorqueFn = row.value(QStringLiteral("torqueFunction")).toString(initExprStr).trimmed();
        auto* cmbTorqueInMode = new QComboBox(foldScalarTorque);
        cmbTorqueInMode->addItems({QStringLiteral("常量"), QStringLiteral("函数")});
        cmbTorqueInMode->setCurrentIndex(!initTorqueFn.isEmpty() ? 1 : 0);
        MxMotionExt::makeComboCompactShrinkable(cmbTorqueInMode, 4);

        auto* leTorqueMag = makeCalcEdit(initMagVal, QStringLiteral("N·mm"), false, foldScalarTorque);
        auto* torqueFnBuilder = new MxUi::MxExprBuilderWidget(
            initTorqueFn.isEmpty() ? QString::number(initMagVal, 'g', 6) : initTorqueFn,
            foldScalarTorque, QStringLiteral("N·mm"), false);
        attachModelFunctionEditor(torqueFnBuilder);
        auto* chkTorqueActionOnly = new QCheckBox(QStringLiteral("仅作用在基本体"), foldScalarTorque);
        chkTorqueActionOnly->setChecked(row.value(QStringLiteral("actionOnly")).toBool(false));

        foldScalarTorque->addRow(QStringLiteral("基本体:"), cmbTorqueBodyJ);
        foldScalarTorque->addRow(ptTorqueBase);
        foldScalarTorque->addRow(QStringLiteral("轴模式:"), cmbTorqueAxisMode);
        foldScalarTorque->addRow(dirTorqueAxis);
        foldScalarTorque->addRow(QStringLiteral("输入模式:"), cmbTorqueInMode);
        foldScalarTorque->addRow(QStringLiteral("力矩大小:"), leTorqueMag);
        foldScalarTorque->addRow(torqueFnBuilder);
        foldScalarTorque->addRow(chkTorqueActionOnly);
        panel->addSection(foldScalarTorque);

        // 11. 三点力 / 三点力矩
        auto* foldTriPoint = new MechMainWindow::FoldSection(QStringLiteral("三点力"), panel->bodyWidget());
        auto* cmbOriginBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"),
            row.value(QStringLiteral("originBodyId")).toInt(-1), false, foldTriPoint);
        auto* cmbTargetBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ReferenceAux, QStringLiteral("大地"),
            row.value(QStringLiteral("targetBodyId")).toInt(-1), false, foldTriPoint);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbOriginBody, cmbTargetBody);

        auto* ptTriOrigin = new MxUi::MxPointPickerWidget(QStringLiteral("出发点"), QStringLiteral("模型拾取"), foldTriPoint);
        ptTriOrigin->setCoordinate(readVec3Json(
            row.contains(QStringLiteral("localOrigin")) ? row.value(QStringLiteral("localOrigin")) : row.value(QStringLiteral("originPoint")),
            QVector3D(0, 0, 0)));
        auto* ptTriTarget = new MxUi::MxPointPickerWidget(QStringLiteral("目标点"), QStringLiteral("模型拾取"), foldTriPoint);
        ptTriTarget->setCoordinate(readVec3Json(
            row.contains(QStringLiteral("localTarget")) ? row.value(QStringLiteral("localTarget")) : row.value(QStringLiteral("targetPoint")),
            QVector3D(0, 0, -50)));

        const QString initTriFn = !initForceFn.isEmpty() ? initForceFn : initTorqueFn;
        auto* cmbTriInMode = new QComboBox(foldTriPoint);
        cmbTriInMode->addItems({QStringLiteral("常量"), QStringLiteral("函数")});
        cmbTriInMode->setCurrentIndex(!initTriFn.isEmpty() ? 1 : 0);
        MxMotionExt::makeComboCompactShrinkable(cmbTriInMode, 4);

        auto* lblTriMag = new QLabel(QStringLiteral("载荷大小:"), foldTriPoint);
        auto* leTriMag  = makeCalcEdit(initMagVal, QStringLiteral("N"), false, foldTriPoint);
        auto* triFnBuilder = new MxUi::MxExprBuilderWidget(
            initTriFn.isEmpty() ? QString::number(initMagVal, 'g', 6) : initTriFn,
            foldTriPoint, QStringLiteral("N"), false);
        attachModelFunctionEditor(triFnBuilder);

        foldTriPoint->addRow(QStringLiteral("出发体:"), cmbOriginBody);
        foldTriPoint->addRow(ptTriOrigin);
        foldTriPoint->addRow(QStringLiteral("目标体:"), cmbTargetBody);
        foldTriPoint->addRow(ptTriTarget);
        foldTriPoint->addRow(QStringLiteral("输入模式:"), cmbTriInMode);
        foldTriPoint->addRow(lblTriMag, leTriMag);
        foldTriPoint->addRow(triFnBuilder);
        panel->addSection(foldTriPoint);

        // 12. 前处理速度与间隙载荷曲线
        auto* foldVelLaw = new MechMainWindow::FoldSection(QStringLiteral("前处理速度与间隙载荷曲线"), panel->bodyWidget());
        const QJsonObject rawFLawObj = row.value(QStringLiteral("velocityCurve")).isObject()
            ? row.value(QStringLiteral("velocityCurve")).toObject()
            : row.value(QStringLiteral("velocityCurveLaw")).toObject();
        const auto initFLaw = MxMotionExt::ForceVelocityCurveLaw::fromJson(rawFLawObj);

        auto* chkForceVelLaw = new QCheckBox(QStringLiteral("启用速度与间隙曲线本构"), foldVelLaw);
        chkForceVelLaw->setObjectName(QStringLiteral("mxForceVelLawChk"));
        chkForceVelLaw->setChecked(initFLaw.enabled);
        foldVelLaw->addRow(chkForceVelLaw);

        auto* velLoadBody = new QWidget(foldVelLaw);
        auto* vlLay = new QVBoxLayout(velLoadBody);
        vlLay->setContentsMargins(0, 2, 0, 2);
        vlLay->setSpacing(6);

        auto* polRow = new QHBoxLayout();
        polRow->setContentsMargins(0, 0, 0, 0);
        polRow->setSpacing(4);
        auto* cmbVelPolarity = new QComboBox(velLoadBody);
        cmbVelPolarity->addItem(QStringLiteral("推斥缓冲为正 · 压缩 v > 0"),
                                static_cast<int>(MxMotionExt::ForceVelocityCurveLaw::Polarity::RepulsionPositive));
        cmbVelPolarity->addItem(QStringLiteral("拉合吸引为正 · 拉远 v > 0"),
                                static_cast<int>(MxMotionExt::ForceVelocityCurveLaw::Polarity::TensionPositive));
        cmbVelPolarity->setCurrentIndex(
            initFLaw.polarity == MxMotionExt::ForceVelocityCurveLaw::Polarity::TensionPositive ? 1 : 0);
        MxMotionExt::makeComboCompactShrinkable(cmbVelPolarity, 4);
        polRow->addWidget(new QLabel(QStringLiteral("载荷极性:"), velLoadBody), 0);
        polRow->addWidget(cmbVelPolarity, 1);
        vlLay->addLayout(polRow);

        auto* velRefRow = new QWidget(velLoadBody);
        auto* refLay = new QHBoxLayout(velRefRow);
        refLay->setContentsMargins(0, 0, 0, 0);
        refLay->setSpacing(4);
        auto* cmbVelRefBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"), initFLaw.refBodyId, false, velRefRow);
        refLay->addWidget(new QLabel(QStringLiteral("参考运动体:"), velRefRow), 0);
        refLay->addWidget(cmbVelRefBody, 1);
        vlLay->addWidget(velRefRow);

        auto* chkIncludeBaseMag = new QCheckBox(QStringLiteral("叠加基础常值载荷幅值"), velLoadBody);
        chkIncludeBaseMag->setChecked(initFLaw.includeBaseMagnitude);
        vlLay->addWidget(chkIncludeBaseMag);

        auto* forceVelEditor = new MxMotionExt::VelocityCurveMiniEditorWidget(
            QStringLiteral("载荷—相对速度特性"),
            QStringLiteral("相对速度 / mm/s"),
            QStringLiteral("载荷 / N"),
            MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::LoadVsRelVelocity,
            velLoadBody);
        forceVelEditor->setCurve(initFLaw.loadVsRelVelCurve);
        vlLay->addWidget(forceVelEditor);

        auto* gapRow = new QHBoxLayout();
        gapRow->setContentsMargins(0, 2, 0, 0);
        gapRow->setSpacing(4);
        auto* cmbGapAxisMode = new QComboBox(velLoadBody);
        cmbGapAxisMode->addItem(QStringLiteral("当前间距 d / mm"), false);
        cmbGapAxisMode->addItem(QStringLiteral("压缩行程 s=d0-d / mm"), true);
        cmbGapAxisMode->setCurrentIndex(initFLaw.gapCurveUsesStroke ? 1 : 0);
        MxMotionExt::makeComboCompactShrinkable(cmbGapAxisMode, 4);
        gapRow->addWidget(new QLabel(QStringLiteral("距离横轴:"), velLoadBody), 0);
        gapRow->addWidget(cmbGapAxisMode, 1);
        vlLay->addLayout(gapRow);

        auto* forceGapEditor = new MxMotionExt::VelocityCurveMiniEditorWidget(
            QStringLiteral("载荷—间隙与行程特性"),
            initFLaw.gapCurveUsesStroke ? QStringLiteral("行程 s / mm") : QStringLiteral("间距 d / mm"),
            QStringLiteral("载荷 / N"),
            MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::LoadVsGapOrStroke,
            velLoadBody);
        forceGapEditor->setAllowAbsToggle(false);
        forceGapEditor->setCurve(initFLaw.loadVsGapCurve);
        vlLay->addWidget(forceGapEditor);

        auto* lblFormula = new QLabel(QStringLiteral("自定义运动状态公式 Fs / N:"), velLoadBody);
        lblFormula->setStyleSheet(QStringLiteral("font-weight: 600; color: %1;").arg(MxFunctions::UiPalette::textHex()));
        auto* edtStateFormula = new QLineEdit(initFLaw.stateFormula, velLoadBody);
        edtStateFormula->setMinimumWidth(50);
        edtStateFormula->setPlaceholderText(QStringLiteral("可选: 如 curve_d(stroke)*v_rel*abs(v_rel) + 0.02*acc_i"));
        edtStateFormula->setToolTip(QStringLiteral(
            "内置状态变量: d 两点间距, stroke 相对行程, v_rel 相对速度, dz_i / vz_i / az_i 动作体 Z 向位移速度加速度, acc_i, g_i\n"
            "内置查表函数: curve_v(v_rel), curve_d(stroke)"));
        auto* lblStateFormulaStatus = new QLabel(velLoadBody);
        lblStateFormulaStatus->setWordWrap(true);
        lblStateFormulaStatus->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::textHex()));
        lblStateFormulaStatus->setVisible(false);
        vlLay->addWidget(lblFormula);
        vlLay->addWidget(edtStateFormula);
        vlLay->addWidget(lblStateFormulaStatus);

        velLoadBody->setVisible(initFLaw.enabled);
        foldVelLaw->addRow(velLoadBody);
        panel->addSection(foldVelLaw);

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto updateStateFormulaHint = [=] {
            const QString src = edtStateFormula->text().trimmed();
            if (src.isEmpty())
            {
                lblStateFormulaStatus->clear();
                lblStateFormulaStatus->setVisible(false);
                return;
            }
            MxMotionExt::VelocityStateExpr checker;
            QString err;
            if (checker.compile(src, &err))
            {
                lblStateFormulaStatus->setText(QStringLiteral("语法正确"));
                lblStateFormulaStatus->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(MxFunctions::UiPalette::successHex()));
                lblStateFormulaStatus->setVisible(true);
            }
            else
            {
                lblStateFormulaStatus->setText(err.isEmpty() ? QStringLiteral("状态公式语法错误") : err);
                lblStateFormulaStatus->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::errorHex()));
                lblStateFormulaStatus->setVisible(true);
            }
        };
        updateStateFormulaHint();

        // 面选择和手动输入共用作用体控件。仅在两种定义方式之间切换时交换草稿，
        // 其余手动参数由原控件保留，避免写入形心后丢失坐标、单位或几何引用。
        struct FaceDraft {
            bool active;
            int manualBody, faceBody;
            QJsonObject pointRef;
        };
        auto draft=std::make_shared<FaceDraft>(FaceDraft{
            row.contains("pressureFace"),initActBody,pressureRef->isEmpty()?-1:initActBody,{}});
        auto usesPickedFace=[=]{return cmbLoadType->currentData()=="Pressure" ||
                (cmbLoadType->currentData()=="Aerodynamic" && aeroAreaMode->currentIndex()==1);};
        auto syncForceTypeUi = [=] {
            const QString lk = cmbLoadType->currentData().toString();
            const bool isPressure=lk=="Pressure";
            const bool isAero=lk=="Aerodynamic";
            const bool faceMode=usesPickedFace();
            if(draft->active!=faceMode) {
                draft->active=faceMode;
                if(faceMode) {
                    ptAction->deactivatePick();
                    draft->manualBody=comboInt(cmbActionBody,-1);
                    const auto item=m_motionDoc.entity(*activeCol,*activeId);
                    draft->pointRef=item.value("cadReferences").toObject().value("actionPoint").toObject();
                } else pressurePick->deactivatePick();
                if(!cmbActionBody->setBodyId(faceMode?draft->faceBody:draft->manualBody,false))
                    cmbActionBody->setBodyId(-1,false);
            }
            foldBasic->setRowVisible(aeroAreaMode,isAero);
            foldBasic->refreshLayout();
            air->setVisible(isAero);
            air->setRowVisible(area,!faceMode);
            air->setRowVisible(windFn,windMode->currentIndex()==1);
            const bool table=coeffMode->currentIndex()==1;
            air->setRowVisible(coeffTable,table);air->setRowVisible(polarTools,table);
            air->setRowVisible(lift,!table);air->setRowVisible(drag,!table);
            air->refreshLayout();
            foldPressure->setTitle(isAero?"参考面":"平面均布压力");
            pressureFlip->setText(isAero?"反转升力参考法向":"反向（沿面法向）");
            pressureFlip->setToolTip(isAero?"默认使用所选面的外法向，随刚体转动。":"正压力默认沿面法向反向。");
            foldPressure->setVisible(faceMode);
            foldPressure->setRowVisible(pressureMode,isPressure);
            foldPressure->setRowVisible(pressureValue,isPressure && pressureMode->currentIndex()==0);
            foldPressure->setRowVisible(pressureFn,isPressure && pressureMode->currentIndex()==1);
            foldPressure->refreshLayout();
            foldTarget->setRowVisible(ptAction,!faceMode);
            foldTarget->setRowVisible(pointMode,lk=="Force" && !chkForceVelLaw->isChecked());
            cmbActionBody->setEnabled(!faceMode);
            foldTarget->refreshLayout();
            const bool isVecF   = (lk == QLatin1String("Force"));
            const bool isVecT   = (lk == QLatin1String("Torque"));
            const bool isBush   = (lk == QLatin1String("Bushing"));
            const bool isScF    = (lk == QLatin1String("ScalarForce"));
            const bool isScT    = (lk == QLatin1String("ScalarTorque"));
            const bool isTriF   = (lk == QLatin1String("TriForce"));
            const bool isTriT   = (lk == QLatin1String("TriTorque"));
            const bool isTri    = isTriF || isTriT;
            const bool isTorque = isVecT || isScT || isTriT;

            lblActionBody->setText(isTri ? QStringLiteral("应用体:") : QStringLiteral("作用体:"));

            // 方向定义：矢量力/力矩、衬套主轴、或标量力非两点连线时显示
            foldDirection->setTitle(isAero?"升力参考法向 · 随体":"方向定义");
            const bool showDir = (isAero && !faceMode) || isVecF || isVecT || isBush || (isScF && cmbScalarDirMode->currentIndex() != 0);
            foldDirection->setVisible(showDir);
            foldDirection->setRowVisible(cmbDirMode, isVecF || isVecT);
            foldDirection->refreshLayout();

            foldBaseBody->setVisible(isBush);
            const bool applyOff = (cmbBaseOffset->currentIndex() == 1);
            for (int i = 0; i < 3; ++i)
                bushOffset[i]->setEnabled(applyOff);

            foldMagnitude->setVisible(isVecF || isVecT);
            const QString vecUnit = isTorque ? QStringLiteral("N·mm") : QStringLiteral("N");
            lblVecMag->setText(isTorque ? QStringLiteral("力矩大小:") : QStringLiteral("大小数值:"));
            leVecMag->setUnit(vecUnit);
            vecExprBuilder->setUnit(vecUnit, false);
            const bool vecIsExpr = (cmbMagMode->currentData().toString() == QLatin1String("Expression"));
            foldMagnitude->setRowVisible(leVecMag, !vecIsExpr);
            foldMagnitude->setRowVisible(vecExprBuilder, vecIsExpr);
            foldMagnitude->refreshLayout();

            foldStiffness->setVisible(isBush);
            foldDamping->setVisible(isBush);
            foldPreload->setVisible(isBush);

            foldScalarForce->setVisible(isScF);
            const bool scFIsFn = (cmbScalarInMode->currentIndex() == 1);
            foldBasic->refreshLayout();
            foldScalarForce->setRowVisible(ptScalarBase, cmbScalarDirMode->currentIndex() == 0);
            foldScalarForce->setRowVisible(leScalarMag, !scFIsFn);
            foldScalarForce->setRowVisible(scalarFnBuilder, scFIsFn);
            foldScalarForce->refreshLayout();

            foldScalarTorque->setVisible(isScT);
            const bool scTIsFn = (cmbTorqueInMode->currentIndex() == 1);
            foldScalarTorque->setRowVisible(ptTorqueBase, cmbTorqueAxisMode->currentIndex() == 0);
            foldScalarTorque->setRowVisible(dirTorqueAxis, cmbTorqueAxisMode->currentIndex() != 0);
            foldScalarTorque->setRowVisible(leTorqueMag, !scTIsFn);
            foldScalarTorque->setRowVisible(torqueFnBuilder, scTIsFn);
            foldScalarTorque->refreshLayout();

            foldTriPoint->setVisible(isTri);
            foldTriPoint->setTitle(isTriT ? QStringLiteral("三点力矩") : QStringLiteral("三点力"));
            lblTriMag->setText(isTriT ? QStringLiteral("力矩大小:") : QStringLiteral("载荷大小:"));
            leTriMag->setUnit(vecUnit);
            triFnBuilder->setUnit(vecUnit, false);
            const bool triIsFn = (cmbTriInMode->currentIndex() == 1);
            foldTriPoint->setRowVisible(leTriMag, !triIsFn);
            foldTriPoint->setRowVisible(triFnBuilder, triIsFn);
            foldTriPoint->refreshLayout();

            const bool supportsVelCurve = isVecF || isScF || isTriF;
            foldVelLaw->setVisible(supportsVelCurve);
            velRefRow->setVisible(isVecF);
            velLoadBody->setVisible(chkForceVelLaw->isChecked());
            forceGapEditor->setAxisLabels(
                cmbGapAxisMode->currentData().toBool() ? QStringLiteral("行程 s / mm") : QStringLiteral("间距 d / mm"),
                QStringLiteral("载荷 / N"));
            foldVelLaw->refreshLayout();
        };

        auto syncForceViewportHighlights = [=] {
            const QString lk = cmbLoadType->currentData().toString();
            const int bAct = comboInt(cmbActionBody, -1);
            int bRef = -1;
            int bExtraRef = -1;
            std::vector<MxRender::TransientPointMarker3D> pts;
            std::vector<MxRender::TransientDirectionMarker3D> dirs;

            // 1:1 原版 mMotionVectorForcePanel ("vectorForcePoint" / "scalarForcePointI" / "threePointForcePointI" = pointA RGB(255,128,0) 10px 圆盘)：
            // 面板编辑态始终与三维力/力矩/衬套符号协同显示，且随 ptAction / ptScalarBase / ptTriOrigin / ptTriTarget 激活切换自动互换拾取高亮与临时高亮
            if(lk=="Pressure" || (lk=="Aerodynamic" && aeroAreaMode->currentIndex()==1)) {
                const auto item=m_motionDoc.entity(*activeCol,*activeId);
                const auto area=item.value("pressureAreaMm2").toDouble();
                if(area>0.) {
                    const auto center=readVec3Json(item.value("actionPoint"));
                    const auto axis=readVec3Json(item.value("direction"));
                    pts.push_back({center,QColor(255,128,0),5.0f});
                    dirs.push_back({center,center+axis*float(std::sqrt(area)*.35),QColor(20,128,210),false});
                }
            } else pts.push_back({ptAction->coordinate(), QColor(255, 128, 0), 5.0f});

            if (lk == QLatin1String("Bushing"))
            {
                bRef = comboInt(cmbBushBase, -1);
            }
            else if (lk == QLatin1String("ScalarForce"))
            {
                bRef = comboInt(cmbScalarBodyJ, -1);
                pts.push_back({ptScalarBase->coordinate(), QColor(255, 0, 255), 5.0f});
            }
            else if (lk == QLatin1String("ScalarTorque"))
            {
                bRef = comboInt(cmbTorqueBodyJ, -1);
                pts.push_back({ptTorqueBase->coordinate(), QColor(255, 0, 255), 5.0f});
            }
            else if (lk == QLatin1String("TriForce") || lk == QLatin1String("TriTorque"))
            {
                bRef = comboInt(cmbOriginBody, -1);
                bExtraRef = comboInt(cmbTargetBody, -1);
                pts.push_back({ptTriOrigin->coordinate(), QColor(255, 0, 255), 5.0f});
                pts.push_back({ptTriTarget->coordinate(), QColor(0, 180, 255), 5.0f});
                // 1:1 原版 mMotionVectorForcePanel：三点力/三点力矩在出发点与目标点之间绘制绿色方向参考圆柱
                const QVector3D d = ptTriTarget->coordinate() - ptTriOrigin->coordinate();
                if (d.lengthSquared() > 1e-6f)
                    dirs.push_back({ptTriOrigin->coordinate(), ptTriTarget->coordinate(), QColor(0, 128, 0), false});
            }
            else
            {
                if (chkForceVelLaw->isChecked())
                    bRef = comboInt(cmbVelRefBody, -1);
            }

            highlightDualBodiesInViewport(bAct, bRef, QColor(255, 0, 0), QColor(0, 0, 255), bExtraRef);
            setPanelTransientMarkers(pts, dirs);
        };

        auto commitForceLive = [=] {
            const QString lk = cmbLoadType->currentData().toString();
            const QString dstCol = targetCollectionForLoadKey(lk);
            QJsonObject prev = m_motionDoc.entity(*activeCol, *activeId);
            if (prev.isEmpty()) prev = row;

            // 同一对象切换类型只提交一次。被其他函数或测量引用的载荷须先处理引用。
            const bool migrate=dstCol!=*activeCol;
            auto oldKey=resolveLoadKeyFromRecord(*activeCol,prev);
            const bool sameForce=(lk=="Force" || lk=="Pressure") && (oldKey=="Force" || oldKey=="Pressure");
            if(migrate || (lk!=oldKey && !sameForce)) {
                auto refs=MotionOcc::expressionDependents(m_motionDoc,*activeCol,*activeId);
                if(!refs.isEmpty()) {
                    QSignalBlocker guard(cmbLoadType);
                    cmbLoadType->setCurrentIndex(cmbLoadType->findData(oldKey));
                    syncForceTypeUi();
                    updateAlarm(QString("该载荷仍被 %1 引用。切换类型前请先修改引用。").arg(refs.join("、")));
                    return;
                }
            }
            if(migrate) {
                auto target=buildDefaultEntityObject(dstCol,lk);
                target["id"]=*activeId;
                for(auto key:{"name","enabled"}) if(prev.contains(key)) target[key]=prev.value(key);
                prev=target;
            }
            QJsonObject updated = prev;
            // 类型迁移和速度律开关与力参数一起提交。默认世界固定沿用旧文档省略键。
            if (lk=="Force" && !chkForceVelLaw->isChecked() && pointMode->currentData().toString()=="BodyFixed")
                updated["actionPointMode"]="BodyFixed";
            else
                updated.remove("actionPointMode");
            const int actBody = comboInt(cmbActionBody, -1);

            MxMotionExt::ForceVelocityCurveLaw fLaw;
            fLaw.enabled = chkForceVelLaw->isChecked();
            fLaw.polarity = static_cast<MxMotionExt::ForceVelocityCurveLaw::Polarity>(cmbVelPolarity->currentData().toInt());
            fLaw.refBodyId = comboInt(cmbVelRefBody, -1);
            fLaw.includeBaseMagnitude = chkIncludeBaseMag->isChecked();
            fLaw.gapCurveUsesStroke = cmbGapAxisMode->currentData().toBool();
            if(fLaw.enabled && (!forceVelEditor->tableValid() || !forceGapEditor->tableValid())) return;
            fLaw.loadVsRelVelCurve = forceVelEditor->curve();
            fLaw.loadVsGapCurve = forceGapEditor->curve();
            fLaw.stateFormula = edtStateFormula->text().trimmed();
            const QJsonObject fLawJson = fLaw.toJson();

            QString pressureIssue;
            updated.remove("aerodynamics");
            const bool aeroFace=lk=="Aerodynamic" && aeroAreaMode->currentIndex()==1;
            if(lk=="Aerodynamic") {
                for(auto* input:{density,area,airX,airY,airZ,lift,drag})
                    if(!input->isHidden() && !input->isValid()) {
                        updateAlarm("请检查来流速度、密度、面积及气动系数的单位和数值。");return;
                    }
                QJsonObject cfg{{"densityKgM3",density->value()},
                    {"windMS",QJsonObject{{"x",airX->value()},{"y",airY->value()},{"z",airZ->value()}}},
                    {"windScale",windMode->currentIndex()==1?windFn->expression().trimmed():QString("1")},{"referenceAreaM2",area->value()},
                    {"cl",lift->value()},{"cd",drag->value()}};
                if(coeffMode->currentIndex()==1) {
                    QJsonArray table;
                    if(coeffTable->rowCount()<2) {updateAlarm("系数表至少需要两个不同的攻角。");return;}
                    for(int i=0;i<coeffTable->rowCount();++i) {
                        QJsonArray line;
                        for(int j=0;j<3;++j) {
                            const auto* cell=coeffTable->item(i,j);
                            double number=0;
                            if(!cell || !MotionOcc::parsePhysicalValue(cell->text(),j==0?"°":"1",number,pressureIssue)) {
                                updateAlarm(QString("气动系数表第 %1 行第 %2 列无效。").arg(i+1).arg(j+1)+pressureIssue);
                                return;
                            }
                            line.append(number);
                        }
                        table.append(line);
                    }
                    cfg["polar"]=table;
                }
                updated["loadType"]="Aerodynamic";updated["aerodynamics"]=cfg;
                updated["bodyId"]=actBody;updated["actionBodyId"]=actBody;
                updated["directionMode"]="BodyFixed";updated["magnitudeMode"]="Constant";
                updated["magnitude"]=0.;updated["expression"]="";
                for(auto key:{"pressureMPa","pressureExpression","pressureFace","pressureReverse","pressureAreaMm2",
                        "velocityCurve","velocityCurveLaw"}) updated.remove(key);
                if(aeroFace) {
                    updated.remove("cadReferences");
                    updated["pressureFace"]=*pressureRef;updated["pressureReverse"]=pressureFlip->isChecked();
                    if(!m_host.assemblyDoc || !MxMotionCore::applyPlanarPressure(*m_host.assemblyDoc,m_motionDoc,updated,pressureIssue)) {
                        if(pressureIssue.isEmpty()) pressureIssue="请打开装配并选择一个平面。";
                        updated.remove("pressureAreaMm2");
                    }
                    pressureReport(updated,pressureIssue);
                } else {
                    updated["actionPoint"]=makeVec3Json(ptAction->coordinate());
                    updated["origin"]=updated["actionPoint"];
                    updated["direction"]=makeVec3Json(dirForce->direction());
                }
                if(pressureIssue.isEmpty())aeroReport(updated);
                else airSummary->setText(pressureIssue);
            } else if(lk=="Pressure") {
                updated["loadType"]="Force";
                updated["bodyId"]=actBody;
                updated["actionBodyId"]=actBody;
                updated["pressureFace"]=*pressureRef;
                updated["pressureMPa"]=pressureValue->value();
                updated["pressureReverse"]=pressureFlip->isChecked();
                updated["magnitudeMode"]=pressureMode->currentData().toString();
                if(pressureMode->currentIndex()==1) updated["pressureExpression"]=pressureFn->expression().trimmed();
                else updated.remove("pressureExpression");
                for(auto key:{"cadReferences","velocityCurve","velocityCurveLaw"}) updated.remove(key);
                if(!m_host.assemblyDoc || !MxMotionCore::applyPlanarPressure(*m_host.assemblyDoc,m_motionDoc,updated,pressureIssue)) {
                    if(pressureIssue.isEmpty()) pressureIssue="请先打开对应的装配。";
                    // 草稿允许保留所选面和公式，缺少有效几何时禁止携带上一载荷求解。
                    updated.remove("pressureAreaMm2");
                    updated["magnitude"]=0.;
                    updated["expression"]="";
                }
                pressureReport(updated,pressureIssue);
            } else if (dstCol == QLatin1String("vectorForces"))
            {
                for(auto key:{"pressureFace","pressureMPa","pressureExpression","pressureAreaMm2","pressureReverse"})
                    updated.remove(key);
                updated[QStringLiteral("loadType")]      = lk;
                updated[QStringLiteral("bodyId")]        = actBody;
                updated[QStringLiteral("actionBodyId")]  = actBody;
                updated[QStringLiteral("actionPoint")]   = makeVec3Json(ptAction->coordinate());
                updated[QStringLiteral("origin")]        = makeVec3Json(ptAction->coordinate());
                updated[QStringLiteral("direction")]     = makeVec3Json(dirForce->direction());
                updated[QStringLiteral("directionMode")] = cmbDirMode->currentData().toString();

                if (lk == QLatin1String("Bushing"))
                {
                    updated[QStringLiteral("baseBodyId")]     = comboInt(cmbBushBase, -1);
                    updated[QStringLiteral("reactionBodyId")] = comboInt(cmbBushBase, -1);
                    const bool applyOff = (cmbBaseOffset->currentIndex() == 1);
                    updated[QStringLiteral("applyOffset")] = applyOff;
                    updated[QStringLiteral("offset")] = applyOff
                        ? makeVec3Json(bushOffset[0]->value(), bushOffset[1]->value(), bushOffset[2]->value())
                        : makeVec3Json(0.0, 0.0, 0.0);
                    updated[QStringLiteral("stiffness")] = makeJsonArray6(bushK);
                    updated[QStringLiteral("damping")]   = makeJsonArray6(bushC);
                    updated[QStringLiteral("translationalStiffness")] = makeJsonArray3(bushK[0]->value(), bushK[1]->value(), bushK[2]->value());
                    updated[QStringLiteral("rotationalStiffness")]    = makeJsonArray3(bushK[3]->value(), bushK[4]->value(), bushK[5]->value());
                    updated[QStringLiteral("translationalDamping")]   = makeJsonArray3(bushC[0]->value(), bushC[1]->value(), bushC[2]->value());
                    updated[QStringLiteral("rotationalDamping")]      = makeJsonArray3(bushC[3]->value(), bushC[4]->value(), bushC[5]->value());
                    updated[QStringLiteral("preloadForce")]  = makeJsonArray3(bushPreF[0]->value(), bushPreF[1]->value(), bushPreF[2]->value());
                    updated[QStringLiteral("preloadTorque")] = makeJsonArray3(bushPreT[0]->value(), bushPreT[1]->value(), bushPreT[2]->value());
                }
                else
                {
                    const bool isExpr = (cmbMagMode->currentData().toString() == QLatin1String("Expression"));
                    updated[QStringLiteral("magnitudeMode")] = cmbMagMode->currentData().toString();
                    updated[QStringLiteral("magnitude")]     = leVecMag->value();
                    updated[QStringLiteral("expression")]    = (isExpr)
                        ? vecExprBuilder->expression() : QString();
                    if (lk == QLatin1String("Force"))
                    {
                        updated[QStringLiteral("velocityCurve")]    = fLawJson;
                        updated[QStringLiteral("velocityCurveLaw")] = fLawJson;
                    }
                }
            }
            else if (dstCol == QLatin1String("scalarForces"))
            {
                updated[QStringLiteral("bodyIId")]        = actBody;
                updated[QStringLiteral("bodyJId")]        = comboInt(cmbScalarBodyJ, -1);
                updated[QStringLiteral("localI")]         = makeVec3Json(ptAction->coordinate());
                updated[QStringLiteral("localJ")]         = makeVec3Json(ptScalarBase->coordinate());
                updated[QStringLiteral("directionMode")]  = cmbScalarDirMode->currentIndex();
                updated[QStringLiteral("fixedDirection")] = makeVec3Json(dirForce->direction());
                updated[QStringLiteral("magnitude")]      = leScalarMag->value();
                const bool useFn = (cmbScalarInMode->currentIndex() == 1);
                updated["magnitudeMode"]=useFn ? "Expression" : "Constant";
                const QString fn = (useFn) ? scalarFnBuilder->expression() : QString();
                updated[QStringLiteral("forceFunction")]  = fn;
                updated[QStringLiteral("expression")]     = fn;
                updated[QStringLiteral("actionOnly")]     = chkScalarActionOnly->isChecked();
                updated[QStringLiteral("velocityCurve")]    = fLawJson;
                updated[QStringLiteral("velocityCurveLaw")] = fLawJson;
            }
            else if (dstCol == QLatin1String("scalarTorques"))
            {
                updated[QStringLiteral("bodyIId")]        = actBody;
                updated[QStringLiteral("bodyJId")]        = comboInt(cmbTorqueBodyJ, -1);
                updated[QStringLiteral("localI")]         = makeVec3Json(ptAction->coordinate());
                updated[QStringLiteral("localJ")]         = makeVec3Json(ptTorqueBase->coordinate());
                updated[QStringLiteral("axisMode")]       = cmbTorqueAxisMode->currentIndex();
                updated[QStringLiteral("fixedAxis")]      = makeVec3Json(dirTorqueAxis->direction());
                updated[QStringLiteral("magnitude")]      = leTorqueMag->value();
                const bool useFn = (cmbTorqueInMode->currentIndex() == 1);
                const QString fn = (useFn) ? torqueFnBuilder->expression() : QString();
                updated[QStringLiteral("torqueFunction")] = fn;
                updated[QStringLiteral("expression")]     = fn;
                updated[QStringLiteral("actionOnly")]     = chkTorqueActionOnly->isChecked();
            }
            else if (dstCol == QLatin1String("threePointForces") || dstCol == QLatin1String("threePointTorques"))
            {
                updated[QStringLiteral("bodyIId")]      = actBody;
                updated[QStringLiteral("originBodyId")] = comboInt(cmbOriginBody, -1);
                updated[QStringLiteral("targetBodyId")] = comboInt(cmbTargetBody, -1);
                updated[QStringLiteral("localI")]       = makeVec3Json(ptAction->coordinate());
                updated[QStringLiteral("actionPoint")]  = makeVec3Json(ptAction->coordinate());
                updated[QStringLiteral("localOrigin")]  = makeVec3Json(ptTriOrigin->coordinate());
                updated[QStringLiteral("originPoint")]  = makeVec3Json(ptTriOrigin->coordinate());
                updated[QStringLiteral("localTarget")]  = makeVec3Json(ptTriTarget->coordinate());
                updated[QStringLiteral("targetPoint")]  = makeVec3Json(ptTriTarget->coordinate());
                updated[QStringLiteral("magnitude")]    = leTriMag->value();
                const bool useFn = (cmbTriInMode->currentIndex() == 1);
                const QString fn = (useFn) ? triFnBuilder->expression() : QString();
                if (dstCol == QLatin1String("threePointForces"))
                {
                    updated[QStringLiteral("forceFunction")]    = fn;
                    updated[QStringLiteral("velocityCurve")]    = fLawJson;
                    updated[QStringLiteral("velocityCurveLaw")] = fLawJson;
                }
                else
                {
                    updated[QStringLiteral("torqueFunction")] = fn;
                }
                updated[QStringLiteral("expression")] = fn;
            }

            if(lk!="Pressure" && !aeroFace) {
                if(dstCol=="vectorForces" && prev.contains("pressureFace") && !draft->pointRef.isEmpty() &&
                   actBody>=0 && actBody==draft->manualBody)
                    updated["cadReferences"]=QJsonObject{{"actionPoint",draft->pointRef}};
                rememberPickedPoint(updated,dstCol=="vectorForces"?"actionPoint":"localI",m_host.assemblyDoc,m_motionDoc,ptAction);
            }
            if (dstCol=="scalarForces" || dstCol=="scalarTorques")
                rememberPickedPoint(updated,"localJ",m_host.assemblyDoc,m_motionDoc,dstCol=="scalarForces"?ptScalarBase:ptTorqueBase);
            if (dstCol=="threePointForces" || dstCol=="threePointTorques") {
                rememberPickedPoint(updated,"localOrigin",m_host.assemblyDoc,m_motionDoc,ptTriOrigin);
                rememberPickedPoint(updated,"localTarget",m_host.assemblyDoc,m_motionDoc,ptTriTarget);
            }
            if(migrate) {
                auto next=m_motionDoc;
                MxMotionCore::MxNextMotionBridge::removeEntity(next,*activeCol,*activeId);
                MxMotionCore::MxNextMotionBridge::upsertEntity(next,dstCol,updated);
                *activeCol=dstCol;
                m_activeEditCollection=dstCol;
                commitMotionDocument(std::move(next),"切换载荷类型");
            } else upsertMotionEntityLive(*activeCol,updated);
            updateAlarm(pressureIssue.isEmpty()?computeEntityValidationIssue(*activeCol,updated):pressureIssue);
            syncForceViewportHighlights();
        };

        auto bindPointAutoBody = [=](MxUi::MxPointPickerWidget* picker, MxMotionBodyPickerWidget* targetCmb) {
            if (!picker || !targetCmb) return;
            connect(picker, &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitForceLive(); });
            connect(picker, &MxUi::MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
                if (m_host.assemblyDoc)
                {
                    const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(*m_host.assemblyDoc, m_motionDoc, hit);
                    if (seed.valid && seed.bodyId >= 0)
                        targetCmb->setBodyId(seed.bodyId, false);
                }
                commitForceLive();
            });
        };
        bindPointAutoBody(ptAction,     cmbActionBody);
        bindPointAutoBody(ptScalarBase, cmbScalarBodyJ);
        bindPointAutoBody(ptTorqueBase, cmbTorqueBodyJ);
        bindPointAutoBody(ptTriOrigin,  cmbOriginBody);
        bindPointAutoBody(ptTriTarget,  cmbTargetBody);

        auto changeLoad=[=]{
            syncForceTypeUi();
            commitForceLive();
            if(usesPickedFace()) pressurePick->activatePick();
            else pressurePick->deactivatePick();
        };
        connect(cmbLoadType,qOverload<int>(&QComboBox::currentIndexChanged),panel,changeLoad);
        connect(aeroAreaMode,qOverload<int>(&QComboBox::currentIndexChanged),panel,changeLoad);
        for(auto* le:{density,area,airX,airY,airZ,lift,drag})
            connect(le,&QLineEdit::editingFinished,panel,commitForceLive);
        connect(windMode,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=]{syncForceTypeUi();commitForceLive();});
        connect(windFn,&MxUi::MxExprBuilderWidget::expressionChanged,panel,commitForceLive);
        connect(coeffMode,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=]{syncForceTypeUi();commitForceLive();});
        connect(coeffTable,&QTableWidget::cellChanged,panel,commitForceLive);
        connect(addPolar,&QPushButton::clicked,panel,[=]{
            int n=coeffTable->currentRow();
            n=n<0?coeffTable->rowCount():n+1;
            coeffTable->insertRow(n);coeffTable->setCurrentCell(n,0);coeffTable->edit(coeffTable->model()->index(n,0));
        });
        connect(deletePolar,&QPushButton::clicked,panel,[=]{
            if(coeffTable->currentRow()<0) return;
            coeffTable->removeRow(coeffTable->currentRow());commitForceLive();
        });
        connect(loadPolar,&QPushButton::clicked,panel,[=]{
            auto path=QFileDialog::getOpenFileName(panel,"导入气动系数表",{},"气动系数 (*.csv *.tsv *.txt)");
            if(path.isEmpty()) return;
            QJsonArray data;
            QString why;
            if(!MotionOcc::readAeroPolar(path,data,why)) {updateAlarm(why);return;}
            setPolar(data);commitForceLive();
        });
        connect(pressurePick,&MxUi::MxTopoPickRowWidget::hitsChanged,panel,[=] {
            if(!usesPickedFace()) return;
            *pressureRef={};
            int body=-1;
            if(m_host.assemblyDoc && pressurePick->hits().size()==1) {
                const auto& hit=pressurePick->hits().front();
                *pressureRef=MxMotionCore::measurementSurfaceReference(*m_host.assemblyDoc,hit);
                for(auto it=m_motionDoc.bodyPartBindings.cbegin();it!=m_motionDoc.bodyPartBindings.cend();++it)
                    if(it.value().contains(int(hit.instanceNodeId))) {body=it.key();break;}
            }
            draft->faceBody=body;
            if(!cmbActionBody->setBodyId(body,false))cmbActionBody->setBodyId(-1,false);
            commitForceLive();
        });
        connect(pressureFlip,&QCheckBox::toggled,panel,[=] {commitForceLive();});
        connect(pressureMode,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=] {syncForceTypeUi();commitForceLive();});
        connect(pressureValue,&QLineEdit::editingFinished,panel,commitForceLive);
        connect(pressureFn,&MxUi::MxExprBuilderWidget::expressionChanged,panel,[=] {commitForceLive();});
        for (MxMotionBodyPickerWidget* bp : {cmbActionBody, cmbBushBase, cmbScalarBodyJ,
                                             cmbTorqueBodyJ, cmbOriginBody, cmbTargetBody, cmbVelRefBody})
        {
            connect(bp, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) {
                syncForceTypeUi();
                commitForceLive();
            });
        }
        // 模式单独切换时只改一个键，避免重新采样作用点或覆盖拾取关联。
        connect(pointMode,qOverload<int>(&QComboBox::activated),panel,[=](int index) {
            if (index<0 || *activeCol!="vectorForces" || *activeCol!=m_activeEditCollection
                || *activeId!=m_activeEditEntityId || cmbLoadType->currentData().toString()!="Force"
                || chkForceVelLaw->isChecked()) return;
            auto item=m_motionDoc.entity(*activeCol,*activeId);
            if (item.isEmpty() || item.value("loadType").toString("Force")!="Force" || item.contains("pressureFace")) return;
            const bool follows=pointMode->itemData(index).toString()=="BodyFixed";
            if ((item.value("actionPointMode")=="BodyFixed")==follows) return;
            if (follows) {
                if (!item.contains("actionPoint")) item["actionPoint"]=makeVec3Json(ptAction->coordinate());
                item["actionPointMode"]="BodyFixed";
            } else item.remove("actionPointMode");
            upsertMotionEntityLive(*activeCol,item,QStringLiteral("修改作用点模式"));
        });
        // 面板未关闭时也同步撤销、重做后的值，避免随后调整幅值时重新写入已撤销的模式。
        if (m_host.undoStack)
            connect(m_host.undoStack,&MxFound::MxUndoStack::stackChanged,panel,[=] {
                if (*activeCol!="vectorForces" || *activeCol!=m_activeEditCollection || *activeId!=m_activeEditEntityId
                    || cmbLoadType->currentData().toString()!="Force" || chkForceVelLaw->isChecked()) return;
                const auto item=m_motionDoc.entity(*activeCol,*activeId);
                if (item.isEmpty() || item.value("loadType").toString("Force")!="Force" || item.contains("pressureFace")) return;
                const QSignalBlocker guard(pointMode);
                pointMode->setCurrentIndex(item.value("actionPointMode")=="BodyFixed" ? 1 : 0);
            });
        for (QComboBox* c : {cmbDirMode, cmbBaseOffset, cmbMagMode,
                             cmbScalarDirMode, cmbScalarInMode,
                             cmbTorqueAxisMode, cmbTorqueInMode,
                             cmbTriInMode, cmbVelPolarity, cmbGapAxisMode})
        {
            connect(c, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
                syncForceTypeUi();
                commitForceLive();
            });
        }
        connect(dirForce,      &MxUi::MxDirectionPickerWidget::directionChanged, panel, [=](const QVector3D&) { commitForceLive(); });
        connect(dirTorqueAxis, &MxUi::MxDirectionPickerWidget::directionChanged, panel, [=](const QVector3D&) { commitForceLive(); });

        for (auto* ed : {leVecMag, leScalarMag, leTorqueMag, leTriMag})
            connect(ed, &QLineEdit::editingFinished, panel, commitForceLive);
        for (int i = 0; i < 6; ++i)
        {
            connect(bushK[i], &QLineEdit::editingFinished, panel, commitForceLive);
            connect(bushC[i], &QLineEdit::editingFinished, panel, commitForceLive);
        }
        for (int i = 0; i < 3; ++i)
        {
            connect(bushOffset[i], &QLineEdit::editingFinished, panel, commitForceLive);
            connect(bushPreF[i],   &QLineEdit::editingFinished, panel, commitForceLive);
            connect(bushPreT[i],   &QLineEdit::editingFinished, panel, commitForceLive);
        }
        for (auto* eb : {vecExprBuilder, scalarFnBuilder, torqueFnBuilder, triFnBuilder})
            connect(eb, &MxUi::MxExprBuilderWidget::expressionChanged, panel, [=](const QString&) { commitForceLive(); });

        connect(chkScalarActionOnly, &QCheckBox::toggled, panel, [=](bool) { commitForceLive(); });
        connect(chkTorqueActionOnly, &QCheckBox::toggled, panel, [=](bool) { commitForceLive(); });
        connect(chkForceVelLaw,      &QCheckBox::toggled, panel, [=](bool) { syncForceTypeUi(); commitForceLive(); });
        connect(chkIncludeBaseMag,   &QCheckBox::toggled, panel, [=](bool) { commitForceLive(); });
        connect(forceVelEditor, &MxMotionExt::VelocityCurveMiniEditorWidget::curveChanged, panel, commitForceLive);
        connect(forceGapEditor, &MxMotionExt::VelocityCurveMiniEditorWidget::curveChanged, panel, commitForceLive);
        connect(edtStateFormula, &QLineEdit::textChanged, panel, [=](const QString&) { updateStateFormulaHint(); });
        connect(edtStateFormula, &QLineEdit::editingFinished, panel, commitForceLive);

        syncForceTypeUi();
        updateAlarm(computeEntityValidationIssue(*activeCol, row));
        syncForceViewportHighlights();

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            m_activePanelPickReceiver = nullptr;
            syncViewportSymbolsAndPostFrame();
        });
        if(initLoadKey=="Aerodynamic") aeroReport(row);
        if(usesPickedFace()) {
            auto check=row;
            QString issue;
            if(m_host.assemblyDoc) MxMotionCore::applyPlanarPressure(*m_host.assemblyDoc,m_motionDoc,check,issue);
            else issue="请先打开对应的装配。";
            pressureReport(check,issue);
            if(pressureRef->isEmpty()) pressurePick->activatePick();
        } else ptAction->activatePick();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 4. 三维实体接触力面板（1:1 还原 mMotionContactPanel）与近邻批量接触面板
    // =========================================================================
    void MxMotionWorkbench::openContactEditorPanel(int contactId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("contacts"), contactId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("contacts");
        m_activeEditEntityId = contactId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("contacts"), m_motionDoc);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑三维接触力"), false);
        panel->setObjectName(QStringLiteral("mMotionContactPanel"));
        panel->setCommitBarVisible(false);

        // 1. 接触对象（使用通用多模式运动体拾取控件，支持三维拾取、模型树选体、未建体零件自动建体与 I<->J 互换）
        auto* foldBodies = new MechMainWindow::FoldSection(QStringLiteral("接触对象"), panel->bodyWidget());
        auto* cmbAction = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("未选择"),
            row.value(QStringLiteral("actionBodyId")).toInt(-1), false, foldBodies);
        auto* cmbBase = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("未选择"),
            row.value(QStringLiteral("baseBodyId")).toInt(-1), false, foldBodies);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbAction, cmbBase, true);
        foldBodies->addRow(QStringLiteral("动作体:"), cmbAction);
        foldBodies->addRow(QStringLiteral("基本体:"), cmbBase);
        panel->addSection(foldBodies);

        // 2. 基本参数
        auto* foldParams = new MechMainWindow::FoldSection(QStringLiteral("基本参数"), panel->bodyWidget());
        const double initExp = row.contains(QStringLiteral("forceExponent"))
            ? row.value(QStringLiteral("forceExponent")).toDouble(1.5)
            : row.value(QStringLiteral("exponent")).toDouble(1.5);
        auto* leStiff = makeCalcEdit(row.value(QStringLiteral("stiffness")).toDouble(100000.0), QStringLiteral("N/mm"), true, foldParams);
        auto* leExp   = makeCalcEdit(initExp, QString(), true, foldParams);
        auto* leDamp  = makeCalcEdit(row.value(QStringLiteral("materialDamping")).toDouble(50.0), QStringLiteral("N·s/mm"), true, foldParams);
        auto* leDmax  = makeCalcEdit(row.value(QStringLiteral("penetrationDepth")).toDouble(0.1), QStringLiteral("mm"), true, foldParams);

        foldParams->addRow(QStringLiteral("刚度:"),     leStiff);
        foldParams->addRow(QStringLiteral("力指数:"),   leExp);
        foldParams->addRow(QStringLiteral("材料阻尼:"), leDamp);
        foldParams->addRow(QStringLiteral("穿透深度:"), leDmax);
        panel->addSection(foldParams);

        // 3. 库仑摩擦
        auto* foldFriction = new MechMainWindow::FoldSection(QStringLiteral("库仑摩擦"), panel->bodyWidget());
        auto* chkFric = new QCheckBox(QStringLiteral("启用摩擦"), foldFriction);
        chkFric->setChecked(row.value(QStringLiteral("frictionEnabled")).toBool(false));
        auto* leMuS = makeCalcEdit(row.value(QStringLiteral("staticFriction")).toDouble(0.20),   QString(), true, foldFriction);
        auto* leMuD = makeCalcEdit(row.value(QStringLiteral("dynamicFriction")).toDouble(0.15),  QString(), true, foldFriction);
        auto* leVs  = makeCalcEdit(row.value(QStringLiteral("stictionVelocity")).toDouble(1.0),  QStringLiteral("mm/s"), true, foldFriction);
        auto* leVd  = makeCalcEdit(row.value(QStringLiteral("frictionVelocity")).toDouble(10.0), QStringLiteral("mm/s"), true, foldFriction);

        foldFriction->addRow(QStringLiteral("摩擦开关:"),   chkFric);
        foldFriction->addRow(QStringLiteral("静摩擦系数:"), leMuS);
        foldFriction->addRow(QStringLiteral("动摩擦系数:"), leMuD);
        foldFriction->addRow(QStringLiteral("静摩擦速度:"), leVs);
        foldFriction->addRow(QStringLiteral("动摩擦速度:"), leVd);
        panel->addSection(foldFriction);

        // 4. 前处理支撑刚度/阻尼曲线
        const QJsonObject rawCLawObj = row.value(QStringLiteral("contactCurve")).isObject()
            ? row.value(QStringLiteral("contactCurve")).toObject()
            : row.value(QStringLiteral("contactCurveLaw")).toObject();
        const auto initCLaw = MxMotionExt::ContactVelocityCurveLaw::fromJson(rawCLawObj);
        auto* foldCurveLaw = new MechMainWindow::FoldSection(
            QStringLiteral("前处理支撑刚度/阻尼曲线"), panel->bodyWidget(), QColor(), initCLaw.enabled);

        auto* chkContactLaw = new QCheckBox(QStringLiteral("启用前处理刚度/阻尼关系曲线"), foldCurveLaw);
        chkContactLaw->setChecked(initCLaw.enabled);
        foldCurveLaw->addRow(chkContactLaw);

        auto* cCurveBody = new QWidget(foldCurveLaw);
        auto* ccLay = new QVBoxLayout(cCurveBody);
        ccLay->setContentsMargins(0, 2, 0, 2);
        ccLay->setSpacing(6);

        auto* chkLatchImpact = new QCheckBox(QStringLiteral("单次碰撞锁存接触初速度 v_imp"), cCurveBody);
        chkLatchImpact->setChecked(initCLaw.latchImpactSpeedPerBounce);
        ccLay->addWidget(chkLatchImpact);

        auto* stiffModeRow = new QHBoxLayout();
        stiffModeRow->setContentsMargins(0, 0, 0, 0);
        stiffModeRow->setSpacing(4);
        auto* cmbContactStiffMode = new QComboBox(cCurveBody);
        cmbContactStiffMode->addItem(QStringLiteral("基础常数刚度 K·δ^n"),
                                     static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::BaseConstant));
        cmbContactStiffMode->addItem(QStringLiteral("弹力—穿透深度特性"),
                                     static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::ForceVsPenetration));
        cmbContactStiffMode->addItem(QStringLiteral("冲击速度—刚度特性"),
                                     static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::StiffnessVsImpactSpeed));
        const int csIdx = cmbContactStiffMode->findData(static_cast<int>(initCLaw.stiffnessMode));
        if (csIdx >= 0) cmbContactStiffMode->setCurrentIndex(csIdx);
        MxMotionExt::makeComboCompactShrinkable(cmbContactStiffMode, 4);
        stiffModeRow->addWidget(new QLabel(QStringLiteral("刚度本构:"), cCurveBody), 0);
        stiffModeRow->addWidget(cmbContactStiffMode, 1);
        ccLay->addLayout(stiffModeRow);

        auto* cStiffEditor = new MxMotionExt::VelocityCurveMiniEditorWidget(
            QStringLiteral("冲击速度—刚度特性"),
            QStringLiteral("冲击速度 / mm/s"),
            QStringLiteral("刚度 / N/mm^n"),
            MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactStiffnessVsSpeed,
            cCurveBody);
        cStiffEditor->setCurve(initCLaw.stiffnessCurve);
        ccLay->addWidget(cStiffEditor);

        auto* dampModeRow = new QHBoxLayout();
        dampModeRow->setContentsMargins(0, 2, 0, 0);
        dampModeRow->setSpacing(4);
        auto* cmbContactDampMode = new QComboBox(cCurveBody);
        cmbContactDampMode->addItem(QStringLiteral("基础常数材料阻尼"),
                                    static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::BaseConstant));
        cmbContactDampMode->addItem(QStringLiteral("冲击速度—阻尼特性"),
                                    static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::DampingCoeffVsSpeed));
        cmbContactDampMode->addItem(QStringLiteral("阻尼力—穿透速度特性"),
                                    static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::DampingForceVsSpeed));
        cmbContactDampMode->addItem(QStringLiteral("恢复系数—冲击速度特性"),
                                    static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::RestitutionVsSpeed));
        const int cdIdx = cmbContactDampMode->findData(static_cast<int>(initCLaw.dampingMode));
        if (cdIdx >= 0) cmbContactDampMode->setCurrentIndex(cdIdx);
        MxMotionExt::makeComboCompactShrinkable(cmbContactDampMode, 4);
        dampModeRow->addWidget(new QLabel(QStringLiteral("阻尼本构:"), cCurveBody), 0);
        dampModeRow->addWidget(cmbContactDampMode, 1);
        ccLay->addLayout(dampModeRow);

        auto* cDampEditor = new MxMotionExt::VelocityCurveMiniEditorWidget(
            QStringLiteral("速度—阻尼系数特性"),
            QStringLiteral("冲击速度 / mm/s"),
            QStringLiteral("阻尼 / N·s/mm"),
            MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactDampingCoeffVsSpeed,
            cCurveBody);
        cDampEditor->setCurve(initCLaw.dampingCurve);
        ccLay->addWidget(cDampEditor);

        cCurveBody->setVisible(initCLaw.enabled);
        foldCurveLaw->addRow(cCurveBody);
        panel->addSection(foldCurveLaw);

        // 5. 高级参数
        auto* foldAdv = new MechMainWindow::FoldSection(QStringLiteral("高级参数"), panel->bodyWidget(), QColor(), false);
        auto* cmbGeomMode = new QComboBox(foldAdv);
        cmbGeomMode->addItem(QStringLiteral("自动"),               QStringLiteral("Auto"));
        cmbGeomMode->addItem(QStringLiteral("精确曲面网格"),       QStringLiteral("ExactMesh"));
        cmbGeomMode->addItem(QStringLiteral("仅凸包 · 快速近似"), QStringLiteral("ConvexHull"));
        const int gmIdx = cmbGeomMode->findData(row.value(QStringLiteral("geometryMode")).toString(QStringLiteral("Auto")));
        if (gmIdx >= 0) cmbGeomMode->setCurrentIndex(gmIdx);
        MxMotionExt::makeComboCompactShrinkable(cmbGeomMode, 4);
        foldAdv->addRow(QStringLiteral("几何接触模式:"), cmbGeomMode);
        panel->addSection(foldAdv);

        // 6. 动作体小平面
        auto* foldActFacet = new MechMainWindow::FoldSection(QStringLiteral("动作体小平面"), panel->bodyWidget(), QColor(), false);
        auto* leActDistTol = makeCalcEdit(row.value(QStringLiteral("actionDistanceTolerance")).toDouble(0.0), QStringLiteral("mm"), true, foldActFacet);
        auto* leAngleTol   = makeCalcEdit(row.value(QStringLiteral("angleTolerance")).toDouble(25.0),         QStringLiteral("°"),  true, foldActFacet);
        auto* chkActMaxF   = new QCheckBox(QStringLiteral("启用最大面尺寸"), foldActFacet);
        chkActMaxF->setChecked(row.value(QStringLiteral("actionUseMaxFacetSize")).toBool(false));
        auto* leActMaxF    = makeCalcEdit(row.value(QStringLiteral("actionMaxFacetSize")).toDouble(0.0),      QStringLiteral("mm"), true, foldActFacet);
        foldActFacet->addRow(QStringLiteral("距离公差:"), leActDistTol);
        foldActFacet->addRow(QStringLiteral("角度公差:"), leAngleTol);
        foldActFacet->addRow(chkActMaxF);
        foldActFacet->addRow(QStringLiteral("最大面尺寸:"), leActMaxF);
        panel->addSection(foldActFacet);

        // 7. 基本体小平面
        auto* foldBaseFacet = new MechMainWindow::FoldSection(QStringLiteral("基本体小平面"), panel->bodyWidget(), QColor(), false);
        auto* leBaseDistTol = makeCalcEdit(row.value(QStringLiteral("baseDistanceTolerance")).toDouble(0.0), QStringLiteral("mm"), true, foldBaseFacet);
        auto* chkBaseMaxF   = new QCheckBox(QStringLiteral("启用最大面尺寸"), foldBaseFacet);
        chkBaseMaxF->setChecked(row.value(QStringLiteral("baseUseMaxFacetSize")).toBool(false));
        auto* leBaseMaxF    = makeCalcEdit(row.value(QStringLiteral("baseMaxFacetSize")).toDouble(0.0),      QStringLiteral("mm"), true, foldBaseFacet);
        foldBaseFacet->addRow(QStringLiteral("距离公差:"), leBaseDistTol);
        foldBaseFacet->addRow(chkBaseMaxF);
        foldBaseFacet->addRow(QStringLiteral("最大面尺寸:"), leBaseMaxF);
        panel->addSection(foldBaseFacet);

        // 8. 解析几何接触 (球 / 盒)
        const bool hasAnalytic = row.contains(QStringLiteral("analyticContact")) && row.value(QStringLiteral("analyticContact")).isObject();
        const QJsonObject initAn = row.value(QStringLiteral("analyticContact")).toObject();
        const QJsonObject initAnAct  = initAn.value(QStringLiteral("actionShape")).toObject();
        const QJsonObject initAnBase = initAn.value(QStringLiteral("baseShape")).toObject();
        auto* foldAnalytic = new MechMainWindow::FoldSection(
            QStringLiteral("解析几何接触 · 球与盒"), panel->bodyWidget(), QColor(), hasAnalytic);
        auto* chkAnalytic = new QCheckBox(QStringLiteral("启用解析球/盒高速接触碰撞"), foldAnalytic);
        chkAnalytic->setChecked(hasAnalytic);
        auto* cmbAnActKind = new QComboBox(foldAnalytic);
        cmbAnActKind->addItem(QStringLiteral("球体"), QStringLiteral("Sphere"));
        cmbAnActKind->addItem(QStringLiteral("盒体"),    QStringLiteral("Box"));
        if (initAnAct.value(QStringLiteral("kind")).toString() == QLatin1String("Box")) cmbAnActKind->setCurrentIndex(1);
        auto* leAnActR = makeCalcEdit(initAnAct.value(QStringLiteral("radius")).toDouble(15.0), QStringLiteral("mm"), true, foldAnalytic);
        const QVector3D actBoxSz = readVec3Json(initAnAct.value(QStringLiteral("size")), QVector3D(20, 20, 20));
        auto* leAnActBox = makeCalcEdit(actBoxSz.x(), QStringLiteral("mm"), true, foldAnalytic);

        auto* cmbAnBaseKind = new QComboBox(foldAnalytic);
        cmbAnBaseKind->addItem(QStringLiteral("盒体"),    QStringLiteral("Box"));
        cmbAnBaseKind->addItem(QStringLiteral("球体"), QStringLiteral("Sphere"));
        if (initAnBase.value(QStringLiteral("kind")).toString() == QLatin1String("Sphere")) cmbAnBaseKind->setCurrentIndex(1);
        const QVector3D baseBoxSz = readVec3Json(initAnBase.value(QStringLiteral("size")), QVector3D(200, 200, 20));
        auto* leAnBaseDim = makeCalcEdit(
            cmbAnBaseKind->currentData().toString() == QLatin1String("Sphere")
                ? initAnBase.value(QStringLiteral("radius")).toDouble(50.0)
                : static_cast<double>(baseBoxSz.x()),
            QStringLiteral("mm"), true, foldAnalytic);

        foldAnalytic->addRow(chkAnalytic);
        foldAnalytic->addRow(QStringLiteral("动作体形状:"), cmbAnActKind);
        foldAnalytic->addRow(QStringLiteral("动作球半径:"), leAnActR);
        foldAnalytic->addRow(QStringLiteral("动作盒半宽:"), leAnActBox);
        foldAnalytic->addRow(QStringLiteral("基本体形状:"), cmbAnBaseKind);
        foldAnalytic->addRow(QStringLiteral("基本特征尺寸:"), leAnBaseDim);
        panel->addSection(foldAnalytic);

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto syncContactUiVisibility = [=] {
            const bool fricOn = chkFric->isChecked();
            foldFriction->setRowVisible(leMuS, fricOn);
            foldFriction->setRowVisible(leMuD, fricOn);
            foldFriction->setRowVisible(leVs,  fricOn);
            foldFriction->setRowVisible(leVd,  fricOn);
            foldFriction->refreshLayout();

            const bool clOn = chkContactLaw->isChecked();
            cCurveBody->setVisible(clOn);
            const int sm = cmbContactStiffMode->currentData().toInt();
            cStiffEditor->setVisible(sm != static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::BaseConstant));
            if (sm == static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::ForceVsPenetration))
            {
                cStiffEditor->setTitle(QStringLiteral("弹力—穿透深度特性"));
                cStiffEditor->setPresetDomain(MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactForceVsPenetration);
                cStiffEditor->setAxisLabels(QStringLiteral("穿透深度 / mm"), QStringLiteral("法向弹力 / N"));
            }
            else
            {
                cStiffEditor->setTitle(QStringLiteral("冲击速度—刚度特性"));
                cStiffEditor->setPresetDomain(MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactStiffnessVsSpeed);
                cStiffEditor->setAxisLabels(QStringLiteral("冲击速度 / mm/s"), QStringLiteral("刚度 / N/mm^n"));
            }
            const int dm = cmbContactDampMode->currentData().toInt();
            cDampEditor->setVisible(dm != static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::BaseConstant));
            if (dm == static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::RestitutionVsSpeed))
            {
                cDampEditor->setTitle(QStringLiteral("恢复系数—冲击速度特性"));
                cDampEditor->setPresetDomain(MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactRestitutionVsSpeed);
                cDampEditor->setAxisLabels(QStringLiteral("冲击速度 / mm/s"), QStringLiteral("恢复系数"));
            }
            else if (dm == static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::DampingForceVsSpeed))
            {
                cDampEditor->setTitle(QStringLiteral("阻尼力—穿透速度特性"));
                cDampEditor->setPresetDomain(MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::SpringDampingForce);
                cDampEditor->setAxisLabels(QStringLiteral("穿透速度 / mm/s"), QStringLiteral("阻尼力 / N"));
            }
            else
            {
                cDampEditor->setTitle(QStringLiteral("速度—阻尼系数特性"));
                cDampEditor->setPresetDomain(MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactDampingCoeffVsSpeed);
                cDampEditor->setAxisLabels(QStringLiteral("冲击速度 / mm/s"), QStringLiteral("阻尼 / N·s/mm"));
            }
            foldCurveLaw->refreshLayout();

            foldActFacet->setRowVisible(leActMaxF, chkActMaxF->isChecked());
            foldActFacet->refreshLayout();
            foldBaseFacet->setRowVisible(leBaseMaxF, chkBaseMaxF->isChecked());
            foldBaseFacet->refreshLayout();

            const bool anOn = chkAnalytic->isChecked();
            const bool actSphere = (cmbAnActKind->currentData().toString() == QLatin1String("Sphere"));
            foldAnalytic->setRowVisible(cmbAnActKind,  anOn);
            foldAnalytic->setRowVisible(leAnActR,      anOn && actSphere);
            foldAnalytic->setRowVisible(leAnActBox,    anOn && !actSphere);
            foldAnalytic->setRowVisible(cmbAnBaseKind, anOn);
            foldAnalytic->setRowVisible(leAnBaseDim,   anOn);
            foldAnalytic->refreshLayout();
        };

        auto commitContactLive = [=] {
            const int aId = comboInt(cmbAction, -1);
            const int bId = comboInt(cmbBase, -1);
            highlightDualBodiesInViewport(aId, bId);

            QJsonObject updated = m_motionDoc.entity(QStringLiteral("contacts"), contactId);
            if (updated.isEmpty()) updated = row;
            updated[QStringLiteral("actionBodyId")]            = aId;
            updated[QStringLiteral("baseBodyId")]              = bId;
            updated[QStringLiteral("stiffness")]               = leStiff->value();
            updated[QStringLiteral("forceExponent")]           = leExp->value();
            updated[QStringLiteral("exponent")]                = leExp->value();
            updated[QStringLiteral("materialDamping")]         = leDamp->value();
            updated[QStringLiteral("penetrationDepth")]        = leDmax->value();
            updated[QStringLiteral("frictionEnabled")]         = chkFric->isChecked();
            updated[QStringLiteral("staticFriction")]          = leMuS->value();
            updated[QStringLiteral("dynamicFriction")]         = leMuD->value();
            updated[QStringLiteral("stictionVelocity")]        = leVs->value();
            updated[QStringLiteral("frictionVelocity")]        = leVd->value();
            updated[QStringLiteral("geometryMode")]            = cmbGeomMode->currentData().toString();
            updated[QStringLiteral("actionDistanceTolerance")] = leActDistTol->value();
            updated[QStringLiteral("angleTolerance")]          = leAngleTol->value();
            updated[QStringLiteral("actionUseMaxFacetSize")]   = chkActMaxF->isChecked();
            updated[QStringLiteral("actionMaxFacetSize")]      = leActMaxF->value();
            updated[QStringLiteral("baseDistanceTolerance")]   = leBaseDistTol->value();
            updated[QStringLiteral("baseUseMaxFacetSize")]     = chkBaseMaxF->isChecked();
            updated[QStringLiteral("baseMaxFacetSize")]        = leBaseMaxF->value();

            MxMotionExt::ContactVelocityCurveLaw cLaw = initCLaw;
            cLaw.enabled = chkContactLaw->isChecked();
            cLaw.latchImpactSpeedPerBounce = chkLatchImpact->isChecked();
            cLaw.stiffnessMode = static_cast<MxMotionExt::ContactVelocityCurveLaw::StiffnessMode>(cmbContactStiffMode->currentData().toInt());
            cLaw.dampingMode   = static_cast<MxMotionExt::ContactVelocityCurveLaw::DampingMode>(cmbContactDampMode->currentData().toInt());
            if(cLaw.enabled && (!cStiffEditor->tableValid() || !cDampEditor->tableValid())) return;
            cLaw.stiffnessCurve = cStiffEditor->curve();
            cLaw.dampingCurve   = cDampEditor->curve();
            const QJsonObject cLawJson = cLaw.toJson();
            updated[QStringLiteral("contactCurve")]    = cLawJson;
            updated[QStringLiteral("contactCurveLaw")] = cLawJson;

            if (chkAnalytic->isChecked())
            {
                const QVector3D actCom = readVec3Json(m_motionDoc.entity(QStringLiteral("bodies"), aId).value(QStringLiteral("centerOfMass")));
                const QVector3D baseCom = readVec3Json(m_motionDoc.entity(QStringLiteral("bodies"), bId).value(QStringLiteral("centerOfMass")));
                QJsonObject actShape{
                    {QStringLiteral("kind"), cmbAnActKind->currentData().toString()},
                    {QStringLiteral("center"), makeVec3Json(actCom)}
                };
                if (cmbAnActKind->currentData().toString() == QLatin1String("Sphere"))
                    actShape[QStringLiteral("radius")] = std::max(0.1, leAnActR->value());
                else
                    actShape[QStringLiteral("size")] = makeVec3Json(std::max(0.1, leAnActBox->value()),
                                                                    std::max(0.1, leAnActBox->value()),
                                                                    std::max(0.1, leAnActBox->value()));

                const double bDim = std::max(0.1, leAnBaseDim->value());
                QJsonObject baseShape{
                    {QStringLiteral("kind"), cmbAnBaseKind->currentData().toString()},
                    {QStringLiteral("center"), makeVec3Json(baseCom)}
                };
                if (cmbAnBaseKind->currentData().toString() == QLatin1String("Sphere"))
                    baseShape[QStringLiteral("radius")] = bDim;
                else
                    baseShape[QStringLiteral("size")] = makeVec3Json(bDim, bDim, std::max(1.0, bDim * 0.2));

                updated[QStringLiteral("analyticContact")] = QJsonObject{
                    {QStringLiteral("actionShape"), actShape},
                    {QStringLiteral("baseShape"), baseShape},
                    {QStringLiteral("normalDampingRate"), 0.2},
                    {QStringLiteral("tangentialStiffness"), leStiff->value() * 0.3},
                    {QStringLiteral("tangentialDampingRate"), 0.1},
                    {QStringLiteral("collisionMargin"), 0.0}
                };
            }
            else
            {
                updated.remove(QStringLiteral("analyticContact"));
            }

            upsertMotionEntityLive(QStringLiteral("contacts"), updated);
            updateAlarm(computeEntityValidationIssue(QStringLiteral("contacts"), updated));
        };

        for (MxMotionBodyPickerWidget* bp : {cmbAction, cmbBase})
        {
            connect(bp, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) {
                syncContactUiVisibility();
                commitContactLive();
            });
        }
        for (QComboBox* c : {cmbContactStiffMode, cmbContactDampMode, cmbGeomMode, cmbAnActKind, cmbAnBaseKind})
        {
            connect(c, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
                syncContactUiVisibility();
                commitContactLive();
            });
        }
        for (QCheckBox* ck : {chkFric, chkContactLaw, chkLatchImpact, chkActMaxF, chkBaseMaxF, chkAnalytic})
        {
            connect(ck, &QCheckBox::toggled, panel, [=](bool) {
                syncContactUiVisibility();
                commitContactLive();
            });
        }
        connect(cStiffEditor, &MxMotionExt::VelocityCurveMiniEditorWidget::curveChanged, panel, commitContactLive);
        connect(cDampEditor,  &MxMotionExt::VelocityCurveMiniEditorWidget::curveChanged, panel, commitContactLive);
        for (auto* ed : {leStiff, leExp, leDamp, leDmax, leMuS, leMuD, leVs, leVd,
                         leActDistTol, leAngleTol, leActMaxF, leBaseDistTol, leBaseMaxF,
                         leAnActR, leAnActBox, leAnBaseDim})
        {
            connect(ed, &QLineEdit::editingFinished, panel, commitContactLive);
        }

        syncContactUiVisibility();
        updateAlarm(computeEntityValidationIssue(QStringLiteral("contacts"), row));
        highlightDualBodiesInViewport(comboInt(cmbAction, -1), comboInt(cmbBase, -1));

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            m_activePanelPickReceiver = nullptr;
        });
        cmbAction->activatePick();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxMotionWorkbench::openContactBatchPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("contacts");
        m_activeEditEntityId = -1;
        m_activeTreeFolderKey.clear();
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("批量搜寻并创建接触对"), false);
        panel->setObjectName(QStringLiteral("mMotionContactBatchPanel"));
        panel->setCommitBarVisible(false);

        // 1. 近邻搜寻设置
        auto* foldSearch = new MechMainWindow::FoldSection(QStringLiteral("近邻搜寻设置"), panel->bodyWidget());
        auto* cmbScope = new QComboBox(foldSearch);
        cmbScope->addItems({QStringLiteral("全部运动体"), QStringLiteral("指定范围内运动体")});
        MxMotionExt::makeComboCompactShrinkable(cmbScope, 4);

        auto* listScopeBodies = new QListWidget(foldSearch);
        listScopeBodies->setMaximumHeight(110);
        for (const auto& bv : m_motionDoc.collection(QStringLiteral("bodies")))
        {
            const QJsonObject bo = bv.toObject();
            auto* it = new QListWidgetItem(bo.value(QStringLiteral("name")).toString(), listScopeBodies);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(Qt::Checked);
            it->setData(Qt::UserRole, bo.value(QStringLiteral("id")).toInt(-1));
        }
        auto* btnPickScopeBodies = MxMotionBodyPickerWidget::attachChecklistViewportPicker(
            this, listScopeBodies, BodyPickerRole::ActionPrimary, foldSearch);
        btnPickScopeBodies->setVisible(false);
        listScopeBodies->setVisible(false);

        auto* leTol = makeCalcEdit(5.0, QStringLiteral("mm"), true, foldSearch);
        auto* chkSkipJointed = new QCheckBox(QStringLiteral("跳过已直接建副连接体对"), foldSearch);
        chkSkipJointed->setChecked(true);
        auto* btnSearch = new QPushButton(QStringLiteral("搜寻候选接触对"), foldSearch);
        btnSearch->setFixedHeight(25);
        btnSearch->setToolTip(QStringLiteral("按设定间隙阈值扫描装配体并列出全部近邻构件候选接触对"));

        foldSearch->addRow(QStringLiteral("搜寻范围:"), cmbScope);
        foldSearch->addRow(btnPickScopeBodies);
        foldSearch->addRow(listScopeBodies);
        foldSearch->addRow(QStringLiteral("间隙阈值:"), leTol);
        foldSearch->addRow(chkSkipJointed);
        foldSearch->addRow(btnSearch);
        panel->addSection(foldSearch);

        // 2. 候选接触对
        auto* foldPairs = new MechMainWindow::FoldSection(QStringLiteral("候选接触对"), panel->bodyWidget());
        auto* lblSummary = new QLabel(QStringLiteral("准备搜寻近邻接触对…"), foldPairs);
        lblSummary->setWordWrap(true);
        foldPairs->addRow(lblSummary);

        auto* table = new QTableWidget(0, 3, foldPairs);
        table->setHorizontalHeaderLabels({QStringLiteral("动作体"), QStringLiteral("基本体"), QStringLiteral("间隙 / mm")});
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        table->verticalHeader()->setVisible(false);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setMinimumHeight(165);
        foldPairs->addRow(table);

        auto* selBtnRow = new QWidget(foldPairs);
        auto* selLay = new QHBoxLayout(selBtnRow);
        selLay->setContentsMargins(0, 0, 0, 0);
        selLay->setSpacing(4);
        auto* btnSelectAll = new QPushButton(QStringLiteral("全选"), selBtnRow);
        auto* btnInvertSel = new QPushButton(QStringLiteral("反选"), selBtnRow);
        auto* btnClearSel  = new QPushButton(QStringLiteral("全不选"), selBtnRow);
        btnSelectAll->setToolTip(QStringLiteral("勾选列表中的全部候选接触对"));
        btnInvertSel->setToolTip(QStringLiteral("反转候选接触对列表的当前勾选状态"));
        btnClearSel->setToolTip(QStringLiteral("取消勾选全部候选接触对"));
        for (auto* b : {btnSelectAll, btnInvertSel, btnClearSel})
        {
            b->setProperty("mxBtnNoMinCap", true);
            b->setFixedHeight(24);
        }
        selLay->addWidget(btnSelectAll, 1);
        selLay->addWidget(btnInvertSel, 1);
        selLay->addWidget(btnClearSel, 1);
        foldPairs->addRow(selBtnRow);
        panel->addSection(foldPairs);

        // 3. 接触材料预设与参数
        auto* foldParams = new MechMainWindow::FoldSection(QStringLiteral("接触材料预设与参数"), panel->bodyWidget());
        auto* cmbPreset = new QComboBox(foldParams);
        cmbPreset->addItems({
            QStringLiteral("钢 - 钢 · 干摩擦"),
            QStringLiteral("钢 - 钢 · 油润滑齿轮"),
            QStringLiteral("铝合金 - 钢"),
            QStringLiteral("橡胶缓冲垫"),
            QStringLiteral("自定义参数")
        });
        MxMotionExt::makeComboCompactShrinkable(cmbPreset, 4);

        auto* leK    = makeCalcEdit(1.0e5, QStringLiteral("N/mm"),   true, foldParams);
        auto* leExp  = makeCalcEdit(1.5,   QString(),                true, foldParams);
        auto* leC    = makeCalcEdit(50.0,  QStringLiteral("N·s/mm"), true, foldParams);
        auto* leDmax = makeCalcEdit(0.1,   QStringLiteral("mm"),     true, foldParams);
        auto* chkFric = new QCheckBox(QStringLiteral("启用摩擦"), foldParams);
        chkFric->setChecked(true);
        auto* leMuS  = makeCalcEdit(0.20,  QString(), true, foldParams);
        auto* leMuD  = makeCalcEdit(0.15,  QString(), true, foldParams);

        foldParams->addRow(QStringLiteral("材料预设:"), cmbPreset);
        foldParams->addRow(QStringLiteral("刚度:"),     leK);
        foldParams->addRow(QStringLiteral("力指数:"),   leExp);
        foldParams->addRow(QStringLiteral("材料阻尼:"), leC);
        foldParams->addRow(QStringLiteral("穿透深度:"), leDmax);
        foldParams->addRow(QStringLiteral("摩擦开关:"), chkFric);
        foldParams->addRow(QStringLiteral("静摩擦 μs:"), leMuS);
        foldParams->addRow(QStringLiteral("动摩擦 μd:"), leMuD);
        panel->addSection(foldParams);

        connect(cmbPreset, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
            if (idx == 0) { leK->setValue(1.0e5); leExp->setValue(1.5); leC->setValue(50.0); leMuS->setValue(0.20); leMuD->setValue(0.15); }
            if (idx == 1) { leK->setValue(1.0e5); leExp->setValue(1.5); leC->setValue(80.0); leMuS->setValue(0.08); leMuD->setValue(0.05); }
            if (idx == 2) { leK->setValue(6.5e4); leExp->setValue(1.5); leC->setValue(35.0); leMuS->setValue(0.22); leMuD->setValue(0.16); }
            if (idx == 3) { leK->setValue(800.0); leExp->setValue(2.2); leC->setValue(12.0); leMuS->setValue(0.65); leMuD->setValue(0.50); }
        });
        connect(cmbScope, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
            btnPickScopeBodies->setVisible(idx == 1);
            listScopeBodies->setVisible(idx == 1);
            if (idx != 1 && MxUi::MxPickTargetHub::instance().isActiveOwner(btnPickScopeBodies))
                MxUi::MxPickTargetHub::instance().deactivateReceiver(btnPickScopeBodies);
            foldSearch->refreshLayout();
        });

        auto runPairSearch = [=] {
            table->setRowCount(0);
            if (!m_host.assemblyDoc)
                return;

            QSet<int> allowedBodies;
            const bool useScope = (cmbScope->currentIndex() == 1);
            for (int r = 0; r < listScopeBodies->count(); ++r)
            {
                if (auto* it = listScopeBodies->item(r))
                {
                    if (!useScope || it->checkState() == Qt::Checked)
                        allowedBodies.insert(it->data(Qt::UserRole).isValid() ? it->data(Qt::UserRole).toInt() : -1);
                }
            }

            auto makePairKey = [](int a, int b) -> QString {
                return QStringLiteral("%1:%2").arg(std::min(a, b)).arg(std::max(a, b));
            };
            QSet<QString> jointedPairs;
            for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject jo = jv.toObject();
                const int a = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int b = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                if (a >= 0 && b >= 0)
                    jointedPairs.insert(makePairKey(a, b));
            }
            QSet<QString> existingContacts;
            for (const auto& cv : m_motionDoc.collection(QStringLiteral("contacts")))
            {
                const QJsonObject co = cv.toObject();
                const int a = co.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int b = co.value(QStringLiteral("baseBodyId")).toInt(-1);
                if (a >= 0 && b >= 0)
                    existingContacts.insert(makePairKey(a, b));
            }

            const auto bodies = m_motionDoc.collection(QStringLiteral("bodies"));
            const double tolMm = leTol->value();
            int newCandidates = 0;

            for (int i = 0; i < bodies.size(); ++i)
            {
                const QJsonObject bi = bodies[i].toObject();
                const int idA = bi.value(QStringLiteral("id")).toInt(-1);
                if (!allowedBodies.contains(idA)) continue;
                const bool fixA = bi.value(QStringLiteral("isFixed")).toBool(false);
                const QVector<int> partsA = m_motionDoc.bodyPartBindings.value(idA);
                if (partsA.isEmpty()) continue;

                for (int j = i + 1; j < bodies.size(); ++j)
                {
                    const QJsonObject bj = bodies[j].toObject();
                    const int idB = bj.value(QStringLiteral("id")).toInt(-1);
                    if (!allowedBodies.contains(idB)) continue;
                    const bool fixB = bj.value(QStringLiteral("isFixed")).toBool(false);
                    if (fixA && fixB) continue;
                    if (chkSkipJointed->isChecked() && jointedPairs.contains(makePairKey(idA, idB)))
                        continue;
                    const QVector<int> partsB = m_motionDoc.bodyPartBindings.value(idB);
                    if (partsB.isEmpty()) continue;

                    MxGeo::SmartPickHit hitA, hitB;
                    hitA.topoKind = MxGeo::TopoKind::Part;
                    hitA.instanceNodeId = static_cast<uint32_t>(partsA.front());
                    hitA.subShapeIndex = 1;
                    hitB.topoKind = MxGeo::TopoKind::Part;
                    hitB.instanceNodeId = static_cast<uint32_t>(partsB.front());
                    hitB.subShapeIndex = 1;

                    const auto md = m_host.assemblyDoc->measureMinimumDistance(hitA, hitB, 0.0f);
                    if (md.valid && md.distanceMm <= tolMm)
                    {
                        const bool already = existingContacts.contains(makePairKey(idA, idB));
                        const int r = table->rowCount();
                        table->insertRow(r);
                        QString labelA = bi.value(QStringLiteral("name")).toString();
                        if (already) labelA += QStringLiteral(" · 已建");
                        auto* itA = new QTableWidgetItem(labelA);
                        itA->setFlags(itA->flags() | Qt::ItemIsUserCheckable);
                        itA->setCheckState(already ? Qt::Unchecked : Qt::Checked);
                        itA->setData(Qt::UserRole, idA);
                        itA->setData(Qt::UserRole + 1, idB);
                        itA->setData(Qt::UserRole + 2, bi.value(QStringLiteral("name")).toString());
                        itA->setData(Qt::UserRole + 3, md.worldPointA);
                        itA->setData(Qt::UserRole + 4, md.worldPointB);
                        table->setItem(r, 0, itA);
                        table->setItem(r, 1, new QTableWidgetItem(bj.value(QStringLiteral("name")).toString()));
                        table->setItem(r, 2, new QTableWidgetItem(QString::number(md.distanceMm, 'f', 3)));
                        if (!already) ++newCandidates;
                    }
                }
            }
            lblSummary->setText(QStringLiteral("共发现 %1 对近邻构件，其中 %2 对待新建")
                .arg(table->rowCount()).arg(newCandidates));
        };

        connect(table, &QTableWidget::currentCellChanged, panel, [=](int curRow, int, int, int) {
            if (curRow < 0 || !table->item(curRow, 0))
                return;
            auto* itA = table->item(curRow, 0);
            const int idA = itA->data(Qt::UserRole).isValid() ? itA->data(Qt::UserRole).toInt() : -1;
            const int idB = itA->data(Qt::UserRole + 1).isValid() ? itA->data(Qt::UserRole + 1).toInt() : -1;
            highlightDualBodiesInViewport(idA, idB);
            const QVector3D wA = itA->data(Qt::UserRole + 3).value<QVector3D>();
            const QVector3D wB = itA->data(Qt::UserRole + 4).value<QVector3D>();
            setPanelTransientMarkers({
                {wA, QColor(255, 128, 0), 6.5f},
                {wB, QColor(255, 0, 255), 6.5f}
            }, {});
        });

        connect(btnSearch, &QPushButton::clicked, panel, runPairSearch);
        connect(btnSelectAll, &QPushButton::clicked, panel, [table] {
            for (int r = 0; r < table->rowCount(); ++r)
                if (auto* it = table->item(r, 0)) it->setCheckState(Qt::Checked);
        });
        connect(btnInvertSel, &QPushButton::clicked, panel, [table] {
            for (int r = 0; r < table->rowCount(); ++r)
                if (auto* it = table->item(r, 0))
                    it->setCheckState(it->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        });
        connect(btnClearSel, &QPushButton::clicked, panel, [table] {
            for (int r = 0; r < table->rowCount(); ++r)
                if (auto* it = table->item(r, 0)) it->setCheckState(Qt::Unchecked);
        });
        runPairSearch();

        // 底部专属动作行：一键生成接触 | 关闭
        auto* actionRow = new QWidget(panel->bodyWidget());
        auto* actionLay = new QHBoxLayout(actionRow);
        actionLay->setContentsMargins(2, 4, 2, 2);
        actionLay->setSpacing(6);
        auto* btnCreate = new QPushButton(QStringLiteral("一键生成接触"), actionRow);
        auto* btnClose  = new QPushButton(QStringLiteral("关闭"), actionRow);
        btnCreate->setToolTip(QStringLiteral("按设定的接触刚度、阻尼与摩擦参数批量创建已勾选接触对"));
        btnClose->setToolTip(QStringLiteral("关闭批量创建接触面板"));
        btnCreate->setProperty("mxBtnNoMinCap", true);
        btnClose->setProperty("mxBtnNoMinCap", true);
        btnCreate->setFixedHeight(28);
        btnClose->setFixedHeight(28);
        MxMotionExt::styleMotionPrimaryButton(btnCreate);
        MxMotionExt::styleMotionSecondaryButton(btnClose);
        actionLay->addWidget(btnCreate, 2);
        actionLay->addWidget(btnClose, 1);
        panel->bodyLayout()->insertWidget(std::max(0, panel->bodyLayout()->count() - 1), actionRow);

        connect(btnCreate, &QPushButton::clicked, panel, [=] {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            int added = 0;
            for (int r = 0; r < table->rowCount(); ++r)
            {
                auto* itA = table->item(r, 0);
                if (!itA || itA->checkState() != Qt::Checked)
                    continue;
                const QString rawNameA = itA->data(Qt::UserRole + 2).toString();
                QJsonObject cRow = buildDefaultEntityObject(QStringLiteral("contacts"), QString());
                cRow[QStringLiteral("id")] = MxMotionCore::MxNextMotionBridge::allocateEntityId(next, QStringLiteral("contacts"));
                cRow[QStringLiteral("name")] = QStringLiteral("接触_%1_%2")
                    .arg(rawNameA.isEmpty() ? itA->text() : rawNameA, table->item(r, 1)->text());
                cRow[QStringLiteral("actionBodyId")]     = itA->data(Qt::UserRole).toInt();
                cRow[QStringLiteral("baseBodyId")]       = itA->data(Qt::UserRole + 1).toInt();
                cRow[QStringLiteral("stiffness")]        = leK->value();
                cRow[QStringLiteral("forceExponent")]    = leExp->value();
                cRow[QStringLiteral("exponent")]         = leExp->value();
                cRow[QStringLiteral("materialDamping")]  = leC->value();
                cRow[QStringLiteral("penetrationDepth")] = leDmax->value();
                cRow[QStringLiteral("frictionEnabled")]  = chkFric->isChecked();
                cRow[QStringLiteral("staticFriction")]   = leMuS->value();
                cRow[QStringLiteral("dynamicFriction")]  = leMuD->value();
                MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("contacts"), cRow);
                ++added;
            }
            if (added <= 0)
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow, QStringLiteral("批量接触"), QStringLiteral("未勾选任何有效接触对。"));
                return;
            }
            commitMotionDocument(std::move(next), QStringLiteral("批量创建 %1 对三维接触").arg(added));
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        });
        connect(btnClose, &QPushButton::clicked, panel, [] {
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        });

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 5. 自动柔性体与导入 MNF 模态中性文件面板（1:1 还原 mMotionAutoFlexPanel）
    // =========================================================================
    void MxMotionWorkbench::openAutoFlexEditorPanel(int autoFlexId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("autoFlexBodies"), autoFlexId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("autoFlexBodies");
        m_activeEditEntityId = autoFlexId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("autoFlexBodies"), m_motionDoc);

        // 打开自动柔性体面板时确保目标构件已生成并显示三维四面体有限元网格与耦合蜘蛛束
        generateAndPreviewAutoFlexMesh(autoFlexId, false);
        row = m_motionDoc.entity(QStringLiteral("autoFlexBodies"), autoFlexId);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑自动柔性体"), false);
        panel->setObjectName(QStringLiteral("mMotionAutoFlexPanel"));
        panel->setCommitBarVisible(false);

        // 1. 基础信息（目标刚体 / 附着节点 / 状态）
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基础信息"), panel->bodyWidget());
        auto* cmbBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("未选择"),
            row.value(QStringLiteral("targetBodyId")).toInt(0), true, foldBasic);
        if (comboInt(cmbBody, -1) < 0 && cmbBody->count() > 1)
            cmbBody->setCurrentIndex(1);

        auto attachNodes = std::make_shared<std::vector<int>>();
        for (const auto& av : row.value(QStringLiteral("attachPoints")).toArray())
        {
            const int nid = av.toInt(-1);
            if (nid > 0) attachNodes->push_back(nid);
        }

        auto* attachWrap = new QWidget(foldBasic);
        auto* attachLay  = new QHBoxLayout(attachWrap);
        attachLay->setContentsMargins(0, 0, 0, 0);
        attachLay->setSpacing(4);
        auto* btnPickAttach = new QPushButton(attachWrap);
        btnPickAttach->setProperty("mxBtnNoMinCap", true);
        btnPickAttach->setCheckable(true);
        btnPickAttach->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        btnPickAttach->setToolTip(QStringLiteral("默认按运动副铰点自动分组。单击后也可在视口指定构件上的有限元节点。"));
        btnPickAttach->setStyleSheet(QStringLiteral(
            "QPushButton { text-align:left; padding:0 6px; min-width:0px; border:1px solid %1; border-left:3px solid #2B7CE9; }"
            "QPushButton:checked { border-color:#2B7CE9; background:rgba(43,124,233,22); font-weight:600; }")
            .arg(MxFunctions::UiPalette::borderHex()));
        auto* btnClearAttach = new QToolButton(attachWrap);
        btnClearAttach->setText(QStringLiteral("清空"));
        btnClearAttach->setToolTip(QStringLiteral("清空手选附着节点，恢复按关联运动副铰点自动收组"));
        btnClearAttach->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        attachLay->addWidget(btnPickAttach, 1);
        attachLay->addWidget(btnClearAttach, 0);

        auto refreshAttachLabel = [=] {
            if (attachNodes->empty())
                btnPickAttach->setText(QStringLiteral("按铰点自动分组"));
            else
                btnPickAttach->setText(QStringLiteral("已选 %1 个附着节点").arg(attachNodes->size()));
            btnClearAttach->setVisible(!attachNodes->empty());
        };
        refreshAttachLabel();

        auto* chkEnabled = new QCheckBox(QStringLiteral("启用"), foldBasic);
        chkEnabled->setChecked(row.value(QStringLiteral("enabled")).toBool(true));

        foldBasic->addRow(QStringLiteral("目标刚体:"), cmbBody);
        foldBasic->addRow(QStringLiteral("附着节点:"), attachWrap);
        foldBasic->addRow(QStringLiteral("状态:"),     chkEnabled);
        panel->addSection(foldBasic);

        // 2. 材料
        auto* foldMat = new MechMainWindow::FoldSection(QStringLiteral("材料"), panel->bodyWidget());
        QJsonObject matObj = row.value(QStringLiteral("material")).toObject();
        const int initRefMatId = row.value(QStringLiteral("materialId")).toInt(0);
        if (matObj.isEmpty() && initRefMatId > 0)
        {
            const QJsonObject refMat = m_motionDoc.entity(QStringLiteral("materials"), initRefMatId);
            if (!refMat.isEmpty())
                matObj = refMat;
        }
        const double initE   = matObj.value(QStringLiteral("youngModulus")).toDouble(row.value(QStringLiteral("youngModulus")).toDouble(210000.0));
        const double initNu  = matObj.value(QStringLiteral("poissonRatio")).toDouble(row.value(QStringLiteral("poissonRatio")).toDouble(0.30));
        const double initRho = matObj.value(QStringLiteral("density")).toDouble(row.value(QStringLiteral("density")).toDouble(7.85e-6));

        auto* cmbFlexMat = new QComboBox(foldMat);
        cmbFlexMat->setObjectName(QStringLiteral("mxAutoFlexMaterialCombo"));
        cmbFlexMat->addItem(QStringLiteral("自定义参数"), 0u);
        int selectedMatComboIdx = 0;
        if (m_host.assemblyDoc)
        {
            for (const auto& mat : m_host.assemblyDoc->materials())
            {
                cmbFlexMat->addItem(mat.name, mat.materialId);
                if ((initRefMatId > 0 && static_cast<uint32_t>(initRefMatId) == mat.materialId) ||
                    (selectedMatComboIdx == 0 &&
                     std::abs(mat.youngModulusMPa - initE) <= std::max(10.0, mat.youngModulusMPa * 0.01) &&
                     std::abs(mat.densityKgPerMm3 - initRho) <= std::max(1.0e-9, mat.densityKgPerMm3 * 0.01)))
                {
                    selectedMatComboIdx = cmbFlexMat->count() - 1;
                }
            }
        }
        cmbFlexMat->setCurrentIndex(selectedMatComboIdx);
        MxMotionExt::makeComboCompactShrinkable(cmbFlexMat, 4);

        auto* btnManageFlexMat = new QToolButton(foldMat);
        btnManageFlexMat->setIcon(iconRes("BrowserTree/cailiao3x.png"));
        btnManageFlexMat->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
        btnManageFlexMat->setToolTip(QStringLiteral("打开材料管理面板创建或编辑柔性体工程材料"));

        auto* flexMatRow = new QWidget(foldMat);
        flexMatRow->setMinimumWidth(0);
        flexMatRow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* flexMatLay = new QHBoxLayout(flexMatRow);
        flexMatLay->setContentsMargins(0, 0, 0, 0);
        flexMatLay->setSpacing(MxFunctions::UiMetrics::baseG());
        flexMatLay->addWidget(cmbFlexMat, 1);
        flexMatLay->addWidget(btnManageFlexMat, 0);

        auto* leE   = makeCalcEdit(initE,   QStringLiteral("MPa"),    true, foldMat);
        auto* leNu  = makeCalcEdit(initNu,  QString(),                true, foldMat);
        auto* leRho = makeCalcEdit(initRho, QStringLiteral("kg/mm³"), true, foldMat);

        // 宽栏沿用标准标签列，窄栏给数值、单位和行内操作留出整行。
        class FlexValueRow final : public QWidget
        {
        public:
            FlexValueRow(const QString& caption, MxFunctions::mCalcLineEdit* edit, QWidget* parent, QWidget* field = nullptr)
                : QWidget(parent), m_edit(edit), m_field(field ? field : edit)
            {
                setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                auto* row = new QHBoxLayout(this);
                row->setContentsMargins(0, 0, 0, 0);
                row->addWidget(new PanelLabel(caption, this));
                row->addWidget(m_field);
                connect(edit, &QLineEdit::editingFinished, this, &FlexValueRow::arrange);
                arrange();
            }

            void arrange()
            {
                using MxFunctions::UiMetrics;
                const int available = width() - UiMetrics::labelWidth() - UiMetrics::columnGap();
                const int needed = m_edit->fontMetrics().horizontalAdvance(m_edit->text()) +
                                   m_edit->textMargins().right() + 2 * UiMetrics::fieldInset();
                const int editMin = m_edit->minimumSizeHint().width();
                const int extra = std::max(0, m_field->minimumSizeHint().width() - editMin);
                const bool stack = available < std::max(needed, editMin) + extra;
                auto* row = static_cast<QBoxLayout*>(layout());
                row->setDirection(stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
                row->setSpacing(stack ? UiMetrics::rowGap() : UiMetrics::columnGap());
            }

        protected:
            void resizeEvent(QResizeEvent* event) override
            {
                QWidget::resizeEvent(event);
                arrange();
            }

        private:
            MxFunctions::mCalcLineEdit* m_edit;
            QWidget* m_field;
        };
        auto* densityRow = new FlexValueRow(QStringLiteral("密度:"), leRho, foldMat);

        connect(cmbFlexMat, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
            if (idx <= 0 || !m_host.assemblyDoc)
                return;
            const uint32_t pickedMid = cmbFlexMat->itemData(idx).toUInt();
            if (const auto* mat = m_host.assemblyDoc->findMaterialById(pickedMid))
            {
                QSignalBlocker b1(leE), b2(leNu), b3(leRho);
                leE->setValue(mat->youngModulusMPa);
                leNu->setValue(mat->poissonRatio);
                leRho->setValue(mat->densityKgPerMm3);
                densityRow->arrange();
            }
        });
        connect(btnManageFlexMat, &QToolButton::clicked, panel, [=] {
            openMaterialManagerFromWorkbench(cmbFlexMat->currentData().toUInt());
        });

        auto* usePartMaterial=new QPushButton("读取部件材料",foldMat);
        usePartMaterial->setToolTip("读取绑定部件显式指定的同一种材料。无法确定时保留当前输入。");
        MxMotionExt::styleMotionSecondaryButton(usePartMaterial);
        foldMat->addRow(QStringLiteral("选择材料:"), flexMatRow);
        foldMat->addRow(usePartMaterial);
        foldMat->addRow(QStringLiteral("弹性模量:"), leE);
        foldMat->addRow(QStringLiteral("泊松比:"),   leNu);
        foldMat->addRow(densityRow);
        panel->addSection(foldMat);

        // 3. 网格参数
        auto* foldMesh = new MechMainWindow::FoldSection(QStringLiteral("网格参数"), panel->bodyWidget());
        double initElemSz = row.value(QStringLiteral("elementSize")).toDouble(0.0);
        if (initElemSz <= 0.0) initElemSz = row.value(QStringLiteral("meshSize")).toDouble(0.0);
        if (initElemSz <= 0.0) initElemSz = recommendAutoFlexElementSize(comboInt(cmbBody, -1));

        auto* elemSizeWrap = new QWidget(foldMesh);
        auto* elemSizeLay  = new QHBoxLayout(elemSizeWrap);
        elemSizeLay->setContentsMargins(0, 0, 0, 0);
        elemSizeLay->setSpacing(4);
        auto* leMeshSize = makeCalcEdit(initElemSz, QStringLiteral("mm"), true, elemSizeWrap);
        auto* btnResetElemSize = new QToolButton(elemSizeWrap);
        btnResetElemSize->setIcon(iconRes("post/reset.png"));
        btnResetElemSize->setToolTip(QStringLiteral("恢复所选运动体的自适应推荐网格尺寸"));
        btnResetElemSize->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
        elemSizeLay->addWidget(leMeshSize, 1);
        elemSizeLay->addWidget(btnResetElemSize, 0);

        // 折叠组按内容的 sizeHint 限制展开高度，换行文字需按实际列宽上报行高。
        class FlexSummaryLabel final : public QLabel
        {
        public:
            explicit FlexSummaryLabel(QWidget* parent) : QLabel(parent)
            {
                setWordWrap(true);
                setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            }

            // 表单预排版使用理想列宽，避免它再次按较宽的一列把文字压成单行。
            bool hasHeightForWidth() const override { return false; }

            QSize sizeHint() const override
            {
                QSize hint = QLabel::sizeHint();
                if (width() > 0 && !text().isEmpty())
                    hint.setHeight(heightForWidth(width()));
                return hint;
            }

        protected:
            void resizeEvent(QResizeEvent* event) override
            {
                QLabel::resizeEvent(event);
                if (event->oldSize().width() != width())
                    updateGeometry();
            }
        };
        auto* lblMeshStats = new FlexSummaryLabel(foldMesh);
        lblMeshStats->setObjectName(QStringLiteral("mxAutoFlexMeshStatsLbl"));

        auto* meshSizeRow = new FlexValueRow(QStringLiteral("单元尺寸:"), leMeshSize, foldMesh, elemSizeWrap);
        foldMesh->addRow(meshSizeRow);
        foldMesh->addRow(QStringLiteral("网格统计:"), lblMeshStats);
        panel->addSection(foldMesh);

        const bool importedVolume=!row.value("mesh").toObject().value("tetrahedra").toArray().isEmpty() ||
                                  !row.value("meshFile").toString().isEmpty();
        if (importedVolume) {
            elemSizeWrap->setEnabled(false);
            elemSizeWrap->setToolTip("使用导入的体网格，修改材料、接口或阻尼不会重新剖分。");
        }
        auto refreshMeshStatsLabel = [=] {
            const auto current=m_motionDoc.entity("autoFlexBodies",autoFlexId);
            const auto mesh=current.value("mesh").toObject();
            if (!mesh.value("tetrahedra").toArray().isEmpty()) {
                lblMeshStats->setText(QString("内嵌网格 · %1 节点 / %2 四面体").arg(mesh.value("nodes").toArray().size())
                                      .arg(mesh.value("tetrahedra").toArray().size()));
                return;
            }
            std::size_t nNodes = 0, nTets = 0, nSpiders = 0;
            if (m_host.assemblyDoc)
            {
                const int bid = comboInt(cmbBody, -1);
                for (int pid : m_motionDoc.bodyPartBindings.value(bid))
                {
                    if (pid <= 0) continue;
                    const auto* nd = m_host.assemblyDoc->node(static_cast<uint32_t>(pid));
                    if (!nd || nd->isSubAssembly) continue;
                    if (const auto* pm = m_host.resolveNodeMesh(nd->nodeId, nd->protoId))
                    {
                        for (const auto& v : pm->nodes)
                            if (v.topoDim != 4) ++nNodes;
                        nTets    += pm->tets.size();
                        nSpiders += pm->rbeSpiders.size();
                    }
                }
            }
            lblMeshStats->setText(nTets > 0
                ? QStringLiteral("%1 节点 / %2 四面体 · %3 处 RBE2").arg(nNodes).arg(nTets).arg(nSpiders)
                : QStringLiteral("尚未剖分体网格"));
        };
        refreshMeshStatsLabel();

        // 4. 模态分析参数
        auto* foldModal = new MechMainWindow::FoldSection(QStringLiteral("模态分析参数"), panel->bodyWidget());
        auto* spModes = new QSpinBox(foldModal);
        spModes->setObjectName(QStringLiteral("mxAutoFlexModeCount"));
        spModes->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spModes->setRange(1, 1000);
        spModes->setValue(row.value(QStringLiteral("modeCount")).toInt(10));
        const auto settings=MotionOcc::NativeFlexSettings::read(row);
        auto* leFreqCutoff = makeCalcEdit(settings.cutoff, QStringLiteral("Hz"), true, foldModal);
        leFreqCutoff->setObjectName("mxAutoFlexCutoff");
        leFreqCutoff->setToolTip("0 表示不限制频率。实际保留阶数还受接口边界和可用自由度限制。");
        foldModal->addRow(QStringLiteral("模态数:"),   spModes);
        foldModal->addRow(QStringLiteral("截断频率:"), leFreqCutoff);
        auto* suggestModes=new QPushButton("按频带检查保留阶数",foldModal);
        suggestModes->setObjectName("mxFlexSuggestModes");
        MxMotionExt::styleMotionSecondaryButton(suggestModes);
        suggestModes->setToolTip("临时取消频率截断，计算当前接口下的固有频率。根据给定频带检查应保留的主模态数。");
        auto* advice=new FlexSummaryLabel(foldModal);
        advice->setObjectName("mxFlexModeAdvice");
        auto* adoptModes=new QPushButton("使用建议阶数",foldModal);
        adoptModes->setObjectName("mxFlexAdoptModes");
        MxMotionExt::styleMotionSecondaryButton(adoptModes);
        foldModal->addRow(suggestModes);
        foldModal->addRow(advice);
        foldModal->addRow(adoptModes);
        foldModal->setRowVisible(advice,false);
        foldModal->setRowVisible(adoptModes,false);
        panel->addSection(foldModal);

        // 5. 界面连接参数
        auto* foldConn = new MechMainWindow::FoldSection(QStringLiteral("界面连接参数"), panel->bodyWidget());
        auto* leConnRad = makeCalcEdit(row.value(QStringLiteral("connectionRadius")).toDouble(0.0), QStringLiteral("mm"), true, foldConn);
        foldConn->addRow(QStringLiteral("影响半径:"), leConnRad);
        panel->addSection(foldConn);

        // 6. 阻尼参数
        auto* foldDamp = new MechMainWindow::FoldSection(QStringLiteral("阻尼参数"), panel->bodyWidget());
        auto* cmbDampType = new QComboBox(foldDamp);
        cmbDampType->addItem(QStringLiteral("无阻尼"),   0);
        cmbDampType->addItem(QStringLiteral("模态阻尼"), 1);
        cmbDampType->addItem(QStringLiteral("瑞利阻尼"), 2);
        cmbDampType->setObjectName("mxAutoFlexDampingType");
        cmbDampType->setCurrentIndex(std::clamp(settings.dampingType, 0, 2));
        MxMotionExt::makeComboCompactShrinkable(cmbDampType, 4);

        auto* leDampRatio = makeCalcEdit(settings.ratio,QString(),true,foldDamp);
        auto* leRayAlpha = makeCalcEdit(settings.mass,QStringLiteral("1/s"),true,foldDamp);
        auto* leRayBeta = makeCalcEdit(settings.stiffness,QStringLiteral("s"),true,foldDamp);
        leDampRatio->setObjectName("mxAutoFlexDampingRatio");
        leRayAlpha->setObjectName("mxAutoFlexRayleighMass");
        leRayBeta->setObjectName("mxAutoFlexRayleighStiffness");
        leDampRatio->setToolTip("无量纲阻尼比，0.02 表示 2%。");
        leRayAlpha->setToolTip("质量比例项，单位 1/s。阻尼矩阵为 αM + βK。");
        leRayBeta->setToolTip("刚度比例项，单位 s。阻尼矩阵为 αM + βK。");

        foldDamp->addRow(QStringLiteral("阻尼类型:"),   cmbDampType);
        foldDamp->addRow(QStringLiteral("模态阻尼比:"), leDampRatio);
        foldDamp->addRow(QStringLiteral("质量系数 α:"), leRayAlpha);
        foldDamp->addRow(QStringLiteral("刚度系数 β:"), leRayBeta);
        panel->addSection(foldDamp);

        auto syncDampVisibility = [=] {
            const int dt = cmbDampType->currentData().toInt();
            foldDamp->setRowVisible(leDampRatio, dt == 1);
            foldDamp->setRowVisible(leRayAlpha,  dt == 2);
            foldDamp->setRowVisible(leRayBeta,   dt == 2);
            foldDamp->refreshLayout();
        };
        connect(cmbDampType, qOverload<int>(&QComboBox::currentIndexChanged), panel, syncDampVisibility);
        syncDampVisibility();

        // 7. 接口耦合与模态检查（默认折叠）
        auto* foldCoupling = new MechMainWindow::FoldSection(
            QStringLiteral("接口耦合与模态检查"), panel->bodyWidget(), QColor(), true);
        auto* cmbIfMode = new QComboBox(foldCoupling);
        cmbIfMode->addItem(QStringLiteral("按位置自动分组"), QStringLiteral("Independent"));
        cmbIfMode->addItem(QStringLiteral("共享刚体综合接口"), QStringLiteral("SharedBody"));
        const int ifmIdx = cmbIfMode->findData(row.value(QStringLiteral("interfaceMode")).toString(QStringLiteral("SharedBody")));
        if (ifmIdx >= 0) cmbIfMode->setCurrentIndex(ifmIdx);
        MxMotionExt::makeComboCompactShrinkable(cmbIfMode, 4);

        auto* cmbModalMode = new QComboBox(foldCoupling);
        cmbModalMode->addItem(QStringLiteral("标准 Craig-Bampton 模态"), QStringLiteral("NormalModes"));
        cmbModalMode->addItem(QStringLiteral("含静力残余向量增强"),      QStringLiteral("ResidualVector"));
        const int mamIdx = cmbModalMode->findData(row.value(QStringLiteral("modalAnalysisMode")).toString(QStringLiteral("NormalModes")));
        if (mamIdx >= 0) cmbModalMode->setCurrentIndex(mamIdx);
        MxMotionExt::makeComboCompactShrinkable(cmbModalMode, 4);

        auto* btnIfGroups = new QPushButton(QStringLiteral("共点识别与接口分组…"), foldCoupling);
        btnIfGroups->setObjectName("mxEditFlexInterfaces");
        btnIfGroups->setProperty("mxBtnNoMinCap", true);
        btnIfGroups->setFixedHeight(25);
        btnIfGroups->setToolTip(QStringLiteral("检查重合点、按运动副分组并核对网格节点。"));
        auto* btnExportInp = new QPushButton(QStringLiteral("导出模态计算模型…"), foldCoupling);
        btnExportInp->setObjectName(QStringLiteral("mxAutoFlexExportInpBtn"));
        btnExportInp->setProperty("mxBtnNoMinCap", true);
        btnExportInp->setFixedHeight(25);
        btnExportInp->setToolTip(QStringLiteral("导出固定接口模态模型，包含当前体网格、材料、接口节点集、平移约束和频率提取设置。"));

        foldCoupling->addRow(QStringLiteral("接口模式:"), cmbIfMode);
        foldCoupling->addRow(QStringLiteral("缩减模式:"), cmbModalMode);
        foldCoupling->addRow(btnIfGroups);
        auto* portStatus=new QLabel(foldCoupling);
        portStatus->setObjectName("mxAutoPortStatus");
        portStatus->setWordWrap(true);
        foldCoupling->addRow(portStatus);
        auto updatePorts=[=] {
            const auto current=m_motionDoc.entity("autoFlexBodies",autoFlexId);
            const auto plan=MotionOcc::planFlexInterfaces(m_motionDoc,current);
            if (!plan.error.isEmpty()) portStatus->setText(plan.error);
            else {
                const bool shared=current.value("interfaceMode").toString("SharedBody")=="SharedBody";
                const auto info=shared?QStringLiteral("共享刚体接口"):
                        plan.ports.isEmpty()?QStringLiteral("按位置搜索"):
                        current.value("interfaceJointGroups").toArray().isEmpty() ?
                            QString("自动归入 %1 个接口组").arg(plan.ports.size()) : QString("%1 个指定接口组").arg(plan.ports.size());
                portStatus->setText(QString("%1 个运动副，%2。%3").arg(plan.attachments.size()).arg(info,plan.diagnostics.join("。")));
            }
        };
        updatePorts();
        foldCoupling->addRow(btnExportInp);
        panel->addSection(foldCoupling);

        // 建议行展开时让宿主滚动区容纳各组的实际高度，避免挤压相邻表单。
        auto* bodyLayout = panel->bodyLayout();
        bodyLayout->setSizeConstraint(QLayout::SetMinimumSize);
        for (int i = 0; i < bodyLayout->count(); ++i) {
            if (auto* fold = qobject_cast<MechMainWindow::FoldSection*>(bodyLayout->itemAt(i)->widget()))
                fold->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto saveFlexRecord = [=](bool forceRemeshRequest) -> bool {
            const QJsonObject prevRow = m_motionDoc.entity(QStringLiteral("autoFlexBodies"), autoFlexId);
            foldModal->setRowVisible(advice,false);
            foldModal->setRowVisible(adoptModes,false);
            const int prevBody = prevRow.value(QStringLiteral("targetBodyId")).toInt(-1);
            const double prevSz = prevRow.value(QStringLiteral("elementSize")).toDouble(
                prevRow.value(QStringLiteral("meshSize")).toDouble(0.0));
            const int nextBody = comboInt(cmbBody, -1);
            const double nextSz = importedVolume ? prevSz : std::max(0.5, leMeshSize->value());

            QJsonObject updated = prevRow.isEmpty() ? row : prevRow;
            const bool needRemesh = !importedVolume && (forceRemeshRequest || nextBody!=prevBody ||
                                                        std::abs(nextSz-prevSz)>1.e-4);
            if (needRemesh && !updated.value("attachGroups").toArray().isEmpty()) {
                updateAlarm("重新剖分会改变节点序号，请先在接口分组中清空手动节点表。");
                leMeshSize->setValue(prevSz);
                meshSizeRow->arrange();
                cmbBody->setBodyId(prevBody,false);
                return false;
            }
            if (nextBody!=prevBody) updated.remove("interfaceJointGroups");
            updated[QStringLiteral("enabled")]           = chkEnabled->isChecked();
            updated[QStringLiteral("targetBodyId")]      = nextBody;
            updated[QStringLiteral("elementSize")]       = nextSz;
            updated[QStringLiteral("meshSize")]          = nextSz;
            updated[QStringLiteral("connectionRadius")]  = leConnRad->value();
            updated[QStringLiteral("modeCount")]         = spModes->value();
            if (!leFreqCutoff->hasAcceptableInput() || !leRayAlpha->hasAcceptableInput() ||
                !leRayBeta->hasAcceptableInput() || !leDampRatio->hasAcceptableInput()) {
                updateAlarm("截断频率和阻尼参数须为非负值，请检查单位。");
                return false;
            }
            MotionOcc::NativeFlexSettings{cmbDampType->currentData().toInt(),leDampRatio->value(),
                leRayAlpha->value(),leRayBeta->value(),leFreqCutoff->value()}.write(updated);
            updated[QStringLiteral("interfaceMode")]     = cmbIfMode->currentData().toString();
            updated[QStringLiteral("modalAnalysisMode")] = cmbModalMode->currentData().toString();

            QJsonArray attArr;
            for (int nid : *attachNodes)
                if (nid > 0) attArr.append(nid);
            updated[QStringLiteral("attachPoints")] = attArr;

            const uint32_t selFlexMatId = cmbFlexMat->currentData().toUInt();
            if (selFlexMatId != 0)
                updated[QStringLiteral("materialId")] = static_cast<int>(selFlexMatId);
            else
                updated.remove(QStringLiteral("materialId"));

            if (!leE->hasAcceptableInput() || !leNu->hasAcceptableInput() || !leRho->hasAcceptableInput() ||
                !(leE->value()>0 && leRho->value()>0 && leNu->value()>-1 && leNu->value()<.5)) {
                updateAlarm("弹性模量和密度须为正值，泊松比应大于 −1 且小于 0.5。");return false;
            }
            QJsonObject savedMatObj{
                {QStringLiteral("youngModulus"), leE->value()},
                {QStringLiteral("poissonRatio"), leNu->value()},
                {QStringLiteral("density"),      leRho->value()}
            };
            if (selFlexMatId != 0)
                savedMatObj[QStringLiteral("name")] = cmbFlexMat->currentText();
            updated[QStringLiteral("material")] = savedMatObj;
            upsertMotionEntityLive(QStringLiteral("autoFlexBodies"), updated,
                                   QStringLiteral("更新自动柔性体 %1").arg(updated.value(QStringLiteral("name")).toString()));
            updateAlarm(computeEntityValidationIssue(QStringLiteral("autoFlexBodies"), updated));
            updatePorts();
            if (!MotionOcc::planFlexInterfaces(m_motionDoc,updated).error.isEmpty()) {
                updateAlarm("连接位置重合或接口组已改变，请在接口节点组中确认。");
                return false;
            }

            if (importedVolume && m_motionDoc.bodyPartBindings.value(nextBody).isEmpty()) {
                refreshMeshStatsLabel();
                return true;
            }
            QString meshErr;
            if (!generateAndPreviewAutoFlexMesh(autoFlexId, needRemesh, &meshErr))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("柔性体网格剖分"), meshErr);
                return false;
            }
            refreshMeshStatsLabel();
            return true;
        };

        // 视口拾取有限元附着节点
        connect(btnPickAttach, &QPushButton::toggled, panel, [=](bool active) {
            if (!active)
            {
                if (MxUi::MxPickTargetHub::instance().isActiveOwner(btnPickAttach))
                    MxUi::MxPickTargetHub::instance().deactivateReceiver(btnPickAttach);
                return;
            }
            MxUi::MxPickTargetHub::instance().activateReceiver(
                btnPickAttach,
                [=](const MxGeo::MxAssemblyDocument& doc, const MxGeo::SmartPickHit& hit, float) -> bool {
                    if (!m_host.prototypeMeshes && !m_host.instanceMeshes)
                        return false;
                    const int bid = comboInt(cmbBody, -1);
                    int bestNode1Based = -1;
                    float bestD2 = std::numeric_limits<float>::max();
                    QVector3D bestWorld(0, 0, 0);
                    int runningOffset = 0;
                    for (int pid : m_motionDoc.bodyPartBindings.value(bid))
                    {
                        if (pid <= 0) continue;
                        const auto* nd = doc.node(static_cast<uint32_t>(pid));
                        if (!nd || nd->isSubAssembly) continue;
                        const auto* pm = m_host.resolveNodeMesh(nd->nodeId, nd->protoId);
                        if (!pm) continue;
                        const QMatrix4x4 wm = doc.effectiveWorldMatrix(nd->nodeId, 0.0f);
                        for (std::size_t ni = 0; ni < pm->nodes.size(); ++ni)
                        {
                            const auto& vn = pm->nodes[ni];
                            if (vn.topoDim == 4) continue;
                            const QVector3D wp = wm.map(vn.pos);
                            const float d2 = (wp - hit.worldHitPoint).lengthSquared();
                            if (d2 < bestD2)
                            {
                                bestD2 = d2;
                                bestNode1Based = runningOffset + static_cast<int>(ni) + 1;
                                bestWorld = wp;
                            }
                        }
                        runningOffset += static_cast<int>(pm->nodes.size());
                    }
                    if (bestNode1Based <= 0)
                        return false;
                    auto found = std::find(attachNodes->begin(), attachNodes->end(), bestNode1Based);
                    if (found == attachNodes->end())
                        attachNodes->push_back(bestNode1Based);
                    else
                        attachNodes->erase(found);
                    refreshAttachLabel();
                    setPanelTransientMarkers({{bestWorld, QColor(0, 180, 255), 6.5f}}, {});
                    saveFlexRecord(false);
                    return true;
                },
                [btnPickAttach] {
                    if (btnPickAttach) { QSignalBlocker b(btnPickAttach); btnPickAttach->setChecked(false); }
                });
        });
        connect(btnClearAttach, &QToolButton::clicked, panel, [=] {
            attachNodes->clear();
            refreshAttachLabel();
            setPanelTransientMarkers({}, {});
            saveFlexRecord(false);
        });

        connect(btnIfGroups, &QPushButton::clicked, panel, [=] {
            auto draft=m_motionDoc.entity("autoFlexBodies",autoFlexId);
            draft["interfaceMode"]=cmbIfMode->currentData().toString();
            draft["targetBodyId"]=comboInt(cmbBody,-1);
            if (!editFlexInterfaces(m_host.mainWindow,m_host,m_motionDoc,draft)) return;
            const QSignalBlocker blocker(cmbIfMode);
            cmbIfMode->setCurrentIndex(cmbIfMode->findData(draft.value("interfaceMode").toString()));
            if (!draft.contains("attachPoints")) {
                attachNodes->clear();
                refreshAttachLabel();
            }
            foldModal->setRowVisible(advice,false);
            foldModal->setRowVisible(adoptModes,false);
            upsertMotionEntityLive("autoFlexBodies",draft,QStringLiteral("更新柔性体接口分组"));
            updatePorts();
            QString why;
            if (!m_motionDoc.bodyPartBindings.value(comboInt(cmbBody,-1)).isEmpty() &&
                !generateAndPreviewAutoFlexMesh(autoFlexId,false,&why)) updateAlarm(why);
            else updateAlarm(QString());
            refreshMeshStatsLabel();
        });

        connect(cmbBody, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) {
            const int bid = comboInt(cmbBody, -1);
            attachNodes->clear();
            refreshAttachLabel();
            leMeshSize->setValue(recommendAutoFlexElementSize(bid));
            meshSizeRow->arrange();
            saveFlexRecord(false);
            applyTemporaryFlexFocusGhosting(bid);
        });
        connect(btnResetElemSize, &QToolButton::clicked, panel, [=] {
            leMeshSize->setValue(recommendAutoFlexElementSize(comboInt(cmbBody, -1)));
            meshSizeRow->arrange();
            saveFlexRecord(true);
        });
        connect(leMeshSize, &QLineEdit::editingFinished, panel, [=] { saveFlexRecord(false); });

        connect(chkEnabled, &QCheckBox::toggled, panel, [=](bool) { saveFlexRecord(false); });
        for (auto* ed : {leE, leNu, leRho, leFreqCutoff, leConnRad, leDampRatio, leRayAlpha, leRayBeta})
            connect(ed, &QLineEdit::editingFinished, panel, [=] { saveFlexRecord(false); });
        connect(spModes, qOverload<int>(&QSpinBox::valueChanged), panel, [=](int) { saveFlexRecord(false); });
        for (QComboBox* c : {cmbDampType, cmbIfMode, cmbModalMode})
            connect(c, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { saveFlexRecord(false); });

        // 操作按用途分两行，避免四个按钮的最小宽度之和撑开整个滚动区。
        auto* actionRow = new QWidget(panel->bodyWidget());
        actionRow->setObjectName(QStringLiteral("mxAutoFlexActionRow"));
        actionRow->setMinimumWidth(0);
        actionRow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* actionLay = new QGridLayout(actionRow);
        actionLay->setContentsMargins(0, MxFunctions::UiMetrics::rowGap(), 0, 0);
        actionLay->setSpacing(MxFunctions::UiMetrics::rowGap());
        actionLay->setColumnStretch(0, 1);
        actionLay->setColumnStretch(1, 1);

        auto* btnExportMnf    = new QPushButton(QStringLiteral("导出 MNF"), actionRow);
        btnExportMnf->setObjectName(QStringLiteral("mxAutoFlexExportMnfBtn"));
        btnExportMnf->setToolTip(QStringLiteral("将当前自动柔性体的模态缩减结果导出为标准 .mnf 模态中性文件"));
        auto* btnInspectModes = new QPushButton(QStringLiteral("模态检查"), actionRow);
        btnInspectModes->setObjectName(QStringLiteral("mxAutoFlexInspectModesBtn"));
        btnInspectModes->setToolTip(QStringLiteral("三维预览各阶固有频率、周期与归一化模态振型动画，支持导出 CSV。"));
        auto* btnSave         = new QPushButton(QStringLiteral("确定"), actionRow);
        btnSave->setToolTip(QStringLiteral("保存并启用当前自动柔性体，若同刚体已绑定外部 MNF 将自动停用外部 MNF"));
        auto* btnCancel       = new QPushButton(QStringLiteral("取消"), actionRow);
        btnCancel->setToolTip(QStringLiteral("放弃修改并关闭自动柔性体面板"));

        for (QPushButton* b : {btnExportMnf, btnInspectModes, btnSave, btnCancel})
        {
            b->setProperty("mxBtnNoMinCap", true);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        MxMotionExt::styleMotionSecondaryButton(btnExportMnf);
        MxMotionExt::styleMotionSecondaryButton(btnInspectModes);
        MxMotionExt::styleMotionPrimaryButton(btnSave);
        MxMotionExt::styleMotionSecondaryButton(btnCancel);

        actionLay->addWidget(btnExportMnf, 0, 0);
        actionLay->addWidget(btnInspectModes, 0, 1);
        actionLay->addWidget(btnSave, 1, 0);
        actionLay->addWidget(btnCancel, 1, 1);
        panel->bodyLayout()->insertWidget(std::max(0, panel->bodyLayout()->count() - 1), actionRow);

        connect(btnExportMnf, &QPushButton::clicked, panel, [=] {
            if (!saveFlexRecord(false))
                return;
            const QString curName = m_motionDoc.entity(QStringLiteral("autoFlexBodies"), autoFlexId)
                                        .value(QStringLiteral("name")).toString(QStringLiteral("autoflex"));
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出模态中性文件"),
                curName + QStringLiteral(".mnf"),
                QStringLiteral("模态中性文件 (*.mnf)"));
            if (outPath.isEmpty())
                return;
            QString err;
            if (!exportAutoFlexToMnfFile(autoFlexId, outPath, &err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出 MNF 失败"), err);
            else
                logMessage(QStringLiteral("[自动柔性体] 已导出模态中性文件：%1").arg(outPath));
        });

        connect(usePartMaterial,&QPushButton::clicked,panel,[=] {
            auto ids=m_motionDoc.bodyPartBindings.value(comboInt(cmbBody,-1));
            QJsonObject candidate;
            QString name;
            for (int id:ids) {
                const auto* node=m_host.assemblyDoc?m_host.assemblyDoc->node(uint32_t(id)):nullptr;
                if (!node || !node->material.fromCadExplicit) {
                    updateAlarm("请先为每个绑定部件指定材料，或在此手工填写。");return;
                }
                const auto& m=node->material;
                QJsonObject values{{"e",m.youngModulusMPa},{"rho",m.densityKgPerMm3},{"nu",m.poissonRatio}};
                if (!candidate.isEmpty() && values!=candidate) {updateAlarm("绑定部件有多种材料，请拆分柔体或明确等效材料。");return;}
                candidate=values;name=m.name;
            }
            if (candidate.isEmpty()) {updateAlarm("当前运动体没有绑定部件，可直接使用网格材料或手工填写。");return;}
            cmbFlexMat->setCurrentIndex(std::max(0,cmbFlexMat->findText(name)));
            leE->setValue(candidate["e"].toDouble());leNu->setValue(candidate["nu"].toDouble());leRho->setValue(candidate["rho"].toDouble());
            densityRow->arrange();
            saveFlexRecord(false);
        });
        connect(suggestModes,&QPushButton::clicked,panel,[=] {
            const double band=leFreqCutoff->value();
            if (band<=0) {updateAlarm("请先输入需要覆盖的最高频率。0 代表不截断，无法据此推荐阶数。");return;}
            if (!saveFlexRecord(false)) return;
            MotionOcc::NativeMotionInput prepared;
            QString error;
            if (!prepareModalBody(autoFlexId,prepared,error) || !prepared.geometry || prepared.geometry->flexBodies.empty()) {
                updateAlarm(error.isEmpty()?"请启用当前柔性体后重试。":error);return;
            }
            auto geometry=std::make_shared<MotionOcc::NativeMotionGeometry>(*prepared.geometry);
            auto& def=geometry->flexBodies.front().definition;
            def["frequencyCutoffHz"]=0.;def["freqCutoff"]=0.;
            def["modalAnalysisMode"]="NormalModes";
            def["modeCount"]=std::max(8,std::min(1000,spModes->value()+2));
            prepared.geometry=geometry;
            MotionOcc::RigidFlexResult result;
            MxUi::AsyncTaskOptions options;
            options.title="检查保留阶数";options.initialStage="按实际材料、网格和接口计算未截断的主模态…";
            options.cancellable=false;options.indeterminate=true;options.parent=m_host.mainWindow;
            const bool ok=MxUi::runAsyncWithProgress(options,[&](MxUi::AsyncTaskContext&) {
                return MotionOcc::inspectNativeFlexModes(prepared,autoFlexId,result,error)==MotionOcc::SolveStatus::Completed;
            });
            if (!ok || result.modalBasis.frequenciesHz.empty()) {updateAlarm(error.isEmpty()?"没有可用主模态。":error);return;}
            auto hz=result.modalBasis.frequenciesHz;
            std::sort(hz.begin(),hz.end());
            const int count=int(std::upper_bound(hz.begin(),hz.end(),band)-hz.begin());
            if (count==0) advice->setText(QString("首阶 %1 Hz 已超出频带。请提高截止频率。").arg(hz.front(),0,'g',6));
            else if (count==int(hz.size())) advice->setText(QString("已查 %1 阶，最高 %2 Hz，未越过频带上限。请增大阶数后复查。").arg(count).arg(hz.back(),0,'g',6));
            else {
                advice->setText(QString("建议保留 %1 阶主模态。第 %1 阶 %2 Hz，下一阶 %3 Hz。请用更高阶数复算关键响应。")
                                .arg(count).arg(hz[count-1],0,'g',6).arg(hz[count],0,'g',6));
                adoptModes->setProperty("count",count);
                foldModal->setRowVisible(adoptModes,true);
            }
            foldModal->setRowVisible(advice,true);
            foldModal->refreshLayout();
            // 结果靠近视口底部时，把新增的建议及可用操作滚入视野。
            QTimer::singleShot(0, advice, [advice, adoptModes] {
                QWidget* last = adoptModes->isVisible() ? static_cast<QWidget*>(adoptModes) : advice;
                for (auto* w = last->parentWidget(); w; w = w->parentWidget()) {
                    if (auto* area = qobject_cast<QScrollArea*>(w)) {
                        const int bottom = last->mapTo(area->viewport(), QPoint(0, last->height())).y();
                        const int overflow = bottom + MxFunctions::UiMetrics::rowGap() - area->viewport()->height();
                        if (overflow > 0) {
                            auto* bar = area->verticalScrollBar();
                            bar->setValue(bar->value() + overflow);
                        }
                        break;
                    }
                }
            });
        });
        connect(adoptModes,&QPushButton::clicked,panel,[=] {spModes->setValue(adoptModes->property("count").toInt());});
        connect(btnExportInp, &QPushButton::clicked, panel, [=] {
            if(saveFlexRecord(false))openFlexDeckDialog(autoFlexId);
        });

        connect(btnInspectModes, &QPushButton::clicked, panel, [=] {
            if (saveFlexRecord(false))
                openModalInspectorPanel(autoFlexId);
        });
        connect(btnSave, &QPushButton::clicked, panel, [=] {
            if (saveFlexRecord(false))
            {
                if (auto* ph = MechCommon::panelHostRef())
                    ph->unEditInfoWindow();
            }
        });
        connect(btnCancel, &QPushButton::clicked, panel, [] {
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        });

        updateAlarm(computeEntityValidationIssue(QStringLiteral("autoFlexBodies"), row));

        panel->setTeardownCallback([this] {
            restoreTemporaryFlexFocusGhosting();
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });

        panelHost->setMainWidget(panel);
        applyTemporaryFlexFocusGhosting(comboInt(cmbBody, -1));
        panelHost->activatePanelDock();
    }

    void MxMotionWorkbench::openImportedMnfPanel(int mnfId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("importedMnfBodies"), mnfId);
        if (row.isEmpty())
            return;
        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("importedMnfBodies");
        m_activeEditEntityId   = mnfId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("importedMnfBodies"), m_motionDoc);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("导入模态中性文件 MNF"), false);
        panel->setObjectName(QStringLiteral("mMotionImportedMnfPanel"));
        panel->setCommitBarVisible(false);

        // 1. 基础信息
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基础信息"), panel->bodyWidget());
        auto* cmbBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QString(),
            row.value(QStringLiteral("targetBodyId")).toInt(0), false, foldBasic);

        auto* fileWrap = new QWidget(foldBasic);
        auto* fileLay  = new QHBoxLayout(fileWrap);
        fileLay->setContentsMargins(0, 0, 0, 0);
        fileLay->setSpacing(4);
        auto* edtPath   = new QLineEdit(row.value(QStringLiteral("mnfFile")).toString(), fileWrap);
        auto* btnBrowse = new QPushButton(QStringLiteral("浏览…"), fileWrap);
        btnBrowse->setProperty("mxBtnNoMinCap", true);
        btnBrowse->setFixedHeight(24);
        btnBrowse->setToolTip(QStringLiteral("选择外部模态中性文件 mnf"));
        fileLay->addWidget(edtPath, 1);
        fileLay->addWidget(btnBrowse, 0);

        auto* chkEnabled = new QCheckBox(QStringLiteral("启用"), foldBasic);
        chkEnabled->setChecked(row.value(QStringLiteral("enabled")).toBool(true));

        auto* lblSummary = new QLabel(foldBasic);
        lblSummary->setObjectName(QStringLiteral("mxMnfPreviewSummaryLbl"));
        lblSummary->setWordWrap(true);

        foldBasic->addRow(QStringLiteral("目标运动体:"), cmbBody);
        foldBasic->addRow(QStringLiteral("MNF 文件:"),   fileWrap);
        foldBasic->addRow(QStringLiteral("状态:"),       chkEnabled);
        foldBasic->addRow(QStringLiteral("模态摘要:"),   lblSummary);
        panel->addSection(foldBasic);

        // 2. 模态与阻尼
        auto* foldModal = new MechMainWindow::FoldSection(QStringLiteral("模态与阻尼"), panel->bodyWidget());
        const auto mnfSettings=MotionOcc::NativeFlexSettings::read(row,true);
        auto* mnfDamping=new QComboBox(foldModal);
        mnfDamping->addItem("默认分频段",-1);
        mnfDamping->addItem("无阻尼",0);
        mnfDamping->addItem("模态阻尼",1);
        mnfDamping->addItem("瑞利阻尼",2);
        mnfDamping->setCurrentIndex(mnfDamping->findData(mnfSettings.dampingType));
        auto* leDamp = makeCalcEdit(mnfSettings.ratio,QString(),true,foldModal);
        auto* leMass = makeCalcEdit(mnfSettings.mass,"1/s",true,foldModal);
        auto* leStiff = makeCalcEdit(mnfSettings.stiffness,"s",true,foldModal);
        const bool initInvar = row.contains(QStringLiteral("quadraticInvariants"))
            ? row.value(QStringLiteral("quadraticInvariants")).toBool(true)
            : row.value(QStringLiteral("useInvar")).toBool(true);
        auto* chkUseInvar = new QCheckBox(QStringLiteral("启用二阶惯性耦合不变量 · INVAR5/9"), foldModal);
        chkUseInvar->setChecked(initInvar);
        foldModal->addRow("阻尼类型",mnfDamping);
        foldModal->addRow("模态阻尼比",leDamp);
        foldModal->addRow("质量系数 α",leMass);
        foldModal->addRow("刚度系数 β",leStiff);
        auto showDamping=[=] {
            const int code=mnfDamping->currentData().toInt();
            foldModal->setRowVisible(leDamp,code==1);
            foldModal->setRowVisible(leMass,code==2);
            foldModal->setRowVisible(leStiff,code==2);
        };
        showDamping();
        foldModal->addRow(chkUseInvar);
        panel->addSection(foldModal);

        // 3. 安装位姿与接口（写入 referenceTranslationMm / referenceEuler321Deg / jointBindings）
        auto* foldAlign = new MechMainWindow::FoldSection(QStringLiteral("安装位姿与接口"), panel->bodyWidget());
        const QVector3D initOff = row.contains(QStringLiteral("referenceTranslationMm"))
            ? readVec3Json(row.value(QStringLiteral("referenceTranslationMm")))
            : readVec3Json(row.value(QStringLiteral("positionOffset")));
        const QVector3D initEul = readVec3Json(row.value(QStringLiteral("referenceEuler321Deg")));

        auto* leOffX = makeCalcEdit(initOff.x(), QStringLiteral("mm"), false, foldAlign);
        auto* leOffY = makeCalcEdit(initOff.y(), QStringLiteral("mm"), false, foldAlign);
        auto* leOffZ = makeCalcEdit(initOff.z(), QStringLiteral("mm"), false, foldAlign);
        auto* leEulX = makeCalcEdit(initEul.x(), QStringLiteral("°"),  false, foldAlign);
        auto* leEulY = makeCalcEdit(initEul.y(), QStringLiteral("°"),  false, foldAlign);
        auto* leEulZ = makeCalcEdit(initEul.z(), QStringLiteral("°"),  false, foldAlign);

        auto* btnAlignCom = new QPushButton(QStringLiteral("对齐目标构件质心"), foldAlign);
        btnAlignCom->setProperty("mxBtnNoMinCap", true);
        btnAlignCom->setFixedHeight(25);
        btnAlignCom->setToolTip(QStringLiteral("将外部局部坐标导出的 MNF 质心一键平移对齐到所选 CAD 运动体质心"));

        auto* bindBtnWrap = new QWidget(foldAlign);
        auto* bindBtnLay  = new QHBoxLayout(bindBtnWrap);
        bindBtnLay->setContentsMargins(0, 0, 0, 0);
        bindBtnLay->setSpacing(4);
        auto* btnMatchIf = new QPushButton(QStringLiteral("自动匹配节点"), bindBtnWrap);
        btnMatchIf->setObjectName(QStringLiteral("mxMnfAutoMatchNodesBtn"));
        btnMatchIf->setToolTip(QStringLiteral("按空间最近距离将运动副铰点自动匹配至 MNF 外部接口节点"));
        auto* btnEditBindDlg = new QPushButton(QStringLiteral("调整接口绑定…"), bindBtnWrap);
        btnEditBindDlg->setToolTip(QStringLiteral("打开接口绑定表手动核对或指定各运动副对应的 MNF 接口节点"));
        for (QPushButton* b : {btnMatchIf, btnEditBindDlg})
        {
            b->setProperty("mxBtnNoMinCap", true);
            b->setFixedHeight(25);
            MxMotionExt::styleMotionSecondaryButton(b);
        }
        bindBtnLay->addWidget(btnMatchIf, 1);
        bindBtnLay->addWidget(btnEditBindDlg, 1);

        auto* lblMatchInfo = new QLabel(foldAlign);
        lblMatchInfo->setWordWrap(true);

        auto* btnPreviewModes = new QPushButton(QStringLiteral("查看振型…"), foldAlign);
        btnPreviewModes->setObjectName(QStringLiteral("mxMnfPreviewModesBtn"));
        btnPreviewModes->setProperty("mxBtnNoMinCap", true);
        btnPreviewModes->setFixedHeight(27);
        btnPreviewModes->setToolTip(QStringLiteral("打开模态检查器三维预览当前 MNF 柔性体的各阶固有频率与振型"));
        MxMotionExt::styleMotionPrimaryButton(btnPreviewModes);

        foldAlign->addRow(QStringLiteral("原点偏移 X:"), leOffX);
        foldAlign->addRow(QStringLiteral("原点偏移 Y:"), leOffY);
        foldAlign->addRow(QStringLiteral("原点偏移 Z:"), leOffZ);
        foldAlign->addRow(QStringLiteral("欧拉角 Rx:"),  leEulX);
        foldAlign->addRow(QStringLiteral("欧拉角 Ry:"),  leEulY);
        foldAlign->addRow(QStringLiteral("欧拉角 Rz:"),  leEulZ);
        foldAlign->addRow(btnAlignCom);
        foldAlign->addRow(bindBtnWrap);
        foldAlign->addRow(lblMatchInfo);
        foldAlign->addRow(btnPreviewModes);
        panel->addSection(foldAlign);

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto resolveMnfAssetPath = [this, edtPath]() -> QString {
            const QString raw = edtPath->text().trimmed();
            if (raw.isEmpty())
                return QString();
            if (QFileInfo::exists(raw))
                return raw;
            const QString resolved = m_motionDoc.assetPath(raw);
            return (!resolved.isEmpty() && QFileInfo::exists(resolved)) ? resolved : raw;
        };

        auto refreshMnfSummary = [=] {
            const QString p = resolveMnfAssetPath();
            if (p.isEmpty() || !QFileInfo::exists(p))
            {
                lblSummary->setText(QStringLiteral("未指定或未找到 MNF 文件"));
                return;
            }
            MotionOcc::RigidFlexResult preview;
            QString err;
            if (!MotionOcc::readMnfModePreview(p, preview, err))
            {
                lblSummary->setText(QStringLiteral("MNF 解析提示: %1").arg(err));
                return;
            }
            const int nNodes = static_cast<int>(preview.referenceNodes.size() / 3);
            const int nTris  = static_cast<int>(preview.surfaceTriangles.size() / 3);
            const int nModes = static_cast<int>(preview.modalBasis.frequenciesHz.size());
            const double f1  = nModes > 0 ? preview.modalBasis.frequenciesHz.front() : 0.0;
            lblSummary->setText(QStringLiteral("%1 节点 / %2 表面三角 / %3 阶模态 · 首阶 %4 Hz")
                .arg(nNodes).arg(nTris).arg(nModes).arg(f1, 0, 'f', 2));
        };
        refreshMnfSummary();

        auto commitMnfLive = [=] {
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("importedMnfBodies"), mnfId);
            if (updated.isEmpty()) updated = row;
            updated[QStringLiteral("enabled")]                = chkEnabled->isChecked();
            updated[QStringLiteral("targetBodyId")]           = comboInt(cmbBody, -1);
            updated[QStringLiteral("mnfFile")]                = edtPath->text().trimmed();
            if (!leMass->hasAcceptableInput() || !leStiff->hasAcceptableInput() || !leDamp->hasAcceptableInput()) {
                updateAlarm("阻尼参数须为非负值，请检查单位。");
                return;
            }
            MotionOcc::NativeFlexSettings{mnfDamping->currentData().toInt(),leDamp->value(),
                leMass->value(),leStiff->value()}.write(updated,true);
            updated[QStringLiteral("useInvar")]               = chkUseInvar->isChecked();
            updated[QStringLiteral("quadraticInvariants")]    = chkUseInvar->isChecked();
            updated[QStringLiteral("referenceTranslationMm")] = makeJsonArray3(leOffX->value(), leOffY->value(), leOffZ->value());
            updated[QStringLiteral("referenceEuler321Deg")]   = makeJsonArray3(leEulX->value(), leEulY->value(), leEulZ->value());
            updated[QStringLiteral("positionOffset")]         = makeVec3Json(leOffX->value(), leOffY->value(), leOffZ->value());

            upsertMotionEntityLive(QStringLiteral("importedMnfBodies"), updated);
            updateAlarm(computeEntityValidationIssue(QStringLiteral("importedMnfBodies"), updated));
            highlightDualBodiesInViewport(comboInt(cmbBody, -1), -1);
        };

        connect(btnBrowse, &QPushButton::clicked, panel, [=] {
            const QString p = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("选择模态中性文件"), QString(),
                QStringLiteral("模态中性文件 (*.mnf *.json)"));
            if (!p.isEmpty())
            {
                edtPath->setText(p);
                refreshMnfSummary();
                commitMnfLive();
            }
        });
        connect(btnAlignCom, &QPushButton::clicked, panel, [=] {
            const int bid = comboInt(cmbBody, -1);
            const QJsonObject bObj = m_motionDoc.entity(QStringLiteral("bodies"), bid);
            if (!bObj.isEmpty())
            {
                const QVector3D com = readVec3Json(bObj.value(QStringLiteral("centerOfMass")));
                leOffX->setValue(com.x());
                leOffY->setValue(com.y());
                leOffZ->setValue(com.z());
                commitMnfLive();
            }
        });
        connect(btnMatchIf, &QPushButton::clicked, panel, [=] {
            const QString p = resolveMnfAssetPath();
            MotionOcc::RigidFlexResult preview;
            QString err;
            if (!MotionOcc::readMnfModePreview(p, preview, err))
            {
                lblMatchInfo->setText(QStringLiteral("无法读取 MNF: %1").arg(err));
                return;
            }
            const int bid = comboInt(cmbBody, -1);
            const std::array<double, 3> trans{{leOffX->value(), leOffY->value(), leOffZ->value()}};
            const std::array<double, 3> eul{{leEulX->value(), leEulY->value(), leEulZ->value()}};
            QJsonArray bindingsArr;
            QJsonObject jointBindMap;
            int matchedCount = 0;
            for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject jo = jv.toObject();
                if (jo.value(QStringLiteral("actionBodyId")).toInt(-2) != bid &&
                    jo.value(QStringLiteral("baseBodyId")).toInt(-2) != bid)
                    continue;
                const int jid = jo.value(QStringLiteral("id")).toInt(-1);
                const QVector3D jOrig = readVec3Json(jo.value(QStringLiteral("origin")));
                const auto m = MotionOcc::matchMnfInterfaceNodes(
                    preview, trans, eul, {{jOrig.x(), jOrig.y(), jOrig.z()}});
                if (!m.candidates.empty())
                {
                    bindingsArr.append(QJsonObject{
                        {QStringLiteral("jointId"), jid},
                        {QStringLiteral("interfaceNodeId"), m.candidates.front().nodeId},
                        {QStringLiteral("distanceMm"), m.candidates.front().distanceMm}
                    });
                    jointBindMap[QString::number(jid)] = m.candidates.front().nodeId;
                    ++matchedCount;
                }
            }
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("importedMnfBodies"), mnfId);
            if (updated.isEmpty()) updated = row;
            updated[QStringLiteral("interfaceBindings")] = bindingsArr;
            updated[QStringLiteral("jointBindings")]     = jointBindMap;
            upsertMotionEntityLive(QStringLiteral("importedMnfBodies"), updated);
            lblMatchInfo->setText(QStringLiteral("已自动匹配 %1 个关联运动副界面节点").arg(matchedCount));
        });

        // 760×520 MNF 接口绑定手动调整对话框（1:1 mFramelessDialog）
        connect(btnEditBindDlg, &QPushButton::clicked, panel, [=] {
            const QString p = resolveMnfAssetPath();
            MotionOcc::RigidFlexResult preview;
            QString err;
            if (!MotionOcc::readMnfModePreview(p, preview, err))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("调整接口绑定"), err);
                return;
            }
            auto* dlg = new MechMainWindow::mFramelessDialog(m_host.mainWindow);
            dlg->setAttribute(Qt::WA_DeleteOnClose, true);
            dlg->setWindowTitle(QStringLiteral("MNF 运动副接口节点绑定"));
            dlg->resize(760, 520);

            auto* content = new QWidget(dlg);
            auto* lay = new QVBoxLayout(content);
            lay->setContentsMargins(12, 10, 12, 12);
            lay->setSpacing(8);

            auto* tbl = new QTableWidget(0, 3, content);
            tbl->setHorizontalHeaderLabels({
                QStringLiteral("关联运动副"),
                QStringLiteral("MNF 附着节点 · 按距离排序"),
                QStringLiteral("最近距离 / mm")
            });
            tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
            tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
            tbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
            tbl->verticalHeader()->setVisible(false);

            const QJsonObject curRec = m_motionDoc.entity(QStringLiteral("importedMnfBodies"), mnfId);
            const QJsonObject savedMap = curRec.value(QStringLiteral("jointBindings")).toObject();
            const int bid = comboInt(cmbBody, -1);
            const std::array<double, 3> trans{{leOffX->value(), leOffY->value(), leOffZ->value()}};
            const std::array<double, 3> eul{{leEulX->value(), leEulY->value(), leEulZ->value()}};

            struct BindRowHandle { int jointId = -1; QComboBox* combo = nullptr; QLabel* distLbl = nullptr; };
            auto rows = std::make_shared<std::vector<BindRowHandle>>();

            for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject jo = jv.toObject();
                if (jo.value(QStringLiteral("actionBodyId")).toInt(-2) != bid &&
                    jo.value(QStringLiteral("baseBodyId")).toInt(-2) != bid)
                    continue;
                const int jid = jo.value(QStringLiteral("id")).toInt(-1);
                const QVector3D jOrig = readVec3Json(jo.value(QStringLiteral("origin")));
                const auto m = MotionOcc::matchMnfInterfaceNodes(
                    preview, trans, eul, {{jOrig.x(), jOrig.y(), jOrig.z()}});

                const int r = tbl->rowCount();
                tbl->insertRow(r);
                tbl->setItem(r, 0, new QTableWidgetItem(jo.value(QStringLiteral("name")).toString()));

                auto* cmbNode = new QComboBox(tbl);
                auto* lblDist = new QLabel(tbl);
                lblDist->setAlignment(Qt::AlignCenter);

                const int maxCand = std::min<int>(64, static_cast<int>(m.candidates.size()));
                for (int ci = 0; ci < maxCand; ++ci)
                {
                    const auto& c = m.candidates[static_cast<std::size_t>(ci)];
                    cmbNode->addItem(QStringLiteral("节点 %1 · d=%2 mm").arg(c.nodeId).arg(c.distanceMm, 0, 'f', 3), c.nodeId);
                    cmbNode->setItemData(ci, c.distanceMm, Qt::UserRole + 1);
                }
                const int savedNode = savedMap.value(QString::number(jid)).toInt(-1);
                const int foundIdx = cmbNode->findData(savedNode);
                if (foundIdx >= 0) cmbNode->setCurrentIndex(foundIdx);

                auto syncRowDist = [cmbNode, lblDist] {
                    if (cmbNode->count() == 0)
                        lblDist->setText(QStringLiteral("-"));
                    else
                        lblDist->setText(QString::number(cmbNode->currentData(Qt::UserRole + 1).toDouble(), 'f', 3));
                };
                syncRowDist();
                connect(cmbNode, qOverload<int>(&QComboBox::currentIndexChanged), dlg, [=](int) { syncRowDist(); });

                tbl->setCellWidget(r, 1, cmbNode);
                tbl->setCellWidget(r, 2, lblDist);
                rows->push_back({jid, cmbNode, lblDist});
            }
            lay->addWidget(tbl, 1);

            auto* btnSaveBind = new QPushButton(QStringLiteral("确定"), content);
            auto* btnCloseDlg = new QPushButton(QStringLiteral("取消"), content);
            btnSaveBind->setToolTip(QStringLiteral("保存运动副与 MNF 接口节点的绑定关系"));
            btnCloseDlg->setToolTip(QStringLiteral("取消修改并关闭接口绑定窗口"));
            MxMotionExt::styleMotionPrimaryButton(btnSaveBind);
            MxMotionExt::styleMotionSecondaryButton(btnCloseDlg);
            btnSaveBind->setFixedWidth(76);
            btnCloseDlg->setFixedWidth(76);
            auto* bLay = new QHBoxLayout();
            bLay->addStretch();
            bLay->addWidget(btnSaveBind);
            bLay->addWidget(btnCloseDlg);
            lay->addLayout(bLay);

            connect(btnSaveBind, &QPushButton::clicked, dlg, [=] {
                QJsonObject nextMap;
                QJsonArray nextArr;
                for (const auto& h : *rows)
                {
                    if (!h.combo || h.combo->count() == 0) continue;
                    const int nid = comboInt(h.combo, -1);
                    const double dMm = h.combo->currentData(Qt::UserRole + 1).toDouble();
                    if (nid >= 0)
                    {
                        nextMap[QString::number(h.jointId)] = nid;
                        nextArr.append(QJsonObject{
                            {QStringLiteral("jointId"), h.jointId},
                            {QStringLiteral("interfaceNodeId"), nid},
                            {QStringLiteral("distanceMm"), dMm}
                        });
                    }
                }
                QJsonObject updated = m_motionDoc.entity(QStringLiteral("importedMnfBodies"), mnfId);
                if (!updated.isEmpty())
                {
                    updated[QStringLiteral("jointBindings")]     = nextMap;
                    updated[QStringLiteral("interfaceBindings")] = nextArr;
                    upsertMotionEntityLive(QStringLiteral("importedMnfBodies"), updated);
                    lblMatchInfo->setText(QStringLiteral("已绑定 %1 个运动副接口节点").arg(nextArr.size()));
                }
                dlg->accept();
            });
            connect(btnCloseDlg, &QPushButton::clicked, dlg, &QDialog::reject);

            dlg->setContentWidget(content);
            dlg->exec();
        });

        connect(btnPreviewModes, &QPushButton::clicked, panel, [=] {
            const QString p = resolveMnfAssetPath();
            MotionOcc::RigidFlexResult preview;
            QString err;
            if (!MotionOcc::readMnfModePreview(p, preview, err))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("MNF 模态预览"), err);
                return;
            }
            preview.bodyId = comboInt(cmbBody, -1);
            m_modalPreviewData = std::move(preview);
            openModalInspectorPanel(-999);
        });

        connect(chkEnabled, &QCheckBox::toggled, panel, [=](bool) { commitMnfLive(); });
        connect(chkUseInvar,&QCheckBox::toggled, panel, [=](bool) { commitMnfLive(); });
        connect(edtPath,    &QLineEdit::editingFinished, panel, [=] { refreshMnfSummary(); commitMnfLive(); });
        connect(cmbBody,    &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitMnfLive(); });
        connect(mnfDamping,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=] { showDamping();commitMnfLive(); });
        for (auto* ed : {leDamp, leMass, leStiff, leOffX, leOffY, leOffZ, leEulX, leEulY, leEulZ})
            connect(ed, &QLineEdit::editingFinished, panel, commitMnfLive);

        updateAlarm(computeEntityValidationIssue(QStringLiteral("importedMnfBodies"), row));
        highlightDualBodiesInViewport(comboInt(cmbBody, -1), -1);

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }
} // namespace MxMotionUi
