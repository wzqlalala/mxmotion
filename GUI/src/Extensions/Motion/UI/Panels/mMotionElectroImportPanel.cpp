#pragma execution_character_set("utf-8")

#include "mMotionElectroImportPanel.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mAppConfiguration.h"
#include "mFramelessDialog.h"
#include "mGlobalSignals.h"
#include "mMechGlobalSignals.h"
#include "mModelData.h"
#include "mMotionElectroImportManager.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QAbstractItemView>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace MechMotionData;
using namespace MxFunctions;

namespace MechMainWindow
{
    namespace
    {
        ModelData::mModelData* activeModelData(int* outModelId = nullptr)
        {
            auto* mgr = MechPreData::mViewportModelManager::getInstance();
            auto* vm = mgr ? mgr->getCurrentViewportModel() : nullptr;
            ModelData::mModelData* md = vm ? vm->getModelData() : nullptr;
            if (outModelId)
                *outModelId = md ? md->getModelDataID() : 0;
            return md;
        }

        void postOutputLog(const QString& text, bool isError = false)
        {
            emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(text, isError);
        }

        void styleActionBtn(QPushButton* btn, bool primary = false, int minWidthPx = 36)
        {
            if (!btn)
                return;
            const int h = UiMetrics::controlHeight();
            const int r = UiMetrics::zoneRadius();
            btn->setMinimumHeight(h);
            btn->setMaximumHeight(h);
            btn->setMinimumWidth(minWidthPx);
            btn->setProperty("mxBtnNoTheme", true);
            if (primary) {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { background-color: %1; color: #FFFFFF; border: 1px solid %1; "
                    "border-radius: %2px; padding: 0px 6px; font-weight: 600; min-height: %3px; max-height: %3px; }"
                    "QPushButton:hover { opacity: 0.92; }"
                    "QPushButton:disabled { background-color: %4; color: %5; border-color: %4; }")
                    .arg(UiPalette::focusHex())
                    .arg(r)
                    .arg(h)
                    .arg(UiPalette::borderHex(), UiPalette::disabledHex()));
            } else {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { background-color: %1; color: %2; border: 1px solid %3; "
                    "border-radius: %4px; padding: 0px 5px; min-height: %5px; max-height: %5px; }"
                    "QPushButton:hover { background-color: %6; border-color: %7; }"
                    "QPushButton:disabled { color: %8; border-color: %3; }")
                    .arg(UiPalette::surfaceHex(),
                         UiPalette::textHex(),
                         UiPalette::borderHex())
                    .arg(r)
                    .arg(h)
                    .arg(UiPalette::hoverHex(),
                         UiPalette::focusHex(),
                         UiPalette::disabledHex()));
            }
        }

        QString panelTableQss()
        {
            return QStringLiteral(
                "QTableWidget { background-color: %1; color: %2; border: 1px solid %3; border-radius: 0px; gridline-color: %3; }"
                "QHeaderView::section { background-color: %4; color: %2; border: none; border-right: 1px solid %3; "
                "border-bottom: 1px solid %3; padding: 0px 4px; min-height: %5px; max-height: %5px; }"
                "QTableWidget::item { padding: 0px 4px; }"
                "QTableWidget::item:selected { background-color: %6; color: %2; }")
                .arg(UiPalette::surfaceHex(),
                     UiPalette::textHex(),
                     UiPalette::borderHex(),
                     UiPalette::headerHex())
                .arg(UiMetrics::controlHeight())
                .arg(UiPalette::selectedHex());
        }
    } // namespace

    mMotionElectroImportPanel::mMotionElectroImportPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        setObjectName(QStringLiteral("mxMotionElectroImportPanel"));
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(UiMetrics::rowGap());

        // ==================== 1. 基础信息与模型源 ====================
        FoldSection* foldBasic = new FoldSection(QStringLiteral("基础信息与一维模型源"), this);

        m_edtName = new QLineEdit(this);
        m_edtName->setObjectName(QStringLiteral("mxElectroNameEdit"));
        m_edtName->setPlaceholderText(QStringLiteral("一维联合模型名称"));
        foldBasic->addRow(new PanelLabel(QStringLiteral("模型名称:")), m_edtName);

        m_cmbCoSimType = new QComboBox(this);
        m_cmbCoSimType->setObjectName(QStringLiteral("mxElectroCoSimTypeCombo"));
        m_cmbCoSimType->addItem(QStringLiteral("FMU 联合模型"), static_cast<int>(CoSimType::FMU));
        m_cmbCoSimType->addItem(QStringLiteral("机电一维模型"), static_cast<int>(CoSimType::Mechatronics));
        m_cmbCoSimType->addItem(QStringLiteral("Simulink 模型"), static_cast<int>(CoSimType::Simulink));
        m_cmbCoSimType->addItem(QStringLiteral("自定义参数卡"), static_cast<int>(CoSimType::Custom));
        foldBasic->addRow(new PanelLabel(QStringLiteral("耦合类型:")), m_cmbCoSimType);

        m_edtPlatform = new QLineEdit(QStringLiteral("FMI 2.0"), this);
        m_edtPlatform->setObjectName(QStringLiteral("mxElectroPlatformEdit"));
        foldBasic->addRow(new PanelLabel(QStringLiteral("建模平台:")), m_edtPlatform);

        // 模型文件选择 + 解析按钮
        QHBoxLayout* layModel = new QHBoxLayout();
        layModel->setContentsMargins(0, 0, 0, 0);
        layModel->setSpacing(UiMetrics::choiceGap());
        m_edtModelFile = new QLineEdit(this);
        m_edtModelFile->setObjectName(QStringLiteral("mxElectroModelFileEdit"));
        m_edtModelFile->setPlaceholderText(QStringLiteral("选择 .fmu / .xml / .json / .m ..."));
        m_btnBrowseModel = new QToolButton(this);
        m_btnBrowseModel->setObjectName(QStringLiteral("mxElectroBrowseModelBtn"));
        m_btnBrowseModel->setText(QStringLiteral("..."));
        m_btnBrowseModel->setFixedSize(UiMetrics::controlHeight(), UiMetrics::controlHeight());
        m_btnParseModel = new QPushButton(QStringLiteral("解析"), this);
        m_btnParseModel->setObjectName(QStringLiteral("mxElectroParseBtn"));
        m_btnParseModel->setToolTip(QStringLiteral("立即解析一维模型文件中的标量参数、默认值、单位与输入/输出端口"));
        styleActionBtn(m_btnParseModel, true, 42);
        layModel->addWidget(m_edtModelFile, 1);
        layModel->addWidget(m_btnBrowseModel);
        layModel->addWidget(m_btnParseModel);
        foldBasic->addRow(new PanelLabel(QStringLiteral("模型文件:")), layModel);

        // 头文件行（仅 Simulink / 自定义接口显示，保持 FMU 模式紧凑清爽）
        m_rowHeaderWrap = new QWidget(this);
        QHBoxLayout* layHeader = new QHBoxLayout(m_rowHeaderWrap);
        layHeader->setContentsMargins(0, 0, 0, 0);
        layHeader->setSpacing(UiMetrics::choiceGap());
        PanelLabel* lblHeader = new PanelLabel(QStringLiteral("头文件:"));
        lblHeader->setMinimumWidth(64);
        m_edtHeaderFile = new QLineEdit(m_rowHeaderWrap);
        m_edtHeaderFile->setObjectName(QStringLiteral("mxElectroHeaderFileEdit"));
        m_edtHeaderFile->setPlaceholderText(QStringLiteral("可选 C/C++ 参数头文件…"));
        m_btnBrowseHeader = new QToolButton(m_rowHeaderWrap);
        m_btnBrowseHeader->setText(QStringLiteral("..."));
        m_btnBrowseHeader->setFixedSize(UiMetrics::controlHeight(), UiMetrics::controlHeight());
        layHeader->addWidget(lblHeader);
        layHeader->addWidget(m_edtHeaderFile, 1);
        layHeader->addWidget(m_btnBrowseHeader);
        foldBasic->addRow(m_rowHeaderWrap);

        // 一键提取当前三维内建机电参数 & 自动匹配三维映射
        QHBoxLayout* layQuickSrc = new QHBoxLayout();
        layQuickSrc->setContentsMargins(0, 0, 0, 0);
        layQuickSrc->setSpacing(UiMetrics::choiceGap());
        m_btnExtractNative = new QPushButton(QStringLiteral("提取三维机电参数"), this);
        m_btnExtractNative->setObjectName(QStringLiteral("mxElectroExtractNativeBtn"));
        m_btnExtractNative->setToolTip(QStringLiteral("从当前三维模型的伺服电机、逆变器、直流电源、PID 与传动元件一键提取一维参数表"));
        styleActionBtn(m_btnExtractNative, false, 88);
        m_btnAutoBind = new QPushButton(QStringLiteral("自动匹配映射"), this);
        m_btnAutoBind->setObjectName(QStringLiteral("mxElectroAutoBindBtn"));
        m_btnAutoBind->setToolTip(QStringLiteral("按物理量语义自动建立一维参数到三维机电实体的联动映射"));
        styleActionBtn(m_btnAutoBind, false, 78);
        layQuickSrc->addWidget(m_btnExtractNative, 1);
        layQuickSrc->addWidget(m_btnAutoBind, 1);
        foldBasic->addRow(layQuickSrc);

        m_chkAutoSync = new QCheckBox(QStringLiteral("求解与频响分析前自动注入一维覆盖参数"), this);
        m_chkAutoSync->setObjectName(QStringLiteral("mxElectroAutoSyncChk"));
        m_chkAutoSync->setChecked(true);
        foldBasic->addRow(m_chkAutoSync);

        m_lblSummary = new QLabel(QStringLiteral("尚未加载一维模型参数"), this);
        m_lblSummary->setToolTip(QStringLiteral("可导入 .fmu / .xml / .json 一维模型文件，或直接提取当前三维机电参数"));
        m_lblSummary->setObjectName(QStringLiteral("mxElectroSummaryLabel"));
        m_lblSummary->setWordWrap(true);
        m_lblSummary->setStyleSheet(QStringLiteral(
            "QLabel { background-color: %1; color: %2; border: 1px solid %3; padding: 4px 6px; font-size: 11px; }")
            .arg(UiPalette::headerHex(), UiPalette::textHex(), UiPalette::borderHex()));
        foldBasic->addRow(m_lblSummary);

        m_mainLayout->addWidget(foldBasic);

        // ==================== 2. 一维模型参数审查与直编 ====================
        FoldSection* foldParams = new FoldSection(QStringLiteral("一维模型参数审查与直编"), this);

        m_edtParamSearch = new QLineEdit(this);
        m_edtParamSearch->setObjectName(QStringLiteral("mxElectroParamSearchEdit"));
        m_edtParamSearch->setClearButtonEnabled(true);
        m_edtParamSearch->setPlaceholderText(QStringLiteral("搜索参数名、单位、映射或物理说明..."));
        foldParams->addRow(m_edtParamSearch);

        QHBoxLayout* layFilter = new QHBoxLayout();
        layFilter->setContentsMargins(0, 0, 0, 0);
        layFilter->setSpacing(UiMetrics::choiceGap());
        m_cmbCategoryFilter = new QComboBox(this);
        m_cmbCategoryFilter->setObjectName(QStringLiteral("mxElectroCategoryCombo"));
        m_cmbCategoryFilter->addItems({
            QStringLiteral("全部类别"),
            QStringLiteral("电机本体"),
            QStringLiteral("伺服驱动与电源"),
            QStringLiteral("控制器增益"),
            QStringLiteral("传动与机械"),
            QStringLiteral("液压与流体"),
            QStringLiteral("其他参数")
        });
        m_chkModifiedOnly = new QCheckBox(QStringLiteral("仅已修改"), this);
        m_chkModifiedOnly->setObjectName(QStringLiteral("mxElectroModifiedOnlyChk"));
        layFilter->addWidget(m_cmbCategoryFilter, 1);
        layFilter->addWidget(m_chkModifiedOnly);
        foldParams->addRow(layFilter);

        m_tableParams = new QTableWidget(0, 5, this);
        m_tableParams->setObjectName(QStringLiteral("mxElectroParamTable"));
        setupParamTable(m_tableParams);
        foldParams->addRow(m_tableParams);

        QHBoxLayout* layParamAct1 = new QHBoxLayout();
        layParamAct1->setContentsMargins(0, 0, 0, 0);
        layParamAct1->setSpacing(UiMetrics::choiceGap());
        m_btnResetSelected = new QPushButton(QStringLiteral("重置选中"), this);
        m_btnResetSelected->setObjectName(QStringLiteral("mxElectroResetSelectedBtn"));
        m_btnResetAll = new QPushButton(QStringLiteral("全部默认"), this);
        m_btnResetAll->setObjectName(QStringLiteral("mxElectroResetAllBtn"));
        m_btnAddParam = new QPushButton(QStringLiteral("新增参数"), this);
        m_btnAddParam->setObjectName(QStringLiteral("mxElectroAddParamBtn"));
        styleActionBtn(m_btnResetSelected, false, 56);
        styleActionBtn(m_btnResetAll, false, 56);
        styleActionBtn(m_btnAddParam, false, 56);
        layParamAct1->addWidget(m_btnResetSelected, 1);
        layParamAct1->addWidget(m_btnResetAll, 1);
        layParamAct1->addWidget(m_btnAddParam, 1);
        foldParams->addRow(layParamAct1);

        QHBoxLayout* layParamAct2 = new QHBoxLayout();
        layParamAct2->setContentsMargins(0, 0, 0, 0);
        layParamAct2->setSpacing(UiMetrics::choiceGap());
        m_btnWriteBack3D = new QPushButton(QStringLiteral("写回三维实体"), this);
        m_btnWriteBack3D->setObjectName(QStringLiteral("mxElectroWriteBackBtn"));
        m_btnWriteBack3D->setToolTip(QStringLiteral("将已绑定的一维参数当前值永久写回三维伺服电机、逆变器、控制器等实体属性"));
        m_btnExportParams = new QPushButton(QStringLiteral("导出参数/FMU…"), this);
        m_btnExportParams->setObjectName(QStringLiteral("mxElectroExportBtn"));
        m_btnExportParams->setToolTip(QStringLiteral("导出修改后的 .fmu 联合模型、FMI modelDescription.xml 或 .json 参数覆盖卡"));
        m_btnPopoutInspector = new QPushButton(QStringLiteral("宽屏审查…"), this);
        m_btnPopoutInspector->setObjectName(QStringLiteral("mxElectroPopoutBtn"));
        styleActionBtn(m_btnWriteBack3D, true, 76);
        styleActionBtn(m_btnExportParams, false, 76);
        styleActionBtn(m_btnPopoutInspector, false, 62);
        layParamAct2->addWidget(m_btnWriteBack3D, 1);
        layParamAct2->addWidget(m_btnExportParams, 1);
        layParamAct2->addWidget(m_btnPopoutInspector);
        foldParams->addRow(layParamAct2);

        m_mainLayout->addWidget(foldParams);

        // ==================== 3. 联合仿真端口配置 ====================
        FoldSection* foldPorts = new FoldSection(QStringLiteral("联合仿真输入 / 输出端口"), this);
        m_tabPorts = new QTabWidget(this);
        m_tabPorts->setObjectName(QStringLiteral("mxElectroPortsTab"));
        m_tableInputPorts = new QTableWidget(0, 4, this);
        m_tableInputPorts->setObjectName(QStringLiteral("mxElectroInputPortTable"));
        setupPortTable(m_tableInputPorts);
        m_tableOutputPorts = new QTableWidget(0, 4, this);
        m_tableOutputPorts->setObjectName(QStringLiteral("mxElectroOutputPortTable"));
        setupPortTable(m_tableOutputPorts);
        m_tabPorts->addTab(m_tableInputPorts, QStringLiteral("输入端口 (0)"));
        m_tabPorts->addTab(m_tableOutputPorts, QStringLiteral("输出端口 (0)"));
        foldPorts->addRow(m_tabPorts);

        QHBoxLayout* layPortBtns = new QHBoxLayout();
        layPortBtns->setContentsMargins(0, 0, 0, 0);
        layPortBtns->setSpacing(UiMetrics::choiceGap());
        m_btnAddPort = new QPushButton(QStringLiteral("添加端口"), this);
        m_btnRemovePort = new QPushButton(QStringLiteral("删除选中端口"), this);
        styleActionBtn(m_btnAddPort, false, 64);
        styleActionBtn(m_btnRemovePort, false, 76);
        layPortBtns->addWidget(m_btnAddPort);
        layPortBtns->addWidget(m_btnRemovePort);
        layPortBtns->addStretch(1);
        foldPorts->addRow(layPortBtns);

        m_mainLayout->addWidget(foldPorts);
        m_mainLayout->addStretch();

        // 固定按钮信号
        connect(m_btnBrowseModel, &QToolButton::clicked, this, &mMotionElectroImportPanel::slot_browseModelFile);
        connect(m_btnBrowseHeader, &QToolButton::clicked, this, &mMotionElectroImportPanel::slot_browseHeaderFile);
        connect(m_btnParseModel, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_parseCurrentModelFile);
        connect(m_btnExtractNative, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_extractNativeParameters);
        connect(m_btnAutoBind, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_autoBindParameters);
        connect(m_edtParamSearch, &QLineEdit::textChanged, this, [this]() { rebuildParamTable(); });
        connect(m_cmbCategoryFilter, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() { rebuildParamTable(); });
        connect(m_chkModifiedOnly, &QCheckBox::toggled, this, [this]() { rebuildParamTable(); });
        connect(m_tableParams, &QTableWidget::cellChanged, this, &mMotionElectroImportPanel::slot_paramCellChanged);
        connect(m_tableParams, &QTableWidget::cellDoubleClicked, this, &mMotionElectroImportPanel::slot_paramCellDoubleClicked);
        connect(m_btnResetSelected, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_resetSelectedParams);
        connect(m_btnResetAll, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_resetAllParams);
        connect(m_btnAddParam, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_addCustomParam);
        connect(m_btnWriteBack3D, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_writeBackToThreeDim);
        connect(m_btnExportParams, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_exportParameters);
        connect(m_btnPopoutInspector, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_openWideInspectorDialog);
        connect(m_tableInputPorts, &QTableWidget::cellChanged, this, &mMotionElectroImportPanel::slot_inputPortCellChanged);
        connect(m_tableOutputPorts, &QTableWidget::cellChanged, this, &mMotionElectroImportPanel::slot_outputPortCellChanged);
        connect(m_btnAddPort, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_addPortRow);
        connect(m_btnRemovePort, &QPushButton::clicked, this, &mMotionElectroImportPanel::slot_removePortRow);

        refreshHeaderFileVisibility();
    }

    mMotionElectroImportPanel::~mMotionElectroImportPanel() = default;

    void mMotionElectroImportPanel::setupParamTable(QTableWidget* table)
    {
        table->setStyleSheet(panelTableQss());
        table->setHorizontalHeaderLabels({
            QStringLiteral("参数名"),
            QStringLiteral("当前值"),
            QStringLiteral("默认值"),
            QStringLiteral("单位"),
            QStringLiteral("三维映射 / 说明")
        });
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setColumnWidth(0, 88);
        table->setColumnWidth(1, 62);
        table->setColumnWidth(2, 56);
        table->setColumnWidth(3, 44);
        table->setMinimumHeight(196);
    }

    void mMotionElectroImportPanel::setupPortTable(QTableWidget* table)
    {
        table->setStyleSheet(panelTableQss());
        table->setHorizontalHeaderLabels({
            QStringLiteral("端口名"),
            QStringLiteral("类型/单位"),
            QStringLiteral("三维通道绑定"),
            QStringLiteral("说明")
        });
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setColumnWidth(0, 78);
        table->setColumnWidth(1, 56);
        table->setColumnWidth(2, 92);
        table->setMinimumHeight(112);
    }

    void mMotionElectroImportPanel::newElectroImportPanel()
    {
        disconnectSig();
        setEditing(true);

        ModelData::mModelData* md = activeModelData();
        if (!md)
            return;

        int newId = MxMotionExt::mxMotionModel(md)->getManager<mMotionElectroImportManager>(Physical_MotionElectroImport).createID();
        m_data = new mMotionElectroImport(newId);
        m_data->setName(MxMotionExt::mxMotionModel(md)->createNameByType(Physical_MotionElectroImport, QStringLiteral("一维模型")));
        m_data->setCoSimType(CoSimType::FMU);
        m_data->setPlatform(QStringLiteral("FMI 2.0"));
        MxMotionExt::mxMotionModel(md)->addPhysicalField<mMotionElectroImport>(m_data);
        m_currentId = newId;

        m_package = MxMotionExt::OneDimModelPackage{};
        m_package.modelName = m_data->getName();
        m_package.fmiVersion = QStringLiteral("2.0");
        m_package.autoSyncToSolver = true;

        // 若当前三维工程已建有伺服电机/逆变器/控制器等一维子系统，默认直接提取以便工程师开箱审查直编
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
        MxMotionExt::syncRecordToDocument(md, rec);
        if (!MxMotionExt::MotionOneDimModelBridge::availableThreeDimParameterTargets(rec.extDoc).isEmpty()) {
            MxMotionExt::MotionOneDimModelBridge::extractNativeOneDimParametersFromDocument(rec.extDoc, m_package);
            m_data->setCoSimType(CoSimType::Mechatronics);
            m_data->setPlatform(QStringLiteral("MxSim 机电一维回路"));
        }
        persistPackageToRecord();

        m_edtName->setText(m_data->getName());
        const int idx = m_cmbCoSimType->findData(static_cast<int>(m_data->getCoSimType()));
        m_cmbCoSimType->setCurrentIndex(idx >= 0 ? idx : 0);
        m_edtPlatform->setText(m_data->getPlatform());
        m_edtModelFile->setText(m_data->getModelFile());
        m_edtHeaderFile->setText(m_data->getHeaderFile());
        m_chkAutoSync->setChecked(m_package.autoSyncToSolver);

        refreshHeaderFileVisibility();
        rebuildParamTable();
        rebuildPortTables();
        refreshSummaryLabel();

        connectSig();
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionElectroImportSig(true, m_data->getId());
    }

    void mMotionElectroImportPanel::editElectroImportPanel(int id)
    {
        disconnectSig();
        setEditing(true);

        ModelData::mModelData* md = activeModelData();
        if (!md)
            return;

        m_data = MxMotionExt::mxMotionModel(md)->getManager<mMotionElectroImportManager>(Physical_MotionElectroImport).getData(id);
        if (!m_data)
            return;
        m_currentId = id;

        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
        m_package = MxMotionExt::MotionOneDimModelBridge::loadPackageFromRecord(md, rec, id, true);

        m_edtName->setText(m_data->getName());
        const int idx = m_cmbCoSimType->findData(static_cast<int>(m_data->getCoSimType()));
        m_cmbCoSimType->setCurrentIndex(idx >= 0 ? idx : 0);
        m_edtPlatform->setText(m_data->getPlatform().isEmpty() ? m_cmbCoSimType->currentText() : m_data->getPlatform());
        m_edtModelFile->setText(m_data->getModelFile());
        m_edtHeaderFile->setText(m_data->getHeaderFile());
        m_chkAutoSync->setChecked(m_package.autoSyncToSolver);

        refreshHeaderFileVisibility();
        rebuildParamTable();
        rebuildPortTables();
        refreshSummaryLabel();

        connectSig();
    }

    void mMotionElectroImportPanel::onMotionElectroImportDataAboutToBeDestroyed(int id)
    {
        if (id >= 0) {
            if (m_data == nullptr || id != m_data->getId())
                return;
        }
        m_data = nullptr;
        m_currentId = -1;
    }

    void mMotionElectroImportPanel::uneditElectroImportPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        m_data = nullptr;
        m_currentId = -1;
        disconnectSig();
    }

    void mMotionElectroImportPanel::connectSig()
    {
        disconnectSig();
        connect(m_edtName, &QLineEdit::editingFinished, this, [this]() {
            if (!m_data)
                return;
            const QString newName = m_edtName->text().trimmed();
            if (newName.isEmpty() || newName == m_data->getName())
                return;
            ModelData::mModelData* md = activeModelData();
            if (md)
                MxMotionExt::mxMotionModel(md)->resetName(Physical_MotionElectroImport, m_data->getName(), newName);
            else
                m_data->setName(newName);
            persistPackageToRecord();
            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionElectroImportSig(false, m_data->getId());
        });
        connect(m_cmbCoSimType, qOverload<int>(&QComboBox::currentIndexChanged), this, &mMotionElectroImportPanel::slot_coSimTypeChanged);
        connect(m_edtPlatform, &QLineEdit::editingFinished, this, [this]() {
            if (m_data) {
                m_data->setPlatform(m_edtPlatform->text().trimmed());
                persistPackageToRecord();
            }
        });
        connect(m_edtModelFile, &QLineEdit::editingFinished, this, [this]() {
            if (m_data) {
                m_data->setModelFile(m_edtModelFile->text().trimmed());
                persistPackageToRecord();
            }
        });
        connect(m_edtHeaderFile, &QLineEdit::editingFinished, this, [this]() {
            if (m_data) {
                m_data->setHeaderFile(m_edtHeaderFile->text().trimmed());
                persistPackageToRecord();
            }
        });
        connect(m_chkAutoSync, &QCheckBox::toggled, this, [this](bool checked) {
            m_package.autoSyncToSolver = checked;
            persistPackageToRecord();
            refreshSummaryLabel();
        });
    }

    void mMotionElectroImportPanel::disconnectSig()
    {
        m_edtName->disconnect(this);
        m_cmbCoSimType->disconnect(this);
        m_edtPlatform->disconnect(this);
        m_edtModelFile->disconnect(this);
        m_edtHeaderFile->disconnect(this);
        m_chkAutoSync->disconnect(this);
    }

    void mMotionElectroImportPanel::refreshHeaderFileVisibility()
    {
        if (!m_rowHeaderWrap || !m_cmbCoSimType)
            return;
        const auto ct = static_cast<CoSimType>(m_cmbCoSimType->currentData().toInt());
        m_rowHeaderWrap->setVisible(ct == CoSimType::Simulink || ct == CoSimType::Custom);
    }

    void mMotionElectroImportPanel::refreshSummaryLabel()
    {
        if (!m_lblSummary)
            return;
        if (m_package.parameters.isEmpty() && m_package.inputPorts.isEmpty() && m_package.outputPorts.isEmpty()) {
            m_lblSummary->setText(QStringLiteral("尚未加载一维模型参数，可选择模型文件解析或提取三维机电参数"));
            return;
        }
        int boundCount = 0;
        for (const auto& p : m_package.parameters) {
            if (!p.targetBinding.trimmed().isEmpty())
                ++boundCount;
        }
        const int ovCount = m_package.overriddenCount();
        const QString verTag = m_package.fmiVersion.isEmpty() ? QStringLiteral("1D") : m_package.fmiVersion;
        m_lblSummary->setText(QStringLiteral("模型: %1 (%2) | 参数: %3 项 | 已修改: %4 项 | 三维联动映射: %5 项 | 端口: %6入/%7出")
                                  .arg(m_package.modelName.isEmpty() ? QStringLiteral("一维子系统") : m_package.modelName,
                                       verTag)
                                  .arg(m_package.parameters.size())
                                  .arg(ovCount)
                                  .arg(boundCount)
                                  .arg(m_package.inputPorts.size())
                                  .arg(m_package.outputPorts.size()));
    }

    void mMotionElectroImportPanel::rebuildParamTable()
    {
        if (!m_tableParams)
            return;
        m_updatingTables = true;
        QSignalBlocker blocker(m_tableParams);

        const QString kw = m_edtParamSearch ? m_edtParamSearch->text().trimmed().toLower() : QString();
        const QString cat = (m_cmbCategoryFilter && m_cmbCategoryFilter->currentIndex() > 0)
            ? m_cmbCategoryFilter->currentText() : QString();
        const bool modOnly = m_chkModifiedOnly && m_chkModifiedOnly->isChecked();

        m_visibleParamIndices.clear();
        for (int i = 0; i < m_package.parameters.size(); ++i) {
            const auto& p = m_package.parameters[i];
            if (modOnly && !p.isOverridden())
                continue;
            if (!cat.isEmpty() && p.category != cat)
                continue;
            if (!kw.isEmpty()) {
                const QString hay = (p.name + QLatin1Char(' ') + p.unit + QLatin1Char(' ')
                                   + p.description + QLatin1Char(' ') + p.targetBinding
                                   + QLatin1Char(' ') + p.category).toLower();
                if (!hay.contains(kw))
                    continue;
            }
            m_visibleParamIndices.append(i);
        }

        m_tableParams->setRowCount(m_visibleParamIndices.size());
        const QColor focusCol(UiPalette::focusHex());
        const QColor tintBg = QColor(232, 242, 255);
        const QColor readOnlyCol(UiPalette::disabledHex());

        for (int r = 0; r < m_visibleParamIndices.size(); ++r) {
            const int idx = m_visibleParamIndices[r];
            const auto& p = m_package.parameters[idx];
            const bool overridden = p.isOverridden();

            QString rangeInfo;
            if (!p.minValue.isEmpty() || !p.maxValue.isEmpty()) {
                rangeInfo = QStringLiteral("\n允许范围: [%1, %2]")
                                .arg(p.minValue.isEmpty() ? QStringLiteral("-∞") : p.minValue,
                                     p.maxValue.isEmpty() ? QStringLiteral("+∞") : p.maxValue);
            }
            const QString tip = QStringLiteral("参数: %1 (%2)\n类别: %3\n当前值: %4 %5\n默认值: %6 %5%7\n三维映射: %8\n说明: %9")
                                    .arg(p.name,
                                         p.valueType,
                                         p.category,
                                         p.currentValue,
                                         p.unit,
                                         p.defaultValue,
                                         rangeInfo,
                                         p.targetBinding.isEmpty() ? QStringLiteral("<未绑定，双击末列可绑定>") : p.targetBinding,
                                         p.description.isEmpty() ? QStringLiteral("-") : p.description);

            auto* itName = new QTableWidgetItem(overridden ? (p.name + QStringLiteral(" *")) : p.name);
            itName->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            itName->setToolTip(tip);
            if (overridden) {
                QFont bf = itName->font();
                bf.setBold(true);
                itName->setFont(bf);
                itName->setForeground(focusCol);
            }

            auto* itCur = new QTableWidgetItem(p.currentValue);
            itCur->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable);
            itCur->setToolTip(tip);
            if (overridden) {
                QFont bf = itCur->font();
                bf.setBold(true);
                itCur->setFont(bf);
                itCur->setForeground(focusCol);
                itCur->setBackground(tintBg);
            }

            auto* itDef = new QTableWidgetItem(p.defaultValue);
            itDef->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            itDef->setForeground(readOnlyCol);
            itDef->setToolTip(tip);

            auto* itUnit = new QTableWidgetItem(p.unit);
            itUnit->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            itUnit->setToolTip(tip);

            QString bindOrDesc = p.targetBinding;
            if (!bindOrDesc.isEmpty() && !p.description.isEmpty())
                bindOrDesc += QStringLiteral(" | ") + p.description;
            else if (bindOrDesc.isEmpty())
                bindOrDesc = p.description.isEmpty() ? QStringLiteral("<双击绑定三维参数>") : p.description;
            auto* itBind = new QTableWidgetItem(bindOrDesc);
            itBind->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            itBind->setToolTip(tip + QStringLiteral("\n（双击此列可选择或修改三维机电实体绑定目标）"));

            m_tableParams->setItem(r, 0, itName);
            m_tableParams->setItem(r, 1, itCur);
            m_tableParams->setItem(r, 2, itDef);
            m_tableParams->setItem(r, 3, itUnit);
            m_tableParams->setItem(r, 4, itBind);
        }

        m_updatingTables = false;
    }

    void mMotionElectroImportPanel::rebuildPortTables()
    {
        m_updatingTables = true;
        auto fillTable = [](QTableWidget* tbl, const QVector<MxMotionExt::OneDimPortItem>& ports) {
            if (!tbl) return;
            QSignalBlocker blocker(tbl);
            tbl->setRowCount(ports.size());
            for (int r = 0; r < ports.size(); ++r) {
                const auto& pt = ports[r];
                const QString typeUnit = pt.unit.isEmpty() ? pt.dataType : QStringLiteral("%1 (%2)").arg(pt.dataType, pt.unit);
                tbl->setItem(r, 0, new QTableWidgetItem(pt.name));
                auto* itType = new QTableWidgetItem(typeUnit);
                itType->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                tbl->setItem(r, 1, itType);
                tbl->setItem(r, 2, new QTableWidgetItem(pt.motionBinding));
                tbl->setItem(r, 3, new QTableWidgetItem(pt.description));
            }
        };
        fillTable(m_tableInputPorts, m_package.inputPorts);
        fillTable(m_tableOutputPorts, m_package.outputPorts);
        if (m_tabPorts) {
            m_tabPorts->setTabText(0, QStringLiteral("输入端口 (%1)").arg(m_package.inputPorts.size()));
            m_tabPorts->setTabText(1, QStringLiteral("输出端口 (%1)").arg(m_package.outputPorts.size()));
        }
        m_updatingTables = false;
    }

    void mMotionElectroImportPanel::persistPackageToRecord()
    {
        int mid = 0;
        ModelData::mModelData* md = activeModelData(&mid);
        if (!md || m_currentId < 0)
            return;
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(mid);
        m_data = rec.electroImports.getData(m_currentId);
        MxMotionExt::MotionOneDimModelBridge::savePackageToRecord(md, rec, m_currentId, m_package);
    }

    bool mMotionElectroImportPanel::loadModelFileAndParse(const QString& filePath, QString* outError)
    {
        const QString trimmed = filePath.trimmed();
        if (trimmed.isEmpty()) {
            if (outError) *outError = QStringLiteral("模型文件路径为空。");
            return false;
        }

        int mid = 0;
        ModelData::mModelData* md = activeModelData(&mid);
        QString resolvedPath = trimmed;
        if (md && !QFileInfo::exists(resolvedPath)) {
            auto& rec = MxMotionExt::MotionModelStore::instance().ensure(mid);
            const QString candidate = rec.extDoc.assetPath(trimmed);
            if (QFileInfo::exists(candidate))
                resolvedPath = candidate;
        }

        MxMotionExt::OneDimModelPackage parsed;
        QString parseErr;
        if (!MxMotionExt::MotionOneDimModelBridge::parseOneDimModelFile(resolvedPath, parsed, parseErr)) {
            if (outError) *outError = parseErr;
            postOutputLog(parseErr, true);
            return false;
        }

        // 保留同名参数已有的用户修改值与绑定关系
        QHash<QString, MxMotionExt::OneDimParameterItem> prevByName;
        for (const auto& oldP : m_package.parameters)
            prevByName.insert(oldP.name, oldP);

        for (auto& newP : parsed.parameters) {
            if (prevByName.contains(newP.name)) {
                const auto& oldP = prevByName[newP.name];
                if (oldP.isOverridden())
                    newP.currentValue = oldP.currentValue;
                if (!oldP.targetBinding.isEmpty())
                    newP.targetBinding = oldP.targetBinding;
            }
        }

        parsed.autoSyncToSolver = m_chkAutoSync ? m_chkAutoSync->isChecked() : true;
        if (md) {
            auto& rec = MxMotionExt::MotionModelStore::instance().ensure(mid);
            MxMotionExt::syncRecordToDocument(md, rec);
            MxMotionExt::MotionOneDimModelBridge::autoBindOneDimParametersToDocument(parsed, rec.extDoc, false);
        }

        m_package = std::move(parsed);
        if (m_edtModelFile) m_edtModelFile->setText(trimmed);
        if (m_data) {
            m_data->setModelFile(trimmed);
            const QString ext = QFileInfo(resolvedPath).suffix().toLower();
            if (ext == QLatin1String("fmu") || m_package.fmiVersion == QLatin1String("2.0") || m_package.fmiVersion == QLatin1String("3.0")) {
                m_data->setCoSimType(CoSimType::FMU);
                const int idx = m_cmbCoSimType->findData(static_cast<int>(CoSimType::FMU));
                if (idx >= 0) {
                    QSignalBlocker b(m_cmbCoSimType);
                    m_cmbCoSimType->setCurrentIndex(idx);
                }
            }
            if (!m_package.generationTool.isEmpty()) {
                m_data->setPlatform(m_package.generationTool);
                if (m_edtPlatform) m_edtPlatform->setText(m_package.generationTool);
            }
        }

        refreshHeaderFileVisibility();
        persistPackageToRecord();
        rebuildParamTable();
        rebuildPortTables();
        refreshSummaryLabel();

        postOutputLog(QStringLiteral("[一维联合模型] 已解析 %1：识别标量参数 %2 项，输入端口 %3 个，输出端口 %4 个。")
                          .arg(QFileInfo(resolvedPath).fileName())
                          .arg(m_package.parameters.size())
                          .arg(m_package.inputPorts.size())
                          .arg(m_package.outputPorts.size()),
                      false);
        return true;
    }

    bool mMotionElectroImportPanel::setParameterOverrideValue(const QString& paramName,
                                                              const QString& newValue,
                                                              QString* outError)
    {
        for (int i = 0; i < m_package.parameters.size(); ++i) {
            auto& p = m_package.parameters[i];
            if (p.name != paramName)
                continue;

            const QString trimmedVal = newValue.trimmed();
            if (p.valueType == QLatin1String("Real") || p.valueType == QLatin1String("Integer")) {
                bool ok = false;
                const double num = trimmedVal.toDouble(&ok);
                if (!ok || !std::isfinite(num)) {
                    const QString msg = QStringLiteral("参数 %1 需要有效的数值输入（收到：%2）。").arg(paramName, trimmedVal);
                    if (outError) *outError = msg;
                    return false;
                }
                if (!p.minValue.isEmpty()) {
                    bool minOk = false;
                    const double minV = p.minValue.toDouble(&minOk);
                    if (minOk && num < minV - 1e-12) {
                        const QString msg = QStringLiteral("参数 %1 (%2) 小于允许下限 %3。").arg(paramName, trimmedVal, p.minValue);
                        if (outError) *outError = msg;
                        return false;
                    }
                }
                if (!p.maxValue.isEmpty()) {
                    bool maxOk = false;
                    const double maxV = p.maxValue.toDouble(&maxOk);
                    if (maxOk && num > maxV + 1e-12) {
                        const QString msg = QStringLiteral("参数 %1 (%2) 超过允许上限 %3。").arg(paramName, trimmedVal, p.maxValue);
                        if (outError) *outError = msg;
                        return false;
                    }
                }
                p.currentValue = (p.valueType == QLatin1String("Integer"))
                    ? QString::number(std::llround(num))
                    : QString::number(num, 'g', 12);
            } else {
                p.currentValue = trimmedVal;
            }

            persistPackageToRecord();
            rebuildParamTable();
            refreshSummaryLabel();
            return true;
        }
        if (outError)
            *outError = QStringLiteral("未找到名为 %1 的一维模型参数。").arg(paramName);
        return false;
    }

    int mMotionElectroImportPanel::extractNativeMechatronicParameters()
    {
        int mid = 0;
        ModelData::mModelData* md = activeModelData(&mid);
        if (!md)
            return 0;
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(mid);
        MxMotionExt::syncRecordToDocument(md, rec);
        MxMotionExt::OneDimModelPackage extracted;
        MxMotionExt::MotionOneDimModelBridge::extractNativeOneDimParametersFromDocument(rec.extDoc, extracted);
        extracted.autoSyncToSolver = m_chkAutoSync ? m_chkAutoSync->isChecked() : true;
        m_package = std::move(extracted);
        if (m_data) {
            m_data->setPlatform(QStringLiteral("MxSim 机电一维回路"));
            if (m_edtPlatform) m_edtPlatform->setText(m_data->getPlatform());
        }
        persistPackageToRecord();
        rebuildParamTable();
        rebuildPortTables();
        refreshSummaryLabel();
        return m_package.parameters.size();
    }

    int mMotionElectroImportPanel::writeBackOverridesToThreeDimModel(QStringList* outLogs)
    {
        int mid = 0;
        ModelData::mModelData* md = activeModelData(&mid);
        if (!md)
            return 0;
        persistPackageToRecord();
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(mid);
        QStringList logs;
        const int applied = MxMotionExt::MotionOneDimModelBridge::writeBackPackageToRecord(md, rec, m_package, &logs);
        m_data = (m_currentId >= 0) ? rec.electroImports.getData(m_currentId) : nullptr;
        if (outLogs)
            *outLogs = logs;
        if (applied > 0) {
            postOutputLog(QStringLiteral("[一维参数写回三维] 已将 %1 项一维模型参数写回三维机电实体（%2）。")
                              .arg(applied)
                              .arg(logs.mid(0, 4).join(QStringLiteral("；"))),
                          false);
        }
        return applied;
    }

    void mMotionElectroImportPanel::slot_browseModelFile()
    {
        const QString fn = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("选择一维仿真模型或参数文件"),
            QString(),
            QStringLiteral("1D Models & Parameter Decks (*.fmu *.xml *.json *.m *.slx *.mdl);;FMU Packages (*.fmu);;FMI XML (*.xml);;Parameter Cards (*.json *.m);;All Files (*)"));
        if (!fn.isEmpty())
            loadModelFileAndParse(fn);
    }

    void mMotionElectroImportPanel::slot_browseHeaderFile()
    {
        const QString fn = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("选择一维模型参数头文件"),
            QString(),
            QStringLiteral("Header Files (*.h *.hpp);;All Files (*)"));
        if (!fn.isEmpty()) {
            m_edtHeaderFile->setText(fn);
            if (m_data)
                m_data->setHeaderFile(fn);
            persistPackageToRecord();
            if (m_package.parameters.isEmpty())
                loadModelFileAndParse(fn);
        }
    }

    void mMotionElectroImportPanel::slot_coSimTypeChanged(int)
    {
        refreshHeaderFileVisibility();
        const QString plat = m_cmbCoSimType->currentText();
        if (m_edtPlatform && m_edtPlatform->text().trimmed().isEmpty())
            m_edtPlatform->setText(plat);
        if (m_data) {
            m_data->setCoSimType(static_cast<CoSimType>(m_cmbCoSimType->currentData().toInt()));
            m_data->setPlatform(m_edtPlatform->text().trimmed().isEmpty() ? plat : m_edtPlatform->text().trimmed());
            persistPackageToRecord();
            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionElectroImportSig(false, m_data->getId());
        }
    }

    void mMotionElectroImportPanel::slot_parseCurrentModelFile()
    {
        const QString path = m_edtModelFile ? m_edtModelFile->text().trimmed() : QString();
        if (path.isEmpty()) {
            slot_browseModelFile();
            return;
        }
        loadModelFileAndParse(path);
    }

    void mMotionElectroImportPanel::slot_extractNativeParameters()
    {
        const int count = extractNativeMechatronicParameters();
        if (count > 0) {
            postOutputLog(QStringLiteral("[一维参数审查] 已从当前三维模型提取 %1 项机电液与控制参数。").arg(count), false);
        } else {
            postOutputLog(QStringLiteral("当前三维模型尚未创建伺服电机、逆变器、直流电源、PID 控制器或弹簧/齿轮元件。"), true);
        }
    }

    void mMotionElectroImportPanel::slot_autoBindParameters()
    {
        int mid = 0;
        ModelData::mModelData* md = activeModelData(&mid);
        if (!md)
            return;
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(mid);
        MxMotionExt::syncRecordToDocument(md, rec);
        const int bound = MxMotionExt::MotionOneDimModelBridge::autoBindOneDimParametersToDocument(m_package, rec.extDoc, false);
        persistPackageToRecord();
        rebuildParamTable();
        refreshSummaryLabel();
        postOutputLog(QStringLiteral("[一维参数映射] 已完成语义匹配，当前共有 %1 项参数绑定至三维实体。").arg(bound), false);
    }

    void mMotionElectroImportPanel::slot_paramCellChanged(int row, int column)
    {
        if (m_updatingTables || column != 1 || row < 0 || row >= m_visibleParamIndices.size())
            return;
        const int idx = m_visibleParamIndices[row];
        if (idx < 0 || idx >= m_package.parameters.size())
            return;
        auto* cell = m_tableParams->item(row, 1);
        if (!cell)
            return;

        const QString paramName = m_package.parameters[idx].name;
        QString err;
        if (!setParameterOverrideValue(paramName, cell->text(), &err)) {
            postOutputLog(err, true);
            rebuildParamTable();
        }
    }

    void mMotionElectroImportPanel::slot_paramCellDoubleClicked(int row, int column)
    {
        if (column != 4 || row < 0 || row >= m_visibleParamIndices.size())
            return;
        const int idx = m_visibleParamIndices[row];
        if (idx < 0 || idx >= m_package.parameters.size())
            return;

        int mid = 0;
        ModelData::mModelData* md = activeModelData(&mid);
        if (!md)
            return;
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(mid);
        MxMotionExt::syncRecordToDocument(md, rec);
        const auto targets = MxMotionExt::MotionOneDimModelBridge::availableThreeDimParameterTargets(rec.extDoc);

        QStringList items;
        QStringList keys;
        items.append(QStringLiteral("<不绑定三维实体>"));
        keys.append(QString());
        int currentIdx = 0;
        for (const auto& t : targets) {
            if (t.bindingKey == m_package.parameters[idx].targetBinding)
                currentIdx = items.size();
            items.append(QStringLiteral("%1  [%2]").arg(t.displayLabel, t.bindingKey));
            keys.append(t.bindingKey);
        }

        bool ok = false;
        const QString picked = QInputDialog::getItem(
            this,
            QStringLiteral("绑定三维机电参数"),
            QStringLiteral("为参数 %1 选择联动的三维模型目标属性：").arg(m_package.parameters[idx].name),
            items,
            currentIdx,
            false,
            &ok);
        if (!ok)
            return;
        const int sel = items.indexOf(picked);
        if (sel >= 0 && sel < keys.size()) {
            m_package.parameters[idx].targetBinding = keys[sel];
            persistPackageToRecord();
            rebuildParamTable();
            refreshSummaryLabel();
        }
    }

    void mMotionElectroImportPanel::slot_resetSelectedParams()
    {
        if (!m_tableParams)
            return;
        const auto selRows = m_tableParams->selectionModel() ? m_tableParams->selectionModel()->selectedRows() : QModelIndexList{};
        bool anyReset = false;
        for (const auto& mi : selRows) {
            const int r = mi.row();
            if (r >= 0 && r < m_visibleParamIndices.size()) {
                auto& p = m_package.parameters[m_visibleParamIndices[r]];
                if (p.isOverridden()) {
                    p.currentValue = p.defaultValue;
                    anyReset = true;
                }
            }
        }
        if (anyReset) {
            persistPackageToRecord();
            rebuildParamTable();
            refreshSummaryLabel();
        }
    }

    void mMotionElectroImportPanel::slot_resetAllParams()
    {
        bool anyReset = false;
        for (auto& p : m_package.parameters) {
            if (p.isOverridden()) {
                p.currentValue = p.defaultValue;
                anyReset = true;
            }
        }
        if (anyReset) {
            persistPackageToRecord();
            rebuildParamTable();
            refreshSummaryLabel();
            postOutputLog(QStringLiteral("[一维参数审查] 已将全部参数恢复为一维模型初始默认值。"), false);
        }
    }

    void mMotionElectroImportPanel::slot_addCustomParam()
    {
        MxMotionExt::OneDimParameterItem item;
        item.name = QStringLiteral("custom.param_%1").arg(m_package.parameters.size() + 1);
        item.valueType = QStringLiteral("Real");
        item.defaultValue = QStringLiteral("1.0");
        item.currentValue = QStringLiteral("1.0");
        item.category = QStringLiteral("其他参数");
        item.description = QStringLiteral("用户新增一维参数");
        m_package.parameters.append(item);
        persistPackageToRecord();
        rebuildParamTable();
        refreshSummaryLabel();
    }

    void mMotionElectroImportPanel::slot_writeBackToThreeDim()
    {
        writeBackOverridesToThreeDimModel();
    }

    void mMotionElectroImportPanel::slot_exportParameters()
    {
        const QString defaultName = (m_package.modelName.isEmpty() ? QStringLiteral("model_1d_overrides") : m_package.modelName)
                                  + QStringLiteral("_updated.fmu");
        const QString fn = QFileDialog::getSaveFileName(
            this,
            QStringLiteral("导出一维模型参数"),
            defaultName,
            QStringLiteral("Updated FMU Package (*.fmu);;FMI 2.0 modelDescription (*.xml);;1D Parameter Override Card (*.json)"));
        if (fn.isEmpty())
            return;
        QString err;
        if (MxMotionExt::MotionOneDimModelBridge::exportOneDimModelParameters(
                m_package, m_edtModelFile ? m_edtModelFile->text() : QString(), fn, err)) {
            postOutputLog(QStringLiteral("[一维参数导出] 已成功导出更新后的一维模型参数文件：%1").arg(fn), false);
        } else {
            postOutputLog(err, true);
        }
    }

    void mMotionElectroImportPanel::slot_openWideInspectorDialog()
    {
        mFramelessDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("一维模型参数三维联动审查与编辑 — %1")
                               .arg(m_package.modelName.isEmpty() ? QStringLiteral("一维联合子系统") : m_package.modelName));

        QVBoxLayout* vlay = new QVBoxLayout();
        const int inset = UiMetrics::windowInset();
        vlay->setContentsMargins(inset, inset, inset, inset);
        vlay->setSpacing(UiMetrics::rowGap());

        QLabel* banner = new QLabel(m_lblSummary ? m_lblSummary->text() : QString(), &dlg);
        banner->setStyleSheet(QStringLiteral(
            "QLabel { background-color: %1; color: %2; border: 1px solid %3; padding: 5px 8px; }")
            .arg(UiPalette::headerHex(), UiPalette::textHex(), UiPalette::borderHex()));
        vlay->addWidget(banner);

        QTableWidget* wideTbl = new QTableWidget(m_package.parameters.size(), 7, &dlg);
        wideTbl->setStyleSheet(panelTableQss());
        wideTbl->setHorizontalHeaderLabels({
            QStringLiteral("参数名称"),
            QStringLiteral("学科类别"),
            QStringLiteral("当前值"),
            QStringLiteral("模型默认值"),
            QStringLiteral("单位"),
            QStringLiteral("三维机电联动绑定"),
            QStringLiteral("物理说明与范围")
        });
        wideTbl->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        wideTbl->horizontalHeader()->setStretchLastSection(true);
        wideTbl->setColumnWidth(0, 150);
        wideTbl->setColumnWidth(1, 95);
        wideTbl->setColumnWidth(2, 95);
        wideTbl->setColumnWidth(3, 85);
        wideTbl->setColumnWidth(4, 65);
        wideTbl->setColumnWidth(5, 175);

        auto populateWide = [&]() {
            QSignalBlocker b(wideTbl);
            const QColor focusCol(UiPalette::focusHex());
            for (int i = 0; i < m_package.parameters.size(); ++i) {
                const auto& p = m_package.parameters[i];
                const bool ov = p.isOverridden();
                auto mkRo = [&](const QString& txt) {
                    auto* it = new QTableWidgetItem(txt);
                    it->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                    return it;
                };
                auto* itNm = mkRo(ov ? (p.name + QStringLiteral(" [已修改]")) : p.name);
                if (ov) itNm->setForeground(focusCol);
                wideTbl->setItem(i, 0, itNm);
                wideTbl->setItem(i, 1, mkRo(p.category));

                auto* itVal = new QTableWidgetItem(p.currentValue);
                itVal->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable);
                if (ov) itVal->setForeground(focusCol);
                wideTbl->setItem(i, 2, itVal);

                wideTbl->setItem(i, 3, mkRo(p.defaultValue));
                wideTbl->setItem(i, 4, mkRo(p.unit));
                wideTbl->setItem(i, 5, mkRo(p.targetBinding.isEmpty() ? QStringLiteral("-") : p.targetBinding));
                QString desc = p.description;
                if (!p.minValue.isEmpty() || !p.maxValue.isEmpty())
                    desc += QStringLiteral(" [%1..%2]").arg(p.minValue, p.maxValue);
                wideTbl->setItem(i, 6, mkRo(desc));
            }
            if (m_lblSummary)
                banner->setText(m_lblSummary->text());
        };
        populateWide();

        connect(wideTbl, &QTableWidget::cellChanged, &dlg, [&](int r, int c) {
            if (c != 2 || r < 0 || r >= m_package.parameters.size())
                return;
            if (auto* it = wideTbl->item(r, 2)) {
                QString err;
                if (!setParameterOverrideValue(m_package.parameters[r].name, it->text(), &err))
                    postOutputLog(err, true);
                populateWide();
            }
        });
        vlay->addWidget(wideTbl, 1);

        QHBoxLayout* btnRow = new QHBoxLayout();
        QPushButton* btnSync = new QPushButton(QStringLiteral("写回三维实体"), &dlg);
        QPushButton* btnClose = new QPushButton(QStringLiteral("完成并关闭"), &dlg);
        styleActionBtn(btnSync, false, 96);
        styleActionBtn(btnClose, true, 96);
        connect(btnSync, &QPushButton::clicked, &dlg, [&]() { writeBackOverridesToThreeDimModel(); });
        connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);
        btnRow->addStretch(1);
        btnRow->addWidget(btnSync);
        btnRow->addWidget(btnClose);
        vlay->addLayout(btnRow);

        dlg.setExternalLayout(vlay, true);
        dlg.resize(860, 520);
        dlg.exec();
    }

    void mMotionElectroImportPanel::slot_inputPortCellChanged(int row, int column)
    {
        if (m_updatingTables || row < 0 || row >= m_package.inputPorts.size())
            return;
        auto* cell = m_tableInputPorts->item(row, column);
        if (!cell) return;
        if (column == 0) m_package.inputPorts[row].name = cell->text().trimmed();
        else if (column == 2) m_package.inputPorts[row].motionBinding = cell->text().trimmed();
        else if (column == 3) m_package.inputPorts[row].description = cell->text().trimmed();
        persistPackageToRecord();
    }

    void mMotionElectroImportPanel::slot_outputPortCellChanged(int row, int column)
    {
        if (m_updatingTables || row < 0 || row >= m_package.outputPorts.size())
            return;
        auto* cell = m_tableOutputPorts->item(row, column);
        if (!cell) return;
        if (column == 0) m_package.outputPorts[row].name = cell->text().trimmed();
        else if (column == 2) m_package.outputPorts[row].motionBinding = cell->text().trimmed();
        else if (column == 3) m_package.outputPorts[row].description = cell->text().trimmed();
        persistPackageToRecord();
    }

    void mMotionElectroImportPanel::slot_addPortRow()
    {
        const bool isOutput = m_tabPorts && m_tabPorts->currentIndex() == 1;
        MxMotionExt::OneDimPortItem p;
        p.causality = isOutput ? QStringLiteral("output") : QStringLiteral("input");
        p.name = QStringLiteral("%1_%2")
                     .arg(isOutput ? QStringLiteral("y") : QStringLiteral("u"))
                     .arg((isOutput ? m_package.outputPorts.size() : m_package.inputPorts.size()) + 1);
        p.dataType = QStringLiteral("Real");
        if (isOutput) m_package.outputPorts.append(p);
        else m_package.inputPorts.append(p);
        persistPackageToRecord();
        rebuildPortTables();
        refreshSummaryLabel();
    }

    void mMotionElectroImportPanel::slot_removePortRow()
    {
        const bool isOutput = m_tabPorts && m_tabPorts->currentIndex() == 1;
        QTableWidget* tbl = isOutput ? m_tableOutputPorts : m_tableInputPorts;
        if (!tbl || tbl->currentRow() < 0)
            return;
        const int r = tbl->currentRow();
        if (isOutput && r < m_package.outputPorts.size())
            m_package.outputPorts.removeAt(r);
        else if (!isOutput && r < m_package.inputPorts.size())
            m_package.inputPorts.removeAt(r);
        persistPackageToRecord();
        rebuildPortTables();
        refreshSummaryLabel();
    }
}
