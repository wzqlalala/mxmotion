#pragma execution_character_set("utf-8")
#include "MotionLlmConfigDialog.h"
#include "XiaoMaiPanelUi.h"
#include <QScrollArea>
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
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace MxMotionExt {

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

LlmConfigDialog::LlmConfigDialog(QWidget* parent) : QDialog(parent)
{
    using MxFunctions::UiMetrics;
    setWindowTitle(QStringLiteral("小迈助手设置"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    resize(680, 540);
    setMinimumSize(520, 380);
    setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);
    const int g = UiMetrics::rowGap();
    const int inset = UiMetrics::windowInset();
    const LlmProviderConfig cfg = LlmConfigStore::load();

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(inset, inset, inset, inset);
    root->setSpacing(g);
    auto* tabs = new QTabWidget(this);
    auto* page = new QScrollArea(tabs);
    page->setWidgetResizable(true);
    page->setFrameShape(QFrame::NoFrame);
    auto* tabApi = new QWidget(page);
    auto* apiV = new QVBoxLayout(tabApi);
    apiV->setContentsMargins(inset, inset, inset, inset);
    apiV->setSpacing(g);
    auto* form = new QFormLayout();
    form->setHorizontalSpacing(UiMetrics::columnGap());
    form->setVerticalSpacing(g);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    auto* presetRow = new QHBoxLayout();
    presetRow->setSpacing(g);
    auto* preset = new QComboBox(tabApi);
    preset->addItems({QStringLiteral("云端兼容接口"), QStringLiteral("本地 Ollama"), QStringLiteral("内网 vLLM")});
    preset->setCurrentIndex(cfg.providerName.contains("Ollama", Qt::CaseInsensitive) ? 1 :
                            cfg.providerName.contains("vLLM", Qt::CaseInsensitive) ? 2 : 0);
    preset->setToolTip(QStringLiteral("选择服务模板，点击应用后填入连接参数"));
    auto* apply = new QPushButton(QStringLiteral("应用预设"), tabApi);
    apply->setToolTip(QStringLiteral("填入服务参数，本地或内网预设会清空访问密钥"));
    presetRow->addWidget(preset, 1);
    presetRow->addWidget(apply);
    form->addRow(QStringLiteral("服务预设"), presetRow);

    providerEdit_ = new QLineEdit(cfg.providerName, tabApi);
    providerEdit_->setPlaceholderText(QStringLiteral("服务名称"));
    form->addRow(QString::fromUtf8("服务名称"), providerEdit_);

    baseUrlEdit_ = new QLineEdit(cfg.baseUrl, tabApi);
    baseUrlEdit_->setToolTip(QStringLiteral("模型服务的基础地址"));
    baseUrlEdit_->setPlaceholderText(QString::fromUtf8("https://api.openai.com/v1"));
    form->addRow(QString::fromUtf8("接口地址"), baseUrlEdit_);

    auto* keyRow = new QHBoxLayout();
    keyRow->setContentsMargins(0, 0, 0, 0);
    keyRow->setSpacing(g);
    apiKeyEdit_ = new QLineEdit(cfg.apiKey, tabApi);
    apiKeyEdit_->setEchoMode(QLineEdit::Password);
    apiKeyEdit_->setPlaceholderText(QString::fromUtf8("本地或内网服务可留空"));
    auto* showKeyChk = new QCheckBox(QString::fromUtf8("显示密钥"), tabApi);
    connect(showKeyChk, &QCheckBox::toggled, this, [this](bool on) {
        apiKeyEdit_->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
    });
    keyRow->addWidget(apiKeyEdit_, 1);
    keyRow->addWidget(showKeyChk);
    form->addRow(QString::fromUtf8("访问密钥"), keyRow);

    auto* modelRow = new QHBoxLayout();
    modelRow->setContentsMargins(0, 0, 0, 0);
    modelRow->setSpacing(g);
    modelCombo_ = new QComboBox(tabApi);
    modelCombo_->setEditable(true);
    modelCombo_->setInsertPolicy(QComboBox::NoInsert);
    modelCombo_->lineEdit()->setPlaceholderText(QString::fromUtf8("手动输入或从列表中选择"));
    watchIdentifier(modelCombo_->lineEdit(), modelCombo_);
    if (!cfg.model.trimmed().isEmpty())
        loadModelList(modelCombo_, {cfg.model.trimmed()});
    fetchModelsBtn_ = new QPushButton(QString::fromUtf8("获取模型列表"), tabApi);
    fetchModelsBtn_->setCursor(Qt::PointingHandCursor);
    fetchModelsBtn_->setMinimumWidth(116);
    fetchModelsBtn_->setToolTip(QString::fromUtf8("从 API 端点 GET /v1/models 拉取全部可用模型列表"));
    connect(fetchModelsBtn_, &QPushButton::clicked, this, &LlmConfigDialog::runFetchModels);
    modelRow->addWidget(modelCombo_, 1);
    modelRow->addWidget(fetchModelsBtn_);
    form->addRow(QString::fromUtf8("模型标识"), modelRow);

    modeCombo_ = new QComboBox(tabApi);
    modeCombo_->setToolTip(QStringLiteral("自动选择 Chat Completions 或 Responses，也可指定协议"));
    modeCombo_->addItem(QString::fromUtf8("自动选择"), "auto");
    modeCombo_->addItem(QString::fromUtf8("Chat Completions"), "chat_completions");
    modeCombo_->addItem(QString::fromUtf8("Responses"), "responses");
    const int mi = modeCombo_->findData(cfg.apiMode);
    if (mi >= 0) modeCombo_->setCurrentIndex(mi);
    form->addRow(QString::fromUtf8("接口协议"), modeCombo_);

    auto* paramRow = new QHBoxLayout();
    paramRow->setSpacing(g);
    tempSpin_ = new QDoubleSpinBox(tabApi);
    tempSpin_->setRange(0.0, 2.0);
    tempSpin_->setSingleStep(0.1);
    tempSpin_->setDecimals(2);
    tempSpin_->setValue(cfg.temperature);
    maxTokensSpin_ = new QSpinBox(tabApi);
    maxTokensSpin_->setRange(128, 32768);
    maxTokensSpin_->setSingleStep(256);
    maxTokensSpin_->setValue(cfg.maxTokens);
    tempSpin_->setToolTip(QStringLiteral("控制采样的随机程度"));
    paramRow->addWidget(tempSpin_);
    paramRow->addSpacing(8);
    paramRow->addWidget(new QLabel(QString::fromUtf8("最大输出 (Token)"), tabApi));
    paramRow->addWidget(maxTokensSpin_);
    form->addRow(QString::fromUtf8("采样温度"), paramRow);

    apiV->addLayout(form);

    connect(apply, &QPushButton::clicked, this, [this, preset]() {
        if (preset->currentIndex() == 0) {
            providerEdit_->setText(QString::fromUtf8("OpenAI Compatible"));
            if (baseUrlEdit_->text().trimmed().isEmpty() || baseUrlEdit_->text().contains("127.0.0.1") || baseUrlEdit_->text().contains("localhost")) {
                baseUrlEdit_->setText("https://api.openai.com/v1");
            }
            const int idx = modeCombo_->findData("auto");
            if (idx >= 0) modeCombo_->setCurrentIndex(idx);
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::primaryHex()));
            testStatusLabel_->setText(QString::fromUtf8("已切换至云端兼容预设：填入接口地址与密钥后点击获取模型列表。"));
        } else if (preset->currentIndex() == 1) {
            providerEdit_->setText(QString::fromUtf8("Ollama Local"));
            baseUrlEdit_->setText("http://127.0.0.1:11434/v1");
            apiKeyEdit_->clear();
            modelCombo_->setCurrentText("qwen2.5:14b");
            modelCombo_->lineEdit()->home(false);
            const int idx = modeCombo_->findData("chat_completions");
            if (idx >= 0) modeCombo_->setCurrentIndex(idx);
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::successHex()));
            testStatusLabel_->setText(QString::fromUtf8("已填入本地 Ollama 预设，可点击获取模型列表拉取本机模型。"));
        } else {
            providerEdit_->setText(QString::fromUtf8("Intranet vLLM"));
            baseUrlEdit_->setText("http://127.0.0.1:8000/v1");
            apiKeyEdit_->clear();
            modelCombo_->setCurrentText("Qwen2.5-32B-Instruct");
            modelCombo_->lineEdit()->home(false);
            const int idx = modeCombo_->findData("chat_completions");
            if (idx >= 0) modeCombo_->setCurrentIndex(idx);
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::successHex()));
            testStatusLabel_->setText(QString::fromUtf8("已填入内网 vLLM 预设，请按实际服务器地址修改接口端点。"));
        }
    });

    auto* promptLbl = new QLabel(QStringLiteral("系统提示词"), tabApi);
    apiV->addWidget(promptLbl);
    systemPromptEdit_ = new QPlainTextEdit(cfg.systemPrompt, tabApi);
    systemPromptEdit_->setMinimumHeight(UiMetrics::controlHeight() * 3);
    promptLbl->setBuddy(systemPromptEdit_);
    apiV->addWidget(systemPromptEdit_, 1);

    auto* testRow = new QHBoxLayout();
    testRow->setSpacing(g);
    testBtn_ = new QPushButton(QString::fromUtf8("测试连接"), tabApi);
    testBtn_->setCursor(Qt::PointingHandCursor);
    testBtn_->setMinimumWidth(128);
    testBtn_->setToolTip(QStringLiteral("向当前接口发送测试请求，检查地址与密钥"));
    testStatusLabel_ = new QLabel(tabApi);
    testStatusLabel_->setTextFormat(Qt::PlainText);
    testStatusLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    testStatusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    testStatusLabel_->setObjectName(QStringLiteral("MutedHint"));
    testStatusLabel_->setWordWrap(true);
    connect(testBtn_, &QPushButton::clicked, this, &LlmConfigDialog::runConnectivityTest);
    testRow->addWidget(testBtn_);
    testRow->addWidget(testStatusLabel_, 1);
    form->addRow(QString(), testRow);

    page->setWidget(tabApi);
    tabs->addTab(page, QStringLiteral("模型配置"));

    // Tab 2: Registered CLI Tools & Command Examples
    auto* tabTools = new QWidget(tabs);
    auto* tv = new QVBoxLayout(tabTools);
    tv->setContentsMargins(12, 12, 12, 12);
    tv->setSpacing(g);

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
        {"motion_get_channel",     QString::fromUtf8("支持跨模型按名称/子串精确查询通道时程与统计极值")},
        {"motion_run_python",      QString::fromUtf8("在内置 Python 3.7 + numpy 环境中运行多模型对比与参数扫描脚本")},
        {"motion_export_csv",      QString::fromUtf8("导出已求解方案的全部时程结果至 UTF-8 CSV 文件")},
        {"motion_export_report",   QString::fromUtf8("导出多体仿真分析报告（.docx / .pdf / .html）")},
        {"motion_focus_entity",    QString::fromUtf8("在三维视口中自动切换至目标模型并聚焦高亮指定运动体或运动副")}
    };
    auto* tbl = new QTableWidget(catalog.size(), 2, tabTools);
    tbl->setHorizontalHeaderLabels({QString::fromUtf8("工具名称"), QString::fromUtf8("说明")});
    tbl->horizontalHeader()->setStretchLastSection(true);
    tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tbl->verticalHeader()->setVisible(false);
    tbl->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
    tbl->setWordWrap(false);
    tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
    tbl->setAlternatingRowColors(true);
    for (int i = 0; i < catalog.size(); ++i) {
        tbl->setItem(i, 0, new QTableWidgetItem(catalog[i].name));
        tbl->setItem(i, 1, new QTableWidgetItem(catalog[i].description));
        tbl->item(i, 1)->setToolTip(catalog[i].description);
    }
    tv->addWidget(tbl, 1);

    auto* cliHint = new QPlainTextEdit(tabTools);
    cliHint->setReadOnly(true);
    cliHint->setFixedHeight(84);
    cliHint->setPlainText(QString::fromUtf8(
        "# 无界面批算与内置 Python 3.7 命令流调用示例（兼容 Windows 7 / 10 / 11）:\n"
        "MxMotion.exe --motion-solve model.motion.json --scenario all --export-csv --summary sum.json\n"
        "MxMotion.exe --motion-run-py sweep.py --model model.motion.json --out-log run.log\n"
        "# 底部命令行快捷调用:  motion.info()  |  motion.solve()  |  motion.get_channel(1, \"位置\")"));
    tv->addWidget(cliHint);

    tabs->addTab(tabTools, QString::fromUtf8("工具列表 (%1)").arg(catalog.size()));
    root->addWidget(tabs, 1);

    // 3. 底部明确主次层级按钮栏
    auto* botRow = new QHBoxLayout();
    botRow->setSpacing(g);
    auto* saveBtn = new QPushButton(QString::fromUtf8("保存配置"), this);
    saveBtn->setObjectName(QStringLiteral("PrimaryBtn"));
    saveBtn->setMinimumWidth(108);
    saveBtn->setCursor(Qt::PointingHandCursor);
    auto* cancelBtn = new QPushButton(QString::fromUtf8("取消"), this);
    cancelBtn->setMinimumWidth(84);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    saveBtn->setProperty("primary", true);
    saveBtn->setToolTip(QStringLiteral("保存到 %1").arg(LlmConfigStore::configFilePath()));
    cancelBtn->setToolTip(QStringLiteral("放弃未保存的修改"));
    botRow->addStretch(1);
    botRow->addWidget(saveBtn);
    botRow->addWidget(cancelBtn);
    root->addLayout(botRow);

    connect(saveBtn, &QPushButton::clicked, this, &LlmConfigDialog::saveAndAccept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    XiaoMaiUi::applyConfig(this);
    modelCombo_->view()->setTextElideMode(Qt::ElideMiddle);
    cancelFlag_ = std::make_shared<std::atomic<bool>>(false);
    fetchWatcher_ = new QFutureWatcher<FetchModelsOutcome>(this);
    connect(fetchWatcher_, &QFutureWatcher<FetchModelsOutcome>::finished, this, [this]() {
        const auto res = fetchWatcher_->result();
        fetchModelsBtn_->setEnabled(true);
        fetchModelsBtn_->setText(QString::fromUtf8("获取模型列表"));
        if (!res.ok) {
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::errorHex()));
            testStatusLabel_->setText(QString::fromUtf8("获取模型失败 (%1): %2").arg(res.endpoint, res.error));
            return;
        }
        refreshModels(modelCombo_, res.models);
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::successHex()));
        testStatusLabel_->setText(QString::fromUtf8("已从 %1 拉取 %2 个可用模型 (%3 ms)，请在下拉列表中选择")
                                  .arg(res.endpoint).arg(res.models.size()).arg(res.latencyMs));
        if (!focusWidget() || fetchModelsBtn_->hasFocus()) modelCombo_->showPopup();
    });

    testWatcher_ = new QFutureWatcher<TestConnOutcome>(this);
    connect(testWatcher_, &QFutureWatcher<TestConnOutcome>::finished, this, [this]() {
        const auto res = testWatcher_->result();
        testBtn_->setEnabled(true);
        testBtn_->setText(QString::fromUtf8("测试连接"));
        if (res.ok) {
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::successHex()));
            testStatusLabel_->setText(QString::fromUtf8("连接成功 (%1 ms · %2) — 返回: %3")
                                      .arg(res.latencyMs).arg(res.endpoint, res.reply.left(80)));
        } else {
            testStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::errorHex()));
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
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::errorHex()));
        testStatusLabel_->setText(QString::fromUtf8("请先填写接口地址，云端接口还需填写接口密钥。"));
        return;
    }

    fetchModelsBtn_->setEnabled(false);
    fetchModelsBtn_->setText(QString::fromUtf8("拉取中..."));
    testStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::primaryHex()));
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
        testStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::errorHex()));
        testStatusLabel_->setText(QString::fromUtf8("请先填写接口地址与模型名称，云端接口还需填写接口密钥。"));
        return;
    }

    testBtn_->setEnabled(false);
    testBtn_->setText(QString::fromUtf8("测试中..."));
    testStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::primaryHex()));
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
