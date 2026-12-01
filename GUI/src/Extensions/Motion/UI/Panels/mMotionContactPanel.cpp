#include "mMotionContactPanel.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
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
        foldBodies->addRow(new PanelLabel("动作体:"), m_cmbActionBody);

        m_cmbBaseBody = new QComboBox();
        foldBodies->addRow(new PanelLabel("基本体:"), m_cmbBaseBody);

        // 接触几何处理：凸包高效稳定（默认）；精确网格用于平面/薄片等退化几何（凸包会失稳）
        m_cmbActionGeometry = new QComboBox();
        m_cmbActionGeometry->addItems({ "凸包", "精确网格" });
        foldBodies->addRow(new PanelLabel("动作体几何:"), m_cmbActionGeometry);

        m_cmbBaseGeometry = new QComboBox();
        m_cmbBaseGeometry->addItems({ "凸包", "精确网格" });
        foldBodies->addRow(new PanelLabel("基本体几何:"), m_cmbBaseGeometry);

        m_mainLayout->addWidget(foldBodies);

        // ==================== 3. 基本参数层 ====================
        FoldSection* foldParams = new FoldSection("基本参数", this);

        m_spbStiffness = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbStiffness->setExpression("100000");
        m_spbStiffness->setUnit(QStringLiteral("N/mm"));
        foldParams->addRow(new PanelLabel("刚度:"), m_spbStiffness);

        m_spbForceExponent = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbForceExponent->setExpression("1.5");
        // IMPACT 力律指数（NX/Adams 语义）：法向力 F = K*δ^指数 - 阻尼项；默认 Hertz 指数 1.5
        m_spbForceExponent->setToolTip(QStringLiteral("IMPACT 法向力指数：F = K·δ^n，默认 Hertz 接触指数 1.5"));
        foldParams->addRow(new PanelLabel("力指数:"), m_spbForceExponent);

        m_spbMaterialDamping = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbMaterialDamping->setExpression("0.05");
        m_spbMaterialDamping->setUnit(QStringLiteral("N·s/mm"));
        foldParams->addRow(new PanelLabel("材料阻尼:"), m_spbMaterialDamping);

        m_spbPenetrationDepth = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbPenetrationDepth->setExpression("0.1");
        m_spbPenetrationDepth->setUnit(QStringLiteral("mm"));
        // 最大穿透深度（NX/Adams IMPACT 语义）：阻尼达到全值的穿透深度
        m_spbPenetrationDepth->setToolTip(QStringLiteral(
            "阻尼达到全值的穿透深度（NX/Adams IMPACT 语义），非零力死区；默认 0.1 mm"));
        foldParams->addRow(new PanelLabel("穿透深度:"), m_spbPenetrationDepth);

        m_mainLayout->addWidget(foldParams);

        // ==================== 4. 摩擦参数层 ====================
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

        // ==================== 5. 高级参数层 ====================
        m_foldAdvanced = new FoldSection("高级参数", this);m_foldAdvanced->setParent(nullptr);

        m_cmbForceModel = new QComboBox();
        m_cmbForceModel->addItems({ "自动" });
        m_foldAdvanced->addRow(new PanelLabel("力模型:"), m_cmbForceModel);

        m_spbForceModelTol = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbForceModelTol->setExpression("0");
        m_foldAdvanced->addRow(new PanelLabel("力模型公差:"), m_spbForceModelTol);

        //m_mainLayout->addWidget(m_foldAdvanced);

        // ==================== 6. 动作体小平面参数 ====================
        //【暂隐】小平面细分参数首通暂不开放（数据与同步逻辑保留，随时可恢复显示）
        m_foldActionFacet = new FoldSection("动作体小平面", this);m_foldActionFacet->setParent(nullptr);

        m_chkActionUseFacetFile = new QCheckBox("使用细分文件");
        m_foldActionFacet->addRow(new PanelLabel("细分文件:"), m_chkActionUseFacetFile);

        m_spbActionDistTol = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbActionDistTol->setExpression("0");
        m_foldActionFacet->addRow(new PanelLabel("距离公差:"), m_spbActionDistTol);

        m_spbAngleTol = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbAngleTol->setExpression("0");
        m_spbAngleTol->setUnit(QStringLiteral("°"));
        m_foldActionFacet->addRow(new PanelLabel("角度公差:"), m_spbAngleTol);

        m_chkActionUseMaxFacet = new QCheckBox("启用");
        m_spbActionMaxFacet = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbActionMaxFacet->setExpression("0");
        m_foldActionFacet->addRow(new PanelLabel("最大面尺寸:"), m_chkActionUseMaxFacet, m_spbActionMaxFacet);

        //m_mainLayout->addWidget(m_foldActionFacet);

        // ==================== 7. 基本体小平面参数 ====================
        //【暂隐】同动作体小平面：首通暂不开放
        m_foldBaseFacet = new FoldSection("基本体小平面", this);m_foldBaseFacet->setParent(nullptr);

        m_chkBaseUseFacetFile = new QCheckBox("使用细分文件");
        m_foldBaseFacet->addRow(new PanelLabel("细分文件:"), m_chkBaseUseFacetFile);

        m_spbBaseDistTol = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbBaseDistTol->setExpression("0");
        m_foldBaseFacet->addRow(new PanelLabel("距离公差:"), m_spbBaseDistTol);

        m_chkBaseUseMaxFacet = new QCheckBox("启用");
        m_spbBaseMaxFacet = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbBaseMaxFacet->setExpression("0");
        m_foldBaseFacet->addRow(new PanelLabel("最大面尺寸:"), m_chkBaseUseMaxFacet, m_spbBaseMaxFacet);

        //m_mainLayout->addWidget(m_foldBaseFacet);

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

        // 2.5 接触几何处理切换（0=凸包，1=精确网格）
        connect(m_cmbActionGeometry, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (!m_motionContactData) return;
            m_motionContactData->setUseConvexHullAction(index == 0);
            });
        connect(m_cmbBaseGeometry, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (!m_motionContactData) return;
            m_motionContactData->setUseConvexHullBase(index == 0);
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

        const QSignalBlocker bActionGeo(m_cmbActionGeometry); m_cmbActionGeometry->setCurrentIndex(m_motionContactData->getUseConvexHullAction() ? 0 : 1);
        const QSignalBlocker bBaseGeo(m_cmbBaseGeometry); m_cmbBaseGeometry->setCurrentIndex(m_motionContactData->getUseConvexHullBase() ? 0 : 1);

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
