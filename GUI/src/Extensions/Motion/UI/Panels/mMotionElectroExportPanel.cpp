#pragma execution_character_set("utf-8")

#include "mMotionElectroExportPanel.h"

#include "BaseMotionPrepare.h"
#include "MotionPortMapping.h"
#include <limits>
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mAppConfiguration.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mMechGlobalSignals.h"
#include "mModelData.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionElectroExportManager.h"
#include "mMotionRefMap.h"
#include "mMotionScenario.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMatrix4x4>
#include <QMetaObject>
#include <QQuaternion>
#include <QSignalBlocker>
#include <QTabBar>
#include <QVBoxLayout>
#include <QVector3D>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <thread>

using namespace MechMotionData;
using namespace MxFunctions;

namespace MechMainWindow
{
    namespace
    {
        ModelData::mModelData* activeCosimModel(int* outModelId = nullptr)
        {
            auto* mgr = MechPreData::mViewportModelManager::getInstance();
            auto* vm = mgr ? mgr->getCurrentViewportModel() : nullptr;
            ModelData::mModelData* md = vm ? vm->getModelData() : nullptr;
            if (outModelId)
                *outModelId = md ? md->getModelDataID() : 0;
            return md;
        }

        bool isSilentCosimUi()
        {
            return qApp && qApp->property("mxmotion_silent_ui").toBool();
        }

        void logCosimMsg(const QString& msg, bool isErr = false)
        {
            emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(msg, isErr);
        }

