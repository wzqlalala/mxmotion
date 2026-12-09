#include "mMotionContactPanel.h"
#include "MotionJsonBridge.h"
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

        auto makePickBtn = [](const QString& iconPath, const QString& tip) {
            QToolButton* b = new QToolButton();
            b->setIcon(QIcon(iconPath));
            b->setToolTip(tip);
            b->setFixedWidth(30);
            return b;
            };

        auto makeSpinBox = [](double min, double max, int decimals) {
            QDoubleSpinBox* spb = new QDoubleSpinBox();
            spb->setRange(min, max);
            spb->setDecimals(decimals);
            spb->setButtonSymbols(QAbstractSpinBox::NoButtons);
            return spb;
            };

        // ==================== 1. 基础信息层 ====================
        FoldSection* foldBasic = new FoldSection("基础信息", this);foldBasic->setParent(nullptr);

        m_cmbContactType = new QComboBox();
        m_cmbContactType->addItems({ "CAD接触", "小面接触" });
        foldBasic->addRow(new PanelLabel("接触类型:"), m_cmbContactType);
        //m_mainLayout->addWidget(foldBasic);

        // ==================== 2. 接触对象层 ====================
        FoldSection* foldBodies = new FoldSection("接触对象", this);

        m_cmbActionBody = new QComboBox();
        MxMotionExt::makeComboCompactShrinkable(m_cmbActionBody, 4);
        foldBodies->addRow(new PanelLabel("动作体:"), m_cmbActionBody);

        m_cmbBaseBody = new QComboBox();
        MxMotionExt::makeComboCompactShrinkable(m_cmbBaseBody, 4);
        foldBodies->addRow(new PanelLabel("基本体:"), m_cmbBaseBody);

        m_mainLayout->addWidget(foldBodies);

        // ==================== 3. 基本参数层 ====================
        FoldSection* foldParams = new FoldSection("基本参数", this);

        m_spbStiffness = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbStiffness->setExpression("100000");
        m_spbStiffness->setUnit(QStringLiteral("N/mm"));
        foldParams->addRow(new PanelLabel("刚度:"), m_spbStiffness);

        m_spbForceExponent = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbForceExponent->setExpression("1.5");
        // IMPACT 力律指数：法向力 F = K*δ^指数 - 阻尼项；默认 Hertz 指数 1.5
        m_spbForceExponent->setToolTip(QStringLiteral("IMPACT 法向力指数：F = K·δ^n，默认 Hertz 接触指数 1.5"));
        foldParams->addRow(new PanelLabel("力指数:"), m_spbForceExponent);

        m_spbMaterialDamping = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbMaterialDamping->setExpression("0.05");
        m_spbMaterialDamping->setUnit(QStringLiteral("N·s/mm"));
        foldParams->addRow(new PanelLabel("材料阻尼:"), m_spbMaterialDamping);

        m_spbPenetrationDepth = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbPenetrationDepth->setExpression("0.1");
        m_spbPenetrationDepth->setUnit(QStringLiteral("mm"));
        m_spbPenetrationDepth->setToolTip(QStringLiteral(
            "阻尼达到全值的穿透深度（IMPACT 接触阻尼过渡深度），非零力死区；默认 0.1 mm"));
        foldParams->addRow(new PanelLabel("穿透深度:"), m_spbPenetrationDepth);

        m_mainLayout->addWidget(foldParams);

        // ==================== 4. 摩擦参数层（对标 NX/Adams 基本参数流） ====================
        FoldSection* foldFriction = new FoldSection("库仑摩擦", this);

        m_chkFrictionEnabled = new QCheckBox("启用摩擦");
        foldFriction->addRow(new PanelLabel("摩擦开关:"), m_chkFrictionEnabled);

        m_spbStaticFriction = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbStaticFriction->setExpression("0");
        foldFriction->addRow(new PanelLabel("静摩擦系数:"), m_spbStaticFriction);

        m_spbDynamicFriction = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbDynamicFriction->setExpression("0");
        foldFriction->addRow(new PanelLabel("动摩擦系数:"), m_spbDynamicFriction);

        m_mainLayout->addWidget(foldFriction);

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
        m_cmbGeometryMode->addItem(QStringLiteral("自动（推荐）"), static_cast<int>(MotionContactGeometryMode::Auto));
        m_cmbGeometryMode->addItem(QStringLiteral("精确曲面网格"), static_cast<int>(MotionContactGeometryMode::ExactMesh));
        m_cmbGeometryMode->addItem(QStringLiteral("仅凸包（快速近似）"), static_cast<int>(MotionContactGeometryMode::ConvexHull));
        m_cmbGeometryMode->setToolTip(QStringLiteral(
            "自动（推荐）：固定/接地体自动保留精确非凸表面（BVH），运动体按零件自动判别凸/凹形——"
            "凸零件直建实心凸包，明显凹零件自动分层凸棱柱或实心凸分解（带缓存），兼顾精度、防卡穿透与速度；\n"
            "精确曲面网格：双方均按离散三角面片处理（高速深穿透冲击慎用）；\n"
            "仅凸包（快速近似）：双方均按各零件独立凸包近似。"));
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

        // 2. 动作体切换
        connect(m_cmbActionBody, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (!m_motionContactData) return;
            int bodyId = m_cmbActionBody->itemData(index).toInt();
            mMotionRefMap::set(Physical_MotionContact, m_motionContactData->getId(), Physical_MotionBody, MapRelation_MotionActionBody, bodyId);
            highlightBody(bodyId, std::string("contactBodyAction"), mMotionPanelColors::bodyA());
            // 写数据后刷新树状态，消除"未选择作用体"的过期警告
            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionContactSig(false, m_motionContactData->getId());
            });

        // 2.5 几何接触模式切换（高级参数：自动 / 精确曲面网格 / 仅凸包）
        connect(m_cmbGeometryMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (!m_motionContactData) return;
            const auto mode = static_cast<MechMotionData::MotionContactGeometryMode>(
                m_cmbGeometryMode->itemData(index).toInt());
            m_motionContactData->setGeometryMode(mode);
            });

        // 3. 基本体切换
        connect(m_cmbBaseBody, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (!m_motionContactData) return;
            int bodyId = m_cmbBaseBody->itemData(index).toInt();
            mMotionRefMap::set(Physical_MotionContact, m_motionContactData->getId(), Physical_MotionBody, MapRelation_MotionBaseBody, bodyId);
            highlightBody(bodyId, std::string("contactBodyBase"), mMotionPanelColors::bodyB());
            // 写数据后刷新树状态，消除"未选择基本体"的过期警告
            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionContactSig(false, m_motionContactData->getId());
            });

        // 4. 基本参数同步
        connect(m_spbStiffness, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setStiffness(MxMotionExt::evalMotionCalcOrDefault(m_spbStiffness, m_motionContactData->getStiffness()));
            });
        connect(m_spbForceExponent, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setForceExponent(MxMotionExt::evalMotionCalcOrDefault(m_spbForceExponent, m_motionContactData->getForceExponent()));
            });
        connect(m_spbMaterialDamping, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setMaterialDamping(MxMotionExt::evalMotionCalcOrDefault(m_spbMaterialDamping, m_motionContactData->getMaterialDamping()));
            });
        connect(m_spbPenetrationDepth, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setPenetrationDepth(MxMotionExt::evalMotionCalcOrDefault(m_spbPenetrationDepth, m_motionContactData->getPenetrationDepth()));
            });

        // 5. 摩擦参数同步
        connect(m_chkFrictionEnabled, &QCheckBox::toggled, this, [this](bool checked) {
            if (m_motionContactData) m_motionContactData->setFrictionEnabled(checked);
            updateFrictionVisibility();
            });
        connect(m_spbStaticFriction, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setStaticFriction(MxMotionExt::evalMotionCalcOrDefault(m_spbStaticFriction, m_motionContactData->getStaticFriction()));
            });
        connect(m_spbDynamicFriction, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionContactData) m_motionContactData->setDynamicFriction(MxMotionExt::evalMotionCalcOrDefault(m_spbDynamicFriction, m_motionContactData->getDynamicFriction()));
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

        refreshBodyComboBoxes();
        updateUIFromData();
        updateFrictionVisibility();
        updateActionFacetVisibility();
        updateBaseFacetVisibility();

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

        refreshBodyComboBoxes();
        updateUIFromData();
        updateFrictionVisibility();
        updateActionFacetVisibility();
        updateBaseFacetVisibility();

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
            m_cmbActionBody->addItem(name, id);
            m_cmbBaseBody->addItem(name, id);
        }
    }

    void mMotionContactPanel::updateUIFromData()
    {
        if (!m_motionContactData) return;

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

        m_spbStiffness->setExpression(QString::number(m_motionContactData->getStiffness()));
        m_spbForceExponent->setExpression(QString::number(m_motionContactData->getForceExponent()));
        m_spbMaterialDamping->setExpression(QString::number(m_motionContactData->getMaterialDamping()));
        m_spbPenetrationDepth->setExpression(QString::number(m_motionContactData->getPenetrationDepth()));

        m_chkFrictionEnabled->setChecked(m_motionContactData->getFrictionEnabled());
        m_spbStaticFriction->setExpression(QString::number(m_motionContactData->getStaticFriction()));
        m_spbDynamicFriction->setExpression(QString::number(m_motionContactData->getDynamicFriction()));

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

        // 临时高亮动作体（黄）和基本体（洋红）
        clearBodyHighlights();
        highlightBody(mMotionRefMap::get(Physical_MotionContact, m_motionContactData->getId(), Physical_MotionBody, MapRelation_MotionActionBody), std::string("contactBodyAction"), QColor(255, 255, 0));
        highlightBody(mMotionRefMap::get(Physical_MotionContact, m_motionContactData->getId(), Physical_MotionBody, MapRelation_MotionBaseBody), std::string("contactBodyBase"), QColor(255, 0, 255));
    }

    void mMotionContactPanel::updateFrictionVisibility()
    {
        bool enabled = m_chkFrictionEnabled->isChecked();
        m_spbStaticFriction->setEnabled(enabled);
        m_spbDynamicFriction->setEnabled(enabled);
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
