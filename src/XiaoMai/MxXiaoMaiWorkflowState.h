#pragma once

#include "XiaoMai/MxXiaoMaiToolEngine.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace MxXiaoMai
{
    enum class ToolRiskLevel : uint8_t
    {
        L0_ReadOnly        = 0, // 只读感知：零拦截直通
        L1_LightWrite      = 1, // 轻量写操作：直通执行 + 自动入分层 Undo 栈 + 脚本抽屉
        L2_HighRiskConfirm = 2  // 高风险/批量/长耗时写操作：挂起弹提案卡 + 3D 视口高亮确认
    };

    enum class MbdSopStage : int
    {
        FreeChat              = -1,
        Stage1_Intake         = 0,
        Stage2_MechanismSetup = 1,
        Stage3_Audit          = 2,
        Stage4_Solve          = 3,
        Stage5_Verify         = 4,
        Stage6_Report         = 5
    };

    enum class StageStepStatus : uint8_t
    {
        Pending    = 0,
        InProgress = 1,
        Done       = 2,
        Blocked    = 3
    };

    struct SopStageInfo
    {
        MbdSopStage stage = MbdSopStage::Stage1_Intake;
        QString id;
        QString label;
        StageStepStatus status = StageStepStatus::Pending;
    };

    // =========================================================================
    // MxXiaoMaiWorkflowState — 6 阶段 MBD SOP 状态机 + 三级风险分级 + 动态工具裁剪
    // =========================================================================
    class MxXiaoMaiWorkflowState final
    {
    public:
        MxXiaoMaiWorkflowState();

        void reset();
        void setActiveStage(MbdSopStage stage, bool markPreviousDone = true);
        void markStageStatus(MbdSopStage stage, StageStepStatus status);
        MbdSopStage activeStage() const noexcept { return m_activeStage; }
        bool isSopMode() const noexcept { return m_activeStage != MbdSopStage::FreeChat; }
        const QVector<SopStageInfo>& stages() const { return m_stages; }
        QString activeStageId() const;

        void expandDomain(const QString& domainName);
        void clearExpandedDomains() { m_expandedDomains.clear(); }
        const QSet<QString>& expandedDomains() const { return m_expandedDomains; }

        // 三级风险分级判断（L0 / L1 / L2）
        static ToolRiskLevel classifyToolRisk(const QString& toolName, const QJsonObject& args = QJsonObject());
        static QString riskLevelLabel(ToolRiskLevel level);

        // 根据当前 SOP 阶段、用户输入意图与激活领域动态裁剪工具集（通常每轮仅 6~10 个工具，大幅提升内网 32B/70B 模型准确率）
        QJsonArray selectToolSchemasForTurn(const QVector<ToolCatalogEntry>& catalog,
                                            const QString& userPrompt,
                                            int activeDomainTabIndex,
                                            bool enableDynamicPruning = true,
                                            QStringList* outSelectedNames = nullptr) const;

        // 根据已执行成功的工具名自动推进 SOP 进度条
        void advanceStageFromToolExecution(const QString& toolName, bool ok, bool auditPassed = true);

    private:
        QSet<QString> allowedToolsForSopStage(MbdSopStage stage) const;
        QSet<QString> inferIntentDomains(const QString& userPrompt, int activeDomainTabIndex) const;

        MbdSopStage m_activeStage = MbdSopStage::FreeChat;
        QVector<SopStageInfo> m_stages;
        QSet<QString> m_expandedDomains;
    };
} // namespace MxXiaoMai
