#include "Data/DrivetrainModelStore.h"
#include "Menu/DrivetrainRibbonModule.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"
#include "Tree/DrivetrainTreeContributor.h"
#include "UI/DrivetrainPanels.h"

#include <memory>

namespace MxDrivetrainPlugin
{
    class DrivetrainWorkbenchPlugin final
    {
    public:
        bool initialize(MxPluginSdk::IMxPluginHost* host)
        {
            if (!host)
                return false;

            MxPluginSdk::PluginDescriptor desc;
            desc.pluginId    = QStringLiteral("MxExt.Drivetrain");
            desc.displayName = QStringLiteral("传动系统专用模块");
            desc.version     = QStringLiteral("1.0.0");
            desc.vendor      = QStringLiteral("湖南迈曦软件有限责任公司");
            desc.description = QStringLiteral("面向齿轮副、行星轮系、同步带与滚子链及滚动轴承支承的专业传动多体动力学扩展插件。");
            host->registerPluginMetadata(desc);

            m_store  = std::make_unique<DrivetrainModelStore>();
            m_panels = std::make_unique<DrivetrainPanelController>(host, m_store.get());
            m_tree   = std::make_unique<DrivetrainTreeContributor>(host, m_store.get(), m_panels.get());
            m_ribbon = std::make_unique<DrivetrainRibbonModule>(host, m_panels.get());

            host->registerModelPersistence(m_store.get());
            host->registerTreeContributor(m_tree.get());
            host->registerPanelUneditCallback([this](bool /*clearPicked*/) {
                if (m_panels)
                    m_panels->clearActiveEditingState();
            });
            host->registerRibbonBuilder(
                QStringLiteral("MxExt.Drivetrain.Ribbon"),
                [this] {
                    if (m_ribbon)
                        m_ribbon->buildRibbonAndMenus();
                });
            return true;
        }

    private:
        std::unique_ptr<DrivetrainModelStore>      m_store;
        std::unique_ptr<DrivetrainPanelController> m_panels;
        std::unique_ptr<DrivetrainTreeContributor> m_tree;
        std::unique_ptr<DrivetrainRibbonModule>    m_ribbon;
    };
} // namespace MxDrivetrainPlugin

MX_DECLARE_WORKBENCH_PLUGIN(MxDrivetrainPlugin::DrivetrainWorkbenchPlugin)
