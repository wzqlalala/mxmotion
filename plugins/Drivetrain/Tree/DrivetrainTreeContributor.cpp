#include "Tree/DrivetrainTreeContributor.h"
#include "UI/DrivetrainPanels.h"

#include <algorithm>

namespace MxDrivetrainPlugin
{
    DrivetrainTreeContributor::DrivetrainTreeContributor(MxPluginSdk::IMxPluginHost* host,
                                                         DrivetrainModelStore* store,
                                                         DrivetrainPanelController* panels)
        : m_host(host)
        , m_store(store)
        , m_panels(panels)
    {
    }

    QVector<MxPluginSdk::PluginTreeFolderSpec> DrivetrainTreeContributor::collectTreeFolders(
        int modelId,
        const QString& textFilter,
        int sortMode) const
    {
        QVector<MxPluginSdk::PluginTreeFolderSpec> out;
        if (!m_host || !m_store)
            return out;

        const auto hostBodies = m_host->listMotionBodies();
        QVector<DrivetrainEntity> filtered;
        for (const auto& e : m_store->entities(modelId))
        {
            if (!textFilter.isEmpty() && !e.name.contains(textFilter, Qt::CaseInsensitive))
                continue;
            filtered.push_back(e);
        }

        if (sortMode == 1 || sortMode == 2)
        {
            std::sort(filtered.begin(), filtered.end(), [sortMode](const DrivetrainEntity& a, const DrivetrainEntity& b) {
                const int cmp = QString::localeAwareCompare(a.name, b.name);
                return (sortMode == 1) ? (cmp < 0) : (cmp > 0);
            });
        }

        MxPluginSdk::PluginTreeFolderSpec folder;
        folder.folderTreeType  = kTreeFolderDrivetrain;
        folder.title           = QStringLiteral("传动子系统");
        folder.iconPath        = QStringLiteral("Motion/coupling_gear.svg");
        folder.defaultExpanded = true;
        folder.hideWhenEmpty   = true;

        for (const auto& e : filtered)
        {
            MxPluginSdk::PluginTreeItemSpec item;
            item.treeType    = e.treeType();
            item.entityId    = e.id;
            item.title       = e.name;
            item.iconPath    = DrivetrainModelStore::iconPathForEntity(e);
            item.badgeText   = m_store->formatTreeBadge(e);
            item.warningText = m_store->computeValidationWarning(e, hostBodies);
            item.checkable   = true;
            item.checked     = e.enabled;
            item.tooltip     = item.warningText.isEmpty()
                ? QStringLiteral("%1 · %2").arg(e.name, item.badgeText)
                : QStringLiteral("%1 · 待完善：%2").arg(e.name, item.warningText);
            folder.items.push_back(std::move(item));
        }
        out.push_back(std::move(folder));
        return out;
    }

    bool DrivetrainTreeContributor::onNodeSingleClicked(int modelId, int treeType, int entityId)
    {
        if (!m_host || !m_store || !m_panels)
            return false;

        if (treeType == kTreeFolderDrivetrain || entityId < 0)
        {
            m_host->closeActiveInspectorPanel();
            m_host->clearViewportTransientHighlights();
            m_host->setStatusBanner(QStringLiteral("传动子系统：共 %1 个传动建模单元")
                .arg(m_store->entities(modelId).size()));
            return true;
        }

        const DrivetrainEntity* e = m_store->findEntity(modelId, entityId);
        if (!e)
            return false;

        m_panels->openEditorForEntity(modelId, e->id);
        return true;
    }

    bool DrivetrainTreeContributor::onNodeCheckToggled(int modelId, int treeType, int entityId, bool checked)
    {
        Q_UNUSED(treeType);
        if (!m_host || !m_store || entityId < 0)
            return false;
        const DrivetrainEntity* cur = m_store->findEntity(modelId, entityId);
        if (!cur)
            return false;

        const bool prevVal = cur->enabled;
        const QString nm   = cur->name;
        const int tType    = cur->treeType();
        const QString bdg  = m_store->formatTreeBadge(*cur);

        m_host->pushUndoCommand(
            QStringLiteral("%1传动单元: %2").arg(checked ? QStringLiteral("启用") : QStringLiteral("停用"), nm),
            [this, modelId, entityId, tType, nm, bdg, checked] {
                m_store->setEntityEnabled(modelId, entityId, checked);
                const auto* upd = m_store->findEntity(modelId, entityId);
                const QString warn = upd ? m_store->computeValidationWarning(*upd, m_host->listMotionBodies()) : QString();
                if (!m_host->updatePluginTreeItemInPlace(tType, entityId, nm, bdg, warn, checked ? 1 : 0))
                    m_host->requestTreeRefresh();
            },
            [this, modelId, entityId, tType, nm, bdg, prevVal] {
                m_store->setEntityEnabled(modelId, entityId, prevVal);
                const auto* upd = m_store->findEntity(modelId, entityId);
                const QString warn = upd ? m_store->computeValidationWarning(*upd, m_host->listMotionBodies()) : QString();
                if (!m_host->updatePluginTreeItemInPlace(tType, entityId, nm, bdg, warn, prevVal ? 1 : 0))
                    m_host->requestTreeRefresh();
            });
        return true;
    }

