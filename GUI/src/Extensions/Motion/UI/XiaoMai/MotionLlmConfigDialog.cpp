#pragma execution_character_set("utf-8")
#include "MotionLlmConfigDialog.h"
#include "MotionFloatingTheme.h"
#include "ThemeManager.h"
#include "UiPalette.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace MxMotionExt {

LlmConfigDialog::LlmConfigDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(QString::fromUtf8("MxSim.Motion AI 模型与工程工具配置"));
    resize(780, 630);
    setMinimumSize(700, 560);

    // 启用统一中性卡片样式，颜色全部走 UiPalette 动态令牌
    setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);
    const bool dark = MotionFloatingTheme::isDarkThemeActive();
    setStyleSheet(MotionFloatingTheme::modernDialogQss(dark) + QString::fromUtf8(
        "\nQTableWidget { background-color: %1; alternate-background-color: %2; color: %3; "
        "border: 1px solid %4; border-radius: 0px; gridline-color: %4; font-size: 12px; }"
        "\nQHeaderView::section { background-color: %5; color: %3; border: none; "
        "border-right: 1px solid %4; border-bottom: 1px solid %4; padding: 5px 8px; font-size: 12px; font-weight: 600; }"
        "\nQPushButton#PresetPillBtn { background-color: %2; border: 1px solid %4; border-radius: 4px; "
        "color: %3; font-size: 12px; font-weight: 600; padding: 4px 12px; min-height: 26px; }"
        "\nQPushButton#PresetPillBtn:hover { background-color: %6; border-color: %7; color: %8; }"
    )
        .arg(MxFunctions::UiPalette::surfaceHex())
        .arg(MxFunctions::UiPalette::panelHex())
        .arg(MxFunctions::UiPalette::textHex())
        .arg(MxFunctions::UiPalette::borderHex())
        .arg(MxFunctions::UiPalette::headerHex())
        .arg(MxFunctions::UiPalette::hoverHex())
        .arg(MxFunctions::UiPalette::primaryHex())
        .arg(MxFunctions::UiPalette::selectedTextHex()));

    const LlmProviderConfig cfg = LlmConfigStore::load();

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // 1. 顶部钛银卡片头部横幅
    auto* heroCard = new QFrame(this);
    heroCard->setObjectName(QStringLiteral("DialogCardPane"));
    auto* hv = new QVBoxLayout(heroCard);
    hv->setContentsMargins(14, 10, 14, 10);
    hv->setSpacing(4);

    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(8);
    auto* heroTitle = new QLabel(QString::fromUtf8("小迈 AI 大模型接入与多体工具集"), heroCard);
    heroTitle->setObjectName(QStringLiteral("DialogHeroTitle"));
    auto* heroBadge = new QLabel(QString::fromUtf8("14 项确定性多体工具"), heroCard);
    heroBadge->setObjectName(QStringLiteral("DialogBadge"));
    titleRow->addWidget(heroTitle);
    titleRow->addWidget(heroBadge);
    titleRow->addStretch(1);
    hv->addLayout(titleRow);

    auto* banner = new QLabel(QString::fromUtf8(
        "支持云端 OpenAI 兼容接口与企业内网离线部署，本地 Ollama 与内网 vLLM 免填密钥。"
        "配置后可拉取可用模型并测试连通性，直接调用多体建模、求解、结果通道与内置 Python 3.7 工具。"), heroCard);
    banner->setObjectName(QStringLiteral("MutedHint"));
    banner->setWordWrap(true);
    hv->addWidget(banner);
    root->addWidget(heroCard);

    // 2. 主卡片选项卡区域
    auto* tabs = new QTabWidget(this);

    // Tab 1: Provider & API Configuration
    auto* tabApi = new QWidget(tabs);
    auto* apiV = new QVBoxLayout(tabApi);
    apiV->setContentsMargins(14, 12, 14, 12);
    apiV->setSpacing(10);

    // 一键预设栏（充足按钮宽，杜绝截断）
    auto* presetRow = new QHBoxLayout();
    presetRow->setSpacing(8);
    auto* presetLbl = new QLabel(QString::fromUtf8("快速预设:"), tabApi);
    presetLbl->setStyleSheet(QStringLiteral("font-weight:600;"));
    auto* presetCloudBtn  = new QPushButton(QString::fromUtf8("云端 OpenAI 兼容"), tabApi);
    auto* presetOllamaBtn = new QPushButton(QString::fromUtf8("本地 Ollama"), tabApi);
    auto* presetVllmBtn   = new QPushButton(QString::fromUtf8("内网 vLLM"), tabApi);
    presetCloudBtn->setMinimumWidth(134);
    presetOllamaBtn->setMinimumWidth(148);
    presetVllmBtn->setMinimumWidth(148);
    for (QPushButton* b : {presetCloudBtn, presetOllamaBtn, presetVllmBtn}) {
        b->setObjectName(QStringLiteral("PresetPillBtn"));
        b->setCursor(Qt::PointingHandCursor);
    }
    presetRow->addWidget(presetLbl);
    presetRow->addWidget(presetCloudBtn);
    presetRow->addWidget(presetOllamaBtn);
    presetRow->addWidget(presetVllmBtn);
    presetRow->addStretch(1);
    apiV->addLayout(presetRow);

    auto* form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(8);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    providerEdit_ = new QLineEdit(cfg.providerName, tabApi);
    providerEdit_->setPlaceholderText(QString::fromUtf8("OpenAI Compatible / DeepSeek / Ollama"));
    form->addRow(QString::fromUtf8("供应商名称:"), providerEdit_);

    baseUrlEdit_ = new QLineEdit(cfg.baseUrl, tabApi);
    baseUrlEdit_->setPlaceholderText(QString::fromUtf8("https://api.openai.com/v1"));
    form->addRow(QString::fromUtf8("接口地址:"), baseUrlEdit_);

    auto* keyRow = new QHBoxLayout();
    keyRow->setContentsMargins(0, 0, 0, 0);
    keyRow->setSpacing(8);
    apiKeyEdit_ = new QLineEdit(cfg.apiKey, tabApi);
    apiKeyEdit_->setEchoMode(QLineEdit::Password);
    apiKeyEdit_->setPlaceholderText(QString::fromUtf8("sk-xxxxxxxxxxxxxxxx，本地与内网服务可留空"));
    auto* showKeyChk = new QCheckBox(QString::fromUtf8("显示密钥"), tabApi);
    connect(showKeyChk, &QCheckBox::toggled, this, [this](bool on) {
        apiKeyEdit_->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
    });
    keyRow->addWidget(apiKeyEdit_, 1);
    keyRow->addWidget(showKeyChk);
    form->addRow(QString::fromUtf8("接口密钥:"), keyRow);

    auto* modelRow = new QHBoxLayout();
    modelRow->setContentsMargins(0, 0, 0, 0);
    modelRow->setSpacing(8);
    modelCombo_ = new QComboBox(tabApi);
    modelCombo_->setEditable(true);
    modelCombo_->setInsertPolicy(QComboBox::NoInsert);
    modelCombo_->lineEdit()->setPlaceholderText(QString::fromUtf8("点击右侧获取模型列表拉取，或手动输入模型名"));
    if (!cfg.model.trimmed().isEmpty()) {
        modelCombo_->addItem(cfg.model.trimmed());
        modelCombo_->setCurrentText(cfg.model.trimmed());
    }
    fetchModelsBtn_ = new QPushButton(QString::fromUtf8("获取模型列表"), tabApi);
    fetchModelsBtn_->setCursor(Qt::PointingHandCursor);
    fetchModelsBtn_->setMinimumWidth(116);
    fetchModelsBtn_->setToolTip(QString::fromUtf8("从 API 端点 GET /v1/models 拉取全部可用模型列表"));
    connect(fetchModelsBtn_, &QPushButton::clicked, this, &LlmConfigDialog::runFetchModels);
    modelRow->addWidget(modelCombo_, 1);
    modelRow->addWidget(fetchModelsBtn_);
    form->addRow(QString::fromUtf8("模型名称:"), modelRow);

    modeCombo_ = new QComboBox(tabApi);
    modeCombo_->addItem(QString::fromUtf8("自动兼容 Chat Completions 与 Responses"), "auto");
    modeCombo_->addItem(QString::fromUtf8("Chat Completions 协议"), "chat_completions");
    modeCombo_->addItem(QString::fromUtf8("Responses 协议"), "responses");
    const int mi = modeCombo_->findData(cfg.apiMode);
    if (mi >= 0) modeCombo_->setCurrentIndex(mi);
    form->addRow(QString::fromUtf8("接口协议:"), modeCombo_);

    auto* paramRow = new QHBoxLayout();
    paramRow->setSpacing(10);
    tempSpin_ = new QDoubleSpinBox(tabApi);
    tempSpin_->setRange(0.0, 2.0);
    tempSpin_->setSingleStep(0.1);
    tempSpin_->setDecimals(2);
    tempSpin_->setMinimumWidth(78);
    tempSpin_->setValue(cfg.temperature);
    maxTokensSpin_ = new QSpinBox(tabApi);
    maxTokensSpin_->setRange(128, 32768);
    maxTokensSpin_->setSingleStep(256);
    maxTokensSpin_->setMinimumWidth(92);
    maxTokensSpin_->setValue(cfg.maxTokens);
    paramRow->addWidget(new QLabel(QString::fromUtf8("Temperature:"), tabApi));
    paramRow->addWidget(tempSpin_);
    paramRow->addSpacing(8);
    paramRow->addWidget(new QLabel(QString::fromUtf8("Max Tokens:"), tabApi));
    paramRow->addWidget(maxTokensSpin_);
    paramRow->addStretch(1);
    form->addRow(QString::fromUtf8("采样参数:"), paramRow);

    apiV->addLayout(form);

    connect(presetCloudBtn, &QPushButton::clicked, this, [this]() {
        providerEdit_->setText(QString::fromUtf8("OpenAI Compatible"));
        if (baseUrlEdit_->text().trimmed().isEmpty() || baseUrlEdit_->text().contains("127.0.0.1") || baseUrlEdit_->text().contains("localhost")) {
            baseUrlEdit_->setText("https://api.openai.com/v1");
        }
        const int idx = modeCombo_->findData("auto");
        if (idx >= 0) modeCombo_->setCurrentIndex(idx);
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(MxFunctions::UiPalette::primaryHex()));
        testStatusLabel_->setText(QString::fromUtf8("已切换至云端兼容预设：填入接口地址与密钥后点击获取模型列表。"));
    });
    connect(presetOllamaBtn, &QPushButton::clicked, this, [this]() {
        providerEdit_->setText(QString::fromUtf8("Ollama Local"));
        baseUrlEdit_->setText("http://127.0.0.1:11434/v1");
        apiKeyEdit_->clear();
        modelCombo_->setCurrentText("qwen2.5:14b");
        const int idx = modeCombo_->findData("chat_completions");
        if (idx >= 0) modeCombo_->setCurrentIndex(idx);
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600; font-size:12px;").arg(MxFunctions::UiPalette::successHex()));
        testStatusLabel_->setText(QString::fromUtf8("已填入本地 Ollama 预设，可点击获取模型列表拉取本机模型。"));
    });
    connect(presetVllmBtn, &QPushButton::clicked, this, [this]() {
        providerEdit_->setText(QString::fromUtf8("Intranet vLLM"));
        baseUrlEdit_->setText("http://127.0.0.1:8000/v1");
        apiKeyEdit_->clear();
        modelCombo_->setCurrentText("Qwen2.5-32B-Instruct");
        const int idx = modeCombo_->findData("chat_completions");
        if (idx >= 0) modeCombo_->setCurrentIndex(idx);
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600; font-size:12px;").arg(MxFunctions::UiPalette::successHex()));
        testStatusLabel_->setText(QString::fromUtf8("已填入内网 vLLM 预设，请按实际服务器地址修改接口端点。"));
    });

    auto* promptLbl = new QLabel(QString::fromUtf8("系统提示词:"), tabApi);
    promptLbl->setStyleSheet(QStringLiteral("font-weight:600;"));
    apiV->addWidget(promptLbl);

    systemPromptEdit_ = new QPlainTextEdit(cfg.systemPrompt, tabApi);
    systemPromptEdit_->setFixedHeight(96);
    apiV->addWidget(systemPromptEdit_);

    auto* testRow = new QHBoxLayout();
    testRow->setSpacing(10);
    testBtn_ = new QPushButton(QString::fromUtf8("测试接口连通性"), tabApi);
    testBtn_->setCursor(Qt::PointingHandCursor);
    testBtn_->setMinimumWidth(128);
    testStatusLabel_ = new QLabel(QString::fromUtf8("配置路径：%1").arg(LlmConfigStore::configFilePath()), tabApi);
    testStatusLabel_->setObjectName(QStringLiteral("MutedHint"));
    testStatusLabel_->setWordWrap(true);
    connect(testBtn_, &QPushButton::clicked, this, &LlmConfigDialog::runConnectivityTest);
    testRow->addWidget(testBtn_);
    testRow->addWidget(testStatusLabel_, 1);
    apiV->addLayout(testRow);

    tabs->addTab(tabApi, QString::fromUtf8("大模型接口配置"));

    // Tab 2: Registered CLI Tools & Command Examples
    auto* tabTools = new QWidget(tabs);
    auto* tv = new QVBoxLayout(tabTools);
    tv->setContentsMargins(12, 12, 12, 12);
    tv->setSpacing(10);

    struct MotionToolItem { QString name; QString description; };
    const QVector<MotionToolItem> catalog = {
        {"motion_list_models",     QString::fromUtf8("遍历工作区已打开的全部多体模型（如 多体动力学-1/2）及方案求解状态")},
        {"motion_switch_model",    QString::fromUtf8("按 modelId 或名称主动切换当前活动模型及三维视口上下文")},
        {"motion_get_model_info",  QString::fromUtf8("查询指定或当前活动多体模型的实体计数、来源文件与工作区模型概览")},
        {"motion_list_entities",   QString::fromUtf8("列出指定模型与集合（bodies/joints/springs/drives/contacts/scenarios 等）全部实体")},
        {"motion_get_param",       QString::fromUtf8("支持跨模型读取指定实体的任意数值或配置参数")},
        {"motion_set_param",       QString::fromUtf8("校验并修改指定模型实体参数（自动记录撤销快照并刷新模型树）")},
        {"motion_add_entity",      QString::fromUtf8("向模型新增运动体、运动副、弹簧、驱动、传感器或求解方案")},
        {"motion_delete_entity",   QString::fromUtf8("删除指定实体并同步更新关联状态")},
        {"motion_clone_scenario",  QString::fromUtf8("克隆并派生动力学/运动学/准静态/静平衡对比工况")},
        {"motion_solve",           QString::fromUtf8("支持跨模型执行单工况或全工况真实多体求解并返回帧数与诊断信息")},
        {"motion_list_channels",   QString::fromUtf8("支持跨模型列出已求解方案的全部结果通道及峰值/均值/RMS 统计")},
        {"motion_get_channel",     QString::fromUtf8("支持跨模型按名称/子串精确查询通道时程与统计极值（零幻觉依据）")},
        {"motion_run_python",      QString::fromUtf8("在内置 Python 3.7 + numpy 环境中运行多模型对比与参数扫描脚本")},
        {"motion_export_csv",      QString::fromUtf8("导出已求解方案的全部时程结果至 UTF-8 CSV 文件")},
        {"motion_export_report",   QString::fromUtf8("导出多体仿真分析报告（.docx / .pdf / .html）")},
        {"motion_focus_entity",    QString::fromUtf8("在三维视口中自动切换至目标模型并聚焦高亮指定运动体或运动副")}
    };
    auto* tbl = new QTableWidget(catalog.size(), 2, tabTools);
    tbl->setHorizontalHeaderLabels({QString::fromUtf8("工具命令名"), QString::fromUtf8("多体工程能力说明")});
    tbl->horizontalHeader()->setStretchLastSection(true);
    tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tbl->verticalHeader()->setVisible(false);
    tbl->verticalHeader()->setDefaultSectionSize(28);
    tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
    tbl->setAlternatingRowColors(true);
    for (int i = 0; i < catalog.size(); ++i) {
        tbl->setItem(i, 0, new QTableWidgetItem(catalog[i].name));
        tbl->setItem(i, 1, new QTableWidgetItem(catalog[i].description));
    }
    tv->addWidget(tbl, 1);

    auto* cliHint = new QPlainTextEdit(tabTools);
    cliHint->setReadOnly(true);
    cliHint->setFixedHeight(84);
    cliHint->setStyleSheet(QStringLiteral("font-family: Consolas, 'Microsoft YaHei UI', monospace; font-size: 11px;"));
    cliHint->setPlainText(QString::fromUtf8(
        "# 无界面批算与内置 Python 3.7 命令流调用示例（兼容 Windows 7 / 10 / 11）:\n"
        "MxMotion.exe --motion-solve model.motion.json --scenario all --export-csv --summary sum.json\n"
        "MxMotion.exe --motion-run-py sweep.py --model model.motion.json --out-log run.log\n"
        "# 底部命令行快捷调用:  motion.info()  |  motion.solve()  |  motion.get_channel(1, \"位置\")"));
    tv->addWidget(cliHint);

    tabs->addTab(tabTools, QString::fromUtf8("内置工程工具 %1 项").arg(catalog.size()));
    root->addWidget(tabs, 1);

    // 3. 底部明确主次层级按钮栏
    auto* botRow = new QHBoxLayout();
    botRow->setSpacing(8);
    auto* botHint = new QLabel(QString::fromUtf8("修改后点击保存配置立即生效，无需重启软件"), this);
    botHint->setObjectName(QStringLiteral("MutedHint"));
    auto* saveBtn = new QPushButton(QString::fromUtf8("保存配置"), this);
    saveBtn->setObjectName(QStringLiteral("PrimaryBtn"));
    saveBtn->setMinimumWidth(108);
    saveBtn->setCursor(Qt::PointingHandCursor);
    auto* cancelBtn = new QPushButton(QString::fromUtf8("取消"), this);
    cancelBtn->setMinimumWidth(84);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    botRow->addWidget(botHint, 1);
    botRow->addWidget(saveBtn);
    botRow->addWidget(cancelBtn);
    root->addLayout(botRow);

    connect(saveBtn, &QPushButton::clicked, this, &LlmConfigDialog::saveAndAccept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    cancelFlag_ = std::make_shared<std::atomic<bool>>(false);
    fetchWatcher_ = new QFutureWatcher<FetchModelsOutcome>(this);
    connect(fetchWatcher_, &QFutureWatcher<FetchModelsOutcome>::finished, this, [this]() {
        const auto res = fetchWatcher_->result();
        fetchModelsBtn_->setEnabled(true);
        fetchModelsBtn_->setText(QString::fromUtf8("获取模型列表"));
        if (!res.ok) {
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(MxFunctions::UiPalette::errorHex()));
            testStatusLabel_->setText(QString::fromUtf8("获取模型失败 (%1): %2").arg(res.endpoint, res.error));
            return;
        }
        const QString prevText = modelCombo_->currentText().trimmed();
        modelCombo_->clear();
        modelCombo_->addItems(res.models);
        if (!prevText.isEmpty() && res.models.contains(prevText)) {
            modelCombo_->setCurrentText(prevText);
        } else if (!res.models.isEmpty()) {
            modelCombo_->setCurrentIndex(0);
        }
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600; font-size:12px;").arg(MxFunctions::UiPalette::successHex()));
        testStatusLabel_->setText(QString::fromUtf8("已从 %1 拉取 %2 个可用模型 (%3 ms)，请在下拉列表中选择")
                                  .arg(res.endpoint).arg(res.models.size()).arg(res.latencyMs));
        modelCombo_->showPopup();
    });

    testWatcher_ = new QFutureWatcher<TestConnOutcome>(this);
    connect(testWatcher_, &QFutureWatcher<TestConnOutcome>::finished, this, [this]() {
        const auto res = testWatcher_->result();
        testBtn_->setEnabled(true);
        testBtn_->setText(QString::fromUtf8("测试接口连通性"));
        if (res.ok) {
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600; font-size:12px;").arg(MxFunctions::UiPalette::successHex()));
            testStatusLabel_->setText(QString::fromUtf8("连接成功 (%1 ms · %2) — 返回: %3")
                                      .arg(res.latencyMs).arg(res.endpoint, res.reply.left(80)));
        } else {
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(MxFunctions::UiPalette::errorHex()));
            testStatusLabel_->setText(QString::fromUtf8("连接失败: %1").arg(res.error));
        }
    });
}

