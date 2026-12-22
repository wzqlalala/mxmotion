#include "Data/VehicleModelStore.h"
#include "Physics/TireDynamics.h"
#include "Menu/VehicleRibbonModule.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"
#include "MxPluginSdk/MxModelSurfaceSdk.h"
#include "Tree/VehicleTreeContributor.h"
#include "UI/VehiclePanels.h"

#include <memory>
#include <cmath>

namespace MxVehiclePlugin
{
    static QVector<MxPluginSdk::ModelSurface> modelSurfaces(const QVector<VehicleEntity>& entities)
    {
        QVector<MxPluginSdk::ModelSurface> surfaces;
        for (const auto& e : entities) {
            if (!e.visible || !e.hasViewportSymbol()) continue;
            MxPluginSdk::ModelSurface s;
            s.entityId = e.id;
            if (e.kind == VehicleEntityKind::RoadProfile) {
                RoadSurface grid;
                QString error;
                if (!sampleRoad(e, true, grid, error)) continue;
                s.columns = grid.columns;
                s.points.reserve(grid.nodes.size());
                for (const auto& node : grid.nodes)
                    s.points.append(QVector3D(float(node.point[0]), float(node.point[1]), float(node.point[2])));
            } else {
                const float radius = float(e.params.value("unloadedRadiusMm").toDouble(325.));
                const auto axis = e.axisDir.normalized();
                if (!std::isfinite(radius) || radius <= 0 || axis.isNull()) continue;
                s.bodyId = e.primaryBodyId;
                const auto x = QVector3D::crossProduct(axis, std::abs(axis.z()) < .8f
                    ? QVector3D(0,0,1) : QVector3D(1,0,0)).normalized();
                const auto y = QVector3D::crossProduct(axis, x);
                const auto center = e.hardpointOrigin;
                constexpr int segments = 112;
                auto previous = center + radius * x;
                for (int i = 1; i <= segments; ++i) {
                    const float angle = float(i * 6.283185307179586 / segments);
                    const auto next = center + radius * (x * std::cos(angle) + y * std::sin(angle));
                    s.points << previous << next;
                    previous = next;
                }
                s.points << center - .4f * radius * axis << center + .4f * radius * axis;
            }
            surfaces.append(std::move(s));
        }
        return surfaces;
    }

    class VehicleWorkbenchPlugin final
    {
    public:
        bool initialize(MxPluginSdk::IMxPluginHost* host)
        {
            if (!host)
                return false;

            MxPluginSdk::PluginDescriptor desc;
            desc.pluginId    = QStringLiteral("MxExt.Vehicle");
            desc.displayName = QStringLiteral("车辆动力学专用模块");
            desc.version     = QStringLiteral("1.1.0");
            desc.vendor      = QStringLiteral("湖南迈曦软件有限责任公司");
            desc.description = QStringLiteral("面向悬架与转向子系统、轮胎六分力本构、三维路面不平度激励与整车操稳平顺工况的专业扩展插件。");
            if (!host->registerBodyLoadProvider(&m_loads)) return false;
            host->registerPluginMetadata(desc);

            m_store  = std::make_unique<VehicleModelStore>();
            if (auto* view = dynamic_cast<MxPluginSdk::IMxModelSurfaceHost*>(host)) {
                m_store->refreshDisplay = [this, view](int modelId) {
                    view->replaceModelSurfaces(m_store->participantId(), modelSurfaces(m_store->entities(modelId)));
                };
            }
            m_panels = std::make_unique<VehiclePanelController>(host, m_store.get());
            m_tree   = std::make_unique<VehicleTreeContributor>(host, m_store.get(), m_panels.get());
            m_ribbon = std::make_unique<VehicleRibbonModule>(host, m_panels.get());

            host->registerModelPersistence(m_store.get());
            host->registerTreeContributor(m_tree.get());
            host->registerPanelUneditCallback([this](bool /*clearPicked*/) {
                if (m_panels)
                    m_panels->clearActiveEditingState();
            });
            host->registerRibbonBuilder(
                QStringLiteral("MxExt.Vehicle.Ribbon"),
                [this] {
                    if (m_ribbon)
                        m_ribbon->buildRibbonAndMenus();
                });
            return true;
        }

    private:
        TireLoadProvider m_loads;
        std::unique_ptr<VehicleModelStore>      m_store;
        std::unique_ptr<VehiclePanelController> m_panels;
        std::unique_ptr<VehicleTreeContributor> m_tree;
        std::unique_ptr<VehicleRibbonModule>    m_ribbon;
    };
} // namespace MxVehiclePlugin

MX_DECLARE_WORKBENCH_PLUGIN(MxVehiclePlugin::VehicleWorkbenchPlugin)
