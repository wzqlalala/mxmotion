#include "mMotionContactPanel.h"
#include "MotionJsonBridge.h"
#include "MotionBodyCombo.h"
#include "NativeFlexContact.h"
#include "../MotionFlexContactFields.h"
#include <QScopedValueRollback>
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionVelocityCurveForce.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionRefMap.h"
#include "mGlobalSignals.h"
#include "mMotionPanelColors.h"

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"

//Render
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/data/SelectDataStruct.h"
#include "PickCommonFunction.h"

//BasicData
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionContact.h"
#include "mMotionContactManager.h"

//Geo
// retired header removed

//Qt
#include <QComboBox>
#include <QFileInfo>
#include <QFileDialog>
#include <QDir>
#include <QTextCodec>
#include <QMessageBox>
#include <QLabel>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QTimer>
#include <QVBoxLayout>
using namespace MechPreData;
using namespace MechMotionData;
using namespace mxr;

namespace MechMainWindow
{

    mMotionContactPanel::mMotionContactPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_motionContactData = nullptr;

        //获取当前视口的数据
        m_mainLayout = new QVBoxLayout(this);

        // ==================== 1. 基础信息层 ====================
        FoldSection* foldBasic = new FoldSection("基础信息", this);foldBasic->setParent(nullptr);

        m_cmbContactType = new QComboBox();
        m_cmbContactType->addItems({ "CAD接触", "小面接触" });
        foldBasic->addRow(new PanelLabel("接触类型:"), m_cmbContactType);
        //m_mainLayout->addWidget(foldBasic);

        // ==================== 2. 接触对象层 ====================
        m_foldBodies = new FoldSection("接触对象", this);

        m_cmbActionBody = new MxMotionUi::MotionBodyCombo();
        MxMotionExt::makeComboCompactShrinkable(m_cmbActionBody, 4);
        m_foldBodies->addRow(new PanelLabel("动作体:"), m_cmbActionBody);

        m_cmbBaseBody = new MxMotionUi::MotionBodyCombo();
        MxMotionExt::makeComboCompactShrinkable(m_cmbBaseBody, 4);
        m_foldBodies->addRow(new PanelLabel("基本体:"), m_cmbBaseBody);

        m_cmbFlexSampling = new QComboBox(m_foldBodies);
        MxMotionUi::initSurfaceSampling(m_cmbFlexSampling);
        MxMotionExt::makeComboCompactShrinkable(m_cmbFlexSampling, 4);
        m_foldBodies->addRow(QStringLiteral("表面采样:"), m_cmbFlexSampling);
        m_contactIssue = new QLabel(m_foldBodies);
        m_contactIssue->setWordWrap(true);
        m_contactIssue->setTextFormat(Qt::PlainText);
        m_contactIssue->setObjectName(QStringLiteral("MotionContactIssue"));
        m_foldBodies->addRow(m_contactIssue);
        m_foldBodies->setRowVisible(m_contactIssue, false);
        m_mainLayout->addWidget(m_foldBodies);

        // ==================== 3. 基本参数层 ====================
        FoldSection* foldParams = new FoldSection("基本参数", this);

        m_spbStiffness = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbStiffness->setExpression("100000");
        m_spbStiffness->setUnit(QStringLiteral("N/mm"));
        foldParams->addRow(new PanelLabel("刚度:"), m_spbStiffness);

        m_spbForceExponent = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbForceExponent->setExpression("1.5");
        // IMPACT 力律指数：法向力 F = K*δ^指数 - 阻尼项；默认 Hertz 指数 1.5
        foldParams->addRow(new PanelLabel("力指数:"), m_spbForceExponent);

        m_spbMaterialDamping = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbMaterialDamping->setExpression("0.05");
        m_spbMaterialDamping->setUnit(QStringLiteral("N·s/mm"));
        foldParams->addRow(new PanelLabel("材料阻尼:"), m_spbMaterialDamping);

        m_spbPenetrationDepth = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbPenetrationDepth->setExpression("0.1");
        m_spbPenetrationDepth->setUnit(QStringLiteral("mm"));
        foldParams->addRow(new PanelLabel("阻尼渐入深度:"), m_spbPenetrationDepth);

        m_mainLayout->addWidget(foldParams);

        // ==================== 4. 摩擦参数层 ====================
        m_foldFriction = new FoldSection("库仑摩擦", this);

        m_chkFrictionEnabled = new QCheckBox("启用摩擦");
        m_foldFriction->addRow(new PanelLabel("摩擦开关:"), m_chkFrictionEnabled);

        m_spbStaticFriction = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbStaticFriction->setExpression("0");
        m_foldFriction->addRow(new PanelLabel("静摩擦系数:"), m_spbStaticFriction);

        m_spbDynamicFriction = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbDynamicFriction->setExpression("0");
        m_foldFriction->addRow(new PanelLabel("动摩擦系数:"), m_spbDynamicFriction);

        m_stictionSpeed = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_slidingSpeed = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        for (auto* edit : {m_stictionSpeed, m_slidingSpeed})
            edit->setUnit(QStringLiteral("mm/s"));
        m_foldFriction->addRow(QStringLiteral("静摩擦速度:"), m_stictionSpeed);
        m_foldFriction->addRow(QStringLiteral("动摩擦速度:"), m_slidingSpeed);
        m_chkFrictionEnabled->setObjectName(QStringLiteral("MotionContactFriction"));
        MxMotionUi::describeContactLaw(m_spbStiffness, m_spbForceExponent, m_spbPenetrationDepth,
                                       m_stictionSpeed, m_slidingSpeed);
        m_mainLayout->addWidget(m_foldFriction);

