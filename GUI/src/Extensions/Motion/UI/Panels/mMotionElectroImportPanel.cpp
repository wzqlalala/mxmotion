#include "mMotionElectroImportPanel.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "UiMetrics.h"
#include "mMechGlobalSignals.h"
#include "mAppConfiguration.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mMotionElectroImportManager.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFileDialog>

using namespace MechMotionData;
using namespace MxFunctions;

namespace MechMainWindow
{
    mMotionElectroImportPanel::mMotionElectroImportPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(UiMetrics::rowGap());

        // ==================== 基础信息 ====================
        FoldSection* foldBasic = new FoldSection("基础信息", this);

        m_cmbCoSimType = new QComboBox();
        m_cmbCoSimType->addItem("机电联合仿真", static_cast<int>(CoSimType::Mechatronics));
        m_cmbCoSimType->addItem("Simulink", static_cast<int>(CoSimType::Simulink));
        m_cmbCoSimType->addItem("FMU", static_cast<int>(CoSimType::FMU));
        m_cmbCoSimType->addItem("自定义接口", static_cast<int>(CoSimType::Custom));
        foldBasic->addRow(new PanelLabel("耦合类型:"), m_cmbCoSimType);

        m_edtPlatform = new QLineEdit("Simulink");
        m_edtPlatform->setReadOnly(true);
        foldBasic->addRow(new PanelLabel("外部平台:"), m_edtPlatform);

        // 模型文件行
        QHBoxLayout* layModel = new QHBoxLayout();
        layModel->setContentsMargins(0, 0, 0, 0);
        layModel->setSpacing(UiMetrics::choiceGap());
        m_edtModelFile = new QLineEdit();
        m_edtModelFile->setPlaceholderText("选择模型文件...");
        m_btnBrowseModel = new QToolButton();
        m_btnBrowseModel->setText("...");
        m_btnBrowseModel->setFixedWidth(UiMetrics::controlHeight());
        layModel->addWidget(m_edtModelFile);
        layModel->addWidget(m_btnBrowseModel);
        foldBasic->addRow(new PanelLabel("模型文件:"), layModel);

        // 头文件行
        QHBoxLayout* layHeader = new QHBoxLayout();
        layHeader->setContentsMargins(0, 0, 0, 0);
        layHeader->setSpacing(UiMetrics::choiceGap());
        m_edtHeaderFile = new QLineEdit();
        m_edtHeaderFile->setPlaceholderText("选择头文件...");
        m_btnBrowseHeader = new QToolButton();
        m_btnBrowseHeader->setText("...");
        m_btnBrowseHeader->setFixedWidth(UiMetrics::controlHeight());
        layHeader->addWidget(m_edtHeaderFile);
        layHeader->addWidget(m_btnBrowseHeader);
        foldBasic->addRow(new PanelLabel("头文件:"), layHeader);

        m_mainLayout->addWidget(foldBasic);

        // ==================== 端口配置 ====================
        FoldSection* foldPorts = new FoldSection("端口配置", this);
        m_tabPorts = new QTabWidget(this);
        m_tableInputPorts = new QTableWidget(0, 4);
        setupPortTable(m_tableInputPorts);
        m_tableInputPorts->setHorizontalHeaderLabels(QStringList() << "端口名称" << "数据类型" << "维度" << "说明");
        m_tableOutputPorts = new QTableWidget(0, 4);
        setupPortTable(m_tableOutputPorts);
        m_tableOutputPorts->setHorizontalHeaderLabels(QStringList() << "端口名称" << "数据类型" << "维度" << "说明");
        m_tabPorts->addTab(m_tableInputPorts, "输入端口");
        m_tabPorts->addTab(m_tableOutputPorts, "输出端口");
        foldPorts->addRow(m_tabPorts);
        m_mainLayout->addWidget(foldPorts);

        m_mainLayout->addStretch();

