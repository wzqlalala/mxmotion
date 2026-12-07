#include "../../Engine/NativeReducedAutoFlex.h"
#include "mMotionAutoFlexPanel.h"
#include "MotionExtendedPanels.h"
#include "BaseMotionPrepare.h"
#include "NativeMnfPreview.h"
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
#include "mFramelessDialog.h"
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
#include <QApplication>
#include <QHBoxLayout>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QProcess>
#include <QThread>
#include <QDateTime>
#include <QCoreApplication>
#include <QTextCodec>
#include <QTimer>
#include <algorithm>
#include <atomic>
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
        MxMotionExt::makeComboCompactShrinkable(m_cmbTargetBody, 4);
        foldBasic->addRow(new PanelLabel("目标刚体:"), m_cmbTargetBody);

        m_cmbMaterial = new QComboBox(this);
        m_cmbMaterial->setVisible(false);

        //【附着节点·拾取控件】同边界/集合面板的 mGeneralPickUp 通用控件：
        //节点 ID 列表可见、可增删；留空时自动按关联运动副铰点与影响半径收组
        m_attachPickWidget = mGeneralPickUp::createPickWidget(CBBlue);
        m_attachPickWidget->setPickWidgetVisible(true);
        m_attachPickWidget->setDefultTip(QStringLiteral("请选择"), QStringLiteral("附着节点"));
        if (m_attachPickWidget->widget())
            m_attachPickWidget->widget()->setToolTip(QStringLiteral("拾取有限元网格附着节点；留空时自动按关联运动副铰点与影响半径收组"));
        m_attachPickWidget->setPickFilter({ (int)MxFunctions::PickDataType::Node });
        m_attachPickWidget->setAllowedTypes(&MechCommon::pickOnlyNode);

        auto* attachRowWrap = new QWidget(foldBasic);
        auto* attachRowLay = new QHBoxLayout(attachRowWrap);
        attachRowLay->setContentsMargins(0, 0, 0, 0);
        attachRowLay->setSpacing(4);
        attachRowLay->addWidget(m_attachPickWidget->widget(), 1);
        m_btnClearAttach = new QToolButton(attachRowWrap);
        m_btnClearAttach->setText(QStringLiteral("清空"));
        m_btnClearAttach->setToolTip(QStringLiteral("清空手选附着节点，恢复按关联运动副铰点自动收组"));
        m_btnClearAttach->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        m_btnClearAttach->setVisible(false);
        attachRowLay->addWidget(m_btnClearAttach);

        connect(m_btnClearAttach, &QToolButton::clicked, this, [this] {
            if (m_attachPickWidget) {
                m_attachPickWidget->clearAllHighlight();
            }
            showAttachNodesInWidget({});
            setProperty("mxFlexAttachmentSelectionEdited", true);
        });
        connect(m_attachPickWidget, &mPickWidgetController::dataChanged, this, [this] {
            setProperty("mxFlexAttachmentSelectionEdited", true);
            if (m_btnClearAttach)
                m_btnClearAttach->setVisible(!attachNodeIdsFromWidget().empty());
        });
        connect(m_attachPickWidget, &mPickWidgetController::pickActiveChanged, this, [this](bool isActive) {
            if (isActive)
                enterAttachNodePickMode();
            else
                exitAttachNodePickMode(isEditing());
        });
        foldBasic->addRow(new PanelLabel("附着节点:"), attachRowWrap);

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
        m_spbElementSize->setToolTip(QString::fromUtf8("四面体网格目标单元尺寸（mm，默认随所选运动体几何自动计算，支持表达式）"));
        auto* elemSizeWrap = new QWidget(foldMesh);
        auto* elemSizeLay = new QHBoxLayout(elemSizeWrap);
        elemSizeLay->setContentsMargins(0, 0, 0, 0);
        elemSizeLay->setSpacing(4);
        elemSizeLay->addWidget(m_spbElementSize, 1);
        m_btnResetElemSize = new QToolButton(elemSizeWrap);
        m_btnResetElemSize->setIcon(QIcon(":/mMainWidgets/Icon/post/reset.png"));
        m_btnResetElemSize->setToolTip(QStringLiteral("恢复所选运动体的自适应推荐网格尺寸"));
        m_btnResetElemSize->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        elemSizeLay->addWidget(m_btnResetElemSize);
        connect(m_spbElementSize, &QLineEdit::textEdited, this, [this](const QString& txt) {
            if (!m_updatingElementSizeProgrammatically && !txt.trimmed().isEmpty())
                m_userEditedElementSize = true;
        });
        connect(m_btnResetElemSize, &QToolButton::clicked, this, [this] {
            m_userEditedElementSize = false;
            applyRecommendedElementSizeForBody(m_cmbTargetBody ? m_cmbTargetBody->currentData().toInt() : -1);
        });
        foldMesh->addRow(new PanelLabel("单元尺寸:"), elemSizeWrap);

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
        m_spbConnectionRadius->setToolTip(QString::fromUtf8("0=自动：自动搜寻各运动副作用点最近的网格节点簇；手动输入大于 0 的值时严格按给定半径搜寻"));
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
        m_cmbOutputFormat->addItem("MNF", static_cast<int>(FlexOutputFormat::MNFF));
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
        //【刚柔耦合】目标刚体切换：自适应计算推荐体网格尺寸、联动包围盒高亮，并预览其体网格表面
        connect(m_cmbTargetBody, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            const int bodyId = m_cmbTargetBody->currentData().toInt();
            const int origBodyId = m_flexData
                ? mMotionRefMap::get(Physical_MotionAutoFlex, m_flexData->getId(), Physical_MotionBody)
                : -1;
            if (!m_userEditedElementSize || (m_flexData != nullptr && bodyId != origBodyId)) {
                m_userEditedElementSize = false;
                applyRecommendedElementSizeForBody(bodyId);
            }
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
        mxBtn->setObjectName(QStringLiteral("mxAutoFlexExportMnfBtn"));
        mxBtn->setToolTip(QString::fromUtf8("导出 .mx 并调用结构求解器生成 .mnf，生成后自动切换为引用该 MNF 柔性体（原自动柔性体自动停用）"));
        m_btnExportMx = mxBtn;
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

    void mMotionAutoFlexPanel::newMotionAutoFlexPanel(int preferredBodyId)
    {
        setEditing(true);
        m_userToggledEnabled = false;
        m_suppressAutoReenableOnSave = false;
        m_newModeTempMeshedParts.clear();
        setProperty("mxFlexAttachmentSelectionEdited", false);
        setProperty("mxPendingInterfaceMode", QStringLiteral("Independent"));
        setProperty("mxPendingModalAnalysisMode", QStringLiteral("NormalModes"));
        setProperty("mxLastSaveOk", false);
        setProperty("mxSavedAutoFlexId", -1);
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

        int targetIdx = 0;
        if (preferredBodyId >= 0) {
            const int foundIdx = m_cmbTargetBody->findData(preferredBodyId);
            if (foundIdx >= 0)
                targetIdx = foundIdx;
        }
        if (targetIdx == 0 && m_cmbTargetBody->count() > 1) {
            targetIdx = 1;
            if (getCVM && getCVM->getModelData()) {
                auto& rec = MxMotionExt::mxMotionRecord(getCVM->getModelData());
                MxMotionExt::syncRecordToDocument(getCVM->getModelData(), rec);
                QSet<int> occupiedBodies;
                for (int fid : rec.autoFlexes.getAllIDs()) {
                    if (auto* af = rec.autoFlexes.getData(fid); af && af->isEnabled())
                        occupiedBodies.insert(mMotionRefMap::get(Physical_MotionAutoFlex, fid, Physical_MotionBody));
                }
                for (const auto& v : rec.extDoc.collection(QStringLiteral("importedMnfBodies"))) {
                    const auto o = v.toObject();
                    if (o.value(QStringLiteral("enabled")).toBool(true))
                        occupiedBodies.insert(o.value(QStringLiteral("targetBodyId")).toInt(-1));
                }
                for (int i = 1; i < m_cmbTargetBody->count(); ++i) {
                    if (!occupiedBodies.contains(m_cmbTargetBody->itemData(i).toInt())) {
                        targetIdx = i;
                        break;
                    }
                }
            }
        }
        {
            const QSignalBlocker b1(m_cmbTargetBody);
            m_cmbTargetBody->setCurrentIndex(targetIdx);
        }
        {
            const QSignalBlocker b2(m_cmbMaterial); m_cmbMaterial->setCurrentIndex(0);
        }
        loadMaterialPropsToSpins();   //【材料直输】新建默认带出默认钢参数
        m_chkEnabled->setChecked(true);

        // 网格参数：按所选运动体几何自适应计算推荐体网格尺寸并直接回显
        m_userEditedElementSize = false;
        applyRecommendedElementSizeForBody(m_cmbTargetBody->currentData().toInt());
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

    void mMotionAutoFlexPanel::applyRecommendedElementSizeForBody(int bodyId)
    {
        if (!m_spbElementSize)
            return;
        double recSize = 5.0;
        if (bodyId >= 0 && getCVM && getCVM->getModelData())
            recSize = mMotionFlexBridge::recommendBodyElementSize(getCVM->getModelData(), bodyId);
        m_updatingElementSizeProgrammatically = true;
        const QSignalBlocker blk(m_spbElementSize);
        m_spbElementSize->setExpression(QString::number(recSize, 'g', 8));
        m_updatingElementSizeProgrammatically = false;
    }

    void mMotionAutoFlexPanel::editMotionAutoFlexPanel(int id)
    {
        setEditing(true);
        m_userToggledEnabled = false;
        m_suppressAutoReenableOnSave = false;
        m_userEditedElementSize = true;
        m_newModeTempMeshedParts.clear();
        setProperty("mxFlexAttachmentSelectionEdited", false);
        setProperty("mxLastSaveOk", false);
        setProperty("mxSavedAutoFlexId", id);
        if (!getCVM) return;
        if (m_attachPickWidget)
        {
            m_attachPickWidget->setPickActive(false);
            m_attachPickWidget->clearAllHighlight();
        }
        exitAttachNodePickMode(false);
        m_flexData = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionAutoFlexManager>(Physical_MotionAutoFlex).getData(id);
        if (!m_flexData) return;

        const int boundBodyId = mMotionRefMap::get(Physical_MotionAutoFlex, m_flexData->getId(), Physical_MotionBody);
        refreshBodyList(boundBodyId);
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

    void mMotionAutoFlexPanel::refreshBodyList(int keepBodyId)
    {
        if (!getCVM) return;
        const QSignalBlocker blk(m_cmbTargetBody);
        m_cmbTargetBody->clear();
        m_cmbTargetBody->addItem(QStringLiteral("未选择"), -1);
        auto& mgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody);
        for (int id : mgr.getAllIDs()) {
            auto* body = mgr.getData(id);
            if (!body)
                continue;
            if (body->getIsFixed() && id != keepBodyId)
                continue;
            m_cmbTargetBody->addItem(body->getName(), id);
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
        if (m_btnClearAttach)
            m_btnClearAttach->setVisible(!globalIds.empty());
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

        // 影响半径 > 0 时严格按用户给定半径收组；影响半径 == 0（默认）时自动搜寻距每个副点最近的节点簇
        const double userRad = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbConnectionRadius, 0.0));
        double avgEdge = 5.0;
        {
            double sum = 0.0;
            int cnt = 0;
            const int nT = (int)tets.size() / 4;
            for (int t = 0; t < nT && t < 400; ++t) {
                const int n0 = tets[4 * t];
                for (int k = 1; k < 4; ++k) {
                    const int nk = tets[4 * t + k];
                    const double dx = coords[3 * n0] - coords[3 * nk], dy = coords[3 * n0 + 1] - coords[3 * nk + 1], dz = coords[3 * n0 + 2] - coords[3 * nk + 2];
                    sum += std::sqrt(dx * dx + dy * dy + dz * dz);
                    ++cnt;
                }
            }
            if (cnt > 0) avgEdge = sum / cnt;
        }
        const int nNodes = (int)coords.size() / 3;
        std::set<int> selectedLocal;
        double reportedRad = userRad;
        for (size_t a = 0; a + 2 < pts.size(); a += 3) {
            std::vector<int> group;
            if (userRad > 0.0) {
                for (int i = 0; i < nNodes; ++i) {
                    const double dx = coords[3 * i] - pts[a], dy = coords[3 * i + 1] - pts[a + 1], dz = coords[3 * i + 2] - pts[a + 2];
                    if (dx * dx + dy * dy + dz * dz <= userRad * userRad)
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
            } else if (nNodes > 0) {
                std::vector<std::pair<double, int>> sorted;
                sorted.reserve(static_cast<size_t>(nNodes));
                for (int i = 0; i < nNodes; ++i) {
                    const double d = std::hypot(coords[3 * i] - pts[a], coords[3 * i + 1] - pts[a + 1], coords[3 * i + 2] - pts[a + 2]);
                    sorted.emplace_back(d, i);
                }
                std::sort(sorted.begin(), sorted.end());
                const double dMin = sorted.front().first;
                const double autoBand = std::max({dMin + 2.0 * avgEdge, 1.35 * dMin, 3.0 * avgEdge});
                reportedRad = std::max(reportedRad, autoBand);
                const size_t minTarget = std::min<size_t>(8, sorted.size());
                const size_t maxTarget = std::min<size_t>(16, sorted.size());
                for (size_t k = 0; k < sorted.size() && group.size() < maxTarget; ++k) {
                    if (sorted[k].first <= autoBand || group.size() < minTarget)
                        group.push_back(sorted[k].second);
                    else
                        break;
                }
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
            QString::fromUtf8("[自动柔性体] 自动附着：%1 节点（%2 个副点，包络半径 %3 mm）——已回显到附着节点列表，可增删")
                .arg((int)outGlobalIds.size()).arg(pts.size() / 3).arg(reportedRad, 0, 'f', 1));
        return true;
    }

    namespace {
        QString decodeMxSimOutputText(const QByteArray& raw)
        {
            if (raw.isEmpty())
                return {};
            QTextCodec::ConverterState state;
            if (auto* utf8 = QTextCodec::codecForName("UTF-8")) {
                QString text = utf8->toUnicode(raw.constData(), raw.size(), &state);
                if (state.invalidChars == 0)
                    return text;
            }
            if (auto* gbk = QTextCodec::codecForName("GBK"))
                return gbk->toUnicode(raw);
            return QString::fromLocal8Bit(raw);
        }

        class MnfExportWorkerThread final : public QThread
        {
        public:
            enum class ResultCode { Ok, Cancelled, Failed };

            mMotionFlexBridge::FlexInput flexInput;
            QString mxPath;
            QString solverExe;
            int threadCores = 4;

            std::atomic<bool> cancelRequested{ false };
            ResultCode resultCode = ResultCode::Failed;
            QString errorMsg;
            QString mnfPath;
            std::vector<int> masterIds;
            MotionOcc::RigidFlexResult parsedPreview;
            QByteArray mnfBytes;

            explicit MnfExportWorkerThread(QObject* parent = nullptr)
                : QThread(parent)
            {}

            void setStageText(const QString& s)
            {
                QMutexLocker lk(&m_mutex);
                m_stageText = s;
            }
            QString stageText() const
            {
                QMutexLocker lk(&m_mutex);
                return m_stageText;
            }
            void appendLog(const QString& s)
            {
                if (s.isEmpty())
                    return;
                QMutexLocker lk(&m_mutex);
                m_pendingLog.append(s);
            }
            QString takePendingLog()
            {
                QMutexLocker lk(&m_mutex);
                QString out = std::move(m_pendingLog);
                m_pendingLog.clear();
                return out;
            }

            void executePipeline()
            {
                if (cancelRequested.load(std::memory_order_relaxed)) {
                    resultCode = ResultCode::Cancelled;
                    return;
                }

                // 阶段 1：后台高速流式写出 .mx 文件
                setStageText(QStringLiteral("正在后台生成结构缩减输入文件 (.mx)..."));
                QString mxErr;
                if (!mMotionFlexMxExport::exportPreparedMxForMnf(flexInput, mxPath, &mxErr, &masterIds)) {
                    errorMsg = QStringLiteral("mx 生成失败：%1").arg(mxErr);
                    resultCode = ResultCode::Failed;
                    return;
                }
                appendLog(QStringLiteral("[MNF] mx 已生成：%1（节点 %2 / 单元 %3 / 接口组 %4 / CB %5 阶），启动结构求解器...\n")
                              .arg(mxPath)
                              .arg(static_cast<int>(flexInput.nodeCoords.size() / 3))
                              .arg(static_cast<int>(flexInput.tetIds.size() / 4))
                              .arg(static_cast<int>(flexInput.attachGroups.size()))
                              .arg(flexInput.modeCount));

                if (cancelRequested.load(std::memory_order_relaxed)) {
                    resultCode = ResultCode::Cancelled;
                    return;
                }

                // 阶段 2：在工作线程内驱动 MxSim.exe 多核求解并批量缓冲日志
                setStageText(QStringLiteral("正在运行结构模态求解器 MxSim (%1 核)...").arg(threadCores));
                const QDateTime startedAt = QDateTime::currentDateTime();
                const QFileInfo mxFi(mxPath);
                const QString dir = mxFi.absolutePath();

                QProcess proc;
                proc.setWorkingDirectory(dir);
                proc.start(solverExe, { QStringLiteral("-i"), QDir::toNativeSeparators(mxPath),
                                        QStringLiteral("-t"), QString::number(threadCores),
                                        QStringLiteral("-nosplash") });
                if (!proc.waitForStarted(8000)) {
                    errorMsg = QStringLiteral("结构求解器启动失败：%1").arg(proc.errorString());
                    resultCode = ResultCode::Failed;
                    return;
                }

                auto drainProcOutput = [&]() {
                    const QByteArray outBytes = proc.readAllStandardOutput();
                    const QByteArray errBytes = proc.readAllStandardError();
                    if (!outBytes.isEmpty())
                        appendLog(QStringLiteral("[MNF] ") + decodeMxSimOutputText(outBytes));
                    if (!errBytes.isEmpty())
                        appendLog(QStringLiteral("[MNF] ") + decodeMxSimOutputText(errBytes));
                };

                while (!proc.waitForFinished(80)) {
                    drainProcOutput();
                    if (cancelRequested.load(std::memory_order_relaxed)) {
                        proc.kill();
                        proc.waitForFinished(2000);
                        resultCode = ResultCode::Cancelled;
                        return;
                    }
                }
                drainProcOutput();

                if (cancelRequested.load(std::memory_order_relaxed)) {
                    resultCode = ResultCode::Cancelled;
                    return;
                }
                if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
                    errorMsg = QStringLiteral("结构求解器异常退出（exit=%1），mnf 未生成").arg(proc.exitCode());
                    resultCode = ResultCode::Failed;
                    return;
                }

                // 阶段 3：定位并在后台线程直接解析 .mnf + 预读字节流（消除主线程完成瞬间的大文件读盘与法向计算卡顿）
                setStageText(QStringLiteral("正在后台解析 MNF 模态振型与外表面网格..."));
                const QString base = mxFi.completeBaseName();
                for (const QString& cand : { base + QStringLiteral(".mnf"), base + QStringLiteral("_mx.mnf"), base + QStringLiteral(".mx.mnf") }) {
                    const QString p = QDir(dir).filePath(cand);
                    if (QFile::exists(p) && QFileInfo(p).lastModified() >= startedAt.addSecs(-2)) {
                        mnfPath = p;
                        break;
                    }
                }
                if (mnfPath.isEmpty()) {
                    const auto entries = QDir(dir).entryInfoList({ QStringLiteral("*.mnf") }, QDir::Files, QDir::Time);
                    for (const auto& e : entries) {
                        if (e.lastModified() >= startedAt.addSecs(-2)) {
                            mnfPath = e.absoluteFilePath();
                            break;
                        }
                    }
                }
                if (mnfPath.isEmpty()) {
                    errorMsg = QStringLiteral("求解器正常退出，但在 %1 未找到新生成的 .mnf").arg(dir);
                    resultCode = ResultCode::Failed;
                    return;
                }

                QString parseErr;
                if (!MotionOcc::readMnfModePreview(mnfPath, parsedPreview, parseErr)) {
                    errorMsg = QStringLiteral("读取生成的 MNF 失败：%1").arg(parseErr);
                    resultCode = ResultCode::Failed;
                    return;
                }
                QFile f(mnfPath);
                if (f.open(QIODevice::ReadOnly)) {
                    mnfBytes = f.readAll();
                    f.close();
                }
                resultCode = ResultCode::Ok;
            }

        protected:
            void run() override { executePipeline(); }

        private:
            mutable QMutex m_mutex;
            QString m_stageText = QStringLiteral("正在准备导出 MNF...");
            QString m_pendingLog;
        };
    }

    void mMotionAutoFlexPanel::slot_exportMx()
    {
        if (!getCVM || !getCVM->getModelData())
            return;
        if (m_mnfExportBusy || m_mnfProc) {
            mGlobalSignals::getInstance()->outputMessageSig(QStringLiteral("[MNF] 结构求解器正在运行，请等待当前导出完成。"), true);
            return;
        }

        const bool suppressReenable = (m_flexData != nullptr && !m_chkEnabled->isChecked());
        QPointer<mMotionAutoFlexPanel> selfGuard(this);
        saveAsync([selfGuard](bool ok, int savedId) {
            if (!selfGuard || !ok || savedId < 0)
                return;
            selfGuard->startMnfExportAsync(savedId);
        }, suppressReenable);
    }

    void mMotionAutoFlexPanel::startMnfExportAsync(int flexId)
    {
        if (!getCVM || !getCVM->getModelData() || flexId < 0)
            return;
        if (m_mnfExportBusy)
            return;

        auto* modelData = getCVM->getModelData();
        const int modelId = modelData->getModelDataID();
        auto& rec = MxMotionExt::mxMotionRecord(modelData);
        auto* flexEntity = rec.autoFlexes.getData(flexId);
        if (!flexEntity)
            return;

        const QString solver = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/mxlibi/MxSim.exe")).absoluteFilePath(QString());
        if (!QFile::exists(solver)) {
            mGlobalSignals::getInstance()->outputMessageSig(
                QStringLiteral("[MNF] 未找到结构求解器：%1").arg(solver), true);
            if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出 MNF 失败"),
                                              QStringLiteral("未找到结构求解器：%1").arg(solver));
            return;
        }

        const int bodyId = mMotionRefMap::get(Physical_MotionAutoFlex, flexId, Physical_MotionBody);
        const auto log = [](const QString& message) { mGlobalSignals::getInstance()->outputMessageSig(0, message, true); };
        MxMotionExt::syncRecordToDocument(modelData, rec);
        QJsonObject definition = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), flexId);
        definition["targetBodyId"] = bodyId;
        definition["modeCount"] = flexEntity->getModeCount();
        definition["materialId"] = flexEntity->getMaterialId();
        definition["material"] = QJsonObject{
            {"youngModulus", MxMotionExt::evalMotionCalcOrDefault(m_spbMatE, 2.1e5)},
            {"poissonRatio", MxMotionExt::evalMotionCalcOrDefault(m_spbMatNu, 0.3)},
            {"density", MxMotionExt::evalMotionCalcOrDefault(m_spbMatRho, 7.85e-6)}};

        // 直接由 prepareAutoFlexDefinition 从 mPartData 体网格内存块高速提取，不再构造数万个 QJsonArray 中转
        MotionOcc::NativeMotionInput prepared;
        QString prepareError;
        if (!MxMotionExt::prepareAutoFlexDefinition(modelData, rec.extDoc, definition, prepared, prepareError, log)
            || prepared.geometry->flexBodies.empty()) {
            log(QStringLiteral("[MNF] %1").arg(prepareError));
            if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出 MNF 失败"), prepareError);
            return;
        }
        const MotionOcc::NativeFlexGeometry geometry = prepared.geometry->flexBodies.front();
        mMotionFlexBridge::FlexInput flex;
        try {
            flex = MotionOcc::makeAutoFlexCmsInput(geometry, rec.extDoc);
        } catch (const std::exception& e) {
            const QString msg = QString::fromUtf8(e.what());
            log(QStringLiteral("[MNF] %1").arg(msg));
            if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出 MNF 失败"), msg);
            return;
        }

        QString cleanName = flexEntity->getName();
        cleanName.replace(QRegularExpression(QString::fromUtf8("[\\\\/:*?\"<>|\\s]")), QStringLiteral("_"));
        const QString fileName = cleanName.isEmpty()
            ? QStringLiteral("flex_%1.mx").arg(flexId)
            : (cleanName + QStringLiteral(".mx"));
        QString workDir = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir.trimmed();
        if (workDir.isEmpty())
            workDir = QDir::temp().filePath(QStringLiteral("MxMotion_MnfExport"));
        QDir().mkpath(workDir);
        const QString mxPath = QDir(workDir).filePath(fileName);

        const double modalDamp = (flexEntity->getDampingType() == FlexDampingType::Modal)
                                     ? flexEntity->getModalDampingRatio()
                                     : 0.0;
        QJsonObject dampingObj{{"modalDampingRatio", modalDamp}};
        if (flexEntity->getDampingType() == FlexDampingType::Rayleigh) {
            dampingObj["rayleighMass"] = flexEntity->getRayleighMass();
            dampingObj["rayleighStiffness"] = flexEntity->getRayleighStiffness();
        }
        const QString preferredMnfName = flexEntity->getName().trimmed().isEmpty()
            ? QStringLiteral("MNF柔性体")
            : (flexEntity->getName().trimmed() + QStringLiteral("_MNF"));

        const int cores = qBound(1, QThread::idealThreadCount(), 8);
        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();

        QPointer<mMotionAutoFlexPanel> selfGuard(this);
        auto commitFinishedExport = [selfGuard, modelId, flexId, bodyId, geometry, dampingObj, preferredMnfName, silentUi](MnfExportWorkerThread* w) {
            const QString restLog = w->takePendingLog();
            if (!restLog.isEmpty())
                mGlobalSignals::getInstance()->outputMessageSig(restLog);

            if (w->resultCode == MnfExportWorkerThread::ResultCode::Cancelled) {
                mGlobalSignals::getInstance()->outputMessageSig(QStringLiteral("[MNF] 用户已中止导出 MNF。"), true);
                return;
            }
            if (w->resultCode != MnfExportWorkerThread::ResultCode::Ok) {
                mGlobalSignals::getInstance()->outputMessageSig(QStringLiteral("[MNF] %1").arg(w->errorMsg), true);
                if (!silentUi)
                    mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(selfGuard.data()),
                                                  QStringLiteral("导出 MNF 失败"), w->errorMsg);
                return;
            }

            QJsonObject exportedBindings;
            if (MotionOcc::usesIndependentReduction(geometry)) {
                try {
                    exportedBindings = MotionOcc::autoFlexJointBindings(geometry, w->masterIds);
                } catch (const std::exception& e) {
                    const QString msg = QString::fromUtf8(e.what());
                    mGlobalSignals::getInstance()->outputMessageSig(QStringLiteral("[MNF] %1").arg(msg), true);
                    if (!silentUi)
                        mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(selfGuard.data()),
                                                      QStringLiteral("导出 MNF 失败"), msg);
                    return;
                }
            }

            ModelData::mModelData* targetMd = nullptr;
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId))
                targetMd = vm->getModelData();
            if (!targetMd && getCVM && getCVM->getModelData() && getCVM->getModelData()->getModelDataID() == modelId)
                targetMd = getCVM->getModelData();
            if (!targetMd)
                return;

            auto& targetRec = MxMotionExt::mxMotionRecord(targetMd);
            if (!targetRec.bodies.getData(bodyId))
                return;
            MxMotionExt::syncRecordToDocument(targetMd, targetRec);

            QString actErr;
            const int mnfId = MxMotionExt::activateExportedMnfWithDamping(
                targetMd, bodyId, w->mnfPath, dampingObj, preferredMnfName, &actErr, exportedBindings,
                &w->parsedPreview, &w->mnfBytes);
            if (mnfId >= 0) {
                if (auto* savedAf = targetRec.autoFlexes.getData(flexId)) {
                    savedAf->setEnabled(false);
                    MxMotionExt::syncRecordToDocument(targetMd, targetRec);
                    emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, flexId);
                    if (selfGuard && selfGuard->m_flexData == savedAf && selfGuard->m_chkEnabled) {
                        const QSignalBlocker blk(selfGuard->m_chkEnabled);
                        selfGuard->m_chkEnabled->setChecked(false);
                    }
                }
                mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("[MNF] mnf 生成完成并已切换为引用该 MNF 柔性体：%1（原自动柔性体已自动停用）").arg(w->mnfPath));
                MxMotionExt::MotionPanelHub::instance()->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), mnfId);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->selectEntityInTreeRequestedSig(
                    QStringLiteral("importedMnfBodies"), mnfId);
            } else {
                mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("[MNF] mnf 生成完成：%1%2")
                        .arg(w->mnfPath, actErr.isEmpty() ? QString() : QStringLiteral("（自动挂载提示：%1）").arg(actErr)),
                    !actErr.isEmpty());
            }
        };

        if (silentUi) {
            MnfExportWorkerThread syncWorker;
            syncWorker.flexInput = std::move(flex);
            syncWorker.mxPath = mxPath;
            syncWorker.solverExe = solver;
            syncWorker.threadCores = cores;
            syncWorker.executePipeline();
            commitFinishedExport(&syncWorker);
            return;
        }

        m_mnfExportBusy = true;
        if (m_btnExportMx) {
            m_btnExportMx->setEnabled(false);
            m_btnExportMx->setText(QStringLiteral("正在导出…"));
        }

        QWidget* hostWin = MxMotionExt::motionDialogParent(this);
        auto* progressDlg = new MechMainWindow::mFramelessDialog(hostWin);
        progressDlg->setTitleBarCloseOnly(true);
        progressDlg->setWindowTitle(QStringLiteral("导出 MNF"));
        progressDlg->setWindowModality(Qt::WindowModal);
        auto* pLay = new QVBoxLayout();
        const int inset = MxFunctions::UiMetrics::windowInset() * 2;
        pLay->setContentsMargins(inset, MxFunctions::UiMetrics::rowGap() * 2, inset, MxFunctions::UiMetrics::rowGap() * 2);
        pLay->setSpacing(MxFunctions::UiMetrics::rowGap() + 2);
        auto* stageLbl = new QLabel(QStringLiteral("正在后台生成结构缩减输入文件 (.mx)..."));
        pLay->addWidget(stageLbl);
        auto* bar = new QProgressBar();
        bar->setRange(0, 0);
        bar->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        pLay->addWidget(bar);
        auto* bRow = new QHBoxLayout();
        bRow->addStretch();
        auto* cancelBtn = new QPushButton(QStringLiteral("中止"));
        MxMotionExt::styleMotionSecondaryButton(cancelBtn);
        bRow->addWidget(cancelBtn);
        pLay->addLayout(bRow);
        progressDlg->setExternalLayout(pLay, true);
        progressDlg->resize(420, 156);
        progressDlg->show();

        auto* worker = new MnfExportWorkerThread(qApp);
        worker->flexInput = std::move(flex);
        worker->mxPath = mxPath;
        worker->solverExe = solver;
        worker->threadCores = cores;

        QPointer<MechMainWindow::mFramelessDialog> dlgGuard(progressDlg);
        QPointer<QLabel> stageGuard(stageLbl);
        QPointer<QPushButton> cancelGuard(cancelBtn);

        auto requestCancel = [worker, stageGuard, cancelGuard]() {
            worker->cancelRequested.store(true, std::memory_order_relaxed);
            if (stageGuard)
                stageGuard->setText(QStringLiteral("正在安全中止结构求解器..."));
            if (cancelGuard)
                cancelGuard->setEnabled(false);
        };
        connect(cancelBtn, &QPushButton::clicked, progressDlg, requestCancel);
        connect(progressDlg, &QDialog::rejected, worker, requestCancel);

        auto* pollTimer = new QTimer(worker);
        connect(pollTimer, &QTimer::timeout, qApp, [worker, stageGuard]() {
            if (stageGuard) {
                const QString st = worker->stageText();
                if (!st.isEmpty() && stageGuard->text() != st)
                    stageGuard->setText(st);
            }
            const QString chunk = worker->takePendingLog();
            if (!chunk.isEmpty())
                mGlobalSignals::getInstance()->outputMessageSig(chunk);
        });
        pollTimer->start(150);

        connect(worker, &QThread::finished, qApp, [worker, pollTimer, dlgGuard, selfGuard, commitFinishedExport]() mutable {
            pollTimer->stop();
            if (dlgGuard) {
                dlgGuard->blockSignals(true);
                dlgGuard->close();
                dlgGuard->deleteLater();
            }
            if (selfGuard) {
                selfGuard->m_mnfExportBusy = false;
                if (selfGuard->m_btnExportMx) {
                    selfGuard->m_btnExportMx->setEnabled(true);
                    selfGuard->m_btnExportMx->setText(QStringLiteral("导出 MNF"));
                }
            }
            commitFinishedExport(worker);
            worker->deleteLater();
        });

        worker->start();
    }

    void mMotionAutoFlexPanel::slot_save()
    {
        saveAsync({}, m_suppressAutoReenableOnSave);
    }

    void mMotionAutoFlexPanel::slot_saveAndEditInterfaceGroups()
    {
        QPointer<mMotionAutoFlexPanel> selfGuard(this);
        saveAsync([selfGuard](bool ok, int savedId) {
            if (selfGuard && ok && savedId >= 0)
                MxMotionExt::editAutoFlexInterfaceGroupsDialog(selfGuard.data(), savedId);
        });
    }

    void mMotionAutoFlexPanel::slot_saveAndInspectModes()
    {
        QPointer<mMotionAutoFlexPanel> selfGuard(this);
        saveAsync([selfGuard](bool ok, int savedId) {
            if (selfGuard && ok && savedId >= 0)
                MxMotionExt::inspectAutoFlexModesInteractive(selfGuard.data(), savedId);
        });
    }

    void mMotionAutoFlexPanel::saveAsync(std::function<void(bool ok, int savedId)> onFinished, bool suppressAutoReenable)
    {
        setProperty("mxLastSaveOk", false);
        const auto finishWith = [&](bool ok, int sid) {
            if (onFinished)
                onFinished(ok, sid);
        };
        if (!getCVM || !getCVM->getModelData()) {
            finishWith(false, -1);
            return;
        }

        if (m_attachPickWidget && m_attachPickWidget->isPickActive())
            m_attachPickWidget->setPickActive(false);
        exitAttachNodePickMode(false);

        auto* rawModel = getCVM->getModelData();
        const int modelId = rawModel->getModelDataID();
        auto& rec = MxMotionExt::mxMotionRecord(rawModel);
        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        auto warnFail = [this, silentUi](const QString& msg) {
            mGlobalSignals::getInstance()->outputMessageSig(QStringLiteral("[自动柔性体] ") + msg, true);
            if (!silentUi)
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("自动柔性体参数检查"), msg);
        };

        // 1. 前置完整合法性校验（严禁在校验或剖分通过前新建空残留节点）
        const int savedBodyId = m_cmbTargetBody ? m_cmbTargetBody->currentData().toInt() : -1;
        if (!m_cmbTargetBody || m_cmbTargetBody->currentIndex() <= 0 || savedBodyId < 0) {
            warnFail(QStringLiteral("请先选择目标可动运动体。"));
            finishWith(false, -1);
            return;
        }
        auto* targetBody = rec.bodies.getData(savedBodyId);
        if (!targetBody) {
            warnFail(QStringLiteral("所选目标运动体不存在。"));
            finishWith(false, -1);
            return;
        }
        if (targetBody->getIsFixed()) {
            warnFail(QStringLiteral("固定运动体不能转换为柔性体，请选择可动运动体。"));
            finishWith(false, -1);
            return;
        }

        double valE = 0.0, valNu = 0.0, valRho = 0.0;
        const bool okE = MxMotionExt::evalMotionCalcEdit(m_spbMatE, valE, true);
        const bool okNu = MxMotionExt::evalMotionCalcEdit(m_spbMatNu, valNu, false);
        const bool okRho = MxMotionExt::evalMotionCalcEdit(m_spbMatRho, valRho, true);
        if (!okE || !okNu || !okRho || !(valE > 0.0) || !(valRho > 0.0) || valNu <= -1.0 || valNu >= 0.4999) {
            warnFail(QStringLiteral("材料参数无效：弹性模量 E 与密度 ρ 须大于 0，泊松比 ν 须在 (-1, 0.5) 之间。"));
            finishWith(false, -1);
            return;
        }

        double curElemSize = 5.0;
        if (!MxMotionExt::evalMotionCalcEdit(m_spbElementSize, curElemSize, true) || !(curElemSize > 0.0)) {
            warnFail(QStringLiteral("单元尺寸必须为正数。"));
            finishWith(false, -1);
            return;
        }
        curElemSize = std::max(0.01, curElemSize);
        const double curFreqCutoff = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbFreqCutoff, 0.0));
        const double curConnRad = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbConnectionRadius, 0.0));

        const bool isNew = (m_flexData == nullptr);
        const int existingId = isNew ? -1 : m_flexData->getId();
        bool hasEmbeddedMesh = false;
        if (!isNew) {
            const QJsonObject curObj = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), existingId);
            const QJsonObject meshObj = curObj.value(QStringLiteral("mesh")).toObject();
            hasEmbeddedMesh = !curObj.value(QStringLiteral("meshFile")).toString().isEmpty()
                || (!meshObj.value(QStringLiteral("nodes")).toArray().isEmpty()
                    && !meshObj.value(QStringLiteral("tetrahedra")).toArray().isEmpty());
        }
        std::set<int> savedPartIds = mMotionRefMap::getSet(Physical_MotionBody, savedBodyId, Physical_Part);
        if (savedPartIds.empty()) {
            for (int pid : rec.extDoc.bodyPartBindings.value(savedBodyId))
                if (pid > 0) savedPartIds.insert(pid);
        }
        if (savedPartIds.empty() && !hasEmbeddedMesh) {
            warnFail(QStringLiteral("目标运动体未关联三维几何部件或体网格，无法生成自动柔性体。"));
            finishWith(false, -1);
            return;
        }

        const int prevBodyId = isNew ? -1 : mMotionRefMap::get(Physical_MotionAutoFlex, existingId, Physical_MotionBody);
        const double prevElemSize = isNew ? -1.0 : m_flexData->getElementSize();
        const bool sizeChanged = (!isNew && std::abs(curElemSize - prevElemSize) > 1e-6);
        const bool bodyChanged = (!isNew && prevBodyId != savedBodyId);
        const bool editsAttachments = property("mxFlexAttachmentSelectionEdited").toBool();

        // 若单元尺寸改变且存在明确手选附着节点，先在重剖前采样手选节点空间坐标以便重剖后就近映射
        std::vector<QVector3D> manualAttachCoords;
        const std::set<int> currentWidgetIds = attachNodeIdsFromWidget();
        if (!bodyChanged && !currentWidgetIds.empty() && sizeChanged) {
            if (auto* meshData = rawModel->getMeshData()) {
                for (int nid : currentWidgetIds) {
                    const QVector3D p = meshData->getVectorById(nid);
                    if (std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z()))
                        manualAttachCoords.push_back(p);
                }
            }
            if (manualAttachCoords.empty() && hasEmbeddedMesh) {
                const QJsonObject meshObj = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), existingId).value(QStringLiteral("mesh")).toObject();
                const QJsonArray nodesArr = meshObj.value(QStringLiteral("nodes")).toArray();
                const QJsonArray nidsArr = meshObj.value(QStringLiteral("nodeIds")).toArray();
                for (int i = 0; i < std::min(nodesArr.size(), nidsArr.size()); ++i) {
                    if (currentWidgetIds.count(nidsArr[i].toInt(-1))) {
                        const QJsonArray pt = nodesArr[i].toArray();
                        if (pt.size() >= 3)
                            manualAttachCoords.emplace_back(float(pt[0].toDouble()), float(pt[1].toDouble()), float(pt[2].toDouble()));
                    }
                }
            }
        }
        if (!isNew && (sizeChanged || bodyChanged))
            hasEmbeddedMesh = false;

        // 快照当前面板参数值，以便后台剖分完成后安全提交
        const int snapMeshType = m_cmbMeshType->currentData().toInt();
        const double snapMinElem = m_spbMinElementSize->value();
        const bool snapCurvRef = m_chkCurvatureRefinement->isChecked();
        const int snapModeCount = m_spbModeCount->value();
        const int snapSolverType = m_cmbSolverType->currentData().toInt();
        const double snapFreqLower = m_spbFreqLower->value();
        const double snapFreqUpper = m_spbFreqUpper->value();
        const bool snapRigidFilter = m_chkRigidBodyModeFilter->isChecked();
        const int snapConnType = m_cmbConnectionType->currentData().toInt();
        const QString snapDofStr = m_edtInterfaceDofs->text().trimmed().toUpper();
        const bool snapOutModes = m_chkOutputModeShapes->isChecked();
        const bool snapOutStress = m_chkOutputStressStrain->isChecked();
        const int snapOutFmt = m_cmbOutputFormat->currentData().toInt();
        const int snapDampType = m_cmbDampingType->currentData().toInt();
        const double snapModalRatio = m_spbModalDampingRatio->value();
        const double snapRayMass = m_spbRayleighMass->value();
        const double snapRayStiff = m_spbRayleighStiffness->value();
        QString snapInterfaceMode = property("mxPendingInterfaceMode").toString();
        if (auto* modeCombo = findChild<QComboBox*>(QStringLiteral("mxAutoFlexInterfaceModeCombo")))
            snapInterfaceMode = modeCombo->currentData().toString();
        else if (!isNew)
            snapInterfaceMode = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), existingId).value(QStringLiteral("interfaceMode")).toString(QStringLiteral("SharedBody"));

        QString snapModalAnalysisMode = property("mxPendingModalAnalysisMode").toString();
        if (auto* anaCombo = findChild<QComboBox*>(QStringLiteral("mxAutoFlexModalAnalysisModeCombo")))
            snapModalAnalysisMode = anaCombo->currentData().toString();
        else if (!isNew)
            snapModalAnalysisMode = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), existingId).value(QStringLiteral("modalAnalysisMode")).toString(QStringLiteral("NormalModes"));

        QPointer<mMotionAutoFlexPanel> selfGuard(this);
        auto commitAfterMesh = [selfGuard, modelId, isNew, existingId, savedBodyId, prevBodyId, sizeChanged, bodyChanged,
                                editsAttachments, hasEmbeddedMesh, savedPartIds, currentWidgetIds, manualAttachCoords,
                                valE, valNu, valRho, curElemSize, curFreqCutoff, curConnRad,
                                snapMeshType, snapMinElem, snapCurvRef, snapModeCount, snapSolverType,
                                snapFreqLower, snapFreqUpper, snapRigidFilter, snapConnType, snapDofStr,
                                snapOutModes, snapOutStress, snapOutFmt, snapDampType, snapModalRatio,
                                snapRayMass, snapRayStiff, snapInterfaceMode, snapModalAnalysisMode, suppressAutoReenable, silentUi,
                                onFinished = std::move(onFinished)](bool meshed) mutable {
            const auto done = [&](bool ok, int sid) {
                if (onFinished)
                    onFinished(ok, sid);
            };
            ModelData::mModelData* liveModel = nullptr;
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId))
                liveModel = vm->getModelData();
            if (!liveModel && getCVM && getCVM->getModelData() && getCVM->getModelData()->getModelDataID() == modelId)
                liveModel = getCVM->getModelData();
            if (!liveModel || !selfGuard) {
                done(false, -1);
                return;
            }
            if (!meshed) {
                const QString msg = QStringLiteral("四面体网格生成失败，请检查几何模型或调整目标单元尺寸后重试。");
                mGlobalSignals::getInstance()->outputMessageSig(QStringLiteral("[自动柔性体] ") + msg, true);
                if (!silentUi)
                    mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(selfGuard.data()),
                                                  QStringLiteral("自动柔性体网格剖分失败"), msg);
                done(false, -1);
                return;
            }

            // 新建面板中曾临时剖分用于节点拾取的网格此刻已正式归属该自动柔性体，清除回滚标记
            selfGuard->m_newModeTempMeshedParts.clear();

            auto& liveRec = MxMotionExt::mxMotionRecord(liveModel);
            auto& autoFlexMgr = MxMotionExt::mxMotionModel(liveModel)->getManager<mMotionAutoFlexManager>(Physical_MotionAutoFlex);

            int id = existingId;
            QString name;
            mMotionAutoFlex* flexObj = isNew ? nullptr : autoFlexMgr.getData(existingId);
            const bool actualNew = (flexObj == nullptr);
            if (actualNew) {
                id = autoFlexMgr.createID();
                name = QStringLiteral("自动柔性体_%1").arg(id);
                int suffix = 1;
                while (MxMotionExt::mxMotionModel(liveModel)->isExistName(Physical_MotionAutoFlex, name))
                    name = QStringLiteral("自动柔性体_%1_%2").arg(id).arg(suffix++);
                flexObj = new mMotionAutoFlex(id, name);
                autoFlexMgr.addData(flexObj);
                selfGuard->m_flexData = flexObj;
            } else {
                id = flexObj->getId();
                name = flexObj->getName();
                selfGuard->m_flexData = flexObj;
            }

            if (!actualNew && (sizeChanged || bodyChanged || editsAttachments)) {
                QJsonObject mdObj = liveRec.extDoc.root.value(QStringLiteral("motionData")).toObject();
                QJsonArray arr = mdObj.value(QStringLiteral("autoFlexBodies")).toArray();
                for (int i = 0; i < arr.size(); ++i) {
                    QJsonObject row = arr[i].toObject();
                    if (row.value(QStringLiteral("id")).toInt(-1) == id) {
                        if (sizeChanged || bodyChanged) {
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
                liveRec.extDoc.root.insert(QStringLiteral("motionData"), mdObj);
            }

            mMotionRefMap::set(Physical_MotionAutoFlex, id, Physical_MotionBody, MapRelation_None, savedBodyId);
            if (!actualNew && bodyChanged && prevBodyId >= 0) {
                // 切换目标刚体后，清理原刚体上不再被引用的旧有限元网格
                mMotionFlexBridge::cleanBodyTetraMeshIfUnused(liveModel, prevBodyId, id);
            }

            // 专属独立材料分配（防止多个自动柔性体共用默认材料互相覆盖 E/ν/ρ）
            {
                auto& matMgr = MxMotionExt::mxMotionModel(liveModel)->getManager<MechMaterialData::mMaterialManager>(Physical_Material);
                int matId = actualNew ? -1 : flexObj->getMaterialId();
                bool sharedWithOtherFlex = false;
                if (matId >= 0) {
                    for (int otherFid : autoFlexMgr.getAllIDs()) {
                        if (otherFid == id) continue;
                        if (auto* otherAf = autoFlexMgr.getData(otherFid); otherAf && otherAf->getMaterialId() == matId) {
                            sharedWithOtherFlex = true;
                            break;
                        }
                    }
                }
                if (matId < 0 || !matMgr.getMaterialData(matId) || sharedWithOtherFlex) {
                    matId = matMgr.createID();
                    auto dedicatedMat = std::make_shared<MechMaterialData::mMaterialBase>(
                        matId, MxFunctions::LinearElastic_Isotropic, QStringLiteral("%1_材料").arg(name));
                    MxMotionExt::mxMotionModel(liveModel)->addPhysicalFieldP(dedicatedMat);
                    emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateMaterialSig(true, matId);
                    selfGuard->refreshMaterialList();
                    const int mIdx = selfGuard->m_cmbMaterial->findData(matId);
                    if (mIdx >= 0) {
                        const QSignalBlocker bMat(selfGuard->m_cmbMaterial);
                        selfGuard->m_cmbMaterial->setCurrentIndex(mIdx);
                    }
                }
                flexObj->setMaterialId(matId);
                if (auto mat = matMgr.getMaterialData(matId)) {
                    mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_YoungsModulus, valE);
                    mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_Botson, valNu);
                    mat->addProperty(MxFunctions::LinearElastic_Isotropic, MxFunctions::MatProp_Density, valRho);
                }
            }

            if (!suppressAutoReenable && !selfGuard->m_chkEnabled->isChecked() && !selfGuard->m_userToggledEnabled) {
                const QSignalBlocker blk(selfGuard->m_chkEnabled);
                selfGuard->m_chkEnabled->setChecked(true);
            }
            flexObj->setEnabled(selfGuard->m_chkEnabled->isChecked());
            selfGuard->m_userToggledEnabled = false;

            flexObj->setElementSize(curElemSize);
            flexObj->setMeshType(static_cast<FlexMeshType>(snapMeshType));
            flexObj->setMinElementSize(snapMinElem);
            flexObj->setCurvatureRefinement(snapCurvRef);
            flexObj->setModeCount(snapModeCount);
            flexObj->setFreqCutoff(curFreqCutoff);
            flexObj->setSolverType(static_cast<FlexSolverType>(snapSolverType));
            flexObj->setFreqLower(snapFreqLower);
            flexObj->setFreqUpper(snapFreqUpper);
            flexObj->setRigidBodyModeFilter(snapRigidFilter);
            flexObj->setConnectionType(static_cast<FlexConnectionType>(snapConnType));

            int dofs = 0;
            if (snapDofStr.contains("X")) dofs |= 0x01;
            if (snapDofStr.contains("Y")) dofs |= 0x02;
            if (snapDofStr.contains("Z")) dofs |= 0x04;
            if (snapDofStr.contains("RX")) dofs |= 0x08;
            if (snapDofStr.contains("RY")) dofs |= 0x10;
            if (snapDofStr.contains("RZ")) dofs |= 0x20;
            flexObj->setInterfaceDofs(dofs);
            flexObj->setConnectionRadius(curConnRad);

            flexObj->setOutputModeShapes(snapOutModes);
            flexObj->setOutputStressStrain(snapOutStress);
            flexObj->setOutputFormat(static_cast<FlexOutputFormat>(snapOutFmt));
            flexObj->setDampingType(static_cast<FlexDampingType>(snapDampType));
            flexObj->setModalDampingRatio(snapModalRatio);
            flexObj->setRayleighMass(snapRayMass);
            flexObj->setRayleighStiffness(snapRayStiff);

            if (!hasEmbeddedMesh) {
                QVector<int> finalAttachPts;
                if (!bodyChanged && !currentWidgetIds.empty()) {
                    if (sizeChanged && !manualAttachCoords.empty()) {
                        std::vector<double> newCoords;
                        std::vector<int> newTets;
                        std::map<int, int> newG2L;
                        if (mMotionFlexBridge::collectExistingPartTetraMesh(liveModel, savedPartIds, newCoords, newTets, newG2L)) {
                            std::vector<int> l2g(newCoords.size() / 3, -1);
                            for (const auto& kv : newG2L)
                                if (kv.second >= 0 && kv.second < static_cast<int>(l2g.size()))
                                    l2g[kv.second] = kv.first;
                            std::set<int> remappedSet;
                            for (const QVector3D& targetPt : manualAttachCoords) {
                                int bestL = -1;
                                double bestD2 = 1e300;
                                for (size_t i = 0; i < l2g.size(); ++i) {
                                    const double dx = newCoords[3 * i] - targetPt.x();
                                    const double dy = newCoords[3 * i + 1] - targetPt.y();
                                    const double dz = newCoords[3 * i + 2] - targetPt.z();
                                    const double d2 = dx * dx + dy * dy + dz * dz;
                                    if (d2 < bestD2) { bestD2 = d2; bestL = static_cast<int>(i); }
                                }
                                if (bestL >= 0 && l2g[bestL] > 0)
                                    remappedSet.insert(l2g[bestL]);
                            }
                            std::vector<int> remappedVec(remappedSet.begin(), remappedSet.end());
                            selfGuard->showAttachNodesInWidget(remappedVec);
                            for (int nid : remappedVec)
                                finalAttachPts.push_back(nid);
                        }
                    } else {
                        for (int nid : currentWidgetIds)
                            finalAttachPts.push_back(nid);
                    }
                }
                flexObj->setAttachPoints(finalAttachPts);
            } else if (editsAttachments) {
                QVector<int> pts;
                for (int v : currentWidgetIds)
                    pts.push_back(v);
                flexObj->setAttachPoints(pts);
            }

            selfGuard->setProperty("mxFlexAttachmentSelectionEdited", false);
            liveRec.inspectedModes.erase(id);

            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(actualNew, id);
            if (!snapInterfaceMode.isEmpty() || !snapModalAnalysisMode.isEmpty()) {
                QJsonObject fields;
                if (!snapInterfaceMode.isEmpty())
                    fields.insert(QStringLiteral("interfaceMode"), snapInterfaceMode);
                if (!snapModalAnalysisMode.isEmpty())
                    fields.insert(QStringLiteral("modalAnalysisMode"), snapModalAnalysisMode);
                MxMotionExt::setRecordExtensionFields(liveModel, liveRec, QStringLiteral("autoFlexBodies"), id, fields);
            }
            if (flexObj->isEnabled() && savedBodyId >= 0) {
                MxMotionExt::enforceBodyFlexMutualExclusion(
                    liveModel, liveRec, savedBodyId, /*useImportedMnf=*/false, id);
            }
            MxMotionExt::appendMotionEngineExtensions(selfGuard.data(), QStringLiteral("autoFlexBodies"), id);
            if (!snapInterfaceMode.isEmpty()) {
                if (auto* modeCombo = selfGuard->findChild<QComboBox*>(QStringLiteral("mxAutoFlexInterfaceModeCombo"))) {
                    const int idx = modeCombo->findData(snapInterfaceMode);
                    if (idx >= 0 && modeCombo->currentIndex() != idx) {
                        const QSignalBlocker bm(modeCombo);
                        modeCombo->setCurrentIndex(idx);
                    }
                }
            }
            if (!snapModalAnalysisMode.isEmpty()) {
                if (auto* anaCombo = selfGuard->findChild<QComboBox*>(QStringLiteral("mxAutoFlexModalAnalysisModeCombo"))) {
                    const int idx = anaCombo->findData(snapModalAnalysisMode);
                    if (idx >= 0 && anaCombo->currentIndex() != idx) {
                        const QSignalBlocker ba(anaCombo);
                        anaCombo->setCurrentIndex(idx);
                    }
                }
            }
            if (savedBodyId >= 0)
                mMotionFlexBridge::previewFlexBodyMesh(liveModel, savedBodyId, QStringLiteral("__flex_preview__"));
            selfGuard->updateTargetBodyHighlight(savedBodyId);
            if (getCVM && getCVM->getPreRenderWidget())
                getCVM->getPreRenderWidget()->updatePaint();

            selfGuard->setProperty("mxLastSaveOk", true);
            selfGuard->setProperty("mxSavedAutoFlexId", id);
            done(true, id);
        };

        if (hasEmbeddedMesh) {
            commitAfterMesh(true);
        } else {
            mMotionFlexBridge::ensureTetraMeshAsync(
                rawModel, savedPartIds, curElemSize, this,
                QStringLiteral("柔性体网格剖分"),
                [](const QString& m) { mGlobalSignals::getInstance()->outputMessageSig(0, m, true); },
                std::move(commitAfterMesh),
                /*forceRemesh=*/sizeChanged);
        }
    }

    void mMotionAutoFlexPanel::slot_cancel()
    {
        if (m_flexData == nullptr && !m_newModeTempMeshedParts.empty() && getCVM && getCVM->getModelData()) {
            const std::set<int> toClean = std::move(m_newModeTempMeshedParts);
            m_newModeTempMeshedParts.clear();
            mMotionFlexBridge::cleanPartsTetraMesh(getCVM->getModelData(), toClean, true);
        }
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
        m_cmbDampingType->setObjectName(QStringLiteral("mxAutoFlexDampingTypeCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_cmbDampingType, 4);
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
        std::set<int> unmeshedParts;
        for (int pid : partIds)
        {
            const QString pName = meshData->getPartNameByPartId(pid);
            const bool hasExistingMesh = !pName.isEmpty() && !meshData->getAllMeshIDsInPart(pName).empty();
            if (!hasExistingMesh)
                unmeshedParts.insert(pid);
            if (!hasExistingMesh || meshData->getMeshPartMask(pid))
                newlyMeshedOrHiddenParts.insert(pid);
        }

        const int modelId = md->getModelDataID();
        const bool isNewUnsaved = (m_flexData == nullptr);
        const double elemSize = std::max(0.01, MxMotionExt::evalMotionCalcOrDefault(m_spbElementSize, 5.0));
        QPointer<mMotionAutoFlexPanel> selfGuard(this);

        mMotionFlexBridge::ensureTetraMeshAsync(
            md, partIds, elemSize, this,
            QStringLiteral("附着节点网格准备"),
            [](const QString& m) { mGlobalSignals::getInstance()->outputMessageSig(0, m, true); },
            [selfGuard, modelId, partIds, newlyMeshedOrHiddenParts, unmeshedParts, isNewUnsaved](bool ok) {
                if (!selfGuard || !selfGuard->isEditing())
                    return;
                if (!ok || !getCVM || !getCVM->getModelData() || getCVM->getModelData()->getModelDataID() != modelId || !getCVM->getPreRenderWidget()) {
                    if (selfGuard->m_attachPickWidget && selfGuard->m_attachPickWidget->isPickActive())
                        selfGuard->m_attachPickWidget->setPickActive(false);
                    return;
                }
                if (isNewUnsaved && !unmeshedParts.empty())
                    selfGuard->m_newModeTempMeshedParts.insert(unmeshedParts.begin(), unmeshedParts.end());

                auto* liveMesh = getCVM->getModelData()->getMeshData();
                if (!liveMesh)
                    return;

                mMotionFlexBridge::clearFlexBodyPreview();
                selfGuard->clearTargetBodyHighlight();

                selfGuard->m_tempHiddenGeoParts.clear();
                selfGuard->m_tempShownMeshParts.clear();
                for (int pid : partIds)
                {
                    if (!liveMesh->getGeoPartMask(pid))
                    {
                        liveMesh->setGeoPartMask(pid, true);
                        selfGuard->m_tempHiddenGeoParts.insert(pid);
                    }
                    if (newlyMeshedOrHiddenParts.count(pid) || liveMesh->getMeshPartMask(pid))
                    {
                        liveMesh->setMeshPartMask(pid, false);
                        selfGuard->m_tempShownMeshParts.insert(pid);
                    }
                }
                if (!selfGuard->m_tempHiddenGeoParts.empty())
                    getCVM->updateAllGeoModelOperate(mxr::HideOnePart, selfGuard->m_tempHiddenGeoParts);
                if (!selfGuard->m_tempShownMeshParts.empty())
                    getCVM->updateAllMeshModelOperate(mxr::ShowOnePart);

                selfGuard->m_inAttachNodePickMode = true;
                emit MechCommon::mMechGlobalSignals::getInstance()->activePickSig(5);
                const auto curNodes = selfGuard->attachNodeIdsFromWidget();
                if (!curNodes.empty())
                    selfGuard->showAttachNodesInWidget(std::vector<int>(curNodes.begin(), curNodes.end()));
                getCVM->getPreRenderWidget()->updatePaint();
            },
            /*forceRemesh=*/false);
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
