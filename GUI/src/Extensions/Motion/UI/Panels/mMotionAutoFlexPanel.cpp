#include "mMotionAutoFlexPanel.h"
#include "MotionExtendedPanels.h"
#include "BaseMotionPrepare.h"
#include "NativeMotionGeometry.h"
#include <QJsonArray>
#include "MotionJsonBridge.h"
#include "MotionModeInspectorDialog.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionRefMap.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mPanelHostProvider.h"
#include "mGetSetTypeTemplate.h"
#include "mMeshData.h"
#include "mMotionFlexBridge.h"
#include "mMotionFlexMxExport.h"
#include "mGeneralPickUp.h"
#include "mPickWidgetController.h"
#include "PickCommonFunction.h"
#include <QHBoxLayout>
#include <QPushButton>
#include <QSet>
#include <QDir>
#include <QRegularExpression>
#include <QProcess>
#include <QThread>
#include <QDateTime>
#include <QCoreApplication>
#include <QTextCodec>
#include <QTimer>
#include <algorithm>
#include <set>

#include "mModelData.h"
#include "mMotionAutoFlex.h"
#include "mMotionAutoFlexManager.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMaterialManager.h"
#include "mMaterialBase.h"

#include <QComboBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QToolButton>
#include <QMessageBox>
#include <QLabel>
#include <QPushButton>

using namespace MechPreData;
using namespace MechMotionData;
using namespace MxFunctions;

namespace MechMainWindow {

    mMotionAutoFlexPanel::mMotionAutoFlexPanel(QWidget* parent)
        : mPanelBase(parent)
        , m_flexData(nullptr)
        , m_mainLayout(nullptr)
    {
        m_mainLayout = new QVBoxLayout(this);

        // 输入框统一去上下箭头（美观：纯输入，滚轮/键盘仍可调值）
        auto noButtons = [](QDoubleSpinBox* sb) { sb->setButtonSymbols(QAbstractSpinBox::NoButtons); return sb; };

        // ==================== 1. 基础信息 ====================
        FoldSection* foldBasic = new FoldSection("基础信息", this);

        m_cmbTargetBody = new QComboBox();
        foldBasic->addRow(new PanelLabel("目标刚体:"), m_cmbTargetBody);

        m_cmbMaterial = new QComboBox(this);
        m_cmbMaterial->setVisible(false);

        //【附着节点·拾取控件】同边界/集合面板的 mGeneralPickUp 通用控件：
        //节点 ID 列表可见、可增删；留空时"生成mx/保存"自动按运动副收组并回显
        m_attachPickWidget = mGeneralPickUp::createPickWidget(CBBlue);
        m_attachPickWidget->setPickWidgetVisible(true);
        m_attachPickWidget->setDefultTip(QStringLiteral("请选择"), QStringLiteral("附着节点"));
        if (m_attachPickWidget->widget())
            m_attachPickWidget->widget()->setToolTip(QStringLiteral("拾取有限元网格附着节点；留空时自动按关联运动副铰点与影响半径收组"));
        m_attachPickWidget->setPickFilter({ (int)MxFunctions::PickDataType::Node });
        m_attachPickWidget->setAllowedTypes(&MechCommon::pickOnlyNode);
        connect(m_attachPickWidget, &mPickWidgetController::dataChanged, this, [this] {
            setProperty("mxFlexAttachmentSelectionEdited", true);
        });
        connect(m_attachPickWidget, &mPickWidgetController::pickActiveChanged, this, [this](bool isActive) {
            if (isActive)
                enterAttachNodePickMode();
            else
                exitAttachNodePickMode(isEditing());
        });
        foldBasic->addRow(new PanelLabel("附着节点:"), m_attachPickWidget->widget());

        m_chkEnabled = new QCheckBox("启用");
        m_chkEnabled->setChecked(true);
        connect(m_chkEnabled, &QCheckBox::clicked, this, [this](bool) {
            m_userToggledEnabled = true;
        });
        foldBasic->addRow(new PanelLabel("状态:"), m_chkEnabled);

        m_mainLayout->addWidget(foldBasic);

        // ==================== 1.5 材料（独立折叠框，直接展示材料力学常数） ====================
        {
            FoldSection* foldMaterial = new FoldSection(QString::fromUtf8("材料"), this);

            m_spbMatE = new MxFunctions::mCalcLineEdit(
                "210000", MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, this);
            m_spbMatE->setUnit(QStringLiteral("MPa"));
            m_spbMatE->setToolTip(QString::fromUtf8("弹性模量 E，单位 MPa（默认钢 210000，支持表达式）"));
            foldMaterial->addRow(new PanelLabel(QString::fromUtf8("弹性模量:")), m_spbMatE);

            m_spbMatNu = new MxFunctions::mCalcLineEdit(
                "0.3", MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, this);
            m_spbMatNu->setToolTip(QString::fromUtf8("泊松比 ν（钢 0.3，须 <0.5）"));
            foldMaterial->addRow(new PanelLabel(QString::fromUtf8("泊松比:")), m_spbMatNu);

            m_spbMatRho = new MxFunctions::mCalcLineEdit(
                "7.85e-6", MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, this);
            m_spbMatRho->setUnit(QStringLiteral("kg/mm³"));
            m_spbMatRho->setToolTip(QString::fromUtf8("密度 ρ，单位 kg/mm³（钢 7.85e-6，支持表达式）"));
            foldMaterial->addRow(new PanelLabel(QString::fromUtf8("密度:")), m_spbMatRho);

            connect(m_cmbMaterial, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
                loadMaterialPropsToSpins();
            });
            m_mainLayout->addWidget(foldMaterial);
        }

        // ==================== 2. 网格参数 ====================
        FoldSection* foldMesh = new FoldSection("网格参数", this);

        m_spbElementSize = new MxFunctions::mCalcLineEdit(
            "5", MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, this);
        m_spbElementSize->setUnit(QStringLiteral("mm"));
        m_spbElementSize->setToolTip(QString::fromUtf8("四面体网格目标单元尺寸（mm，支持表达式）"));
        foldMesh->addRow(new PanelLabel("单元尺寸:"), m_spbElementSize);

        m_cmbMeshType = new QComboBox();
        m_cmbMeshType->addItem("线性", static_cast<int>(FlexMeshType::Linear));
        m_cmbMeshType->addItem("二次", static_cast<int>(FlexMeshType::Quadratic));
        m_cmbMeshType->setVisible(false);   //【暂隐】当前固定 tet4 线性（Tet10 升级在遗留清单）
        m_cmbMeshType->setParent(this);   //【暂隐】未接通：不进布局（不留空标签）

        m_spbMinElementSize = new QDoubleSpinBox();
        m_spbMinElementSize->setRange(0.001, 1e6);
        m_spbMinElementSize->setDecimals(3);
        m_spbMinElementSize->setValue(1.0);
        m_spbMinElementSize->setSuffix(" mm");
        m_spbMinElementSize->setVisible(false);   //【暂隐】自动剖分只消费单元尺寸
        m_spbMinElementSize->setParent(this);   //【暂隐】未接通

        m_chkCurvatureRefinement = new QCheckBox("启用");
        m_chkCurvatureRefinement->setChecked(true);
        m_chkCurvatureRefinement->setVisible(false);   //【暂隐】未接通
        m_chkCurvatureRefinement->setParent(this);   //【暂隐】未接通

        m_mainLayout->addWidget(foldMesh);

        // ==================== 3. 模态分析参数 ====================
        FoldSection* foldModal = new FoldSection("模态分析参数", this);

        m_spbModeCount = new QSpinBox();
        m_spbModeCount->setObjectName(QStringLiteral("mxAutoFlexModeCount"));
        m_spbModeCount->setRange(1, 1000);
        m_spbModeCount->setValue(10);
        m_spbModeCount->setButtonSymbols(QAbstractSpinBox::NoButtons);
        foldModal->addRow(new PanelLabel("模态数:"), m_spbModeCount);

        m_spbFreqCutoff = new MxFunctions::mCalcLineEdit(
            "0", MxFunctions::mCalcLineEdit::CalcMode::NonNegative, this);
        m_spbFreqCutoff->setNonNegative(true);
        m_spbFreqCutoff->setUnit(QStringLiteral("Hz"));
        m_spbFreqCutoff->setToolTip(QString::fromUtf8("丢弃高于该频率的模态（缩减前截断）。0=不截断；低于一阶模态会报错"));
        foldModal->addRow(new PanelLabel("截断频率:"), m_spbFreqCutoff);

        m_cmbSolverType = new QComboBox();
        m_cmbSolverType->addItem("Lanczos", static_cast<int>(FlexSolverType::Lanczos));
        m_cmbSolverType->addItem("子空间迭代", static_cast<int>(FlexSolverType::Subspace));
        m_cmbSolverType->setVisible(false);   //【暂隐】求解器自动选路（小问题稠密/大问题子空间迭代），不消费此选项
        m_cmbSolverType->setParent(this);   //【暂隐】自动选路

        m_spbFreqLower = new QDoubleSpinBox();
        m_spbFreqLower->setRange(0.0, 1e6);
        m_spbFreqLower->setDecimals(2);
        m_spbFreqLower->setValue(0.0);
        m_spbFreqLower->setSuffix(" Hz");
        m_spbFreqLower->setVisible(false);   //【暂隐】未接通
        m_spbFreqLower->setParent(this);   //【暂隐】未接通

        m_spbFreqUpper = new QDoubleSpinBox();
        m_spbFreqUpper->setRange(0.0, 1e6);
        m_spbFreqUpper->setDecimals(2);
        m_spbFreqUpper->setValue(1e6);
        m_spbFreqUpper->setSuffix(" Hz");
        m_spbFreqUpper->setVisible(false);   //【暂隐】未接通
        m_spbFreqUpper->setParent(this);   //【暂隐】未接通

        m_chkRigidBodyModeFilter = new QCheckBox("启用");
        m_chkRigidBodyModeFilter->setChecked(true);
        m_chkRigidBodyModeFilter->setVisible(false);   //【暂隐】CB 夹持基天然无刚体模态，无意义
        m_chkRigidBodyModeFilter->setParent(this);   //【暂隐】CB 夹持基天然无刚体模态

