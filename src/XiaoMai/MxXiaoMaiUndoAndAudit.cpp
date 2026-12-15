#include "XiaoMai/MxXiaoMaiUndoAndAudit.h"

#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "UiShell/MxMainWindow.h"

#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>

namespace MxXiaoMai
{
    SnapshotTier MxXiaoMaiUndoAndAudit::tierForToolName(const QString& toolName)
    {
        if (toolName.startsWith(QLatin1String("geo_")) ||
            toolName.startsWith(QLatin1String("sketch_")) ||
            toolName.startsWith(QLatin1String("mesh_")) ||
            toolName == QLatin1String("workspace_reset_or_showcase") ||
            toolName == QLatin1String("motion_convert_rigid_to_flex") ||
            toolName == QLatin1String("motion_mechanism_templates"))
        {
            return SnapshotTier::FullWorkspace;
        }
        return SnapshotTier::MotionOnly;
    }

    QString MxXiaoMaiUndoAndAudit::formatToolCallScript(const QString& toolName, const QJsonObject& args)
    {
        const QString jsonArgs = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
        return QStringLiteral("xiaomai.call_tool(\"%1\", %2)").arg(toolName, jsonArgs);
    }

    std::size_t MxXiaoMaiUndoAndAudit::estimateFullSnapshotBytes(const SnapshotEntry& snap)
    {
        std::size_t bytes = static_cast<std::size_t>(snap.motionStreamBytes.size()) + 1024u;
        if (!snap.hasFullData)
            return bytes;

        for (const auto& pr : snap.assemblyDoc.prototypes())
        {
            bytes += pr.triVertices.size() * sizeof(MxGeo::RenderSolidVertex);
            bytes += pr.triIndices.size() * sizeof(uint32_t);
            bytes += pr.edgeVertices.size() * sizeof(MxGeo::RenderEdgeVertex);
            bytes += pr.edgeIndices.size() * sizeof(uint32_t);
            bytes += pr.faceMeta.size() * sizeof(MxGeo::AnalyticFeatureMeta);
        }
        for (const auto& kv : snap.instanceMeshes)
        {
            bytes += kv.second.nodes.size() * sizeof(decltype(kv.second.nodes)::value_type);
            bytes += kv.second.tets.size()  * sizeof(decltype(kv.second.tets)::value_type);
            bytes += kv.second.tris.size()  * sizeof(decltype(kv.second.tris)::value_type);
        }
        for (const auto& kv : snap.protoMeshes)
        {
            bytes += kv.second.nodes.size() * sizeof(decltype(kv.second.nodes)::value_type);
            bytes += kv.second.tets.size()  * sizeof(decltype(kv.second.tets)::value_type);
            bytes += kv.second.tris.size()  * sizeof(decltype(kv.second.tris)::value_type);
        }
        bytes += snap.sketches.size() * 8192u;
        return bytes;
    }

