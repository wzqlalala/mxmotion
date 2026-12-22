#pragma once
#pragma execution_character_set("utf-8")

#include "MxPluginSdk/MxWorkbenchPluginSdk.h"

namespace MxDrivetrainPlugin
{
    class DrivetrainPanelController;

    // 传动专用模块功能区与文件导入导出菜单装配器
    class DrivetrainRibbonModule final
    {
    public:
        DrivetrainRibbonModule(MxPluginSdk::IMxPluginHost* host,
                               DrivetrainPanelController* panels);
        ~DrivetrainRibbonModule() = default;

        void buildRibbonAndMenus();

    private:
        MxPluginSdk::IMxPluginHost* m_host = nullptr;
        DrivetrainPanelController* m_panels = nullptr;
    };
} // namespace MxDrivetrainPlugin