        // ==================== 4.5 前处理支撑刚度/阻尼曲线层（未启用时默认折叠） ====================
        m_foldContactCurve = new FoldSection("前处理支撑刚度/阻尼曲线", this);
        m_foldContactCurve->setExpanded(false);
        m_chkEnableContactCurve = new QCheckBox("启用前处理刚度/阻尼关系曲线", m_foldContactCurve);
        m_chkEnableContactCurve->setToolTip(QStringLiteral(
            "在前处理中直接定义落球/冲击接触的速度—支撑刚度曲线 K(v)、非线性穿透刚度曲线 Fs(δ)、速度—阻尼曲线 C(v) 或恢复系数曲线 e(v)；"
            "不勾选时完全沿用默认常数刚度阻尼，零额外开销"));
        m_foldContactCurve->addRow(m_chkEnableContactCurve);

        m_contactCurveBody = new QWidget(m_foldContactCurve);
        auto* curveBodyLay = new QVBoxLayout(m_contactCurveBody);
        curveBodyLay->setContentsMargins(0, 2, 0, 2);
        curveBodyLay->setSpacing(6);

        m_chkLatchImpactSpeed = new QCheckBox("单次碰撞锁存接触初速度 v_imp", m_contactCurveBody);
        m_chkLatchImpactSpeed->setChecked(true);
        m_chkLatchImpactSpeed->setToolTip(QStringLiteral(
            "勾选后在每次碰撞接触瞬间锁存法向冲击初速度 v_imp，保证最大压缩点（瞬时速度=0）刚度不退化、回弹能量守恒，脱离后自动复位"));
        curveBodyLay->addWidget(m_chkLatchImpactSpeed);

