#include "XiaoMai/MxXiaoMaiWorkflowState.h"

#include <QSet>

namespace MxXiaoMai
{
    MxXiaoMaiWorkflowState::MxXiaoMaiWorkflowState()
    {
        reset();
    }

    void MxXiaoMaiWorkflowState::reset()
    {
        m_activeStage = MbdSopStage::FreeChat;
        m_expandedDomains.clear();
        m_stages = {
            {MbdSopStage::Stage1_Intake,         QStringLiteral("stage_1_intake"),          QStringLiteral("1.模型感知"), StageStepStatus::Pending},
            {MbdSopStage::Stage2_MechanismSetup, QStringLiteral("stage_2_mechanism_setup"), QStringLiteral("2.机构工况"), StageStepStatus::Pending},
            {MbdSopStage::Stage3_Audit,          QStringLiteral("stage_3_audit"),           QStringLiteral("3.体检门禁"), StageStepStatus::Pending},
            {MbdSopStage::Stage4_Solve,          QStringLiteral("stage_4_solve"),           QStringLiteral("4.求解看护"), StageStepStatus::Pending},
            {MbdSopStage::Stage5_Verify,         QStringLiteral("stage_5_verify"),          QStringLiteral("5.指标校核"), StageStepStatus::Pending},
            {MbdSopStage::Stage6_Report,         QStringLiteral("stage_6_report"),          QStringLiteral("6.报告导出"), StageStepStatus::Pending},
        };
    }

    void MxXiaoMaiWorkflowState::setActiveStage(MbdSopStage stage, bool markPreviousDone)
    {
        if (markPreviousDone && m_activeStage != MbdSopStage::FreeChat)
        {
            const int prevIdx = static_cast<int>(m_activeStage);
            if (prevIdx >= 0 && prevIdx < m_stages.size() &&
                m_stages[prevIdx].status == StageStepStatus::InProgress)
            {
                m_stages[prevIdx].status = StageStepStatus::Done;
            }
        }
        m_activeStage = stage;
        if (stage != MbdSopStage::FreeChat)
        {
            const int idx = static_cast<int>(stage);
            if (idx >= 0 && idx < m_stages.size())
                m_stages[idx].status = StageStepStatus::InProgress;
        }
    }

    void MxXiaoMaiWorkflowState::markStageStatus(MbdSopStage stage, StageStepStatus status)
    {
        const int idx = static_cast<int>(stage);
        if (idx >= 0 && idx < m_stages.size())
            m_stages[idx].status = status;
    }

    QString MxXiaoMaiWorkflowState::activeStageId() const
    {
        const int idx = static_cast<int>(m_activeStage);
        if (idx >= 0 && idx < m_stages.size())
            return m_stages[idx].id;
        return QStringLiteral("free_chat");
    }

    void MxXiaoMaiWorkflowState::expandDomain(const QString& domainName)
    {
        const QString d = domainName.trimmed();
        if (!d.isEmpty())
            m_expandedDomains.insert(d);
    }