        void styleCompactActionButton(QPushButton* btn, bool primary = false, int minW = 36)
        {
            if (!btn)
                return;
            const int h = UiMetrics::controlHeight();
            const int r = UiMetrics::zoneRadius();
            btn->setMinimumHeight(h);
            btn->setMaximumHeight(h);
            btn->setMinimumWidth(minW);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            btn->setProperty("mxBtnNoTheme", true);
            btn->setProperty("mxBtnNoMinCap", true);
            if (primary)
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { width: auto; min-width: 0px; background-color: %1; color: #FFFFFF; border: 1px solid %1; "
                    "border-radius: %2px; padding: 0px 6px; font-weight: 600; min-height: %3px; max-height: %3px; }"
                    "QPushButton:hover { opacity: 0.92; }"
                    "QPushButton:disabled { background-color: %4; color: %5; border-color: %4; }")
                    .arg(UiPalette::focusHex())
                    .arg(r)
                    .arg(h)
                    .arg(UiPalette::borderHex(), UiPalette::disabledHex()));
            }
            else
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { width: auto; min-width: 0px; background-color: %1; color: %2; border: 1px solid %3; "
                    "border-radius: %4px; padding: 0px 4px; min-height: %5px; max-height: %5px; }"
                    "QPushButton:hover { background-color: %6; border-color: %7; }"
                    "QPushButton:disabled { color: %8; border-color: %3; }")
                    .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex())
                    .arg(r)
                    .arg(h)
                    .arg(UiPalette::hoverHex(), UiPalette::focusHex(), UiPalette::disabledHex()));
            }
        }

        QString cosimTableStyleSheet()
        {
            return QStringLiteral(
                "QTableWidget { background-color: %1; color: %2; border: 1px solid %3; border-radius: 0px; gridline-color: %3; }"
                "QHeaderView::section { background-color: %4; color: %2; border: none; border-right: 1px solid %3; "
                "border-bottom: 1px solid %3; padding: 0px 4px; }")
                .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiPalette::headerHex());
        }
    } // namespace

    mMotionElectroExportPanel::mMotionElectroExportPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        setMinimumWidth(48);
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(UiMetrics::rowGap());

        // ==================== 1. 联合仿真配置 ====================
        FoldSection* foldBasic = new FoldSection(QStringLiteral("联合仿真配置"), this);


        m_cmbExportType = new QComboBox(foldBasic);
        m_cmbExportType->addItem(QStringLiteral("控制系统联算"), static_cast<int>(ExportType::PortList));
        m_cmbExportType->addItem(QStringLiteral("信号端口协同映射"), static_cast<int>(ExportType::Signal));
        MxMotionExt::makeComboCompactShrinkable(m_cmbExportType, 4);
        m_cmbExportType->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_cmbExportType->setMinimumWidth(48);
        m_cmbExportType->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldBasic->addRow(new PanelLabel(QStringLiteral("协同模式:")), m_cmbExportType);

        m_cmbScenario = new QComboBox(foldBasic);
        MxMotionExt::makeComboCompactShrinkable(m_cmbScenario, 4);
        m_cmbScenario->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_cmbScenario->setMinimumWidth(48);
        m_cmbScenario->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldBasic->addRow(new PanelLabel(QStringLiteral("求解方案:")), m_cmbScenario);

        m_spbTcpPort = new QSpinBox(foldBasic);
        m_spbTcpPort->setRange(1024, 65535);
        m_spbTcpPort->setValue(50009);
        m_spbTcpPort->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbTcpPort->setMinimumWidth(48);
        m_spbTcpPort->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_spbTcpPort->setToolTip(QStringLiteral("本地或跨机 TCP 步进通信端口（默认 50009）"));
        foldBasic->addRow(new PanelLabel(QStringLiteral("TCP端口:")), m_spbTcpPort);

        m_spbCommStep = new QDoubleSpinBox(foldBasic);
        m_spbCommStep->setRange(1e-5, 10.0);
        m_spbCommStep->setDecimals(5);
        m_spbCommStep->setValue(0.01);
        m_spbCommStep->setSuffix(QStringLiteral(" s"));
        m_spbCommStep->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbCommStep->setMinimumWidth(48);
        m_spbCommStep->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_spbCommStep->setToolTip(QStringLiteral("控制系统 与三维多体每个同步步的数据交换周期"));
        foldBasic->addRow(new PanelLabel(QStringLiteral("通信步长:")), m_spbCommStep);

        m_chkAutoLaunch = new QCheckBox(QStringLiteral("控制系统 连接时自动启动多体求解"), foldBasic);
        m_chkAutoLaunch->setChecked(true);
        m_chkAutoLaunch->setMinimumWidth(48);
        m_chkAutoLaunch->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_chkAutoLaunch->setToolTip(QStringLiteral("勾选后在 控制系统 直接点 Run 即可自动启动后台多体协同求解，无需手动先点监听"));
        foldBasic->addRow(m_chkAutoLaunch);

        m_mainLayout->addWidget(foldBasic);

        // ==================== 2. 输入 / 输出端口映射 ====================
        FoldSection* foldPorts = new FoldSection(QStringLiteral("输入与输出端口"), this);

        auto* toolRowHost = new QWidget(foldPorts);
        toolRowHost->setMinimumWidth(0);
        toolRowHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* toolRow = new QHBoxLayout(toolRowHost);
        toolRow->setContentsMargins(0, 0, 0, 0);
        toolRow->setSpacing(4);
        m_btnAutoDiscover = new QPushButton(QStringLiteral("自动识别"), toolRowHost);
        m_btnAddIn = new QPushButton(QStringLiteral("+输入"), toolRowHost);
        m_btnAddOut = new QPushButton(QStringLiteral("+输出"), toolRowHost);
        m_btnRemovePort = new QPushButton(QStringLiteral("删除"), toolRowHost);
        styleCompactActionButton(m_btnAutoDiscover, false, 36);
        styleCompactActionButton(m_btnAddIn, false, 28);
        styleCompactActionButton(m_btnAddOut, false, 28);
        styleCompactActionButton(m_btnRemovePort, false, 28);
        m_btnAutoDiscover->setToolTip(QStringLiteral("自动扫描模型中的伺服驱动器、电机、运动副驱动及传感器生成默认输入/输出端口"));
        toolRow->addWidget(m_btnAutoDiscover, 2);
        toolRow->addWidget(m_btnAddIn, 1);
        toolRow->addWidget(m_btnAddOut, 1);
        toolRow->addWidget(m_btnRemovePort, 1);
        foldPorts->addRow(toolRowHost);

        m_tabPorts = new QTabWidget(foldPorts);
        m_tabPorts->setUsesScrollButtons(true);
        m_tabPorts->setMinimumWidth(56);
        m_tabPorts->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        if (QTabBar* tb = m_tabPorts->tabBar())
        {
            tb->setUsesScrollButtons(true);
            tb->setExpanding(false);
            tb->setElideMode(Qt::ElideRight);
            tb->setMinimumWidth(40);
            tb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }

        m_tableInputPorts = new QTableWidget(0, 5, m_tabPorts);
        setupPortTable(m_tableInputPorts, true);
        m_tableOutputPorts = new QTableWidget(0, 5, m_tabPorts);
        setupPortTable(m_tableOutputPorts, false);

        m_tabPorts->addTab(m_tableInputPorts, QStringLiteral("输入 u"));
        m_tabPorts->addTab(m_tableOutputPorts, QStringLiteral("输出 y"));
        m_tabPorts->setTabToolTip(0, QStringLiteral("控制输入 u (控制系统 → 三维多体)"));
        m_tabPorts->setTabToolTip(1, QStringLiteral("观测输出 y (三维多体 → 控制系统)"));
        foldPorts->addRow(m_tabPorts);

        m_lblPortSummary = new QLabel(QStringLiteral("未配置端口"), foldPorts);
        m_lblPortSummary->setMinimumWidth(44);
        m_lblPortSummary->setWordWrap(true);
        m_lblPortSummary->setTextFormat(Qt::PlainText);
        m_lblPortSummary->setObjectName("mxPortConversion");
        m_tableInputPorts->setObjectName("mxPortInput");
        m_tableOutputPorts->setObjectName("mxPortOutput");
        connect(m_tabPorts,&QTabWidget::currentChanged,this,[this](int){if(!m_loadingUi)updatePortSummaryLabel();});
        m_lblPortSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblPortSummary->setStyleSheet(QStringLiteral("color: %1;").arg(UiPalette::mutedHex()));
        foldPorts->addRow(m_lblPortSummary);

        m_mainLayout->addWidget(foldPorts);

        // ==================== 3. Simulink 导出与实时协同 ====================
        FoldSection* foldRun = new FoldSection(QStringLiteral("接口导出与实时联算"), this);

        m_btnExportPkg = new QPushButton(QStringLiteral("导出联算接口包…"), foldRun);
        styleCompactActionButton(m_btnExportPkg, true, 48);
        m_btnExportPkg->setToolTip(QStringLiteral("导出控制器接口、端口换算表、端口配置与自动生成 控制系统 子系统框图脚本 (.m)"));
        foldRun->addRow(m_btnExportPkg);

        auto* liveRowHost = new QWidget(foldRun);
        liveRowHost->setMinimumWidth(0);
        liveRowHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* liveRow = new QHBoxLayout(liveRowHost);
        liveRow->setContentsMargins(0, 0, 0, 0);
        liveRow->setSpacing(4);
        m_btnListenLive = new QPushButton(QStringLiteral("启动联合仿真监听"), liveRowHost);
        m_btnLoopbackCheck = new QPushButton(QStringLiteral("本机回环自检"), liveRowHost);
        styleCompactActionButton(m_btnListenLive, false, 44);
        styleCompactActionButton(m_btnLoopbackCheck, false, 40);
        m_btnListenLive->setToolTip(QStringLiteral("启动本地 TCP 协同服务，等待 外部控制器 连接并在三维视口实时驱动机构运动"));
        m_btnLoopbackCheck->setToolTip(QStringLiteral("使用本机控制器，内置数字控制器通过真实 TCP 端口与三维求解器完成闭环联调验证"));
        liveRow->addWidget(m_btnListenLive, 3);
        liveRow->addWidget(m_btnLoopbackCheck, 2);
        foldRun->addRow(liveRowHost);

        m_barProgress = new QProgressBar(foldRun);
        m_barProgress->setRange(0, 100);
        m_barProgress->setValue(0);
        m_barProgress->setFixedHeight(14);
        m_barProgress->setMinimumWidth(48);
        m_barProgress->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_barProgress->setVisible(false);
        foldRun->addRow(m_barProgress);

        m_lblLiveStatus = new QLabel(QStringLiteral("就绪"), foldRun);
        m_lblLiveStatus->setWordWrap(true);
        m_lblLiveStatus->setMinimumWidth(44);
        m_lblLiveStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblLiveStatus->setStyleSheet(QStringLiteral("color: %1;").arg(UiPalette::mutedHex()));
        foldRun->addRow(m_lblLiveStatus);

        m_mainLayout->addWidget(foldRun);
        m_mainLayout->addStretch();

        connect(m_btnAutoDiscover, &QPushButton::clicked, this, &mMotionElectroExportPanel::slot_autoDiscoverPorts);
        connect(m_btnAddIn, &QPushButton::clicked, this, &mMotionElectroExportPanel::slot_addInputPort);
        connect(m_btnAddOut, &QPushButton::clicked, this, &mMotionElectroExportPanel::slot_addOutputPort);
        connect(m_btnRemovePort, &QPushButton::clicked, this, &mMotionElectroExportPanel::slot_removeSelectedPort);
        connect(m_btnExportPkg, &QPushButton::clicked, this, &mMotionElectroExportPanel::slot_exportSimulinkPackage);
        connect(m_btnListenLive, &QPushButton::clicked, this, &mMotionElectroExportPanel::slot_toggleLiveTcpListen);
        connect(m_btnLoopbackCheck, &QPushButton::clicked, this, &mMotionElectroExportPanel::slot_runBuiltinLoopbackCheck);
    }

    mMotionElectroExportPanel::~mMotionElectroExportPanel()
    {
        stopActiveCosimSession();
    }

    void mMotionElectroExportPanel::setupPortTable(QTableWidget* table, bool isInput)
    {
        const int rowH = UiMetrics::controlHeight();
        table->setMinimumWidth(72);
        table->setMinimumHeight(148);
        table->setMaximumHeight(210);
        table->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        table->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(rowH);
        table->horizontalHeader()->setFixedHeight(rowH);
        table->horizontalHeader()->setHighlightSections(false);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setStyleSheet(cosimTableStyleSheet());
        table->setHorizontalHeaderLabels(QStringList{
            isInput ? QStringLiteral("输入变量") : QStringLiteral("输出变量"),
            QStringLiteral("绑定三维通道"),
            QStringLiteral("缩放"),
            QStringLiteral("偏移"),
            QStringLiteral("外部单位")
        });
        table->setColumnWidth(0, 86);
        table->setColumnWidth(1, 136);
        table->setColumnWidth(2, 48);
        table->setColumnWidth(3, 48);
        table->setColumnWidth(4, 46);

        connect(table,&QTableWidget::currentCellChanged,this,[this](int,int,int,int){
            if(!m_loadingUi)updatePortSummaryLabel();
        });
        connect(table, &QTableWidget::cellChanged, this, [this](int, int) {
            if (!m_loadingUi)
            {
                updatePortSummaryLabel();
                commitUiToRecord();
            }
        });
    }

    void mMotionElectroExportPanel::rebuildCandidateCaches()
    {
        m_inputCandidates.clear();
        m_outputCandidates.clear();
        ModelData::mModelData* md = activeCosimModel();
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);
        m_inputCandidates = MxMotionExt::MotionSimulinkCosimEngine::discoverInputCandidates(rec.extDoc);
        m_outputCandidates = MxMotionExt::MotionSimulinkCosimEngine::discoverOutputCandidates(rec.extDoc);
    }

    void mMotionElectroExportPanel::refreshScenarioCombo(int preferredScenarioId)
    {
        const QSignalBlocker blk(m_cmbScenario);
        m_cmbScenario->clear();
        ModelData::mModelData* md = activeCosimModel();
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);
        const auto ids = rec.scenarios.getAllIDs();
        int targetId = preferredScenarioId;
        if (targetId <= 0)
            targetId = MxMotionExt::MotionPanelHub::instance()->defaultScenarioId();
        for (int sid : ids)
        {
            const auto* sc = rec.scenarios.getData(sid);
            const QString nm = sc ? sc->getName() : QStringLiteral("求解方案_%1").arg(sid);
            m_cmbScenario->addItem(nm, sid);
        }
        const int idx = m_cmbScenario->findData(targetId);
        if (idx >= 0)
            m_cmbScenario->setCurrentIndex(idx);
        else if (m_cmbScenario->count() > 0)
            m_cmbScenario->setCurrentIndex(0);
    }

    void mMotionElectroExportPanel::populatePortTableRows(QTableWidget* table,
                                                          const QVector<MxMotionExt::CosimPortSpec>& ports,
                                                          bool isInput)
    {
        if (!table)
            return;
        const QSignalBlocker blk(table);
        table->setRowCount(ports.size());
        const auto& cands = isInput ? m_inputCandidates : m_outputCandidates;

        for (int r = 0; r < ports.size(); ++r)
        {
            const auto& p = ports[r];
            auto* nameItem = new QTableWidgetItem(p.portName);
            nameItem->setData(Qt::UserRole, p.initialValue);
            table->setItem(r, 0, nameItem);

            auto* bindCombo = new QComboBox(table);
            MxMotionExt::makeComboCompactShrinkable(bindCombo, 4);
            bindCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            bindCombo->setMinimumWidth(44);
            bindCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            int matchedIdx = -1;
            for (int ci = 0; ci < cands.size(); ++ci)
            {
                bindCombo->addItem(cands[ci].displayLabel, cands[ci].bindingKey);
                bindCombo->setItemData(ci, cands[ci].unit, Qt::UserRole + 1);
                bindCombo->setItemData(ci, cands[ci].suggestedPortName, Qt::UserRole + 2);
                if (cands[ci].bindingKey == p.bindingKey)
                    matchedIdx = ci;
            }
            if (matchedIdx < 0 && !p.bindingKey.isEmpty())
            {
                bindCombo->addItem(p.description.isEmpty() ? p.bindingKey : p.description, p.bindingKey);
                matchedIdx = bindCombo->count() - 1;
            }
            if (matchedIdx >= 0)
                bindCombo->setCurrentIndex(matchedIdx);

            connect(bindCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, table, bindCombo](int idx) {
                if (m_loadingUi || idx < 0)
                    return;
                for (int row = 0; row < table->rowCount(); ++row)
                {
                    if (table->cellWidget(row, 1) == bindCombo)
                    {
                        const QString u = bindCombo->itemData(idx, Qt::UserRole + 1).toString();
                        if (!u.isEmpty())
                        {
                            if (auto* unitIt = table->item(row, 4))
                                unitIt->setText(u);
                        }
                        break;
                    }
                }
                commitUiToRecord();
            });
            table->setCellWidget(r, 1, bindCombo);

            table->setItem(r, 2, new QTableWidgetItem(QString::number(p.scale, 'g', 8)));
            table->setItem(r, 3, new QTableWidgetItem(QString::number(p.offset, 'g', 8)));
            table->setItem(r, 4, new QTableWidgetItem(p.unit));
        }
    }

    QVector<MxMotionExt::CosimPortSpec> mMotionElectroExportPanel::readPortTableRows(const QTableWidget* table, bool isInput) const
    {
        QVector<MxMotionExt::CosimPortSpec> list;
        if (!table)
            return list;
        for (int r = 0; r < table->rowCount(); ++r)
        {
            MxMotionExt::CosimPortSpec p;
            const auto* nameIt = table->item(r, 0);
            const QString fallbackPrefix = isInput ? QStringLiteral("u%1").arg(r + 1) : QStringLiteral("y%1").arg(r + 1);
            p.portName = MxMotionExt::MotionSimulinkCosimEngine::sanitizeMatlabIdentifier(
                nameIt ? nameIt->text() : fallbackPrefix, fallbackPrefix);
            p.initialValue = nameIt ? nameIt->data(Qt::UserRole).toDouble() : 0.0;

            if (const auto* cmb = qobject_cast<const QComboBox*>(table->cellWidget(r, 1)))
            {
                p.bindingKey = cmb->currentData().toString().trimmed();
                p.description = cmb->currentText().trimmed();
            }
            else if (const auto* bindIt = table->item(r, 1))
            {
                p.bindingKey = bindIt->text().trimmed();
            }

            bool okScale = false;
            const double sc = table->item(r, 2) ? table->item(r, 2)->text().toDouble(&okScale) : 1.0;
            p.scale=okScale?sc:std::numeric_limits<double>::quiet_NaN();

            bool okOff = false;
            const double off = table->item(r, 3) ? table->item(r, 3)->text().toDouble(&okOff) : 0.0;
            p.offset=okOff?off:std::numeric_limits<double>::quiet_NaN();

            p.unit = table->item(r, 4) ? table->item(r, 4)->text().trimmed() : QString();
            list.push_back(p);
        }
        return list;
    }

    void mMotionElectroExportPanel::updatePortSummaryLabel()
    {
        if (!m_lblPortSummary)
            return;
        const int nIn = m_tableInputPorts ? m_tableInputPorts->rowCount() : 0;
        const int nOut = m_tableOutputPorts ? m_tableOutputPorts->rowCount() : 0;
        const auto cfg=currentCosimConfig();
        QString summary=QString("输入 %1 路，输出 %2 路。").arg(nIn).arg(nOut);
        auto* model=activeCosimModel();
        if(!model){m_lblPortSummary->setText(summary);return;}
        MxMotionExt::CosimSessionConfig checked;
        QJsonArray ports;QString issue;
        const auto& doc=MxMotionExt::mxMotionRecord(model).extDoc;
        if(!MxMotionExt::buildPortMapping(doc,cfg,checked,ports,issue)){
            m_lblPortSummary->setText(issue);
            m_lblPortSummary->setStyleSheet("color:"+UiPalette::errorHex()+";");
            return;
        }
        m_lblPortSummary->setStyleSheet("color:"+UiPalette::mutedHex()+";");
        const bool input=m_tabPorts->currentIndex()==0;
        auto* table=input?m_tableInputPorts:m_tableOutputPorts;
        if(table && table->rowCount()){
            int index=std::max(0,table->currentRow())+(input?0:nIn);
            const auto p=ports.at(index).toObject();
            const QString from=p[input?"unit":"nativeUnit"].toString();
            const QString to=p[input?"nativeUnit":"unit"].toString();
            const double bias=p["offset"].toDouble();
            summary+=QString("\n%1  %2 → %3\n%4值 = %5值 × %6 %7 %8")
                .arg(p["name"].toString(),from,to,input?"模型":"外部",input?"外部":"模型")
                .arg(p["effectiveScale"].toDouble(),0,'g',10).arg(bias<0?"−":"+").arg(std::abs(bias),0,'g',10);
        }
        m_lblPortSummary->setText(summary);
    }

    MxMotionExt::CosimSessionConfig mMotionElectroExportPanel::currentCosimConfig() const
    {
        MxMotionExt::CosimSessionConfig cfg;
        cfg.name = m_data ? m_data->getName() : QStringLiteral("控制系统_联合仿真");
        cfg.host = QStringLiteral("127.0.0.1");
        cfg.tcpPort = m_spbTcpPort ? m_spbTcpPort->value() : 50009;
        cfg.commStepSec = m_spbCommStep ? m_spbCommStep->value() : 0.01;
        cfg.scenarioId = (m_cmbScenario && m_cmbScenario->currentIndex() >= 0)
            ? m_cmbScenario->currentData().toInt()
            : -1;
        cfg.autoLaunchFromSimulink = m_chkAutoLaunch ? m_chkAutoLaunch->isChecked() : true;
        cfg.inputs = readPortTableRows(m_tableInputPorts, true);
        cfg.outputs = readPortTableRows(m_tableOutputPorts, false);
        return cfg;
    }

    void mMotionElectroExportPanel::applyCosimConfigToUi(const MxMotionExt::CosimSessionConfig& cfg)
    {
        m_loadingUi = true;
        rebuildCandidateCaches();
        refreshScenarioCombo(cfg.scenarioId);

        if (m_spbTcpPort && cfg.tcpPort > 0) m_spbTcpPort->setValue(std::clamp(cfg.tcpPort, 1024, 65535));
        if (m_spbCommStep && cfg.commStepSec > 0.0) m_spbCommStep->setValue(cfg.commStepSec);
        if (m_chkAutoLaunch) m_chkAutoLaunch->setChecked(cfg.autoLaunchFromSimulink);

        populatePortTableRows(m_tableInputPorts, cfg.inputs, true);
        populatePortTableRows(m_tableOutputPorts, cfg.outputs, false);
        updatePortSummaryLabel();
        m_loadingUi = false;
    }

    void mMotionElectroExportPanel::commitUiToRecord()
    {
        if (m_loadingUi || m_currentId < 0)
            return;
        ModelData::mModelData* md = activeCosimModel();
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);
        const auto cfg = currentCosimConfig();
        updatePortSummaryLabel();
        MxMotionExt::CosimSessionConfig converted;QJsonArray ports;QString issue;
        if(!MxMotionExt::buildPortMapping(rec.extDoc,cfg,converted,ports,issue))return;
        MxMotionExt::MotionSimulinkCosimEngine::saveConfigToRecord(md, rec, m_currentId, cfg);
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionElectroExportSig(false, m_currentId);
    }

    void mMotionElectroExportPanel::newElectroExportPanel()
    {
        disconnectSig();
        setEditing(true);

        ModelData::mModelData* md = activeCosimModel();
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);

        const int newId = MxMotionExt::mxMotionModel(md)->getManager<mMotionElectroExportManager>(Physical_MotionElectroExport).createID();
        m_data = new mMotionElectroExport(newId);
        m_data->setName(MxMotionExt::mxMotionModel(md)->createNameByType(Physical_MotionElectroExport, QStringLiteral("控制系统联合仿真")));
        MxMotionExt::mxMotionModel(md)->addPhysicalField<mMotionElectroExport>(m_data);
        m_currentId = newId;

        MxMotionExt::CosimSessionConfig cfg = MxMotionExt::MotionSimulinkCosimEngine::loadConfigFromRecord(md, rec, newId, true);
        cfg.name = m_data->getName();
        applyCosimConfigToUi(cfg);
        MxMotionExt::MotionSimulinkCosimEngine::saveConfigToRecord(md, rec, newId, cfg);

        connectSig();
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionElectroExportSig(true, newId);
    }

    void mMotionElectroExportPanel::editElectroExportPanel(int id)
    {
        disconnectSig();
        setEditing(true);

        ModelData::mModelData* md = activeCosimModel();
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);
        m_data = MxMotionExt::mxMotionModel(md)->getManager<mMotionElectroExportManager>(Physical_MotionElectroExport).getData(id);
        m_currentId = id;

        const auto cfg = MxMotionExt::MotionSimulinkCosimEngine::loadConfigFromRecord(md, rec, id, true);
        applyCosimConfigToUi(cfg);
        connectSig();
    }

    void mMotionElectroExportPanel::onMotionElectroExportDataAboutToBeDestroyed(int id)
    {
        if (id >= 0 && (m_data == nullptr || id != m_data->getId()))
            return;
        m_data = nullptr;
        m_currentId = -1;
    }

    void mMotionElectroExportPanel::uneditElectroExportPanel()
    {
        if (!isEditing())
            return;
        commitUiToRecord();
        setEditing(false);
        m_data = nullptr;
        m_currentId = -1;
        disconnectSig();
    }

    void mMotionElectroExportPanel::connectSig()
    {
        disconnectSig();
        connect(m_cmbExportType, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (m_data && idx >= 0)
                m_data->setExportType(static_cast<ExportType>(m_cmbExportType->itemData(idx).toInt()));
            commitUiToRecord();
        });
        connect(m_cmbScenario, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { commitUiToRecord(); });
        connect(m_spbTcpPort, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { commitUiToRecord(); });
        connect(m_spbCommStep, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { commitUiToRecord(); });
        connect(m_chkAutoLaunch, &QCheckBox::toggled, this, [this](bool) { commitUiToRecord(); });
    }

    void mMotionElectroExportPanel::disconnectSig()
    {
        if (m_cmbExportType) m_cmbExportType->disconnect(this);
        if (m_cmbScenario) m_cmbScenario->disconnect(this);
        if (m_spbTcpPort) m_spbTcpPort->disconnect(this);
        if (m_spbCommStep) m_spbCommStep->disconnect(this);
        if (m_chkAutoLaunch) m_chkAutoLaunch->disconnect(this);
    }

    void mMotionElectroExportPanel::autoDiscoverPorts()
    {
        ModelData::mModelData* md = activeCosimModel();
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);
        auto cfg = currentCosimConfig();
        MxMotionExt::MotionSimulinkCosimEngine::autoPopulateDefaultPorts(rec.extDoc, cfg);
        applyCosimConfigToUi(cfg);
        commitUiToRecord();
    }

    void mMotionElectroExportPanel::slot_autoDiscoverPorts()
    {
        autoDiscoverPorts();
        logCosimMsg(QStringLiteral("[联合仿真] 已根据当前模型自动识别 %1 路输入与 %2 路输出端口。")
                        .arg(m_tableInputPorts->rowCount())
                        .arg(m_tableOutputPorts->rowCount()));
    }

    void mMotionElectroExportPanel::slot_addInputPort()
    {
        rebuildCandidateCaches();
        auto cfg = currentCosimConfig();
        MxMotionExt::CosimPortSpec p;
        const int nextIdx = cfg.inputs.size() + 1;
        if (!m_inputCandidates.isEmpty())
        {
            const auto& c = m_inputCandidates[std::min(nextIdx - 1, m_inputCandidates.size() - 1)];
            p.portName = QStringLiteral("u%1_%2").arg(nextIdx).arg(c.suggestedPortName.mid(2));
            p.bindingKey = c.bindingKey;
            p.unit = c.unit;
            p.initialValue = c.defaultInitialValue;
            p.description = c.displayLabel;
        }
        else
        {
            p.portName = QStringLiteral("u%1_cmd").arg(nextIdx);
        }
        cfg.inputs.push_back(p);
        applyCosimConfigToUi(cfg);
        m_tabPorts->setCurrentIndex(0);
        commitUiToRecord();
    }

    void mMotionElectroExportPanel::slot_addOutputPort()
    {
        rebuildCandidateCaches();
        auto cfg = currentCosimConfig();
        MxMotionExt::CosimPortSpec p;
        const int nextIdx = cfg.outputs.size() + 1;
        if (!m_outputCandidates.isEmpty())
        {
            const auto& c = m_outputCandidates[std::min(nextIdx - 1, m_outputCandidates.size() - 1)];
            p.portName = QStringLiteral("y%1_%2").arg(nextIdx).arg(c.suggestedPortName.mid(2));
            p.bindingKey = c.bindingKey;
            p.unit = c.unit;
            p.description = c.displayLabel;
        }
        else
        {
            p.portName = QStringLiteral("y%1_out").arg(nextIdx);
        }
        cfg.outputs.push_back(p);
        applyCosimConfigToUi(cfg);
        m_tabPorts->setCurrentIndex(1);
        commitUiToRecord();
    }

    void mMotionElectroExportPanel::slot_removeSelectedPort()
    {
        QTableWidget* activeTbl = (m_tabPorts && m_tabPorts->currentIndex() == 1) ? m_tableOutputPorts : m_tableInputPorts;
        if (!activeTbl || activeTbl->rowCount() == 0)
            return;
        int row = activeTbl->currentRow();
        if (row < 0)
            row = activeTbl->rowCount() - 1;
        activeTbl->removeRow(row);
        updatePortSummaryLabel();
        commitUiToRecord();
    }

    bool mMotionElectroExportPanel::exportPackageToDirectory(const QString& targetDir,
                                                             MxMotionExt::SimulinkPackageExportResult* outFiles,
                                                             QString* outError)
    {
        QString localErr;
        QString& err = outError ? *outError : localErr;
        err.clear();

        ModelData::mModelData* md = activeCosimModel();
        if (!md)
        {
            err = QStringLiteral("当前没有活动模型。");
            return false;
        }
        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);

        auto cfg = currentCosimConfig();
        if (cfg.inputs.isEmpty() || cfg.outputs.isEmpty())
        {
            MxMotionExt::MotionSimulinkCosimEngine::autoPopulateDefaultPorts(rec.extDoc, cfg);
            applyCosimConfigToUi(cfg);
        }
        commitUiToRecord();

        MxMotionExt::SimulinkPackageExportResult res;
        const QString exePath = QCoreApplication::applicationFilePath();
        if (!MxMotionExt::MotionSimulinkCosimEngine::exportSimulinkPackage(rec.extDoc, cfg, targetDir, exePath, res, err))
            return false;

        if (m_data)
            m_data->setPortListFile(res.configMPath);
        if (outFiles)
            *outFiles = res;

        logCosimMsg(QStringLiteral("[联合仿真] 已导出 外部控制器 联合仿真工程包至：%1\n"
                                   "  1) 控制系统 自动建模命令：run('%2')\n"
                                   "  2) 外部控制器 命令行闭环测试：run('%3')")
                        .arg(res.exportDir,
                             QDir::fromNativeSeparators(res.builderMPath),
                             QDir::fromNativeSeparators(res.quickTestMPath)));
        return true;
    }

    void mMotionElectroExportPanel::slot_exportSimulinkPackage()
    {
        const QString defaultDir = QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/simulink_cosim");
        QDir().mkpath(defaultDir);
        const QString dir = QFileDialog::getExistingDirectory(
            MxMotionExt::motionDialogParent(this),
            QStringLiteral("选择 外部控制器 联合仿真包导出目录"),
            defaultDir);
        if (dir.trimmed().isEmpty())
            return;

        MxMotionExt::SimulinkPackageExportResult files;
        QString err;
        if (!exportPackageToDirectory(dir, &files, &err))
        {
            logCosimMsg(QStringLiteral("[联合仿真] 导出失败：%1").arg(err), true);
            if (!isSilentCosimUi())
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("联合仿真导出"), err);
            return;
        }

        if (!isSilentCosimUi())
        {
            mFramelessMessageBox::information(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("导出 控制系统联算包成功"),
                QStringLiteral("已生成跨版本免编译 外部控制器 联合仿真工程文件：\n\n"
                               "• 配置文件：%1\n"
                               "• S-Function：%2\n"
                               "• 自动建框图脚本：%3\n"
                               "• 独立多体模型：%4\n\n"
                               "在控制软件中运行 %5 即可一键生成带引脚名的 控制系统 框图并直接点击 Run 联合求解。")
                    .arg(QFileInfo(files.configMPath).fileName(),
                         QFileInfo(files.sfuncMPath).fileName(),
                         QFileInfo(files.builderMPath).fileName(),
                         QFileInfo(files.plantJsonPath).fileName(),
                         QFileInfo(files.builderMPath).fileName()));
        }
    }

    void mMotionElectroExportPanel::applyLiveFrameToViewport(const MotionOcc::RigidFrame& frame)
    {
        if (!getCVM || !getCVM->getModelData() || !getCVM->getPreRenderWidget())
            return;
        auto preRender = getCVM->getPreRenderWidget()->getPreRender();
        if (!preRender)
            return;

        auto& bodyManager = MxMotionExt::mxMotionModel(getCVM->getModelData())
                                ->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
        for (const auto& bs : frame.bodies)
        {
            auto* body = bodyManager.getData(bs.bodyId);
            if (!body)
                continue;
            const QVector3D com0 = body->getCenterOfMass();
            const QVector3D posT(static_cast<float>(bs.positionMm[0]),
                                 static_cast<float>(bs.positionMm[1]),
                                 static_cast<float>(bs.positionMm[2]));
            QQuaternion qT(static_cast<float>(bs.rotation[0]),
                           static_cast<float>(bs.rotation[1]),
                           static_cast<float>(bs.rotation[2]),
                           static_cast<float>(bs.rotation[3]));
            if (qT.lengthSquared() > 1e-12f)
                qT.normalize();

            QMatrix4x4 mat;
            mat.translate(posT);
            mat.rotate(qT);
            mat.translate(-com0);

            glm::mat4 glmMat(1.0f);
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    glmMat[c][r] = mat(r, c);

            for (int partId : mMotionRefMap::getSet(Physical_MotionBody, bs.bodyId, Physical_Part))
                preRender->setModelMat(partId, glmMat);
        }
        preRender->updateModelMatrix();
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionElectroExportPanel::resetViewportBodyTransforms()
    {
        if (!getCVM || !getCVM->getModelData() || !getCVM->getPreRenderWidget())
            return;
        auto preRender = getCVM->getPreRenderWidget()->getPreRender();
        if (!preRender)
            return;
        auto& bodyManager = MxMotionExt::mxMotionModel(getCVM->getModelData())
                                ->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
        for (int bodyId : bodyManager.getAllIDs())
        {
            for (int partId : mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part))
                preRender->setModelMat(partId, glm::mat4(1.0f));
        }
        preRender->updateModelMatrix();
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionElectroExportPanel::stopActiveCosimSession()
    {
        m_cancelRequested.store(true, std::memory_order_relaxed);
        if (m_workerThread && m_workerThread->isRunning())
        {
            m_workerThread->quit();
            m_workerThread->wait(3000);
        }
    }

    void mMotionElectroExportPanel::slot_toggleLiveTcpListen()
    {
        if (m_sessionBusy.load())
        {
            m_lblLiveStatus->setText(QStringLiteral("正在安全中止联合仿真监听..."));
            m_cancelRequested.store(true, std::memory_order_relaxed);
            return;
        }

        int modelId = 0;
        ModelData::mModelData* md = activeCosimModel(&modelId);
        if (!md)
            return;
        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);

        auto cfg = currentCosimConfig();
        if (cfg.inputs.isEmpty() || cfg.outputs.isEmpty())
        {
            MxMotionExt::MotionSimulinkCosimEngine::autoPopulateDefaultPorts(rec.extDoc, cfg);
            applyCosimConfigToUi(cfg);
        }
        commitUiToRecord();

        int scenId = cfg.scenarioId;
        if (scenId <= 0 || !rec.scenarios.getData(scenId))
        {
            const auto sids = rec.scenarios.getAllIDs();
            if (sids.empty())
            {
                logCosimMsg(QStringLiteral("[联合仿真] 当前模型没有求解方案，请先新建求解方案。"), true);
                return;
            }
            scenId = sids.front();
            cfg.scenarioId = scenId;
        }

        MotionOcc::NativeMotionInput prepared;
        QString prepErr;
        if (!MxMotionExt::prepareBaseNativeMotion(md, rec, scenId, prepared, prepErr,
                                                  [](const QString& m) { logCosimMsg(m, false); }))
        {
            logCosimMsg(QStringLiteral("[联合仿真] 前处理检查未通过：%1").arg(prepErr), true);
            if (!isSilentCosimUi())
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("联合仿真前处理"), prepErr);
            return;
        }

        m_sessionBusy.store(true);
        m_cancelRequested.store(false);
        m_btnListenLive->setText(QStringLiteral("停止监听"));
        m_btnExportPkg->setEnabled(false);
        m_btnLoopbackCheck->setEnabled(false);
        m_barProgress->setValue(0);
        m_barProgress->setVisible(true);
        m_lblLiveStatus->setText(QStringLiteral("正在端口 %1 等待 外部控制器 连接...").arg(cfg.tcpPort));
        logCosimMsg(QStringLiteral("[联合仿真] 已在 %1:%2 启动三维实时协同监听，请在控制软件中点击 Run...")
                        .arg(cfg.host).arg(cfg.tcpPort));

        struct LiveCosimWorker final : public QThread
        {
            MotionOcc::NativeMotionInput input;
            MxMotionExt::CosimSessionConfig config;
            MotionOcc::RigidResult result;
            MotionOcc::SolveStatus status = MotionOcc::SolveStatus::Failed;
            QString error;
            MxMotionExt::CosimRuntimeCallbacks cb;
            void run() override
            {
                status = MxMotionExt::MotionSimulinkCosimEngine::runTcpCosimServerSession(input, config, result, error, cb);
            }
        };

        auto* worker = new LiveCosimWorker();
        worker->setParent(this);
        worker->input = std::move(prepared);
        worker->config = cfg;
        auto lastGuiPaintTimer = std::make_shared<QElapsedTimer>();
        lastGuiPaintTimer->start();

        QPointer<mMotionElectroExportPanel> self(this);
        worker->cb.stopRequested = [this]() { return m_cancelRequested.load(std::memory_order_relaxed); };
        worker->cb.onListening = [self](int actualPort) {
            QMetaObject::invokeMethod(self, [self, actualPort]() {
                if (self && self->m_lblLiveStatus)
                    self->m_lblLiveStatus->setText(QStringLiteral("监听就绪 (127.0.0.1:%1)，等待 控制系统 接入...").arg(actualPort));
            }, Qt::QueuedConnection);
        };
        worker->cb.onClientConnected = [self](const QString& peer) {
            QMetaObject::invokeMethod(self, [self, peer]() {
                if (!self) return;
                if (self->m_lblLiveStatus)
                    self->m_lblLiveStatus->setText(QStringLiteral("已连接 控制系统 (%1)，正在实时步进协同...").arg(peer));
                logCosimMsg(QStringLiteral("[联合仿真] 控制系统 客户端已接入 (%1)，开始实时三维协同求解...").arg(peer));
            }, Qt::QueuedConnection);
        };
        worker->cb.onProgress = [self](double frac) {
            const int pct = std::clamp(static_cast<int>(frac * 100.0), 0, 100);
            QMetaObject::invokeMethod(self, [self, pct]() {
                if (self && self->m_barProgress)
                    self->m_barProgress->setValue(pct);
            }, Qt::QueuedConnection);
        };
        worker->cb.onCommStep = [self, lastGuiPaintTimer](double simTime, int commSteps,
                                                          const std::vector<double>&,
                                                          const std::vector<double>&,
                                                          const MotionOcc::RigidFrame& liveFrame) {
            if (!self || lastGuiPaintTimer->elapsed() < 40)
                return;
            lastGuiPaintTimer->restart();
            QMetaObject::invokeMethod(self, [self, simTime, commSteps, liveFrame]() {
                if (!self) return;
                if (self->m_lblLiveStatus)
                    self->m_lblLiveStatus->setText(QStringLiteral("实时协同中：t = %1 s（已交互 %2 步）")
                                                       .arg(simTime, 0, 'f', 3).arg(commSteps));
                self->applyLiveFrameToViewport(liveFrame);
            }, Qt::QueuedConnection);
        };

        connect(worker, &QThread::finished, this, [this, worker, modelId, scenId]() {
            m_sessionBusy.store(false);
            m_btnListenLive->setText(QStringLiteral("启动联合仿真监听"));
            m_btnExportPkg->setEnabled(true);
            m_btnLoopbackCheck->setEnabled(true);
            m_barProgress->setVisible(false);
            resetViewportBodyTransforms();

            ModelData::mModelData* targetMd = nullptr;
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId))
                targetMd = vm->getModelData();
            if (!targetMd)
                targetMd = activeCosimModel();

            if (worker->status == MotionOcc::SolveStatus::Completed && targetMd)
            {
                auto& targetRec = MxMotionExt::mxMotionRecord(targetMd);
                MxMotionExt::syncSolvedResultToScenario(targetMd, targetRec, scenId, worker->input, worker->result);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scenId);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->solveFinishedSig(scenId, true);
                m_lblLiveStatus->setText(QStringLiteral("协同完成：共生成 %1 帧三维与控制结果").arg(worker->result.frames.size()));
                logCosimMsg(QStringLiteral("[联合仿真] 协同求解完成：共生成 %1 帧结果，已自动同步至动画云图与结果曲线。")
                                .arg(worker->result.frames.size()));
            }
            else if (worker->status == MotionOcc::SolveStatus::Stopped)
            {
                m_lblLiveStatus->setText(QStringLiteral("已停止联合仿真监听"));
                logCosimMsg(QStringLiteral("[联合仿真] 已停止联合仿真监听。"));
            }
            else
            {
                m_lblLiveStatus->setText(QStringLiteral("协同异常：%1").arg(worker->error));
                logCosimMsg(QStringLiteral("[联合仿真] 协同失败：%1").arg(worker->error), true);
            }
            worker->deleteLater();
        });

        m_workerThread = worker;
        worker->start();
    }

    bool mMotionElectroExportPanel::runLoopbackCosimVerification(MxMotionExt::CosimControllerLaw customLaw,
                                                                 int* outCommSteps,
                                                                 QString* outError)
    {
        QString localErr;
        QString& err = outError ? *outError : localErr;
        err.clear();
        if (outCommSteps)
            *outCommSteps = 0;

        if (m_sessionBusy.load())
        {
            err = QStringLiteral("当前已有联合仿真会话正在运行。");
            return false;
        }

        int modelId = 0;
        ModelData::mModelData* md = activeCosimModel(&modelId);
        if (!md)
        {
            err = QStringLiteral("当前没有活动视口模型。");
            return false;
        }
        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);

        auto cfg = currentCosimConfig();
        if (cfg.inputs.isEmpty() || cfg.outputs.isEmpty())
        {
            MxMotionExt::MotionSimulinkCosimEngine::autoPopulateDefaultPorts(rec.extDoc, cfg);
            applyCosimConfigToUi(cfg);
        }
        commitUiToRecord();

        int scenId = cfg.scenarioId;
        if (scenId <= 0 || !rec.scenarios.getData(scenId))
        {
            const auto sids = rec.scenarios.getAllIDs();
            if (sids.empty())
            {
                err = QStringLiteral("当前模型没有求解方案。");
                return false;
            }
            scenId = sids.front();
        }

        MotionOcc::NativeMotionInput prepared;
        if (!MxMotionExt::prepareBaseNativeMotion(md, rec, scenId, prepared, err))
            return false;

        // 使用操作系统自动分配空闲回环端口 (port=0)，彻底避免固定端口占用冲突
        MxMotionExt::CosimSessionConfig runCfg = cfg;
        runCfg.host = QStringLiteral("127.0.0.1");
        runCfg.tcpPort = 0;
        runCfg.timeoutSec = 30.0;

        if (!customLaw)
        {
            const auto inputsCopy = runCfg.inputs;
            customLaw = [inputsCopy](double t, const std::vector<double>& y, std::vector<double>& u) {
                for (int i = 0; i < inputsCopy.size() && static_cast<std::size_t>(i) < u.size(); ++i)
                {
                    const auto& spec = inputsCopy[i];
                    // 默认内置平滑正弦/阶跃闭环测试激励（对 rpm 速度指令给平滑正反转梯形波，结合首路反馈微调阻尼）
                    const double fb0 = y.empty() ? 0.0 : y[0];
                    if (spec.unit == QLatin1String("rpm"))
                        u[static_cast<std::size_t>(i)] = 240.0 * std::sin(2.0 * 3.141592653589793 * 1.0 * t) - 0.05 * fb0;
                    else if (spec.unit == QLatin1String("V"))
                        u[static_cast<std::size_t>(i)] = 12.0 * std::sin(2.0 * 3.141592653589793 * 1.0 * t);
                    else
                        u[static_cast<std::size_t>(i)] = spec.initialValue;
                }
            };
        }

        m_sessionBusy.store(true);
        std::atomic<int> boundPort{0};
        std::atomic<bool> clientOk{false};
        int clientSteps = 0;
        QString clientErr;
        std::thread clientThread;

        MxMotionExt::CosimRuntimeCallbacks cb;
        cb.onListening = [&, customLaw](int actualPort) {
            boundPort.store(actualPort, std::memory_order_release);
            clientThread = std::thread([actualPort, customLaw, &clientOk, &clientSteps, &clientErr]() {
                clientOk.store(MxMotionExt::MotionSimulinkCosimEngine::runBuiltinTcpControllerClient(
                    QStringLiteral("127.0.0.1"), actualPort, customLaw, &clientSteps, clientErr, {}, 25.0));
            });
        };

        QElapsedTimer paintThrottle;
        paintThrottle.start();
        cb.onCommStep = [&](double simTime, int steps,
                            const std::vector<double>&,
                            const std::vector<double>&,
                            const MotionOcc::RigidFrame& liveFrame) {
            if (paintThrottle.elapsed() >= 45)
            {
                paintThrottle.restart();
                applyLiveFrameToViewport(liveFrame);
                if (m_lblLiveStatus)
                    m_lblLiveStatus->setText(QStringLiteral("回环联调中：t = %1 s (%2 步)").arg(simTime, 0, 'f', 3).arg(steps));
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            }
        };

        MotionOcc::RigidResult solved;
        const auto st = MxMotionExt::MotionSimulinkCosimEngine::runTcpCosimServerSession(prepared, runCfg, solved, err, cb);
        if (clientThread.joinable())
            clientThread.join();
        m_sessionBusy.store(false);
        resetViewportBodyTransforms();

        if (st != MotionOcc::SolveStatus::Completed || !clientOk.load())
        {
            if (err.isEmpty())
                err = clientErr.isEmpty() ? QStringLiteral("TCP 回环联调未完成。") : clientErr;
            if (m_lblLiveStatus)
                m_lblLiveStatus->setText(QStringLiteral("回环自检失败：%1").arg(err));
            return false;
        }

        MxMotionExt::syncSolvedResultToScenario(md, rec, scenId, prepared, solved);
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scenId);
        emit MxMotionExt::MotionWorkbenchSignals::instance()->solveFinishedSig(scenId, true);

        if (outCommSteps)
            *outCommSteps = clientSteps;
        if (m_lblLiveStatus)
            m_lblLiveStatus->setText(QStringLiteral("回环联调通过：TCP 交互 %1 步，生成 %2 帧结果")
                                         .arg(clientSteps).arg(solved.frames.size()));
        logCosimMsg(QStringLiteral("[联合仿真] 本机 TCP 回环闭环自检通过：端口 %1 共交互 %2 个通信步，生成 %3 帧刚柔与控制结果。")
                        .arg(boundPort.load()).arg(clientSteps).arg(solved.frames.size()));
        return true;
    }

    void mMotionElectroExportPanel::slot_runBuiltinLoopbackCheck()
    {
        int steps = 0;
        QString err;
        if (!runLoopbackCosimVerification({}, &steps, &err))
        {
            logCosimMsg(QStringLiteral("[联合仿真] 本机回环自检失败：%1").arg(err), true);
            if (!isSilentCosimUi())
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("本机回环自检"), err);
            return;
        }
        if (!isSilentCosimUi())
        {
            mFramelessMessageBox::information(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("本机 TCP 回环联调通过"),
                QStringLiteral("内置数字控制器已通过真实 TCP 协议与三维多体求解器完成 %1 步实时闭环联合仿真，结果已同步至当前求解方案。")
                    .arg(steps));
        }
    }
} // namespace MechMainWindow