        m_mainLayout->addWidget(foldModal);

        // ==================== 4. 界面连接参数 ====================
        FoldSection* foldConn = new FoldSection("界面连接参数", this);

        m_cmbConnectionType = new QComboBox();
        m_cmbConnectionType->addItem("RBE2 (刚性)", static_cast<int>(FlexConnectionType::RBE2));
        m_cmbConnectionType->addItem("RBE3 (柔性)", static_cast<int>(FlexConnectionType::RBE3));
        m_cmbConnectionType->addItem("焊缝连接", static_cast<int>(FlexConnectionType::Weld));
        m_cmbConnectionType->setVisible(false);   //【暂隐】固定用点焊接焊（RBE2 语义）
        m_cmbConnectionType->setParent(this);   //【暂隐】固定点焊接焊

        m_edtInterfaceDofs = new QLineEdit("X,Y,Z,RX,RY,RZ");
        m_edtInterfaceDofs->setPlaceholderText("如: X,Y,Z,RX,RY,RZ");
        m_edtInterfaceDofs->setVisible(false);   //【暂隐】接口固定全 6 自由度焊接
        m_edtInterfaceDofs->setParent(this);   //【暂隐】固定全 6 自由度焊接

        m_spbConnectionRadius = new MxFunctions::mCalcLineEdit(
            "0", MxFunctions::mCalcLineEdit::CalcMode::NonNegative, this);
        m_spbConnectionRadius->setNonNegative(true);
        m_spbConnectionRadius->setUnit(QStringLiteral("mm"));
        m_spbConnectionRadius->setToolTip(QString::fromUtf8("0=自动：按 3x 单元平均边长自动收连接节点；大于 0 时按给定半径收"));
        foldConn->addRow(new PanelLabel("影响半径:"), m_spbConnectionRadius);

        m_mainLayout->addWidget(foldConn);

        // ==================== 5. 输出控制 ====================
        FoldSection* foldOutput = new FoldSection("输出控制", this);

        m_chkOutputModeShapes = new QCheckBox("输出");
        m_chkOutputModeShapes->setChecked(true);
        foldOutput->addRow(new PanelLabel("模态振型:"), m_chkOutputModeShapes);

        m_chkOutputStressStrain = new QCheckBox("输出");
        m_chkOutputStressStrain->setChecked(true);
        foldOutput->addRow(new PanelLabel("应力/应变:"), m_chkOutputStressStrain);

        m_cmbOutputFormat = new QComboBox();
        m_cmbOutputFormat->addItem("MNF (ADAMS)", static_cast<int>(FlexOutputFormat::MNFF));
        m_cmbOutputFormat->addItem("RST (ANSYS)", static_cast<int>(FlexOutputFormat::RST));
        m_cmbOutputFormat->addItem("OP2 (NASTRAN)", static_cast<int>(FlexOutputFormat::OP2));
        foldOutput->addRow(new PanelLabel("输出格式:"), m_cmbOutputFormat);

        //【暂隐】输出控制整组：MNF/RST/OP2 导出与应力应变恢复未实现（遗留清单）
        foldOutput->setVisible(false);
        m_mainLayout->addWidget(foldOutput);

        // ==================== 6. 阻尼参数 ====================
        //折叠区与参数行在 setupDampingUI 构建；参数行不在此挂载，
        //由 slot_dampingTypeChanged 按当前类型动态 addRow（见其注释）
        setupDampingUI();

