#pragma execution_character_set("utf-8")

#include "MotionXiaoMaiController.h"

#include "MotionFloatingTheme.h"
#include "MotionJsonBridge.h"
#include "MotionLlmConfigDialog.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionPythonBridge.h"
#include "MotionWorkbenchSignals.h"
#include "MotionXiaoMaiAssistant.h"
#include "ThemeManager.h"
#include "mGlobalSignals.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QMainWindow>
#include <QMetaObject>
#include <QShortcut>
#include <QTimer>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>

namespace MxMotionExt
{
    namespace
    {
        QJsonObject makeToolSchema(const QString& name,
                                   const QString& description,
                                   const QJsonObject& properties = QJsonObject(),
                                   const QStringList& required = {})
        {
            QJsonObject params;
            params.insert(QStringLiteral("type"), QStringLiteral("object"));
            params.insert(QStringLiteral("properties"), properties);
            if (!required.isEmpty())
                params.insert(QStringLiteral("required"), QJsonArray::fromStringList(required));

            QJsonObject fn;
            fn.insert(QStringLiteral("name"), name);
            fn.insert(QStringLiteral("description"), description);
            fn.insert(QStringLiteral("parameters"), params);

            QJsonObject tool;
            tool.insert(QStringLiteral("type"), QStringLiteral("function"));
            tool.insert(QStringLiteral("function"), fn);
            return tool;
        }

        QJsonObject propStr(const QString& desc)
        {
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                               {QStringLiteral("description"), desc}};
        }

