#include "Menu/VehicleRibbonModule.h"
#include "UI/VehiclePanels.h"

namespace MxVehiclePlugin
{
    VehicleRibbonModule::VehicleRibbonModule(MxPluginSdk::IMxPluginHost* host,
                                             VehiclePanelController* panels)
        : m_host(host)
        , m_panels(panels)
    {
    }

    void VehicleRibbonModule::buildRibbonAndMenus()
    {
        if (!m_host || !m_panels)
            return;

        const QString page = QStringLiteral("车辆");
        m_host->ensureRibbonPage(page, false, QStringLiteral("机器人"));

        // 分组 1：悬架与转向
        const QString grpChassis = QStringLiteral("悬架与转向");
        m_host->addRibbonCommand({
            page, grpChassis, QStringLiteral("veh.suspension"),
            QStringLiteral("悬架子系统"),
            QStringLiteral("Motion/suspension.png"),
            QStringLiteral("定义双叉臂、麦弗逊或多连杆悬架子系统，绑定转向节、副车架与弹簧减振参数"),
            0, 0, true, false,
            [this] { m_panels->openNewEntityPanel(VehicleEntityKind::Suspension, QStringLiteral("DoubleWishbone")); }
        });
        m_host->addRibbonCommand({
            page, grpChassis, QStringLiteral("veh.steering"),
            QStringLiteral("转向系统"),
            QStringLiteral("Motion/coupling_gearRack.svg"),
            QStringLiteral("定义齿轮齿条转向机构、转向横拉杆连接与前束定位参数"),
            0, 1, true, false,
            [this] { m_panels->openNewEntityPanel(VehicleEntityKind::Suspension, QStringLiteral("RackPinionSteering")); }
        });
        m_host->addRibbonCommand({
            page, grpChassis, QStringLiteral("veh.knc_rig"),
            QStringLiteral("悬架台架试验"),
            QStringLiteral("Motion/solve_kinematic.svg"),
            QStringLiteral("配置悬架同向与反向轮跳运动学与弹性运动学准静态台架试验工况"),
            0, 2, true, false,
            [this] { m_panels->openNewEntityPanel(VehicleEntityKind::ManeuverCase, QStringLiteral("KnCTestRig")); }
        });

        // 分组 2：轮胎与路面
        const QString grpTireRoad = QStringLiteral("轮胎与路面");
        m_panels->attachEntityList(m_host->addRibbonCommand({
            page, grpTireRoad, QStringLiteral("veh.tire_model"),
            QStringLiteral("轮胎模型"),
            QStringLiteral("Motion/tyre.png"),
            QStringLiteral("定义简化或联合滑移轮胎，选择轮毂、轮心、轴线和道面"),
            0, 0, true, false,
            [this] { m_panels->openNewEntityPanel(VehicleEntityKind::TireModel, QStringLiteral("Linear")); }
        }),VehicleEntityKind::TireModel,QStringLiteral("Linear"));
        m_panels->attachEntityList(m_host->addRibbonCommand({
            page, grpTireRoad, QStringLiteral("veh.road_profile"),
            QStringLiteral("道面模型"),
            QStringLiteral("Motion/pavement.png"),
            QStringLiteral("设置平面、斜面、正弦起伏、减速带、纵向不平度或三维高程网格"),
            0, 1, true, false,
            [this] { m_panels->openNewEntityPanel(VehicleEntityKind::RoadProfile, QStringLiteral("Plane")); }
        }),VehicleEntityKind::RoadProfile,QStringLiteral("Plane"));

        m_host->addRibbonCommand({
            page,grpTireRoad,QStringLiteral("veh.tire_test"),QStringLiteral("单轮试验台"),
            QStringLiteral("Motion/solve_kinematic.svg"),
            QStringLiteral("执行压缩、转向、侧偏、扭转或滑移试验，叠加参考曲线并标定参数"),
            0,2,true,false,[this] {m_panels->openTireTest();}
        });

        // 分组 3：整车工况分析
        const QString grpManeuver = QStringLiteral("整车工况分析");
        m_host->addRibbonCommand({
            page, grpManeuver, QStringLiteral("veh.maneuver_case"),
            QStringLiteral("操稳与平顺工况"),
            QStringLiteral("Motion/solve.png"),
            QStringLiteral("配置整车角阶跃、双移线、随机路面平顺性或直线紧急制动仿真工况"),
            0, 0, true, false,
            [this] { m_panels->openNewEntityPanel(VehicleEntityKind::ManeuverCase, QStringLiteral("DoubleLaneChange")); }
        });
        m_host->addRibbonCommand({
            page, grpManeuver, QStringLiteral("veh.driver_closed_loop"),
            QStringLiteral("驾驶员闭环控制"),
            QStringLiteral("Motion/controller.png"),
            QStringLiteral("预瞄轨迹跟踪与车速闭环驾驶员控制器，待车辆团队后续迭代启用"),
            0, 1, true, true,
            {}
        });

        // 文件 -> 导入 / 导出 菜单扩展项
        m_host->addFileImportAction(
            QStringLiteral("轮胎参数与道面数据…"),
            QStringLiteral("Motion/tyre.png"),
            [this] { m_panels->promptImportTireOrRoadFile(1); });
        m_host->addFileExportAction(
            QStringLiteral("车辆子系统参数模板..."),
            QStringLiteral("Motion/suspension.png"),
            [this] { m_panels->promptExportVehicleTemplateJson(1); });
    }
} // namespace MxVehiclePlugin