        auto* stiffModeRow = new QHBoxLayout();
        stiffModeRow->setContentsMargins(0, 0, 0, 0);
        stiffModeRow->setSpacing(4);
        auto* lblStiffMode = new PanelLabel("刚度本构:", m_contactCurveBody);
        m_cmbContactStiffMode = new QComboBox(m_contactCurveBody);
        m_cmbContactStiffMode->addItem(
            QStringLiteral("基础常数刚度 K·δ^n"),
            static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::BaseConstant));
        m_cmbContactStiffMode->addItem(
            QStringLiteral("弹力—穿透深度 Fs(δ)"),
            static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::ForceVsPenetration));
        m_cmbContactStiffMode->addItem(
            QStringLiteral("冲击速度—刚度 K(v)"),
            static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::StiffnessVsImpactSpeed));
        m_cmbContactStiffMode->setCurrentIndex(2);
        MxMotionExt::makeComboCompactShrinkable(m_cmbContactStiffMode, 4);
        stiffModeRow->addWidget(lblStiffMode, 0);
        stiffModeRow->addWidget(m_cmbContactStiffMode, 1);
        curveBodyLay->addLayout(stiffModeRow);

        m_contactStiffCurveEditor = new MxMotionExt::VelocityCurveMiniEditorWidget(
            QStringLiteral("冲击速度—刚度 K(v)"),
            QStringLiteral("冲击速度 (mm/s)"),
            QStringLiteral("刚度 (N/mm^n)"),
            MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactStiffnessVsSpeed,
            m_contactCurveBody);
        curveBodyLay->addWidget(m_contactStiffCurveEditor);

        auto* dampModeRow = new QHBoxLayout();
        dampModeRow->setContentsMargins(0, 2, 0, 0);
        dampModeRow->setSpacing(4);
        auto* lblDampMode = new PanelLabel("阻尼本构:", m_contactCurveBody);
        m_cmbContactDampMode = new QComboBox(m_contactCurveBody);
        m_cmbContactDampMode->addItem(
            QStringLiteral("基础常数材料阻尼"),
            static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::BaseConstant));
        m_cmbContactDampMode->addItem(
            QStringLiteral("冲击速度—阻尼 C(v)"),
            static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::DampingCoeffVsSpeed));
        m_cmbContactDampMode->addItem(
            QStringLiteral("阻尼力—穿透速度 Fd(v)"),
            static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::DampingForceVsSpeed));
        m_cmbContactDampMode->addItem(
            QStringLiteral("恢复系数—冲击速度 e(v)"),
            static_cast<int>(MxMotionExt::ContactVelocityCurveLaw::DampingMode::RestitutionVsSpeed));
        m_cmbContactDampMode->setCurrentIndex(1);
        MxMotionExt::makeComboCompactShrinkable(m_cmbContactDampMode, 4);
        dampModeRow->addWidget(lblDampMode, 0);
        dampModeRow->addWidget(m_cmbContactDampMode, 1);
        curveBodyLay->addLayout(dampModeRow);

        m_contactDampCurveEditor = new MxMotionExt::VelocityCurveMiniEditorWidget(
            QStringLiteral("速度—阻尼系数 C(v)"),
            QStringLiteral("冲击速度 (mm/s)"),
            QStringLiteral("阻尼 (N·s/mm)"),
            MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactDampingCoeffVsSpeed,
            m_contactCurveBody);
        curveBodyLay->addWidget(m_contactDampCurveEditor);

        m_contactCurveBody->setVisible(false);
        m_foldContactCurve->addRow(m_contactCurveBody);
        m_mainLayout->addWidget(m_foldContactCurve);

        // ==================== 5. 高级参数层（对标 NX 2506 高级选项，默认折叠） ====================
        m_foldAdvanced = new FoldSection("高级参数", this);
        m_foldAdvanced->setExpanded(false);

        m_cmbGeometryMode = new QComboBox();
        m_cmbGeometryMode->addItem(QStringLiteral("自动匹配"), static_cast<int>(MotionContactGeometryMode::Auto));
        m_cmbGeometryMode->addItem(QStringLiteral("精确曲面网格"), static_cast<int>(MotionContactGeometryMode::ExactMesh));
        m_cmbGeometryMode->addItem(QStringLiteral("仅凸包"), static_cast<int>(MotionContactGeometryMode::ConvexHull));
        MxMotionExt::makeComboCompactShrinkable(m_cmbGeometryMode, 4);
        m_foldAdvanced->addRow(new PanelLabel("几何接触模式:"), m_cmbGeometryMode);

        // 预留内部控件（兼容数据字段，暂不占据主界面空间）
        m_cmbForceModel = new QComboBox(m_foldAdvanced);
        m_cmbForceModel->addItems({ "自动" });
        m_cmbForceModel->setVisible(false);

        m_spbForceModelTol = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, m_foldAdvanced);
        m_spbForceModelTol->setExpression("5");
        m_spbForceModelTol->setVisible(false);

        m_mainLayout->addWidget(m_foldAdvanced);

        // ==================== 6. 动作体小平面参数 ====================
        //【暂隐】小平面细分参数首通暂不开放（数据与同步逻辑保留，随时可恢复显示）
        // ==================== 6. 动作体小平面参数（对标 UG/NX Motion 小平面离散公差，默认折叠） ====================
        m_foldActionFacet = new FoldSection("动作体小平面", this);
        m_foldActionFacet->setExpanded(false);

        m_chkActionUseFacetFile = new QCheckBox("使用细分文件", m_foldActionFacet);
        m_chkActionUseFacetFile->setVisible(false);

        m_spbActionDistTol = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbActionDistTol->setExpression("0");
        m_spbActionDistTol->setUnit(QStringLiteral("mm"));
        m_spbActionDistTol->setToolTip(QStringLiteral(
            "0 表示自动按零件尺寸匹配接触离散精度；增大（如 0.3~1.0 mm）可显著减少精确网格面片数并加快求解，减小可提高曲面贴合精度"));
        m_foldActionFacet->addRow(new PanelLabel("距离公差:"), m_spbActionDistTol);

        m_spbAngleTol = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbAngleTol->setExpression("25");
        m_spbAngleTol->setUnit(QStringLiteral("°"));
        m_spbAngleTol->setToolTip(QStringLiteral("0 表示自动（默认 25°）；增大可减少圆角与曲面细分面片数"));
        m_foldActionFacet->addRow(new PanelLabel("角度公差:"), m_spbAngleTol);

        m_chkActionUseMaxFacet = new QCheckBox("启用");
        m_spbActionMaxFacet = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbActionMaxFacet->setExpression("0");
        m_spbActionMaxFacet->setUnit(QStringLiteral("mm"));
        m_foldActionFacet->addRow(new PanelLabel("最大面尺寸:"), m_chkActionUseMaxFacet, m_spbActionMaxFacet);

        m_mainLayout->addWidget(m_foldActionFacet);

        // ==================== 7. 基本体小平面参数 ====================
        m_foldBaseFacet = new FoldSection("基本体小平面", this);
        m_foldBaseFacet->setExpanded(false);

        m_chkBaseUseFacetFile = new QCheckBox("使用细分文件", m_foldBaseFacet);
        m_chkBaseUseFacetFile->setVisible(false);

        m_spbBaseDistTol = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbBaseDistTol->setExpression("0");
        m_spbBaseDistTol->setUnit(QStringLiteral("mm"));
        m_spbBaseDistTol->setToolTip(QStringLiteral(
            "0 表示自动按零件尺寸匹配接触离散精度；对大型非凸承台适当增大（如 0.5~1.5 mm）可大幅提速"));
        m_foldBaseFacet->addRow(new PanelLabel("距离公差:"), m_spbBaseDistTol);

        m_chkBaseUseMaxFacet = new QCheckBox("启用");
        m_spbBaseMaxFacet = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbBaseMaxFacet->setExpression("0");
        m_spbBaseMaxFacet->setUnit(QStringLiteral("mm"));
        m_foldBaseFacet->addRow(new PanelLabel("最大面尺寸:"), m_chkBaseUseMaxFacet, m_spbBaseMaxFacet);

        m_mainLayout->addWidget(m_foldBaseFacet);

        m_mainLayout->addStretch();

        // ==================== Lambda 信号绑定 ====================

        // 1. 接触类型切换
        connect(m_cmbContactType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (m_motionContactData) m_motionContactData->setContactType(static_cast<MechMotionData::MotionContactType>(index));
            });

        // 更换采样侧不会改变作用与反作用的方向。
        auto bindBody = [this](QComboBox* box, QComboBox* other, bool action) {
            connect(box, qOverload<int>(&QComboBox::currentIndexChanged), this, [=](int index) {
                if (!m_motionContactData || m_readingContact || index < 0) return;
                const int id = m_motionContactData->getId();
                const int bodyId = box->itemData(index).toInt();
                const auto relation = action ? MapRelation_MotionActionBody : MapRelation_MotionBaseBody;
                if (bodyId >= 0 && bodyId == other->currentData().toInt()) {
                    const int old = mMotionRefMap::get(Physical_MotionContact, id, Physical_MotionBody, relation);
                    const QSignalBlocker guard(box);
                    box->setCurrentIndex(qMax(0, box->findData(old)));
                    showContactIssue(QStringLiteral("动作体和基本体须为不同的运动体。"));
                    return;
                }
                mMotionRefMap::set(Physical_MotionContact, id, Physical_MotionBody, relation, bodyId);
                highlightBody(bodyId, action ? "contactBodyAction" : "contactBodyBase",
                              action ? mMotionPanelColors::bodyA() : mMotionPanelColors::bodyB());
                notifyContactChange();
            });
        };
        bindBody(m_cmbActionBody, m_cmbBaseBody, true);
        bindBody(m_cmbBaseBody, m_cmbActionBody, false);
        connect(m_cmbGeometryMode, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (!m_motionContactData || m_readingContact || index < 0) return;
            m_motionContactData->setGeometryMode(static_cast<MotionContactGeometryMode>(
                m_cmbGeometryMode->itemData(index).toInt()));
            notifyContactChange();
        });
        connect(m_cmbFlexSampling, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this](int) { saveSurfaceSettings(); });
        for (auto* edit : {m_stictionSpeed, m_slidingSpeed})
            connect(edit, &QLineEdit::editingFinished, this, [this] { saveSurfaceSettings(); });

        auto bindNumber = [this](MxFunctions::mCalcLineEdit* edit, bool positive, auto get, auto set) {
            connect(edit, &QLineEdit::editingFinished, this, [=] {
                if (!m_motionContactData || m_readingContact) return;
                const double old = (m_motionContactData->*get)();
                double value = 0.;
                if (!MxMotionExt::evalMotionCalcEdit(edit, value, positive) ||
                    !std::isfinite(value) || value < 0. || (positive && value == 0.)) {
                    edit->setExpression(QString::number(old, 'g', 15));
                    showContactIssue(positive ? QStringLiteral("请输入正数。已恢复原值。")
                                              : QStringLiteral("请输入非负数。已恢复原值。"));
                    return;
                }
                if (old == value || QString::number(old, 'g', 15) == edit->text()) return;
                (m_motionContactData->*set)(value);
                notifyContactChange();
            });
        };
        bindNumber(m_spbStiffness, true, &mMotionContact::getStiffness, &mMotionContact::setStiffness);
        bindNumber(m_spbForceExponent, true, &mMotionContact::getForceExponent, &mMotionContact::setForceExponent);
        bindNumber(m_spbMaterialDamping, false, &mMotionContact::getMaterialDamping, &mMotionContact::setMaterialDamping);
        bindNumber(m_spbPenetrationDepth, true, &mMotionContact::getPenetrationDepth, &mMotionContact::setPenetrationDepth);
        bindNumber(m_spbStaticFriction, false, &mMotionContact::getStaticFriction, &mMotionContact::setStaticFriction);
        bindNumber(m_spbDynamicFriction, false, &mMotionContact::getDynamicFriction, &mMotionContact::setDynamicFriction);
        connect(m_chkFrictionEnabled, &QCheckBox::toggled, this, [this](bool checked) {
            if (!m_motionContactData || m_readingContact) return;
            m_motionContactData->setFrictionEnabled(checked);
            notifyContactChange();
            if (checked) MxMotionUi::revealContactEditor(m_flexibleSurface ? m_slidingSpeed : m_spbDynamicFriction);
        });

        // 6. 高级参数同步
        connect(m_cmbForceModel, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            Q_UNUSED(index)
            if (m_motionContactData) m_motionContactData->setForceModel(m_cmbForceModel->currentText());
            });
        connect(m_spbForceModelTol, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setForceModelTolerance(MxMotionExt::evalMotionCalcOrDefault(m_spbForceModelTol, m_motionContactData->getForceModelTolerance()));
            });

        // 7. 动作体小平面同步
        connect(m_chkActionUseFacetFile, &QCheckBox::toggled, this, [this](bool checked) {
            if (m_motionContactData) m_motionContactData->setActionUseFacetFile(checked);
            });
        connect(m_spbActionDistTol, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setActionDistanceTolerance(MxMotionExt::evalMotionCalcOrDefault(m_spbActionDistTol, m_motionContactData->getActionDistanceTolerance()));
            });
        connect(m_spbAngleTol, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setActionAngleTolerance(MxMotionExt::evalMotionCalcOrDefault(m_spbAngleTol, m_motionContactData->getActionAngleTolerance()));
            });
        connect(m_chkActionUseMaxFacet, &QCheckBox::toggled, this, [this](bool checked) {
            if (m_motionContactData) m_motionContactData->setActionUseMaxFacetSize(checked);
            updateActionFacetVisibility();
            });
        connect(m_spbActionMaxFacet, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setActionMaxFacetSize(MxMotionExt::evalMotionCalcOrDefault(m_spbActionMaxFacet, m_motionContactData->getActionMaxFacetSize()));
            });

        // 8. 基本体小平面同步
        connect(m_chkBaseUseFacetFile, &QCheckBox::toggled, this, [this](bool checked) {
            if (m_motionContactData) m_motionContactData->setBaseUseFacetFile(checked);
            });
        connect(m_spbBaseDistTol, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setBaseDistanceTolerance(MxMotionExt::evalMotionCalcOrDefault(m_spbBaseDistTol, m_motionContactData->getBaseDistanceTolerance()));
            });
        connect(m_chkBaseUseMaxFacet, &QCheckBox::toggled, this, [this](bool checked) {
            if (m_motionContactData) m_motionContactData->setBaseUseMaxFacetSize(checked);
            updateBaseFacetVisibility();
            });
        connect(m_spbBaseMaxFacet, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setBaseMaxFacetSize(MxMotionExt::evalMotionCalcOrDefault(m_spbBaseMaxFacet, m_motionContactData->getBaseMaxFacetSize()));
            });

        // 9. 前处理支撑刚度/阻尼曲线同步
        connect(m_chkEnableContactCurve, &QCheckBox::toggled, this, [this](bool) {
            updateContactCurveUiState();
            if (!m_loadingContactCurve)
                syncContactCurveLawToRecord();
        });
        connect(m_chkLatchImpactSpeed, &QCheckBox::toggled, this, [this](bool) {
            if (!m_loadingContactCurve)
                syncContactCurveLawToRecord();
        });
        connect(m_cmbContactStiffMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            updateContactCurveUiState();
            if (!m_loadingContactCurve)
                syncContactCurveLawToRecord();
        });
        connect(m_cmbContactDampMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            updateContactCurveUiState();
            if (!m_loadingContactCurve)
                syncContactCurveLawToRecord();
        });
        auto onContactSubCurveEdited = [this]() {
            if (m_foldContactCurve)
                QTimer::singleShot(0, m_foldContactCurve, [this]() { m_foldContactCurve->refreshLayout(); });
            if (!m_loadingContactCurve)
                syncContactCurveLawToRecord();
        };
        connect(m_contactStiffCurveEditor, &MxMotionExt::VelocityCurveMiniEditorWidget::curveChanged, this, onContactSubCurveEdited);
        connect(m_contactDampCurveEditor, &MxMotionExt::VelocityCurveMiniEditorWidget::curveChanged, this, onContactSubCurveEdited);
    }

    mMotionContactPanel::~mMotionContactPanel()
    {
    }

    void mMotionContactPanel::newMotionContactPanel(MechMotionData::MotionContactType type)
    {
        setEditing(true);
        disconnectSig();

        int newId = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionContactManager>(Physical_MotionContact).createID();
        m_motionContactData = new mMotionContact(newId);
        m_motionContactData->setContactType(type);
        m_motionContactData->setName(MxMotionExt::mxMotionModel(getCVM->getModelData())->createNameByType(Physical_MotionContact, "接触"));
        MxMotionExt::mxMotionModel(getCVM->getModelData())->addPhysicalField<mMotionContact>(m_motionContactData);

        updateUIFromData();

        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionContactSig(true, m_motionContactData->getId());
        connectSig();
    }

    void mMotionContactPanel::editMotionContactPanel(int id)
    {
        setEditing(true);
        disconnectSig();

        m_motionContactData = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionContactManager>(Physical_MotionContact).getData(id);
        if (!m_motionContactData)
            return;

        updateUIFromData();

        connectSig();
    }

    //数据对象即将被删除（树删除前调用）：置空编辑指针防悬垂（周期边界同款约定）
    void mMotionContactPanel::onMotionContactDataAboutToBeDestroyed(int id)
    {
        if (id >= 0)
        {
            if (m_motionContactData == nullptr || id != m_motionContactData->getId())
                return;
        }
        m_motionContactData = nullptr;
    }

    void mMotionContactPanel::uneditMotionContactPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        disconnectSig();
        clearBodyHighlights();
        m_motionContactData = nullptr;
    }

    void mMotionContactPanel::refreshBodyComboBoxes()
    {
        if (!getCVM)
            return;

        const int originalA = m_cmbActionBody->currentData().toInt();
        const int originalB = m_cmbBaseBody->currentData().toInt();
        const QSignalBlocker bAction(m_cmbActionBody);
        const QSignalBlocker bBase(m_cmbBaseBody);
        m_cmbActionBody->clear();
        m_cmbBaseBody->clear();

        m_cmbActionBody->addItem(QStringLiteral("未选择"), -1);
        m_cmbBaseBody->addItem(QStringLiteral("未选择"), -1);

        auto& bodyManager = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody);
        for (int id : bodyManager.getAllIDs())
        {
            auto* body = bodyManager.getData(id);
            if (!body) continue;
            const QString name = body->getName();
            MxMotionUi::MotionBodyCombo::addBody(m_cmbActionBody, name, id);
            MxMotionUi::MotionBodyCombo::addBody(m_cmbBaseBody, name, id);
        }
        m_cmbActionBody->setCurrentIndex(qMax(0, m_cmbActionBody->findData(originalA)));
        m_cmbBaseBody->setCurrentIndex(qMax(0, m_cmbBaseBody->findData(originalB)));
    }

    void mMotionContactPanel::updateUIFromData()
    {
        if (!m_motionContactData) return;

        QScopedValueRollback<bool> reading(m_readingContact, true);
        refreshBodyComboBoxes();

        const QSignalBlocker bType(m_cmbContactType);
        m_cmbContactType->setCurrentIndex(static_cast<int>(m_motionContactData->getContactType()));

        int actionIdx = m_cmbActionBody->findData(mMotionRefMap::get(Physical_MotionContact, m_motionContactData->getId(), Physical_MotionBody, MapRelation_MotionActionBody));
        int baseIdx = m_cmbBaseBody->findData(mMotionRefMap::get(Physical_MotionContact, m_motionContactData->getId(), Physical_MotionBody, MapRelation_MotionBaseBody));
        const QSignalBlocker bAction(m_cmbActionBody); m_cmbActionBody->setCurrentIndex(actionIdx >= 0 ? actionIdx : 0);
        const QSignalBlocker bBase(m_cmbBaseBody); m_cmbBaseBody->setCurrentIndex(baseIdx >= 0 ? baseIdx : 0);

        const QSignalBlocker bGeomMode(m_cmbGeometryMode);
        const int gmIdx = m_cmbGeometryMode->findData(static_cast<int>(m_motionContactData->getGeometryMode()));
        m_cmbGeometryMode->setCurrentIndex(gmIdx >= 0 ? gmIdx : 0);

        m_spbStiffness->setExpression(QString::number(m_motionContactData->getStiffness(), 'g', 15));
        m_spbForceExponent->setExpression(QString::number(m_motionContactData->getForceExponent(), 'g', 15));
        m_spbMaterialDamping->setExpression(QString::number(m_motionContactData->getMaterialDamping(), 'g', 15));
        m_spbPenetrationDepth->setExpression(QString::number(m_motionContactData->getPenetrationDepth(), 'g', 15));

        m_chkFrictionEnabled->setChecked(m_motionContactData->getFrictionEnabled());
        m_spbStaticFriction->setExpression(QString::number(m_motionContactData->getStaticFriction(), 'g', 15));
        m_spbDynamicFriction->setExpression(QString::number(m_motionContactData->getDynamicFriction(), 'g', 15));

        int fmIdx = m_cmbForceModel->findText(m_motionContactData->getForceModel());
        if (fmIdx >= 0) m_cmbForceModel->setCurrentIndex(fmIdx);
        m_spbForceModelTol->setExpression(QString::number(m_motionContactData->getForceModelTolerance()));

        m_chkActionUseFacetFile->setChecked(m_motionContactData->getActionUseFacetFile());
        m_spbActionDistTol->setExpression(QString::number(m_motionContactData->getActionDistanceTolerance()));
        m_spbAngleTol->setExpression(QString::number(m_motionContactData->getActionAngleTolerance()));
        m_chkActionUseMaxFacet->setChecked(m_motionContactData->getActionUseMaxFacetSize());
        m_spbActionMaxFacet->setExpression(QString::number(m_motionContactData->getActionMaxFacetSize()));

        m_chkBaseUseFacetFile->setChecked(m_motionContactData->getBaseUseFacetFile());
        m_spbBaseDistTol->setExpression(QString::number(m_motionContactData->getBaseDistanceTolerance()));
        m_chkBaseUseMaxFacet->setChecked(m_motionContactData->getBaseUseMaxFacetSize());
        m_spbBaseMaxFacet->setExpression(QString::number(m_motionContactData->getBaseMaxFacetSize()));

        updateFrictionVisibility();
        updateActionFacetVisibility();
        updateBaseFacetVisibility();

        loadContactCurveLawFromRecord();
        updateContactSurfaces();

        // 临时高亮动作体（黄）和基本体（洋红）
        clearBodyHighlights();
        highlightBody(mMotionRefMap::get(Physical_MotionContact, m_motionContactData->getId(), Physical_MotionBody, MapRelation_MotionActionBody), std::string("contactBodyAction"), QColor(255, 255, 0));
        highlightBody(mMotionRefMap::get(Physical_MotionContact, m_motionContactData->getId(), Physical_MotionBody, MapRelation_MotionBaseBody), std::string("contactBodyBase"), QColor(255, 0, 255));
    }

    void mMotionContactPanel::updateFrictionVisibility()
    {
        const bool on = m_chkFrictionEnabled->isChecked();
        m_foldFriction->setRowVisible(m_spbStaticFriction, on);
        m_foldFriction->setRowVisible(m_spbDynamicFriction, on);
        m_foldFriction->setRowVisible(m_stictionSpeed, on && m_flexibleSurface);
        m_foldFriction->setRowVisible(m_slidingSpeed, on && m_flexibleSurface);
        m_foldFriction->refreshLayout();
    }

    void mMotionContactPanel::showContactIssue(const QString& text)
    {
        m_contactIssue->setText(text);
        m_foldBodies->setRowVisible(m_contactIssue, !text.isEmpty());
        if (!text.isEmpty()) m_foldBodies->setExpanded(true);
        m_foldBodies->refreshLayout();
    }

    void mMotionContactPanel::updateContactSurfaces()
    {
        if (!m_motionContactData || !getCVM || !getCVM->getModelData()) return;
        auto* model = getCVM->getModelData();
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(model);
        MxMotionExt::syncRecordToDocument(model, rec);
        const auto row = rec.extDoc.entity("contacts", m_motionContactData->getId());
        const bool action = MotionOcc::usesFlexibleBody(rec.extDoc, m_cmbActionBody->currentData().toInt());
        const bool base = MotionOcc::usesFlexibleBody(rec.extDoc, m_cmbBaseBody->currentData().toInt());
        m_flexibleSurface = action || base;
        m_foldBodies->setTitle(MxMotionUi::contactBodiesTitle(action, base));
        m_foldBodies->setRowVisible(m_cmbFlexSampling, m_flexibleSurface);
        m_spbStiffness->setUnit(MxMotionUi::contactStiffnessUnit(m_motionContactData->getForceExponent()));
        m_foldContactCurve->setVisible(!m_flexibleSurface || m_chkEnableContactCurve->isChecked());
        m_foldActionFacet->setVisible(!action);
        m_foldBaseFacet->setVisible(!base);
        if (auto* analytic = findChild<QWidget*>(QStringLiteral("MotionContactAnalytic")))
            analytic->setVisible(!m_flexibleSurface || row.contains("analyticContact"));
        MxMotionUi::updateSurfaceMode(m_cmbGeometryMode, m_flexibleSurface);
        const bool hull = m_motionContactData->getGeometryMode() == MotionContactGeometryMode::ConvexHull;
        m_foldAdvanced->setVisible(!m_flexibleSurface || hull);
        if (m_flexibleSurface && hull) m_foldAdvanced->setExpanded(true);
        updateFrictionVisibility();
        showContactIssue(m_flexibleSurface ? MotionOcc::flexContactIssue(row) : QString());
    }

    void mMotionContactPanel::notifyContactChange()
    {
        if (!m_motionContactData || m_readingContact) return;
        updateContactSurfaces();
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionContactSig(false, m_motionContactData->getId());
    }

    void mMotionContactPanel::saveSurfaceSettings()
    {
        if (m_readingContact || !m_flexibleSurface || !m_motionContactData || !getCVM ||
            !getCVM->getModelData() || m_cmbFlexSampling->currentIndex() < 0) return;
        auto* model = getCVM->getModelData();
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(model);
        const int id = m_motionContactData->getId();
        const auto row = rec.extDoc.entity("contacts", id);
        QJsonObject settings{{"flexSampling", m_cmbFlexSampling->currentData().toString()}};
        if (m_chkFrictionEnabled->isChecked()) {
            double vs = 0., vd = 0.;
            if (!MxMotionExt::evalMotionCalcEdit(m_stictionSpeed, vs, true) ||
                !MxMotionExt::evalMotionCalcEdit(m_slidingSpeed, vd, true) ||
                !std::isfinite(vs) || !std::isfinite(vd) || vs <= 0. || vd <= 0.) {
                m_stictionSpeed->setExpression(QString::number(row.value("stictionVelocity").toDouble(1.), 'g', 15));
                m_slidingSpeed->setExpression(QString::number(row.value("frictionVelocity").toDouble(10.), 'g', 15));
                showContactIssue(QStringLiteral("摩擦速度须为正数。已恢复原值。"));
                return;
            }
            settings["stictionVelocity"] = vs;
            settings["frictionVelocity"] = vd;
        }
        MxMotionExt::setRecordExtensionFields(model, rec, "contacts", id, settings);
        notifyContactChange();
    }

    void mMotionContactPanel::updateActionFacetVisibility()
    {
        bool enabled = m_chkActionUseMaxFacet->isChecked();
        m_spbActionMaxFacet->setEnabled(enabled);
    }

    void mMotionContactPanel::updateBaseFacetVisibility()
    {
        bool enabled = m_chkBaseUseMaxFacet->isChecked();
        m_spbBaseMaxFacet->setEnabled(enabled);
    }

    void mMotionContactPanel::updateContactCurveUiState()
    {
        const bool curveOn = m_chkEnableContactCurve && m_chkEnableContactCurve->isChecked();
        if (m_contactCurveBody)
            m_contactCurveBody->setVisible(curveOn);

        if (m_cmbContactStiffMode && m_contactStiffCurveEditor)
        {
            const auto sm = static_cast<MxMotionExt::ContactVelocityCurveLaw::StiffnessMode>(
                m_cmbContactStiffMode->currentData().toInt());
            m_contactStiffCurveEditor->setVisible(
                sm != MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::BaseConstant);
            if (sm == MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::ForceVsPenetration)
            {
                m_contactStiffCurveEditor->setTitle(QStringLiteral("弹力—穿透深度 Fs(δ)"));
                m_contactStiffCurveEditor->setAllowAbsToggle(false);
                m_contactStiffCurveEditor->setPresetDomain(
                    MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactForceVsPenetration);
                m_contactStiffCurveEditor->setAxisLabels(QStringLiteral("穿透深度 δ (mm)"), QStringLiteral("弹力 Fs (N)"));
            }
            else if (sm == MxMotionExt::ContactVelocityCurveLaw::StiffnessMode::StiffnessVsImpactSpeed)
            {
                m_contactStiffCurveEditor->setTitle(QStringLiteral("冲击速度—刚度 K(v)"));
                m_contactStiffCurveEditor->setAllowAbsToggle(true);
                m_contactStiffCurveEditor->setPresetDomain(
                    MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactStiffnessVsSpeed);
                m_contactStiffCurveEditor->setAxisLabels(QStringLiteral("冲击速度 (mm/s)"), QStringLiteral("刚度 (N/mm^n)"));
            }
        }

        if (m_cmbContactDampMode && m_contactDampCurveEditor)
        {
            const auto dm = static_cast<MxMotionExt::ContactVelocityCurveLaw::DampingMode>(
                m_cmbContactDampMode->currentData().toInt());
            m_contactDampCurveEditor->setVisible(
                dm != MxMotionExt::ContactVelocityCurveLaw::DampingMode::BaseConstant);
            if (dm == MxMotionExt::ContactVelocityCurveLaw::DampingMode::DampingCoeffVsSpeed)
            {
                m_contactDampCurveEditor->setTitle(QStringLiteral("冲击速度—阻尼 C(v)"));
                m_contactDampCurveEditor->setAllowAbsToggle(true);
                m_contactDampCurveEditor->setPresetDomain(
                    MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactDampingCoeffVsSpeed);
                m_contactDampCurveEditor->setAxisLabels(QStringLiteral("冲击速度 (mm/s)"), QStringLiteral("阻尼 (N·s/mm)"));
            }
            else if (dm == MxMotionExt::ContactVelocityCurveLaw::DampingMode::DampingForceVsSpeed)
            {
                m_contactDampCurveEditor->setTitle(QStringLiteral("阻尼力—穿透速度 Fd(v)"));
                m_contactDampCurveEditor->setAllowAbsToggle(true);
                m_contactDampCurveEditor->setPresetDomain(
                    MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::SpringDampingForce);
                m_contactDampCurveEditor->setAxisLabels(QStringLiteral("穿透速度 (mm/s)"), QStringLiteral("阻尼力 (N)"));
            }
            else if (dm == MxMotionExt::ContactVelocityCurveLaw::DampingMode::RestitutionVsSpeed)
            {
                m_contactDampCurveEditor->setTitle(QStringLiteral("恢复系数—冲击速度 e(v)"));
                m_contactDampCurveEditor->setAllowAbsToggle(true);
                m_contactDampCurveEditor->setPresetDomain(
                    MxMotionExt::VelocityCurveMiniEditorWidget::PresetDomain::ContactRestitutionVsSpeed);
                m_contactDampCurveEditor->setAxisLabels(QStringLiteral("冲击速度 (mm/s)"), QStringLiteral("恢复系数 e"));
            }
        }

        if (m_foldContactCurve)
            QTimer::singleShot(0, m_foldContactCurve, [this]() { m_foldContactCurve->refreshLayout(); });
    }

    void mMotionContactPanel::syncContactCurveLawToRecord()
    {
        if (!m_motionContactData || !getCVM)
            return;
        auto* model = getCVM->getModelData();
        if (!model)
            return;

        MxMotionExt::ContactVelocityCurveLaw law;
        law.enabled = m_chkEnableContactCurve && m_chkEnableContactCurve->isChecked();
        law.latchImpactSpeedPerBounce = !m_chkLatchImpactSpeed || m_chkLatchImpactSpeed->isChecked();
        if (m_cmbContactStiffMode)
        {
            law.stiffnessMode = static_cast<MxMotionExt::ContactVelocityCurveLaw::StiffnessMode>(
                m_cmbContactStiffMode->currentData().toInt());
        }
        if (m_cmbContactDampMode)
        {
            law.dampingMode = static_cast<MxMotionExt::ContactVelocityCurveLaw::DampingMode>(
                m_cmbContactDampMode->currentData().toInt());
        }
        if (m_contactStiffCurveEditor)
            law.stiffnessCurve = m_contactStiffCurveEditor->curve();
        if (m_contactDampCurveEditor)
            law.dampingCurve = m_contactDampCurveEditor->curve();

        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(model);
        MxMotionExt::setRecordExtensionFields(
            model, rec, QStringLiteral("contacts"), m_motionContactData->getId(),
            QJsonObject{{QStringLiteral("contactCurve"), law.toJson()}});
        notifyContactChange();
    }

    void mMotionContactPanel::loadContactCurveLawFromRecord()
    {
        if (!m_motionContactData || !getCVM)
            return;
        auto* model = getCVM->getModelData();
        if (!model)
            return;

        m_loadingContactCurve = true;
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(model);
        MxMotionExt::syncRecordToDocument(model, rec);
        const QJsonObject entityObj = rec.extDoc.entity(QStringLiteral("contacts"), m_motionContactData->getId());
        const QSignalBlocker guard(m_cmbFlexSampling);
        m_cmbFlexSampling->setCurrentIndex(m_cmbFlexSampling->findData(entityObj.value("flexSampling").toString("Balanced")));
        m_stictionSpeed->setExpression(QString::number(entityObj.value("stictionVelocity").toDouble(1.), 'g', 15));
        m_slidingSpeed->setExpression(QString::number(entityObj.value("frictionVelocity").toDouble(10.), 'g', 15));
        const MxMotionExt::ContactVelocityCurveLaw law =
            MxMotionExt::ContactVelocityCurveLaw::fromJson(entityObj.value(QStringLiteral("contactCurve")).toObject());

        if (m_chkEnableContactCurve)
            m_chkEnableContactCurve->setChecked(law.enabled);
        if (m_foldContactCurve)
            m_foldContactCurve->setExpanded(law.enabled);
        if (m_chkLatchImpactSpeed)
            m_chkLatchImpactSpeed->setChecked(law.latchImpactSpeedPerBounce);
        if (m_cmbContactStiffMode)
        {
            const int idx = m_cmbContactStiffMode->findData(static_cast<int>(law.stiffnessMode));
            m_cmbContactStiffMode->setCurrentIndex(idx >= 0 ? idx : 2);
        }
        if (m_cmbContactDampMode)
        {
            const int idx = m_cmbContactDampMode->findData(static_cast<int>(law.dampingMode));
            m_cmbContactDampMode->setCurrentIndex(idx >= 0 ? idx : 1);
        }
        updateContactCurveUiState();
        if (m_contactStiffCurveEditor)
            m_contactStiffCurveEditor->setCurve(law.stiffnessCurve);
        if (m_contactDampCurveEditor)
            m_contactDampCurveEditor->setCurve(law.dampingCurve);
        m_loadingContactCurve = false;

        if (m_foldContactCurve)
            QTimer::singleShot(0, m_foldContactCurve, [this]() { m_foldContactCurve->refreshLayout(); });
    }

    void mMotionContactPanel::connectSig()
    {
        // 暂时不需要额外连接
    }

    void mMotionContactPanel::disconnectSig()
    {
        // 暂时不需要额外断开
    }

    void mMotionContactPanel::slot_subWindowActivated(QMdiSubWindow* subWindow)
    {
        // 视口切换时刷新体列表
        refreshBodyComboBoxes();
    }

    void mMotionContactPanel::slot_finishedPick()
    {
        // 拾取完成处理
    }

    void mMotionContactPanel::highlightBody(int bodyId, const std::string& key, const QColor& color)
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;

        auto widget_ptr = getCVM->getPreRenderWidget();
        auto highlight_controller = widget_ptr->getHighlightController();
        if (!highlight_controller)
            return;

        auto geoHighLightRender = highlight_controller->getExtraPreGeoHighLightRender(key);
        if (!geoHighLightRender)
            return;

        auto motionBodyData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getManager<mMotionBodyManager>(Physical_MotionBody).getData(bodyId);
        if (!motionBodyData)
        {
            // bodyId 无效时仅清空该 key 对应的高亮，不影响其他 key
            mGeoSelectData* geoData = new mGeoSelectData();
            geoData->UpdatePickData(SelectionOperate::ADD, SelectionInfoType::GeoPart, std::vector<int>());
            geoHighLightRender->updateHighLightRender(geoData, HighStyle::PartAABB);
            delete geoData;
            getCVM->getPreRenderWidget()->updatePaint();
            return;
        }

        geoHighLightRender->setHighLightColor(color.red(), color.green(), color.blue());
        mGeoSelectData* geoData = new mGeoSelectData();
        auto cSet = mMotionRefMap::getSet(Physical_MotionBody, motionBodyData->getId(), Physical_Part);
        geoData->UpdatePickData(SelectionOperate::ADD, SelectionInfoType::GeoPart, std::vector<int>(cSet.begin(), cSet.end()));
        geoHighLightRender->updateHighLightRender(geoData, HighStyle::PartAABB);
        delete geoData;
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionContactPanel::clearBodyHighlights()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto highlight_controller = getCVM->getPreRenderWidget()->getHighlightController();
        if (!highlight_controller)
            return;

        auto actionRender = highlight_controller->getExtraPreGeoHighLightRender(std::string("contactBodyAction"));
        if (actionRender)
        {
            mGeoSelectData* geoData = new mGeoSelectData();
            geoData->UpdatePickData(SelectionOperate::ADD, SelectionInfoType::GeoPart, std::vector<int>());
            actionRender->updateHighLightRender(geoData, HighStyle::PartAABB);
            delete geoData;
        }
        auto baseRender = highlight_controller->getExtraPreGeoHighLightRender(std::string("contactBodyBase"));
        if (baseRender)
        {
            mGeoSelectData* geoData = new mGeoSelectData();
            geoData->UpdatePickData(SelectionOperate::ADD, SelectionInfoType::GeoPart, std::vector<int>());
            baseRender->updateHighLightRender(geoData, HighStyle::PartAABB);
            delete geoData;
        }
        getCVM->getPreRenderWidget()->updatePaint();
    }
}
