#include "XiaoMai/MxXiaoMaiConfigDialog.h"

#include "ThemeManager.h"
#include "XiaoMaiPanelUi.h"
#include "UiMetrics.h"
#include <QScrollArea>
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
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QUuid>

#include <thread>

using namespace MxFunctions;

namespace MxXiaoMai
{
    namespace {
    // 长标识可在悬停时分行查看。模型服务返回的字符只能作为文本显示。
    QString identifierTip(const QString& value)
    {
        if (value.isEmpty()) return {};
        QStringList lines;
        for (int begin = 0; begin < value.size();) {
            int end = qMin(begin + 48, value.size());
            if (end < value.size() && value.at(end).isLowSurrogate()) --end;
            lines.append(value.mid(begin, end - begin).toHtmlEscaped());
            begin = end;
        }
        return QStringLiteral("<qt>") + lines.join(QStringLiteral("<br>")) + QStringLiteral("</qt>");
    }

    // 让列表按视口宽度排版，避免长标识把行撑到下拉框外，露出开头和版本后缀。
    class ModelIdDelegate final : public QStyledItemDelegate
    {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
        {
            return {1, MxFunctions::UiMetrics::controlHeight()};
        }
    };

    void watchIdentifier(QLineEdit* edit, QComboBox* box = nullptr)
    {
        QObject::connect(edit, &QLineEdit::textChanged, edit, [edit, box](const QString& text) {
            const auto tip = identifierTip(text);
            edit->setToolTip(tip);
            if (box) box->setToolTip(tip);
        });
        QObject::connect(edit, &QLineEdit::editingFinished, edit, [edit] {
            if (!edit->hasFocus()) edit->home(false);
        });
        if (box) {
            box->setItemDelegate(new ModelIdDelegate(box));
            QObject::connect(box, qOverload<int>(&QComboBox::activated), edit, [edit] { edit->home(false); });
        }
    }

    void loadModelList(QComboBox* box, const QStringList& models)
    {
        box->clear();
        box->addItems(models);
        for (int i = 0; i < models.size(); ++i)
            box->setItemData(i, identifierTip(models.at(i)), Qt::ToolTipRole);
        box->lineEdit()->home(false);
    }

    // 刷新候选项时保留手输的标识，即使服务没有返回它。异步响应不打断正在编辑的选区。
    void refreshModels(QComboBox* box, const QStringList& models)
    {
        auto* edit = box->lineEdit();
        const auto text = edit->text();
        const bool editing = edit->hasFocus();
        const int cursor = edit->cursorPosition();
        const int start = edit->selectionStart();
        const int length = edit->selectedText().size();
        loadModelList(box, models);
        if (!text.isEmpty() || editing) {
            const int match = models.indexOf(text);
            box->setCurrentIndex(match);
            if (match < 0) box->setEditText(text);
        }
        if (editing && length)
            edit->setSelection(cursor == start ? start + length : start, cursor == start ? -length : length);
        else
            edit->setCursorPosition(editing ? cursor : 0);
    }
    }

