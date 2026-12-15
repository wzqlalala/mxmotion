#include "XiaoMai/MxXiaoMaiConfigDialog.h"

#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFramelessMessageBox.h"
#include "mUiMenu.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QUuid>

#include <thread>

using namespace MxFunctions;

namespace MxXiaoMai
{
    MxXiaoMaiConfigDialog::MxXiaoMaiConfigDialog(const QVector<ToolCatalogEntry>& toolCatalog,
                                                 QWidget* parent,
                                                 const QString& mcpStatusText)
        : QDialog(parent)
        , m_aliveFlag(std::make_shared<std::atomic<bool>>(true))
        , m_registry(LlmConfigStore::loadRegistry())
    {
        setWindowTitle(QStringLiteral("小迈工程智能体 · 多模型配置档管理与全栈工具集"));
        setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
        resize(940, 672);
        setMinimumSize(820, 580);
        setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(14, 12, 14, 12);
        root->setSpacing(10);

        // 双页签主体（无顶部宣传说明横幅）
        auto* tabs = new QTabWidget(this);

        // Tab 1: 左主从配置档列表 + 右参数详情
        auto* tabApi = new QWidget(tabs);
        auto* splitLay = new QHBoxLayout(tabApi);
        splitLay->setContentsMargins(10, 10, 10, 10);
        splitLay->setSpacing(12);

        // --- 左侧配置档列表栏 ---
        auto* leftPane = new QFrame(tabApi);
        leftPane->setObjectName(QStringLiteral("mxXmProfileMasterPane"));
        leftPane->setFixedWidth(246);
        auto* leftLay = new QVBoxLayout(leftPane);
        leftLay->setContentsMargins(8, 8, 8, 8);
        leftLay->setSpacing(6);

        auto* leftHdr = new QHBoxLayout();
        auto* leftTitle = new QLabel(QStringLiteral("已保存配置档"), leftPane);
        leftTitle->setStyleSheet(QStringLiteral("font-weight:600;"));
        m_profileCountLbl = new QLabel(QStringLiteral("0 项"), leftPane);
        m_profileCountLbl->setObjectName(QStringLiteral("mxXmCfgMuted"));
        leftHdr->addWidget(leftTitle);
        leftHdr->addStretch(1);
        leftHdr->addWidget(m_profileCountLbl);
        leftLay->addLayout(leftHdr);

        m_profileList = new QListWidget(leftPane);
        m_profileList->setObjectName(QStringLiteral("mxXmProfileList"));
        m_profileList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_profileList->setToolTip(QStringLiteral("单击查看或编辑该配置档，双击或点击下方 设为当前 立即切换为小迈当前激活模型"));
        leftLay->addWidget(m_profileList, 1);

        auto makeSmallActionBtn = [&](const QString& text, const QString& tip, const QString& objName = QStringLiteral("mxXmSecondaryBtn")) {
            auto* b = new QPushButton(text, leftPane);
            b->setObjectName(objName);
            b->setFixedHeight(UiMetrics::controlHeight());
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(tip);
            return b;
        };

        auto* leftBtnRow1 = new QHBoxLayout();
        leftBtnRow1->setSpacing(4);
        m_btnAddProfile = makeSmallActionBtn(QStringLiteral("新建配置"), QStringLiteral("从预设服务商模板新建一套模型接口配置档"));
        m_btnDupProfile = makeSmallActionBtn(QStringLiteral("复制"),     QStringLiteral("复制当前选中的模型配置档"));
        leftBtnRow1->addWidget(m_btnAddProfile, 1);
        leftBtnRow1->addWidget(m_btnDupProfile, 1);
        leftLay->addLayout(leftBtnRow1);

        auto* leftBtnRow2 = new QHBoxLayout();
        leftBtnRow2->setSpacing(4);
        m_btnActivateProfile = makeSmallActionBtn(QStringLiteral("设为当前"), QStringLiteral("将所选配置档设为小迈当前激活使用的模型"), QStringLiteral("mxXmPrimaryBtn"));
        m_btnDelProfile      = makeSmallActionBtn(QStringLiteral("删除"),     QStringLiteral("删除当前选中的自定义配置档"));
        leftBtnRow2->addWidget(m_btnActivateProfile, 1);
        leftBtnRow2->addWidget(m_btnDelProfile, 1);
        leftLay->addLayout(leftBtnRow2);

        splitLay->addWidget(leftPane, 0);

        // --- 右侧参数详情编辑区 ---
        auto* rightHost = new QWidget(tabApi);
        auto* apiV = new QVBoxLayout(rightHost);
        apiV->setContentsMargins(0, 0, 0, 0);
        apiV->setSpacing(8);

        auto* topPresetRow = new QHBoxLayout();
        topPresetRow->setSpacing(6);
        m_presetCombo = new QComboBox(rightHost);
        m_presetCombo->setFixedHeight(UiMetrics::controlHeight());
        m_presetCombo->setToolTip(QStringLiteral("选择常见服务商预设模板"));
        for (const auto& pr : LlmConfigStore::providerPresets())
            m_presetCombo->addItem(pr.title, pr.presetKind);
        auto* btnApplyPreset = new QPushButton(QStringLiteral("套用预设默认值"), rightHost);
        btnApplyPreset->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        btnApplyPreset->setFixedHeight(UiMetrics::controlHeight());
        btnApplyPreset->setCursor(Qt::PointingHandCursor);
        btnApplyPreset->setToolTip(QStringLiteral("按所选服务商类型自动填入标准接口地址与推荐模型名称"));
        auto* btnResetPrompt = new QPushButton(QStringLiteral("重置标准提示词"), rightHost);
        btnResetPrompt->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        btnResetPrompt->setFixedHeight(UiMetrics::controlHeight());
        btnResetPrompt->setCursor(Qt::PointingHandCursor);
        btnResetPrompt->setToolTip(QStringLiteral("将系统提示词恢复为内置工程仿真标准提示词"));

        topPresetRow->addWidget(new QLabel(QStringLiteral("快速模板:"), rightHost));
        topPresetRow->addWidget(m_presetCombo, 1);
        topPresetRow->addWidget(btnApplyPreset);
        topPresetRow->addWidget(btnResetPrompt);
        apiV->addLayout(topPresetRow);

        auto* form = new QFormLayout();
        form->setHorizontalSpacing(10);
        form->setVerticalSpacing(7);
        form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

        auto* nameRow = new QHBoxLayout();
        nameRow->setSpacing(8);
        m_profileNameEdit = new QLineEdit(rightHost);
        m_profileNameEdit->setObjectName(QStringLiteral("mxXmProfileNameEdit"));
        m_profileNameEdit->setFixedHeight(UiMetrics::controlHeight());
        m_profileNameEdit->setPlaceholderText(QStringLiteral("如：研发内网 Qwen-32B / DeepSeek 主力 / 本地离线内核"));
        m_chkOfflineEngine = new QCheckBox(QStringLiteral("纯本地离线确定性内核引擎，不发起外网请求"), rightHost);
        nameRow->addWidget(m_profileNameEdit, 1);
        nameRow->addWidget(m_chkOfflineEngine);
        form->addRow(QStringLiteral("配置档名:"), nameRow);

        m_providerEdit = new QLineEdit(rightHost);
        m_providerEdit->setFixedHeight(UiMetrics::controlHeight());
        form->addRow(QStringLiteral("服务名称:"), m_providerEdit);

        m_baseUrlEdit = new QLineEdit(rightHost);
        m_baseUrlEdit->setFixedHeight(UiMetrics::controlHeight());
        m_baseUrlEdit->setPlaceholderText(QStringLiteral("https://api.deepseek.com/v1 或 http://127.0.0.1:11434/v1"));
        form->addRow(QStringLiteral("接口地址:"), m_baseUrlEdit);

        auto* keyRow = new QHBoxLayout();
        keyRow->setSpacing(8);
        m_apiKeyEdit = new QLineEdit(rightHost);
        m_apiKeyEdit->setFixedHeight(UiMetrics::controlHeight());
        m_apiKeyEdit->setEchoMode(QLineEdit::Password);
        m_apiKeyEdit->setPlaceholderText(QStringLiteral("sk-... · 本地 Ollama 或内网局域网地址可留空"));
        auto* chkShowKey = new QCheckBox(QStringLiteral("显示"), rightHost);
        connect(chkShowKey, &QCheckBox::toggled, this, [this](bool on) {
            m_apiKeyEdit->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        });
        keyRow->addWidget(m_apiKeyEdit, 1);
        keyRow->addWidget(chkShowKey);
        form->addRow(QStringLiteral("访问密钥:"), keyRow);

        auto* modelRow = new QHBoxLayout();
        modelRow->setSpacing(8);
        m_modelCombo = new QComboBox(rightHost);
        m_modelCombo->setEditable(true);
        m_modelCombo->setInsertPolicy(QComboBox::NoInsert);
        m_modelCombo->setFixedHeight(UiMetrics::controlHeight());
        m_fetchModelsBtn = new QPushButton(QStringLiteral("拉取模型列表"), rightHost);
        m_fetchModelsBtn->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        m_fetchModelsBtn->setFixedHeight(UiMetrics::controlHeight());
        m_fetchModelsBtn->setMinimumWidth(104);
        m_fetchModelsBtn->setCursor(Qt::PointingHandCursor);
        m_fetchModelsBtn->setToolTip(QStringLiteral("查询当前接口地址下的可用模型列表"));
        connect(m_fetchModelsBtn, &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::runFetchModels);
        modelRow->addWidget(m_modelCombo, 1);
        modelRow->addWidget(m_fetchModelsBtn);
        form->addRow(QStringLiteral("模型标识:"), modelRow);

        m_modeCombo = new QComboBox(rightHost);
        m_modeCombo->setFixedHeight(UiMetrics::controlHeight());
        m_modeCombo->addItem(QStringLiteral("自动协商 · 同时兼容 Chat Completions 与 Responses"), QStringLiteral("auto"));
        m_modeCombo->addItem(QStringLiteral("Chat Completions · /v1/chat/completions"), QStringLiteral("chat_completions"));
        m_modeCombo->addItem(QStringLiteral("Responses API · /v1/responses"), QStringLiteral("responses"));
        form->addRow(QStringLiteral("传输协议:"), m_modeCombo);

        auto* sampRow = new QHBoxLayout();
        sampRow->setSpacing(10);
        m_tempSpin = new QDoubleSpinBox(rightHost);
        m_tempSpin->setRange(0.0, 2.0);
        m_tempSpin->setSingleStep(0.1);
        m_tempSpin->setDecimals(2);
        m_tempSpin->setFixedHeight(UiMetrics::controlHeight());

        m_maxTokensSpin = new QSpinBox(rightHost);
        m_maxTokensSpin->setRange(256, 32768);
        m_maxTokensSpin->setSingleStep(512);
        m_maxTokensSpin->setFixedHeight(UiMetrics::controlHeight());

        sampRow->addWidget(new QLabel(QStringLiteral("采样温度:"), rightHost));
        sampRow->addWidget(m_tempSpin);
        sampRow->addSpacing(12);
        sampRow->addWidget(new QLabel(QStringLiteral("最大输出 Tokens:"), rightHost));
        sampRow->addWidget(m_maxTokensSpin);
        sampRow->addStretch(1);
        form->addRow(QStringLiteral("推理参数:"), sampRow);

        auto* optBox = new QVBoxLayout();
        optBox->setSpacing(3);
        m_chkDynamicPrune   = new QCheckBox(QStringLiteral("启用标准流程阶段与意图域动态工具裁剪，每轮仅暴露 6 至 10 个核心工具"), rightHost);
        m_chkAnonymize      = new QCheckBox(QStringLiteral("向外部云端模型发送时自动脱敏零件名称与本机文件路径"), rightHost);
        m_chkMcpAutoApprove = new QCheckBox(QStringLiteral("允许本机 MCP 客户端携带 X-MxSim-AutoApprove 时免弹窗自动执行写工具"), rightHost);
        optBox->addWidget(m_chkDynamicPrune);
        optBox->addWidget(m_chkAnonymize);
        optBox->addWidget(m_chkMcpAutoApprove);
        if (!mcpStatusText.trimmed().isEmpty())
        {
            auto* mcpLbl = new QLabel(QStringLiteral("本地 MCP 桥接: %1").arg(mcpStatusText), rightHost);
            mcpLbl->setObjectName(QStringLiteral("mxXmCfgMuted"));
            mcpLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            optBox->addWidget(mcpLbl);
        }
        form->addRow(QStringLiteral("安全与协作:"), optBox);
        apiV->addLayout(form);

        auto* promptLbl = new QLabel(QStringLiteral("工程系统提示词:"), rightHost);
        apiV->addWidget(promptLbl);

        m_systemPromptEdit = new QPlainTextEdit(rightHost);
        m_systemPromptEdit->setMinimumHeight(82);
        apiV->addWidget(m_systemPromptEdit, 1);

        auto* testRow = new QHBoxLayout();
        testRow->setSpacing(10);
        m_testBtn = new QPushButton(QStringLiteral("测试接口连通性"), rightHost);
        m_testBtn->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        m_testBtn->setFixedHeight(UiMetrics::controlHeight());
        m_testBtn->setMinimumWidth(116);
        m_testBtn->setCursor(Qt::PointingHandCursor);
        m_testBtn->setToolTip(QStringLiteral("向当前配置的接口发送轻量握手请求以校验连通性与密钥"));
        m_statusLabel = new QLabel(QString(), rightHost);
        m_statusLabel->setObjectName(QStringLiteral("mxXmCfgMuted"));
        m_statusLabel->setWordWrap(true);
        connect(m_testBtn, &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::runConnectivityTest);
        testRow->addWidget(m_testBtn);
        testRow->addWidget(m_statusLabel, 1);
        apiV->addLayout(testRow);

        splitLay->addWidget(rightHost, 1);
        tabs->addTab(tabApi, QStringLiteral("多模型配置档管理"));

        // Tab 2: 全栈内核工具注册表
        auto* tabTools = new QWidget(tabs);
        auto* tv = new QVBoxLayout(tabTools);
        tv->setContentsMargins(12, 12, 12, 12);
        tv->setSpacing(8);

        auto* tbl = new QTableWidget(toolCatalog.size(), 3, tabTools);
        tbl->setHorizontalHeaderLabels({QStringLiteral("所属领域"), QStringLiteral("工具函数标识"), QStringLiteral("确定性内核能力说明")});
        tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setStretchLastSection(true);
        tbl->verticalHeader()->setVisible(false);
        tbl->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight() + 2);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
        tbl->setAlternatingRowColors(true);
        for (int i = 0; i < toolCatalog.size(); ++i)
        {
            tbl->setItem(i, 0, new QTableWidgetItem(toolCatalog[i].domain));
            tbl->setItem(i, 1, new QTableWidgetItem(toolCatalog[i].name));
            tbl->setItem(i, 2, new QTableWidgetItem(toolCatalog[i].summary));
        }
        tv->addWidget(tbl, 1);
        tabs->addTab(tabTools, QStringLiteral("全栈内核工具清单 · %1").arg(toolCatalog.size()));