        // ==================== 信号绑定 ====================
        connect(m_btnBrowseModel, &QToolButton::clicked, this, &mMotionElectroImportPanel::slot_browseModelFile);
        connect(m_btnBrowseHeader, &QToolButton::clicked, this, &mMotionElectroImportPanel::slot_browseHeaderFile);
    }

    mMotionElectroImportPanel::~mMotionElectroImportPanel() {}

    void mMotionElectroImportPanel::newElectroImportPanel()
    {
        disconnectSig();
        setEditing(true);

        int newId = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionElectroImportManager>(Physical_MotionElectroImport).createID();
        m_data = new mMotionElectroImport(newId);
        m_data->setName(MxMotionExt::mxMotionModel(getCVM->getModelData())->createNameByType(Physical_MotionElectroImport, "机电导入"));
        m_data->setCoSimType(CoSimType::Simulink);
        m_data->setPlatform("Simulink");
        MxMotionExt::mxMotionModel(getCVM->getModelData())->addPhysicalField<mMotionElectroImport>(m_data);

        // 默认UI
        const int idx = m_cmbCoSimType->findData(static_cast<int>(m_data->getCoSimType()));
        m_cmbCoSimType->setCurrentIndex(idx >= 0 ? idx : 0);
        m_edtPlatform->setText(m_cmbCoSimType->currentText());
        m_edtModelFile->setText(m_data->getModelFile());
        m_edtHeaderFile->setText(m_data->getHeaderFile());

        connectSig();
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionElectroImportSig(true, m_data->getId());
    }

    void mMotionElectroImportPanel::editElectroImportPanel(int id)
    {
        disconnectSig();
        setEditing(true);
        m_data = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionElectroImportManager>(Physical_MotionElectroImport).getData(id);
        if (!m_data)
            return;

        const int idx = m_cmbCoSimType->findData(static_cast<int>(m_data->getCoSimType()));
        m_cmbCoSimType->setCurrentIndex(idx >= 0 ? idx : 0);
        m_edtPlatform->setText(m_data->getPlatform().isEmpty() ? m_cmbCoSimType->currentText() : m_data->getPlatform());
        m_edtModelFile->setText(m_data->getModelFile());
        m_edtHeaderFile->setText(m_data->getHeaderFile());

        connectSig();
    }

    //数据对象即将被删除（树删除前调用）：置空编辑指针防悬垂（周期边界同款约定）
    void mMotionElectroImportPanel::onMotionElectroImportDataAboutToBeDestroyed(int id)
    {
        if (id >= 0)
        {
            if (m_data == nullptr || id != m_data->getId())
                return;
        }
        m_data = nullptr;
    }

    void mMotionElectroImportPanel::uneditElectroImportPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        m_data = nullptr;
        disconnectSig();
    }

    void mMotionElectroImportPanel::connectSig()
    {
        disconnectSig();
        connect(m_cmbCoSimType, qOverload<int>(&QComboBox::currentIndexChanged), this, &mMotionElectroImportPanel::slot_coSimTypeChanged);
        connect(m_edtModelFile, &QLineEdit::editingFinished, this, [this] {
            if (m_data)
                m_data->setModelFile(m_edtModelFile->text().trimmed());
        });
        connect(m_edtHeaderFile, &QLineEdit::editingFinished, this, [this] {
            if (m_data)
                m_data->setHeaderFile(m_edtHeaderFile->text().trimmed());
        });
    }

    void mMotionElectroImportPanel::disconnectSig()
    {
        m_cmbCoSimType->disconnect(this);
        m_edtModelFile->disconnect(this);
        m_edtHeaderFile->disconnect(this);
    }

    void mMotionElectroImportPanel::setupPortTable(QTableWidget* table)
    {
        table->horizontalHeader()->setStretchLastSection(true);
        table->setMinimumHeight(120);
    }

    void mMotionElectroImportPanel::slot_browseModelFile()
    {
        QString fn = QFileDialog::getOpenFileName(this, "选择模型文件", QString(), "Model Files (*.slx *.mdl *.fmu);;All Files (*)");
        if (!fn.isEmpty())
        {
            m_edtModelFile->setText(fn);
            if (m_data)
                m_data->setModelFile(fn);
        }
    }
    void mMotionElectroImportPanel::slot_browseHeaderFile()
    {
        QString fn = QFileDialog::getOpenFileName(this, "选择头文件", QString(), "Header Files (*.h *.hpp);;All Files (*)");
        if (!fn.isEmpty())
        {
            m_edtHeaderFile->setText(fn);
            if (m_data)
                m_data->setHeaderFile(fn);
        }
    }
    void mMotionElectroImportPanel::slot_coSimTypeChanged(int)
    {
        const QString plat = m_cmbCoSimType->currentText();
        m_edtPlatform->setText(plat);
        if (m_data)
        {
            m_data->setCoSimType(static_cast<CoSimType>(m_cmbCoSimType->currentData().toInt()));
            m_data->setPlatform(plat);
            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionElectroImportSig(false, m_data->getId());
        }
    }
}
