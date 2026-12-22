#include "Tree/VehicleTreeContributor.h"
#include "UI/VehiclePanels.h"

#include <algorithm>

namespace MxVehiclePlugin
{
    VehicleTreeContributor::VehicleTreeContributor(MxPluginSdk::IMxPluginHost* host,
                                                   VehicleModelStore* store,
                                                   VehiclePanelController* panels)
        : m_host(host)
        , m_store(store)
        , m_panels(panels)
    {
    }

    QVector<MxPluginSdk::PluginTreeFolderSpec> VehicleTreeContributor::collectTreeFolders(
        int modelId,
        const QString& textFilter,
        int sortMode) const
    {
        QVector<MxPluginSdk::PluginTreeFolderSpec> out;
        if (!m_host || !m_store)
            return out;

        const auto hostBodies = m_host->listMotionBodies();
        QVector<VehicleEntity> filtered;
        for (const auto& e : m_store->entities(modelId))
        {
            if (!textFilter.isEmpty() && !e.name.contains(textFilter, Qt::CaseInsensitive))
                continue;
            filtered.push_back(e);
        }

        if (sortMode == 1 || sortMode == 2)
        {
            std::sort(filtered.begin(), filtered.end(), [sortMode](const VehicleEntity& a, const VehicleEntity& b) {
                const int cmp = QString::localeAwareCompare(a.name, b.name);
                return (sortMode == 1) ? (cmp < 0) : (cmp > 0);
            });
        }

        MxPluginSdk::PluginTreeFolderSpec folder;
        folder.folderTreeType  = kTreeFolderVehicle;
        folder.title           = QStringLiteral("车辆子系统");
        folder.iconPath        = QStringLiteral("Motion/suspension.png");
        folder.defaultExpanded = true;
        folder.hideWhenEmpty   = true;

        for (const auto& e : filtered)
        {
            MxPluginSdk::PluginTreeItemSpec item;
            item.treeType    = e.treeType();
            item.entityId    = e.id;
            item.title       = e.name;
            item.iconPath    = VehicleModelStore::iconPathForEntity(e);
            item.badgeText   = m_store->formatTreeBadge(e);
            item.warningText = m_store->computeValidationWarning(e, hostBodies);
            item.checkable   = true;
            item.checked     = e.hasViewportSymbol() && m_store->refreshDisplay ? e.visible : e.enabled;
            item.tooltip     = item.warningText.isEmpty()
                ? QStringLiteral("%1 · %2").arg(e.name, item.badgeText)
                : QStringLiteral("%1 · 待完善：%2").arg(e.name, item.warningText);
            folder.items.push_back(std::move(item));
        }
        out.push_back(std::move(folder));
        return out;
    }

    bool VehicleTreeContributor::onNodeSingleClicked(int modelId, int treeType, int entityId)
    {
        if (!m_host || !m_store || !m_panels)
            return false;

        if (treeType == kTreeFolderVehicle || entityId < 0)
        {
            m_host->closeActiveInspectorPanel();
            m_host->clearViewportTransientHighlights();
            m_host->setStatusBanner(QStringLiteral("车辆子系统：共 %1 个底盘与整车工况对象")
                .arg(m_store->entities(modelId).size()));
            return true;
        }

        const VehicleEntity* e = m_store->findEntity(modelId, entityId);
        if (!e)
            return false;

        m_panels->openEditorForEntity(modelId, e->id);
        return true;
    }

