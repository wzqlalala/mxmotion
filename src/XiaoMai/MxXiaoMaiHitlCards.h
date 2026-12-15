#pragma once

#include "XiaoMai/MxXiaoMaiVerifier.h"

#include <QJsonObject>
#include <QString>
#include <QVector>
#include <QVector3D>
#include <QWidget>

#include <functional>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxXiaoMai
{
    enum class HitlDecision : uint8_t
    {
        Pending = 0,
        Confirmed,
        ConfirmedAll,
        Repick3D,
        Rejected,
        Cancelled
    };

    struct HitlProposal
    {
        QString proposalId;
        QString title;
        QString rationale;
        QString toolName;
        QJsonObject arguments;

        // 3D 视口高亮元数据（Body I 蓝色 / Body J 绿色 / 异常红 + 可选轴线矢量）
        QVector<int> bodyIIds;
        QVector<int> bodyJIds;
        QVector<int> warningBodyIds;
        QVector<uint32_t> partNodeIds;
        bool hasAxisVector = false;
        QVector3D axisOrigin{0.0f, 0.0f, 0.0f};
        QVector3D axisDir{0.0f, 0.0f, 1.0f};
        QString axisLabel;
    };

    // =========================================================================
    // MxXiaoMaiHitlCards — 3D 视口提案高亮桥接 + 三主题自适应结构化交互卡片工厂
    // =========================================================================
    class MxXiaoMaiHitlCards final
    {
    public:
        // 从 L2 工具调用自动构建带 3D 高亮语义的提案结构
        static HitlProposal buildProposalFromToolCall(const QString& proposalId,
                                                      const QString& toolName,
                                                      const QJsonObject& args);

        // 在 bgfx 3D 视口高亮 Body I (蓝) / Body J (绿) / 警告体 (红) 及方向轴箭头
        static bool previewProposalHighlight(MxUi::MxMainWindow* mainWin,
                                             const HitlProposal& proposal,
                                             QString* outSummary = nullptr);

        static void clearProposalHighlight(MxUi::MxMainWindow* mainWin);

        // 1. L2 高风险建模/求解提案卡片（带 [3D高亮] [确认执行] [全部确认] [取消]）
        static QWidget* createProposalCardWidget(
            const HitlProposal& proposal,
            QWidget* parent,
            std::function<void()> onHighlight3D,
            std::function<void(HitlDecision)> onDecision);

        // 2. Gate A~D 确定性体检门禁卡片（带每条问题的 [定位高亮] 与 [一键修复并重检]）
        static QWidget* createAuditCardWidget(
            const AuditReport& report,
            QWidget* parent,
            std::function<void(const QJsonArray& entities)> onFocusEntities,
            std::function<void(const QJsonObject& fixPayload)> onApplyFix);

        // 3. 求解器不收敛故障诊断树卡片（带日志证据与可一键触发的修复选项）
        static QWidget* createDiagnosticCardWidget(
            const SolverDiagnosticReport& report,
            QWidget* parent,
            std::function<void(const QJsonObject& fixPayload)> onApplyRepair);
    };
} // namespace MxXiaoMai
