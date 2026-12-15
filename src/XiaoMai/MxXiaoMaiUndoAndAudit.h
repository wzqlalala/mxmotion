#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"
#include "Sketch/MxSketchDocument.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxXiaoMai
{
    enum class SnapshotTier : uint8_t
    {
        MotionOnly    = 0, // 轻量多体/机电液快照（仅存 motionStreamBytes，默认保留 20 步）
        FullWorkspace = 1  // 重度全工作区快照（含几何装配/草图/网格/多体，默认保留 5 步且受 512 MB 预算限制）
    };

    struct ScriptAuditEntry
    {
        QString txId;
        QString stage;
        QString label;
        QString script;
        QString basis;
        QString timestampIso;
        SnapshotTier tier = SnapshotTier::MotionOnly;
        bool canUndo = true;
        bool snapshotEvicted = false;
    };

    // =========================================================================
    // 分层多步 Undo 栈（20 轻 / 5 重 + 512 MB 内存预算）与可复现脚本审计账本
    // =========================================================================
    class MxXiaoMaiUndoAndAudit final
    {
    public:
        static constexpr int kMaxMotionOnlySnapshots = 20;
        static constexpr int kMaxFullSnapshots       = 5;
        static constexpr std::size_t kMaxTotalMemoryBytes = 512ull * 1024ull * 1024ull;

        MxXiaoMaiUndoAndAudit() = default;

        // 捕获分层快照并返回新生成的 txId；若处于单轮事务锁内则复用当前活跃 txId
        QString captureSnapshot(MxUi::MxMainWindow* mainWin,
                                SnapshotTier tier,
                                const QString& label,
                                const QString& stage = QString(),
                                const QString& scriptSnippet = QString(),
                                const QString& basis = QString());

        void setTurnLock(bool locked);
        bool isTurnLocked() const noexcept { return m_turnLocked; }
        QString activeTurnTxId() const { return m_activeTurnTxId; }

        // 追加或更新脚本审计条目（便于同一事务下记录完整复现脚本）
        void recordScriptTrace(const QString& txId,
                               const QString& stage,
                               const QString& label,
                               const QString& script,
                               const QString& basis,
                               SnapshotTier tier = SnapshotTier::MotionOnly,
                               bool canUndo = true);

        // 撤销最新一笔或回滚至指定 txId（包含该 txId 本身，恢复至其执行前状态）
        bool undoLatest(MxUi::MxMainWindow* mainWin, QString* outSummary = nullptr);
        bool undoToTxId(MxUi::MxMainWindow* mainWin, const QString& txId, QString* outSummary = nullptr);

        void clearAll();

        bool hasUndoEntries() const { return !m_snapshots.isEmpty(); }
        int undoDepth() const { return m_snapshots.size(); }
        int motionOnlyDepth() const;
        int fullWorkspaceDepth() const;
        std::size_t totalEstimatedBytes() const;

        const QVector<ScriptAuditEntry>& scriptEntries() const { return m_scripts; }
        QString buildReproduciblePythonScript() const;

        // 估算某次工具调用应归属的快照层级
        static SnapshotTier tierForToolName(const QString& toolName);
        static QString formatToolCallScript(const QString& toolName, const QJsonObject& args);

    private:
        struct SnapshotEntry
        {
            QString txId;
            QString label;
            SnapshotTier tier = SnapshotTier::MotionOnly;
            std::size_t estimatedBytes = 0;

            QByteArray motionStreamBytes;
            bool hasFullData = false;
            MxGeo::MxAssemblyDocument assemblyDoc;
            std::vector<MxSketch::MxSketchDocument> sketches;
            int activeSketchIndex = -1;
            std::unordered_map<uint32_t, MxMesh::PartMeshData> instanceMeshes;
            std::unordered_map<uint32_t, MxMesh::PartMeshData> protoMeshes;
            std::unordered_set<uint32_t> protoMeshExcludedNodes;
        };

        void enforceBudgets();
        bool applySnapshotEntry(MxUi::MxMainWindow* mainWin, const SnapshotEntry& snap, QString* outSummary);
        static std::size_t estimateFullSnapshotBytes(const SnapshotEntry& snap);

        QVector<SnapshotEntry> m_snapshots;
        QVector<ScriptAuditEntry> m_scripts;
        uint64_t m_txSeq = 0;
        bool m_turnLocked = false;
        QString m_activeTurnTxId;
    };

    // =========================================================================
    // 可选云端脱敏映射器：在发往外部云端 LLM 前双向映射真实零件名、实体名与本机路径
    // =========================================================================
    class AnonymizationMapper final
    {
    public:
        void clear();
        void buildFromWorkspace(MxUi::MxMainWindow* mainWin);

        QString anonymizeText(const QString& input) const;
        QString deanonymizeText(const QString& input) const;
        QJsonValue anonymizeJson(const QJsonValue& value) const;
        QJsonValue deanonymizeJson(const QJsonValue& value) const;

        int mappingCount() const { return m_realToAlias.size(); }
        bool isEmpty() const { return m_realToAlias.isEmpty(); }

    private:
        void addMapping(const QString& realText, const QString& aliasText);

        QMap<QString, QString> m_realToAlias;
        QMap<QString, QString> m_aliasToReal;
        QStringList m_sortedRealKeys;
        QStringList m_sortedAliasKeys;
    };
} // namespace MxXiaoMai