    bool VehicleTreeContributor::onNodeCheckToggled(int modelId, int treeType, int entityId, bool checked)
    {
        Q_UNUSED(treeType);
        if (!m_host || !m_store || entityId < 0)
            return false;
        const VehicleEntity* cur = m_store->findEntity(modelId, entityId);
        if (!cur)
            return false;

        if (cur->hasViewportSymbol() && m_store->refreshDisplay) {
            if (cur->visible == checked) return true;
            const auto title = (checked ? QStringLiteral("显示") : QStringLiteral("隐藏")) + cur->name;
            if (m_panels && m_panels->activeEditingEntityId() == entityId)
                m_host->closeActiveInspectorPanel();
            auto show = [this, modelId, entityId](bool visible) {
                auto snapshot = m_store->captureSnapshot(modelId);
                for (auto& row : snapshot.entities) {
                    if (row.id != entityId) continue;
                    row.visible = visible;
                    m_store->restoreSnapshot(modelId, snapshot);
                    const auto warning = m_store->computeValidationWarning(row, m_host->listMotionBodies());
                    if (!m_host->updatePluginTreeItemInPlace(row.treeType(), entityId, row.name,
                            m_store->formatTreeBadge(row), warning, visible ? 1 : 0))
                        m_host->requestTreeRefresh();
                    break;
                }
            };
            m_host->pushUndoCommand(title, [show,checked]{show(checked);}, [show,checked]{show(!checked);});
            return true;
        }
        if (!checked && m_panels && !m_panels->canDetach(modelId,*cur)) {
            m_host->requestTreeRefresh();return true;
        }
        const bool prevVal = cur->enabled;
        const QString nm   = cur->name;
        const int tType    = cur->treeType();
        const QString bdg  = m_store->formatTreeBadge(*cur);

        m_host->pushUndoCommand(
            QStringLiteral("%1车辆对象: %2").arg(checked ? QStringLiteral("启用") : QStringLiteral("停用"), nm),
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

    bool VehicleTreeContributor::buildContextMenu(int modelId, int treeType, int entityId, QMenu* menu)
    {
        if (!m_host || !m_store || !m_panels || !menu)
            return false;

        if (treeType == kTreeFolderVehicle || entityId < 0)
        {
            menu->addAction(m_host->resolveIcon(QStringLiteral("Motion/suspension.png")),
                            QStringLiteral("新建悬架子系统..."), menu, [this] {
                m_panels->openNewEntityPanel(VehicleEntityKind::Suspension, QStringLiteral("DoubleWishbone"));
            });
            menu->addAction(m_host->resolveIcon(QStringLiteral("Motion/coupling_gearRack.svg")),
                            QStringLiteral("新建转向系统..."), menu, [this] {
                m_panels->openNewEntityPanel(VehicleEntityKind::Suspension, QStringLiteral("RackPinionSteering"));
            });
            menu->addAction(m_host->resolveIcon(QStringLiteral("Motion/tyre.png")),
                            QStringLiteral("新建轮胎模型..."), menu, [this] {
                m_panels->openNewEntityPanel(VehicleEntityKind::TireModel, QStringLiteral("Linear"));
            });
            menu->addAction(m_host->resolveIcon(QStringLiteral("Motion/pavement.png")),
                            QStringLiteral("新建三维路面谱..."), menu, [this] {
                m_panels->openNewEntityPanel(VehicleEntityKind::RoadProfile, QStringLiteral("Plane"));
            });
            menu->addAction(m_host->resolveIcon(QStringLiteral("Motion/solve.png")),
                            QStringLiteral("新建操稳与台架工况..."), menu, [this] {
                m_panels->openNewEntityPanel(VehicleEntityKind::ManeuverCase, QStringLiteral("KnCTestRig"));
            });
            return true;
        }

        const VehicleEntity* e = m_store->findEntity(modelId, entityId);
        if (!e)
            return false;

        menu->addAction(m_host->resolveIcon(QStringLiteral("mSectionWindow/bianji3x.png")),
                        QStringLiteral("编辑车辆参数..."), menu, [this, modelId, entityId] {
            m_panels->openEditorForEntity(modelId, entityId);
        });
        if (e->hasViewportSymbol() && m_store->refreshDisplay) {
            const QString action = e->visible ? QStringLiteral("隐藏") : QStringLiteral("显示");
            menu->addAction(action, menu, [this, modelId, entityId, visible=!e->visible] {
                onNodeCheckToggled(modelId, 0, entityId, visible);
            });
        }
        menu->addAction(m_host->resolveIcon(QStringLiteral("homepage/xinjian.png")),
                        QStringLiteral("复制车辆单元"), menu, [this, modelId, entityId] {
            cloneEntityWithUndo(modelId, entityId);
        });
        menu->addAction(m_host->resolveIcon(QStringLiteral("BrowserTree/chongminmin.png")),
                        QStringLiteral("重命名..."), menu, [this, modelId, entityId] {
            promptRenameEntityWithUndo(modelId, entityId);
        });
        menu->addSeparator();
        menu->addAction(m_host->resolveIcon(QStringLiteral("BrowserTree/shanchu.png")),
                        QStringLiteral("删除此车辆单元"), menu, [this, modelId, entityId] {
            deleteEntityWithUndo(modelId, entityId);
        });
        return true;
    }

    void VehicleTreeContributor::extendModelRootContextMenu(int /*modelId*/, QMenu* menu)
    {
        if (!m_host || !m_panels || !menu)
            return;
        QMenu* sub = menu->addMenu(m_host->resolveIcon(QStringLiteral("Motion/suspension.png")),
                                   QStringLiteral("新建车辆子系统"));
        sub->addAction(m_host->resolveIcon(QStringLiteral("Motion/suspension.png")),
                       QStringLiteral("悬架与转向子系统..."), menu, [this] {
            m_host->switchToRibbonPage(QStringLiteral("车辆"));
            m_panels->openNewEntityPanel(VehicleEntityKind::Suspension, QStringLiteral("DoubleWishbone"));
        });
        sub->addAction(m_host->resolveIcon(QStringLiteral("Motion/tyre.png")),
                       QStringLiteral("轮胎力学模型..."), menu, [this] {
            m_host->switchToRibbonPage(QStringLiteral("车辆"));
            m_panels->openNewEntityPanel(VehicleEntityKind::TireModel, QStringLiteral("Linear"));
        });
        sub->addAction(m_host->resolveIcon(QStringLiteral("Motion/pavement.png")),
                       QStringLiteral("三维路面谱激励..."), menu, [this] {
            m_host->switchToRibbonPage(QStringLiteral("车辆"));
            m_panels->openNewEntityPanel(VehicleEntityKind::RoadProfile, QStringLiteral("Plane"));
        });
    }

    bool VehicleTreeContributor::onKeyShortcut(int modelId, int treeType, int entityId, int qtKey)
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

    void VehicleTreeContributor::deleteEntityWithUndo(int modelId, int entityId)
    {
        if (!m_host || !m_store)
            return;
        const VehicleEntity* target = m_store->findEntity(modelId, entityId);
        if (!target)
            return;
        if (m_panels && !m_panels->canDetach(modelId,*target)) return;
        const QString deletedName = target->name;
        const VehicleModelSnapshot before = m_store->captureSnapshot(modelId);
        VehicleModelSnapshot after = before;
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
            QStringLiteral("删除车辆单元: %1").arg(deletedName),
            [this, modelId, after] {
                m_store->restoreSnapshot(modelId, after);
                m_host->requestTreeRefresh();
            },
            [this, modelId, before] {
                m_store->restoreSnapshot(modelId, before);
                m_host->requestTreeRefresh();
            });
        m_host->appendLog(QStringLiteral("车辆模块：已删除 %1").arg(deletedName));
    }

    void VehicleTreeContributor::cloneEntityWithUndo(int modelId, int entityId)
    {
        if (!m_host || !m_store)
            return;
        const VehicleModelSnapshot before = m_store->captureSnapshot(modelId);
        const int newId = m_store->cloneEntity(modelId, entityId);
        if (newId <= 0)
            return;
        const VehicleEntity* cloned = m_store->findEntity(modelId, newId);
        const QString clonedName = cloned ? cloned->name : QStringLiteral("车辆副本");
        const int clonedType = cloned ? cloned->treeType() : kTreeItemSuspension;
        const VehicleModelSnapshot after = m_store->captureSnapshot(modelId);

        m_host->pushUndoCommand(
            QStringLiteral("复制车辆单元: %1").arg(clonedName),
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

    void VehicleTreeContributor::promptRenameEntityWithUndo(int modelId, int entityId)
    {
        if (!m_host || !m_store)
            return;
        const VehicleEntity* cur = m_store->findEntity(modelId, entityId);
        if (!cur)
            return;
        bool ok = false;
        const QString input = m_host->promptFramelessText(
            QStringLiteral("重命名车辆单元"),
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
        const int chk = (cur->hasViewportSymbol() && m_store->refreshDisplay ? cur->visible : cur->enabled) ? 1 : 0;

        if (!m_store->renameEntity(modelId, entityId, input, &err))
        {
            m_host->showFramelessWarning(QStringLiteral("重命名失败"), err);
            return;
        }
        m_store->renameEntity(modelId, entityId, oldName, nullptr);

        m_host->pushUndoCommand(
            QStringLiteral("重命名车辆单元: %1").arg(input),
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
} // namespace MxVehiclePlugin
