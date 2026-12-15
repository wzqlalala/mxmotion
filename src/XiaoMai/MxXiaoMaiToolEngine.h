#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"
#include "Sketch/MxSketchDocument.h"
#include "XiaoMai/MxXiaoMaiUndoAndAudit.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVector>

#include <memory>
#include <unordered_map>
#include <vector>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxXiaoMai
{
    struct ToolCatalogEntry
    {
        QString domain;      // "几何造型" | "参数草图" | "有限元网格" | "多体与机电液"
        QString name;        // OpenAI tool function name
        QString summary;     // 中文工程能力说明
        QJsonObject schema;  // OpenAI function tool schema
    };

    // =========================================================================
    // 小迈全栈确定性工程工具引擎（几何 + 草图 + 自研体网格 + 多体 + 机电液 + 后处理）
    // 支持：
    //   1. 28 项 OpenAI Function-Calling 工具注册与主线程确定性执行；
    //   2. 全工作区原子级快照撤销（同时还原三维几何装配、草图、有限元网格与多体机电液模型）；
    //   3. 离线确定性快捷剧本与自然语言建模/仿真意图路由（无外网 API Key 亦可驱动内核建模与求解）；
    //   4. 对话超链接（part:/sketch:/mesh:/body:/flex:/joint:/drive:/spring:）联动三维视口聚焦。
    // =========================================================================
    class MxXiaoMaiToolEngine final : public QObject
    {
        Q_OBJECT
    public:
        explicit MxXiaoMaiToolEngine(MxUi::MxMainWindow* mainWindow, QObject* parent = nullptr);
        ~MxXiaoMaiToolEngine() override = default;

        const QVector<ToolCatalogEntry>& catalog() const { return m_catalog; }
        QJsonArray openAiToolSchemas() const;
        QJsonArray mcpToolDefinitions() const;
        int toolCount() const { return m_catalog.size(); }

        // 执行单项确定性工程工具（在 Qt GUI 主线程调用）
        QJsonObject executeTool(const QString& toolName,
                                const QJsonObject& args,
                                bool* outMutated = nullptr,
                                QString* outStepTrace = nullptr);

        // 离线快捷剧本 + 中文自然语言确定性意图执行（当未配置外部 LLM 或点击快捷芯片/斜杠指令时即时响应）
        QString tryRunLocalPlaybookOrIntent(const QString& prompt,
                                            bool isQuickAction,
                                            bool forceLocalFallback,
                                            bool* outMutated = nullptr,
                                            QStringList* outStepTraces = nullptr);

        // 分层多步 Undo 栈与可复现脚本审计（20 轻多体 / 5 重全工作区 + 512 MB 预算）
        void captureWorkspaceSnapshot(const QString& label = QString(),
                                      SnapshotTier tier = SnapshotTier::FullWorkspace);
        void setTurnSnapshotLocked(bool locked) { m_undoAudit.setTurnLock(locked); }
        bool undoLastWorkspaceSnapshot(QString* outSummary = nullptr);
        bool undoToTxId(const QString& txId, QString* outSummary = nullptr);
        void clearSnapshot();
        bool hasUndoSnapshot() const { return m_undoAudit.hasUndoEntries(); }
        MxXiaoMaiUndoAndAudit& undoAudit() { return m_undoAudit; }
        const MxXiaoMaiUndoAndAudit& undoAudit() const { return m_undoAudit; }
        void setActiveAuditStage(const QString& stageId) { m_activeStageId = stageId; }

        // 点击回复中的实体链接联动三维视口聚焦与对应参数面板
        bool focusEntityByLink(const QString& scheme, int id, QString* outToast = nullptr);

    private:
        void registerAllTools();
        void registerGeoFullCoverageTools();
        void registerMotionFullCoverageTools();
        bool tryExecuteGeoFullCoverageTool(const QString& toolName,
                                           const QJsonObject& args,
                                           bool* outMutated,
                                           QString* outStepTrace,
                                           QJsonObject& outResult);
        bool tryExecuteMotionFullCoverageTool(const QString& toolName,
                                              const QJsonObject& args,
                                              bool* outMutated,
                                              QString* outStepTrace,
                                              QJsonObject& outResult);
        void syncCadAndViewportAfterEdit(uint32_t focusNodeId = 0, bool fitView = false);

        MxUi::MxMainWindow* m_mainWin = nullptr;
        QVector<ToolCatalogEntry> m_catalog;
        MxXiaoMaiUndoAndAudit m_undoAudit;
        QString m_activeStageId = QStringLiteral("free_chat");
    };
} // namespace MxXiaoMai
