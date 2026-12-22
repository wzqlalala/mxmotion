#include "Menu/DrivetrainRibbonModule.h"
#include "UI/DrivetrainPanels.h"

namespace MxDrivetrainPlugin
{
    DrivetrainRibbonModule::DrivetrainRibbonModule(MxPluginSdk::IMxPluginHost* host,
                                                   DrivetrainPanelController* panels)
        : m_host(host)
        , m_panels(panels)
    {
    }

    void DrivetrainRibbonModule::buildRibbonAndMenus()
    {
        if (!m_host || !m_panels)
            return;

        const QString page = QStringLiteral("传动");
        m_host->ensureRibbonPage(page, false, QStringLiteral("振动耐久"));

        // 分组 1：齿轮与轮系
        const QString grpGear = QStringLiteral("齿轮与轮系");
        m_host->addRibbonCommand({
            page, grpGear, QStringLiteral("dt.gear_pair"),
            QStringLiteral("齿轮传动副"),
            QStringLiteral("Motion/coupling_gear.svg"),
            QStringLiteral("定义平行轴外啮合或斜齿轮传动副，配置模数齿数、时变啮合刚度与齿侧间隙"),
            0, 0, true, false,
            [this] { m_panels->openNewEntityPanel(DrivetrainEntityKind::GearSet, QStringLiteral("ParallelExternal")); }
        });
        m_host->addRibbonCommand({
            page, grpGear, QStringLiteral("dt.gear_rack"),
            QStringLiteral("齿轮齿条副"),
            QStringLiteral("Motion/coupling_gearRack.svg"),
            QStringLiteral("定义旋转至直线转换的齿轮齿条啮合传动单元并支持三维参数化样机装配"),
            0, 1, true, false,
            [this] { m_panels->openNewEntityPanel(DrivetrainEntityKind::GearSet, QStringLiteral("GearRack")); }
        });
        m_host->addRibbonCommand({
            page, grpGear, QStringLiteral("dt.planetary"),
            QStringLiteral("行星轮系"),
            QStringLiteral("Motion/GearPair.png"),
            QStringLiteral("定义太阳轮、行星轮组、内齿圈与行星架耦合的精密行星齿轮系子系统"),
            0, 2, true, false,
            [this] { m_panels->openNewEntityPanel(DrivetrainEntityKind::GearSet, QStringLiteral("Planetary")); }
        });

        // 分组 2：带链与轴承支承
        const QString grpBeltBearing = QStringLiteral("带链与支承");
        m_host->addRibbonCommand({
            page, grpBeltBearing, QStringLiteral("dt.timing_belt"),
            QStringLiteral("同步带传动"),
            QStringLiteral("Motion/coupling_cable.svg"),
            QStringLiteral("定义同步齿形带或多楔摩擦带柔性传动单元，配置节距、跨段刚度与初张紧力"),
            0, 0, true, false,
            [this] { m_panels->openNewEntityPanel(DrivetrainEntityKind::BeltChain, QStringLiteral("TimingBelt")); }
        });
        m_host->addRibbonCommand({
            page, grpBeltBearing, QStringLiteral("dt.roller_chain"),
            QStringLiteral("滚子链传动"),
            QStringLiteral("Motion/concurrent.png"),
            QStringLiteral("定义精密滚子链轮传动单元，配置链节节距、链轮齿数与跨段阻尼"),
            0, 1, true, false,
            [this] { m_panels->openNewEntityPanel(DrivetrainEntityKind::BeltChain, QStringLiteral("RollerChain")); }
        });
        m_host->addRibbonCommand({
            page, grpBeltBearing, QStringLiteral("dt.bearing_support"),
            QStringLiteral("滚动轴承支承"),
            QStringLiteral("Motion/axletree.png"),
            QStringLiteral("定义深沟球、角接触或圆锥滚子轴承五自由度非线性刚度与游隙支承单元"),
            0, 2, true, false,
            [this] { m_panels->openNewEntityPanel(DrivetrainEntityKind::Bearing, QStringLiteral("DeepGrooveBall")); }
        });

        // 分组 3：传动特性分析（含一个就绪向导与一个供传动团队继续扩展的规划按钮示例）
        const QString grpAnalysis = QStringLiteral("传动特性分析");
        m_host->addRibbonCommand({
            page, grpAnalysis, QStringLiteral("dt.transmission_error"),
            QStringLiteral("传递误差分析"),
            QStringLiteral("Motion/post_fft_spectrum.svg"),
            QStringLiteral("打开齿轮系统传递误差与啮合阶次频率预评估面板"),
            0, 0, true, false,
            [this] { m_panels->openTransmissionErrorAnalysisPanel(1); }
        });
        m_host->addRibbonCommand({
            page, grpAnalysis, QStringLiteral("dt.efficiency_map"),
            QStringLiteral("传动效率谱"),
            QStringLiteral("Motion/solve_frf.svg"),
            QStringLiteral("多工况齿轮啮合摩擦损耗与机械传动效率云图分析，待后续迭代启用"),
            0, 1, true, true,
            {}
        });

        // 文件 -> 导入 / 导出 菜单扩展项
        m_host->addFileImportAction(
            QStringLiteral("传动子系统参数模板..."),
            QStringLiteral("Motion/coupling_gear.svg"),
            [this] { m_panels->promptImportDrivetrainTemplateJson(1); });
        m_host->addFileExportAction(
            QStringLiteral("传动子系统参数模板..."),
            QStringLiteral("Motion/coupling_gear.svg"),
            [this] { m_panels->promptExportDrivetrainTemplateJson(1); });
    }
} // namespace MxDrivetrainPlugin
