#pragma execution_character_set("utf-8")

#include "mMotionElectroImportPanel.h"
#include "MotionJsonBridge.h"
#include "MxNativeParameterBinding.h"
#include "MxParameterMatch.h"
#include "NativePhysicalInput.h"
#include <QMap>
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
#include "MotionParameterPicker.h"
#include "MxMateJointRules.h"
#include "MxParameterValue.h"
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
                    .arg(qMax(1,h-2))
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
                    .arg(qMax(1,h-2))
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
        QMap<QString,MotionOcc::ThreeDimParamTarget> parameterTargets() {
            QMap<QString,MotionOcc::ThreeDimParamTarget> out;
            if(auto* md=activeModelData()){
                auto& rec=MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
                QMap<QString,QMap<int,QString>> names;
                for(auto target:MotionOcc::collectThreeDimParameterTargets(rec.extDoc)){
                    const auto group=target.bindingKey.section(':',0,0);
                    const auto id=target.bindingKey.section(':',1,1).toInt();
                    if(!names.contains(group))
                        names[group]=MxMateJoints::objectLabels(rec.extDoc.collection(group),MotionParameterUi::kindName(target.bindingKey));
                    const auto label=names.value(group).value(id,MotionParameterUi::kindName(target.bindingKey));
                    target.displayLabel=label+" · "+MotionParameterUi::fieldLabel(target);
                    out.insert(target.bindingKey,target);
                }
            }
            return out;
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


        m_cmbCoSimType = new QComboBox(this);
        m_cmbCoSimType->setObjectName(QStringLiteral("mxElectroCoSimTypeCombo"));
        m_cmbCoSimType->addItem(QStringLiteral("FMU 联合模型"), static_cast<int>(CoSimType::FMU));
        m_cmbCoSimType->addItem(QStringLiteral("机电一维模型"), static_cast<int>(CoSimType::Mechatronics));
        m_cmbCoSimType->addItem(QStringLiteral("外部控制模型"), static_cast<int>(CoSimType::Simulink));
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
        m_edtModelFile->setPlaceholderText(QStringLiteral("选择文件"));
        m_edtModelFile->setToolTip(QStringLiteral("一维模型文件（.fmu、.xml、.json、.m）"));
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

        m_chkAutoSync = new QCheckBox(QStringLiteral("求解前同步已绑定参数"), this);
        m_chkAutoSync->setObjectName(QStringLiteral("mxElectroAutoSyncChk"));
        m_chkAutoSync->setChecked(true);
        m_chkAutoSync->setToolTip("仅在求解副本中应用映射值。要修改原始参数，请使用写回模型。");

        m_lblSummary = new QLabel(QStringLiteral("尚未加载一维模型参数"), this);
        m_lblSummary->setToolTip(QStringLiteral("可导入 .fmu / .xml / .json 一维模型文件，或直接提取当前三维机电参数"));
        m_lblSummary->setObjectName(QStringLiteral("mxElectroSummaryLabel"));
        m_lblSummary->setWordWrap(true);
        m_lblSummary->setStyleSheet(QStringLiteral(
            "QLabel { background-color: %1; color: %2; border: 1px solid %3; padding: 4px 6px; }")
            .arg(UiPalette::headerHex(), UiPalette::textHex(), UiPalette::borderHex()));
        foldBasic->setObjectName("mxImportSource");

        m_mainLayout->addWidget(foldBasic);

        // ==================== 2. 一维参数 ====================
        FoldSection* foldParams = new FoldSection(QStringLiteral("一维参数"), this);
        foldParams->addRow(m_chkAutoSync);
        foldParams->addRow(m_lblSummary);

        m_edtParamSearch = new QLineEdit(this);
        m_edtParamSearch->setObjectName(QStringLiteral("mxElectroParamSearchEdit"));
        m_edtParamSearch->setClearButtonEnabled(true);
        m_edtParamSearch->setPlaceholderText(QStringLiteral("搜索参数、单位或目标"));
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
        m_targetPicker=new MotionParameterUi::Picker(this,"mxBindingPreview");
        foldParams->addRow(m_targetPicker);
        m_targetPicker->relayout=[foldParams]{foldParams->refreshLayout();};
        connect(m_tableParams,&QTableWidget::cellClicked,m_targetPicker,[this](int,int){
            m_targetPicker->revealSummary();
        });
        m_targetPicker->change=[this](const QString& next){
            const int idx=m_visibleParamIndices.value(m_tableParams->currentRow(),-1);
            if(idx<0 || idx>=m_package.parameters.size())return;
            m_package.parameters[idx].targetBinding=next;
            persistPackageToRecord();
            rebuildParamTable();
            refreshSummaryLabel();
        };
        connect(m_tableParams,&QTableWidget::currentCellChanged,this,[this](int row,int,int,int){
            if(!m_updatingTables)refreshTarget(row);
        });

        QHBoxLayout* layParamAct1 = new QHBoxLayout();
        layParamAct1->setContentsMargins(0, 0, 0, 0);
        layParamAct1->setSpacing(UiMetrics::choiceGap());
        m_btnResetSelected = new QPushButton(QStringLiteral("重置选中"), this);
        m_btnResetSelected->setObjectName(QStringLiteral("mxElectroResetSelectedBtn"));
        m_btnResetAll = new QPushButton(QStringLiteral("全部默认"), this);
        m_btnResetAll->setObjectName(QStringLiteral("mxElectroResetAllBtn"));
        m_btnAddParam = new QPushButton(QStringLiteral("新增参数"), this);
        m_btnAddParam->setObjectName(QStringLiteral("mxElectroAddParamBtn"));
        styleActionBtn(m_btnResetSelected, false, 52);
        styleActionBtn(m_btnResetAll, false, 52);
        styleActionBtn(m_btnAddParam, false, 52);
        layParamAct1->addWidget(m_btnResetSelected, 1);
        layParamAct1->addWidget(m_btnResetAll, 1);
        layParamAct1->addWidget(m_btnAddParam, 1);
        foldParams->addRow(layParamAct1);

        QHBoxLayout* layParamAct2 = new QHBoxLayout();
        layParamAct2->setContentsMargins(0, 0, 0, 0);
        layParamAct2->setSpacing(UiMetrics::choiceGap());
        m_btnWriteBack3D = new QPushButton(QStringLiteral("写回模型"), this);
        m_btnWriteBack3D->setObjectName(QStringLiteral("mxElectroWriteBackBtn"));
        m_btnWriteBack3D->setToolTip(QStringLiteral("将已绑定参数的换算值写回三维实体。整批通过检查后生效，可撤销。"));
        m_btnExportParams = new QPushButton(QStringLiteral("导出…"), this);
        m_btnExportParams->setObjectName(QStringLiteral("mxElectroExportBtn"));
        m_btnExportParams->setToolTip(QStringLiteral("JSON 保存参数及三维绑定。XML 与压缩说明仅保存参数和端口定义，不含可执行模型。"));
        m_btnPopoutInspector = new QPushButton(QStringLiteral("展开…"), this);
        m_btnPopoutInspector->setObjectName(QStringLiteral("mxElectroPopoutBtn"));
        m_btnPopoutInspector->setToolTip("查看全部参数、三维目标及换算结果，双击当前值可编辑。");
        styleActionBtn(m_btnWriteBack3D, true, 62);
        styleActionBtn(m_btnExportParams, false, 52);
        styleActionBtn(m_btnPopoutInspector, false, 48);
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
        m_btnRemovePort = new QPushButton(QStringLiteral("删除选中"), this);
        MotionParameterUi::observePortSelection(m_tabPorts,m_btnAddPort,m_btnRemovePort);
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
            QStringLiteral("源单位"),
            QStringLiteral("三维值")
        });
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        MotionParameterUi::fitColumns(table);
        table->setMinimumHeight(7*UiMetrics::controlHeight()+6);
    }

    void mMotionElectroImportPanel::setupPortTable(QTableWidget* table)
    {
        table->setStyleSheet(panelTableQss());
        MotionParameterUi::configurePorts(table);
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

        if(auto* source=findChild<FoldSection*>("mxImportSource"))
            MotionParameterUi::fitSource(source,m_tableParams,m_btnPopoutInspector);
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
            m_lblSummary->setText(QStringLiteral("尚未加载一维模型参数"));
            return;
        }
        int boundCount = 0;
        for (const auto& p : m_package.parameters) {
            if (!p.targetBinding.trimmed().isEmpty())
                ++boundCount;
        }
        m_lblSummary->setText(QString("共 %1 项参数，已绑定 %2 项，已修改 %3 项。输入 %4 路，输出 %5 路。")
            .arg(m_package.parameters.size()).arg(boundCount).arg(m_package.overriddenCount())
            .arg(m_package.inputPorts.size()).arg(m_package.outputPorts.size()));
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

        const auto targets=parameterTargets();
        QMap<QString,QString> claimed;
        QSet<QString> duplicate;
        for(const auto& p:m_package.parameters){
            const auto key=MotionOcc::parameterBindingKey(p.targetBinding);
            if(!key.isEmpty() && claimed.contains(key))duplicate.insert(key);
            claimed[key]=p.name;
        }
        int firstError=-1;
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
                                         p.targetBinding.isEmpty() ? QStringLiteral("未绑定") : p.targetBinding,
                                         p.description.isEmpty() ? QStringLiteral("-") : p.description);

            auto* itName = new QTableWidgetItem(overridden ? (p.name + QStringLiteral(" *")) : p.name);
            itName->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            itName->setToolTip(tip + QStringLiteral("\n双击参数名可选择绑定目标。"));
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
            itUnit->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable);
            itUnit->setToolTip("修改源单位声明时保留输入数字。需要换算时，在当前值中输入带单位的数值。\n"+tip);

            const auto key=MotionOcc::parameterBindingKey(p.targetBinding);
            const auto aim=targets.value(key);
            auto conversion=MotionOcc::previewBoundParameter(aim,p.currentValue,p.unit);
            if(duplicate.contains(key)){
                conversion.error="同一个三维参数只能绑定一个来源。";
                conversion.valid=false;
            }
            auto* itBind=new QTableWidgetItem;
            itBind->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            QString info;
            if(key.isEmpty()){
                itBind->setText("未绑定");
                info=p.name+" 未绑定";
            }else if(!conversion.valid){
                itBind->setText("检查绑定");
                info=p.name+"  "+conversion.error;
                itBind->setForeground(QColor(UiPalette::errorHex()));
                if(firstError<0)firstError=r;
            }else{
                itBind->setText(QString::number(conversion.value,'g',9)+' '+aim.unit);
                info=aim.displayLabel+'\n'+conversion.summary;
            }
            itBind->setToolTip(info+"\n双击参数名可更改绑定目标。");
            itBind->setData(Qt::UserRole,info);
            if(!key.isEmpty() && !conversion.valid) {
                itCur->setForeground(QColor(UiPalette::errorHex()));
                itUnit->setForeground(QColor(UiPalette::errorHex()));
            }
            itCur->setToolTip(info+'\n'+tip);
            m_tableParams->setItem(r, 0, itName);
            m_tableParams->setItem(r, 1, itCur);
            m_tableParams->setItem(r, 2, itDef);
            m_tableParams->setItem(r, 3, itUnit);
            m_tableParams->setItem(r, 4, itBind);
        }

        int row=m_tableParams->currentRow();
        if(row<0 && m_tableParams->rowCount()) {
            row=firstError>=0?firstError:0;
            m_tableParams->setCurrentCell(row,1);
        }
        m_updatingTables = false;
        refreshTarget(row);
    }

    void mMotionElectroImportPanel::refreshTarget(int row)
    {
        const int idx=m_visibleParamIndices.value(row,-1);
        if(idx<0 || idx>=m_package.parameters.size()) {
            m_targetPicker->reset();
            return;
        }
        const auto& item=m_package.parameters[idx];
        MotionParameterUi::Claims occupied;
        if(auto* md=activeModelData()){
            const auto& rec=MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
            occupied=MotionOcc::ParameterExchange::activeSources(rec.extDoc,m_currentId);
        }
        for(int i=0;i<m_package.parameters.size();++i)if(i!=idx){
            const auto& p=m_package.parameters[i];
            if(!p.targetBinding.isEmpty())occupied.insert(MotionOcc::parameterBindingKey(p.targetBinding),p.name);
        }
        m_targetPicker->select(item.name,item.currentValue,item.unit,MotionOcc::parameterBindingKey(item.targetBinding),
                               parameterTargets(),occupied);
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
                MotionParameterUi::fillPort(tbl,r,pt.name,pt.unit,pt.motionBinding,pt.description,pt.dataType);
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
        MotionOcc::ParameterExchange::SourcePolicy policy;
        if (!MxMotionExt::MotionOneDimModelBridge::parseOneDimModelFile(resolvedPath, parsed, parseErr, policy)) {
            if (outError) *outError = parseErr;
            postOutputLog(parseErr, true);
            return false;
        }

        // 显式重读文件必须使用新源值和声明的单位，同名不能证明是上一次绑定的实体。
        if (m_chkAutoSync) {
            if(!policy.syncDeclared)parsed.autoSyncToSolver=m_chkAutoSync->isChecked();
            const QSignalBlocker guard(m_chkAutoSync);
            m_chkAutoSync->setChecked(parsed.autoSyncToSolver);
        }
        if (md) {
            auto& rec = MxMotionExt::MotionModelStore::instance().ensure(mid);
            MxMotionExt::syncRecordToDocument(md, rec);
            MotionOcc::ParameterExchange::matchTargets(parsed.parameters,rec.extDoc,false,policy,
                MotionOcc::ParameterExchange::activeSources(rec.extDoc,m_currentId));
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
        int index=-1;
        for(int i=0;i<m_package.parameters.size();++i)if(m_package.parameters[i].name==paramName){
            if(index>=0) {
                if(outError)*outError=QStringLiteral("存在同名参数 %1，请在表中选定对应行。").arg(paramName);
                return false;
            }
            index=i;
        }
        if(index<0) {
            if(outError)*outError=QStringLiteral("未找到一维参数 %1。").arg(paramName);
            return false;
        }
        return setParameterAt(index,newValue,outError);
    }

    bool mMotionElectroImportPanel::setParameterAt(int idx,const QString& raw,QString* outError)
    {
        if(idx<0 || idx>=m_package.parameters.size())return false;
        auto& p=m_package.parameters[idx];
        auto value=raw;
        QString why;
        const auto fallback=parameterTargets().value(MotionOcc::parameterBindingKey(p.targetBinding)).unit;
        if(!MotionOcc::ParameterExchange::editedValue(p,value,fallback,why)){
            if(outError)*outError=p.name+"　"+why;
            return false;
        }
        p.currentValue=value;
        persistPackageToRecord();
        rebuildParamTable();
        refreshSummaryLabel();
        return true;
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
        const auto conflict=MotionOcc::ParameterExchange::claimedSource(m_package.parameters,rec.extDoc,m_currentId);
        if(!conflict.isEmpty()){
            if(outLogs)*outLogs<<conflict;
            postOutputLog(conflict,true);
            return -1;
        }
        const int applied = MxMotionExt::MotionOneDimModelBridge::writeBackPackageToRecord(md, rec, m_package, &logs);
        m_data = (m_currentId >= 0) ? rec.electroImports.getData(m_currentId) : nullptr;
        if (outLogs)
            *outLogs = logs;
        if(applied<0){
            const auto why=logs.join("\n");
            if(auto* info=findChild<QLabel*>("mxBindingPreview"))info->setText(why);
            postOutputLog(why,true);
        }else if(applied==0){
            postOutputLog("请先选中参数，再单击选择目标。",true);
        }else if (applied > 0) {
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
            QStringLiteral("一维模型与参数卡 (*.fmu *.xml *.json *.h *.hpp *.m);;FMU (*.fmu);;FMI XML (*.xml);;参数卡 (*.json *.h *.hpp *.m);;所有文件 (*)"));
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
        const int bound = MotionOcc::ParameterExchange::matchTargets(m_package.parameters,rec.extDoc,false,{},
            MotionOcc::ParameterExchange::activeSources(rec.extDoc,m_currentId));
        persistPackageToRecord();
        rebuildParamTable();
        refreshSummaryLabel();
        postOutputLog(QStringLiteral("[一维参数映射] 已完成语义匹配，当前共有 %1 项参数绑定至三维实体。").arg(bound), false);
    }

    void mMotionElectroImportPanel::slot_paramCellChanged(int row, int column)
    {
        if(m_updatingTables || (column!=1 && column!=3))return;
        const int idx=m_visibleParamIndices.value(row,-1);
        const auto* cell=m_tableParams->item(row,column);
        if(!cell || idx<0 || idx>=m_package.parameters.size())return;
        if(column==3) {
            m_package.parameters[idx].unit=cell->text().trimmed();
            persistPackageToRecord();rebuildParamTable();refreshSummaryLabel();
            return;
        }
        QString issue;
        if(!setParameterAt(idx,cell->text(),&issue)){
            postOutputLog(issue,true);
            rebuildParamTable();
        }
    }

    void mMotionElectroImportPanel::slot_paramCellDoubleClicked(int row,int column)
    {
        if((column==0 || column==4) && row>=0 && row<m_visibleParamIndices.size()){
            refreshTarget(row);
            m_targetPicker->openEditor();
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
                                  + QStringLiteral("_params.json");
        const QString fn = QFileDialog::getSaveFileName(
            this,
            QStringLiteral("导出一维模型参数"),
            defaultName,
            QStringLiteral("一维参数覆盖卡 (*.json);;FMI 2.0 参数说明 (*.xml);;压缩参数说明，仅含 XML (*.fmu)"));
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
        dlg.setWindowTitle(QStringLiteral("一维参数"));

        QVBoxLayout* vlay = new QVBoxLayout();
        const int inset = UiMetrics::windowInset();
        vlay->setContentsMargins(inset, inset, inset, inset);
        vlay->setSpacing(UiMetrics::rowGap());

        QLabel* banner = new QLabel(m_lblSummary ? m_lblSummary->text() : QString(), &dlg);
        banner->setStyleSheet(QStringLiteral(
            "QLabel { background-color: %1; color: %2; border: 1px solid %3; padding: 5px 8px; }")
            .arg(UiPalette::headerHex(), UiPalette::textHex(), UiPalette::borderHex()));
        vlay->addWidget(banner);

        QTableWidget* wideTbl = new QTableWidget(m_package.parameters.size(), 8, &dlg);
        wideTbl->setStyleSheet(panelTableQss());
        banner->setTextFormat(Qt::PlainText);
        banner->setWordWrap(true);
        MotionParameterUi::setupInspection(wideTbl);
        auto populateWide = [&]() {
            QSignalBlocker b(wideTbl);
            const auto targets=parameterTargets();
            for (int i=0;i<m_package.parameters.size();++i){
                const auto& p=m_package.parameters[i];
                MotionParameterUi::inspectionRow(wideTbl,i,p,p.isOverridden(),targets);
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
                const bool valid=setParameterAt(r, it->text(), &err);
                populateWide();
                if(!valid){postOutputLog(err,true);banner->setText(err);}
            }
        });
        vlay->addWidget(wideTbl, 1);

        QHBoxLayout* btnRow = new QHBoxLayout();
        QPushButton* btnSync = new QPushButton(QStringLiteral("写回模型"), &dlg);
        QPushButton* btnClose = new QPushButton(QStringLiteral("关闭"), &dlg);
        styleActionBtn(btnSync, false, 96);
        styleActionBtn(btnClose, true, 96);
        connect(btnSync, &QPushButton::clicked, &dlg, [&]() { writeBackOverridesToThreeDimModel(); });
        connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);
        btnRow->addStretch(1);
        btnRow->addWidget(btnSync);
        btnRow->addWidget(btnClose);
        vlay->addLayout(btnRow);

        dlg.setExternalLayout(vlay, true);
        dlg.resize(1040,qBound(310,165+(wideTbl->rowCount()+1)*wideTbl->verticalHeader()->defaultSectionSize(),600));
        dlg.exec();
    }

    void mMotionElectroImportPanel::slot_inputPortCellChanged(int row, int column)
    {
        if (m_updatingTables || row < 0 || row >= m_package.inputPorts.size())
            return;
        auto* cell = m_tableInputPorts->item(row, column);
        if (!cell) return;
        if (column == 0) m_package.inputPorts[row].name = cell->text().trimmed();
        else if (column == 1) m_package.inputPorts[row].unit = cell->text().trimmed();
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
        else if (column == 1) m_package.outputPorts[row].unit = cell->text().trimmed();
        else if (column == 2) m_package.outputPorts[row].motionBinding = cell->text().trimmed();
        else if (column == 3) m_package.outputPorts[row].description = cell->text().trimmed();
        persistPackageToRecord();
    }

    void mMotionElectroImportPanel::slot_addPortRow()
    {
        const bool isOutput = m_tabPorts && m_tabPorts->currentIndex() == 1;
        MxMotionExt::OneDimPortItem p;
        p.causality = isOutput ? QStringLiteral("output") : QStringLiteral("input");
        p.name = MotionOcc::ParameterExchange::newPortName(m_package.inputPorts,m_package.outputPorts,isOutput);
        p.dataType = QStringLiteral("Real");
        if (isOutput) m_package.outputPorts.append(p);
        else m_package.inputPorts.append(p);
        persistPackageToRecord();
        rebuildPortTables();
        MotionParameterUi::selectNewPort(m_tabPorts);
        refreshSummaryLabel();
    }

    void mMotionElectroImportPanel::slot_removePortRow()
    {
        const bool isOutput = m_tabPorts && m_tabPorts->currentIndex() == 1;
        QTableWidget* tbl = isOutput ? m_tableOutputPorts : m_tableInputPorts;
        if (!tbl || tbl->selectionModel()->selectedRows().isEmpty())return;
        const int r=tbl->selectionModel()->selectedRows().first().row();
        if (isOutput && r < m_package.outputPorts.size())
            m_package.outputPorts.removeAt(r);
        else if (!isOutput && r < m_package.inputPorts.size())
            m_package.inputPorts.removeAt(r);
        persistPackageToRecord();
        rebuildPortTables();
        refreshSummaryLabel();
    }
}
