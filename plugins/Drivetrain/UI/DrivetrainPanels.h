#pragma once
#pragma execution_character_set("utf-8")

#include "Data/DrivetrainModelStore.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"

namespace MxDrivetrainPlugin
{
    // =========================================================================
    // 传动专用模块 V1.3 参数面板控制器
    // 负责装配齿轮与行星轮系、同步带与滚子链、滚动轴承支承及传递误差分析面板
    // =========================================================================
    class DrivetrainPanelController final
    {
    public:
        DrivetrainPanelController(MxPluginSdk::IMxPluginHost* host,
                                  DrivetrainModelStore* store);
        ~DrivetrainPanelController() = default;

        int activeEditingEntityId() const noexcept { return m_activeEntityId; }
        void clearActiveEditingState() noexcept { m_activeEntityId = -1; }

        void openNewEntityPanel(DrivetrainEntityKind kind, const QString& subType);
        void openEditorForEntity(int modelId, int entityId);
        void openTransmissionErrorAnalysisPanel(int modelId = 1);

        void promptImportDrivetrainTemplateJson(int modelId = 1);
        void promptExportDrivetrainTemplateJson(int modelId = 1);

    private:
        void openGearSubsystemPanel(int modelId, const DrivetrainEntity& initial, bool isCreateNew);
        void openBeltChainPanel(int modelId, const DrivetrainEntity& initial, bool isCreateNew);
        void openBearingSupportPanel(int modelId, const DrivetrainEntity& initial, bool isCreateNew);
        bool commitEntityFromPanel(int modelId,
                                   const DrivetrainEntity& draft,
                                   bool isCreateNew,
                                   int& inOutTrackedId);

        MxPluginSdk::IMxPluginHost* m_host = nullptr;
        DrivetrainModelStore* m_store = nullptr;
        int m_activeEntityId = -1;
    };
} // namespace MxDrivetrainPlugin