        // 阻尼类型切换
        connect(m_cmbDampingType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &mMotionAutoFlexPanel::slot_dampingTypeChanged);
        //【刚柔耦合】目标刚体切换：联动包围盒高亮，并预览其体网格表面（若正处于节点拾取态则切换到新刚体网格）
        connect(m_cmbTargetBody, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            const int bodyId = m_cmbTargetBody->currentData().toInt();
            showAttachNodesInWidget({});
            setProperty("mxFlexAttachmentSelectionEdited", false);
            if (m_inAttachNodePickMode) {
                exitAttachNodePickMode(false);
                if (m_attachPickWidget && m_attachPickWidget->isPickActive()) {
                    enterAttachNodePickMode();
                    return;
                }
            }
            if (m_cmbTargetBody->currentIndex() < 0 || bodyId < 0 || !mMotionFlexBridge::previewFlexBodyMesh(getCVM ? MxMotionExt::mxMotionModel(getCVM->getModelData()) : nullptr, bodyId, QStringLiteral("__flex_preview__"))) {
                mMotionFlexBridge::clearFlexBodyPreview();
            }
            updateTargetBodyHighlight(bodyId);
            if (getCVM && getCVM->getPreRenderWidget())
                getCVM->getPreRenderWidget()->updatePaint();
        });
        slot_dampingTypeChanged(0);

        // ==================== 7. 操作按钮 ====================
        QWidget* btnWidget = new QWidget(this);
        btnWidget->setObjectName(QStringLiteral("mxAutoFlexActionRow"));
        QHBoxLayout* btnLayout = new QHBoxLayout(btnWidget);
        btnLayout->setContentsMargins(0, 0, 0, 0);
        btnLayout->setSpacing(MxFunctions::UiMetrics::rowGap());

        //【MNF 离线缩减】生成 mx：当前条目 → 结构求解器输入（CMS/CB + mnf 输出），
        //求解器跑 mx 得 .mnf 后供多体侧导入（离线路径与求解时在线缩减并存）
        QPushButton* mxBtn = new QPushButton(QStringLiteral("导出 MNF"));
        mxBtn->setToolTip(QString::fromUtf8("导出 .mx 并调用结构求解器生成 .mnf，生成后自动切换为引用该 MNF 柔性体（原自动柔性体自动停用）"));
        QPushButton* saveBtn = new QPushButton(QStringLiteral("确定"));
        saveBtn->setToolTip(QString::fromUtf8("保存并启用当前自动柔性体（若同刚体已绑定外部 MNF 将自动停用外部 MNF）"));
        QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"));
        MxMotionExt::styleMotionSecondaryButton(mxBtn);
        MxMotionExt::styleMotionPrimaryButton(saveBtn);
        MxMotionExt::styleMotionSecondaryButton(cancelBtn);
        btnLayout->addWidget(mxBtn);
        btnLayout->addStretch();
        btnLayout->addWidget(saveBtn);
        btnLayout->addWidget(cancelBtn);

        m_mainLayout->addWidget(btnWidget);
        m_mainLayout->addStretch();

        connect(mxBtn, &QPushButton::clicked, this, &mMotionAutoFlexPanel::slot_exportMx);
        connect(saveBtn, &QPushButton::clicked, this, &mMotionAutoFlexPanel::slot_save);
        connect(cancelBtn, &QPushButton::clicked, this, &mMotionAutoFlexPanel::slot_cancel);
    }

    mMotionAutoFlexPanel::~mMotionAutoFlexPanel()
    {
        if (m_mainLayout != nullptr)
        {
            delete m_mainLayout;
            m_mainLayout = nullptr;
        }
    }

    void mMotionAutoFlexPanel::newMotionAutoFlexPanel()
    {
        setEditing(true);
        m_userToggledEnabled = false;
        setProperty("mxFlexAttachmentSelectionEdited", false);
        setProperty("mxPendingInterfaceMode", QStringLiteral("SharedBody"));
        if (m_attachPickWidget)
        {
            m_attachPickWidget->setPickActive(false);
            m_attachPickWidget->clearAllHighlight();
        }
        exitAttachNodePickMode(false);
        showAttachNodesInWidget({});
        m_flexData = nullptr;
        MxMotionExt::appendMotionEngineExtensions(this, QStringLiteral("autoFlexBodies"), -1);
        refreshBodyList();
        refreshMaterialList();

        const QSignalBlocker b1(m_cmbTargetBody); m_cmbTargetBody->setCurrentIndex(m_cmbTargetBody->count() > 1 ? 1 : 0);
        {
            const QSignalBlocker b2(m_cmbMaterial); m_cmbMaterial->setCurrentIndex(0);
        }
        loadMaterialPropsToSpins();   //【材料直输】新建默认带出默认钢参数
        m_chkEnabled->setChecked(true);

        // 网格参数
        const QSignalBlocker b4(m_spbElementSize); m_spbElementSize->setExpression(QStringLiteral("5"));
        const QSignalBlocker b5(m_cmbMeshType); m_cmbMeshType->setCurrentIndex(0);
        const QSignalBlocker b6(m_spbMinElementSize); m_spbMinElementSize->setValue(1.0);
        m_chkCurvatureRefinement->setChecked(true);

        // 模态分析参数
        const QSignalBlocker b7(m_spbModeCount); m_spbModeCount->setValue(10);
        const QSignalBlocker b8(m_spbFreqCutoff); m_spbFreqCutoff->setExpression(QStringLiteral("0"));   // 0=不截断
        const QSignalBlocker b9(m_cmbSolverType); m_cmbSolverType->setCurrentIndex(0);
        const QSignalBlocker b10(m_spbFreqLower); m_spbFreqLower->setValue(0.0);
        const QSignalBlocker b11(m_spbFreqUpper); m_spbFreqUpper->setValue(1e6);
        m_chkRigidBodyModeFilter->setChecked(true);

        // 界面连接参数
        const QSignalBlocker b12(m_cmbConnectionType); m_cmbConnectionType->setCurrentIndex(0);
        const QSignalBlocker b13(m_edtInterfaceDofs); m_edtInterfaceDofs->setText("X,Y,Z,RX,RY,RZ");
        const QSignalBlocker b14(m_spbConnectionRadius); m_spbConnectionRadius->setExpression(QStringLiteral("0"));

        // 输出控制
        m_chkOutputModeShapes->setChecked(true);
        m_chkOutputStressStrain->setChecked(true);
        const QSignalBlocker b15(m_cmbOutputFormat); m_cmbOutputFormat->setCurrentIndex(0);

        // 阻尼参数（默认=验证配置 Rayleigh(10, 2e-4)；combo 索引=枚举值：0无/1模态比/2瑞利）
        const QSignalBlocker b16(m_cmbDampingType); m_cmbDampingType->setCurrentIndex(2);
        const QSignalBlocker b17(m_spbModalDampingRatio); m_spbModalDampingRatio->setValue(0.02);
        const QSignalBlocker b18(m_spbRayleighMass); m_spbRayleighMass->setValue(10.0);
        const QSignalBlocker b19(m_spbRayleighStiffness); m_spbRayleighStiffness->setValue(2.0e-4);
        slot_dampingTypeChanged(2);

        mMotionFlexBridge::clearFlexBodyPreview();
        updateTargetBodyHighlight(m_cmbTargetBody->currentData().toInt());
        connectSig();
        // 注意：自动柔性体为重量级面板，仅在点击“确定”（或“导出 MNF”）时才创建实体与剖分网格，
        // 避免直接点“取消”或切走时残留空柔性体节点。
    }

    void mMotionAutoFlexPanel::editMotionAutoFlexPanel(int id)
    {
        setEditing(true);
        m_userToggledEnabled = false;
        setProperty("mxFlexAttachmentSelectionEdited", false);
        if (!getCVM) return;
        if (m_attachPickWidget)
        {
            m_attachPickWidget->setPickActive(false);
            m_attachPickWidget->clearAllHighlight();
        }
        exitAttachNodePickMode(false);
        m_flexData = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionAutoFlexManager>(Physical_MotionAutoFlex).getData(id);
        if (!m_flexData) return;

        refreshBodyList();
        refreshMaterialList();
        updateUIFromData();
        connectSig();
        const int bodyId = m_cmbTargetBody->currentData().toInt();
        if (m_cmbTargetBody->currentIndex() >= 0 && bodyId >= 0) {
            if (!mMotionFlexBridge::previewFlexBodyMesh(getCVM->getModelData(), bodyId, QStringLiteral("__flex_preview__")))
                mMotionFlexBridge::clearFlexBodyPreview();
        } else {
            mMotionFlexBridge::clearFlexBodyPreview();
        }
        updateTargetBodyHighlight(bodyId);
        if (getCVM->getPreRenderWidget())
            getCVM->getPreRenderWidget()->updatePaint();
    }

    //数据对象即将被删除（树删除前调用）：置空编辑指针防悬垂（周期边界同款约定）
    void mMotionAutoFlexPanel::onMotionAutoFlexDataAboutToBeDestroyed(int id)
    {
        if (id >= 0)
        {
            if (m_flexData == nullptr || id != m_flexData->getId())
                return;
        }
        m_flexData = nullptr;
        if (m_attachPickWidget)
        {
            m_attachPickWidget->detachActive();
            m_attachPickWidget->clearAllHighlight();
        }
        exitAttachNodePickMode(false);
        showAttachNodesInWidget({});
        mMotionFlexBridge::clearFlexBodyPreview();
        clearTargetBodyHighlight();
    }

    void mMotionAutoFlexPanel::uneditMotionAutoFlexPanel()
    {
        if (!isEditing())
            return;
        if (m_attachPickWidget)
        {
            m_attachPickWidget->setPickActive(false);
            m_attachPickWidget->clearAllHighlight();
        }
        exitAttachNodePickMode(false);
        showAttachNodesInWidget({});
        mMotionFlexBridge::clearFlexBodyPreview();
        clearTargetBodyHighlight();
        if (getCVM && getCVM->getPreRenderWidget())
            getCVM->getPreRenderWidget()->updatePaint();
        setEditing(false);
        disconnectSig();
        m_flexData = nullptr;
    }

    void mMotionAutoFlexPanel::updateUIFromData()
    {
        if (!m_flexData) return;

        int bodyIndex = m_cmbTargetBody->findData(mMotionRefMap::get(Physical_MotionAutoFlex, m_flexData->getId(), Physical_MotionBody));
        const QSignalBlocker b1(m_cmbTargetBody);
        m_cmbTargetBody->setCurrentIndex(bodyIndex != -1 ? bodyIndex : 0);

        int matIndex = m_cmbMaterial->findData(m_flexData->getMaterialId());
        {
            const QSignalBlocker b2(m_cmbMaterial);
            m_cmbMaterial->setCurrentIndex(matIndex != -1 ? matIndex : 0);
        }
        loadMaterialPropsToSpins();   //【材料直输】带出所选材料参数

        QVector<int> pts = m_flexData->getAttachPoints();
        showAttachNodesInWidget(std::vector<int>(pts.begin(), pts.end()));

        m_chkEnabled->setChecked(m_flexData->isEnabled());

        // 网格参数
        const QSignalBlocker b4(m_spbElementSize);
        m_spbElementSize->setExpression(QString::number(m_flexData->getElementSize(), 'g', 12));

        int meshIdx = m_cmbMeshType->findData(static_cast<int>(m_flexData->getMeshType()));
        const QSignalBlocker b5(m_cmbMeshType);
        m_cmbMeshType->setCurrentIndex(meshIdx != -1 ? meshIdx : 0);

        const QSignalBlocker b6(m_spbMinElementSize);
        m_spbMinElementSize->setValue(m_flexData->getMinElementSize());

        m_chkCurvatureRefinement->setChecked(m_flexData->getCurvatureRefinement());

        // 模态分析参数
        const QSignalBlocker b7(m_spbModeCount);
        m_spbModeCount->setValue(m_flexData->getModeCount());

        const QSignalBlocker b8(m_spbFreqCutoff);
        m_spbFreqCutoff->setExpression(QString::number(m_flexData->getFreqCutoff(), 'g', 12));

        int solverIdx = m_cmbSolverType->findData(static_cast<int>(m_flexData->getSolverType()));
        const QSignalBlocker b9(m_cmbSolverType);
        m_cmbSolverType->setCurrentIndex(solverIdx != -1 ? solverIdx : 0);

        const QSignalBlocker b10(m_spbFreqLower);
        m_spbFreqLower->setValue(m_flexData->getFreqLower());

        const QSignalBlocker b11(m_spbFreqUpper);
        m_spbFreqUpper->setValue(m_flexData->getFreqUpper());

        m_chkRigidBodyModeFilter->setChecked(m_flexData->getRigidBodyModeFilter());

        // 界面连接参数
        int connIdx = m_cmbConnectionType->findData(static_cast<int>(m_flexData->getConnectionType()));
        const QSignalBlocker b12(m_cmbConnectionType);
        m_cmbConnectionType->setCurrentIndex(connIdx != -1 ? connIdx : 0);

        // 自由度位掩码转字符串
        int dofs = m_flexData->getInterfaceDofs();
        QStringList dofList;
        if (dofs & 0x01) dofList << "X";
        if (dofs & 0x02) dofList << "Y";
        if (dofs & 0x04) dofList << "Z";
        if (dofs & 0x08) dofList << "RX";
        if (dofs & 0x10) dofList << "RY";
        if (dofs & 0x20) dofList << "RZ";
        const QSignalBlocker b13(m_edtInterfaceDofs);
        m_edtInterfaceDofs->setText(dofList.join(","));

        const QSignalBlocker b14(m_spbConnectionRadius);
        m_spbConnectionRadius->setExpression(QString::number(m_flexData->getConnectionRadius(), 'g', 12));

        // 输出控制
        m_chkOutputModeShapes->setChecked(m_flexData->getOutputModeShapes());
        m_chkOutputStressStrain->setChecked(m_flexData->getOutputStressStrain());

        int fmtIdx = m_cmbOutputFormat->findData(static_cast<int>(m_flexData->getOutputFormat()));
        const QSignalBlocker b15(m_cmbOutputFormat);
        m_cmbOutputFormat->setCurrentIndex(fmtIdx != -1 ? fmtIdx : 0);

        // 阻尼参数
        int dampIdx = m_cmbDampingType->findData(static_cast<int>(m_flexData->getDampingType()));
        const QSignalBlocker b16(m_cmbDampingType);
        m_cmbDampingType->setCurrentIndex(dampIdx != -1 ? dampIdx : 0);
        slot_dampingTypeChanged(dampIdx != -1 ? dampIdx : 0);

        const QSignalBlocker b17(m_spbModalDampingRatio);
        m_spbModalDampingRatio->setValue(m_flexData->getModalDampingRatio());

        const QSignalBlocker b18(m_spbRayleighMass);
        m_spbRayleighMass->setValue(m_flexData->getRayleighMass());

        const QSignalBlocker b19(m_spbRayleighStiffness);
        m_spbRayleighStiffness->setValue(m_flexData->getRayleighStiffness());
    }

    void mMotionAutoFlexPanel::refreshBodyList()
    {
        if (!getCVM) return;
        m_cmbTargetBody->clear();
        m_cmbTargetBody->addItem(QStringLiteral("未选择"), -1);
        auto& mgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody);
        for (int id : mgr.getAllIDs()) {
            auto* body = mgr.getData(id);
            if (body) {
                m_cmbTargetBody->addItem(body->getName(), id);
            }
        }
    }

    void mMotionAutoFlexPanel::loadMaterialPropsToSpins()
    {
        //【材料直输】所选材料的 E/ν/ρ → 直输框；缺属性/无选中 → 内置钢默认
        double E = 2.1e5, nu = 0.3, rho = 7.85e-6;
        const int matId = m_cmbMaterial->currentData().toInt();
        if (matId >= 0 && m_cmbMaterial->currentIndex()>=0 && getCVM) {
            auto& matMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMaterialData::mMaterialManager>(Physical_Material);
            if (auto mat = matMgr.getMaterialData(matId)) {
                auto all = mat->getAllProps();
                for (auto itC = all.constBegin(); itC != all.constEnd(); ++itC) {
                    const auto& props = itC.value();
                    if (props.contains(MxFunctions::MatProp_YoungsModulus)) {
                        const QVariant v = props.value(MxFunctions::MatProp_YoungsModulus);
                        if (v.isValid() && v.canConvert<double>()) E = v.toDouble();
                    }
                    if (props.contains(MxFunctions::MatProp_Botson)) {
                        const QVariant v = props.value(MxFunctions::MatProp_Botson);
                        if (v.isValid() && v.canConvert<double>()) nu = v.toDouble();
                    }
                    if (props.contains(MxFunctions::MatProp_Density)) {
                        const QVariant v = props.value(MxFunctions::MatProp_Density);
                        if (v.isValid() && v.canConvert<double>()) rho = v.toDouble();
                    }
                }
            }
        }
        const QSignalBlocker b1(m_spbMatE); m_spbMatE->setText(QString::number(E));
        const QSignalBlocker b2(m_spbMatNu); m_spbMatNu->setText(QString::number(nu));
        const QSignalBlocker b3(m_spbMatRho); m_spbMatRho->setText(QString::number(rho));
    }

    void mMotionAutoFlexPanel::refreshMaterialList()
    {
        if (!getCVM) return;
        m_cmbMaterial->clear();
        //【材料直输】去掉"无"：材料必选（空模型自动播种默认钢），参数可直接改并写回
        auto& matMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMaterialData::mMaterialManager>(Physical_Material);
        //多体形态下"材料"功能页不可达（刚柔耦合一站式闭环），模型尚无任何材料时
        //兜底种子一个默认各向同性材料，避免下拉仅有"无"。构造方式与
        //mMaterialPanel::createMaterial 一致（空属性，参数仍由用户在面板中填写）
        if (matMgr.getAllMatID().empty())
        {
            const int matID = matMgr.createID();
            auto mat = std::make_shared<MechMaterialData::mMaterialBase>(
                matID, MxFunctions::LinearElastic_Isotropic, QString::fromUtf8("默认材料"));
            //【刚柔耦合】默认钢参数（口径与质量补算 calcCalculatePartMass 一致：
            // mm-MPa-kg/mm³：E=2.1e5 MPa、nu=0.3、rho=7.85e-6 kg/mm³），
            // 否则空属性材料会让柔性体生成在材料取值处失败。
            mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_YoungsModulus, 2.1e5);
            mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_Botson, 0.3);
            mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_Density, 7.85e-6);
            MxMotionExt::mxMotionModel(getCVM->getModelData())->addPhysicalFieldP(mat);
            emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateMaterialSig(true, mat->getMaterialId());
        }
        for (int id : matMgr.getAllMatID()) {
            auto mat = matMgr.getMaterialData(id);
            if (mat) {
                m_cmbMaterial->addItem(mat->getMaterialName(), id);
            }
        }
    }

    //【附着节点】拾取控件 → 全局节点 ID 集合
    std::set<int> mMotionAutoFlexPanel::attachNodeIdsFromWidget() const
    {
        std::set<int> ids;
        if (!m_attachPickWidget)
            return ids;
        const PickWidgetData& all = m_attachPickWidget->getAllData();
        for (auto cit = all.pickedData.begin(); cit != all.pickedData.end(); ++cit) {
            if (cit->first != MxFunctions::PickDataType::Node)
                continue;
            for (const auto& r : cit->second)
                if (r.result_id > 0)
                    ids.insert(r.result_id);
        }
        return ids;
    }

    //【附着节点】全局 ID 列表 → 拾取控件回显（同时同步兼容行编辑供旧序列化路径）
    void mMotionAutoFlexPanel::showAttachNodesInWidget(const std::vector<int>& globalIds)
    {
        if (!m_attachPickWidget)
            return;
        PickWidgetData data;
        std::vector<RenderPickResultData> items;
        items.reserve(globalIds.size());
        for (int id : globalIds) {
            RenderPickResultData r;
            r.result_id = id;
            items.push_back(r);
        }
        data.pickedData[MxFunctions::PickDataType::Node] = std::move(items);
        m_attachPickWidget->displayData(data, true);
        if (m_edtAttachPoints) {
            QStringList lst;
            for (int id : globalIds)
                lst << QString::number(id);
            m_edtAttachPoints->setText(lst.join(','));
        }
    }

    //【自动附着·GUI 数据侧】ensureTetraMesh 兜底剖分 + 运动副 origin 容差收组，
    //全局 ID 平铺回显控件并落库（attachPoints）；导出/保存共用
    bool mMotionAutoFlexPanel::autoAttachFromJoints(std::vector<int>& outGlobalIds)
    {
        outGlobalIds.clear();
        if (!getCVM || !m_flexData)
            return false;
        auto modelData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()));
        const int bodyId = m_cmbTargetBody->currentData().toInt();
        if (!modelData || m_cmbTargetBody->currentIndex()<0 || bodyId < 0)
            return false;

        auto& relMgr = MxMotionExt::mxMotionModel(modelData)->getMapRelationManager();
        std::set<int> partIds = relMgr.getMapRelation<std::set<int>>({ Physical_MotionBody, bodyId }, Physical_Part, MxFunctions::MapRelation_None);
        std::vector<double> coords;
        std::vector<int> tets;
        std::map<int, int> g2l;
        auto log = [](const QString&) {};
        const double elemSizeVal = std::max(0.01, MxMotionExt::evalMotionCalcOrDefault(m_spbElementSize, 5.0));
        if (!mMotionFlexBridge::collectBodyTetraMesh(modelData, partIds, elemSizeVal, coords, tets, g2l, log,
                                                     bodyId, m_flexData->getId()))
            return false;

        const auto pts = mMotionFlexBridge::collectJointAttachPointsGui(modelData, bodyId);
        if (pts.empty())
            return false;

        //容差 = 连接半径>0 ? 半径 : 3×平均单元边长；每个副点收最近 16 节点
        double tol = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbConnectionRadius, 0.0));
        if (tol <= 0) {
            double sum = 0; int cnt = 0;
            const int nT = (int)tets.size() / 4;
            for (int t = 0; t < nT && t < 200; ++t) {
                const int n0 = tets[4 * t];
                for (int k = 1; k < 4; ++k) {
                    const int nk = tets[4 * t + k];
                    const double dx = coords[3 * n0] - coords[3 * nk], dy = coords[3 * n0 + 1] - coords[3 * nk + 1], dz = coords[3 * n0 + 2] - coords[3 * nk + 2];
                    sum += std::sqrt(dx * dx + dy * dy + dz * dz);
                    ++cnt;
                }
            }
            tol = cnt > 0 ? 3.0 * sum / cnt : 0.0;
        }
        const int nNodes = (int)coords.size() / 3;
        std::set<int> selectedLocal;
        for (size_t a = 0; a + 2 < pts.size(); a += 3) {
            std::vector<int> group;
            for (int i = 0; i < nNodes; ++i) {
                const double dx = coords[3 * i] - pts[a], dy = coords[3 * i + 1] - pts[a + 1], dz = coords[3 * i + 2] - pts[a + 2];
                if (dx * dx + dy * dy + dz * dz <= tol * tol)
                    group.push_back(i);
            }
            if ((int)group.size() > 16) {
                std::sort(group.begin(), group.end(), [&](int lhs, int rhs) {
                    const double dl = (coords[3 * lhs] - pts[a]) * (coords[3 * lhs] - pts[a]) + (coords[3 * lhs + 1] - pts[a + 1]) * (coords[3 * lhs + 1] - pts[a + 1]) + (coords[3 * lhs + 2] - pts[a + 2]) * (coords[3 * lhs + 2] - pts[a + 2]);
                    const double dr = (coords[3 * rhs] - pts[a]) * (coords[3 * rhs] - pts[a]) + (coords[3 * rhs + 1] - pts[a + 1]) * (coords[3 * rhs + 1] - pts[a + 1]) + (coords[3 * rhs + 2] - pts[a + 2]) * (coords[3 * rhs + 2] - pts[a + 2]);
                    return dl < dr;
                });
                group.resize(16);
            }
            for (int l : group)
                selectedLocal.insert(l);
        }
        if (selectedLocal.empty())
            return false;

        //局部 → 全局（界面上拾取/显示的口径）
        std::map<int, int> l2g;
        for (const auto& kv : g2l)
            l2g[kv.second] = kv.first;
        for (int l : selectedLocal) {
            auto found = l2g.find(l);
            if (found != l2g.end())
                outGlobalIds.push_back(found->second);
        }
        std::sort(outGlobalIds.begin(), outGlobalIds.end());
        showAttachNodesInWidget(outGlobalIds);
        QVector<int> att;
        for (int v : outGlobalIds) att.push_back(v);
        m_flexData->setAttachPoints(att);
        mGlobalSignals::getInstance()->outputMessageSig(
            QString::fromUtf8("[自动柔性体] 自动附着：%1 节点（%2 个副点，容差 %3 mm）——已回显到附着节点列表，可增删")
                .arg((int)outGlobalIds.size()).arg(pts.size() / 3).arg(tol, 0, 'f', 1));
        return true;
    }

    //【MNF 离线缩减】当前条目 → .mx → 自动调结构求解器出 .mnf。
    // 导出取面板实时值（不要求先保存）：目标刚体/材料/模态数/网格参数先同步进数据对象；
    // 附着点手选优先，留空时按运动副作用点自动分组（与求解期自动附着同语义）
    void mMotionAutoFlexPanel::slot_exportMx()
    {
        if (!getCVM)
            return;
        if (!m_flexData)
        {
            slot_save();
            if (!m_flexData)
                return;
        }
        auto modelData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()));
        if (!modelData)
            return;

        //面板实时值 → 数据对象（照 slot_save 的字段写法，最小集）
        const int bodyId = m_cmbTargetBody->currentData().toInt();
        if (m_cmbTargetBody->currentIndex()<0 || bodyId < 0) {
            mGlobalSignals::getInstance()->outputMessageSig(
                QString::fromUtf8("[MNF] 请先选择目标刚体"), true);
            return;
        }
        if (m_mnfProc) {
            mGlobalSignals::getInstance()->outputMessageSig(QStringLiteral("[MNF] 结构求解器正在运行。"), true);
            return;
        }
        const auto log = [](const QString& message) { mGlobalSignals::getInstance()->outputMessageSig(0, message, true); };
        auto& rec = MxMotionExt::mxMotionRecord(modelData);
        MxMotionExt::syncRecordToDocument(modelData, rec);
        const int flexId = m_flexData->getId();
        const auto original = rec.extDoc.entity("autoFlexBodies", flexId);
        auto definition = original;
        const double size = std::max(0.01, MxMotionExt::evalMotionCalcOrDefault(m_spbElementSize, 5.0));
        const double radius = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbConnectionRadius, 0.0));
        const bool remesh = original.value("targetBodyId").toInt(-1) != bodyId
                         || std::abs(size - m_flexData->getElementSize()) > 1e-6;
        const bool picked = property("mxFlexAttachmentSelectionEdited").toBool();
        const auto selection = attachNodeIdsFromWidget();
        definition["targetBodyId"] = bodyId;
        definition["elementSize"] = size;
        definition["connectionRadius"] = radius;
        definition["modeCount"] = m_spbModeCount->value();
        definition["materialId"] = m_cmbMaterial->currentData().toInt();
        definition["material"] = QJsonObject{
            {"youngModulus", MxMotionExt::evalMotionCalcOrDefault(m_spbMatE, 2.1e5)},
            {"poissonRatio", MxMotionExt::evalMotionCalcOrDefault(m_spbMatNu, 0.3)},
            {"density", MxMotionExt::evalMotionCalcOrDefault(m_spbMatRho, 7.85e-6)}};

        auto mesh = definition.value("mesh").toObject();
        const bool hasMesh = !mesh.value("nodes").toArray().isEmpty() || !definition.value("meshFile").toString().isEmpty();
        if (picked) {
            QJsonArray ids;
            for (const auto id : selection) ids.append(id);
            definition["attachPoints"] = ids;
            definition.remove("attachGroups");
            definition.remove("attachPointPositions");
            definition.remove("attachmentMeshChanged");
        }
        if (remesh || !hasMesh) {
            const auto partIds = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
            // 记录旧网格的明确选区，避免把重剖前的编号应用到另一个几何位置。
            const bool explicitNodes = !definition.value("attachPoints").toArray().isEmpty()
                                    || !definition.value("attachGroups").toArray().isEmpty();
            MotionOcc::NativeMotionInput previous;
            QString err;
            if (remesh && explicitNodes &&
                !MxMotionExt::prepareAutoFlexDefinition(modelData, rec.extDoc, definition, previous, err, log)) {
                log(QStringLiteral("[MNF] 无法核对原附着节点：%1").arg(err));
                return;
            }
            std::vector<double> coords;
            std::vector<int> tets;
            std::map<int,int> nodeIndex;
            if (partIds.empty() || !mMotionFlexBridge::ensureTetraMesh(modelData, partIds, size, log, remesh) ||
                !mMotionFlexBridge::collectBodyTetraMesh(modelData, partIds, size, coords, tets, nodeIndex, log)) {
                log(QStringLiteral("[MNF] 未能取得目标体网格。"));
                return;
            }
            QJsonArray nodes, elements, ids;
            std::vector<int> globalIds(coords.size()/3);
            for (const auto& entry : nodeIndex) globalIds.at(entry.second) = entry.first;
            for (size_t i=0;i<globalIds.size();++i) {
                nodes.append(QJsonArray{coords[3*i],coords[3*i+1],coords[3*i+2]});
                ids.append(globalIds[i]);
            }
            for (size_t i=0;i<tets.size();i+=4) elements.append(QJsonArray{tets[i],tets[i+1],tets[i+2],tets[i+3]});
            mesh = QJsonObject{{"nodes",nodes},{"tetrahedra",elements},{"nodeIds",ids}};
            definition["mesh"] = mesh;
            definition.remove("meshFile");
            if (previous.geometry) {
                const auto& old = previous.geometry->flexBodies.front();
                QJsonArray remapped, newIds;
                std::set<int> seenIds;
                for (const auto& group : old.attachGroups) {
                    QJsonArray local;
                    for (int index : group) {
                        int match=-1;
                        for (size_t i=0;i<globalIds.size();++i) {
                            if (std::hypot(old.nodes[3*index]-coords[3*i],old.nodes[3*index+1]-coords[3*i+1],
                                           old.nodes[3*index+2]-coords[3*i+2]) <= 1e-5) {
                                if (match!=-1) {match=-1; break;}
                                match=static_cast<int>(i);
                            }
                        }
                        if (match<0) {
                            log(QStringLiteral("[MNF] 重剖后无法唯一对应原附着节点，请在新网格上重新拾取。"));
                            return;
                        }
                        local.append(match);
                        if (seenIds.insert(globalIds[match]).second) newIds.append(globalIds[match]);
                    }
                    remapped.append(local);
                }
                if (!remapped.isEmpty()) {
                    definition["attachGroups"]=remapped;
                    definition["attachPoints"]=newIds;
                }
            }
        }
        MotionOcc::NativeMotionInput prepared;
        QString prepareError;
        if (!MxMotionExt::prepareAutoFlexDefinition(modelData, rec.extDoc, definition, prepared, prepareError, log)) {
            log(QStringLiteral("[MNF] %1").arg(prepareError));
            return;
        }
        const auto& geometry = prepared.geometry->flexBodies.front();
        mMotionFlexBridge::FlexInput flex;
        flex.nodeCoords = geometry.nodes;
        flex.tetIds = geometry.tetrahedra;
        const auto ids = mesh.value("nodeIds").toArray();
        for (const auto& id : ids) flex.nodeGlobalIds.push_back(id.toInt());
        QStringList attachmentDiagnostics;
        try {
            flex.attachGroups = MotionOcc::resolveFlexAttachmentGroups(geometry, attachmentDiagnostics);
        } catch (const std::exception& e) {
            log(QStringLiteral("[MNF] %1").arg(QString::fromUtf8(e.what())));
            return;
        }
        flex.autoAttachPositions = geometry.attachPositions.empty()
            ? mMotionFlexBridge::collectJointAttachPointsGui(modelData, bodyId) : geometry.attachPositions;
        flex.E=geometry.youngModulus/1000.0;
        flex.nu=geometry.poissonRatio;
        flex.rho=geometry.density/1000.0;
        flex.modeCount=m_spbModeCount->value();

        //文件名 <条目名>.mx（路径非法字符替换），落模型工作目录
        QString name = m_flexData->getName();
        name.replace(QRegularExpression(QString::fromUtf8("[\\\\/:*?\"<>|\\s]")), "_");
        const QString fileName = name.isEmpty()
            ? QString("flex_%1.mx").arg(m_flexData->getId())
            : name + ".mx";
        QString workDir = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir.trimmed();
        if (workDir.isEmpty())
            workDir = QDir::temp().filePath(QStringLiteral("MxMotion_MnfExport"));
        QDir().mkpath(workDir);
        const QString path = QDir(workDir).filePath(fileName);

        QString err;
        if (mMotionFlexMxExport::exportPreparedMxForMnf(flex, path, &err)) {
            m_mnfModelId = getCVM->getModelData() ? getCVM->getModelData()->getModelDataID() : -1;
            m_mnfTargetBodyId = bodyId;
            m_mnfModalDampingRatio = (m_cmbDampingType->currentData().toInt() == static_cast<int>(FlexDampingType::Modal))
                                         ? m_spbModalDampingRatio->value()
                                         : 0.02;
            m_mnfPreferredName = m_flexData->getName().trimmed().isEmpty()
                                     ? QStringLiteral("MNF柔性体")
                                     : (m_flexData->getName().trimmed() + QStringLiteral("_MNF"));
            mGlobalSignals::getInstance()->outputMessageSig(
                QString::fromUtf8("[MNF] mx 已生成：%1（节点 %2 / 单元 %3 / 接口组 %4 / CB %5 阶），启动结构求解器...")
                    .arg(path).arg((int)flex.nodeCoords.size() / 3).arg((int)flex.tetIds.size() / 4)
                    .arg((int)flex.attachGroups.size()).arg(flex.modeCount));
            launchMnfSolver(path, original, definition);
        } else {
            mGlobalSignals::getInstance()->outputMessageSig(
                QString::fromUtf8("[MNF] mx 生成失败：%1").arg(err), true);
        }
    }

    //【MNF 一键】拉起结构求解器（与结构求解任务中心同款调用：
    //mxlibi/MxSim.exe -i <mx> -t <核数> -nosplash）。stdout/stderr 逐段回显信息窗，
    //结束后在 mx 同目录按 <基名>.mnf / <基名>_mx.mnf / 目录最新 .mnf 定位结果并报告
    void mMotionAutoFlexPanel::launchMnfSolver(const QString& mxPath, const QJsonObject& original, const QJsonObject& definition)
    {
        if (m_mnfProc) {
            mGlobalSignals::getInstance()->outputMessageSig(
                QString::fromUtf8("[MNF] 求解器已在运行（mx：%1），完成后才能再次启动").arg(m_mnfMxPath), true);
            return;
        }
        const QString solver = QDir(QCoreApplication::applicationDirPath() + "/mxlibi/MxSim.exe").absoluteFilePath(QString());
        if (!QFile::exists(solver)) {
            mGlobalSignals::getInstance()->outputMessageSig(
                QString::fromUtf8("[MNF] 未找到结构求解器：%1（mx 已生成，可手动求解生成 mnf）").arg(solver), true);
            return;
        }

        m_mnfProc = new QProcess(this);
        m_mnfMxPath = mxPath;
        const QDateTime startedAt = QDateTime::currentDateTime();

        //求解器 stdout 为 UTF-8（msg 带 BOM），GBK 输出兜底——与结构任务中心
        //toUnicodeText 同款先试 UTF-8/非法字符回退 GBK，避免信息窗乱码
        auto decodeSolverText = [](const QByteArray& raw) {
            QTextCodec::ConverterState state;
            QString text = QTextCodec::codecForName("UTF-8")->toUnicode(raw.constData(), raw.size(), &state);
            if (state.invalidChars > 0)
                text = QTextCodec::codecForName("GBK")->toUnicode(raw);
            return text;
        };
        connect(m_mnfProc, &QProcess::readyReadStandardOutput, this, [this, decodeSolverText]() {
            mGlobalSignals::getInstance()->outputMessageSig(
                QString::fromUtf8("[MNF] ") + decodeSolverText(m_mnfProc->readAllStandardOutput()));
        });
        connect(m_mnfProc, &QProcess::readyReadStandardError, this, [this, decodeSolverText]() {
            mGlobalSignals::getInstance()->outputMessageSig(
                QString::fromUtf8("[MNF] ") + decodeSolverText(m_mnfProc->readAllStandardError()));
        });
        connect(m_mnfProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, startedAt, original, definition](int exitCode, QProcess::ExitStatus status) {
                const QString mxPath = m_mnfMxPath;
                m_mnfProc->deleteLater();
                m_mnfProc = nullptr;
                m_mnfMxPath.clear();
                if (exitCode != 0 || status != QProcess::NormalExit) {
                    mGlobalSignals::getInstance()->outputMessageSig(
                        QString::fromUtf8("[MNF] 结构求解器异常退出（exit=%1），mnf 未生成").arg(exitCode), true);
                    return;
                }
                //定位 mnf：优先基名约定，兜底目录内启动后新生成的最新 .mnf
                const QFileInfo fi(mxPath);
                const QString dir = fi.absolutePath();
                const QString base = fi.completeBaseName();
                QString mnf;
                for (const QString& cand : { base + ".mnf", base + "_mx.mnf", base + ".mx.mnf" }) {
                    const QString p = QDir(dir).filePath(cand);
                    if (QFile::exists(p) && QFileInfo(p).lastModified() >= startedAt) {
                        mnf = p;
                        break;
                    }
                }
                if (mnf.isEmpty()) {
                    QDir d(dir);
                    const auto entries = d.entryInfoList({ "*.mnf" }, QDir::Files, QDir::Time);
                    for (const auto& e : entries) {
                        if (e.lastModified() >= startedAt) { mnf = e.absoluteFilePath(); break; }
                    }
                }
                if (!mnf.isEmpty()) {
                    ModelData::mModelData* targetMd = nullptr;
                    if (m_mnfModelId >= 0) {
                        if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(m_mnfModelId))
                            targetMd = vm->getModelData();
                    }
                    if (!targetMd) return;
                    auto& rec = MxMotionExt::mxMotionRecord(targetMd);
                    const int id = definition.value("id").toInt();
                    auto* saved = rec.autoFlexes.getData(id);
                    if (!saved) return;
                    MxMotionExt::syncRecordToDocument(targetMd, rec);
                    if (rec.extDoc.entity("autoFlexBodies", id) != original) {
                        mGlobalSignals::getInstance()->outputMessageSig(QStringLiteral("[MNF] 柔性体参数已更新，已保留本次导出文件：%1").arg(mnf));
                        return;
                    }
                    QString actErr;
                    const int mnfId = MxMotionExt::activateExportedMnfForBody(
                        targetMd, m_mnfTargetBodyId, mnf, m_mnfModalDampingRatio, m_mnfPreferredName, &actErr);
                    if (mnfId >= 0) {
                        auto& rel = MxMotionExt::mxMotionModel(targetMd)->getMapRelationManager();
                        rel.clearMotionRole(Physical_MotionAutoFlex, id, Physical_MotionBody, MapRelation_None);
                        rel.appendMapRelation({Physical_MotionAutoFlex, id}, {Physical_MotionBody, m_mnfTargetBodyId}, MapRelation_None);
                        saved->setEnabled(false);
                        saved->setMaterialId(definition.value("materialId").toInt(-1));
                        const auto material = definition.value("material").toObject();
                        auto& materials = targetMd->getManager<MechMaterialData::mMaterialManager>(Physical_Material);
                        if (auto stored = materials.getMaterialData(saved->getMaterialId())) {
                            stored->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_YoungsModulus, material.value("youngModulus").toDouble());
                            stored->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_Botson, material.value("poissonRatio").toDouble());
                            stored->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_Density, material.value("density").toDouble());
                        }
                        saved->setElementSize(definition.value("elementSize").toDouble());
                        saved->setConnectionRadius(definition.value("connectionRadius").toDouble());
                        saved->setModeCount(definition.value("modeCount").toInt());
                        QVector<int> points;
                        for (const auto& v : definition.value("attachPoints").toArray()) points.append(v.toInt());
                        saved->setAttachPoints(points);
                        auto committed = definition;
                        committed["enabled"] = saved->isEnabled();
                        // 只替换本次导出的柔性体，同项目其余实体保留求解期间的编辑。
                        MxMotionExt::upsertExtendedEntity(targetMd, rec, "autoFlexBodies", committed);
                        if (m_flexData == saved && m_chkEnabled) {
                            const QSignalBlocker blk(m_chkEnabled);
                            m_chkEnabled->setChecked(false);
                        }
                        mMotionFlexBridge::clearFlexBodyPreview();
                        if (getCVM && getCVM->getPreRenderWidget())
                            getCVM->getPreRenderWidget()->updatePaint();
                        mGlobalSignals::getInstance()->outputMessageSig(
                            QString::fromUtf8("[MNF] mnf 生成完成并已自动切换为引用该 MNF 柔性体：%1（原自动柔性体已自动停用）").arg(mnf));
                        MxMotionExt::MotionPanelHub::instance()->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), mnfId);
                    } else {
                        mGlobalSignals::getInstance()->outputMessageSig(
                            QString::fromUtf8("[MNF] mnf 生成完成：%1%2")
                                .arg(mnf, actErr.isEmpty() ? QString() : QStringLiteral("（自动挂载提示：%1）").arg(actErr)),
                            !actErr.isEmpty());
                    }
                } else {
                    mGlobalSignals::getInstance()->outputMessageSig(
                        QString::fromUtf8("[MNF] 求解器正常退出，但在 %1 未找到新生成的 .mnf（检查求解器输出日志）").arg(dir), true);
                }
            });
        connect(m_mnfProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                mGlobalSignals::getInstance()->outputMessageSig(
                    QString::fromUtf8("[MNF] 结构求解器启动失败"), true);
                m_mnfProc->deleteLater();
                m_mnfProc = nullptr;
                m_mnfMxPath.clear();
            }
        });

        m_mnfProc->setWorkingDirectory(QFileInfo(mxPath).absolutePath());
        const int cores = qBound(1, QThread::idealThreadCount(), 8);
        m_mnfProc->start(solver, { "-i", QDir::toNativeSeparators(mxPath),
                                   "-t", QString::number(cores), "-nosplash" });
        mGlobalSignals::getInstance()->outputMessageSig(
            QString::fromUtf8("[MNF] 结构求解器已启动（%1 核）：%2").arg(cores).arg(mxPath));
    }

    void mMotionAutoFlexPanel::slot_save()
    {
        if (!getCVM) return;

        if (m_attachPickWidget && m_attachPickWidget->isPickActive())
            m_attachPickWidget->setPickActive(false);
        exitAttachNodePickMode(false);

        bool isNew = (m_flexData == nullptr);
        int id;
        QString name;

        if (isNew) {
            id = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionAutoFlexManager>(Physical_MotionAutoFlex).createID();
            name = QString("自动柔性体_%1").arg(id);
            int suffix = 1;
            while (MxMotionExt::mxMotionModel(getCVM->getModelData())->isExistName(Physical_MotionAutoFlex, name)) {
                name = QString("自动柔性体_%1_%2").arg(id).arg(suffix++);
            }
            m_flexData = new mMotionAutoFlex(id, name);
            MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionAutoFlexManager>(Physical_MotionAutoFlex).addData(m_flexData);
        }
        else {
            id = m_flexData->getId();
            name = m_flexData->getName();
        }

        const double curElemSize = std::max(0.01, MxMotionExt::evalMotionCalcOrDefault(m_spbElementSize, 5.0));
        const double curFreqCutoff = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbFreqCutoff, 0.0));
        const double curConnRad = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbConnectionRadius, 0.0));
        const double prevElemSize = isNew ? -1.0 : m_flexData->getElementSize();
        const bool sizeChanged = (!isNew && std::abs(curElemSize - prevElemSize) > 1e-6);
        auto* rawModel = getCVM->getModelData();
        bool hasEmbeddedMesh = false;
        if (rawModel && !isNew) {
            auto& rec = MxMotionExt::mxMotionRecord(rawModel);
            const QJsonObject curObj = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), id);
            const QJsonObject meshObj = curObj.value(QStringLiteral("mesh")).toObject();
            hasEmbeddedMesh = !curObj.value(QStringLiteral("meshFile")).toString().isEmpty()
                || (!meshObj.value(QStringLiteral("nodes")).toArray().isEmpty()
                    && !meshObj.value(QStringLiteral("tetrahedra")).toArray().isEmpty());
            const bool editsAttachments = property("mxFlexAttachmentSelectionEdited").toBool();
            if (hasEmbeddedMesh && sizeChanged) {
                const int bodyId = m_cmbTargetBody->currentData().toInt();
                const auto parts = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
                if (!mMotionFlexBridge::ensureTetraMesh(rawModel, parts, curElemSize,
                    [](const QString& message){ mGlobalSignals::getInstance()->outputMessageSig(0, message, true); }, true))
                    return;
            }
            if ((hasEmbeddedMesh && sizeChanged) || editsAttachments) {
                QJsonObject mdObj = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
                QJsonArray arr = mdObj.value(QStringLiteral("autoFlexBodies")).toArray();
                for (int i = 0; i < arr.size(); ++i) {
                    QJsonObject row = arr[i].toObject();
                    if (row.value(QStringLiteral("id")).toInt(-1) == id) {
                        if (sizeChanged) {
                            row.remove(QStringLiteral("mesh"));
                            row.remove(QStringLiteral("meshFile"));
                        }
                        row.remove(QStringLiteral("attachGroups"));
                        row.remove(QStringLiteral("attachPointPositions"));
                        row.remove(QStringLiteral("attachmentMeshChanged"));
                        arr[i] = row;
                    }
                }
                mdObj.insert(QStringLiteral("autoFlexBodies"), arr);
                rec.extDoc.root.insert(QStringLiteral("motionData"), mdObj);
                hasEmbeddedMesh = hasEmbeddedMesh && !sizeChanged;
            }
        }

        // 基础信息
        const int savedBodyId = m_cmbTargetBody->currentData().toInt();
        mMotionRefMap::set(Physical_MotionAutoFlex, m_flexData->getId(), Physical_MotionBody, MapRelation_None, savedBodyId);
        m_flexData->setMaterialId(m_cmbMaterial->currentData().toInt());
        //【材料直输】E/ν/ρ 写回所选材料对象（材料自带持久化；桥接按材料属性取值）
        {
            const int matId = m_flexData->getMaterialId();
            if (matId >= 0 && getCVM) {
                auto& matMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMaterialData::mMaterialManager>(Physical_Material);
                if (auto mat = matMgr.getMaterialData(matId)) {
                    mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_YoungsModulus, MxMotionExt::evalMotionCalcOrDefault(m_spbMatE, 2.1e5));
                    mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_Botson, MxMotionExt::evalMotionCalcOrDefault(m_spbMatNu, 0.3));
                    mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_Density, MxMotionExt::evalMotionCalcOrDefault(m_spbMatRho, 7.85e-6));
                }
            }
        }

        // “点谁就用谁”：若此前因导出/绑定 MNF 被自动停用，用户回到自动柔性体面板直接点击“确定”且未主动取消勾选“启用”，则自动恢复启用
        if (!m_chkEnabled->isChecked() && !m_userToggledEnabled) {
            const QSignalBlocker blk(m_chkEnabled);
            m_chkEnabled->setChecked(true);
        }
        m_flexData->setEnabled(m_chkEnabled->isChecked());
        m_userToggledEnabled = false;

        // 网格参数
        m_flexData->setElementSize(curElemSize);
        m_flexData->setMeshType(static_cast<FlexMeshType>(m_cmbMeshType->currentData().toInt()));
        m_flexData->setMinElementSize(m_spbMinElementSize->value());
        m_flexData->setCurvatureRefinement(m_chkCurvatureRefinement->isChecked());

        // 模态分析参数
        m_flexData->setModeCount(m_spbModeCount->value());
        m_flexData->setFreqCutoff(curFreqCutoff);
        m_flexData->setSolverType(static_cast<FlexSolverType>(m_cmbSolverType->currentData().toInt()));
        m_flexData->setFreqLower(m_spbFreqLower->value());
        m_flexData->setFreqUpper(m_spbFreqUpper->value());
        m_flexData->setRigidBodyModeFilter(m_chkRigidBodyModeFilter->isChecked());

        // 界面连接参数
        m_flexData->setConnectionType(static_cast<FlexConnectionType>(m_cmbConnectionType->currentData().toInt()));

        // 自由度字符串转位掩码
        QString dofStr = m_edtInterfaceDofs->text().trimmed().toUpper();
        int dofs = 0;
        if (dofStr.contains("X")) dofs |= 0x01;
        if (dofStr.contains("Y")) dofs |= 0x02;
        if (dofStr.contains("Z")) dofs |= 0x04;
        if (dofStr.contains("RX")) dofs |= 0x08;
        if (dofStr.contains("RY")) dofs |= 0x10;
        if (dofStr.contains("RZ")) dofs |= 0x20;
        m_flexData->setInterfaceDofs(dofs);
        m_flexData->setConnectionRadius(curConnRad);

        // 输出控制
        m_flexData->setOutputModeShapes(m_chkOutputModeShapes->isChecked());
        m_flexData->setOutputStressStrain(m_chkOutputStressStrain->isChecked());
        m_flexData->setOutputFormat(static_cast<FlexOutputFormat>(m_cmbOutputFormat->currentData().toInt()));

        // 阻尼参数
        m_flexData->setDampingType(static_cast<FlexDampingType>(m_cmbDampingType->currentData().toInt()));
        m_flexData->setModalDampingRatio(m_spbModalDampingRatio->value());
        m_flexData->setRayleighMass(m_spbRayleighMass->value());
        m_flexData->setRayleighStiffness(m_spbRayleighStiffness->value());

        // 网格剖分与附着节点同步：
        // - 若并非未改尺寸的 JSON 内嵌体网格，先按目标单元尺寸完成体网格剖分（改尺寸时强制重剖），再自动收附着节点；
        // - 若保留了 JSON 内嵌体网格且用户未改单元尺寸，则不触发 MXMesh 以免全局节点 ID 与内嵌网格不一致
        bool previewReady = hasEmbeddedMesh;
        if (!hasEmbeddedMesh) {
            std::set<int> savedPartIds = mMotionRefMap::getSet(Physical_MotionBody, savedBodyId, Physical_Part);
            const bool meshed = mMotionFlexBridge::ensureTetraMesh(
                rawModel, savedPartIds, m_flexData->getElementSize(),
                [](const QString& m) {
                    mGlobalSignals::getInstance()->outputMessageSig(0, m, true);
                },
                /*forceRemesh=*/false);
            previewReady = meshed;

            const bool userEditedAttach = property("mxFlexAttachmentSelectionEdited").toBool();
            std::set<int> ids = (sizeChanged && !userEditedAttach) ? std::set<int>{} : attachNodeIdsFromWidget();
            if (ids.empty()) {
                std::vector<int> autoIds;
                autoAttachFromJoints(autoIds);
                for (int v : autoIds)
                    ids.insert(v);
            }
            QVector<int> pts;
            for (int v : ids)
                pts.push_back(v);
            m_flexData->setAttachPoints(pts);
        } else if (property("mxFlexAttachmentSelectionEdited").toBool()) {
            const std::set<int> ids = attachNodeIdsFromWidget();
            QVector<int> pts;
            for (int v : ids)
                pts.push_back(v);
            m_flexData->setAttachPoints(pts);
        }

        setProperty("mxFlexAttachmentSelectionEdited", false);
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(isNew, id);
        if (isNew && rawModel) {
            const QString pendingMode = property("mxPendingInterfaceMode").toString();
            if (!pendingMode.isEmpty()) {
                auto& rec = MxMotionExt::mxMotionRecord(rawModel);
                QJsonObject mdObj = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
                QJsonArray arr = mdObj.value(QStringLiteral("autoFlexBodies")).toArray();
                bool updated = false;
                for (int i = 0; i < arr.size(); ++i) {
                    QJsonObject row = arr[i].toObject();
                    if (row.value(QStringLiteral("id")).toInt(-1) == id) {
                        row.insert(QStringLiteral("interfaceMode"), pendingMode);
                        arr[i] = row;
                        updated = true;
                        break;
                    }
                }
                if (!updated) {
                    arr.append(QJsonObject{
                        {QStringLiteral("id"), id},
                        {QStringLiteral("targetBodyId"), savedBodyId},
                        {QStringLiteral("interfaceMode"), pendingMode}
                    });
                }
                mdObj.insert(QStringLiteral("autoFlexBodies"), arr);
                rec.extDoc.root.insert(QStringLiteral("motionData"), mdObj);
            }
        }
        const QString pendingMode = isNew ? property("mxPendingInterfaceMode").toString() : QString();
        if (m_flexData->isEnabled() && rawModel && savedBodyId >= 0) {
            MxMotionExt::enforceBodyFlexMutualExclusion(
                rawModel, MxMotionExt::mxMotionRecord(rawModel), savedBodyId, /*useImportedMnf=*/false, id);
        }
        MxMotionExt::appendMotionEngineExtensions(this, QStringLiteral("autoFlexBodies"), id);
        if (isNew && !pendingMode.isEmpty()) {
            if (auto* modeCombo = findChild<QComboBox*>(QStringLiteral("mxAutoFlexInterfaceModeCombo"))) {
                const int idx = modeCombo->findData(pendingMode);
                if (idx >= 0 && modeCombo->currentIndex() != idx)
                    modeCombo->setCurrentIndex(idx);
            }
        }
        if (previewReady && savedBodyId >= 0) {
            mMotionFlexBridge::previewFlexBodyMesh(rawModel, savedBodyId, QStringLiteral("__flex_preview__"));
        }
        updateTargetBodyHighlight(savedBodyId);
        if (getCVM && getCVM->getPreRenderWidget())
            getCVM->getPreRenderWidget()->updatePaint();

    }

    void mMotionAutoFlexPanel::slot_cancel()
    {
        uneditMotionAutoFlexPanel();
        if (auto* host = MechCommon::panelHostRef())
            host->unEditInfoWindow();
    }

    void mMotionAutoFlexPanel::connectSig()
    {
        disconnectSig();
        // 拾取功能暂留接口，当前无需渲染连接
    }

    void mMotionAutoFlexPanel::disconnectSig()
    {
        if (conn_geo) disconnect(conn_geo);
    }

    void mMotionAutoFlexPanel::slot_finishedPick()
    {
        // 拾取功能预留
    }

    void mMotionAutoFlexPanel::slot_subWindowActivated(QMdiSubWindow* subWindow)
    {
    }

    //阻尼参数折叠区：阻尼类型行常驻；模态/瑞利参数行建好即 setParent(nullptr)
    //（不挂布局），由 slot_dampingTypeChanged 按类型动态 addRow 挂回。
    //瑞利 α（质量）/β（刚度）各占一行，不再挤同一行
    void mMotionAutoFlexPanel::setupDampingUI()
    {
        m_foldDamping = new FoldSection(QString::fromUtf8("阻尼参数"), this);
        m_mainLayout->addWidget(m_foldDamping);

        m_cmbDampingType = new QComboBox();
        m_cmbDampingType->addItem(QString::fromUtf8("无阻尼"), static_cast<int>(FlexDampingType::None));
        m_cmbDampingType->addItem(QString::fromUtf8("模态阻尼"), static_cast<int>(FlexDampingType::Modal));
        m_cmbDampingType->addItem(QString::fromUtf8("瑞利阻尼"), static_cast<int>(FlexDampingType::Rayleigh));
        m_foldDamping->addRow(new PanelLabel(QString::fromUtf8("阻尼类型:")), m_cmbDampingType);

        // 模态阻尼比（一行）
        m_lblModalDampingRatio = new PanelLabel(QString::fromUtf8("阻尼比:"));
        m_spbModalDampingRatio = new QDoubleSpinBox();
        m_spbModalDampingRatio->setRange(0.0, 1.0);
        m_spbModalDampingRatio->setDecimals(4);
        m_spbModalDampingRatio->setValue(0.02);
        m_spbModalDampingRatio->setButtonSymbols(QAbstractSpinBox::NoButtons);

        // 瑞利阻尼两行（默认=曲柄摇杆柔性连杆验证值：α=10/β=2e-4，16.5Hz 低阶模态 ~6% 阻尼比）
        m_lblRayleighMass = new PanelLabel(QString::fromUtf8("α (质量):"));
        m_spbRayleighMass = new QDoubleSpinBox();
        m_spbRayleighMass->setRange(0.0, 1e6);
        m_spbRayleighMass->setDecimals(4);
        m_spbRayleighMass->setValue(10.0);
        m_spbRayleighMass->setToolTip(QString::fromUtf8("质量比例阻尼 α：补低频（ζ=α/2ω）。机构耦合的低阶模态需要 ~5% 量级阻尼压制能量注入"));
        m_spbRayleighMass->setButtonSymbols(QAbstractSpinBox::NoButtons);

        m_lblRayleighStiff = new PanelLabel(QString::fromUtf8("β (刚度):"));
        m_spbRayleighStiffness = new QDoubleSpinBox();
        m_spbRayleighStiffness->setRange(0.0, 1e6);
        m_spbRayleighStiffness->setDecimals(6);
        m_spbRayleighStiffness->setValue(2.0e-4);
        m_spbRayleighStiffness->setToolTip(QString::fromUtf8("刚度比例阻尼 β：阻高频（ζ=βω/2）。默认 2e-4"));
        m_spbRayleighStiffness->setButtonSymbols(QAbstractSpinBox::NoButtons);

        //与运动副面板同款：建好即脱离父对象，挂载交给类型切换槽
        m_lblModalDampingRatio->setParent(nullptr);
        m_spbModalDampingRatio->setParent(nullptr);
        m_lblRayleighMass->setParent(nullptr);
        m_spbRayleighMass->setParent(nullptr);
        m_lblRayleighStiff->setParent(nullptr);
        m_spbRayleighStiffness->setParent(nullptr);
    }

    //阻尼类型切换：参数行整行动态摘挂（运动副面板 ensurePairInLayout 同款：
    //addRow 挂回 / setParent(nullptr) 摘下，QFormLayout 隐藏行仍占位故不用 setVisible）
    void mMotionAutoFlexPanel::slot_dampingTypeChanged(int index)
    {
        Q_UNUSED(index);
        auto ensurePairInLayout = [](QLabel* label, QWidget* field, bool shouldShow, FoldSection* section) {
            if (shouldShow) {
                if (label->parent() == nullptr || field->parent() == nullptr) {
                    section->addRow(label, field);
                }
            }
            else {
                if (label->parent() != nullptr) {
                    label->setParent(nullptr);
                }
                if (field->parent() != nullptr) {
                    field->setParent(nullptr);
                }
            }
            };

        const int type = m_cmbDampingType->currentData().toInt();
        const bool isModal = (type == static_cast<int>(FlexDampingType::Modal));
        const bool isRayleigh = (type == static_cast<int>(FlexDampingType::Rayleigh));
        ensurePairInLayout(m_lblModalDampingRatio, m_spbModalDampingRatio, isModal, m_foldDamping);
        //瑞利两行：α（质量）/β（刚度）
        ensurePairInLayout(m_lblRayleighMass, m_spbRayleighMass, isRayleigh, m_foldDamping);
        ensurePairInLayout(m_lblRayleighStiff, m_spbRayleighStiffness, isRayleigh, m_foldDamping);
    }

    void mMotionAutoFlexPanel::updateTargetBodyHighlight(int bodyId)
    {
        if (!getCVM || !getCVM->getPreRenderWidget() || m_inAttachNodePickMode)
            return;
        auto* w = getCVM->getPreRenderWidget();
        const auto prevSel = MechPreData::getPreWidgetSelectPartID(w);
        if (!prevSel.empty())
            MechPreData::reducePreWidgetSelectPartID(w, prevSel);

        if (bodyId >= 0)
        {
            std::set<int> pSet = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
            if (pSet.empty() && getCVM->getModelData())
            {
                const auto& rec = MxMotionExt::mxMotionRecord(getCVM->getModelData());
                for (int pid : rec.extDoc.bodyPartBindings.value(bodyId))
                    if (pid > 0) pSet.insert(pid);
            }
            if (!pSet.empty())
            {
                MechPreData::addPreWidgetSelectPartID(w, std::vector<int>(pSet.begin(), pSet.end()));
            }
        }
        MechPreData::UpdatePreWidgetHighlight(w);
        w->updatePaint();
    }

    void mMotionAutoFlexPanel::clearTargetBodyHighlight()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* w = getCVM->getPreRenderWidget();
        const auto prevSel = MechPreData::getPreWidgetSelectPartID(w);
        if (!prevSel.empty())
        {
            MechPreData::reducePreWidgetSelectPartID(w, prevSel);
            MechPreData::UpdatePreWidgetHighlight(w);
            w->updatePaint();
        }
    }

    void mMotionAutoFlexPanel::enterAttachNodePickMode()
    {
        if (!getCVM || !getCVM->getModelData() || !getCVM->getPreRenderWidget())
            return;
        const int bodyId = m_cmbTargetBody ? m_cmbTargetBody->currentData().toInt() : -1;
        if (!m_cmbTargetBody || m_cmbTargetBody->currentIndex() < 0 || bodyId < 0)
        {
            mGlobalSignals::getInstance()->outputMessageSig(
                QStringLiteral("[自动柔性体] 请先选择目标刚体后再拾取附着节点"), true);
            if (m_attachPickWidget)
            {
                QTimer::singleShot(0, this, [this] {
                    if (m_attachPickWidget && m_attachPickWidget->isPickActive())
                        m_attachPickWidget->setPickActive(false);
                });
            }
            return;
        }

        auto* md = getCVM->getModelData();
        auto* meshData = md->getMeshData();
        if (!meshData)
            return;

        std::set<int> partIds = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
        if (partIds.empty())
        {
            const auto& rec = MxMotionExt::mxMotionRecord(md);
            for (int pid : rec.extDoc.bodyPartBindings.value(bodyId))
                if (pid > 0) partIds.insert(pid);
        }
        if (partIds.empty())
        {
            mGlobalSignals::getInstance()->outputMessageSig(
                QStringLiteral("[自动柔性体] 目标刚体未绑定几何或网格部件，无法拾取附着节点"), true);
            if (m_attachPickWidget)
            {
                QTimer::singleShot(0, this, [this] {
                    if (m_attachPickWidget && m_attachPickWidget->isPickActive())
                        m_attachPickWidget->setPickActive(false);
                });
            }
            return;
        }

        std::set<int> newlyMeshedOrHiddenParts;
        for (int pid : partIds)
        {
            const QString pName = meshData->getPartNameByPartId(pid);
            const bool hasExistingMesh = !pName.isEmpty() && !meshData->getAllMeshIDsInPart(pName).empty();
            if (!hasExistingMesh || meshData->getMeshPartMask(pid))
                newlyMeshedOrHiddenParts.insert(pid);
        }

        const double elemSize = std::max(0.01, MxMotionExt::evalMotionCalcOrDefault(m_spbElementSize, 5.0));
        mMotionFlexBridge::ensureTetraMesh(
            md, partIds, elemSize,
            [](const QString& m) { mGlobalSignals::getInstance()->outputMessageSig(0, m, true); },
            /*forceRemesh=*/false);

        mMotionFlexBridge::clearFlexBodyPreview();
        clearTargetBodyHighlight();

        m_tempHiddenGeoParts.clear();
        m_tempShownMeshParts.clear();
        for (int pid : partIds)
        {
            if (!meshData->getGeoPartMask(pid))
            {
                meshData->setGeoPartMask(pid, true);
                m_tempHiddenGeoParts.insert(pid);
            }
            if (newlyMeshedOrHiddenParts.count(pid) || meshData->getMeshPartMask(pid))
            {
                meshData->setMeshPartMask(pid, false);
                m_tempShownMeshParts.insert(pid);
            }
        }
        if (!m_tempHiddenGeoParts.empty())
            getCVM->updateAllGeoModelOperate(mxr::HideOnePart, m_tempHiddenGeoParts);
        if (!m_tempShownMeshParts.empty())
            getCVM->updateAllMeshModelOperate(mxr::ShowOnePart);

        m_inAttachNodePickMode = true;
        emit MechCommon::mMechGlobalSignals::getInstance()->activePickSig(5);
        const auto curNodes = attachNodeIdsFromWidget();
        if (!curNodes.empty())
            showAttachNodesInWidget(std::vector<int>(curNodes.begin(), curNodes.end()));
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionAutoFlexPanel::exitAttachNodePickMode(bool restorePreview)
    {
        if (!m_inAttachNodePickMode && m_tempHiddenGeoParts.empty() && m_tempShownMeshParts.empty())
            return;
        m_inAttachNodePickMode = false;

        if (getCVM && getCVM->getModelData() && getCVM->getModelData()->getMeshData())
        {
            auto* meshData = getCVM->getModelData()->getMeshData();
            for (int pid : m_tempShownMeshParts)
                meshData->setMeshPartMask(pid, true);
            if (!m_tempShownMeshParts.empty())
                getCVM->updateAllMeshModelOperate(mxr::HideOnePart);

            for (int pid : m_tempHiddenGeoParts)
                meshData->setGeoPartMask(pid, false);
            if (!m_tempHiddenGeoParts.empty())
                getCVM->updateAllGeoModelOperate(mxr::ShowOnePart, m_tempHiddenGeoParts);
        }
        m_tempHiddenGeoParts.clear();
        m_tempShownMeshParts.clear();

        if (restorePreview && getCVM && getCVM->getModelData())
        {
            const int bodyId = m_cmbTargetBody ? m_cmbTargetBody->currentData().toInt() : -1;
            if (bodyId >= 0)
            {
                if (!mMotionFlexBridge::previewFlexBodyMesh(getCVM->getModelData(), bodyId, QStringLiteral("__flex_preview__")))
                    mMotionFlexBridge::clearFlexBodyPreview();
            }
            updateTargetBodyHighlight(bodyId);
            if (getCVM->getPreRenderWidget())
                getCVM->getPreRenderWidget()->updatePaint();
        }
    }

}