    bool DrivetrainTreeContributor::buildContextMenu(int modelId, int treeType, int entityId, QMenu* menu)
    {
        if (!m_host || !m_store || !m_panels || !menu)
            return false;

        auto addCreateActions = [&](QMenu* target) {
            target->addAction(m_host->resolveIcon(QStringLiteral("Motion/coupling_gear.svg")),
                              QStringLiteral("新建齿轮传动副..."), menu, [this] {
                m_panels->openNewEntityPanel(DrivetrainEntityKind::GearSet, QStringLiteral("ParallelExternal"));
            });
            target->addAction(m_host->resolveIcon(QStringLiteral("Motion/coupling_gearRack.svg")),
                              QStringLiteral("新建齿轮齿条副..."), menu, [this] {
                m_panels->openNewEntityPanel(DrivetrainEntityKind::GearSet, QStringLiteral("GearRack"));
            });
            target->addAction(m_host->resolveIcon(QStringLiteral("Motion/GearPair.png")),
                              QStringLiteral("新建行星轮系..."), menu, [this] {
                m_panels->openNewEntityPanel(DrivetrainEntityKind::GearSet, QStringLiteral("Planetary"));
            });
            target->addAction(m_host->resolveIcon(QStringLiteral("Motion/coupling_cable.svg")),
                              QStringLiteral("新建同步带传动..."), menu, [this] {
                m_panels->openNewEntityPanel(DrivetrainEntityKind::BeltChain, QStringLiteral("TimingBelt"));
            });
            target->addAction(m_host->resolveIcon(QStringLiteral("Motion/axletree.png")),
                              QStringLiteral("新建滚动轴承支承..."), menu, [this] {
                m_panels->openNewEntityPanel(DrivetrainEntityKind::Bearing, QStringLiteral("DeepGrooveBall"));
            });
        };

        if (treeType == kTreeFolderDrivetrain || entityId < 0)
        {
            addCreateActions(menu);
            return true;
        }

        const DrivetrainEntity* e = m_store->findEntity(modelId, entityId);
        if (!e)
            return false;

        menu->addAction(m_host->resolveIcon(QStringLiteral("mSectionWindow/bianji3x.png")),
                        QStringLiteral("编辑传动参数..."), menu, [this, modelId, entityId] {
            m_panels->openEditorForEntity(modelId, entityId);
        });
        menu->addAction(m_host->resolveIcon(QStringLiteral("homepage/xinjian.png")),
                        QStringLiteral("复制传动单元"), menu, [this, modelId, entityId] {
            cloneEntityWithUndo(modelId, entityId);
        });
        menu->addAction(m_host->resolveIcon(QStringLiteral("BrowserTree/chongminmin.png")),
                        QStringLiteral("重命名..."), menu, [this, modelId, entityId] {
            promptRenameEntityWithUndo(modelId, entityId);
        });
        menu->addSeparator();
        menu->addAction(m_host->resolveIcon(QStringLiteral("BrowserTree/shanchu.png")),
                        QStringLiteral("删除此传动单元"), menu, [this, modelId, entityId] {
            deleteEntityWithUndo(modelId, entityId);
        });
        return true;
    }

    void DrivetrainTreeContributor::extendModelRootContextMenu(int /*modelId*/, QMenu* menu)
    {
        if (!m_host || !m_panels || !menu)
            return;
        QMenu* sub = menu->addMenu(m_host->resolveIcon(QStringLiteral("Motion/coupling_gear.svg")),
                                   QStringLiteral("新建传动子系统"));
        sub->addAction(m_host->resolveIcon(QStringLiteral("Motion/coupling_gear.svg")),
                       QStringLiteral("齿轮传动副..."), menu, [this] {
            m_host->switchToRibbonPage(QStringLiteral("传动"));
            m_panels->openNewEntityPanel(DrivetrainEntityKind::GearSet, QStringLiteral("ParallelExternal"));
        });
        sub->addAction(m_host->resolveIcon(QStringLiteral("Motion/coupling_cable.svg")),
                       QStringLiteral("同步带与滚子链..."), menu, [this] {
            m_host->switchToRibbonPage(QStringLiteral("传动"));
            m_panels->openNewEntityPanel(DrivetrainEntityKind::BeltChain, QStringLiteral("TimingBelt"));
        });
        sub->addAction(m_host->resolveIcon(QStringLiteral("Motion/axletree.png")),
                       QStringLiteral("滚动轴承支承..."), menu, [this] {
            m_host->switchToRibbonPage(QStringLiteral("传动"));
            m_panels->openNewEntityPanel(DrivetrainEntityKind::Bearing, QStringLiteral("DeepGrooveBall"));
        });
    }