LlmConfigDialog::~LlmConfigDialog()
{
    if (cancelFlag_)
        cancelFlag_->store(true);
    if (fetchWatcher_) {
        disconnect(fetchWatcher_, nullptr, this, nullptr);
        if (fetchWatcher_->isRunning())
            fetchWatcher_->waitForFinished();
    }
    if (testWatcher_) {
        disconnect(testWatcher_, nullptr, this, nullptr);
        if (testWatcher_->isRunning())
            testWatcher_->waitForFinished();
    }
}

LlmProviderConfig LlmConfigDialog::currentConfig() const
{
    LlmProviderConfig c;
    c.providerName = providerEdit_->text().trimmed();
    c.baseUrl      = baseUrlEdit_->text().trimmed();
    c.apiKey       = apiKeyEdit_->text().trimmed();
    c.model        = modelCombo_->currentText().trimmed();
    c.apiMode      = modeCombo_->currentData().toString();
    c.temperature  = tempSpin_->value();
    c.maxTokens    = maxTokensSpin_->value();
    c.systemPrompt = systemPromptEdit_->toPlainText().trimmed();
    return c;
}

void LlmConfigDialog::runFetchModels()
{
    if (fetchWatcher_->isRunning()) return;
    const LlmProviderConfig cfg = currentConfig();
    if (cfg.baseUrl.isEmpty() || (!cfg.isLocalEndpoint() && cfg.apiKey.isEmpty())) {
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(MxFunctions::UiPalette::errorHex()));
        testStatusLabel_->setText(QString::fromUtf8("请先填写接口地址，云端接口还需填写接口密钥。"));
        return;
    }

    fetchModelsBtn_->setEnabled(false);
    fetchModelsBtn_->setText(QString::fromUtf8("拉取中..."));
    testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(MxFunctions::UiPalette::primaryHex()));
    testStatusLabel_->setText(QString::fromUtf8("正在拉取 %1/v1/models 可用模型列表...").arg(cfg.baseUrl));

    if (!cancelFlag_) cancelFlag_ = std::make_shared<std::atomic<bool>>(false);
    cancelFlag_->store(false);
    auto cancelPtr = cancelFlag_;
    fetchWatcher_->setFuture(QtConcurrent::run([cfg, cancelPtr]() {
        FetchModelsOutcome o;
        o.ok = LlmClient::fetchModels(cfg, o.models, &o.endpoint, &o.latencyMs, &o.error, cancelPtr.get());
        return o;
    }));
}

