#pragma once
#pragma execution_character_set("utf-8")

#include "Data/VehicleModelStore.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"

namespace MxVehiclePlugin
{
    // =========================================================================
    // 车辆动力学专用模块 V1.3 参数面板控制器
    // 负责装配悬架与转向子系统、轮胎力学模型、三维路面谱及整车/台架工况面板
    // =========================================================================
    class VehiclePanelController final
    {
    public:
        VehiclePanelController(MxPluginSdk::IMxPluginHost* host,
                               VehicleModelStore* store);
        ~VehiclePanelController() = default;

        int activeEditingEntityId() const noexcept { return m_activeEntityId; }
        void clearActiveEditingState() noexcept { selectEntity(-1); }

        void openNewEntityPanel(VehicleEntityKind kind, const QString& subType);
        void openEditorForEntity(int modelId, int entityId);

        void openTireTest(int modelId=1);
        void attachEntityList(QToolButton* button,VehicleEntityKind kind,const QString& defaultType);
        bool canDetach(int modelId,const VehicleEntity& entity) const;
        void promptImportTireOrRoadFile(int modelId = 1);
        void promptExportVehicleTemplateJson(int modelId = 1);

    private:
        void selectEntity(int id) noexcept
        {
            m_activeEntityId = id;
            if (auto* view = dynamic_cast<MxPluginSdk::IMxModelSurfaceHost*>(m_host))
                view->selectModelSurface(m_store->participantId(), id);
        }
        void openSuspensionOrSteeringPanel(int modelId, const VehicleEntity& initial, bool isCreateNew);
        void openTireModelPanel(int modelId, const VehicleEntity& initial, bool isCreateNew);
        void openRoadProfilePanel(int modelId, const VehicleEntity& initial, bool isCreateNew);
        void openManeuverWizardPanel(int modelId, const VehicleEntity& initial, bool isCreateNew);

        bool commitEntityFromPanel(int modelId,
                                   const VehicleEntity& draft,
                                   bool isCreateNew,
                                   int& inOutTrackedId);

        MxPluginSdk::IMxPluginHost* m_host = nullptr;
        VehicleModelStore* m_store = nullptr;
        int m_activeEntityId = -1;
    };
} // namespace MxVehiclePlugin