    ToolRiskLevel MxXiaoMaiWorkflowState::classifyToolRisk(const QString& toolName, const QJsonObject& args)
    {
        // L0: 只读查询、语义感知、体检、诊断、视口预览、振动频响与后处理只读分析、工具扩容
        static const QSet<QString> kL0Tools = {
            QStringLiteral("geo_get_workspace_summary"),
            QStringLiteral("geo_list_parts"),
            QStringLiteral("geo_query_semantic_features"),
            QStringLiteral("motion_get_model_info"),
            QStringLiteral("motion_list_entities"),
            QStringLiteral("motion_get_param"),
            QStringLiteral("motion_run_audit_gates"),
            QStringLiteral("motion_diagnose_solver_failure"),
            QStringLiteral("motion_linearization_and_frf"),
            QStringLiteral("motion_dynamic_clearance_scan"),
            QStringLiteral("motion_strain_gauge_and_fft"),
            QStringLiteral("motion_animation_and_media"),
            QStringLiteral("ui_preview_proposal_highlight"),
            QStringLiteral("request_domain_tools")
        };
        if (kL0Tools.contains(toolName))
            return ToolRiskLevel::L0_ReadOnly;

        if (toolName == QLatin1String("geo_edit_or_delete_part"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("ListTopology"), Qt::CaseInsensitive) == 0 ||
                act.compare(QLatin1String("Isolate"), Qt::CaseInsensitive) == 0 ||
                act.compare(QLatin1String("ShowAll"), Qt::CaseInsensitive) == 0)
                return ToolRiskLevel::L0_ReadOnly;
            if (act.compare(QLatin1String("DeletePart"), Qt::CaseInsensitive) == 0 ||
                act.compare(QLatin1String("SplitBody"), Qt::CaseInsensitive) == 0)
                return ToolRiskLevel::L2_HighRiskConfirm;
            return ToolRiskLevel::L1_LightWrite;
        }
        if (toolName == QLatin1String("geo_create_datum") ||
            toolName == QLatin1String("geo_assembly_mate") ||
            toolName == QLatin1String("geo_feature_timeline") ||
            toolName == QLatin1String("motion_mechanism_templates"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.startsWith(QLatin1String("List"), Qt::CaseInsensitive))
                return ToolRiskLevel::L0_ReadOnly;
            if (toolName == QLatin1String("motion_mechanism_templates") &&
                act.compare(QLatin1String("BuildTemplate"), Qt::CaseInsensitive) == 0)
                return ToolRiskLevel::L2_HighRiskConfirm;
            return ToolRiskLevel::L1_LightWrite;
        }
        if (toolName == QLatin1String("sketch_edit_and_constrain"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("ListSketches"), Qt::CaseInsensitive) == 0)
                return ToolRiskLevel::L0_ReadOnly;
            if (act.compare(QLatin1String("DeleteSketch"), Qt::CaseInsensitive) == 0)
                return ToolRiskLevel::L2_HighRiskConfirm;
            return ToolRiskLevel::L1_LightWrite;
        }
        if (toolName == QLatin1String("motion_flex_and_fea_io") ||
            toolName == QLatin1String("motion_archive_and_cosim_io"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.startsWith(QLatin1String("Import"), Qt::CaseInsensitive))
                return ToolRiskLevel::L2_HighRiskConfirm;
            return ToolRiskLevel::L0_ReadOnly;
        }
        if (toolName == QLatin1String("motion_batch_scenarios"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            return (act.compare(QLatin1String("RunBatchSolve"), Qt::CaseInsensitive) == 0)
                ? ToolRiskLevel::L2_HighRiskConfirm
                : ToolRiskLevel::L0_ReadOnly;
        }
        if (toolName == QLatin1String("motion_entity_lifecycle"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("GetHydraulicFluid"), Qt::CaseInsensitive) == 0)
                return ToolRiskLevel::L0_ReadOnly;
            if (act.compare(QLatin1String("BatchContacts"), Qt::CaseInsensitive) == 0)
                return ToolRiskLevel::L2_HighRiskConfirm;
            return ToolRiskLevel::L1_LightWrite;
        }

        if (toolName == QLatin1String("geo_measure_or_io"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("ImportCad"), Qt::CaseInsensitive) == 0)
                return ToolRiskLevel::L2_HighRiskConfirm;
            return ToolRiskLevel::L0_ReadOnly;
        }
        if (toolName == QLatin1String("motion_diagnose_and_clone"))
        {
            const QString act = args.value(QStringLiteral("action")).toString(QStringLiteral("Diagnose"));
            return (act.compare(QLatin1String("CloneScenario"), Qt::CaseInsensitive) == 0)
                ? ToolRiskLevel::L1_LightWrite
                : ToolRiskLevel::L0_ReadOnly;
        }
        if (toolName == QLatin1String("motion_query_channels_and_sweep"))
        {
            const QString act = args.value(QStringLiteral("action")).toString(QStringLiteral("ListChannels"));
            return (act.compare(QLatin1String("ParameterSweep"), Qt::CaseInsensitive) == 0)
                ? ToolRiskLevel::L2_HighRiskConfirm
                : ToolRiskLevel::L0_ReadOnly;
        }
        if (toolName == QLatin1String("motion_view_and_export"))
            return ToolRiskLevel::L0_ReadOnly;

        // L2: 高风险/批量/长耗时/破坏性写操作
        static const QSet<QString> kL2Tools = {
            QStringLiteral("motion_auto_build_from_cad"),
            QStringLiteral("motion_add_entity"),
            QStringLiteral("motion_delete_entity"),
            QStringLiteral("motion_convert_rigid_to_flex"),
            QStringLiteral("motion_apply_audit_fix"),
            QStringLiteral("motion_solve"),
            QStringLiteral("motion_doe_and_optimize"),
            QStringLiteral("geo_boolean_operation"),
            QStringLiteral("geo_sync_direct_modeling"),
            QStringLiteral("mesh_generate"),
            QStringLiteral("mesh_refine_and_quality"),
            QStringLiteral("workspace_reset_or_showcase")
        };
        if (kL2Tools.contains(toolName))
            return ToolRiskLevel::L2_HighRiskConfirm;

        // L1: 轻量非破坏写操作（基本体、外观位姿、草图、单字段修改等）
        return ToolRiskLevel::L1_LightWrite;
    }

    QString MxXiaoMaiWorkflowState::riskLevelLabel(ToolRiskLevel level)
    {
        switch (level)
        {
        case ToolRiskLevel::L0_ReadOnly:        return QStringLiteral("L0 只读");
        case ToolRiskLevel::L1_LightWrite:      return QStringLiteral("L1 轻量写");
        case ToolRiskLevel::L2_HighRiskConfirm: return QStringLiteral("L2 高风险需确认");
        }
        return QStringLiteral("L1");
    }

    QSet<QString> MxXiaoMaiWorkflowState::allowedToolsForSopStage(MbdSopStage stage) const
    {
        QSet<QString> base = {
            QStringLiteral("request_domain_tools")
        };
        switch (stage)
        {
        case MbdSopStage::Stage1_Intake:
            base.unite({
                QStringLiteral("geo_get_workspace_summary"),
                QStringLiteral("geo_list_parts"),
                QStringLiteral("motion_get_model_info"),
                QStringLiteral("motion_list_entities"),
                QStringLiteral("geo_query_semantic_features"),
                QStringLiteral("workspace_reset_or_showcase")
            });
            break;
        case MbdSopStage::Stage2_MechanismSetup:
            base.unite({
                QStringLiteral("geo_query_semantic_features"),
                QStringLiteral("ui_preview_proposal_highlight"),
                QStringLiteral("motion_auto_build_from_cad"),
                QStringLiteral("motion_add_entity"),
                QStringLiteral("motion_set_param"),
                QStringLiteral("motion_delete_entity"),
                QStringLiteral("motion_convert_rigid_to_flex"),
                QStringLiteral("motion_list_entities")
            });
            break;
        case MbdSopStage::Stage3_Audit:
            base.unite({
                QStringLiteral("motion_run_audit_gates"),
                QStringLiteral("motion_diagnose_and_clone"),
                QStringLiteral("motion_apply_audit_fix"),
                QStringLiteral("ui_preview_proposal_highlight"),
                QStringLiteral("motion_set_param"),
                QStringLiteral("motion_get_param")
            });
            break;
        case MbdSopStage::Stage4_Solve:
            base.unite({
                QStringLiteral("motion_run_audit_gates"),
                QStringLiteral("motion_solve"),
                QStringLiteral("motion_diagnose_solver_failure"),
                QStringLiteral("motion_apply_audit_fix"),
                QStringLiteral("motion_set_param"),
                QStringLiteral("motion_diagnose_and_clone")
            });
            break;
        case MbdSopStage::Stage5_Verify:
            base.unite({
                QStringLiteral("motion_query_channels_and_sweep"),
                QStringLiteral("motion_linearization_and_frf"),
                QStringLiteral("motion_dynamic_clearance_scan"),
                QStringLiteral("motion_strain_gauge_and_fft"),
                QStringLiteral("motion_animation_and_media"),
                QStringLiteral("motion_doe_and_optimize"),
                QStringLiteral("motion_view_and_export"),
                QStringLiteral("motion_get_model_info")
            });
            break;
        case MbdSopStage::Stage6_Report:
            base.unite({
                QStringLiteral("motion_get_model_info"),
                QStringLiteral("motion_query_channels_and_sweep"),
                QStringLiteral("motion_flex_and_fea_io"),
                QStringLiteral("motion_archive_and_cosim_io"),
                QStringLiteral("motion_animation_and_media"),
                QStringLiteral("motion_view_and_export")
            });
            break;
        default:
            break;
        }
        return base;
    }

    QSet<QString> MxXiaoMaiWorkflowState::inferIntentDomains(const QString& userPrompt, int activeDomainTabIndex) const
    {
        QSet<QString> domains;
        const QString p = userPrompt.toLower();

        if (p.contains(QStringLiteral("长方体")) || p.contains(QStringLiteral("圆柱")) || p.contains(QStringLiteral("布尔")) ||
            p.contains(QStringLiteral("圆角")) || p.contains(QStringLiteral("倒角")) || p.contains(QStringLiteral("抽壳")) ||
            p.contains(QStringLiteral("打孔")) || p.contains(QStringLiteral("阵列")) || p.contains(QStringLiteral("镜像")) ||
            p.contains(QStringLiteral("干涉")) || p.contains(QStringLiteral("step")) || p.contains(QStringLiteral("几何")) ||
            p.contains(QStringLiteral("放样")) || p.contains(QStringLiteral("曲面")) || p.contains(QStringLiteral("螺纹")) ||
            p.contains(QStringLiteral("加强筋")) || p.contains(QStringLiteral("拔模")) || p.contains(QStringLiteral("同步建模")) ||
            p.contains(QStringLiteral("装配配合")) || p.contains(QStringLiteral("基准")) || p.contains(QStringLiteral("拆分")))
        {
            domains.insert(QStringLiteral("几何造型"));
        }
        if (p.contains(QStringLiteral("草图")) || p.contains(QStringLiteral("拉伸")) || p.contains(QStringLiteral("旋转成体")) ||
            p.contains(QStringLiteral("管路")) || p.contains(QStringLiteral("扫掠")) || p.contains(QStringLiteral("法兰")) ||
            p.contains(QStringLiteral("约束")) || p.contains(QStringLiteral("清空")) || p.contains(QStringLiteral("标杆")))
        {
            domains.insert(QStringLiteral("参数草图"));
        }
        if (p.contains(QStringLiteral("网格")) || p.contains(QStringLiteral("四面体")) || p.contains(QStringLiteral("rbe")) ||
            p.contains(QStringLiteral("tet")) || p.contains(QStringLiteral("inp")) || p.contains(QStringLiteral("加密")) ||
            p.contains(QStringLiteral("光顺")))
        {
            domains.insert(QStringLiteral("有限元网格"));
        }
        if (p.contains(QStringLiteral("运动")) || p.contains(QStringLiteral("机构")) || p.contains(QStringLiteral("驱动")) ||
            p.contains(QStringLiteral("接触")) || p.contains(QStringLiteral("柔性体")) || p.contains(QStringLiteral("模态")) ||
            p.contains(QStringLiteral("求解")) || p.contains(QStringLiteral("体检")) || p.contains(QStringLiteral("自由度")) ||
            p.contains(QStringLiteral("诊断")) || p.contains(QStringLiteral("液压")) || p.contains(QStringLiteral("电机")) ||
            p.contains(QStringLiteral("曲线")) || p.contains(QStringLiteral("扫参")) || p.contains(QStringLiteral("报告")) ||
            p.contains(QStringLiteral("频响")) || p.contains(QStringLiteral("线性化")) || p.contains(QStringLiteral("fft")) ||
            p.contains(QStringLiteral("应变片")) || p.contains(QStringLiteral("优化")) || p.contains(QStringLiteral("doe")) ||
            p.contains(QStringLiteral("fmi")) || p.contains(QStringLiteral("mnf")) || p.contains(QStringLiteral("齿轮")) ||
            p.contains(QStringLiteral("止挡")) || p.contains(QStringLiteral("绳索")))
        {
            domains.insert(QStringLiteral("多体与机电液"));
        }

        // 若未命中显式关键词，按小迈当前激活领域页签默认路由
        if (domains.isEmpty())
        {
            if (activeDomainTabIndex == 1)      { domains.insert(QStringLiteral("几何造型")); domains.insert(QStringLiteral("参数草图")); }
            else if (activeDomainTabIndex == 2) { domains.insert(QStringLiteral("有限元网格")); }
            else                                { domains.insert(QStringLiteral("多体与机电液")); }
        }

        domains.unite(m_expandedDomains);
        return domains;
    }

    QJsonArray MxXiaoMaiWorkflowState::selectToolSchemasForTurn(const QVector<ToolCatalogEntry>& catalog,
                                                                const QString& userPrompt,
                                                                int activeDomainTabIndex,
                                                                bool enableDynamicPruning,
                                                                QStringList* outSelectedNames) const
    {
        QJsonArray out;
        if (!enableDynamicPruning)
        {
            for (const auto& e : catalog)
            {
                out.push_back(e.schema);
                if (outSelectedNames) outSelectedNames->push_back(e.name);
            }
            return out;
        }

        QSet<QString> pickedNames;
        if (m_activeStage != MbdSopStage::FreeChat)
        {
            pickedNames = allowedToolsForSopStage(m_activeStage);
            // 若会话中已通过 request_domain_tools 扩容某领域，一并放行
            for (const auto& e : catalog)
            {
                if (m_expandedDomains.contains(e.domain))
                    pickedNames.insert(e.name);
            }
        }
        else
        {
            // 始终保留核心只读感知工具 + 语义特征 + 扩容元工具
            pickedNames = {
                QStringLiteral("geo_get_workspace_summary"),
                QStringLiteral("motion_get_model_info"),
                QStringLiteral("geo_query_semantic_features"),
                QStringLiteral("request_domain_tools")
            };
            const QSet<QString> domains = inferIntentDomains(userPrompt, activeDomainTabIndex);
            for (const auto& e : catalog)
            {
                if (domains.contains(e.domain))
                {
                    pickedNames.insert(e.name);
                    // 控制自由对话单轮精选工具规模（除非用户显式跨多域扩容，默认控制在 <= 12 个核心工具）
                    if (m_expandedDomains.isEmpty() && domains.size() == 1 && pickedNames.size() >= 11)
                        break;
                }
            }
        }

        for (const auto& e : catalog)
        {
            if (pickedNames.contains(e.name))
            {
                out.push_back(e.schema);
                if (outSelectedNames) outSelectedNames->push_back(e.name);
            }
        }
        return out;
    }

    void MxXiaoMaiWorkflowState::advanceStageFromToolExecution(const QString& toolName, bool ok, bool auditPassed)
    {
        if (m_activeStage == MbdSopStage::FreeChat)
            return;

        if (toolName == QLatin1String("geo_get_workspace_summary") || toolName == QLatin1String("motion_get_model_info"))
        {
            if (m_activeStage == MbdSopStage::Stage1_Intake && ok)
                markStageStatus(MbdSopStage::Stage1_Intake, StageStepStatus::Done);
        }
        else if (toolName == QLatin1String("motion_auto_build_from_cad") ||
                 toolName == QLatin1String("motion_add_entity") ||
                 toolName == QLatin1String("motion_convert_rigid_to_flex"))
        {
            if (ok) setActiveStage(MbdSopStage::Stage2_MechanismSetup, true);
        }
        else if (toolName == QLatin1String("motion_run_audit_gates"))
        {
            setActiveStage(MbdSopStage::Stage3_Audit, true);
            markStageStatus(MbdSopStage::Stage3_Audit, auditPassed ? StageStepStatus::Done : StageStepStatus::Blocked);
        }
        else if (toolName == QLatin1String("motion_solve"))
        {
            setActiveStage(MbdSopStage::Stage4_Solve, true);
            markStageStatus(MbdSopStage::Stage4_Solve, ok ? StageStepStatus::Done : StageStepStatus::Blocked);
        }
        else if (toolName == QLatin1String("motion_query_channels_and_sweep"))
        {
            if (ok)
            {
                setActiveStage(MbdSopStage::Stage5_Verify, true);
                markStageStatus(MbdSopStage::Stage5_Verify, StageStepStatus::Done);
            }
        }
        else if (toolName == QLatin1String("motion_view_and_export"))
        {
            if (ok && m_activeStage >= MbdSopStage::Stage5_Verify)
            {
                setActiveStage(MbdSopStage::Stage6_Report, true);
                markStageStatus(MbdSopStage::Stage6_Report, StageStepStatus::Done);
            }
        }
    }
} // namespace MxXiaoMai