void LlmConfigDialog::runConnectivityTest()
{
    if (testWatcher_->isRunning()) return;
    const LlmProviderConfig cfg = currentConfig();
    if (!cfg.isConfigured()) {
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(MxFunctions::UiPalette::errorHex()));
        testStatusLabel_->setText(QString::fromUtf8("请先填写接口地址与模型名称，云端接口还需填写接口密钥。"));
        return;
    }

    testBtn_->setEnabled(false);
    testBtn_->setText(QString::fromUtf8("测试中..."));
    testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(MxFunctions::UiPalette::primaryHex()));
    testStatusLabel_->setText(QString::fromUtf8("正在测试 %1 (%2)...").arg(cfg.baseUrl, cfg.model));

    if (!cancelFlag_) cancelFlag_ = std::make_shared<std::atomic<bool>>(false);
    cancelFlag_->store(false);
    auto cancelPtr = cancelFlag_;
    testWatcher_->setFuture(QtConcurrent::run([cfg, cancelPtr]() {
        TestConnOutcome o;
        o.ok = LlmClient::testConnection(cfg, &o.reply, &o.endpoint, &o.latencyMs, &o.error, cancelPtr.get());
        return o;
    }));
}

void LlmConfigDialog::saveAndAccept()
{
    const LlmProviderConfig cfg = currentConfig();
    QString err;
    if (!LlmConfigStore::save(cfg, &err)) {
        QMessageBox::warning(this, QString::fromUtf8("保存失败"), err);
        return;
    }
    accept();
}

} // namespace MxMotionExt
