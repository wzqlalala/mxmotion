#pragma once
#pragma execution_character_set("utf-8")

#include "Data/DrivetrainModelStore.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"

#include <functional>

namespace MxDrivetrainPlugin
{
    class DrivetrainPanelController;

    class DrivetrainTreeContributor final : public MxPluginSdk::IMxPluginTreeContributor
    {
    public:
        DrivetrainTreeContributor(MxPluginSdk::IMxPluginHost* host,
                                  DrivetrainModelStore* store,
                                  DrivetrainPanelController* panels);
        ~DrivetrainTreeContributor() override = default;

        QString contributorId() const override { return QStringLiteral("MxExt.Drivetrain.Tree"); }
        int treeTypeMin() const override { return MxPluginSdk::kDrivetrainTreeTypeMin; }
        int treeTypeMax() const override { return MxPluginSdk::kDrivetrainTreeTypeMax; }
        QString associatedRibbonPage() const override { return QStringLiteral("传动"); }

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
        DrivetrainModelStore* m_store = nullptr;
        DrivetrainPanelController* m_panels = nullptr;
    };
} // namespace MxDrivetrainPlugin