    MxXiaoMaiConfigDialog::MxXiaoMaiConfigDialog(const QVector<ToolCatalogEntry>& toolCatalog,
                                                 QWidget* parent,
                                                 const QString& mcpStatusText)
        : QDialog(parent)
        , m_aliveFlag(std::make_shared<std::atomic<bool>>(true))
        , m_registry(LlmConfigStore::loadRegistry())
    {
        setWindowTitle(QStringLiteral("小迈助手设置"));
        setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
        const int g = UiMetrics::rowGap();
        const int inset = UiMetrics::windowInset();
        resize(840, 650);
        setMinimumSize(680, 400);
        setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(inset, inset, inset, inset);
        root->setSpacing(g);

        // 双页签主体（无顶部宣传说明横幅）
        auto* tabs = new QTabWidget(this);

        // Tab 1: 左主从配置档列表 + 右参数详情
        auto* tabApi = new QWidget(tabs);
        auto* splitLay = new QHBoxLayout(tabApi);
        splitLay->setContentsMargins(inset, inset, inset, inset);
        splitLay->setSpacing(2 * UiMetrics::columnGap());

        // --- 左侧配置档列表栏 ---
        auto* leftPane = new QFrame(tabApi);
        leftPane->setObjectName(QStringLiteral("mxXmProfileMasterPane"));
        leftPane->setFixedWidth(qMax(180, 11 * UiMetrics::bodyFontSize()));
        auto* leftLay = new QVBoxLayout(leftPane);
        leftLay->setContentsMargins(0, 0, 0, 0);
        leftLay->setSpacing(g);

        auto* leftHdr = new QHBoxLayout();
        auto* leftTitle = new QLabel(QStringLiteral("配置列表"), leftPane);
        leftTitle->setStyleSheet(QStringLiteral("font-weight:600;"));
        m_profileCountLbl = new QLabel(QStringLiteral("0 项"), leftPane);
        m_profileCountLbl->setObjectName(QStringLiteral("mxXmCfgMuted"));
        leftHdr->addWidget(leftTitle);
        leftHdr->addWidget(m_profileCountLbl);
        leftHdr->addStretch(1);
        leftLay->addLayout(leftHdr);

        m_profileList = new QListWidget(leftPane);
        m_profileList->setObjectName(QStringLiteral("mxXmProfileList"));
        m_profileList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_profileList->setTextElideMode(Qt::ElideRight);
        m_profileList->setToolTip(QStringLiteral("单击编辑，双击设为当前配置，保存后生效"));
        leftLay->addWidget(m_profileList, 1);

        auto makeSmallActionBtn = [&](const QString& text, const QString& tip, const QString& objName = QStringLiteral("mxXmSecondaryBtn")) {
            auto* b = new QPushButton(text, leftPane);
            b->setObjectName(objName);
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(tip);
            return b;
        };

        auto* leftBtnRow1 = new QHBoxLayout();
        leftBtnRow1->setSpacing(g);
        m_btnAddProfile = makeSmallActionBtn(QStringLiteral("新建配置"), QStringLiteral("从预设服务商模板新建一套模型接口配置档"));
        m_btnDupProfile = makeSmallActionBtn(QStringLiteral("复制"),     QStringLiteral("复制当前选中的模型配置档"));
        leftBtnRow1->addWidget(m_btnAddProfile, 1);
        leftBtnRow1->addWidget(m_btnDupProfile, 1);
        leftLay->addLayout(leftBtnRow1);

        auto* leftBtnRow2 = new QHBoxLayout();
        leftBtnRow2->setSpacing(g);
        m_btnActivateProfile = makeSmallActionBtn(QStringLiteral("设为当前"), QStringLiteral("设为当前配置，保存后生效"), QStringLiteral("mxXmPrimaryBtn"));
        m_btnDelProfile      = makeSmallActionBtn(QStringLiteral("删除"),     QStringLiteral("删除当前选中的自定义配置档"));
        leftBtnRow2->addWidget(m_btnActivateProfile, 1);
        leftBtnRow2->addWidget(m_btnDelProfile, 1);
        leftLay->addLayout(leftBtnRow2);

        splitLay->addWidget(leftPane, 0);

        // --- 右侧参数详情编辑区 ---
        auto* fields = new QScrollArea(tabApi);
        fields->setWidgetResizable(true);
        fields->setFrameShape(QFrame::NoFrame);
        auto* rightHost = new QWidget(fields);
        auto* apiV = new QVBoxLayout(rightHost);
        apiV->setContentsMargins(0, 0, 0, 0);
        apiV->setSpacing(g);

        auto* topPresetRow = new QHBoxLayout();
        topPresetRow->setSpacing(g);
        m_presetCombo = new QComboBox(rightHost);
        m_presetCombo->setToolTip(QStringLiteral("选择常见服务商预设模板"));
        for (const auto& pr : LlmConfigStore::providerPresets())
            m_presetCombo->addItem(pr.title, pr.presetKind);
        auto* btnApplyPreset = new QPushButton(QStringLiteral("应用预设"), rightHost);
        btnApplyPreset->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        btnApplyPreset->setCursor(Qt::PointingHandCursor);
        btnApplyPreset->setToolTip(QStringLiteral("按所选服务商类型自动填入标准接口地址与推荐模型名称"));
        auto* btnResetPrompt = new QPushButton(QStringLiteral("恢复默认"), rightHost);
        btnResetPrompt->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        btnResetPrompt->setCursor(Qt::PointingHandCursor);
        btnResetPrompt->setToolTip(QStringLiteral("恢复默认系统提示词"));

        topPresetRow->addWidget(m_presetCombo, 1);
        topPresetRow->addWidget(btnApplyPreset);

        auto* form = new QFormLayout();
        form->setHorizontalSpacing(UiMetrics::columnGap());
        form->setVerticalSpacing(g);
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

        auto* nameRow = new QHBoxLayout();
        nameRow->setSpacing(g);
        m_profileNameEdit = new QLineEdit(rightHost);
        m_profileNameEdit->setObjectName(QStringLiteral("mxXmProfileNameEdit"));
        m_profileNameEdit->setPlaceholderText(QStringLiteral("自定义配置名称"));
        watchIdentifier(m_profileNameEdit);
        m_chkOfflineEngine = new QCheckBox(QStringLiteral("仅用本地工具"), rightHost);
        m_chkOfflineEngine->setToolTip(QStringLiteral("仅使用本地工具，不连接模型服务。连接参数会保留。"));
        nameRow->addWidget(m_profileNameEdit, 1);
        nameRow->addWidget(m_chkOfflineEngine);
        form->addRow(QStringLiteral("配置名称"), nameRow);
        form->addRow(QStringLiteral("服务预设"), topPresetRow);

        m_providerEdit = new QLineEdit(rightHost);
        form->addRow(QStringLiteral("服务名称"), m_providerEdit);

        m_baseUrlEdit = new QLineEdit(rightHost);
        m_baseUrlEdit->setPlaceholderText(QStringLiteral("https://…/v1"));
        m_baseUrlEdit->setToolTip(QStringLiteral("模型服务的基础地址"));
        form->addRow(QStringLiteral("接口地址"), m_baseUrlEdit);

        auto* keyRow = new QHBoxLayout();
        keyRow->setSpacing(g);
        m_apiKeyEdit = new QLineEdit(rightHost);
        m_apiKeyEdit->setEchoMode(QLineEdit::Password);
        m_apiKeyEdit->setPlaceholderText(QStringLiteral("本地或内网服务可留空"));
        m_showKey = new QCheckBox(QStringLiteral("显示密钥"), rightHost);
        connect(m_showKey, &QCheckBox::toggled, this, [this](bool on) {
            m_apiKeyEdit->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        });
        keyRow->addWidget(m_apiKeyEdit, 1);
        keyRow->addWidget(m_showKey);
        form->addRow(QStringLiteral("访问密钥"), keyRow);

        auto* modelRow = new QHBoxLayout();
        modelRow->setSpacing(g);
        m_modelCombo = new QComboBox(rightHost);
        m_modelCombo->setEditable(true);
        m_modelCombo->lineEdit()->setPlaceholderText(QStringLiteral("手动输入或从列表中选择"));
        m_modelCombo->setInsertPolicy(QComboBox::NoInsert);
        watchIdentifier(m_modelCombo->lineEdit(), m_modelCombo);
        m_fetchModelsBtn = new QPushButton(QStringLiteral("获取模型列表"), rightHost);
        m_fetchModelsBtn->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        m_fetchModelsBtn->setMinimumWidth(104);
        m_fetchModelsBtn->setCursor(Qt::PointingHandCursor);
        m_fetchModelsBtn->setToolTip(QStringLiteral("查询当前接口地址下的可用模型列表"));
        connect(m_fetchModelsBtn, &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::runFetchModels);
        modelRow->addWidget(m_modelCombo, 1);
        modelRow->addWidget(m_fetchModelsBtn);
        form->addRow(QStringLiteral("模型标识"), modelRow);

        m_modeCombo = new QComboBox(rightHost);
        m_modeCombo->setToolTip(QStringLiteral("自动选择 Chat Completions 或 Responses，也可指定协议"));
        m_modeCombo->addItem(QStringLiteral("自动选择"), QStringLiteral("auto"));
        m_modeCombo->addItem(QStringLiteral("Chat Completions"), QStringLiteral("chat_completions"));
        m_modeCombo->addItem(QStringLiteral("Responses"), QStringLiteral("responses"));
        form->addRow(QStringLiteral("接口协议"), m_modeCombo);

        auto* sampRow = new QHBoxLayout();
        sampRow->setSpacing(g);
        m_tempSpin = new QDoubleSpinBox(rightHost);
        m_tempSpin->setRange(0.0, 2.0);
        m_tempSpin->setSingleStep(0.1);
        m_tempSpin->setDecimals(2);

        m_maxTokensSpin = new QSpinBox(rightHost);
        m_maxTokensSpin->setRange(256, 32768);
        m_maxTokensSpin->setSingleStep(512);

        m_tempSpin->setToolTip(QStringLiteral("控制采样的随机程度"));
        sampRow->addWidget(m_tempSpin);
        sampRow->addSpacing(12);
        sampRow->addWidget(new QLabel(QStringLiteral("最大输出 (Token)"), rightHost));
        sampRow->addWidget(m_maxTokensSpin);
        form->addRow(QStringLiteral("采样温度"), sampRow);

        auto* optBox = new QVBoxLayout();
        optBox->setSpacing(g);
        m_chkDynamicPrune   = new QCheckBox(QStringLiteral("按任务筛选工具"), rightHost);
        m_chkAnonymize      = new QCheckBox(QStringLiteral("向外部模型隐藏零件名和路径"), rightHost);
        m_chkMcpAutoApprove = new QCheckBox(QStringLiteral("允许本机 MCP 免确认写入"), rightHost);
        m_chkDynamicPrune->setToolTip(QStringLiteral("根据当前阶段和问题筛选本轮可用工具"));
        m_chkAnonymize->setToolTip(QStringLiteral("向外部模型发送前替换零件名称和本机文件路径"));
        m_chkMcpAutoApprove->setToolTip(QStringLiteral("允许本机 MCP 客户端携带 X-MxSim-AutoApprove 时跳过写入确认"));
        optBox->addWidget(m_chkDynamicPrune);
        optBox->addWidget(m_chkAnonymize);
        optBox->addWidget(m_chkMcpAutoApprove);
        if (!mcpStatusText.trimmed().isEmpty())
        {
            auto* mcpLbl = new QLabel(QStringLiteral("本机 MCP  %1").arg(mcpStatusText), rightHost);
            mcpLbl->setObjectName(QStringLiteral("mxXmCfgMuted"));
            mcpLbl->setTextFormat(Qt::PlainText);
            mcpLbl->setWordWrap(true);
            mcpLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            mcpLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            optBox->addWidget(mcpLbl);
        }
        form->addRow(QStringLiteral("工具与安全"), optBox);
        apiV->addLayout(form);

        auto* promptLbl = new QLabel(QStringLiteral("系统提示词"), rightHost);
        auto* promptBar = new QHBoxLayout();
        promptBar->addWidget(promptLbl, 1);
        promptBar->addWidget(btnResetPrompt);
        apiV->addLayout(promptBar);

        m_systemPromptEdit = new QPlainTextEdit(rightHost);
        m_systemPromptEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        m_systemPromptEdit->setMinimumHeight(UiMetrics::controlHeight() * 3);
        promptLbl->setBuddy(m_systemPromptEdit);
        apiV->addWidget(m_systemPromptEdit, 1);

        auto* testRow = new QHBoxLayout();
        testRow->setSpacing(g);
        m_testBtn = new QPushButton(QStringLiteral("测试连接"), rightHost);
        m_testBtn->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
        m_testBtn->setMinimumWidth(116);
        m_testBtn->setCursor(Qt::PointingHandCursor);
        m_testBtn->setToolTip(QStringLiteral("向当前配置的接口发送轻量握手请求以校验连通性与密钥"));
        m_statusLabel = new QLabel(QString(), rightHost);
        m_statusLabel->setObjectName(QStringLiteral("mxXmCfgMuted"));
        m_statusLabel->setWordWrap(true);
        m_statusLabel->setTextFormat(Qt::PlainText);
        m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        connect(m_testBtn, &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::runConnectivityTest);
        testRow->addWidget(m_testBtn);
        testRow->addWidget(m_statusLabel, 1);
        form->addRow(QString(), testRow);

        fields->setWidget(rightHost);
        fields->setSizeAdjustPolicy(QAbstractScrollArea::AdjustIgnored);
        splitLay->addWidget(fields, 1);
        tabs->addTab(tabApi, QStringLiteral("模型配置"));

        // Tab 2: 全栈内核工具注册表
        auto* tabTools = new QWidget(tabs);
        auto* tv = new QVBoxLayout(tabTools);
        tv->setContentsMargins(12, 12, 12, 12);
        tv->setSpacing(g);

        auto* tbl = new QTableWidget(toolCatalog.size(), 3, tabTools);
        tbl->setHorizontalHeaderLabels({QStringLiteral("所属领域"), QStringLiteral("工具名称"), QStringLiteral("说明")});
        tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setStretchLastSection(true);
        tbl->verticalHeader()->setVisible(false);
        tbl->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        tbl->setWordWrap(false);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
        tbl->setAlternatingRowColors(true);
        for (int i = 0; i < toolCatalog.size(); ++i)
        {
            tbl->setItem(i, 0, new QTableWidgetItem(toolCatalog[i].domain));
            tbl->setItem(i, 1, new QTableWidgetItem(toolCatalog[i].name));
            tbl->setItem(i, 2, new QTableWidgetItem(toolCatalog[i].summary));
            tbl->item(i, 2)->setToolTip(toolCatalog[i].summary);
        }
        tv->addWidget(tbl, 1);
        tabs->addTab(tabTools, QStringLiteral("工具列表 (%1)").arg(toolCatalog.size()));

        root->addWidget(tabs, 1);

        // 底部确认栏
        auto* botRow = new QHBoxLayout();
        botRow->setSpacing(g);
        auto* btnSave   = new QPushButton(QStringLiteral("保存全部配置"), this);
        btnSave->setObjectName(QStringLiteral("mxXmPrimaryBtn"));
        btnSave->setProperty("primary", true);
        btnSave->setMinimumWidth(110);
        btnSave->setCursor(Qt::PointingHandCursor);
        btnSave->setToolTip(QStringLiteral("保存全部配置档修改并立即应用"));
        auto* btnCancel = new QPushButton(QStringLiteral("取消"), this);
        btnCancel->setObjectName(QStringLiteral("mxXmSecondaryBtn"));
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
            m_statusLabel->setText(QStringLiteral("已选择 %1，保存后生效")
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
            m_modelCombo->lineEdit()->home(false);
            if (const int mi = m_modeCombo->findData(tpl.config.apiMode); mi >= 0)
                m_modeCombo->setCurrentIndex(mi);
            if (m_profileNameEdit->text().trimmed().isEmpty()) {
                m_profileNameEdit->setText(tpl.displayName);
                m_profileNameEdit->home(false);
            }
            updateOfflineFieldStates();
            commitEditorToSelectedProfile();
            refreshProfileListWidget(m_editingProfileId);
            m_statusLabel->setText(QStringLiteral("已套用 %1 连接参数模板").arg(m_presetCombo->currentText()));
        });
        connect(btnResetPrompt, &QPushButton::clicked, this, [this] {
            m_systemPromptEdit->setPlainText(LlmConfigStore::defaultFullStackSystemPrompt());
            m_statusLabel->setText(QStringLiteral("已恢复默认提示词"));
        });

