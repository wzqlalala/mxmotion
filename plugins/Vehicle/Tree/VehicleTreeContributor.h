#pragma once
#pragma execution_character_set("utf-8")

#include "Data/VehicleModelStore.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"

namespace MxVehiclePlugin
{
    class VehiclePanelController;

    class VehicleTreeContributor final : public MxPluginSdk::IMxPluginTreeContributor
    {
    public:
        VehicleTreeContributor(MxPluginSdk::IMxPluginHost* host,
                               VehicleModelStore* store,
                               VehiclePanelController* panels);
        ~VehicleTreeContributor() override = default;

        QString contributorId() const override { return QStringLiteral("MxExt.Vehicle.Tree"); }
        int treeTypeMin() const override { return MxPluginSdk::kVehicleTreeTypeMin; }
        int treeTypeMax() const override { return MxPluginSdk::kVehicleTreeTypeMax; }
        QString associatedRibbonPage() const override { return QStringLiteral("车辆"); }

        QVector<MxPluginSdk::PluginTreeFolderSpec> collectTreeFolders(
            int modelId,
            const QString& textFilter,
            int sortMode) const override;

        bool onNodeSingleClicked(int modelId, int treeType, int entityId) override;
        bool onNodeCheckToggled(int modelId, int treeType, int entityId, bool checked) override;
        bool buildContextMenu(int modelId, int treeType, int entityId, QMenu* menu) override;
        void extendModelRootContextMenu(int modelId, QMenu* menu) override;
        bool onKeyShortcut(int modelId, int treeType, int entityId, int qtKey) override;

        void deleteEntityWithUndo(int modelId, int entityId);
        void cloneEntityWithUndo(int modelId, int entityId);
        void promptRenameEntityWithUndo(int modelId, int entityId);

    private:
        MxPluginSdk::IMxPluginHost* m_host = nullptr;
        VehicleModelStore* m_store = nullptr;
        VehiclePanelController* m_panels = nullptr;
    };
} // namespace MxVehiclePlugin
