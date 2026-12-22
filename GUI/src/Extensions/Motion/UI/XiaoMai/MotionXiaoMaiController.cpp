#pragma execution_character_set("utf-8")

#include "MotionXiaoMaiController.h"

#include "BaseMotionPrepare.h"
#include "MotionFloatingTheme.h"
#include "MotionJsonBridge.h"
#include "MxMotionResultLabels.h"
#include <QSet>
#include "MotionLlmConfigDialog.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionPythonBridge.h"
#include "MotionWorkbenchSignals.h"
#include "MotionXiaoMaiAssistant.h"
#include "NativeMotionSolver.h"
#include "ThemeManager.h"
#include "mGlobalSignals.h"
#include "mModelData.h"
#include "mMotionScenario.h"
#include "mTreeModel.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QMainWindow>
#include <QMetaObject>
#include <QShortcut>
#include <QTimer>
#include <QTreeView>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>

namespace MxMotionExt
{
    namespace
    {
        // 只读取模型树的真实选区。工作台默认方案可能是上次求解项或列表首项。
        int selectedScenario(QMainWindow* window, int modelId, MotionModelRecord& rec, QString& error)
        {
            int selected = -1;
            if (window)
            {
                for (auto* tree : window->findChildren<QTreeView*>())
                {
                    if (!tree->property("mechPreTreeView").toBool() || !tree->selectionModel())
                        continue;
                    for (auto index : tree->selectionModel()->selectedRows())
                    {
                        // 动画、曲线等结果节点也归属于其父方案。
                        while (index.isValid() && index.data(MechPreData::Roles::TypeRole).toInt() != MxFunctions::Motion_ScenarioChildItem)
                            index = index.parent();
                        if (!index.isValid() || index.data(MechPreData::Roles::ModelRole).toInt() != modelId)
                            continue;
                        bool validId = false;
                        const int id = index.data(MechPreData::Roles::PhyidRole).toInt(&validId);
                        if (!validId || id < 0 || !rec.scenarios.getData(id))
                            continue;
                        if (selected >= 0 && selected != id)
                        {
                            error = QStringLiteral("已选中多个方案，请在模型树的“求解方案”下只选中一个方案。");
                            return -1;
                        }
                        selected = id;
                    }
                }
            }
            if (selected >= 0)
                return selected;
            const auto ids = rec.scenarios.getAllIDs();
            if (ids.size() == 1 && ids.front() >= 0 && rec.scenarios.getData(ids.front()))
                return ids.front();
            error = ids.empty() ? QStringLiteral("当前模型没有求解方案，请先新建方案。")
                                : QStringLiteral("请在目标模型的“求解方案”下选中一个方案后重试。");
            return -1;
        }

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
                QStringLiteral("已配置模型 %1").arg(cfg.model));
        }
        else
        {
            m_assistant->setModelStatusText(
                QStringLiteral("仅用本地工具，点击设置可配置模型接口"));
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
                m_assistant->showSpeechBubble(QStringLiteral("模型配置已保存，可使用自然语言调用多体工具。"), 3600);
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
            return QStringLiteral("已打开 **自动化 → Python 3.7 脚本控制台**。可直接点击 **Python示例** 运行内置 `mxmotion` 参数扫描，或继续输入脚本需求。");
        }
        const bool solve = actionKey == QLatin1String("solve");
        int sid = -1;
        int modelId = -1;
        if (solve || actionKey == QLatin1String("animate") || actionKey == QLatin1String("interpret") || actionKey == QLatin1String("focus-peak"))
        {
            if (solve && m_busy)
                return QStringLiteral("正在执行上一轮求解或推理任务，请稍候或点击 **停止**。");
            auto* vmm = MechPreData::mViewportModelManager::getInstance();
            auto* vm = vmm ? vmm->getCurrentViewportModel() : nullptr;
            auto* md = vm ? vm->getModelData() : nullptr;
            modelId = md ? md->getModelDataID() : -1;
            if (modelId <= 0)
                return QStringLiteral("当前没有活动的多体模型。");
            auto& rec = mxMotionRecord(md);
            QString error;
            sid = selectedScenario(m_mainWindow.data(), modelId, rec, error);
            if (sid < 0)
                return error;
            if (solve)
            {
                startAsyncOfflineSolve(modelId, sid);
                return QString();
            }
            const auto result = rec.solvedResults.find(sid);
            if (result == rec.solvedResults.end() || !result->second || result->second->frames.empty())
                return QStringLiteral("方案 #%1 尚无结果，请先点击 **开始求解**。").arg(sid);
        }
        if (actionKey == QLatin1String("animate"))
        {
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
                      .arg(solved.isEmpty() ? QStringLiteral("（建议点击上方 **开始求解** 开始仿真）") : QStringLiteral("（可点击 **结果解读** 或 **报告** 生成计算书）"));
            return md;
        }

        if (actionKey == QLatin1String("interpret") || actionKey == QLatin1String("focus-peak"))
        {
            const QJsonObject chResp = MotionPythonBridge::dispatchJsonCommand(QJsonObject{
                {QStringLiteral("cmd"), QStringLiteral("list_channels")},
                {QStringLiteral("args"), QJsonObject{{QStringLiteral("modelId"), modelId}, {QStringLiteral("scenarioId"), sid}}}
            });
            const QJsonArray chs = chResp.value(QStringLiteral("data")).toArray();
            if (chs.isEmpty())
                return QStringLiteral("方案 #%1 未检索到可展示的结果通道。").arg(sid);

            // 摘要先列用户测量，再列载荷和执行机构。同一对象优先取一个量，
            // 禁止把不同单位的峰值混排为物理大小次序。
            struct Reading {
                int priority;
                QString object, title, unit;
                QJsonObject stats;
            };
            auto collect = [](const QJsonObject& row, QVector<Reading>& out) {
                const auto stats = row.value("stats").toObject();
                const QString source = row.value("sourceType").toString();
                const int id = row.value("sourceId").toInt();
                const QString original = row.value("variable").toString();
                QString variable = original;
                const bool magnitude = variable.endsWith("_Mag");
                if (magnitude) variable.chop(4);
                if (variable.endsWith("_X") || variable.endsWith("_Y") || variable.endsWith("_Z"))
                    return;
                const auto unit = row.value("unit").toString();
                if (!stats.value("absPeak").isDouble() || !stats.value("rms").isDouble()
                    || !stats.value("min").isDouble() || !stats.value("max").isDouble()
                    || unit.contains("_or_") || variable.startsWith("Ruler") || variable=="PointI" || variable=="PointJ")
                    return;
                const QString domain = MxMotionUi::resultDomainNames().value(source).first;
                QString quantity = MxMotionUi::resultVariableLabel(source,variable);
                if (variable=="SignedForce") quantity=source=="scalarTorques" ? QStringLiteral("力矩") : QStringLiteral("轴向力");
                if (variable=="ImposedValue") quantity=QStringLiteral("驱动量");
                if (variable=="SensorValue") quantity=QStringLiteral("测量值");
                if (quantity==variable) return;
                if (magnitude) quantity+=QStringLiteral("模长");
                const int priority = variable=="SensorValue" ? 0
                    : variable=="SignedForce" || variable=="SpringForce" || variable=="NormalForce" || variable=="CylinderForce" ? 1
                    : variable=="ImposedValue" || variable=="Stroke" || variable=="MaxEquivalentStress" ? 2
                    : domain=="forces" || domain=="multiphysics" ? 3
                    : variable=="ReactionForce" || variable=="ReactionTorque" ? 4
                    : variable=="Displacement" || variable=="Velocity" ? 5 : 6;
                if (priority>2 && stats.value("absPeak").toDouble()==0.) return;
                const auto object = source + "#" + QString::number(id);
                QString name = row.value("name").toString();
                if (name.endsWith("." + original)) name.chop(original.size()+1);
                if (name.isEmpty() || name==object)
                    name = MxMotionUi::resultDomainNames().value(source).second + " " + QString::number(id);
                name=name.simplified().replace("|","｜").replace("<","＜").replace(">","＞");
                if (name.size()>19) name=name.left(18)+QStringLiteral("…");
                const QString suffix = variable=="SensorValue" && !magnitude ? QString() : QStringLiteral(" · ")+quantity;
                out.push_back({priority, object, name+suffix, unit.isEmpty()?QStringLiteral("—"):unit, stats});
            };
            QVector<Reading> readings;
            for (const auto& row : chs) collect(row.toObject(),readings);
            if (readings.isEmpty())
                return QStringLiteral("方案 #%1 暂无可汇总的测量或载荷，请在结果曲线中选择具体分量。").arg(sid);
            std::stable_sort(readings.begin(),readings.end(),[](const Reading& a,const Reading& b){
                return a.priority<b.priority;
            });
            QSet<QString> seen;
            QVector<int> chosen;
            for (int pass=0;pass<2;++pass) {
                for (int i=0; i<readings.size() && chosen.size()<6; ++i) {
                    if ((pass==0 && seen.contains(readings[i].object)) || chosen.contains(i)) continue;
                    seen.insert(readings[i].object);
                    chosen.push_back(i);
                }
            }
            const bool extrema=actionKey==QLatin1String("focus-peak");
            QString md = (extrema ? QStringLiteral("### 方案 #%1 曲线极值") : QStringLiteral("### 方案 #%1 响应摘要")).arg(sid);
            md += extrema ? QStringLiteral("\n\n| 测量与响应 | 单位 | 最小值 | 最大值 |\n")
                          : QStringLiteral("\n\n| 测量与响应 | 单位 | 绝对峰值 | RMS |\n");
            md += QStringLiteral("| --- | :---: | ---: | ---: |\n");
            for (const int i : chosen) {
                const auto& result=readings[i];
                md += QStringLiteral("| %1 | %2 | %3 | %4 |\n")
                    .arg(result.title,result.unit)
                    .arg(result.stats.value(extrema?"min":"absPeak").toDouble(),0,'g',6)
                    .arg(result.stats.value(extrema?"max":"rms").toDouble(),0,'g',6);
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
            if (!offlineReply.isEmpty() || prompt == QLatin1String("solve"))
                return offlineReply;
        }

        const LlmProviderConfig cfg = LlmConfigStore::load();
        if (!cfg.isConfigured())
        {
            return QStringLiteral(
                "当前仅使用本地工具。可直接点击 **模型检查**、**开始求解** 或 **结果解读**。\n"
                "要使用自然语言对话，请在 **设置** 中配置模型接口。");
        }

        if (m_busy)
            return QStringLiteral("正在执行上一轮指令，请稍候或点击停止后再发送。");

        startLlmConversation(prompt);
        return QString(); // 流式异步更新
    }

    QJsonArray MotionXiaoMaiController::buildToolSchemas()
    {
        auto withOptModelProps = [](QJsonObject props) -> QJsonObject {
            props.insert(QStringLiteral("modelId"),
                         propInt(QStringLiteral("可选：目标模型 ID（如 1、2）。省略时操作当前活动模型；跨模型对比时可直接传入各模型的 modelId 无需先切换视口")));
            props.insert(QStringLiteral("modelName"),
                         propStr(QStringLiteral("可选：目标模型名称（如 '多体动力学-1'、'多体动力学-2'）。省略时操作当前活动模型")));
            return props;
        };

        QJsonArray tools;
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_list_models"),
            QStringLiteral("列出当前项目工作区中已打开的全部多体模型（如 多体动力学-1、多体动力学-2），返回各模型的 modelId、名称、是否为当前活动模型、来源文件及各方案求解状态")));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_switch_model"),
            QStringLiteral("按 modelId 或 modelName 主动切换当前活动多体模型及三维视口上下文"),
            QJsonObject{
                {QStringLiteral("modelId"), propInt(QStringLiteral("目标模型 ID（如 1 或 2）"))},
                {QStringLiteral("modelName"), propStr(QStringLiteral("目标模型名称（如 '多体动力学-2'）"))}
            }));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_get_model_info"),
            QStringLiteral("查询指定模型（默认当前活动模型）的实体数量统计、模型名、已求解方案列表，同时返回项目内全部已打开模型概览 workspaceModels"),
            withOptModelProps(QJsonObject{})));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_list_entities"),
            QStringLiteral("列出指定模型与集合中的全部实体（如 bodies, joints, springs, drives, contacts, vectorForces, sensors, scenarios, autoFlexBodies）"),
            withOptModelProps(QJsonObject{{QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))}}),
            {QStringLiteral("collection")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_get_param"),
            QStringLiteral("读取指定模型中单个实体的参数值"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("id"), propInt(QStringLiteral("实体 ID"))},
                {QStringLiteral("field"), propStr(QStringLiteral("字段名，如 mass/stiffness/damping/endTime"))}
            }),
            {QStringLiteral("collection"), QStringLiteral("id"), QStringLiteral("field")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_set_param"),
            QStringLiteral("修改指定模型中实体的数值或文本参数并同步模型树（自动保存撤销快照）"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("id"), propInt(QStringLiteral("实体 ID"))},
                {QStringLiteral("field"), propStr(QStringLiteral("字段名"))},
                {QStringLiteral("value"), QJsonObject{{QStringLiteral("description"), QStringLiteral("新参数值（数字、字符串或布尔）")}}}
            }),
            {QStringLiteral("collection"), QStringLiteral("id"), QStringLiteral("field"), QStringLiteral("value")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_add_entity"),
            QStringLiteral("向指定多体模型新增实体（运动体、运动副、弹簧、驱动、传感器、方案等）"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("data"), propObj(QStringLiteral("实体 JSON 字段对象"))}
            }),
            {QStringLiteral("collection"), QStringLiteral("data")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_delete_entity"),
            QStringLiteral("删除指定模型集合中的实体（自动记录撤销快照）"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称，如 springs/drives/contacts/joints/bodies"))},
                {QStringLiteral("id"), propInt(QStringLiteral("待删除实体 ID"))}
            }),
            {QStringLiteral("collection"), QStringLiteral("id")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_clone_scenario"),
            QStringLiteral("基于已有方案克隆派生新的对比工况"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("baseId"), propInt(QStringLiteral("基准方案 ID"))},
                {QStringLiteral("analysisType"), propStr(QStringLiteral("Dynamic | Kinematic | Static | QuasiStatic"))},
                {QStringLiteral("name"), propStr(QStringLiteral("新方案名称"))}
            }),
            {QStringLiteral("baseId"), QStringLiteral("analysisType"), QStringLiteral("name")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_solve"),
            QStringLiteral("求解目标模型的选中方案。未选中时只允许使用唯一方案。仅在用户明确要求全部时传入 -1。"),
            withOptModelProps(QJsonObject{{QStringLiteral("scenarioId"), propInt(QStringLiteral("省略表示当前方案，非负整数为方案编号，-1 表示全部"))}})));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_list_channels"),
            QStringLiteral("列出指定模型与已求解方案的全部结果通道及其峰值/均值/RMS 统计（跨模型对比时可直接分别传入 modelId=1、modelId=2）"),
            withOptModelProps(QJsonObject{{QStringLiteral("scenarioId"), propInt(QStringLiteral("已求解方案 ID"))}}),
            {QStringLiteral("scenarioId")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_get_channel"),
            QStringLiteral("查询指定模型与已求解方案中某结果通道的详细统计与可选时程数据"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("scenarioId"), propInt(QStringLiteral("已求解方案 ID"))},
                {QStringLiteral("query"), propStr(QStringLiteral("通道名或关键词子串"))},
                {QStringLiteral("includeSeries"), QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                                                              {QStringLiteral("description"), QStringLiteral("是否返回完整时间序列，默认 false 以节省上下文")}}}
            }),
            {QStringLiteral("scenarioId"), QStringLiteral("query")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_run_python"),
            QStringLiteral("在内置 Python 3.7 + numpy 环境中运行多体命令流脚本（可直接 import mxmotion；支持 mxmotion.list_models()、mxmotion.switch_model(...) 及在各函数传入 model_id=... 跨模型读取对比；做参数扫描时请直接用 mxmotion.set_param 与 mxmotion.solve 原地计算并在脚本末尾恢复原值，严禁调用 import_json(new_model=True) 新建空白无几何视口）"),
            QJsonObject{{QStringLiteral("code"), propStr(QStringLiteral("完整 Python 3.7 代码（用 print 输出关键结果表格）"))}},
            {QStringLiteral("code")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_export_csv"),
            QStringLiteral("将指定模型已求解方案的全部结果通道导出为 UTF-8 CSV 文件"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("scenarioId"), propInt(QStringLiteral("已求解方案 ID"))},
                {QStringLiteral("path"), propStr(QStringLiteral("输出 CSV 文件路径"))}
            }),
            {QStringLiteral("scenarioId"), QStringLiteral("path")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_export_report"),
            QStringLiteral("导出指定模型的多体仿真签审分析报告（支持 .docx / .pdf / .html）"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("scenarioId"), propInt(QStringLiteral("已求解方案 ID"))},
                {QStringLiteral("path"), propStr(QStringLiteral("输出报告文件路径，如 report.docx"))},
                {QStringLiteral("template"), propStr(QStringLiteral("模板类型：standard | institute | executive | english"))}
            }),
            {QStringLiteral("path")}));
        tools.push_back(makeToolSchema(
            QStringLiteral("motion_focus_entity"),
            QStringLiteral("在三维视口中聚焦并高亮指定运动体或运动副（若传入 modelId/modelName 将自动切换到该模型视口）"),
            withOptModelProps(QJsonObject{
                {QStringLiteral("kind"), propStr(QStringLiteral("body 或 joint"))},
                {QStringLiteral("id"), propInt(QStringLiteral("实体 ID"))}
            }),
            {QStringLiteral("kind"), QStringLiteral("id")}));
        return tools;
    }

    void MotionXiaoMaiController::captureUndoSnapshot(int targetModelId)
    {
        auto* vmm = MechPreData::mViewportModelManager::getInstance();
        auto* vm = (targetModelId > 0 && vmm) ? vmm->getViewportModel(targetModelId) : (vmm ? vmm->getCurrentViewportModel() : nullptr);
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
        auto* vmm = MechPreData::mViewportModelManager::getInstance();
        auto* vm = vmm ? vmm->getViewportModel(m_undoModelId) : nullptr;
        auto* md = vm ? vm->getModelData() : nullptr;
        if (!md)
        {
            if (m_assistant)
                m_assistant->appendAssistantMessage(QStringLiteral("撤销失败：目标模型 #%1 已关闭。").arg(m_undoModelId));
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
            {
                m_assistant->appendAssistantMessage(
                    QStringLiteral("已撤销上一轮对模型 **%1**（#%2）的参数修改并恢复至修改前快照。")
                        .arg(md->getModelDataName())
                        .arg(md->getModelDataID()));
            }
        }
    }

    QJsonObject MotionXiaoMaiController::executeMotionToolOnGuiThread(
        const QString& toolName,
        const QJsonObject& args,
        bool* outMutated)
    {
        auto resolveSnapModelId = [&]() -> int {
            if (args.contains(QStringLiteral("modelId")) || args.contains(QStringLiteral("modelName")))
            {
                const QJsonObject infoResp = MotionPythonBridge::dispatchJsonCommand(
                    QJsonObject{{QStringLiteral("cmd"), QStringLiteral("info")}, {QStringLiteral("args"), args}});
                if (infoResp.value(QStringLiteral("ok")).toBool())
                    return infoResp.value(QStringLiteral("data")).toObject().value(QStringLiteral("modelId")).toInt(-1);
            }
            return -1;
        };

        auto markMutated = [&]() {
            if (outMutated && !*outMutated)
            {
                captureUndoSnapshot(resolveSnapModelId());
                *outMutated = true;
            }
        };

        if (toolName == QLatin1String("motion_list_models"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("list_models")}, {QStringLiteral("args"), args}});
        if (toolName == QLatin1String("motion_switch_model"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("switch_model")}, {QStringLiteral("args"), args}});
        if (toolName == QLatin1String("motion_get_model_info"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("info")}, {QStringLiteral("args"), args}});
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
        if (toolName == QLatin1String("motion_export_csv"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("export_csv")}, {QStringLiteral("args"), args}});
        if (toolName == QLatin1String("motion_export_report"))
            return MotionPythonBridge::dispatchJsonCommand(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("export_report")}, {QStringLiteral("args"), args}});
        if (toolName == QLatin1String("motion_focus_entity"))
        {
            if (args.contains(QStringLiteral("modelId")) || args.contains(QStringLiteral("modelName")))
            {
                const QJsonObject swResp = MotionPythonBridge::dispatchJsonCommand(
                    QJsonObject{{QStringLiteral("cmd"), QStringLiteral("switch_model")}, {QStringLiteral("args"), args}});
                if (!swResp.value(QStringLiteral("ok")).toBool())
                    return swResp;
            }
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

    QJsonObject MotionXiaoMaiController::executeMotionToolFromWorker(
        const QString& toolName,
        const QJsonObject& args,
        std::atomic<bool>* cancelFlag,
        bool* outMutated,
        QString* outDigestLine)
    {
        if (cancelFlag && cancelFlag->load())
        {
            return QJsonObject{{QStringLiteral("ok"), false},
                               {QStringLiteral("error"), QStringLiteral("操作已由用户中止。")}};
        }

        // 1. 重度多体求解：仅在 GUI 线程做毫秒级前处理提取与结果写回，核心数值积分完全在当前后台工作线程运行，彻底释放主界面！
        if (toolName == QLatin1String("motion_solve"))
        {
            struct ScenarioJob
            {
                int sid = 0;
                QString name;
                MotionOcc::NativeMotionInput prepared;
                MotionOcc::RigidResult result;
                qint64 elapsedMs = 0;
            };
            QVector<ScenarioJob> jobs;
            QString prepErr;
            int modelId = -1;
            QString modelName;

            QPointer<MotionXiaoMaiController> self(this);
            QMetaObject::invokeMethod(this, [&]() {
                ModelData::mModelData* md = nullptr;
                auto* vmm = MechPreData::mViewportModelManager::getInstance();
                if (args.contains(QStringLiteral("modelId")) || args.contains(QStringLiteral("modelName")))
                {
                    const QJsonObject infoResp = MotionPythonBridge::dispatchJsonCommand(
                        QJsonObject{{QStringLiteral("cmd"), QStringLiteral("info")}, {QStringLiteral("args"), args}});
                    if (!infoResp.value(QStringLiteral("ok")).toBool())
                    {
                        prepErr = infoResp.value(QStringLiteral("error")).toString();
                        return;
                    }
                    const int resolvedId = infoResp.value(QStringLiteral("data")).toObject().value(QStringLiteral("modelId")).toInt(-1);
                    auto* vm = (vmm && resolvedId > 0) ? vmm->getViewportModel(resolvedId) : nullptr;
                    md = vm ? vm->getModelData() : nullptr;
                }
                else
                {
                    auto* vm = vmm ? vmm->getCurrentViewportModel() : nullptr;
                    md = vm ? vm->getModelData() : nullptr;
                }
                if (!md)
                {
                    prepErr = QStringLiteral("当前没有活动的多体模型。");
                    return;
                }
                modelId = md->getModelDataID();
                modelName = md->getModelDataName();
                auto& rec = mxMotionRecord(md);
                syncRecordToDocument(md, rec);
                const auto requested = args.value(QStringLiteral("scenarioId"));
                QVector<int> targets;
                if (requested.isUndefined())
                {
                    const int sid = selectedScenario(m_mainWindow.data(), modelId, rec, prepErr);
                    if (sid < 0)
                        return;
                    targets.push_back(sid);
                }
                else if (!requested.isDouble() || requested.toDouble() != requested.toInt() || requested.toInt() < -1)
                {
                    prepErr = QStringLiteral("请选择有效的方案编号。");
                    return;
                }
                // 工程中 0 是合法方案编号，不能用它表示批量求解。
                else if (requested.toInt() == -1)
                {
                    for (int sid : rec.scenarios.getAllIDs())
                        targets.push_back(sid);
                }
                else
                {
                    targets.push_back(requested.toInt());
                }
                if (targets.isEmpty())
                {
                    prepErr = QStringLiteral("当前模型没有可求解的方案。");
                    return;
                }
                for (int sid : targets)
                {
                    ScenarioJob job;
                    job.sid = sid;
                    const auto* sc = rec.scenarios.getData(sid);
                    if (!sc)
                    {
                        prepErr = QStringLiteral("目标模型中不存在方案 #%1。").arg(sid);
                        return;
                    }
                    job.name = sc->getName();
                    QString err;
                    if (!prepareBaseNativeMotion(md, rec, sid, job.prepared, err))
                    {
                        prepErr = QStringLiteral("方案 #%1 前处理失败：%2").arg(sid).arg(err);
                        jobs.clear();
                        return;
                    }
                    jobs.push_back(std::move(job));
                }
            }, Qt::BlockingQueuedConnection);

            if (!prepErr.isEmpty())
            {
                if (outDigestLine) *outDigestLine = QStringLiteral("- `motion_solve` 失败：%1").arg(prepErr);
                return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), prepErr}};
            }

            for (auto& job : jobs)
            {
                if (cancelFlag && cancelFlag->load())
                {
                    return QJsonObject{{QStringLiteral("ok"), false},
                                       {QStringLiteral("error"), QStringLiteral("求解已由用户中止。")}};
                }
                if (self)
                {
                    const QString statusMsg = QStringLiteral("正在后台求解 %1（点击停止可中断）…").arg(job.name);
                    QMetaObject::invokeMethod(self.data(), [self, statusMsg]() {
                        if (self && self->m_assistant)
                            self->m_assistant->updatePendingAssistantMessage(statusMsg);
                    }, Qt::QueuedConnection);
                }

                QElapsedTimer tSolve;
                tSolve.start();
                MotionOcc::SolverCallbacks cb;
                if (cancelFlag)
                    cb.stopRequested = [cancelFlag]() { return cancelFlag->load(); };
                QString solveErr;
                const auto st = MotionOcc::solveNativeMotion(job.prepared, job.result, solveErr, cb);
                job.elapsedMs = tSolve.elapsed();
                if (st != MotionOcc::SolveStatus::Completed)
                {
                    const QString msg = (cancelFlag && cancelFlag->load())
                        ? QStringLiteral("方案 #%1 求解已由用户中止。").arg(job.sid)
                        : QStringLiteral("方案 #%1 求解失败：%2").arg(job.sid).arg(solveErr);
                    if (outDigestLine) *outDigestLine = QStringLiteral("- `motion_solve`：%1").arg(msg);
                    return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), msg}};
                }
            }

            QJsonArray solvedArr;
            QString writeErr;
            QMetaObject::invokeMethod(this, [&]() {
                auto* vmm = MechPreData::mViewportModelManager::getInstance();
                auto* vm = (vmm && modelId > 0) ? vmm->getViewportModel(modelId) : nullptr;
                auto* md = vm ? vm->getModelData() : nullptr;
                if (!md)
                {
                    writeErr = QStringLiteral("求解期间目标模型 #%1 已关闭，结果未写回。").arg(modelId);
                    return;
                }
                auto& rec = mxMotionRecord(md);
                if (cancelFlag && cancelFlag->load())
                {
                    writeErr = QStringLiteral("求解已中止，结果未写回。");
                    return;
                }
                for (const auto& job : jobs)
                {
                    if (!rec.scenarios.getData(job.sid))
                    {
                        writeErr = QStringLiteral("方案 #%1 已删除，结果未写回。").arg(job.sid);
                        return;
                    }
                }
                for (const auto& job : jobs)
                {
                    syncSolvedResultToScenario(md, rec, job.sid, job.prepared, job.result);
                    emit MotionWorkbenchSignals::instance()->solveFinishedSig(job.sid, true);
                    QJsonObject sObj;
                    sObj.insert(QStringLiteral("scenarioId"), job.sid);
                    sObj.insert(QStringLiteral("name"), job.name);
                    sObj.insert(QStringLiteral("frames"), static_cast<int>(job.result.frames.size()));
                    sObj.insert(QStringLiteral("channels"), static_cast<int>(job.result.channels.size()));
                    sObj.insert(QStringLiteral("flexBodies"), static_cast<int>(job.result.flexBodies.size()));
                    sObj.insert(QStringLiteral("elapsedMs"), job.elapsedMs);
                    sObj.insert(QStringLiteral("diagnostics"), QJsonArray::fromStringList(job.result.diagnostics));
                    solvedArr.push_back(sObj);
                }
                emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            }, Qt::BlockingQueuedConnection);

            if (!writeErr.isEmpty())
                return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), writeErr}};

            if (outDigestLine && !solvedArr.isEmpty())
            {
                const QJsonObject first = solvedArr.first().toObject();
                *outDigestLine = QStringLiteral("- `motion_solve`：已完成 **%1** 等 %2 个方案求解（%3 帧，%4 个结果通道，耗时 %5 ms）")
                                     .arg(first.value(QStringLiteral("name")).toString())
                                     .arg(solvedArr.size())
                                     .arg(first.value(QStringLiteral("frames")).toInt())
                                     .arg(first.value(QStringLiteral("channels")).toInt())
                                     .arg(first.value(QStringLiteral("elapsedMs")).toVariant().toLongLong());
            }
            return QJsonObject{{QStringLiteral("ok"), true},
                               {QStringLiteral("data"), QJsonObject{{QStringLiteral("solved"), solvedArr}}}};
        }

        // 2. 内嵌 Python 脚本及轻量元数据操作：绑定活动取消标志，使脚本内部的 mxmotion.solve() 自动走后台线程且支持即时停止
        QJsonObject toolResult;
        bool stepMutated = false;
        QPointer<MotionXiaoMaiController> self(this);
        QMetaObject::invokeMethod(this, [&]() {
            if (!self)
                return;
            struct CancelScope {
                explicit CancelScope(std::atomic<bool>* f) { MotionPythonBridge::setActiveCancelFlag(f); }
                ~CancelScope() { MotionPythonBridge::setActiveCancelFlag(nullptr); }
            } scope(cancelFlag);
            toolResult = self->executeMotionToolOnGuiThread(toolName, args, &stepMutated);
        }, Qt::BlockingQueuedConnection);

        if (stepMutated && outMutated)
            *outMutated = true;

        if (outDigestLine)
        {
            const bool ok = toolResult.value(QStringLiteral("ok")).toBool();
            if (toolName == QLatin1String("motion_list_models"))
            {
                const QJsonObject d = toolResult.value(QStringLiteral("data")).toObject();
                *outDigestLine = QStringLiteral("- `motion_list_models`：工作区共打开 **%1** 个模型（当前活动：**#%2 %3**）")
                                     .arg(d.value(QStringLiteral("modelCount")).toInt())
                                     .arg(d.value(QStringLiteral("activeModelId")).toInt())
                                     .arg(d.value(QStringLiteral("activeModelName")).toString());
            }
            else if (toolName == QLatin1String("motion_switch_model"))
            {
                const QJsonObject d = toolResult.value(QStringLiteral("data")).toObject();
                *outDigestLine = ok
                    ? QStringLiteral("- `motion_switch_model`：已切换当前活动模型至 **#%1 %2**")
                          .arg(d.value(QStringLiteral("modelId")).toInt())
                          .arg(d.value(QStringLiteral("modelName")).toString())
                    : QStringLiteral("- `motion_switch_model` 失败：%1").arg(toolResult.value(QStringLiteral("error")).toString());
            }
            else if (toolName == QLatin1String("motion_set_param"))
            {
                *outDigestLine = QStringLiteral("- `motion_set_param`：%1 `%2[#%3].%4 = %5`")
                                     .arg(ok ? QStringLiteral("已修改") : QStringLiteral("修改失败"))
                                     .arg(args.value(QStringLiteral("collection")).toString())
                                     .arg(args.value(QStringLiteral("id")).toInt())
                                     .arg(args.value(QStringLiteral("field")).toString())
                                     .arg(args.value(QStringLiteral("value")).toVariant().toString());
            }
            else if (toolName == QLatin1String("motion_run_python"))
            {
                const QString pyOut = toolResult.value(QStringLiteral("stdout")).toString().trimmed();
                const QString pyErr = toolResult.value(QStringLiteral("error")).toString().trimmed();
                if (ok && !pyOut.isEmpty())
                    *outDigestLine = QStringLiteral("- `motion_run_python` 输出：\n```\n%1\n```").arg(pyOut.left(1200));
                else if (!ok)
                    *outDigestLine = QStringLiteral("- `motion_run_python` 异常：%1").arg(pyErr.left(300));
                else
                    *outDigestLine = QStringLiteral("- `motion_run_python`：脚本已执行完成");
            }
            else if (toolName == QLatin1String("motion_get_channel"))
            {
                const QJsonObject d = toolResult.value(QStringLiteral("data")).toObject();
                const QJsonObject st = d.value(QStringLiteral("stats")).toObject();
                if (ok && !d.isEmpty())
                {
                    *outDigestLine = QStringLiteral("- 通道 **%1**（%2）：绝对峰值 = **%3**，最小 = %4，最大 = %5，RMS = %6")
                                         .arg(d.value(QStringLiteral("name")).toString())
                                         .arg(d.value(QStringLiteral("unit")).toString(QStringLiteral("-")))
                                         .arg(st.value(QStringLiteral("absPeak")).toDouble(), 0, 'g', 5)
                                         .arg(st.value(QStringLiteral("min")).toDouble(), 0, 'g', 5)
                                         .arg(st.value(QStringLiteral("max")).toDouble(), 0, 'g', 5)
                                         .arg(st.value(QStringLiteral("rms")).toDouble(), 0, 'g', 5);
                }
            }
        }
        return toolResult;
    }

    void MotionXiaoMaiController::startAsyncOfflineSolve(int modelId, int scenarioId)
    {
        m_busy = true;
        m_cancelFlag = std::make_shared<std::atomic<bool>>(false);
        if (m_assistant)
        {
            m_assistant->setMood(XiaoMaiMood::Thinking);
            m_assistant->beginPendingAssistantMessage(QStringLiteral("正在后台求解模型 #%1 的方案 #%2（点击停止可中断）…").arg(modelId).arg(scenarioId));
        }

        auto cancelPtr = m_cancelFlag;
        QPointer<MotionXiaoMaiController> self(this);
        QtConcurrent::run([self, cancelPtr, modelId, scenarioId]() {
            if (!self)
                return;
            bool dummyMut = false;
            const QJsonObject resp = self->executeMotionToolFromWorker(
                QStringLiteral("motion_solve"),
                QJsonObject{{QStringLiteral("modelId"), modelId}, {QStringLiteral("scenarioId"), scenarioId}},
                cancelPtr.get(),
                &dummyMut);

            QString md;
            bool okSolve = resp.value(QStringLiteral("ok")).toBool();
            if (!okSolve)
            {
                md = QStringLiteral("**求解未完成**：%1").arg(resp.value(QStringLiteral("error")).toString());
            }
            else
            {
                const QJsonArray arr = resp.value(QStringLiteral("data")).toObject().value(QStringLiteral("solved")).toArray();
                md = QStringLiteral("### 求解完成（共 %1 个方案）\n\n| 方案 | 帧数 | 通道数 | 耗时 (ms) |\n| --- | :---: | :---: | :---: |\n").arg(arr.size());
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
                md += QStringLiteral("\n在模型 #%1 中选中方案 #%2，点击 **结果解读** 查看通道峰值。").arg(modelId).arg(scenarioId);
            }

            if (self)
            {
                QMetaObject::invokeMethod(self.data(), [self, md, okSolve]() {
                    if (!self)
                        return;
                    self->m_busy = false;
                    if (self->m_assistant)
                    {
                        self->m_assistant->setMood(XiaoMaiMood::Idle);
                        if (okSolve)
                            self->m_assistant->playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 2600);
                        else
                            self->m_assistant->playAction(XiaoMaiAction::Float, XiaoMaiExpression::Alert, 2800);
                        self->m_assistant->finishPendingAssistantMessage(md);
                    }
                }, Qt::QueuedConnection);
            }
        });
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
        else if (m_chatHistory.first().toObject().value(QStringLiteral("role")).toString() == QLatin1String("system"))
        {
            // 始终同步最新系统提示词契约
            QJsonObject sysMsg = m_chatHistory.first().toObject();
            sysMsg.insert(QStringLiteral("content"), cfg.systemPrompt);
            m_chatHistory[0] = sysMsg;
        }

        // 防御性清理历史尾部可能残留的未闭合 tool / tool_calls 消息，并剥离已完成旧轮次的 reasoning_content（遵循 Kimi / DeepSeek 多轮规范）
        while (!m_chatHistory.isEmpty())
        {
            const QJsonObject tail = m_chatHistory.last().toObject();
            const QString role = tail.value(QStringLiteral("role")).toString();
            if (role == QLatin1String("tool")
                || (role == QLatin1String("assistant") && tail.contains(QStringLiteral("tool_calls"))))
            {
                m_chatHistory.removeLast();
            }
            else
            {
                break;
            }
        }
        for (int hi = 0; hi < m_chatHistory.size(); ++hi)
        {
            QJsonObject ho = m_chatHistory[hi].toObject();
            if (ho.contains(QStringLiteral("reasoning_content")))
            {
                ho.remove(QStringLiteral("reasoning_content"));
                m_chatHistory[hi] = ho;
            }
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

        QJsonArray initialMessages = m_chatHistory;
        // 实时注入当前项目多模型工作区快照（仅注入当次请求上下文，不污染持久化历史），使小迈天然感知项目内全部已打开模型与当前活动模型
        {
            const QJsonObject listResp = MotionPythonBridge::dispatchJsonCommand(
                QJsonObject{{QStringLiteral("cmd"), QStringLiteral("list_models")}});
            if (listResp.value(QStringLiteral("ok")).toBool() && !initialMessages.isEmpty())
            {
                const QJsonObject ld = listResp.value(QStringLiteral("data")).toObject();
                const QJsonArray mArr = ld.value(QStringLiteral("models")).toArray();
                QString wsSnap = QStringLiteral("\n\n[当前项目多模型实时工作区状态]\n");
                const int activeId = ld.value(QStringLiteral("activeModelId")).toInt(-1);
                auto* vmm = MechPreData::mViewportModelManager::getInstance();
                auto* vm = vmm && activeId > 0 ? vmm->getViewportModel(activeId) : nullptr;
                if (vm && vm->getModelData())
                {
                    QString error;
                    const int sid = selectedScenario(m_mainWindow.data(), activeId, mxMotionRecord(vm->getModelData()), error);
                    wsSnap += sid >= 0
                        ? QStringLiteral("- 当前方案：modelId=%1，scenarioId=%2。求解或解读当前方案时仅使用这一项。\n").arg(activeId).arg(sid)
                        : QStringLiteral("- 未确定当前方案。若用户要求求解或解读当前方案，先请用户明确方案，禁止代选或改为全部。\n");
                }
                wsSnap += QStringLiteral("- 当前活动模型：#%1 %2（工作区共打开 %3 个多体模型）\n")
                              .arg(ld.value(QStringLiteral("activeModelId")).toInt(-1))
                              .arg(ld.value(QStringLiteral("activeModelName")).toString(QStringLiteral("无")))
                              .arg(mArr.size());
                for (const auto& mv : mArr)
                {
                    const QJsonObject mo = mv.toObject();
                    QStringList scTags;
                    for (const auto& sv : mo.value(QStringLiteral("scenarios")).toArray())
                    {
                        const QJsonObject so = sv.toObject();
                        scTags << QStringLiteral("#%1 \"%2\"(%3)")
                                      .arg(so.value(QStringLiteral("id")).toInt())
                                      .arg(so.value(QStringLiteral("name")).toString())
                                      .arg(so.value(QStringLiteral("solved")).toBool()
                                               ? QStringLiteral("已求解,%1帧").arg(so.value(QStringLiteral("frames")).toInt())
                                               : QStringLiteral("未求解"));
                    }
                    const QString srcFile = mo.value(QStringLiteral("sourceFile")).toString();
                    wsSnap += QStringLiteral("  * modelId=%1 | 名称=\"%2\"%3%4 | 刚体=%5, 运动副=%6 | 方案=[%7]\n")
                                  .arg(mo.value(QStringLiteral("modelId")).toInt())
                                  .arg(mo.value(QStringLiteral("modelName")).toString())
                                  .arg(mo.value(QStringLiteral("isActive")).toBool() ? QStringLiteral(" [当前活动]") : QString())
                                  .arg(srcFile.isEmpty() ? QString() : QStringLiteral(" | 来源=\"%1\"").arg(srcFile))
                                  .arg(mo.value(QStringLiteral("bodies")).toInt())
                                  .arg(mo.value(QStringLiteral("joints")).toInt())
                                  .arg(scTags.join(QStringLiteral(", ")));
                }
                wsSnap += QStringLiteral("- 提示：所有查询、修改、求解与结果通道工具均支持直接传入 `modelId` 或 `modelName` 跨模型读取与对比，也可调用 `motion_switch_model` 主动切换活动模型；切勿误称非活动模型无法读取或要求用户手动切换模型。");

                QJsonObject sys0 = initialMessages[0].toObject();
                if (sys0.value(QStringLiteral("role")).toString() == QLatin1String("system"))
                {
                    sys0.insert(QStringLiteral("content"), sys0.value(QStringLiteral("content")).toString() + wsSnap);
                    initialMessages[0] = sys0;
                }
            }
        }
        auto cancelPtr = m_cancelFlag;
        QPointer<MotionXiaoMaiController> self(this);

        QtConcurrent::run([self, cfg, tools, initialMessages, cancelPtr]() {
            QJsonArray messages = initialMessages;
            QString finalReply;
            QString thinkingTrace;
            QStringList toolDigests;
            bool mutated = false;
            bool hadFatalApiError = false;
            constexpr int kMaxToolRounds = 10;

            QElapsedTimer reasonUiClock;
            QElapsedTimer contentUiClock;
            reasonUiClock.start();
            contentUiClock.start();

            auto makeThrottledCallbacks = [&](QString& roundReason, QString& roundContent, const QString& phasePrefix) {
                LlmStreamCallbacks cb;
                cb.cancelFlag = cancelPtr.get();
                cb.onReasoningDelta = [&, phasePrefix](const QString& d) {
                    roundReason += d;
                    if (self && reasonUiClock.elapsed() >= 110)
                    {
                        reasonUiClock.restart();
                        const QString st = QStringLiteral("%1思考中… (%2 字)").arg(phasePrefix).arg(roundReason.size());
                        const QString rc = roundContent;
                        QMetaObject::invokeMethod(self.data(), [self, st, rc]() {
                            if (self && self->m_assistant)
                                self->m_assistant->updatePendingAssistantMessage(st, rc);
                        }, Qt::QueuedConnection);
                    }
                };
                cb.onContentDelta = [&, phasePrefix](const QString& d) {
                    roundContent += d;
                    if (self && contentUiClock.elapsed() >= 75)
                    {
                        contentUiClock.restart();
                        const QString st = QStringLiteral("%1小迈正在输出结论…").arg(phasePrefix);
                        const QString rc = roundContent;
                        QMetaObject::invokeMethod(self.data(), [self, st, rc]() {
                            if (self && self->m_assistant)
                                self->m_assistant->updatePendingAssistantMessage(st, rc);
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
                return cb;
            };

            for (int round = 0; round < kMaxToolRounds; ++round)
            {
                if (cancelPtr->load())
                {
                    finalReply = QStringLiteral("本轮请求已停止。");
                    break;
                }

                QString roundContent;
                QString roundReason;
                LlmStreamCallbacks cb = makeThrottledCallbacks(
                    roundReason,
                    roundContent,
                    round > 0 ? QStringLiteral("[第 %1 步] ").arg(round + 1) : QString());

                const LlmChatResponse resp = LlmClient::chatWithTools(cfg, messages, tools, cb);
                if (!resp.reasoning.isEmpty())
                {
                    if (!thinkingTrace.isEmpty()) thinkingTrace += QLatin1Char('\n');
                    thinkingTrace += resp.reasoning;
                }

                if (!resp.ok)
                {
                    hadFatalApiError = true;
                    finalReply = cancelPtr->load()
                        ? QStringLiteral("本轮请求已停止。")
                        : QStringLiteral("**调用大模型失败**：%1\n\n请在 **设置** 中检查接口地址与密钥，也可直接使用上方的本地工具。").arg(resp.error);
                    break;
                }

                if (resp.toolCalls.isEmpty())
                {
                    finalReply = resp.content.trimmed();
                    if (!finalReply.isEmpty())
                    {
                        QJsonObject aMsg;
                        aMsg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
                        aMsg.insert(QStringLiteral("content"), finalReply);
                        messages.push_back(aMsg);
                    }
                    break;
                }

                // 组装 assistant tool_calls 消息，并在后台/GUI 协同执行确定性多体工具（重度求解绝不锁死 GUI）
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
                // 关键兼容：Kimi (k2/k3-pro) 与 DeepSeek Reasoner 等推理模型要求在当前问题域的多步 tool_calls 循环内原样回传 reasoning_content，
                // 否则每轮都会丢失前序思维链并重新吐出数千字英文草稿耗尽 Token！
                if (!resp.reasoning.isEmpty()
                    && !cfg.baseUrl.contains(QLatin1String("api.openai.com"), Qt::CaseInsensitive))
                {
                    aToolMsg.insert(QStringLiteral("reasoning_content"), resp.reasoning);
                }
                aToolMsg.insert(QStringLiteral("tool_calls"), tcArr);
                messages.push_back(aToolMsg);

                for (const auto& tc : resp.toolCalls)
                {
                    if (cancelPtr->load())
                        break;

                    if (self)
                    {
                        const QString tName = tc.name;
                        QMetaObject::invokeMethod(self.data(), [self, tName]() {
                            if (self && self->m_assistant)
                                self->m_assistant->updatePendingAssistantMessage(QStringLiteral("正在执行工程工具：%1…").arg(tName));
                        }, Qt::QueuedConnection);
                    }

                    QJsonObject toolResult;
                    bool stepMutated = false;
                    QString digestLine;
                    if (self)
                    {
                        toolResult = self->executeMotionToolFromWorker(
                            tc.name, tc.arguments, cancelPtr.get(), &stepMutated, &digestLine);
                    }
                    if (stepMutated)
                        mutated = true;
                    if (!digestLine.isEmpty())
                        toolDigests.push_back(digestLine);

                    if (!thinkingTrace.isEmpty()) thinkingTrace += QLatin1Char('\n');
                    thinkingTrace += QStringLiteral("[工具 %1] 参数=%2").arg(
                        tc.name,
                        QString::fromUtf8(QJsonDocument(tc.arguments).toJson(QJsonDocument::Compact)).left(260));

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

            // 强制结论收口回合：若工具轮次跑满或模型只调了工具未输出正文结论，自动禁用工具再请求一次结构化中文总结！
            if (!cancelPtr->load() && !hadFatalApiError && finalReply.trimmed().isEmpty())
            {
                if (self)
                {
                    QMetaObject::invokeMethod(self.data(), [self]() {
                        if (self && self->m_assistant)
                            self->m_assistant->updatePendingAssistantMessage(QStringLiteral("正在整理计算结果…"));
                    }, Qt::QueuedConnection);
                }

                QJsonArray synthMessages = messages;
                QJsonObject forcePrompt;
                forcePrompt.insert(QStringLiteral("role"), QStringLiteral("user"));
                forcePrompt.insert(
                    QStringLiteral("content"),
                    QStringLiteral("你已完成工具调用。现在请不要再请求任何工具，立即基于上方工具已返回的真实仿真数据，"
                                   "用中文给出清晰的工程分析结论、关键指标数值对比（可用 Markdown 表格）与明确建议。"));
                synthMessages.push_back(forcePrompt);

                QString synthContent;
                QString synthReason;
                LlmStreamCallbacks synthCb = makeThrottledCallbacks(synthReason, synthContent, QStringLiteral("[总结] "));
                const LlmChatResponse synthResp = LlmClient::chatWithTools(cfg, synthMessages, QJsonArray(), synthCb);
                if (!synthResp.reasoning.isEmpty())
                {
                    if (!thinkingTrace.isEmpty()) thinkingTrace += QLatin1Char('\n');
                    thinkingTrace += synthResp.reasoning;
                }
                if (synthResp.ok && !synthResp.content.trimmed().isEmpty())
                {
                    finalReply = synthResp.content.trimmed();
                }
            }

            // 兜底保障：即便用户中途点击停止或云端总结超时，也根据已执行的确定性工具结果输出有价值的中文数据摘要，绝不只打印“已完成工具调用。”
            if (finalReply.trimmed().isEmpty())
            {
                if (cancelPtr->load())
                {
                    finalReply = QStringLiteral("### 已按您的指令中止推理\n\n");
                }
                else
                {
                    finalReply = QStringLiteral("### 本轮多体工具执行结果摘要\n\n");
                }
                if (!toolDigests.isEmpty())
                {
                    finalReply += toolDigests.join(QLatin1Char('\n')) + QStringLiteral("\n\n");
                    finalReply += QStringLiteral("可点击上方 **结果解读** 查看完整通道峰值表，或继续针对具体运动体/通道提问。");
                }
                else
                {
                    finalReply += QStringLiteral("大模型本轮未返回有效文本结论，请重试或切换响应更稳定的模型。");
                }
            }

            // 确保持久化到 m_chatHistory 的消息队列严格闭合，绝不残留悬空 tool_calls 污染下一轮对话
            if (!messages.isEmpty())
            {
                const QJsonObject tail = messages.last().toObject();
                const QString tailRole = tail.value(QStringLiteral("role")).toString();
                if (tailRole == QLatin1String("tool"))
                {
                    QJsonObject closeMsg;
                    closeMsg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
                    closeMsg.insert(QStringLiteral("content"), finalReply);
                    messages.push_back(closeMsg);
                }
                else if (tailRole == QLatin1String("assistant") && tail.contains(QStringLiteral("tool_calls")))
                {
                    messages.removeLast();
                    QJsonObject closeMsg;
                    closeMsg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
                    closeMsg.insert(QStringLiteral("content"), finalReply);
                    messages.push_back(closeMsg);
                }
                else if (tailRole == QLatin1String("user"))
                {
                    QJsonObject closeMsg;
                    closeMsg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
                    closeMsg.insert(QStringLiteral("content"), finalReply);
                    messages.push_back(closeMsg);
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
                            finalReply,
                            thinkingTrace,
                            mutated,
                            mutated ? QStringLiteral("撤销本轮模型参数修改") : QString());
                    }
                }, Qt::QueuedConnection);
            }
        });
    }
} // namespace MxMotionExt