        root->addWidget(tabs, 1);

        // 底部确认栏
        auto* botRow = new QHBoxLayout();
        botRow->setSpacing(8);
        auto* btnSave   = new QPushButton(QStringLiteral("保存全部配置"), this);
        btnSave->setObjectName(QStringLiteral("mxXmPrimaryBtn"));
        btnSave->setFixedHeight(UiMetrics::controlHeight() + 2);
        btnSave->setMinimumWidth(110);
        btnSave->setCursor(Qt::PointingHandCursor);
        btnSave->setToolTip(QStringLiteral("保存全部配置档修改并立即应用"));
        auto* btnCancel = new QPushButton(QStringLiteral("取消"), this);
        btnCancel->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        btnCancel->setFixedHeight(UiMetrics::controlHeight() + 2);
        btnCancel->setMinimumWidth(76);
        btnCancel->setCursor(Qt::PointingHandCursor);
        btnCancel->setToolTip(QStringLiteral("放弃未保存的配置修改并关闭窗口"));

        botRow->addStretch(1);
        botRow->addWidget(btnSave);
        botRow->addWidget(btnCancel);
        root->addLayout(botRow);

        // --- 事件连接 ---
        connect(m_btnAddProfile, &QPushButton::clicked, this, [this] {
            mUiMenu menu(this);
            for (const auto& pr : LlmConfigStore::providerPresets())
            {
                const QString kind = pr.presetKind;
                menu.addAction(pr.title, this, [this, kind] {
                    createProfileFromPresetKind(kind);
                });
            }
            menu.exec(m_btnAddProfile->mapToGlobal(QPoint(0, m_btnAddProfile->height() + 2)));
        });
        connect(m_btnDupProfile,      &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::duplicateSelectedProfile);
        connect(m_btnActivateProfile, &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::activateSelectedProfile);
        connect(m_btnDelProfile,      &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::deleteSelectedProfile);