        connect(btnSave,   &QPushButton::clicked, this, &MxXiaoMaiConfigDialog::saveAndAccept);
        connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);

        refreshProfileListWidget(m_registry.activeProfileId);
        loadProfileIntoEditor(m_registry.activeProfileId);
        XiaoMaiUi::applyConfig(this);
        m_modelCombo->view()->setTextElideMode(Qt::ElideMiddle);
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
                ? QStringLiteral("本地工具")
                : QStringLiteral("%1 · %2").arg(
                      p.config.providerName.isEmpty() ? QStringLiteral("自定义") : p.config.providerName,
                      p.config.model.isEmpty() ? QStringLiteral("未设模型") : p.config.model);
            const QString label = QStringLiteral("%1%2\n   %3")
                .arg(isAct ? QStringLiteral("当前 · ") : QString(),
                     p.displayName.isEmpty() ? QStringLiteral("未命名配置") : p.displayName,
                     sub);
            auto* it = new QListWidgetItem(label, m_profileList);
            it->setData(Qt::UserRole, p.profileId);
            it->setToolTip(label);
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
        m_showKey->setChecked(false);
        m_statusLabel->clear();
        m_editingProfileId = prof->profileId;

        m_profileNameEdit->setText(prof->displayName);
        m_profileNameEdit->home(false);
        if (const int pi = m_presetCombo->findData(prof->presetKind); pi >= 0)
            m_presetCombo->setCurrentIndex(pi);
        m_chkOfflineEngine->setChecked(prof->config.forceOfflineEngine);
        m_providerEdit->setText(prof->config.providerName);
        m_baseUrlEdit->setText(prof->config.baseUrl);
        m_apiKeyEdit->setText(prof->config.apiKey);

        const auto id = prof->config.model.trimmed();
        loadModelList(m_modelCombo, id.isEmpty() ? QStringList{} : QStringList{id});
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
            m_btnActivateProfile->setText(alreadyAct ? QStringLiteral("当前配置") : QStringLiteral("设为当前"));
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
                 m_showKey, m_modeCombo, m_tempSpin, m_maxTokensSpin})
        {
            if (w)
                w->setEnabled(!offline);
        }
        if (offline) m_showKey->setChecked(false);
        m_fetchModelsBtn->setEnabled(!offline && !m_fetching);
        m_testBtn->setEnabled(!offline && !m_testing);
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
        m_statusLabel->setText(QStringLiteral("已选择 %1，保存后生效").arg(m_profileNameEdit->text().trimmed()));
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
        const QString sourceProfile = m_editingProfileId;
        std::thread([cfg, alive, self, sourceProfile] {
            QStringList models;
            QString ep, err;
            int lat = 0;
            const bool ok = LlmClient::fetchModels(cfg, models, &ep, &lat, &err);
            if (!alive->load() || !self)
                return;
            QMetaObject::invokeMethod(self.data(), [=] {
                if (!self) return;
                self->m_fetching = false;
                self->updateOfflineFieldStates();
                self->m_fetchModelsBtn->setText(QStringLiteral("获取模型列表"));
                if (self->m_editingProfileId != sourceProfile || self->m_chkOfflineEngine->isChecked()
                    || self->m_baseUrlEdit->text().trimmed() != cfg.baseUrl)
                    return;
                if (!ok)
                {
                    self->m_statusLabel->setText(QStringLiteral("获取模型列表失败 · %1：%2").arg(ep, err));
                    return;
                }
                refreshModels(self->m_modelCombo, models);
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
            m_statusLabel->setText(QStringLiteral("仅用本地工具，无需测试连接"));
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
        const QString sourceProfile = m_editingProfileId;
        std::thread([cfg, alive, self, sourceProfile] {
            QString reply, ep, err;
            int lat = 0;
            const bool ok = LlmClient::testConnection(cfg, &reply, &ep, &lat, &err);
            if (!alive->load() || !self)
                return;
            QMetaObject::invokeMethod(self.data(), [=] {
                if (!self) return;
                self->m_testing = false;
                self->updateOfflineFieldStates();
                self->m_testBtn->setText(QStringLiteral("测试连接"));
                if (self->m_editingProfileId != sourceProfile || self->m_chkOfflineEngine->isChecked()
                    || self->m_baseUrlEdit->text().trimmed() != cfg.baseUrl)
                    return;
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
