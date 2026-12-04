#include "mMotionHydraulicPanel.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "UiMetrics.h"
#include "mMechGlobalSignals.h"
#include "mAppConfiguration.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mMotionHydraulicManager.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFileDialog>

using namespace MechMotionData;
using namespace MxFunctions;

namespace MechMainWindow
{
    mMotionHydraulicPanel::mMotionHydraulicPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(UiMetrics::rowGap());

        // ==================== 基础信息 ====================
        FoldSection* foldBasic = new FoldSection("基础信息", this);
        m_edtName = new QLineEdit();
        m_edtName->setPlaceholderText("液压元件名称");
        foldBasic->addRow(new PanelLabel("名称:"), m_edtName);

        m_cmbHydraulicType = new QComboBox();
        m_cmbHydraulicType->addItem("阀控液压", static_cast<int>(HydraulicType::ValveControl));
        m_cmbHydraulicType->addItem("泵控液压", static_cast<int>(HydraulicType::PumpControl));
        m_cmbHydraulicType->addItem("自定义", static_cast<int>(HydraulicType::Custom));
        foldBasic->addRow(new PanelLabel("元件类型:"), m_cmbHydraulicType);

        QHBoxLayout* layModel = new QHBoxLayout();
        layModel->setContentsMargins(0, 0, 0, 0);
        layModel->setSpacing(UiMetrics::choiceGap());
        m_edtModelFile = new QLineEdit();
        m_edtModelFile->setPlaceholderText("选择液压模型文件...");
        m_btnBrowseModel = new QToolButton();
        m_btnBrowseModel->setText("...");
        m_btnBrowseModel->setFixedWidth(UiMetrics::controlHeight());
        layModel->addWidget(m_edtModelFile);
        layModel->addWidget(m_btnBrowseModel);
        foldBasic->addRow(new PanelLabel("模型文件:"), layModel);

        m_mainLayout->addWidget(foldBasic);

        // ==================== 流体参数 ====================
        FoldSection* foldFluid = new FoldSection("流体参数", this);
        m_spbFluidDensity = new QDoubleSpinBox(); m_spbFluidDensity->setRange(0, 1e6); m_spbFluidDensity->setDecimals(4); m_spbFluidDensity->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbFluidViscosity = new QDoubleSpinBox(); m_spbFluidViscosity->setRange(0, 1e6); m_spbFluidViscosity->setDecimals(6); m_spbFluidViscosity->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbBulkModulus = new QDoubleSpinBox(); m_spbBulkModulus->setRange(0, 1e12); m_spbBulkModulus->setDecimals(2); m_spbBulkModulus->setButtonSymbols(QAbstractSpinBox::NoButtons);
        foldFluid->addRow(new PanelLabel("密度 (kg/m³):"), m_spbFluidDensity);
        foldFluid->addRow(new PanelLabel("动力粘度 (Pa·s):"), m_spbFluidViscosity);
        foldFluid->addRow(new PanelLabel("体积弹性模量 (Pa):"), m_spbBulkModulus);
        m_mainLayout->addWidget(foldFluid);

        // ==================== 端口与管道 ====================
        FoldSection* foldHyd = new FoldSection("端口与管道", this);
        m_tabHydraulic = new QTabWidget(this);
        m_tablePorts = new QTableWidget(0, 4);
        setupFluidTable(m_tablePorts);
        m_tablePorts->setHorizontalHeaderLabels(QStringList() << "端口名称" << "类型" << "通径 (mm)" << "说明");
        m_tablePipes = new QTableWidget(0, 5);
        setupFluidTable(m_tablePipes);
        m_tablePipes->setHorizontalHeaderLabels(QStringList() << "管段编号" << "起点端口" << "终点端口" << "长度 (m)" << "直径 (mm)");
        m_tabHydraulic->addTab(m_tablePorts, "液压端口");
        m_tabHydraulic->addTab(m_tablePipes, "管路连接");
        foldHyd->addRow(m_tabHydraulic);
        m_mainLayout->addWidget(foldHyd);

        m_mainLayout->addStretch();