    bool DrivetrainTreeContributor::onKeyShortcut(int modelId, int treeType, int entityId, int qtKey)
    {
        Q_UNUSED(treeType);
        if (entityId < 0)
            return false;
        if (qtKey == Qt::Key_F2)
        {
            promptRenameEntityWithUndo(modelId, entityId);
            return true;
        }
        if (qtKey == Qt::Key_Delete)
        {
            deleteEntityWithUndo(modelId, entityId);
            return true;
        }
        return false;
    }

    void DrivetrainTreeContributor::deleteEntityWithUndo(int modelId, int entityId)
    {
        if (!m_host || !m_store)
            return;
        const DrivetrainEntity* target = m_store->findEntity(modelId, entityId);
        if (!target)
            return;
        const QString deletedName = target->name;
        const DrivetrainModelSnapshot before = m_store->captureSnapshot(modelId);
        DrivetrainModelSnapshot after = before;
        for (int i = 0; i < after.entities.size(); ++i)
        {
            if (after.entities[i].id == entityId)
            {
                after.entities.removeAt(i);
                break;
            }
        }

        if (m_panels && m_panels->activeEditingEntityId() == entityId)
            m_host->closeActiveInspectorPanel();

        m_host->pushUndoCommand(
            QStringLiteral("删除传动单元: %1").arg(deletedName),
            [this, modelId, after] {
                m_store->restoreSnapshot(modelId, after);
                m_host->requestTreeRefresh();
            },
            [this, modelId, before] {
                m_store->restoreSnapshot(modelId, before);
                m_host->requestTreeRefresh();
            });
        m_host->appendLog(QStringLiteral("传动模块：已删除 %1").arg(deletedName));
    }

    void DrivetrainTreeContributor::cloneEntityWithUndo(int modelId, int entityId)
    {
        if (!m_host || !m_store)
            return;
        const DrivetrainModelSnapshot before = m_store->captureSnapshot(modelId);
        const int newId = m_store->cloneEntity(modelId, entityId);
        if (newId <= 0)
            return;
        const DrivetrainEntity* cloned = m_store->findEntity(modelId, newId);
        const QString clonedName = cloned ? cloned->name : QStringLiteral("传动副本");
        const int clonedType = cloned ? cloned->treeType() : kTreeItemGearSet;
        const DrivetrainModelSnapshot after = m_store->captureSnapshot(modelId);

        m_host->pushUndoCommand(
            QStringLiteral("复制传动单元: %1").arg(clonedName),
            [this, modelId, after, clonedType, newId] {
                m_store->restoreSnapshot(modelId, after);
                m_host->requestTreeRefresh();
                m_host->selectPluginTreeItem(clonedType, newId);
            },
            [this, modelId, before] {
                m_store->restoreSnapshot(modelId, before);
                m_host->requestTreeRefresh();
            });
    }

    void DrivetrainTreeContributor::promptRenameEntityWithUndo(int modelId, int entityId)
    {
        if (!m_host || !m_store)
            return;
        const DrivetrainEntity* cur = m_store->findEntity(modelId, entityId);
        if (!cur)
            return;
        bool ok = false;
        const QString input = m_host->promptFramelessText(
            QStringLiteral("重命名传动单元"),
            QStringLiteral("新名称:"),
            cur->name,
            &ok);
        if (!ok || input.isEmpty() || input == cur->name)
            return;

        QString err;
        const QString oldName = cur->name;
        const int tType       = cur->treeType();
        const QString badge   = m_store->formatTreeBadge(*cur);
        const QString warn    = m_store->computeValidationWarning(*cur, m_host->listMotionBodies());
        const int chk         = cur->enabled ? 1 : 0;

        if (!m_store->renameEntity(modelId, entityId, input, &err))
        {
            m_host->showFramelessWarning(QStringLiteral("重命名失败"), err);
            return;
        }
        m_store->renameEntity(modelId, entityId, oldName, nullptr);

        m_host->pushUndoCommand(
            QStringLiteral("重命名传动单元: %1").arg(input),
            [this, modelId, entityId, tType, input, badge, warn, chk] {
                m_store->renameEntity(modelId, entityId, input, nullptr);
                if (!m_host->updatePluginTreeItemInPlace(tType, entityId, input, badge, warn, chk))
                    m_host->requestTreeRefresh();
            },
            [this, modelId, entityId, tType, oldName, badge, warn, chk] {
                m_store->renameEntity(modelId, entityId, oldName, nullptr);
                if (!m_host->updatePluginTreeItemInPlace(tType, entityId, oldName, badge, warn, chk))
                    m_host->requestTreeRefresh();
            });
    }
} // namespace MxDrivetrainPlugin