        QJsonObject propInt(const QString& desc)
        {
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                               {QStringLiteral("description"), desc}};
        }

        QJsonObject propObj(const QString& desc)
        {
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                               {QStringLiteral("description"), desc}};
        }
    } // namespace

    MotionXiaoMaiController* MotionXiaoMaiController::instance()
    {
        static MotionXiaoMaiController s_inst;
        return &s_inst;
    }

    MotionXiaoMaiController::MotionXiaoMaiController(QObject* parent)
        : QObject(parent)
    {
    }

    void MotionXiaoMaiController::install(QMainWindow* mainWindow)
    {
        if (!mainWindow || m_mainWindow == mainWindow)
            return;
        m_mainWindow = mainWindow;

        // 纯按需懒加载：启动阶段不解码图片、不创建悬浮窗和定时器，做到 0 启动开销
        auto* sc = new QShortcut(QKeySequence(Qt::Key_F2), mainWindow);
        sc->setContext(Qt::ApplicationShortcut);
        connect(sc, &QShortcut::activated, this, &MotionXiaoMaiController::toggleVisible);

        // 跟随宿主浅/深色主题变化（仅在小迈已创建时生效）
        MechMainWindow::ThemeManager::addDockThemeExtraApplier([this]() { syncTheme(); });
    }

    void MotionXiaoMaiController::ensureAssistant()
    {
        if (m_assistant || !m_mainWindow)
            return;

        m_assistant = new XiaoMaiAssistant(m_mainWindow.data());
        m_assistant->hide();
        syncTheme();
        refreshModelBadge();

        m_assistant->setQueryHandler([this](const QString& prompt, bool isQuickAction) {
            return handleQuickOrChatPrompt(prompt, isQuickAction);
        });

        connect(m_assistant.data(), &XiaoMaiAssistant::quickActionRequested, this, [this](const QString& act) {
            if (act == QLatin1String("llm-config"))
            {
                QWidget* dlgParent = (m_assistant && m_assistant->chatWindow() && m_assistant->chatWindow()->isVisible())
                    ? m_assistant->chatWindow() : static_cast<QWidget*>(m_mainWindow.data());
                openConfigDialog(dlgParent);
                return;
            }
            if (act == QLatin1String("report") || act == QLatin1String("export-report"))
            {
                if (m_assistant)
                    m_assistant->playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Happy, 1800);
                const bool reopenChat = (m_assistant && m_assistant->isChatOpen());
                if (reopenChat)
                    m_assistant->setChatOpen(false);
                MotionPanelHub::instance()->exportAnalysisReportInteractive();
                if (reopenChat && m_assistant && m_assistant->isUserEnabled())
                    m_assistant->setChatOpen(true);
                return;
            }
            if (m_assistant)
            {
                m_assistant->setUserEnabled(true);
                if (!m_assistant->isVisible())
                {
                    m_assistant->show();
                    m_assistant->syncToHostGeometry();
                }
                m_assistant->setChatOpen(true);
                m_assistant->sendProgrammaticPrompt(act);
            }
        });

        connect(m_assistant.data(), &XiaoMaiAssistant::chatCleared, this, [this]() {
            m_chatHistory = QJsonArray();
        });

        connect(m_assistant.data(), &XiaoMaiAssistant::cancelInferenceRequested, this, [this]() {
            if (m_cancelFlag)
                m_cancelFlag->store(true);
        });

        connect(m_assistant.data(), &XiaoMaiAssistant::undoAiEditRequested, this, [this]() {
            undoLastAiEdit();
        });

        // 实体编号点击联动三维视口与编辑面板
        connect(m_assistant.data(), &XiaoMaiAssistant::nodeLinkClicked, this, [this](int bodyId) {
            MotionPanelHub::instance()->openEditBody(bodyId);
            if (m_assistant)
                m_assistant->showSpeechBubble(QStringLiteral("已在视口高亮 运动体 #%1").arg(bodyId), 2600);
        });
        connect(m_assistant.data(), &XiaoMaiAssistant::elementLinkClicked, this, [this](int jointId) {
            MotionPanelHub::instance()->openEditJoint(jointId);
            if (m_assistant)
                m_assistant->showSpeechBubble(QStringLiteral("已定位到 运动副 #%1").arg(jointId), 2600);
        });
    }

    void MotionXiaoMaiController::syncTheme()
    {
        if (m_assistant)
            m_assistant->setDarkTheme(MotionFloatingTheme::isDarkThemeActive());
    }

    void MotionXiaoMaiController::refreshModelBadge()
    {
        if (!m_assistant)
            return;
        const LlmProviderConfig cfg = LlmConfigStore::load();
        if (cfg.isConfigured())
        {
            m_assistant->setModelStatusText(
                QStringLiteral("● 在线 · %1").arg(cfg.model));
        }
        else
        {
            m_assistant->setModelStatusText(
                QStringLiteral("● 本地工具就绪 · 点「模型」配 LLM"));
        }
    }

    void MotionXiaoMaiController::toggleVisible()
    {
        ensureAssistant();
        if (!m_assistant)
            return;
        if (m_assistant->isVisible() && m_assistant->isChatOpen())
        {
            m_assistant->setUserEnabled(false);
            m_assistant->setChatOpen(false);
            m_assistant->hide();
        }
        else
        {
            syncTheme();
            refreshModelBadge();
            m_assistant->setUserEnabled(true);
            if (!m_assistant->isVisible())
            {
                m_assistant->resetDefaultAnchor();
                m_assistant->show();
            }
            m_assistant->syncToHostGeometry();
            m_assistant->setChatOpen(true);
            m_assistant->playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Wink, 2000);
        }
    }

    void MotionXiaoMaiController::showAndOpenChat()
    {
        ensureAssistant();
        if (!m_assistant)
            return;
        syncTheme();
        refreshModelBadge();
        m_assistant->setUserEnabled(true);
        if (!m_assistant->isVisible())
        {
            m_assistant->resetDefaultAnchor();
            m_assistant->show();
        }
        m_assistant->syncToHostGeometry();
        m_assistant->setChatOpen(true);
        m_assistant->playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Wink, 2000);
    }

    void MotionXiaoMaiController::openConfigDialog(QWidget* parent)
    {
        QWidget* effectiveParent = parent ? parent : static_cast<QWidget*>(m_mainWindow.data());
        LlmConfigDialog dlg(effectiveParent);
        if (dlg.exec() == QDialog::Accepted)
        {
            refreshModelBadge();
            if (m_assistant && m_assistant->isVisible())
                m_assistant->showSpeechBubble(QStringLiteral("AI 模型配置已保存，现在可以自然语言驱动多体工具了！"), 3600);
        }
    }

    QString MotionXiaoMaiController::runOfflineQuickAction(const QString& actionKey)
    {
        if (actionKey == QLatin1String("report") || actionKey == QLatin1String("export-report"))
        {
            QTimer::singleShot(0, this, [this]() {
                const bool reopenChat = (m_assistant && m_assistant->isChatOpen());
                if (reopenChat)
                    m_assistant->setChatOpen(false);
                MotionPanelHub::instance()->exportAnalysisReportInteractive();
                if (reopenChat && m_assistant && m_assistant->isUserEnabled())
                    m_assistant->setChatOpen(true);
            });
            return QStringLiteral("已为您打开 **多模板分析报告生成器**（支持 Word `.docx` / PDF / HTML 导出与签审信息配置）。");
        }
        if (actionKey == QLatin1String("profile"))
        {
            MotionPanelHub::instance()->openScriptAutomationPanel(0);
            return QStringLiteral("已打开 **自动化 → Python 3.7 脚本控制台**。您可直接点击「Python示例」运行内置 `mxmotion` 参数扫描，或继续让我帮您编写脚本。");
        }
        if (actionKey == QLatin1String("animate"))
        {
            const QJsonObject infoResp = MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("info")}});
            const QJsonArray solved = infoResp.value(QStringLiteral("data")).toObject().value(QStringLiteral("solvedScenarioIds")).toArray();
            if (solved.isEmpty())
                return QStringLiteral("当前模型尚无已求解方案，请先点击 **立即求解** 按钮。");
            const int sid = solved.first().toInt(1);
            MotionPanelHub::instance()->openAnimation(sid);
            return QStringLiteral("已打开方案 **#%1** 的三维动画与柔性云图回放面板。").arg(sid);
        }

        if (actionKey == QLatin1String("diagnose"))
        {
            const QJsonObject infoResp = MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("info")}});
            if (!infoResp.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**模型体检提示**：%1").arg(infoResp.value(QStringLiteral("error")).toString());
            const QJsonObject d = infoResp.value(QStringLiteral("data")).toObject();
            const QJsonObject c = d.value(QStringLiteral("counts")).toObject();
            const QJsonArray solved = d.value(QStringLiteral("solvedScenarioIds")).toArray();
            const QJsonArray bodies = MotionPythonBridge::dispatchJsonCommand(QJsonObject{
                {QStringLiteral("cmd"), QStringLiteral("list_entities")},
                {QStringLiteral("args"), QJsonObject{{QStringLiteral("collection"), QStringLiteral("bodies")}}}
            }).value(QStringLiteral("data")).toArray();

            QString md = QStringLiteral("### 多体模型健康体检摘要（%1）\n\n").arg(d.value(QStringLiteral("modelName")).toString());
            md += QStringLiteral("| 对象类别 | 数量 | 对象类别 | 数量 |\n| --- | :---: | --- | :---: |\n");
            md += QStringLiteral("| 运动体 | %1 | 运动副 | %2 |\n")
                      .arg(c.value(QStringLiteral("bodies")).toInt())
                      .arg(c.value(QStringLiteral("joints")).toInt());
            md += QStringLiteral("| 柔性体 | %1 | 驱动 | %2 |\n")
                      .arg(c.value(QStringLiteral("autoFlexBodies")).toInt())
                      .arg(c.value(QStringLiteral("drives")).toInt());
            md += QStringLiteral("| 弹簧 / 接触 | %1 / %2 | 传感器 / 方案 | %3 / %4 |\n\n")
                      .arg(c.value(QStringLiteral("springs")).toInt())
                      .arg(c.value(QStringLiteral("contacts")).toInt())
                      .arg(c.value(QStringLiteral("sensors")).toInt())
                      .arg(c.value(QStringLiteral("scenarios")).toInt());

            if (!bodies.isEmpty())
            {
                QStringList bLinks;
                const int showN = std::min(6, bodies.size());
                for (int i = 0; i < showN; ++i)
                {
                    const QJsonObject bo = bodies[i].toObject();
                    bLinks << QStringLiteral("运动体 #%1（%2）").arg(bo.value(QStringLiteral("id")).toInt()).arg(bo.value(QStringLiteral("name")).toString());
                }
                md += QStringLiteral("- **主要构件**（点击跳转三维聚焦）：%1\n").arg(bLinks.join(QStringLiteral("、")));
            }
            md += QStringLiteral("- **已求解方案数**：%1 个%2")
                      .arg(solved.size())
                      .arg(solved.isEmpty() ? QStringLiteral("（建议点击上方 **立即求解** 开始仿真）") : QStringLiteral("（可点击 **结果解读** 或 **报告** 生成计算书）"));
            return md;
        }

        if (actionKey == QLatin1String("solve"))
        {
            const QJsonObject resp = MotionPythonBridge::dispatchJsonCommand(QJsonObject{
                {QStringLiteral("cmd"), QStringLiteral("solve")},
                {QStringLiteral("args"), QJsonObject{{QStringLiteral("scenarioId"), 0}}}
            });
            if (!resp.value(QStringLiteral("ok")).toBool())
            {
                if (m_assistant)
                    m_assistant->playAction(XiaoMaiAction::Float, XiaoMaiExpression::Alert, 3000);
                return QStringLiteral("**求解失败**：%1").arg(resp.value(QStringLiteral("error")).toString());
            }
            const QJsonArray arr = resp.value(QStringLiteral("data")).toObject().value(QStringLiteral("solved")).toArray();
            QString md = QStringLiteral("### 求解完成（共 %1 个方案）\n\n| 方案 | 帧数 | 通道数 | 耗时 (ms) |\n| --- | :---: | :---: | :---: |\n").arg(arr.size());
            for (const auto& v : arr)
            {
                const QJsonObject o = v.toObject();
                md += QStringLiteral("| #%1 %2 | %3 | %4 | %5 |\n")
                          .arg(o.value(QStringLiteral("scenarioId")).toInt())
                          .arg(o.value(QStringLiteral("name")).toString())
                          .arg(o.value(QStringLiteral("frames")).toInt())
                          .arg(o.value(QStringLiteral("channels")).toInt())
                          .arg(o.value(QStringLiteral("elapsedMs")).toVariant().toLongLong());
            }
            if (m_assistant)
                m_assistant->playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 2600);
            md += QStringLiteral("\n点击 **结果解读** 查看通道峰值，或点击顶栏 **报告** 导出 Word / PDF 计算书。");
            return md;
        }

        if (actionKey == QLatin1String("interpret") || actionKey == QLatin1String("focus-peak"))
        {
            const QJsonObject infoResp = MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("info")}});
            const QJsonArray solved = infoResp.value(QStringLiteral("data")).toObject().value(QStringLiteral("solvedScenarioIds")).toArray();
            if (solved.isEmpty())
                return QStringLiteral("当前尚无已求解结果，请先点击 **立即求解**。");
            const int sid = solved.first().toInt(1);
            const QJsonObject chResp = MotionPythonBridge::dispatchJsonCommand(QJsonObject{
                {QStringLiteral("cmd"), QStringLiteral("list_channels")},
                {QStringLiteral("args"), QJsonObject{{QStringLiteral("scenarioId"), sid}}}
            });
            const QJsonArray chs = chResp.value(QStringLiteral("data")).toArray();
            if (chs.isEmpty())
                return QStringLiteral("方案 #%1 未检索到可展示的结果通道。").arg(sid);

            // 筛选幅值峰值非零的前 8 条代表性通道
            QVector<QJsonObject> ranked;
            for (const auto& v : chs)
            {
                const QJsonObject o = v.toObject();
                const double pk = o.value(QStringLiteral("stats")).toObject().value(QStringLiteral("absPeak")).toDouble();
                if (std::isfinite(pk) && pk > 1e-9)
                    ranked.push_back(o);
            }
            std::sort(ranked.begin(), ranked.end(), [](const QJsonObject& a, const QJsonObject& b) {
                return a.value(QStringLiteral("stats")).toObject().value(QStringLiteral("absPeak")).toDouble()
                    > b.value(QStringLiteral("stats")).toObject().value(QStringLiteral("absPeak")).toDouble();
            });

            QString md = QStringLiteral("### 方案 #%1 关键响应通道峰值（共 %2 通道，摘录前 6 项）\n\n")
                             .arg(sid).arg(chs.size());
            md += QStringLiteral("| 通道名称 | 单位 | 绝对峰值 | RMS |\n| --- | :---: | :---: | :---: |\n");
            const int showN = std::min(6, ranked.size());
            for (int i = 0; i < showN; ++i)
            {
                const QJsonObject& o = ranked[i];
                const QJsonObject st = o.value(QStringLiteral("stats")).toObject();
                QString chName = o.value(QStringLiteral("name")).toString();
                if (chName.size() > 26)
                    chName = chName.left(24) + QStringLiteral("…");
                md += QStringLiteral("| %1 | %2 | **%3** | %4 |\n")
                          .arg(chName)
                          .arg(o.value(QStringLiteral("unit")).toString(QStringLiteral("-")))
                          .arg(st.value(QStringLiteral("absPeak")).toDouble(), 0, 'g', 4)
                          .arg(st.value(QStringLiteral("rms")).toDouble(), 0, 'g', 4);
            }
            return md;
        }

        return QString();
    }

    QString MotionXiaoMaiController::handleQuickOrChatPrompt(const QString& prompt, bool isQuickAction)
    {
        // 快捷卡片与内置确定性指令优先即时响应（离线可用）
        if (isQuickAction
            || prompt == QLatin1String("diagnose")
            || prompt == QLatin1String("solve")
            || prompt == QLatin1String("interpret")
            || prompt == QLatin1String("focus-peak")
            || prompt == QLatin1String("profile")
            || prompt == QLatin1String("animate")
            || prompt == QLatin1String("report"))
        {
            const QString offlineReply = runOfflineQuickAction(prompt);
            if (!offlineReply.isEmpty())
                return offlineReply;
        }

        const LlmProviderConfig cfg = LlmConfigStore::load();
        if (!cfg.isConfigured())
        {
            return QStringLiteral(
                "当前尚未配置外部或企业内网大模型接口。\n\n"
                "- **无需大模型即可直接使用**：点击上方 **模型体检 / 立即求解 / 结果解读 / 曲线极值 / 脚本批算 / 动画回放** 或顶栏 **📄 报告**；\n"
                "- **开启自然语言 AI 对话与自动工具调用**：点击顶栏 **⚙ 模型**，填入 OpenAI 兼容中转站或企业内网 Ollama/vLLM 地址（局域网地址免 Key 直连）即可。");
        }

        if (m_busy)
            return QStringLiteral("小迈正在思考上一轮指令，请稍候或点击「停止」后再发送。");

        startLlmConversation(prompt);
        return QString(); // 流式异步更新
    }

    QJsonArray MotionXiaoMaiController::buildToolSchemas()
    {
        QJsonArray tools;
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_get_model_info"),
            QStringLiteral("查询当前活动多体模型的实体数量统计、模型名及已求解方案列表")));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_list_entities"),
            QStringLiteral("列出指定集合中的全部实体（如 bodies, joints, springs, drives, contacts, vectorForces, sensors, scenarios, autoFlexBodies）"),
            QJsonObject{{QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))}},
            {QStringLiteral("collection")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_get_param"),
            QStringLiteral("读取单个实体的参数值"),
            QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("id"), propInt(QStringLiteral("实体 ID"))},
                {QStringLiteral("field"), propStr(QStringLiteral("字段名，如 mass/stiffness/damping/endTime"))}
            },
            {QStringLiteral("collection"), QStringLiteral("id"), QStringLiteral("field")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_set_param"),
            QStringLiteral("修改指定实体的数值或文本参数并同步模型树（自动保存撤销快照）"),
            QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("id"), propInt(QStringLiteral("实体 ID"))},
                {QStringLiteral("field"), propStr(QStringLiteral("字段名"))},
                {QStringLiteral("value"), QJsonObject{{QStringLiteral("description"), QStringLiteral("新参数值（数字、字符串或布尔）")}}}
            },
            {QStringLiteral("collection"), QStringLiteral("id"), QStringLiteral("field"), QStringLiteral("value")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_add_entity"),
            QStringLiteral("向多体模型新增实体（运动体、运动副、弹簧、驱动、传感器、方案等）"),
            QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("data"), propObj(QStringLiteral("实体 JSON 字段对象"))}
            },
            {QStringLiteral("collection"), QStringLiteral("data")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_clone_scenario"),
            QStringLiteral("基于已有方案克隆派生新的对比工况"),
            QJsonObject{
                {QStringLiteral("baseId"), propInt(QStringLiteral("基准方案 ID"))},
                {QStringLiteral("analysisType"), propStr(QStringLiteral("Dynamic | Kinematic | Static | QuasiStatic"))},
                {QStringLiteral("name"), propStr(QStringLiteral("新方案名称"))}
            },
            {QStringLiteral("baseId"), QStringLiteral("analysisType"), QStringLiteral("name")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_solve"),
            QStringLiteral("执行真实多体求解（scenarioId<=0 时求解全部方案）"),
            QJsonObject{{QStringLiteral("scenarioId"), propInt(QStringLiteral("目标方案 ID，默认 0 表示全部"))}}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_list_channels"),
            QStringLiteral("列出指定已求解方案的全部结果通道及其峰值/均值/RMS 统计"),
            QJsonObject{{QStringLiteral("scenarioId"), propInt(QStringLiteral("已求解方案 ID"))}},
            {QStringLiteral("scenarioId")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_get_channel"),
            QStringLiteral("查询指定结果通道的详细统计与可选时程数据"),
            QJsonObject{
                {QStringLiteral("scenarioId"), propInt(QStringLiteral("已求解方案 ID"))},
                {QStringLiteral("query"), propStr(QStringLiteral("通道名或关键词子串"))},
                {QStringLiteral("includeSeries"), QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                                                              {QStringLiteral("description"), QStringLiteral("是否返回完整时间序列，默认 false 以节省上下文")}}}
            },
            {QStringLiteral("scenarioId"), QStringLiteral("query")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_run_python"),
            QStringLiteral("在内置 Python 3.7 + numpy 环境中运行多体命令流脚本（可直接 import mxmotion 做参数扫描、统计与后处理）"),
            QJsonObject{{QStringLiteral("code"), propStr(QStringLiteral("完整 Python 3.7 代码"))}},
            {QStringLiteral("code")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_focus_entity"),
            QStringLiteral("在三维视口中聚焦并高亮指定运动体或运动副"),
            QJsonObject{
                {QStringLiteral("kind"), propStr(QStringLiteral("body 或 joint"))},
                {QStringLiteral("id"), propInt(QStringLiteral("实体 ID"))}
            },
            {QStringLiteral("kind"), QStringLiteral("id")}));
        return tools;
    }

    void MotionXiaoMaiController::captureUndoSnapshot()
    {
        auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* md = vm ? vm->getModelData() : nullptr;
        if (!md)
            return;
        auto& rec = mxMotionRecord(md);
        syncRecordToDocument(md, rec);
        m_undoModelId = md->getModelDataID();
        m_undoRootDoc = rec.extDoc.root;
    }

    void MotionXiaoMaiController::undoLastAiEdit()
    {
        if (m_undoModelId < 0 || m_undoRootDoc.isEmpty())
            return;
        auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* md = vm ? vm->getModelData() : nullptr;
        if (!md || md->getModelDataID() != m_undoModelId)
        {
            if (m_assistant)
                m_assistant->appendAssistantMessage(QStringLiteral("撤销失败：当前活动模型已切换。"));
            return;
        }
        auto& rec = mxMotionRecord(md);
        MotionOcc::NativeMotionDocument doc = rec.extDoc;
        doc.root = m_undoRootDoc;
        QString warn;
        if (loadDocumentIntoRecord(doc, md, rec, &warn))
        {
            emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            if (m_assistant)
                m_assistant->appendAssistantMessage(QStringLiteral("已撤销上一轮 AI 对模型的参数修改并恢复至修改前快照。"));
        }
    }

    QJsonObject MotionXiaoMaiController::executeMotionToolOnGuiThread(
        const QString& toolName,
        const QJsonObject& args,
        bool* outMutated)
    {
        auto markMutated = [&]() {
            if (outMutated && !*outMutated)
            {
                captureUndoSnapshot();
                *outMutated = true;
            }
        };

        if (toolName == QLatin1String("motion_get_model_info"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("info")}});
        if (toolName == QLatin1String("motion_list_entities"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("list_entities")}, {QStringLiteral("args"), args}});
        if (toolName == QLatin1String("motion_get_param"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("get_param")}, {QStringLiteral("args"), args}});
        if (toolName == QLatin1String("motion_set_param"))
        {
            markMutated();
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("set_param")}, {QStringLiteral("args"), args}});
        }
        if (toolName == QLatin1String("motion_add_entity"))
        {
            markMutated();
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("add_entity")}, {QStringLiteral("args"), args}});
        }
        if (toolName == QLatin1String("motion_delete_entity"))
        {
            markMutated();
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("delete_entity")}, {QStringLiteral("args"), args}});
        }
        if (toolName == QLatin1String("motion_clone_scenario"))
        {
            markMutated();
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("clone_scenario")}, {QStringLiteral("args"), args}});
        }
        if (toolName == QLatin1String("motion_solve"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("solve")}, {QStringLiteral("args"), args}});
        if (toolName == QLatin1String("motion_list_channels"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("list_channels")}, {QStringLiteral("args"), args}});
        if (toolName == QLatin1String("motion_get_channel"))
        {
            QJsonObject a = args;
            if (!a.contains(QStringLiteral("includeSeries")))
                a.insert(QStringLiteral("includeSeries"), false);
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("get_channel")}, {QStringLiteral("args"), a}});
        }
        if (toolName == QLatin1String("motion_run_python"))
        {
            markMutated();
            QString pyOut, pyErr;
            const bool ok = MotionPythonBridge::executeEmbeddedPython(
                args.value(QStringLiteral("code")).toString(), &pyOut, &pyErr, QStringLiteral("<xiaomai_tool>"));
            return QJsonObject{
                {QStringLiteral("ok"), ok},
                {QStringLiteral("stdout"), pyOut},
                {QStringLiteral("error"), pyErr}
            };
        }
        if (toolName == QLatin1String("motion_focus_entity"))
        {
            const QString kind = args.value(QStringLiteral("kind")).toString().toLower();
            const int id = args.value(QStringLiteral("id")).toInt(-1);
            if (kind == QLatin1String("joint"))
                MotionPanelHub::instance()->openEditJoint(id);
            else if (kind == QLatin1String("contact"))
                MotionPanelHub::instance()->openEditContact(id);
            else if (kind == QLatin1String("drive"))
                MotionPanelHub::instance()->openEditDrive(id);
            else if (kind == QLatin1String("spring"))
                MotionPanelHub::instance()->openEditSpring(id);
            else if (kind == QLatin1String("sensor"))
                MotionPanelHub::instance()->openEditSensor(id);
            else
                MotionPanelHub::instance()->openEditBody(id);
            return QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("focused"), QStringLiteral("%1#%2").arg(kind).arg(id)}};
        }
        return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("未注册工具：%1").arg(toolName)}};
    }

    void MotionXiaoMaiController::startLlmConversation(const QString& userPrompt)
    {
        m_busy = true;
        m_cancelFlag = std::make_shared<std::atomic<bool>>(false);
        const LlmProviderConfig cfg = LlmConfigStore::load();
        const QJsonArray tools = buildToolSchemas();

        if (m_chatHistory.isEmpty())
        {
            QJsonObject sysMsg;
            sysMsg.insert(QStringLiteral("role"), QStringLiteral("system"));
            sysMsg.insert(QStringLiteral("content"), cfg.systemPrompt);
            m_chatHistory.push_back(sysMsg);
        }
        QJsonObject usrMsg;
        usrMsg.insert(QStringLiteral("role"), QStringLiteral("user"));
        usrMsg.insert(QStringLiteral("content"), userPrompt);
        m_chatHistory.push_back(usrMsg);

        if (m_assistant)
        {
            m_assistant->setMood(XiaoMaiMood::Thinking);
            m_assistant->beginPendingAssistantMessage(QStringLiteral("小迈正在连接 %1 并分析模型…").arg(cfg.model));
        }

        const QJsonArray initialMessages = m_chatHistory;
        auto cancelPtr = m_cancelFlag;
        QPointer<MotionXiaoMaiController> self(this);

        QtConcurrent::run([self, cfg, tools, initialMessages, cancelPtr]() {
            QJsonArray messages = initialMessages;
            QString finalReply;
            QString thinkingTrace;
            bool mutated = false;
            constexpr int kMaxToolRounds = 6;

            for (int round = 0; round < kMaxToolRounds; ++round)
            {
                if (cancelPtr->load())
                {
                    finalReply = QStringLiteral("已中止本轮 AI 推理。");
                    break;
                }

                QString roundContent;
                QString roundReason;
                LlmStreamCallbacks cb;
                cb.cancelFlag = cancelPtr.get();
                cb.onReasoningDelta = [&](const QString& d) {
                    roundReason += d;
                    if (self)
                    {
                        QMetaObject::invokeMethod(self.data(), [self, st = QStringLiteral("思考中… (%1 字)").arg(roundReason.size()), rc = roundContent]() {
                            if (self && self->m_assistant)
                                self->m_assistant->updatePendingAssistantMessage(st, rc);
                        }, Qt::QueuedConnection);
                    }
                };
                cb.onContentDelta = [&](const QString& d) {
                    roundContent += d;
                    if (self)
                    {
                        QMetaObject::invokeMethod(self.data(), [self, rc = roundContent]() {
                            if (self && self->m_assistant)
                                self->m_assistant->updatePendingAssistantMessage(QStringLiteral("小迈正在回复…"), rc);
                        }, Qt::QueuedConnection);
                    }
                };
                cb.onToolCallStart = [&](const QString& tName) {
                    if (self)
                    {
                        QMetaObject::invokeMethod(self.data(), [self, tName]() {
                            if (self && self->m_assistant)
                                self->m_assistant->updatePendingAssistantMessage(QStringLiteral("正在调用多体工具：%1…").arg(tName));
                        }, Qt::QueuedConnection);
                    }
                };

                const LlmChatResponse resp = LlmClient::chatWithTools(cfg, messages, tools, cb);
                if (!resp.reasoning.isEmpty())
                {
                    if (!thinkingTrace.isEmpty()) thinkingTrace += QLatin1Char('\n');
                    thinkingTrace += resp.reasoning;
                }

                if (!resp.ok)
                {
                    finalReply = QStringLiteral("**调用大模型失败**：%1\n\n请点击顶栏「⚙ 模型」检查接口地址与密钥，或直接使用上方离线确定性工具。").arg(resp.error);
                    break;
                }

                if (resp.toolCalls.isEmpty())
                {
                    finalReply = resp.content;
                    QJsonObject aMsg;
                    aMsg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
                    aMsg.insert(QStringLiteral("content"), finalReply);
                    messages.push_back(aMsg);
                    break;
                }

                // 组装 assistant tool_calls 消息并回到 GUI 线程执行确定性多体工具
                QJsonArray tcArr;
                for (const auto& tc : resp.toolCalls)
                {
                    QJsonObject fnObj;
                    fnObj.insert(QStringLiteral("name"), tc.name);
                    fnObj.insert(QStringLiteral("arguments"), tc.rawArguments.isEmpty()
                                                                 ? QString::fromUtf8(QJsonDocument(tc.arguments).toJson(QJsonDocument::Compact))
                                                                 : tc.rawArguments);
                    QJsonObject tcObj;
                    tcObj.insert(QStringLiteral("id"), tc.id);
                    tcObj.insert(QStringLiteral("type"), QStringLiteral("function"));
                    tcObj.insert(QStringLiteral("function"), fnObj);
                    tcArr.push_back(tcObj);
                }
                QJsonObject aToolMsg;
                aToolMsg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
                aToolMsg.insert(QStringLiteral("content"), resp.content);
                aToolMsg.insert(QStringLiteral("tool_calls"), tcArr);
                messages.push_back(aToolMsg);

                for (const auto& tc : resp.toolCalls)
                {
                    QJsonObject toolResult;
                    bool stepMutated = false;
                    if (self)
                    {
                        QMetaObject::invokeMethod(self.data(), [&]() {
                            if (self)
                                toolResult = self->executeMotionToolOnGuiThread(tc.name, tc.arguments, &stepMutated);
                        }, Qt::BlockingQueuedConnection);
                    }
                    if (stepMutated)
                        mutated = true;

                    QString resultStr = QString::fromUtf8(QJsonDocument(toolResult).toJson(QJsonDocument::Compact));
                    if (resultStr.size() > 14000)
                        resultStr = resultStr.left(14000) + QStringLiteral("...(truncated)");

                    QJsonObject tMsg;
                    tMsg.insert(QStringLiteral("role"), QStringLiteral("tool"));
                    tMsg.insert(QStringLiteral("tool_call_id"), tc.id);
                    tMsg.insert(QStringLiteral("name"), tc.name);
                    tMsg.insert(QStringLiteral("content"), resultStr);
                    messages.push_back(tMsg);
                }
            }

            if (self)
            {
                QMetaObject::invokeMethod(self.data(), [self, messages, finalReply, thinkingTrace, mutated]() {
                    if (!self) return;
                    self->m_chatHistory = messages;
                    self->m_busy = false;
                    if (self->m_assistant)
                    {
                        self->m_assistant->setMood(XiaoMaiMood::Idle);
                        self->m_assistant->finishPendingAssistantMessage(
                            finalReply.isEmpty() ? QStringLiteral("已完成工具调用。") : finalReply,
                            thinkingTrace,
                            mutated,
                            mutated ? QStringLiteral("AI 已修改多体模型参数，可随时撤销") : QString());
                    }
                }, Qt::QueuedConnection);
            }
        });
    }
} // namespace MxMotionExt