        connect(m_btnBrowseModel, &QToolButton::clicked, this, &mMotionHydraulicPanel::slot_browseModelFile);
    }

    mMotionHydraulicPanel::~mMotionHydraulicPanel() {}

    void mMotionHydraulicPanel::newHydraulicPanel()
    {
        disconnectSig();
        setEditing(true);

        int newId = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionHydraulicManager>(Physical_MotionHydraulic).createID();
        m_data = new mMotionHydraulic(newId);
        m_data->setName(MxMotionExt::mxMotionModel(getCVM->getModelData())->createNameByType(Physical_MotionHydraulic, "液压元件"));
        MxMotionExt::mxMotionModel(getCVM->getModelData())->addPhysicalField<mMotionHydraulic>(m_data);

        // 默认UI
        m_edtName->setText(m_data->getName());
        const int idx = m_cmbHydraulicType->findData(static_cast<int>(m_data->getHydraulicType()));
        m_cmbHydraulicType->setCurrentIndex(idx >= 0 ? idx : 0);
        m_edtModelFile->setText(m_data->getModelFile());
        m_spbFluidDensity->setValue(m_data->getFluidDensity());
        m_spbFluidViscosity->setValue(m_data->getFluidViscosity());
        m_spbBulkModulus->setValue(m_data->getBulkModulus());

        connectSig();
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionHydraulicSig(true, m_data->getId());
    }

    void mMotionHydraulicPanel::editHydraulicPanel(int id)
    {
        disconnectSig();
        setEditing(true);
        m_data = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionHydraulicManager>(Physical_MotionHydraulic).getData(id);
        if (!m_data)
            return;

        m_edtName->setText(m_data->getName());
        const int idx = m_cmbHydraulicType->findData(static_cast<int>(m_data->getHydraulicType()));
        m_cmbHydraulicType->setCurrentIndex(idx >= 0 ? idx : 0);
        m_edtModelFile->setText(m_data->getModelFile());
        m_spbFluidDensity->setValue(m_data->getFluidDensity());
        m_spbFluidViscosity->setValue(m_data->getFluidViscosity());
        m_spbBulkModulus->setValue(m_data->getBulkModulus());

        connectSig();
    }

    //数据对象即将被删除（树删除前调用）：置空编辑指针防悬垂（周期边界同款约定）
    void mMotionHydraulicPanel::onMotionHydraulicDataAboutToBeDestroyed(int id)
    {
        if (id >= 0)
        {
            if (m_data == nullptr || id != m_data->getId())
                return;
        }
        m_data = nullptr;
    }

    void mMotionHydraulicPanel::uneditHydraulicPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        m_data = nullptr;
        disconnectSig();
    }

    void mMotionHydraulicPanel::connectSig()
    {
        disconnectSig();
        connect(m_edtName, &QLineEdit::editingFinished, this, [this] {
            if (!m_data)
                return;
            const QString n = m_edtName->text().trimmed();
            if (!n.isEmpty())
            {
                m_data->setName(n);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionHydraulicSig(false, m_data->getId());
            }
        });
        connect(m_cmbHydraulicType, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
            if (!m_data)
                return;
            m_data->setHydraulicType(static_cast<HydraulicType>(m_cmbHydraulicType->currentData().toInt()));
            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionHydraulicSig(false, m_data->getId());
        });
        connect(m_edtModelFile, &QLineEdit::editingFinished, this, [this] {
            if (m_data)
                m_data->setModelFile(m_edtModelFile->text().trimmed());
        });
        connect(m_spbFluidDensity, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
            if (m_data)
                m_data->setFluidDensity(v);
        });
        connect(m_spbFluidViscosity, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
            if (m_data)
                m_data->setFluidViscosity(v);
        });
        connect(m_spbBulkModulus, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
            if (m_data)
                m_data->setBulkModulus(v);
        });
    }

    void mMotionHydraulicPanel::disconnectSig()
    {
        m_edtName->disconnect(this);
        m_cmbHydraulicType->disconnect(this);
        m_edtModelFile->disconnect(this);
        m_spbFluidDensity->disconnect(this);
        m_spbFluidViscosity->disconnect(this);
        m_spbBulkModulus->disconnect(this);
    }

    void mMotionHydraulicPanel::setupFluidTable(QTableWidget* table)
    {
        table->horizontalHeader()->setStretchLastSection(true);
        table->setMinimumHeight(120);
    }

    void mMotionHydraulicPanel::slot_browseModelFile()
    {
        QString fn = QFileDialog::getOpenFileName(this, "选择液压模型文件", QString(), "AMESim (*.ame);;Simulink (*.slx);;All Files (*)");
        if (!fn.isEmpty())
        {
            m_edtModelFile->setText(fn);
            if (m_data)
                m_data->setModelFile(fn);
        }
    }
    void mMotionHydraulicPanel::slot_browseParamFile() {}
}