        connect(m_profileList, &QListWidget::currentRowChanged, this, [this](int rowIdx) {
            if (m_loadingEditor || rowIdx < 0 || !m_profileList->item(rowIdx))
                return;
            commitEditorToSelectedProfile();
            loadProfileIntoEditor(m_profileList->item(rowIdx)->data(Qt::UserRole).toString());
        });
        connect(m_profileList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
            if (!it)
                return;
            commitEditorToSelectedProfile();
            m_registry.activeProfileId = it->data(Qt::UserRole).toString();
            refreshProfileListWidget(m_registry.activeProfileId);
            m_statusLabel->setText(QStringLiteral("已将 %1 设为当前激活配置档，点击右下角保存生效")
                .arg(m_profileNameEdit->text().trimmed()));
        });

        connect(m_profileNameEdit, &QLineEdit::textEdited, this, [this](const QString&) {
            if (m_loadingEditor)
                return;
            commitEditorToSelectedProfile();
            refreshProfileListWidget(m_editingProfileId);
        });
        connect(m_chkOfflineEngine, &QCheckBox::toggled, this, [this](bool) {
            updateOfflineFieldStates();
            if (!m_loadingEditor)
            {
                commitEditorToSelectedProfile();
                refreshProfileListWidget(m_editingProfileId);
            }
        });

        connect(btnApplyPreset, &QPushButton::clicked, this, [this] {
            const QString kind = m_presetCombo->currentData().toString();
            const LlmProviderProfile tpl = LlmConfigStore::makeProfileFromPreset(kind);
            m_chkOfflineEngine->setChecked(tpl.config.forceOfflineEngine);
            m_providerEdit->setText(tpl.config.providerName);
            m_baseUrlEdit->setText(tpl.config.baseUrl);
            m_modelCombo->setCurrentText(tpl.config.model);
            if (const int mi = m_modeCombo->findData(tpl.config.apiMode); mi >= 0)
                m_modeCombo->setCurrentIndex(mi);
            if (m_profileNameEdit->text().trimmed().isEmpty())
                m_profileNameEdit->setText(tpl.displayName);
            updateOfflineFieldStates();
            commitEditorToSelectedProfile();
            refreshProfileListWidget(m_editingProfileId);
            m_statusLabel->setText(QStringLiteral("已套用 %1 连接参数模板").arg(m_presetCombo->currentText()));
        });
        connect(btnResetPrompt, &QPushButton::clicked, this, [this] {
            m_systemPromptEdit->setPlainText(LlmConfigStore::defaultFullStackSystemPrompt());
            m_statusLabel->setText(QStringLiteral("已恢复全栈几何+草图+网格+多体机电液标准系统提示词"));
        });

        connect(btnSave,   &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::saveAndAccept);
        connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);

        refreshProfileListWidget(m_registry.activeProfileId);
        loadProfileIntoEditor(m_registry.activeProfileId);
        applyPaletteStyle();
    }

    MxXiaoMaiConfigDialog::~MxXiaoMaiConfigDialog()
    {
        if (m_aliveFlag)
            m_aliveFlag->store(false);
    }

    void MxXiaoMaiConfigDialog::refreshProfileListWidget(const QString& selectProfileId)
    {
        if (!m_profileList)
            return;
        const QString targetId = selectProfileId.isEmpty() ? m_editingProfileId : selectProfileId;

        QSignalBlocker blk(m_profileList);
        m_profileList->clear();
        int selRow = 0;
        for (int i = 0; i < m_registry.profiles.size(); ++i)
        {
            const auto& p = m_registry.profiles[i];
            const bool isAct = (p.profileId == m_registry.activeProfileId);
            const QString sub = p.config.forceOfflineEngine
                ? QStringLiteral("本地确定性内核 · 离线")
                : QStringLiteral("%1 · %2").arg(
                      p.config.providerName.isEmpty() ? QStringLiteral("自定义") : p.config.providerName,
                      p.config.model.isEmpty() ? QStringLiteral("未设模型") : p.config.model);
            const QString label = QStringLiteral("%1%2\n   %3")
                .arg(isAct ? QStringLiteral("当前 · ") : QString(),
                     p.displayName.isEmpty() ? QStringLiteral("未命名配置") : p.displayName,
                     sub);
            auto* it = new QListWidgetItem(label, m_profileList);
            it->setData(Qt::UserRole, p.profileId);
            if (isAct)
            {
                QFont f = it->font();
                f.setBold(true);
                it->setFont(f);
            }
            if (p.profileId == targetId)
                selRow = i;
        }
        if (m_profileList->count() > 0)
            m_profileList->setCurrentRow(selRow);
        if (m_profileCountLbl)
            m_profileCountLbl->setText(QStringLiteral("%1 项").arg(m_registry.profiles.size()));
        if (m_btnDelProfile)
            m_btnDelProfile->setEnabled(m_registry.profiles.size() > 1);
    }

    void MxXiaoMaiConfigDialog::commitEditorToSelectedProfile()
    {
        if (m_editingProfileId.isEmpty())
            return;
        auto* dst = m_registry.findProfileMutable(m_editingProfileId);
        if (!dst)
            return;
        const QString nm = m_profileNameEdit ? m_profileNameEdit->text().trimmed() : QString();
        dst->displayName      = nm.isEmpty() ? QStringLiteral("未命名配置档") : nm;
        if (m_presetCombo)
            dst->presetKind   = m_presetCombo->currentData().toString();
        dst->config           = currentConfig();
        dst->updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
    }

    void MxXiaoMaiConfigDialog::loadProfileIntoEditor(const QString& profileId)
    {
        const LlmProviderProfile* prof = m_registry.findProfile(profileId);
        if (!prof && !m_registry.profiles.isEmpty())
            prof = &m_registry.profiles.front();
        if (!prof)
            return;

        m_loadingEditor = true;
        m_editingProfileId = prof->profileId;

        m_profileNameEdit->setText(prof->displayName);
        if (const int pi = m_presetCombo->findData(prof->presetKind); pi >= 0)
            m_presetCombo->setCurrentIndex(pi);
        m_chkOfflineEngine->setChecked(prof->config.forceOfflineEngine);
        m_providerEdit->setText(prof->config.providerName);
        m_baseUrlEdit->setText(prof->config.baseUrl);
        m_apiKeyEdit->setText(prof->config.apiKey);

        m_modelCombo->clear();
        if (!prof->config.model.trimmed().isEmpty())
        {
            m_modelCombo->addItem(prof->config.model.trimmed());
            m_modelCombo->setCurrentText(prof->config.model.trimmed());
        }
        if (const int mi = m_modeCombo->findData(prof->config.apiMode); mi >= 0)
            m_modeCombo->setCurrentIndex(mi);
        m_tempSpin->setValue(prof->config.temperature);
        m_maxTokensSpin->setValue(prof->config.maxTokens);
        m_chkDynamicPrune->setChecked(prof->config.dynamicToolPruning);
        m_chkAnonymize->setChecked(prof->config.anonymizeExternal);
        m_chkMcpAutoApprove->setChecked(prof->config.allowMcpAutoApprove);
        m_systemPromptEdit->setPlainText(LlmConfigStore::ensureFullStackSystemPrompt(prof->config.systemPrompt));

        updateOfflineFieldStates();
        if (m_btnActivateProfile)
        {
            const bool alreadyAct = (prof->profileId == m_registry.activeProfileId);
            m_btnActivateProfile->setEnabled(!alreadyAct);
            m_btnActivateProfile->setText(alreadyAct ? QStringLiteral("当前已启用") : QStringLiteral("设为当前"));
        }
        if (m_btnDelProfile)
            m_btnDelProfile->setEnabled(m_registry.profiles.size() > 1);

        m_loadingEditor = false;
    }

    void MxXiaoMaiConfigDialog::updateOfflineFieldStates()
    {
        const bool offline = m_chkOfflineEngine && m_chkOfflineEngine->isChecked();
        for (QWidget* w : std::initializer_list<QWidget*>{
                 m_providerEdit, m_baseUrlEdit, m_apiKeyEdit, m_modelCombo,
                 m_fetchModelsBtn, m_modeCombo, m_tempSpin, m_maxTokensSpin, m_testBtn})
        {
            if (w)
                w->setEnabled(!offline);
        }
    }

    void MxXiaoMaiConfigDialog::createProfileFromPresetKind(const QString& presetKind)
    {
        commitEditorToSelectedProfile();
        LlmProviderProfile created = LlmConfigStore::makeProfileFromPreset(presetKind);
        if (m_registry.findProfile(created.profileId))
            created.profileId = QStringLiteral("prof_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
        created.displayName = QStringLiteral("%1 #%2").arg(created.displayName).arg(m_registry.profiles.size() + 1);
        m_registry.profiles.push_back(created);
        m_registry.activeProfileId = created.profileId;
        refreshProfileListWidget(created.profileId);
        loadProfileIntoEditor(created.profileId);
        m_profileNameEdit->setFocus();
        m_profileNameEdit->selectAll();
    }

    void MxXiaoMaiConfigDialog::duplicateSelectedProfile()
    {
        commitEditorToSelectedProfile();
        const auto* src = m_registry.findProfile(m_editingProfileId);
        if (!src)
            return;
        LlmProviderProfile copy = *src;
        copy.profileId        = QStringLiteral("prof_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
        copy.displayName      = src->displayName + QStringLiteral(" · 副本");
        copy.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
        m_registry.profiles.push_back(copy);
        refreshProfileListWidget(copy.profileId);
        loadProfileIntoEditor(copy.profileId);
    }

    void MxXiaoMaiConfigDialog::activateSelectedProfile()
    {
        commitEditorToSelectedProfile();
        if (m_editingProfileId.isEmpty() || !m_registry.findProfile(m_editingProfileId))
            return;
        m_registry.activeProfileId = m_editingProfileId;
        refreshProfileListWidget(m_editingProfileId);
        loadProfileIntoEditor(m_editingProfileId);
        m_statusLabel->setText(QStringLiteral("已切换当前激活配置档为 %1").arg(m_profileNameEdit->text().trimmed()));
    }

    void MxXiaoMaiConfigDialog::deleteSelectedProfile()
    {
        if (m_registry.profiles.size() <= 1)
            return;
        int idx = -1;
        for (int i = 0; i < m_registry.profiles.size(); ++i)
        {
            if (m_registry.profiles[i].profileId == m_editingProfileId)
            {
                idx = i;
                break;
            }
        }
        if (idx < 0)
            return;
        const QString removedId = m_registry.profiles[idx].profileId;
        m_registry.profiles.removeAt(idx);
        const int nextIdx = std::clamp(idx, 0, m_registry.profiles.size() - 1);
        const QString nextId = m_registry.profiles[nextIdx].profileId;
        if (m_registry.activeProfileId == removedId)
            m_registry.activeProfileId = nextId;
        m_editingProfileId.clear();
        refreshProfileListWidget(nextId);
        loadProfileIntoEditor(nextId);
    }

    void MxXiaoMaiConfigDialog::applyPaletteStyle()
    {
        const QString qss = QStringLiteral(
            "QDialog { background-color:%1; color:%2; font-family:'%13'; font-size:%14px; }"
            "QToolTip { background-color:%3; color:%2; border:1px solid %4; border-radius:3px; padding:4px 8px; font-family:'%13'; font-size:%14px; }"
            "QFrame#mxXmCfgHeader, QFrame#mxXmProfileMasterPane { background-color:%3; border:1px solid %4; border-radius:6px; }"
            "QLabel#mxXmCfgTitle { color:%2; font-size:14px; font-weight:600; }"
            "QLabel#mxXmCfgBadge { background-color:%5; color:%6; border:1px solid %7; border-radius:4px; padding:1px 7px; font-size:%14px; font-weight:600; }"
            "QLabel#mxXmCfgMuted { color:%9; font-size:%14px; }"
            "QTabWidget::pane { background-color:%3; border:1px solid %4; border-radius:6px; }"
            "QTabBar::tab { background-color:%1; color:%9; border:1px solid %4; border-bottom:none; padding:5px 14px; margin-right:3px; border-top-left-radius:4px; border-top-right-radius:4px; }"
            "QTabBar::tab:selected { background-color:%3; color:%6; font-weight:600; }"
            "QListWidget#mxXmProfileList { background-color:%1; color:%2; border:1px solid %4; border-radius:4px; padding:3px; }"
            "QListWidget#mxXmProfileList::item { padding:6px 6px; border-bottom:1px solid %4; border-radius:3px; }"
            "QListWidget#mxXmProfileList::item:selected { background-color:%5; color:%6; border:1px solid %7; }"
            "QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit {"
            "  background-color:%3; color:%2; border:1px solid %4; border-radius:4px; padding:2px 6px; font-size:12px;"
            "}"
            "QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color:%7; }"
            "QTableWidget { background-color:%3; alternate-background-color:%1; color:%2; border:1px solid %4; gridline-color:%4; font-size:12px; }"
            "QHeaderView::section { background-color:%10; color:%2; border:none; border-right:1px solid %4; border-bottom:1px solid %4; padding:4px 8px; font-weight:600; }"
            "QPushButton#mxXmSecondaryBtn { background-color:%3; color:%2; border:1px solid %4; border-radius:4px; padding:0 8px; font-size:12px; }"
            "QPushButton#mxXmSecondaryBtn:hover { background-color:%11; border-color:%7; color:%6; }"
            "QPushButton#mxXmPrimaryBtn { background-color:%7; color:#FFFFFF; border:1px solid %7; border-radius:4px; padding:0 12px; font-weight:600; font-size:12px; }"
            "QPushButton#mxXmPrimaryBtn:hover { background-color:%12; }"
            "QPushButton:disabled { opacity:0.55; color:%8; }")
            .arg(UiPalette::panelHex(),
                 UiPalette::textHex(),
                 UiPalette::surfaceHex(),
                 UiPalette::borderHex(),
                 UiPalette::selectedHex(),
                 UiPalette::selectedTextHex(),
                 UiPalette::primaryHex(),
                 UiPalette::mutedHex(),
                 UiPalette::labelHex(),
                 UiPalette::headerHex(),
                 UiPalette::hoverHex(),
                 UiPalette::actionHex(),
                 UiMetrics::uiFontFamily())
            .arg(UiMetrics::bodyFontSize());
        setStyleSheet(qss);
    }

    LlmProviderConfig MxXiaoMaiConfigDialog::currentConfig() const
    {
        LlmProviderConfig c;
        c.forceOfflineEngine  = m_chkOfflineEngine ? m_chkOfflineEngine->isChecked() : false;
        c.providerName        = m_providerEdit->text().trimmed();
        c.baseUrl             = m_baseUrlEdit->text().trimmed();
        c.apiKey              = m_apiKeyEdit->text().trimmed();
        c.model               = m_modelCombo->currentText().trimmed();
        c.apiMode             = m_modeCombo->currentData().toString();
        c.temperature         = m_tempSpin->value();
        c.maxTokens           = m_maxTokensSpin->value();
        c.dynamicToolPruning  = m_chkDynamicPrune ? m_chkDynamicPrune->isChecked() : true;
        c.anonymizeExternal   = m_chkAnonymize ? m_chkAnonymize->isChecked() : false;
        c.allowMcpAutoApprove = m_chkMcpAutoApprove ? m_chkMcpAutoApprove->isChecked() : false;
        c.systemPrompt        = LlmConfigStore::ensureFullStackSystemPrompt(m_systemPromptEdit->toPlainText());
        return c;
    }

    void MxXiaoMaiConfigDialog::runFetchModels()
    {
        if (m_fetching)
            return;
        const LlmProviderConfig cfg = currentConfig();
        if (cfg.forceOfflineEngine)
        {
            m_statusLabel->setText(QStringLiteral("当前配置档为本地离线内核引擎，无需拉取远端模型"));
            return;
        }
        if (cfg.baseUrl.isEmpty() || (!cfg.isLocalEndpoint() && cfg.apiKey.isEmpty()))
        {
            m_statusLabel->setText(QStringLiteral("请先填写接口地址；云端服务需填写访问密钥，本地 Ollama 或内网 vLLM 可留空"));
            return;
        }

        m_fetching = true;
        m_fetchModelsBtn->setEnabled(false);
        m_fetchModelsBtn->setText(QStringLiteral("拉取中..."));
        m_statusLabel->setText(QStringLiteral("正在查询 %1 可用模型列表...").arg(cfg.baseUrl));

        auto alive = m_aliveFlag;
        QPointer<MxXiaoMaiConfigDialog> self(this);
        std::thread([cfg, alive, self] {
            QStringList models;
            QString ep, err;
            int lat = 0;
            const bool ok = LlmClient::fetchModels(cfg, models, &ep, &lat, &err);
            if (!alive->load() || !self)
                return;
            QMetaObject::invokeMethod(self.data(), [=] {
                if (!self) return;
                self->m_fetching = false;
                self->m_fetchModelsBtn->setEnabled(true);
                self->m_fetchModelsBtn->setText(QStringLiteral("拉取模型列表"));
                if (!ok)
                {
                    self->m_statusLabel->setText(QStringLiteral("获取模型列表失败 · %1：%2").arg(ep, err));
                    return;
                }
                const QString prev = self->m_modelCombo->currentText().trimmed();
                self->m_modelCombo->clear();
                self->m_modelCombo->addItems(models);
                if (!prev.isEmpty() && models.contains(prev))
                    self->m_modelCombo->setCurrentText(prev);
                else if (!models.isEmpty())
                    self->m_modelCombo->setCurrentIndex(0);
                self->commitEditorToSelectedProfile();
                self->refreshProfileListWidget(self->m_editingProfileId);
                self->m_statusLabel->setText(QStringLiteral("已拉取 %1 个可用模型 · %2 ms").arg(models.size()).arg(lat));
            }, Qt::QueuedConnection);
        }).detach();
    }

    void MxXiaoMaiConfigDialog::runConnectivityTest()
    {
        if (m_testing)
            return;
        const LlmProviderConfig cfg = currentConfig();
        if (cfg.forceOfflineEngine)
        {
            m_statusLabel->setText(QStringLiteral("当前为本地离线确定性内核引擎，免网络直连就绪"));
            return;
        }
        if (!cfg.isConfigured())
        {
            m_statusLabel->setText(QStringLiteral("请先填写完整接口地址与模型标识，云端服务需填写密钥"));
            return;
        }

        m_testing = true;
        m_testBtn->setEnabled(false);
        m_testBtn->setText(QStringLiteral("测试中..."));
        m_statusLabel->setText(QStringLiteral("正在验证 %1 · %2 连通性...").arg(cfg.baseUrl, cfg.model));

        auto alive = m_aliveFlag;
        QPointer<MxXiaoMaiConfigDialog> self(this);
        std::thread([cfg, alive, self] {
            QString reply, ep, err;
            int lat = 0;
            const bool ok = LlmClient::testConnection(cfg, &reply, &ep, &lat, &err);
            if (!alive->load() || !self)
                return;
            QMetaObject::invokeMethod(self.data(), [=] {
                if (!self) return;
                self->m_testing = false;
                self->m_testBtn->setEnabled(true);
                self->m_testBtn->setText(QStringLiteral("测试接口连通性"));
                if (ok)
                    self->m_statusLabel->setText(QStringLiteral("连接成功 · %1 ms · %2 · 返回: %3").arg(lat).arg(ep, reply.left(80)));
                else
                    self->m_statusLabel->setText(QStringLiteral("连接失败: %1").arg(err));
            }, Qt::QueuedConnection);
        }).detach();
    }

    void MxXiaoMaiConfigDialog::saveAndAccept()
    {
        commitEditorToSelectedProfile();
        QString err;
        if (!LlmConfigStore::saveRegistry(m_registry, &err))
        {
            MechMainWindow::mFramelessMessageBox::warning(this, QStringLiteral("保存配置"), err);
            return;
        }
        accept();
    }
} // namespace MxXiaoMai
