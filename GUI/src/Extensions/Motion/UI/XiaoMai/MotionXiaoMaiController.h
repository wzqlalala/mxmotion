#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionLlmClient.h"
#include "MotionXiaoMaiAssistant.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <atomic>
#include <memory>

class QMainWindow;

namespace MxMotionExt
{
    class XiaoMaiAssistant;

    /**
     * @brief MxSim.Motion「小迈」多体工程智能体总控器
     *
     * 职责：
     * 1. 在主窗口挂载默认隐藏的 6 关节悬浮小迈助手（F2 或功能区一键呼出），同步浅/深主题；
     * 2. 提供离线确定性快捷剧本（模型体检、立即求解、结果解读、曲线极值、脚本批算、动画回放、打开报告生成器）；
     * 3. 当配置了 OpenAI 兼容或企业内网私有大模型时，启动多轮流式 SSE Tool-Calling，
     *    直接调用 MotionPythonBridge 的 14 项确定性多体工具与内置 Python 3.7 脚本引擎，并自动保存撤销快照。
     */
    class MX_EXT_MOTION_EXPORT MotionXiaoMaiController final : public QObject
    {
        Q_OBJECT
    public:
        static MotionXiaoMaiController* instance();

        void install(QMainWindow* mainWindow);
        void toggleVisible();
        void showAndOpenChat();
        void openConfigDialog(QWidget* parent = nullptr);

        XiaoMaiAssistant* assistant() const { return m_assistant.data(); }

    private:
        explicit MotionXiaoMaiController(QObject* parent = nullptr);

        void ensureAssistant();
        void syncTheme();
        void refreshModelBadge();
        QString handleQuickOrChatPrompt(const QString& prompt, bool isQuickAction);
        QString runOfflineQuickAction(const QString& actionKey);
        void startAsyncOfflineSolve(int modelId, int scenarioId);
        void startLlmConversation(const QString& userPrompt);
        QJsonObject executeMotionToolOnGuiThread(const QString& toolName, const QJsonObject& args, bool* outMutated);
        QJsonObject executeMotionToolFromWorker(const QString& toolName,
                                                const QJsonObject& args,
                                                std::atomic<bool>* cancelFlag,
                                                bool* outMutated,
                                                QString* outDigestLine = nullptr);
        static QJsonArray buildToolSchemas();
        void captureUndoSnapshot(int targetModelId = -1);
        void undoLastAiEdit();

        QPointer<QMainWindow> m_mainWindow;
        QPointer<XiaoMaiAssistant> m_assistant;
        QJsonArray m_chatHistory;
        std::shared_ptr<std::atomic<bool>> m_cancelFlag;
        bool m_busy = false;

        int m_undoModelId = -1;
        QJsonObject m_undoRootDoc;
        QString m_undoNote;
    };
} // namespace MxMotionExt