    QString MxXiaoMaiUndoAndAudit::captureSnapshot(MxUi::MxMainWindow* mainWin,
                                                   SnapshotTier tier,
                                                   const QString& label,
                                                   const QString& stage,
                                                   const QString& scriptSnippet,
                                                   const QString& basis)
    {
        if (!mainWin)
            return QString();

        if (m_turnLocked && !m_activeTurnTxId.isEmpty())
        {
            // 若同轮内从轻量写升级为重度写，就地升级本轮首帧快照，不丢失重度回滚能力
            if (tier == SnapshotTier::FullWorkspace && !m_snapshots.isEmpty() &&
                m_snapshots.back().txId == m_activeTurnTxId && !m_snapshots.back().hasFullData)
            {
                auto& back = m_snapshots.back();
                back.tier = SnapshotTier::FullWorkspace;
                back.hasFullData = true;
                back.assemblyDoc = mainWin->assemblyDocument();
                back.sketches.clear();
                for (const auto& sk : mainWin->sketches())
                {
                    if (sk) back.sketches.push_back(*sk);
                }
                back.activeSketchIndex      = mainWin->workspaceSession().activeSketchIndex;
                back.instanceMeshes         = mainWin->instanceMeshes();
                back.protoMeshes            = mainWin->prototypeMeshes();
                back.protoMeshExcludedNodes = mainWin->protoMeshExcludedNodes();
                back.estimatedBytes         = estimateFullSnapshotBytes(back);
                enforceBudgets();
            }
            if (!scriptSnippet.isEmpty())
                recordScriptTrace(m_activeTurnTxId, stage, label, scriptSnippet, basis, tier, true);
            return m_activeTurnTxId;
        }

        ++m_txSeq;
        const QString txId = QStringLiteral("tx_%1_%2")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("HHmmss")))
            .arg(m_txSeq, 4, 10, QLatin1Char('0'));

        SnapshotEntry entry;
        entry.txId  = txId;
        entry.label = label.trimmed().isEmpty() ? QStringLiteral("工作区修改") : label.trimmed();
        entry.tier  = tier;

        if (auto* wb = mainWin->motionWorkbench())
            entry.motionStreamBytes = wb->serializeModel(1);

        if (tier == SnapshotTier::FullWorkspace)
        {
            entry.hasFullData = true;
            entry.assemblyDoc = mainWin->assemblyDocument();
            for (const auto& sk : mainWin->sketches())
            {
                if (sk) entry.sketches.push_back(*sk);
            }
            entry.activeSketchIndex      = mainWin->workspaceSession().activeSketchIndex;
            entry.instanceMeshes         = mainWin->instanceMeshes();
            entry.protoMeshes            = mainWin->prototypeMeshes();
            entry.protoMeshExcludedNodes = mainWin->protoMeshExcludedNodes();
        }
        entry.estimatedBytes = estimateFullSnapshotBytes(entry);
        m_snapshots.push_back(std::move(entry));

        if (m_turnLocked)
            m_activeTurnTxId = txId;

        enforceBudgets();

        if (!scriptSnippet.isEmpty())
            recordScriptTrace(txId, stage, label, scriptSnippet, basis, tier, true);

        return txId;
    }

    void MxXiaoMaiUndoAndAudit::setTurnLock(bool locked)
    {
        m_turnLocked = locked;
        if (!locked)
            m_activeTurnTxId.clear();
    }

    void MxXiaoMaiUndoAndAudit::recordScriptTrace(const QString& txId,
                                                  const QString& stage,
                                                  const QString& label,
                                                  const QString& script,
                                                  const QString& basis,
                                                  SnapshotTier tier,
                                                  bool canUndo)
    {
        ScriptAuditEntry s;
        s.txId         = txId;
        s.stage        = stage;
        s.label        = label;
        s.script       = script;
        s.basis        = basis;
        s.timestampIso = QDateTime::currentDateTime().toString(Qt::ISODate);
        s.tier         = tier;
        s.canUndo      = canUndo;
        m_scripts.push_back(std::move(s));
        while (m_scripts.size() > 120)
            m_scripts.removeFirst();
    }

    void MxXiaoMaiUndoAndAudit::enforceBudgets()
    {
        auto markEvicted = [this](const QString& evictedTxId) {
            for (auto& sc : m_scripts)
            {
                if (sc.txId == evictedTxId)
                {
                    sc.canUndo = false;
                    sc.snapshotEvicted = true;
                }
            }
        };

        // 1. 限制 FullWorkspace 快照数量（最多 5 步）
        while (fullWorkspaceDepth() > kMaxFullSnapshots)
        {
            int victim = -1;
            for (int i = 0; i < m_snapshots.size(); ++i)
            {
                if (m_snapshots[i].tier == SnapshotTier::FullWorkspace)
                {
                    victim = i;
                    break;
                }
            }
            if (victim < 0) break;
            markEvicted(m_snapshots[victim].txId);
            m_snapshots.removeAt(victim);
        }

        // 2. 限制 MotionOnly 快照数量（最多 20 步）
        while (motionOnlyDepth() > kMaxMotionOnlySnapshots)
        {
            int victim = -1;
            for (int i = 0; i < m_snapshots.size(); ++i)
            {
                if (m_snapshots[i].tier == SnapshotTier::MotionOnly)
                {
                    victim = i;
                    break;
                }
            }
            if (victim < 0) break;
            markEvicted(m_snapshots[victim].txId);
            m_snapshots.removeAt(victim);
        }

        // 3. 限制总内存占用 <= 512 MB（优先淘汰最早的重度快照，但保留最新一条快照）
        while (m_snapshots.size() > 1 && totalEstimatedBytes() > kMaxTotalMemoryBytes)
        {
            int victim = -1;
            for (int i = 0; i < m_snapshots.size() - 1; ++i)
            {
                if (m_snapshots[i].tier == SnapshotTier::FullWorkspace)
                {
                    victim = i;
                    break;
                }
            }
            if (victim < 0) victim = 0;
            markEvicted(m_snapshots[victim].txId);
            m_snapshots.removeAt(victim);
        }
    }

    bool MxXiaoMaiUndoAndAudit::applySnapshotEntry(MxUi::MxMainWindow* mainWin,
                                                   const SnapshotEntry& snap,
                                                   QString* outSummary)
    {
        if (!mainWin)
            return false;

        mainWin->unEditInfoWindow();
        auto& sess = mainWin->workspaceSession();

        if (snap.hasFullData)
        {
            sess.document = snap.assemblyDoc;
            sess.sketches.clear();
            for (const auto& skVal : snap.sketches)
                sess.sketches.push_back(std::make_unique<MxSketch::MxSketchDocument>(skVal));
            sess.activeSketchIndex      = std::clamp(snap.activeSketchIndex, -1, static_cast<int>(sess.sketches.size()) - 1);
            sess.instanceMeshes         = snap.instanceMeshes;
            sess.prototypeMeshes        = snap.protoMeshes;
            sess.protoMeshExcludedNodes = snap.protoMeshExcludedNodes;
            sess.selectionState.selectedHits.clear();
            sess.selectionState.partSurfaceHighlights.clear();
            sess.selectionState.featurePreview.clear();
            MxRender::MxBgfxContext::instance().syncDocumentGpuCache(sess.document);
        }
        else
        {
            sess.selectionState.partSurfaceHighlights.clear();
            sess.selectionState.featurePreview.clear();
        }

        if (auto* wb = mainWin->motionWorkbench())
        {
            if (!snap.motionStreamBytes.isEmpty())
                wb->deserializeModel(1, snap.motionStreamBytes);
            else
                wb->clearModel(1);
            wb->syncViewportSymbolsAndPostFrame();
        }

        sess.notifyAllViewsChanged();
        if (snap.hasFullData && mainWin->primaryViewport())
            mainWin->primaryViewport()->fitAll();
        MxRender::MxBgfxContext::instance().requestFrame();

        if (outSummary)
        {
            *outSummary = snap.hasFullData
                ? QStringLiteral("已回滚全工作区快照 %1 · %2，恢复 %3 个几何零件、草图、网格与多体模型")
                      .arg(snap.txId, snap.label)
                      .arg(sess.document.totalLeafInstanceCount())
                : QStringLiteral("已回滚多体轻量快照 %1 · %2，剩余 %3 步可撤销")
                      .arg(snap.txId, snap.label)
                      .arg(m_snapshots.size());
        }
        return true;
    }

    bool MxXiaoMaiUndoAndAudit::undoLatest(MxUi::MxMainWindow* mainWin, QString* outSummary)
    {
        if (m_snapshots.isEmpty() || !mainWin)
            return false;
        const SnapshotEntry snap = m_snapshots.takeLast();
        for (int i = m_scripts.size() - 1; i >= 0; --i)
        {
            if (m_scripts[i].txId == snap.txId)
                m_scripts.removeAt(i);
        }
        return applySnapshotEntry(mainWin, snap, outSummary);
    }

    bool MxXiaoMaiUndoAndAudit::undoToTxId(MxUi::MxMainWindow* mainWin,
                                           const QString& txId,
                                           QString* outSummary)
    {
        if (txId.trimmed().isEmpty())
            return undoLatest(mainWin, outSummary);

        int idx = -1;
        for (int i = m_snapshots.size() - 1; i >= 0; --i)
        {
            if (m_snapshots[i].txId == txId)
            {
                idx = i;
                break;
            }
        }
        if (idx < 0 || !mainWin)
            return false;

        // 若目标点之后存在重度修改，须确保目标快照本身恢复完整状态（若目标为轻量而后续含重度，取最早受影响重度快照合并几何）
        SnapshotEntry targetSnap = m_snapshots[idx];
        if (!targetSnap.hasFullData)
        {
            for (int k = idx + 1; k < m_snapshots.size(); ++k)
            {
                if (m_snapshots[k].hasFullData)
                {
                    targetSnap.hasFullData       = true;
                    targetSnap.assemblyDoc       = m_snapshots[k].assemblyDoc;
                    targetSnap.sketches          = m_snapshots[k].sketches;
                    targetSnap.activeSketchIndex      = m_snapshots[k].activeSketchIndex;
                    targetSnap.instanceMeshes         = m_snapshots[k].instanceMeshes;
                    targetSnap.protoMeshes            = m_snapshots[k].protoMeshes;
                    targetSnap.protoMeshExcludedNodes = m_snapshots[k].protoMeshExcludedNodes;
                    break;
                }
            }
        }

        QVector<QString> droppedTxIds;
        for (int k = idx; k < m_snapshots.size(); ++k)
            droppedTxIds.push_back(m_snapshots[k].txId);
        m_snapshots.erase(m_snapshots.begin() + idx, m_snapshots.end());

        for (int i = m_scripts.size() - 1; i >= 0; --i)
        {
            if (droppedTxIds.contains(m_scripts[i].txId))
                m_scripts.removeAt(i);
        }

        return applySnapshotEntry(mainWin, targetSnap, outSummary);
    }

    void MxXiaoMaiUndoAndAudit::clearAll()
    {
        m_snapshots.clear();
        m_scripts.clear();
        m_turnLocked = false;
        m_activeTurnTxId.clear();
    }

    int MxXiaoMaiUndoAndAudit::motionOnlyDepth() const
    {
        int n = 0;
        for (const auto& s : m_snapshots)
            if (s.tier == SnapshotTier::MotionOnly) ++n;
        return n;
    }

    int MxXiaoMaiUndoAndAudit::fullWorkspaceDepth() const
    {
        int n = 0;
        for (const auto& s : m_snapshots)
            if (s.tier == SnapshotTier::FullWorkspace) ++n;
        return n;
    }

    std::size_t MxXiaoMaiUndoAndAudit::totalEstimatedBytes() const
    {
        std::size_t total = 0;
        for (const auto& s : m_snapshots)
            total += s.estimatedBytes;
        return total;
    }

    QString MxXiaoMaiUndoAndAudit::buildReproduciblePythonScript() const
    {
        QStringList lines;
        lines << QStringLiteral("# MxSim.XiaoMai v2 自动生成可复现工程宏脚本");
        lines << QStringLiteral("# 需先启动 MxMotion，脚本自动读取 %LOCALAPPDATA%\\MxSim\\Motion\\mcp-runtime.json 直连本地 MCP");
        lines << QStringLiteral("import json, os, pathlib, urllib.request");
        lines << QStringLiteral("");
        lines << QStringLiteral("cfg_path = pathlib.Path(os.environ['LOCALAPPDATA']) / 'MxSim' / 'Motion' / 'mcp-runtime.json'");
        lines << QStringLiteral("rt = json.loads(cfg_path.read_text(encoding='utf-8'))");
        lines << QStringLiteral("");
        lines << QStringLiteral("class XiaoMaiClient:");
        lines << QStringLiteral("    def __init__(self, endpoint, token):");
        lines << QStringLiteral("        self.endpoint, self.token, self.seq = endpoint, token, 0");
        lines << QStringLiteral("    def call_tool(self, name, arguments=None):");
        lines << QStringLiteral("        self.seq += 1");
        lines << QStringLiteral("        body = json.dumps({'jsonrpc':'2.0','id':self.seq,'method':'tools/call','params':{'name':name,'arguments':arguments or {}}}).encode('utf-8')");
        lines << QStringLiteral("        req = urllib.request.Request(self.endpoint, data=body, headers={'Content-Type':'application/json','Authorization':f'Bearer {self.token}','X-MxSim-AutoApprove':'1'})");
        lines << QStringLiteral("        with urllib.request.urlopen(req, timeout=60) as resp:");
        lines << QStringLiteral("            return json.loads(resp.read().decode('utf-8'))");
        lines << QStringLiteral("");
        lines << QStringLiteral("xiaomai = XiaoMaiClient(rt['mcp_endpoint'], rt['token'])");
        lines << QStringLiteral("");
        for (const auto& s : m_scripts)
        {
            lines << QStringLiteral("# [%1] %2 — 依据: %3").arg(s.txId, s.label, s.basis.isEmpty() ? QStringLiteral("用户指令") : s.basis);
            lines << s.script;
        }
        return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
    }

    // =========================================================================
    // AnonymizationMapper
    // =========================================================================
    void AnonymizationMapper::clear()
    {
        m_realToAlias.clear();
        m_aliasToReal.clear();
        m_sortedRealKeys.clear();
        m_sortedAliasKeys.clear();
    }

    void AnonymizationMapper::addMapping(const QString& realText, const QString& aliasText)
    {
        const QString r = realText.trimmed();
        const QString a = aliasText.trimmed();
        if (r.size() < 2 || a.isEmpty() || r == a)
            return;
        if (m_realToAlias.contains(r) || m_aliasToReal.contains(a))
            return;
        m_realToAlias.insert(r, a);
        m_aliasToReal.insert(a, r);
    }

    void AnonymizationMapper::buildFromWorkspace(MxUi::MxMainWindow* mainWin)
    {
        clear();
        if (!mainWin)
            return;

        int partIdx = 1;
        for (const auto& nd : mainWin->assemblyDocument().nodes())
        {
            if (nd.nodeId == mainWin->assemblyDocument().rootNodeId())
                continue;
            addMapping(nd.name, QStringLiteral("Part_%1").arg(partIdx++, 2, 10, QLatin1Char('0')));
        }

        if (auto* wb = mainWin->motionWorkbench())
        {
            const auto& md = wb->motionDocument();
            auto mapCollection = [&](const QString& col, const QString& prefix) {
                int idx = 1;
                for (const auto& v : md.collection(col))
                {
                    const QString nm = v.toObject().value(QStringLiteral("name")).toString();
                    addMapping(nm, QStringLiteral("%1_%2").arg(prefix).arg(idx++, 2, 10, QLatin1Char('0')));
                }
            };
            mapCollection(QStringLiteral("bodies"),         QStringLiteral("Body"));
            mapCollection(QStringLiteral("joints"),         QStringLiteral("Joint"));
            mapCollection(QStringLiteral("drives"),         QStringLiteral("Drive"));
            mapCollection(QStringLiteral("contacts"),       QStringLiteral("Contact"));
            mapCollection(QStringLiteral("autoFlexBodies"), QStringLiteral("FlexBody"));
            mapCollection(QStringLiteral("scenarios"),      QStringLiteral("Scenario"));
        }

        m_sortedRealKeys  = m_realToAlias.keys();
        m_sortedAliasKeys = m_aliasToReal.keys();
        auto byLenDesc = [](const QString& a, const QString& b) { return a.size() > b.size(); };
        std::sort(m_sortedRealKeys.begin(), m_sortedRealKeys.end(), byLenDesc);
        std::sort(m_sortedAliasKeys.begin(), m_sortedAliasKeys.end(), byLenDesc);
    }

    QString AnonymizationMapper::anonymizeText(const QString& input) const
    {
        QString out = input;
        for (const QString& k : m_sortedRealKeys)
            out.replace(k, m_realToAlias.value(k));
        // 同时遮蔽 Windows 盘符绝对路径（如 E:\secret\project\foo.step -> <LOCAL_PATH>/foo.step）
        static const QRegularExpression winPathRe(QStringLiteral(R"([A-Za-z]:\\(?:[^\\\s"'<>|]+\\)+)"));
        out.replace(winPathRe, QStringLiteral("<LOCAL_PATH>/"));
        return out;
    }

    QString AnonymizationMapper::deanonymizeText(const QString& input) const
    {
        QString out = input;
        for (const QString& k : m_sortedAliasKeys)
            out.replace(k, m_aliasToReal.value(k));
        return out;
    }

    QJsonValue AnonymizationMapper::anonymizeJson(const QJsonValue& value) const
    {
        if (value.isString())
            return anonymizeText(value.toString());
        if (value.isArray())
        {
            QJsonArray arr;
            for (const auto& v : value.toArray())
                arr.push_back(anonymizeJson(v));
            return arr;
        }
        if (value.isObject())
        {
            QJsonObject out;
            const QJsonObject obj = value.toObject();
            for (auto it = obj.begin(); it != obj.end(); ++it)
                out.insert(it.key(), anonymizeJson(it.value()));
            return out;
        }
        return value;
    }

    QJsonValue AnonymizationMapper::deanonymizeJson(const QJsonValue& value) const
    {
        if (value.isString())
            return deanonymizeText(value.toString());
        if (value.isArray())
        {
            QJsonArray arr;
            for (const auto& v : value.toArray())
                arr.push_back(deanonymizeJson(v));
            return arr;
        }
        if (value.isObject())
        {
            QJsonObject out;
            const QJsonObject obj = value.toObject();
            for (auto it = obj.begin(); it != obj.end(); ++it)
                out.insert(it.key(), deanonymizeJson(it.value()));
            return out;
        }
        return value;
    }
} // namespace MxXiaoMai
