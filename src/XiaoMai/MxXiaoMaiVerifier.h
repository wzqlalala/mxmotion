#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxXiaoMai
{
    struct AuditIssue
    {
        QString code;          // e.g. GATE_A_ZERO_MASS / GATE_B_FLOATING_BODY / GATE_C_MARKER_MISALIGNED / GATE_D_INITIAL_PENETRATION
        QString gate;          // "physics" | "dof_topology" | "marker_alignment" | "contact_and_motion"
        QString severity;      // "error" | "warn"
        QString title;
        QString message;
        QString measuredValue;
        QString threshold;
        QString suggestedFix;
        QJsonArray entities;   // [{ "collection": "bodies", "id": 1 }, ...]
        QJsonObject autoFix;   // { "type": "...", ... }

        QJsonObject toJson() const;
    };

    struct AuditReport
    {
        bool passed = true;
        bool icConverged = true;
        int errorCount = 0;
        int warningCount = 0;
        QJsonObject dofSummary;
        QVector<AuditIssue> issues;
        QStringList icLog;

        QJsonObject toJson() const;
    };

    struct DiagnosticRepairOption
    {
        QString id;
        QString label;
        QJsonObject autoFix;

        QJsonObject toJson() const;
    };

    struct SolverDiagnosticReport
    {
        QString rootCauseId;
        QString summary;
        QStringList evidence;
        QVector<DiagnosticRepairOption> repairOptions;

        QJsonObject toJson() const;
    };

    // =========================================================================
    // MxXiaoMaiVerifier — MBD 确定性四道体检门禁 (Gate A~D) + 求解不收敛故障诊断树
    // =========================================================================
    class MxXiaoMaiVerifier final
    {
    public:
        static AuditReport runGateAudit(MxUi::MxMainWindow* mainWin,
                                        int scenarioId = -1,
                                        const QStringList& enabledGates = {});

        static SolverDiagnosticReport diagnoseSolverFailure(MxUi::MxMainWindow* mainWin,
                                                            const QString& solverErrorText,
                                                            int scenarioId = -1);

        static bool applyAuditFix(MxUi::MxMainWindow* mainWin,
                                  const QJsonObject& fix,
                                  QString* outScriptSnippet = nullptr,
                                  QString* outSummary = nullptr,
                                  QString* outError = nullptr);
    };
} // namespace MxXiaoMai
