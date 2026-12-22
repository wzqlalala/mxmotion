#pragma once
#pragma execution_character_set("utf-8")

#include "MxPluginSdk/MxWorkbenchPluginSdk.h"

namespace MxVehiclePlugin
{
    class VehiclePanelController;

    // 车辆动力学专用模块功能区与文件导入导出菜单装配器
    class VehicleRibbonModule final
    {
    public:
        VehicleRibbonModule(MxPluginSdk::IMxPluginHost* host,
                            VehiclePanelController* panels);
        ~VehicleRibbonModule() = default;

        void buildRibbonAndMenus();

    private:
        MxPluginSdk::IMxPluginHost* m_host = nullptr;
        VehiclePanelController* m_panels = nullptr;
    };
} // namespace MxVehiclePlugin
