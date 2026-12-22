#include "MxTreeLabelEditor.h"
#include "UiShell/MxModelBrowserDock.h"

#include "GeometryWorkbench/MxGeometryWorkbench.h"
#include "GeometryWorkbench/MxAssemblyScope.h"
#include "GeometryWorkbench/MxComponentPlacement.h"
#include "MeshWorkbench/MxMeshWorkbench.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "PluginBridge/MxPluginHostImpl.h"
#include "SketchWorkbench/MxSketchWorkbench.h"
#include "UiShell/MxFeatureModelingPanel.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxMaterialManagerPanel.h"
#include "UiShell/MxParamWidgets.h"

#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFoldSection.h"
#include "mUiMenu.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QDrag>
#include <QDropEvent>
#include <QMimeData>
#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

using MechMainWindow::FoldSection;
using MechMainWindow::ThemeManager;
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;
using MxFunctions::mUiMenu;

namespace MxUi
{
    namespace
    {
        constexpr int kTreeNodeIdRole        = Qt::UserRole + 1;
        constexpr int kTreeIsLeafPartRole    = Qt::UserRole + 2;
        constexpr int kTreeNodeVisRole       = Qt::UserRole + 3;
        constexpr int kTreeBadgeRole         = Qt::UserRole + 4;
        constexpr int kTreeSketchIdxRole     = Qt::UserRole + 5;
        constexpr int kTreeSpecialFolderRole = Qt::UserRole + 6; // 1=部件组, 2=草图组, 3=网格组, 4=基准组, 5=装配配合组, 6=材料组
        constexpr int kTreeMeshProtoRole     = Qt::UserRole + 7;
        constexpr int kTreeFeatureIdRole     = Qt::UserRole + 8;
        constexpr int kTreeDatumIdRole       = Qt::UserRole + 9;
        constexpr int kTreeMateIdRole        = Qt::UserRole + 10;
        constexpr int kTreeMaterialIdRole    = Qt::UserRole + 11;
        constexpr int kTreeRbeRole           = Qt::UserRole + 12;
        constexpr int kPluginTreeTypeRole    = Qt::UserRole + 41;
        constexpr int kPluginEntityIdRole    = Qt::UserRole + 42;

        QIcon resIcon(const QString& relPath)
        {
            return QIcon(QStringLiteral(":/mMainWidgets/Icon/") + relPath);
        }

        QString iconPathForFeatureKind(MxGeo::FeatureRecordKind kind)
        {
            switch (kind)
            {
            case MxGeo::FeatureRecordKind::Extrude:         return QStringLiteral("geometry/拉伸_大@3x.png");
            case MxGeo::FeatureRecordKind::Revolve:         return QStringLiteral("geometry/旋转_大@3x.png");
            case MxGeo::FeatureRecordKind::Hole:            return QStringLiteral("choice/yuanzhumian3x.png");
            case MxGeo::FeatureRecordKind::SweptSection:    return QStringLiteral("geometry/sweep.png");
            case MxGeo::FeatureRecordKind::EdgeFillet:      return QStringLiteral("geometry/调整圆角_大@3x.png");
            case MxGeo::FeatureRecordKind::VarRadiusFillet: return QStringLiteral("geometry/round.png");
            case MxGeo::FeatureRecordKind::FaceBlend:       return QStringLiteral("geometry/daoyuanjiao.png");
            case MxGeo::FeatureRecordKind::EdgeChamfer:     return QStringLiteral("geometry/倒角_大@3x.png");
            case MxGeo::FeatureRecordKind::ShellHollow:     return QStringLiteral("geometry/抽壳_大@3x.png");
            case MxGeo::FeatureRecordKind::Rib:             return QStringLiteral("geometry/withdrawingPattern.png");
            case MxGeo::FeatureRecordKind::Thread:          return QStringLiteral("geometry/luowen.png");
            case MxGeo::FeatureRecordKind::TrimBodyOrSheet: return QStringLiteral("geometry/quxiaocaijian.png");
            case MxGeo::FeatureRecordKind::ExtendSheet:     return QStringLiteral("geometry/xiubufengxi.png");
            default:                                        return QStringLiteral("BrowserTree/jihe3x.png");
            }
        }

        // 1:1 复刻 MxSim 单列无表头虚线引导分支模型树
        class MxSimModelTreeWidget final : public QTreeWidget
        {
        public:
            explicit MxSimModelTreeWidget(QWidget* parent = nullptr)
                : QTreeWidget(parent)
            {
                setDragEnabled(true);
                setAcceptDrops(true);
                setDropIndicatorShown(true);
            }
            std::function<bool(uint32_t,uint32_t)> moveTo;
            std::function<bool(uint32_t,uint32_t)> canMove;

        protected:
            // 仅操作装配实例。禁止 Qt 默认移动模型行，层级由几何文档统一维护。
            void startDrag(Qt::DropActions) override
            {
                const auto items=selectedItems();
                if(items.size()!=1 || !items.first()->data(0,kTreeIsLeafPartRole).toBool())return;
                const auto id=items.first()->data(0,kTreeNodeIdRole).toUInt();
                if(!id)return;
                QDrag drag(this);
                auto* data=new QMimeData;
                data->setData("application/x-mxmotion-component",QByteArray::number(id));
                drag.setMimeData(data);
                drag.setPixmap(items.first()->icon(0).pixmap(iconSize()));
                drag.exec(Qt::MoveAction);
            }
            void dragEnterEvent(QDragEnterEvent* ev) override
            {
                if(ev->source()==this && ev->mimeData()->hasFormat("application/x-mxmotion-component"))
                    ev->acceptProposedAction();
                else ev->ignore();
            }
            void dragMoveEvent(QDragMoveEvent* ev) override
            {
                auto* dest=itemAt(ev->pos());
                const auto id=ev->mimeData()->data("application/x-mxmotion-component").toUInt();
                if(ev->source()==this && dest && canMove && canMove(id,dest->data(0,kTreeNodeIdRole).toUInt())) {
                    QTreeWidget::dragMoveEvent(ev);
                    ev->acceptProposedAction();
                } else ev->ignore();
            }
            void dropEvent(QDropEvent* ev) override
            {
                auto* dest=itemAt(ev->pos());
                const auto id=ev->mimeData()->data("application/x-mxmotion-component").toUInt();
                if(ev->source()==this && dest && moveTo && moveTo(id,dest->data(0,kTreeNodeIdRole).toUInt()))
                    ev->acceptProposedAction();
                else ev->ignore();
            }
            void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override
            {
                if (!index.isValid() || rect.width() <= 0)
                    return;

                painter->save();
                const int indent = std::max(indentation(), 16);

                QVector<QModelIndex> chain;
                for (QModelIndex cur = index; cur.isValid(); cur = cur.parent())
                    chain.prepend(cur);
                const int depth = chain.size() - 1;

                QColor guideCol = UiPalette::muted();
                guideCol.setAlpha(105);
                QPen dashPen(guideCol, 1.0, Qt::CustomDashLine);
                dashPen.setDashPattern({3.0, 2.0});
                painter->setPen(dashPen);
                painter->setRenderHint(QPainter::Antialiasing, false);

                for (int lvl = 1; lvl < depth; ++lvl)
                {
                    const QModelIndex& anc = chain[lvl];
                    if (anc.sibling(anc.row() + 1, 0).isValid())
                    {
                        const int x = rect.right() - (depth - lvl) * indent - indent / 2;
                        painter->drawLine(x, rect.top(), x, rect.bottom());
                    }
                }

                if (depth >= 1)
                {
                    const bool hasNext = index.sibling(index.row() + 1, 0).isValid();
                    const int cx = rect.right() - indent / 2;
                    const int cy = rect.center().y();
                    painter->drawLine(cx, rect.top(), cx, hasNext ? rect.bottom() : cy);
                    painter->drawLine(cx, cy, rect.right() - 2, cy);
                }

                if (model() && model()->rowCount(index) > 0)
                {
                    const int cx = rect.right() - indent / 2;
                    const int cy = rect.center().y();
                    painter->setRenderHint(QPainter::Antialiasing, true);
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(UiPalette::surface());
                    painter->drawEllipse(QPoint(cx, cy), 5, 5);

                    QPolygonF tri;
                    if (isExpanded(index))
                        tri << QPointF(cx - 3.5, cy - 1.8) << QPointF(cx + 3.5, cy - 1.8) << QPointF(cx, cy + 2.6);
                    else
                        tri << QPointF(cx - 1.8, cy - 3.5) << QPointF(cx + 2.6, cy) << QPointF(cx - 1.8, cy + 3.5);
                    painter->setBrush(UiPalette::label());
                    painter->drawPolygon(tri);
                }
                painter->restore();
            }
        };

        // 1:1 复刻 MxSim 模型树行委托：26px 标准行高 + ✓ 勾选显隐图标 + 类型图标
        class MxSimTreeItemDelegate final : public QStyledItemDelegate
        {
        public:
            std::function<void(const QModelIndex&)> onToggleIndexCheck;

            explicit MxSimTreeItemDelegate(QObject* parent = nullptr)
                : QStyledItemDelegate(parent)
                , m_iconChecked(resIcon(QStringLiteral("check3x.png")))
                , m_iconUnchecked(resIcon(QStringLiteral("uncheck3x.png")))
            {
            }

            QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                QSize sz = QStyledItemDelegate::sizeHint(option, index);
                sz.setHeight(UiMetrics::controlHeight());
                return sz;
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);
                painter->setRenderHint(QPainter::TextAntialiasing, true);

                const bool selected = (option.state & QStyle::State_Selected) != 0;
                const bool hovered  = (option.state & QStyle::State_MouseOver) != 0;
                if (selected || hovered)
                {
                    const QRect rowFill(0, option.rect.top(),
                                        option.widget ? option.widget->width() : option.rect.right(),
                                        option.rect.height());
                    painter->fillRect(rowFill, selected ? UiPalette::selected() : UiPalette::hover());
                }

                int x = option.rect.left() + 2;
                const int cy = option.rect.center().y();
                const bool hasVisToggle = index.data(kTreeIsLeafPartRole).toBool();
                const bool nodeVis = index.data(kTreeNodeVisRole).isValid() ? index.data(kTreeNodeVisRole).toBool() : true;

                if (hasVisToggle)
                {
                    const QRect chkRect(x, cy - 7, 14, 14);
                    (nodeVis ? m_iconChecked : m_iconUnchecked).paint(painter, chkRect, Qt::AlignCenter);
                    x += 18;
                }

                const QIcon itemIcon = index.data(Qt::DecorationRole).value<QIcon>();
                if (!itemIcon.isNull())
                {
                    itemIcon.paint(painter, QRect(x, cy - 8, 16, 16), Qt::AlignCenter,
                                   nodeVis ? QIcon::Normal : QIcon::Disabled);
                    x += 20;
                }

                const QString badge = index.data(kTreeBadgeRole).toString();
                const QString warnText = index.data(MxMotionUi::kMotionTreeWarnTextRole).toString();
                const bool hasWarn = !warnText.isEmpty();
                int rightLimit = option.rect.right() - 6;
                QFont textFont(UiMetrics::uiFontFamily());
                textFont.setPixelSize(UiMetrics::bodyFontSize());

                if (hasWarn)
                {
                    const QString warnBadge = QStringLiteral("待完善");
                    QFont badgeFont = textFont;
                    badgeFont.setPixelSize(std::max(12, UiMetrics::bodyFontSize()));
                    painter->setFont(badgeFont);
                    const int bw = painter->fontMetrics().horizontalAdvance(warnBadge);
                    painter->setPen(selected ? UiPalette::selectedText() : QColor(217, 119, 6));
                    painter->drawText(QRect(rightLimit - bw, option.rect.top(), bw, option.rect.height()),
                                      Qt::AlignRight | Qt::AlignVCenter, warnBadge);
                    rightLimit -= (bw + 8);
                }
                else if (!badge.isEmpty())
                {
                    QFont badgeFont = textFont;
                    badgeFont.setPixelSize(std::max(12, UiMetrics::bodyFontSize()));
                    painter->setFont(badgeFont);
                    const int bw = painter->fontMetrics().horizontalAdvance(badge);
                    painter->setPen(selected ? UiPalette::selectedText() : UiPalette::muted());
                    painter->drawText(QRect(rightLimit - bw, option.rect.top(), bw, option.rect.height()),
                                      Qt::AlignRight | Qt::AlignVCenter, badge);
                    rightLimit -= (bw + 8);
                }

                painter->setFont(textFont);
                QColor textCol = UiPalette::text();
                if (selected)      textCol = UiPalette::selectedText();
                else if (!nodeVis) textCol = UiPalette::disabled();
                else if (hasWarn)  textCol = QColor(194, 102, 12);
                painter->setPen(textCol);

                const QRect textRect(x, option.rect.top(), std::max(16, rightLimit - x), option.rect.height());
                const QString elided = painter->fontMetrics().elidedText(
                    index.data(Qt::DisplayRole).toString(), Qt::ElideRight, textRect.width());
                painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);
                painter->restore();
            }

            bool editorEvent(QEvent* event,
                             QAbstractItemModel* model,
                             const QStyleOptionViewItem& option,
                             const QModelIndex& index) override
            {
                if (event->type() == QEvent::MouseButtonRelease)
                {
                    auto* me = static_cast<QMouseEvent*>(event);
                    if (me->button() == Qt::LeftButton && index.data(kTreeIsLeafPartRole).toBool())
                    {
                        const QRect chkHitRect(option.rect.left(), option.rect.top(), 20, option.rect.height());
                        if (chkHitRect.contains(me->pos()) && onToggleIndexCheck)
                        {
                            onToggleIndexCheck(index);
                            return true;
                        }
                    }
                }
                return QStyledItemDelegate::editorEvent(event, model, option, index);
            }

        private:
            QIcon m_iconChecked;
            QIcon m_iconUnchecked;
        };
    } // namespace

    MxModelBrowserDock::MxModelBrowserDock(MxWorkspaceSession& session,
                                           MxMainWindow* hostWindow,
                                           QObject* parent)
        : QObject(parent)
        , m_session(session)
        , m_hostWindow(hostWindow)
    {
        m_session.querySelectedTreeNodeId = [this] { return currentSelectedNodeId(); };
        m_session.onSelectTreeNode        = [this](uint32_t nid) { selectNodeById(nid); };
        connect(&m_session, &MxWorkspaceSession::treeRefreshRequested, this, &MxModelBrowserDock::refreshAssemblyTree);
    }

    void MxModelBrowserDock::bindWorkbenches(MxGeometryWorkbench* geoWb,
                                             MxSketchWorkbench* sketchWb,
                                             MxMeshWorkbench* meshWb,
                                             MxMotionUi::MxMotionWorkbench* motionWb)
    {
        m_geoWb    = geoWb;
        m_sketchWb = sketchWb;
        m_meshWb   = meshWb;
        m_motionWb = motionWb;
    }

    bool MxModelBrowserDock::activateAssembly(uint32_t nodeId)
    {
        const auto& doc=m_session.document;
        auto* n=doc.node(nodeId);
        if(!n || !n->isSubAssembly)return false;
        const auto name=n->name;
        if(m_hostWindow)m_hostWindow->unEditInfoWindow();
        m_session.selectionState.activeAssemblyId=nodeId==doc.rootNodeId()?0:nodeId;
        m_session.selectionState.selectedHits.clear();
        refreshAssemblyTree();
        if(m_geoWb)m_geoWb->syncTransformGizmoToSelection();
        m_session.log(QString("当前装配  %1").arg(name));
        MxRender::MxBgfxContext::instance().requestFrame();
        return true;
    }

    bool MxModelBrowserDock::moveComponentToAssembly(uint32_t id,uint32_t parentId)
    {
        auto& doc=m_session.document;
        const auto* n=doc.node(id);
        if(!n || n->parentNodeId==parentId || id==doc.rootNodeId() || !parentId ||
           AssemblyScope::contains(doc,id,parentId))return false;
        if(m_hostWindow)m_hostWindow->unEditInfoWindow();
        const auto oldParent=n->parentNodeId;
        auto move=[this,id](uint32_t pid) {
            if(!m_session.document.reparentNode(id,pid))return;
            m_session.document.bumpRevision();
            m_session.notifyAllViewsChanged();
            selectNodeById(id);
        };
        const auto* parent=doc.node(parentId);
        if(!parent || !parent->isSubAssembly || !oldParent)return false;
        m_session.undoStack.push("移动到装配 "+parent->name,[=]{move(parentId);},[=]{move(oldParent);});
        return true;
    }

    bool MxModelBrowserDock::toggleAssemblyFixation(uint32_t id)
    {
        auto& doc=m_session.document;
        const auto* n=doc.node(id);
        if(!n || n->isSubAssembly)return false;
        if(m_hostWindow)m_hostWindow->unEditInfoWindow();
        const uint32_t fixed=AssemblyScope::fixation(doc,id);
        const auto before=doc.capturePositions();
        if(fixed) {
            if(!doc.removeAssemblyMate(fixed))return false;
        } else {
            MxGeo::AssemblyMateConstraint m;
            m.kind=MxGeo::AssemblyMateKind::FixComponent;
            m.movingNodeId=id;
            m.name=QString("固定 %1").arg(n->name);
            QString issue;
            if(!doc.addAssemblyMate(m,issue)){m_session.log(issue);return false;}
        }
        const auto after=doc.capturePositions();
        const auto restore=[this](const MxGeo::AssemblyPositionSnapshot& state) {
            m_session.document.restorePositions(state);
            m_session.notifyAllViewsChanged();
        };
        m_session.undoStack.push(fixed?"解除固定":"固定组件",[=]{restore(after);},[=]{restore(before);});
        return true;
    }

    bool MxModelBrowserDock::renameGeometryTreeItem(QTreeWidgetItem* item)
    {
        if (!item) return false;
        using Target = MxGeo::MxAssemblyDocument::NameTarget;
        auto& doc = m_session.document;
        if(item->data(0,kTreeRbeRole).isValid() && item->parent()) {
            const auto nid=item->parent()->data(0,kTreeMeshProtoRole).toUInt();
            const auto rid=item->data(0,kTreeRbeRole).toUInt();
            const auto* mesh=m_session.resolveNodeMesh(nid);
            if(!mesh)return false;
            const auto old=item->text(0);
            return TreeLabelEditor::start(item,old,[this,nid,rid,old](const QString& value,QString& error){
                const auto* pm=m_session.resolveNodeMesh(nid);
                if(!pm){error="连接已删除。";return false;}
                bool found=false;
                for(const auto& other:pm->rbeSpiders) {
                    if(other.id==rid)found=true;
                    else if(other.name.compare(value,Qt::CaseInsensitive)==0) {
                        error="同一零件上已有此名称的连接。";return false;
                    }
                }
                if(!found){error="连接已删除。";return false;}
                auto write=[this,nid,rid](const QString& text){
                    if(auto* mesh=m_session.ensureMutableInstanceMesh(nid))
                        for(auto& row:mesh->rbeSpiders)if(row.id==rid) {
                            row.name=text;m_session.notifyTreeChanged();break;
                        }
                };
                m_session.undoStack.push(QStringLiteral("重命名 %1").arg(old),
                    [write,value]{write(value);},[write,old]{write(old);});
                return true;
            });
        }
        Target kind = Target::Node;
        uint32_t id = 0;
        QString old;
        if ((id = item->data(0, kTreeFeatureIdRole).toUInt()) != 0) {
            const auto* record = doc.findFeatureRecord(id);
            if (!record) return false;
            kind = Target::Feature;
            old = record->name;
        } else if ((id = item->data(0, kTreeDatumIdRole).toUInt()) != 0) {
            const auto* record = doc.datum(id);
            if (!record) return false;
            kind = Target::Datum;
            old = record->name;
        } else if ((id = item->data(0, kTreeMateIdRole).toUInt()) != 0) {
            const auto* record = doc.assemblyMate(id);
            if (!record) return false;
            kind = Target::Mate;
            old = record->name;
        } else {
            id = item->data(0, kTreeNodeIdRole).toUInt();
            const auto* n = doc.node(id);
            if (!id || !n || (id == doc.rootNodeId() && item->parent())) return false;
            old = n->name;
        }
        return TreeLabelEditor::start(item, old, [this, kind, id, old](const QString& value, QString& issue) {
            if (!m_session.document.renameObject(kind, id, value, issue, true)) return false;
            const auto apply = [this, kind, id](const QString& v) {
                QString error;
                if (m_session.document.renameObject(kind, id, v, error, false, true)) {
                    m_session.notifyTreeChanged();
                    m_session.notifyInspectorChanged();
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            };
            m_session.undoStack.push(QStringLiteral("重命名 %1").arg(old),
                [apply, value]{apply(value);}, [apply, old]{apply(old);});
            return true;
        });
    }

    void MxModelBrowserDock::toggleNodeVisibilityWithUndo(uint32_t nodeId)
    {
        MxGeo::AssemblyNode* n = m_session.document.mutableNode(nodeId);
        if (!n)
            return;
        const bool oldVis = n->visible;
        const bool newVis = !oldVis;
        m_session.undoStack.push(
            QStringLiteral("切换显隐: %1").arg(n->name),
            [this, nodeId, newVis] {
                if (auto* target = m_session.document.mutableNode(nodeId))
                    target->visible = newVis;
                m_session.notifyTreeChanged();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldVis] {
                if (auto* target = m_session.document.mutableNode(nodeId))
                    target->visible = oldVis;
                m_session.notifyTreeChanged();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
    }

    QWidget* MxModelBrowserDock::buildAssemblyTreePanel(QWidget* parent)
    {
        auto* host = new QWidget(parent);
        host->setProperty("mxSurface", true);
        host->setAttribute(Qt::WA_StyledBackground, true);
        auto* lay = new QVBoxLayout(host);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);

        auto* filterHost = new QWidget(host);
        filterHost->setObjectName(QStringLiteral("mxTreeFilterBar"));
        auto* grid = new QGridLayout(filterHost);
        const int inset = UiMetrics::fieldInset();
        const int rGap  = UiMetrics::rowGap();
        grid->setContentsMargins(inset, rGap, inset, rGap);
        grid->setHorizontalSpacing(rGap);
        grid->setVerticalSpacing(rGap);

        auto* filterLbl = new QLabel(QStringLiteral("过滤:"), filterHost);
        m_treeSearchEdit = new QLineEdit(filterHost);
        m_treeSearchEdit->setPlaceholderText(QStringLiteral("搜索概要"));
        m_treeSearchEdit->setClearButtonEnabled(true);
        m_treeSearchEdit->setFixedHeight(UiMetrics::controlHeight());

        m_treeFilterTypeCombo = new QComboBox(filterHost);
        m_treeFilterTypeCombo->addItems({
            QStringLiteral("全部"),
            QStringLiteral("部件"),
            QStringLiteral("草图"),
            QStringLiteral("网格"),
            QStringLiteral("多体仿真")
        });
        m_treeFilterTypeCombo->setFixedHeight(UiMetrics::controlHeight());
        m_treeFilterTypeCombo->setFixedWidth(78);

        auto* sortLbl = new QLabel(QStringLiteral("排序:"), filterHost);
        m_treeSortCombo = new QComboBox(filterHost);
        m_treeSortCombo->addItems({
            QStringLiteral("创建顺序"),
            QStringLiteral("名称升序"),
            QStringLiteral("名称降序")
        });
        m_treeSortCombo->setFixedHeight(UiMetrics::controlHeight());

        grid->addWidget(filterLbl,             0, 0);
        grid->addWidget(m_treeSearchEdit,      0, 1);
        grid->addWidget(m_treeFilterTypeCombo, 0, 2);
        grid->addWidget(sortLbl,               1, 0);
        grid->addWidget(m_treeSortCombo,       1, 1, 1, 2);
        grid->setColumnStretch(1, 1);
        lay->addWidget(filterHost);

        connect(m_treeSearchEdit, &QLineEdit::textChanged, this, [this] { refreshAssemblyTree(); });
        connect(m_treeFilterTypeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { refreshAssemblyTree(); });
        connect(m_treeSortCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { refreshAssemblyTree(); });

        auto* tree=new MxSimModelTreeWidget(host);
        tree->canMove=[this](uint32_t id,uint32_t parent) {
            const auto& d=m_session.document;
            const auto* n=d.node(id);
            const auto* p=d.node(parent);
            return id && n && p && p->isSubAssembly && n->parentNodeId!=parent &&
                   !AssemblyScope::contains(d,id,parent);
        };
        tree->moveTo=[this](uint32_t id,uint32_t parent){return moveComponentToAssembly(id,parent);};
        m_assemblyTree = tree;
        m_assemblyTree->setObjectName(QStringLiteral("mxModelTree"));
        m_assemblyTree->setColumnCount(1);
        m_assemblyTree->setHeaderHidden(true);
        m_assemblyTree->setFrameShape(QFrame::NoFrame);
        m_assemblyTree->setIndentation(18);
        m_assemblyTree->setMouseTracking(true);
        m_assemblyTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_assemblyTree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_assemblyTree->setUniformRowHeights(true);
        m_assemblyTree->setMinimumWidth(120);

        auto* treeDelegate = new MxSimTreeItemDelegate(m_assemblyTree);
        treeDelegate->onToggleIndexCheck = [this](const QModelIndex& idx) {
            struct CallbackGuard { int& d; ~CallbackGuard() { --d; } } guard{++m_treeCallbackDepth};
            if (idx.data(kPluginTreeTypeRole).isValid())
            {
                const int pType = idx.data(kPluginTreeTypeRole).toInt();
                const int pId   = idx.data(kPluginEntityIdRole).toInt();
                const bool curVis = idx.data(kTreeNodeVisRole).isValid() ? idx.data(kTreeNodeVisRole).toBool() : true;
                if (auto* contrib = MxPlugin::MxPluginHostImpl::instance().findTreeContributorForType(pType))
                {
                    if (contrib->onNodeCheckToggled(1, pType, pId, !curVis))
                        return;
                }
            }
            if (m_assemblyTree && m_motionWb)
            {
                if (idx.data(MxMotionUi::kMotionTreeCollectionRole).isValid())
                {
                    std::function<QTreeWidgetItem*(QTreeWidgetItem*, const QModelIndex&)> findByIdx =
                        [&](QTreeWidgetItem* cur, const QModelIndex& target) -> QTreeWidgetItem* {
                        if (!cur) return nullptr;
                        for (int i = 0; i < cur->childCount(); ++i)
                        {
                            QTreeWidgetItem* ch = cur->child(i);
                            const QString c1 = ch->data(0, MxMotionUi::kMotionTreeCollectionRole).toString();
                            const QVariant v1 = ch->data(0, MxMotionUi::kMotionTreeEntityIdRole);
                            const QVariant v2 = target.data(MxMotionUi::kMotionTreeEntityIdRole);
                            const int id1 = v1.isValid() ? v1.toInt() : -999;
                            const int id2 = v2.isValid() ? v2.toInt() : -998;
                            if (c1 == target.data(MxMotionUi::kMotionTreeCollectionRole).toString() && id1 == id2)
                                return ch;
                            if (auto* sub = findByIdx(ch, target))
                                return sub;
                        }
                        return nullptr;
                    };
                    for (int t = 0; t < m_assemblyTree->topLevelItemCount(); ++t)
                    {
                        if (QTreeWidgetItem* hitItem = findByIdx(m_assemblyTree->topLevelItem(t), idx))
                        {
                            if (m_motionWb->toggleMotionTreeItemEnabled(hitItem))
                                return;
                        }
                    }
                }
            }
            if (idx.data(kTreeSketchIdxRole).isValid())
            {
                const int skIdx = idx.data(kTreeSketchIdxRole).toInt();
                if (skIdx >= 0 && skIdx < static_cast<int>(m_session.sketches.size()))
                {
                    auto* sk = m_session.sketches[static_cast<std::size_t>(skIdx)].get();
                    if (sk)
                    {
                        sk->setVisible(!sk->isVisible());
                        refreshAssemblyTree();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    }
                }
                return;
            }
            if (idx.data(kTreeDatumIdRole).isValid())
            {
                const uint32_t did = idx.data(kTreeDatumIdRole).toUInt();
                if (const auto* d = m_session.document.datum(did))
                {
                    m_session.document.setDatumVisible(did, !d->visible);
                    refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
                return;
            }
            if (idx.data(kTreeFeatureIdRole).isValid())
            {
                const uint32_t fid = idx.data(kTreeFeatureIdRole).toUInt();
                if (const auto* f = m_session.document.findFeatureRecord(fid))
                {
                    QString err;
                    const auto skResolver = [this](int si) -> TopoDS_Shape {
                        if (si < 0 || si >= static_cast<int>(m_session.sketches.size())) return TopoDS_Shape();
                        QString de;
                        TopoDS_Shape fc = m_session.sketches[static_cast<std::size_t>(si)]->buildPlanarProfileFace(de);
                        return !fc.IsNull() ? fc : m_session.sketches[static_cast<std::size_t>(si)]->buildCurveWireWorld(de);
                    };
                    if (!m_session.document.setFeatureSuppressedAndReplay(fid, !f->suppressed, err, skResolver))
                        m_session.log(QStringLiteral("[特征抑制提示] %1").arg(err));
                    m_session.notifyAllViewsChanged();
                }
                return;
            }
            if (idx.data(kTreeMateIdRole).isValid())
            {
                const uint32_t mid = idx.data(kTreeMateIdRole).toUInt();
                if (const auto* m = m_session.document.assemblyMate(mid))
                {
                    QString err;
                    const bool suppress=!m->suppressed;
                    if(m_hostWindow)m_hostWindow->unEditInfoWindow();
                    const auto before=m_session.document.capturePositions();
                    if(!m_session.document.setAssemblyMateSuppressed(mid,suppress,err)){m_session.log(err);return;}
                    const auto after=m_session.document.capturePositions();
                    const auto restore=[this](const MxGeo::AssemblyPositionSnapshot& s) {
                        m_session.document.restorePositions(s);
                        m_session.notifyAllViewsChanged();
                    };
                    m_session.undoStack.push(suppress?"抑制配合":"恢复配合",[=]{restore(after);},[=]{restore(before);});
                }
                return;
            }
            const uint32_t nodeId = idx.data(kTreeNodeIdRole).toUInt();
            if (nodeId != 0)
                toggleNodeVisibilityWithUndo(nodeId);
        };
        m_assemblyTree->setItemDelegate(treeDelegate);
        lay->addWidget(m_assemblyTree, 1);

        // 支持在模型树中按 F2 重命名多体/几何对象、按 Delete 安全级联删除几何部件/子装配/草图/网格/基准/多体对象
        struct TreeKeyInterceptor final : public QObject
        {
            MxModelBrowserDock* browser = nullptr;
            QTreeWidget* tree = nullptr;
            MxMotionUi::MxMotionWorkbench** wbPtr = nullptr;
            TreeKeyInterceptor(MxModelBrowserDock* b, QTreeWidget* t, MxMotionUi::MxMotionWorkbench** w, QObject* p)
                : QObject(p), browser(b), tree(t), wbPtr(w) {}
            bool eventFilter(QObject* watched, QEvent* ev) override
            {
                if (watched==tree && tree && tree->currentItem() && ev->type()==QEvent::ShortcutOverride) {
                    auto* key=static_cast<QKeyEvent*>(ev);
                    if (key->key()==Qt::Key_F2 && key->modifiers()==Qt::NoModifier) {
                        ev->accept();return true;
                    }
                }
                if (watched == tree && ev->type() == QEvent::KeyPress && tree && tree->currentItem())
                {
                    auto* ke = static_cast<QKeyEvent*>(ev);
                    if (ke->key() == Qt::Key_F2)
                    {
                        if (tree->currentItem()->data(0, kPluginTreeTypeRole).isValid())
                        {
                            const int pType = tree->currentItem()->data(0, kPluginTreeTypeRole).toInt();
                            const int pId   = tree->currentItem()->data(0, kPluginEntityIdRole).toInt();
                            if (auto* contrib = MxPlugin::MxPluginHostImpl::instance().findTreeContributorForType(pType))
                            {
                                if (contrib->onKeyShortcut(1, pType, pId, ke->key()))
                                    return true;
                            }
                        }
                        if (wbPtr && *wbPtr && (*wbPtr)->handleMotionTreeKeyShortcut(tree->currentItem(), ke->key()))
                            return true;
                        if (browser && browser->renameGeometryTreeItem(tree->currentItem()))return true;
                    }
                    else if (ke->key() == Qt::Key_Delete && browser)
                    {
                        if (browser->deleteCurrentTreeSelection())
                            return true;
                    }
                }
                return QObject::eventFilter(watched, ev);
            }
        };
        m_assemblyTree->installEventFilter(new TreeKeyInterceptor(this, m_assemblyTree, &m_motionWb, m_assemblyTree));

        // 1:1 还原原版 mTreeView 单击与双击语义：
        // - 单击 (itemClicked + 键盘导航 currentItemChanged)：支持重复点击已选中节点重新唤起面板/三维高亮；
        //   分组文件夹自动收起编辑面板、切换顶部功能区页签并显示该组符号/网格；
        //   部件/草图/网格/基准/配合单击仅做三维高亮与属性概览，不强跳建模命令；
        //   多体/柔性体/机电液实体单击即时打开对应无确认栏参数面板并同步三维网格/符号高亮。
        // - 双击 (itemDoubleClicked)：多体柔性体双击直接打开模态振型检查器，机电液节点双击打开二维回路原理图并定位该元件，
        //   草图双击进入交互草图编辑，部件/特征/基准/配合/网格双击进入原位参数化编辑面板。
        connect(m_assemblyTree, &QTreeWidget::currentItemChanged, this,
                [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
            if (m_syncingTree || !current)
                return;
            struct CallbackGuard { int& d; ~CallbackGuard() { --d; } } guard{++m_treeCallbackDepth};
            m_lastMouseHandledItem = current;
            handleSingleClickOnTreeItem(current);
            QTimer::singleShot(0, this, [this] { m_lastMouseHandledItem = nullptr; });
        });

        connect(m_assemblyTree, &QTreeWidget::itemClicked, this,
                [this](QTreeWidgetItem* item, int) {
            if (m_syncingTree || !item)
                return;
            if (m_lastMouseHandledItem == item)
            {
                m_lastMouseHandledItem = nullptr;
                return;
            }
            struct CallbackGuard { int& d; ~CallbackGuard() { --d; } } guard{++m_treeCallbackDepth};
            handleSingleClickOnTreeItem(item);
        });

        connect(m_assemblyTree, &QTreeWidget::itemDoubleClicked, this,
                [this](QTreeWidgetItem* item, int) {
            if (!item)
                return;
            struct CallbackGuard { int& d; ~CallbackGuard() { --d; } } guard{++m_treeCallbackDepth};
            if (item->data(0, kPluginTreeTypeRole).isValid())
            {
                const int pType = item->data(0, kPluginTreeTypeRole).toInt();
                const int pId   = item->data(0, kPluginEntityIdRole).toInt();
                if (auto* contrib = MxPlugin::MxPluginHostImpl::instance().findTreeContributorForType(pType))
                {
                    if (!contrib->associatedRibbonPage().isEmpty() && m_hostWindow)
                        m_hostWindow->switchToPage(contrib->associatedRibbonPage());
                    if (contrib->onNodeDoubleClicked(1, pType, pId))
                        return;
                }
            }
            if (m_motionWb && m_motionWb->handleMotionTreeItemDoubleClicked(item))
                return;
            if ((item->data(0, kTreeSpecialFolderRole).toInt() == 6 || item->data(0, kTreeMaterialIdRole).isValid()) && m_hostWindow)
            {
                m_hostWindow->openMaterialManagerPanel(item->data(0, kTreeMaterialIdRole).toUInt());
                return;
            }
            if (item->data(0, kTreeDatumIdRole).isValid() && m_hostWindow)
            {
                openEditDatumObjectPanel(m_hostWindow, item->data(0, kTreeDatumIdRole).toUInt());
                return;
            }
            if (item->data(0, kTreeFeatureIdRole).isValid() && m_hostWindow)
            {
                openEditFeatureRecordPanel(m_hostWindow, item->data(0, kTreeFeatureIdRole).toUInt());
                return;
            }
            if (item->data(0, kTreeMateIdRole).isValid() && m_hostWindow)
            {
                openEditAssemblyMatePanel(m_hostWindow, item->data(0, kTreeMateIdRole).toUInt());
                return;
            }
            if (item->data(0, kTreeMeshProtoRole).isValid() && m_geoWb)
            {
                if (m_hostWindow)
                    m_hostWindow->switchToPage(QStringLiteral("网格"));
                m_geoWb->openModelingCommandPanel(ModelingCommandKind::MeshGeneration);
                return;
            }
            const QVariant skVar = item->data(0, kTreeSketchIdxRole);
            if (skVar.isValid() && m_sketchWb)
            {
                m_sketchWb->activateSketchByIndex(skVar.toInt());
                if (m_hostWindow)
                    m_hostWindow->switchToPage(QStringLiteral("草图"));
                m_sketchWb->orientCameraToActiveSketch();
                m_sketchWb->openInteractiveSketchPanel(false);
                return;
            }
            const uint32_t nodeId = item->data(0, kTreeNodeIdRole).toUInt();
            const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
            if(n && n->isSubAssembly && !item->data(0,kTreeSpecialFolderRole).isValid()) {
                activateAssembly(nodeId);
                return;
            }
            if (n && !n->isSubAssembly && m_geoWb)
            {
                const auto* proto = m_session.document.prototype(n->protoId);
                if (proto && proto->primitiveSpec.kind != MxGeo::PrimitiveKind::None)
                    m_geoWb->openEditPrimitivePanel(nodeId);
                else if (const auto* tl = m_session.document.partTimeline(nodeId); tl && !tl->features.empty() && m_hostWindow)
                    openEditFeatureRecordPanel(m_hostWindow, tl->features.back().featureId);
            }
        });

        // 分类右键菜单
        connect(m_assemblyTree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QTreeWidgetItem* item = m_assemblyTree->itemAt(pos);
            mUiMenu menu(m_hostWindow);
            if (item && item->data(0, kPluginTreeTypeRole).isValid())
            {
                const int pType = item->data(0, kPluginTreeTypeRole).toInt();
                const int pId   = item->data(0, kPluginEntityIdRole).toInt();
                if (auto* contrib = MxPlugin::MxPluginHostImpl::instance().findTreeContributorForType(pType))
                {
                    if (contrib->buildContextMenu(1, pType, pId, &menu))
                    {
                        ThemeManager::applyMenuStyle(&menu);
                        menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                        return;
                    }
                }
            }
            if (item && m_motionWb && m_motionWb->buildMotionTreeContextMenu(item, &menu))
            {
                ThemeManager::applyMenuStyle(&menu);
                menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                return;
            }

            const int specialFolder = item ? item->data(0, kTreeSpecialFolderRole).toInt() : 0;

            if (item && (item->data(0,kTreeRbeRole).isValid() ||
                         (!item->parent() && item->data(0,kTreeNodeIdRole).toUInt()==m_session.document.rootNodeId()) ||
                         item->data(0, kTreeFeatureIdRole).isValid() ||
                         item->data(0, kTreeDatumIdRole).isValid() || item->data(0, kTreeMateIdRole).isValid())) {
                menu.addAction(resIcon(QStringLiteral("BrowserTree/chongminmin.png")), QStringLiteral("重命名\tF2"),
                               this, [this, item] { renameGeometryTreeItem(item); });
            }

            auto makeSkResolver = [this](int si) -> TopoDS_Shape {
                if (si < 0 || si >= static_cast<int>(m_session.sketches.size())) return TopoDS_Shape();
                QString de;
                TopoDS_Shape fc = m_session.sketches[static_cast<std::size_t>(si)]->buildPlanarProfileFace(de);
                return !fc.IsNull() ? fc : m_session.sketches[static_cast<std::size_t>(si)]->buildCurveWireWorld(de);
            };

            // 0A. 参数化特征历史树子节点右键菜单（重编辑 / 抑制 / 回滚至此特征 / 恢复回滚 / 删除特征）
            if (item && item->data(0, kTreeFeatureIdRole).isValid())
            {
                const uint32_t fid = item->data(0, kTreeFeatureIdRole).toUInt();
                uint32_t ownerNode = 0;
                const auto* rec = m_session.document.findFeatureRecord(fid, &ownerNode);
                const auto* tl  = (ownerNode != 0) ? m_session.document.partTimeline(ownerNode) : nullptr;
                if (rec && tl)
                {
                    int featIndexOneBased = 1;
                    for (std::size_t i = 0; i < tl->features.size(); ++i)
                        if (tl->features[i].featureId == fid)
                            featIndexOneBased = static_cast<int>(i) + 1;

                    menu.addAction(resIcon(QStringLiteral("mSectionWindow/bianji3x.png")),
                                   QStringLiteral("编辑特征参数..."), this, [this, fid] {
                        if (m_hostWindow) openEditFeatureRecordPanel(m_hostWindow, fid);
                    });
                    menu.addAction(resIcon(rec->suppressed ? QStringLiteral("mSectionWindow/kaiyan@3x.png")
                                                           : QStringLiteral("mSectionWindow/biyan@3x.png")),
                                   rec->suppressed ? QStringLiteral("取消抑制此特征") : QStringLiteral("抑制此特征"),
                                   this, [this, fid, sup = !rec->suppressed, makeSkResolver] {
                        QString err;
                        if (!m_session.document.setFeatureSuppressedAndReplay(fid, sup, err, makeSkResolver))
                            m_session.log(QStringLiteral("[特征抑制提示] %1").arg(err));
                        m_session.notifyAllViewsChanged();
                    });
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("homepage/gengxin.png")),
                                   QStringLiteral("回滚模型历史至此特征"), this, [this, ownerNode, featIndexOneBased, makeSkResolver] {
                        QString err;
                        if (!m_session.document.rollbackPartToFeatureCount(ownerNode, featIndexOneBased, err, makeSkResolver))
                            m_session.log(QStringLiteral("[特征回滚提示] %1").arg(err));
                        m_session.notifyAllViewsChanged();
                    });
                    if (tl->rollbackCount >= 0)
                    {
                        menu.addAction(resIcon(QStringLiteral("BrowserTree/xianshiquanbu.png")),
                                       QStringLiteral("恢复历史回滚至末尾"), this, [this, ownerNode, makeSkResolver] {
                            QString err;
                            m_session.document.rollbackPartToFeatureCount(ownerNode, -1, err, makeSkResolver);
                            m_session.notifyAllViewsChanged();
                        });
                    }
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")),
                                   QStringLiteral("删除此特征并重算下游"), this, [this, fid, makeSkResolver] {
                        QString err;
                        if (!m_session.document.deleteFeatureAndReplay(fid, err, makeSkResolver))
                            m_session.log(QStringLiteral("[删除特征提示] %1").arg(err));
                        m_session.notifyAllViewsChanged();
                    });
                    ThemeManager::applyMenuStyle(&menu);
                    menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                    return;
                }
            }

            // 0B. “基准”文件夹或独立基准节点右键菜单
            if (specialFolder == 4 || (item && item->data(0, kTreeDatumIdRole).isValid()))
            {
                const uint32_t did = item ? item->data(0, kTreeDatumIdRole).toUInt() : 0;
                const auto* d = (did != 0) ? m_session.document.datum(did) : nullptr;
                if (d && d->kind == MxGeo::DatumKind::Plane && m_sketchWb)
                {
                    menu.addAction(resIcon(QStringLiteral("geometry/caotu.png")),
                                   QStringLiteral("在此基准面上新建二维草图"), this, [this, did] {
                        m_sketchWb->createNew2DSketchOnDatum(did, true);
                        if (m_hostWindow) m_hostWindow->switchToPage(QStringLiteral("草图"));
                        m_sketchWb->openInteractiveSketchPanel(false);
                    });
                    menu.addSeparator();
                }
                if (d && m_hostWindow)
                {
                    menu.addAction(resIcon(QStringLiteral("mSectionWindow/bianji3x.png")),
                                   QStringLiteral("编辑基准参数..."), this, [this, did] {
                        openEditDatumObjectPanel(m_hostWindow, did);
                    });
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")),
                                   QStringLiteral("删除此基准"), this, [this, did] {
                        if(!m_session.document.removeDatumObject(did)){
                            m_session.log("该基准仍用于装配配合，请先修改有关配合。");return;
                        }
                        refreshAssemblyTree();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    });
                    menu.addSeparator();
                }
                if (m_geoWb)
                {
                    menu.addAction(resIcon(QStringLiteral("homepage/jihepingmian3x.png")), QStringLiteral("新建基准平面..."), this, [this] { m_geoWb->openModelingCommandPanel(ModelingCommandKind::DatumPlane); });
                    menu.addAction(resIcon(QStringLiteral("geometry/zhongxian.png")),      QStringLiteral("新建基准轴..."),   this, [this] { m_geoWb->openModelingCommandPanel(ModelingCommandKind::DatumAxis); });
                    menu.addAction(resIcon(QStringLiteral("homepage/zuobiaoxi3x.png")),    QStringLiteral("新建基准坐标系..."), this, [this] { m_geoWb->openModelingCommandPanel(ModelingCommandKind::DatumCsys); });
                }
                ThemeManager::applyMenuStyle(&menu);
                menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                return;
            }

            // 0C. “装配配合”文件夹或配合约束节点右键菜单
            if (specialFolder == 5 || (item && item->data(0, kTreeMateIdRole).isValid()))
            {
                const uint32_t mid = item ? item->data(0, kTreeMateIdRole).toUInt() : 0;
                const auto* mate = (mid != 0) ? m_session.document.assemblyMate(mid) : nullptr;
                if (m_geoWb)
                {
                    menu.addAction(resIcon(QStringLiteral("Connector/duiqi.png")),
                                   QStringLiteral("新建装配配合定位..."), this, [this] {
                        m_geoWb->openModelingCommandPanel(ModelingCommandKind::AssemblyMate);
                    });
                }
                if (mate && m_hostWindow)
                {
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("mSectionWindow/bianji3x.png")),
                                   QStringLiteral("编辑配合参数..."), this, [this, mid] {
                        openEditAssemblyMatePanel(m_hostWindow, mid);
                    });
                    const auto modifyMate = [this, mid](bool flip) {
                        const auto* current = m_session.document.assemblyMate(mid);
                        if (!current) return;
                        const auto before = m_session.document.capturePositions();
                        if (flip) {
                            auto updated = *current;
                            updated.flipAlignment = !updated.flipAlignment;
                            QString error;
                            if (!m_session.document.updateAssemblyMate(mid, updated, error)) {
                                m_hostWindow->appendLog(error);
                                return;
                            }
                        } else if (!m_session.document.removeAssemblyMate(mid)) return;
                        const auto after = m_session.document.capturePositions();
                        const auto restore = [this](const MxGeo::AssemblyPositionSnapshot& state) {
                            m_session.document.restorePositions(state);
                            m_session.notifyAllViewsChanged();
                            refreshAssemblyTree();
                            MxRender::MxBgfxContext::instance().requestFrame();
                        };
                        m_session.undoStack.push(flip ? QStringLiteral("翻转装配方向") : QStringLiteral("删除装配配合"),
                            [restore, after] { restore(after); }, [restore, before] { restore(before); });
                    };
                    if(!mate->advanced() && mate->kind!=MxGeo::AssemblyMateKind::FixComponent && mate->kind!=MxGeo::AssemblyMateKind::PointCoincidence &&
                       mate->kind!=MxGeo::AssemblyMateKind::Perpendicular)
                        menu.addAction(resIcon(QStringLiteral("homepage/gengxin.png")),
                                   QStringLiteral("一键翻转对齐方向"), this, [modifyMate] { modifyMate(true); });
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")),
                                   QStringLiteral("删除此装配配合"), this, [modifyMate] { modifyMate(false); });
                }
                ThemeManager::applyMenuStyle(&menu);
                menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                return;
            }

            // 0C2. “材料”文件夹或工程材料子节点右键菜单
            if (specialFolder == 6 || (item && item->data(0, kTreeMaterialIdRole).isValid()))
            {
                const uint32_t matId = item ? item->data(0, kTreeMaterialIdRole).toUInt() : 0;
                const auto* mat = (matId != 0) ? m_session.document.findMaterialById(matId) : nullptr;
                menu.addAction(resIcon(QStringLiteral("BrowserTree/cailiao3x.png")),
                               QStringLiteral("打开材料管理面板..."), this, [this, matId] {
                    if (m_hostWindow) m_hostWindow->openMaterialManagerPanel(matId);
                });
                menu.addAction(resIcon(QStringLiteral("homepage/xinjian.png")),
                               QStringLiteral("新建自定义材料..."), this, [this] {
                    if (!m_hostWindow) return;
                    auto& mDoc = m_session.document;
                    const auto beforeSnap = mDoc.captureSnapshot();
                    int seq = static_cast<int>(mDoc.materials().size()) + 1;
                    QString cand = QStringLiteral("自定义材料_%1").arg(seq);
                    while (mDoc.findMaterialByName(cand) != nullptr)
                        cand = QStringLiteral("自定义材料_%1").arg(++seq);
                    MxGeo::CadMaterialInfo fresh;
                    fresh.materialId = 0;
                    fresh.name = cand;
                    fresh.category = QStringLiteral("自定义材料");
                    fresh.fromCadExplicit = true;
                    const uint32_t newId = mDoc.upsertProjectMaterial(fresh);
                    if (newId != 0)
                    {
                        const auto afterSnap = mDoc.captureSnapshot();
                        m_session.undoStack.push(
                            QStringLiteral("新建工程材料: %1").arg(cand),
                            [this, afterSnap] {
                                m_session.document.restoreSnapshot(afterSnap);
                                if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                refreshAssemblyTree();
                            },
                            [this, beforeSnap] {
                                m_session.document.restoreSnapshot(beforeSnap);
                                if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                refreshAssemblyTree();
                            });
                        if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                        refreshAssemblyTree();
                        selectMaterialById(newId);
                        m_hostWindow->openMaterialManagerPanel(newId);
                    }
                });
                menu.addAction(resIcon(QStringLiteral("BrowserTree/cailiao3x.png")),
                               QStringLiteral("从标准工程材料库载入..."), this, [this] {
                    if (!m_hostWindow) return;
                    const uint32_t newId = openStandardMaterialLibraryDialog(m_hostWindow);
                    if (newId != 0)
                    {
                        selectMaterialById(newId);
                        m_hostWindow->openMaterialManagerPanel(newId);
                    }
                });
                if (mat && m_hostWindow)
                {
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("mSectionWindow/bianji3x.png")),
                                   QStringLiteral("编辑此材料参数..."), this, [this, matId] {
                        m_hostWindow->openMaterialManagerPanel(matId);
                    });
                    std::vector<uint32_t> hitParts;
                    for (const auto& h : m_session.selectionState.selectedHits)
                    {
                        if (h.instanceNodeId != 0 &&
                            std::find(hitParts.begin(), hitParts.end(), h.instanceNodeId) == hitParts.end())
                            hitParts.push_back(h.instanceNodeId);
                    }
                    QAction* actAssign = menu.addAction(
                        resIcon(QStringLiteral("BrowserTree/jihe3x.png")),
                        QStringLiteral("赋给当前视口已选部件"), this, [this, matId, hitParts] {
                            if (hitParts.empty()) return;
                            const auto beforeSnap = m_session.document.captureSnapshot();
                            if (m_session.document.assignMaterialToNodes(matId, hitParts) > 0)
                            {
                                const auto afterSnap = m_session.document.captureSnapshot();
                                m_session.undoStack.push(
                                    QStringLiteral("指派部件材料"),
                                    [this, afterSnap] {
                                        m_session.document.restoreSnapshot(afterSnap);
                                        if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                        refreshAssemblyTree();
                                        m_session.notifyInspectorChanged();
                                    },
                                    [this, beforeSnap] {
                                        m_session.document.restoreSnapshot(beforeSnap);
                                        if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                        refreshAssemblyTree();
                                        m_session.notifyInspectorChanged();
                                    });
                                if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                refreshAssemblyTree();
                                m_session.notifyInspectorChanged();
                            }
                        });
                    actAssign->setEnabled(!hitParts.empty());

                    menu.addAction(resIcon(QStringLiteral("BrowserTree/cailiao3x.png")),
                                   QStringLiteral("复制此材料"), this, [this, matId] {
                        const auto* cur = m_session.document.findMaterialById(matId);
                        if (!cur) return;
                        const auto beforeSnap = m_session.document.captureSnapshot();
                        int seq = 1;
                        QString cloneName = QStringLiteral("%1_副本").arg(cur->name);
                        while (m_session.document.findMaterialByName(cloneName) != nullptr)
                            cloneName = QStringLiteral("%1_副本%2").arg(cur->name).arg(++seq);
                        MxGeo::CadMaterialInfo copy = *cur;
                        copy.materialId = 0;
                        copy.name = cloneName;
                        const uint32_t newId = m_session.document.upsertProjectMaterial(copy);
                        if (newId != 0)
                        {
                            const auto afterSnap = m_session.document.captureSnapshot();
                            m_session.undoStack.push(
                                QStringLiteral("复制工程材料: %1").arg(cloneName),
                                [this, afterSnap] {
                                    m_session.document.restoreSnapshot(afterSnap);
                                    if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                    refreshAssemblyTree();
                                },
                                [this, beforeSnap] {
                                    m_session.document.restoreSnapshot(beforeSnap);
                                    if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                    refreshAssemblyTree();
                                });
                            if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                            refreshAssemblyTree();
                            selectMaterialById(newId);
                        }
                    });

                    QAction* actDel = menu.addAction(
                        resIcon(QStringLiteral("BrowserTree/shanchu.png")),
                        QStringLiteral("删除此材料"), this, [this, matId] {
                            const auto beforeSnap = m_session.document.captureSnapshot();
                            if (m_session.document.removeProjectMaterial(matId))
                            {
                                const auto afterSnap = m_session.document.captureSnapshot();
                                m_session.undoStack.push(
                                    QStringLiteral("删除工程材料"),
                                    [this, afterSnap] {
                                        m_session.document.restoreSnapshot(afterSnap);
                                        if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                        refreshAssemblyTree();
                                        m_session.notifyInspectorChanged();
                                    },
                                    [this, beforeSnap] {
                                        m_session.document.restoreSnapshot(beforeSnap);
                                        if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                        refreshAssemblyTree();
                                        m_session.notifyInspectorChanged();
                                    });
                                if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                refreshAssemblyTree();
                                m_session.notifyInspectorChanged();
                            }
                        });
                    actDel->setEnabled(m_session.document.materials().size() > 1);
                }
                ThemeManager::applyMenuStyle(&menu);
                menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                return;
            }

            // 0D. “部件”分组文件夹专属右键菜单（对齐原版部件组：一键生成运动体 / 按子装配合并建体 / 批量定义运动体 / 显示全部 / 清空部件）
            if (specialFolder == 1)
            {
                menu.addAction(resIcon(QStringLiteral("BrowserTree/xianshiquanbu.png")), QStringLiteral("显示全部部件"), this, [this] {
                    m_session.document.showAllNodes();
                    refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
                if (m_motionWb)
                {
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("xuanzequanbu.png")), QStringLiteral("一键生成全部运动体"), this, [this] {
                        m_motionWb->createBodiesOneKey(false);
                    });
                    menu.addAction(resIcon(QStringLiteral("Motion/bodyBatch.png")), QStringLiteral("按子装配合并生成运动体"), this, [this] {
                        m_motionWb->createBodiesOneKey(true);
                    });
                    menu.addAction(resIcon(QStringLiteral("Motion/movingBody.png")), QStringLiteral("批量定义运动体..."), this, [this] {
                        m_motionWb->openBodyBatchPanel();
                    });
                    menu.addAction(resIcon(QStringLiteral("Motion/joint_revolute.svg")), QStringLiteral("智能识别同轴配合运动副"), this, [this] {
                        m_motionWb->createCoaxialJointsOneKey(QStringLiteral("Revolute"));
                    });
                }
                if (m_hostWindow && m_session.document.totalLeafInstanceCount() > 0)
                {
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchusuoyou.png")), QStringLiteral("清空全部几何部件"), this, [this] {
                        m_hostWindow->clearAllGeometryModelsWithUndo();
                    });
                }
                ThemeManager::applyMenuStyle(&menu);
                menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                return;
            }
            if (specialFolder == 2 && m_sketchWb)
            {
                menu.addAction(resIcon(QStringLiteral("geometry/caotu.png")), QStringLiteral("新建二维草图 · XY 平面"), this, [this] {
                    m_sketchWb->createNew2DSketch(0, true);
                    if (m_hostWindow) m_hostWindow->switchToPage(QStringLiteral("草图"));
                    m_sketchWb->openInteractiveSketchPanel();
                });
                menu.addAction(resIcon(QStringLiteral("geometry/caotu.png")), QStringLiteral("新建二维草图 · XZ 平面"), this, [this] {
                    m_sketchWb->createNew2DSketch(1, true);
                    if (m_hostWindow) m_hostWindow->switchToPage(QStringLiteral("草图"));
                    m_sketchWb->openInteractiveSketchPanel();
                });
                menu.addAction(resIcon(QStringLiteral("geometry/caotu.png")), QStringLiteral("新建二维草图 · YZ 平面"), this, [this] {
                    m_sketchWb->createNew2DSketch(2, true);
                    if (m_hostWindow) m_hostWindow->switchToPage(QStringLiteral("草图"));
                    m_sketchWb->openInteractiveSketchPanel();
                });
                menu.addAction(resIcon(QStringLiteral("geometry/线连接_大@3x.png")), QStringLiteral("新建三维空间草图"), this, [this] {
                    m_sketchWb->createNew3DSpatialSketch();
                    if (m_hostWindow) m_hostWindow->switchToPage(QStringLiteral("草图"));
                    m_sketchWb->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawLine, false);
                    m_sketchWb->openInteractiveSketchPanel();
                });
                if (!m_session.sketches.empty())
                {
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchusuoyou.png")), QStringLiteral("清空全部草图"), this, [this] {
                        m_sketchWb->clearAllSketches();
                    });
                }
                ThemeManager::applyMenuStyle(&menu);
                menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                return;
            }

            // 2. 具体草图节点右键菜单
            if (item && item->data(0, kTreeSketchIdxRole).isValid() && m_sketchWb)
            {
                const int skIdx = item->data(0, kTreeSketchIdxRole).toInt();
                if (skIdx >= 0 && skIdx < static_cast<int>(m_session.sketches.size()))
                {
                    auto* skPtr = m_session.sketches[static_cast<std::size_t>(skIdx)].get();
                    menu.addAction(resIcon(QStringLiteral("geometry/caotu.png")), QStringLiteral("进入编辑此草图"), this, [this, skIdx] {
                        m_sketchWb->activateSketchByIndex(skIdx);
                        if (m_hostWindow) m_hostWindow->switchToPage(QStringLiteral("草图"));
                        m_sketchWb->orientCameraToActiveSketch();
                        m_sketchWb->openInteractiveSketchPanel(false);
                    });
                    menu.addAction(resIcon(skPtr->isVisible() ? QStringLiteral("mSectionWindow/biyan@3x.png")
                                                              : QStringLiteral("mSectionWindow/kaiyan@3x.png")),
                                   skPtr->isVisible() ? QStringLiteral("隐藏此草图") : QStringLiteral("显示此草图"),
                                   this, [this, skIdx] {
                        if (skIdx >= 0 && skIdx < static_cast<int>(m_session.sketches.size()))
                        {
                            auto* s = m_session.sketches[static_cast<std::size_t>(skIdx)].get();
                            if (s) s->setVisible(!s->isVisible());
                            refreshAssemblyTree();
                            MxRender::MxBgfxContext::instance().requestFrame();
                        }
                    });
                    if (!skPtr->is3DSketch())
                    {
                        menu.addAction(resIcon(QStringLiteral("caotu/yuan.png")), QStringLiteral("绘制圆"), this, [this, skIdx] {
                            m_sketchWb->activateSketchByIndex(skIdx);
                            if (m_hostWindow) m_hostWindow->switchToPage(QStringLiteral("草图"));
                            m_sketchWb->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawCircle, false);
                            m_sketchWb->openInteractiveSketchPanel();
                        });
                        menu.addAction(resIcon(QStringLiteral("caotu/xian.png")), QStringLiteral("绘制直线"), this, [this, skIdx] {
                            m_sketchWb->activateSketchByIndex(skIdx);
                            if (m_hostWindow) m_hostWindow->switchToPage(QStringLiteral("草图"));
                            m_sketchWb->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawLine, false);
                            m_sketchWb->openInteractiveSketchPanel();
                        });
                        menu.addSeparator();
                        menu.addAction(resIcon(QStringLiteral("geometry/拉伸_大@3x.png")), QStringLiteral("拉伸成体..."), this, [this, skIdx] {
                            m_sketchWb->activateSketchByIndex(skIdx);
                            m_sketchWb->openSketchFeaturePanel(0);
                        });
                        menu.addAction(resIcon(QStringLiteral("geometry/旋转_大@3x.png")), QStringLiteral("旋转成体..."), this, [this, skIdx] {
                            m_sketchWb->activateSketchByIndex(skIdx);
                            m_sketchWb->openSketchFeaturePanel(1);
                        });
                    }
                    else
                    {
                        menu.addSeparator();
                        menu.addAction(resIcon(QStringLiteral("geometry/扫掠_大@3x.png")), QStringLiteral("三维扫掠管路..."), this, [this, skIdx] {
                            m_sketchWb->activateSketchByIndex(skIdx);
                            m_sketchWb->openSketchFeaturePanel(2);
                        });
                    }
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/chongminmin.png")), QStringLiteral("重命名草图..."), this, [this, skIdx] {
                        if (skIdx < 0 || skIdx >= static_cast<int>(m_session.sketches.size())) return;
                        bool ok = false;
                        const QString nn = QInputDialog::getText(
                            m_hostWindow, QStringLiteral("重命名草图"), QStringLiteral("草图名称:"),
                            QLineEdit::Normal, m_session.sketches[static_cast<std::size_t>(skIdx)]->name(), &ok).trimmed();
                        if (ok && !nn.isEmpty())
                        {
                            m_session.sketches[static_cast<std::size_t>(skIdx)]->setName(nn);
                            refreshAssemblyTree();
                        }
                    });
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")), QStringLiteral("删除草图"), this, [this, skIdx] {
                        m_sketchWb->deleteSketchByIndex(skIdx);
                    });
                    ThemeManager::applyMenuStyle(&menu);
                    menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                    return;
                }
            }

            // 3. “网格与连接”文件夹或部件网格节点右键菜单（kTreeMeshProtoRole 存储单部件实例 nodeId）
            if ((specialFolder == 3 || (item && item->data(0, kTreeMeshProtoRole).isValid())) && m_meshWb)
            {
                const uint32_t meshNodeId = item ? item->data(0, kTreeMeshProtoRole).toUInt() : 0;
                uint32_t targetPartNodeId = (meshNodeId != 0) ? meshNodeId : currentSelectedNodeId();
                menu.addAction(resIcon(QStringLiteral("Mesh/ti.png")), QStringLiteral("打开网格划分面板..."), this, [this] {
                    if (m_geoWb) m_geoWb->openModelingCommandPanel(ModelingCommandKind::MeshGeneration);
                });
                menu.addAction(resIcon(QStringLiteral("Mesh/ti.png")), QStringLiteral("快速生成一阶四面体网格"), this, [this, targetPartNodeId] {
                    MxMesh::MeshSizingConfig cfg;
                    cfg.globalMaxSizeMm = m_meshWb->defaultMaxSizeMm();
                    cfg.globalMinSizeMm = m_meshWb->defaultMinSizeMm();
                    m_meshWb->meshSelectedPart(cfg, targetPartNodeId);
                });
                menu.addAction(resIcon(QStringLiteral("Mesh/changeOrder.png")), QStringLiteral("生成二阶曲边四面体网格 · Tet10"), this, [this, targetPartNodeId] {
                    MxMesh::MeshSizingConfig cfg;
                    cfg.globalMaxSizeMm = m_meshWb->defaultMaxSizeMm();
                    cfg.globalMinSizeMm = m_meshWb->defaultMinSizeMm();
                    cfg.elementOrder = MxMesh::MeshElementOrder::QuadraticSecondOrder;
                    m_meshWb->meshSelectedPart(cfg, targetPartNodeId);
                });
                menu.addAction(resIcon(QStringLiteral("Mesh/shengcheng.png")), QStringLiteral("全装配体并行剖分网格"), this, [this] {
                    MxMesh::MeshSizingConfig cfg;
                    cfg.globalMaxSizeMm = m_meshWb->defaultMaxSizeMm();
                    cfg.globalMinSizeMm = m_meshWb->defaultMinSizeMm();
                    m_meshWb->meshEntireAssemblyParallel(cfg);
                });
                menu.addSeparator();
                menu.addAction(resIcon(QStringLiteral("Mesh/meshSmooth.png")), QStringLiteral("单元质量光顺自愈"), this, [this] {
                    m_meshWb->autoFixSelectedPartPoorElements(0.32);
                });
                menu.addAction(resIcon(QStringLiteral("Mesh/check.png")), QStringLiteral("切换单元质量云图显示"), this, [this] {
                    const bool cur = m_session.primaryViewport
                        ? m_session.primaryViewport->renderSettings().meshQualityColorMode : false;
                    m_meshWb->setMeshQualityColorMode(!cur);
                });
                if (meshNodeId != 0)
                {
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")), QStringLiteral("删除此部件网格"), this, [this, meshNodeId] {
                        if (m_session.removeNodeMesh(meshNodeId))
                        {
                            m_session.notifyTreeChanged();
                            m_session.notifyInspectorChanged();
                            MxRender::MxBgfxContext::instance().requestFrame();
                        }
                    });
                }
                menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchusuoyou.png")), QStringLiteral("清空全部网格"),
                               m_meshWb, &MxMeshWorkbench::clearAllMeshes);
                ThemeManager::applyMenuStyle(&menu);
                menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                return;
            }

            // 4. 装配根节点 / 子装配 / 零件节点右键菜单
            const uint32_t nodeId = item ? item->data(0, kTreeNodeIdRole).toUInt() : m_session.document.rootNodeId();
            const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
            if(n && n->isSubAssembly) {
                menu.addAction("激活装配",this,[this,nodeId]{activateAssembly(nodeId);});
            }
            if(n && nodeId!=m_session.document.rootNodeId()) {
                if(!n->isSubAssembly) {
                    menu.addAction(AssemblyScope::fixation(m_session.document,nodeId)?"解除固定":"固定组件",
                        this,[this,nodeId]{toggleAssemblyFixation(nodeId);});
                    auto* dof=menu.addAction(m_session.document.assemblyFreedom(nodeId));
                    dof->setEnabled(false);
                    QMenu* mates=nullptr;
                    for(const auto& m:m_session.document.assemblyMates())
                        if(m.movingNodeId==nodeId || m.referenceNodeId==nodeId || m.thirdNodeId()==nodeId) {
                            if(!mates)mates=menu.addMenu("关联配合");
                            mates->addAction(m.name,this,[this,id=m.mateId]{openEditAssemblyMatePanel(m_hostWindow,id);});
                        }
                }
                menu.addAction("沿约束拖动",this,[this,nodeId] {
                    if(!m_geoWb)return;
                    selectNodeById(nodeId);m_session.selectionState.selectedHits.clear();
                    m_geoWb->setTransformGizmoEnabled(true);
                });
                menu.addAction("精确移动…",this,[this,nodeId] {
                    selectNodeById(nodeId);m_session.selectionState.selectedHits.clear();
                    openComponentPlacement(m_hostWindow);
                });
                QMenu* destinations=nullptr;
                for(const auto& p:m_session.document.nodes()) {
                    if(!p.isSubAssembly || p.nodeId==n->parentNodeId || AssemblyScope::contains(m_session.document,nodeId,p.nodeId))continue;
                    if(!destinations)destinations=menu.addMenu("移动到装配");
                    destinations->addAction(p.name,this,
                        [this,nodeId,pid=p.nodeId]{moveComponentToAssembly(nodeId,pid);});
                }
                menu.addSeparator();
            }
            if (!item || nodeId == m_session.document.rootNodeId())
            {
                if (m_hostWindow)
                {
                    menu.addAction(resIcon(QStringLiteral("homepage/xinjian.png")), QStringLiteral("新建空白工程"), m_hostWindow, &MxMainWindow::newEmptyProject);
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/moxing3x.png")), QStringLiteral("内置案例库..."), m_hostWindow, &MxMainWindow::openCaseLibraryDialog);
                    if (m_session.document.totalLeafInstanceCount() > 0)
                    {
                        menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchusuoyou.png")), QStringLiteral("清空全部几何部件"), m_hostWindow, &MxMainWindow::clearAllGeometryModelsWithUndo);
                    }
                    menu.addSeparator();
                }
                menu.addAction(resIcon(QStringLiteral("BrowserTree/xianshiquanbu.png")), QStringLiteral("展开全部树节点"), this, [this] {
                    if (m_assemblyTree) m_assemblyTree->expandAll();
                });
                menu.addAction(QStringLiteral("折叠二级分组节点"), this, [this] {
                    if (!m_assemblyTree || m_assemblyTree->topLevelItemCount() == 0) return;
                    QTreeWidgetItem* root = m_assemblyTree->topLevelItem(0);
                    for (int i = 0; i < root->childCount(); ++i)
                        root->child(i)->setExpanded(false);
                });
                if (m_motionWb)
                {
                    menu.addSeparator();
                    menu.addAction(resIcon(QStringLiteral("Motion/aircraftReport.png")), QStringLiteral("快速建模向导..."), this, [this] {
                        m_motionWb->openQuickModelingWizardPanel();
                    });
                    menu.addAction(resIcon(QStringLiteral("Motion/mp_circuit_check.svg")), QStringLiteral("全模型自由度与回路检查..."), this, [this] {
                        m_motionWb->showDiagnosticsDialog(-1);
                    });
                    menu.addAction(resIcon(QStringLiteral("Motion/mech_electro_import.png")), QStringLiteral("导入多体运动模型或算例包..."), this, [this] {
                        const QString p = QFileDialog::getOpenFileName(
                            m_hostWindow, QStringLiteral("导入多体运动模型或算例包"), QString(),
                            QStringLiteral("多体模型与算例包 (*.motion.json *.mxmotion *.zip *.json)"));
                        if (!p.isEmpty()) m_motionWb->importMotionModelFile(p);
                    });
                    menu.addAction(resIcon(QStringLiteral("Motion/mech_electro_export.png")), QStringLiteral("导出多体运动模型..."), this, [this] {
                        const QString p = QFileDialog::getSaveFileName(m_hostWindow, QStringLiteral("导出多体运动模型"), QStringLiteral("model.motion.json"), QStringLiteral("多体模型 (*.motion.json)"));
                        if (!p.isEmpty()) m_motionWb->exportMotionModelFile(p);
                    });
                }
                for (auto* contrib : MxPlugin::MxPluginHostImpl::instance().treeContributors())
                {
                    if (contrib)
                        contrib->extendModelRootContextMenu(1, &menu);
                }
                menu.addSeparator();
            }
            if (n && nodeId != m_session.document.rootNodeId())
            {
                menu.addAction(resIcon(n->visible ? QStringLiteral("mSectionWindow/biyan@3x.png")
                                                  : QStringLiteral("mSectionWindow/kaiyan@3x.png")),
                               n->visible ? QStringLiteral("隐藏所选部件") : QStringLiteral("显示所选部件"),
                               this, [this, nodeId] { toggleNodeVisibilityWithUndo(nodeId); });
                menu.addAction(resIcon(QStringLiteral("BrowserTree/xianshibujian.png")), QStringLiteral("仅显示所选 · 孤立显示"), this, [this, nodeId] {
                    m_session.document.isolateSubtree(nodeId);
                    refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
            }
            menu.addAction(resIcon(QStringLiteral("BrowserTree/xianshiquanbu.png")), QStringLiteral("显示全部部件"), this, [this] {
                m_session.document.showAllNodes();
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            if (n && !n->isSubAssembly)
            {
                menu.addAction(resIcon(QStringLiteral("CenterMainWindow/zishiyingshitu.png")), QStringLiteral("缩放定位到所选部件"), this, [this, nodeId] {
                    const auto* targetN = m_session.document.node(nodeId);
                    const auto* proto = targetN ? m_session.document.prototype(targetN->protoId) : nullptr;
                    if (targetN && proto && proto->localBounds.isValid() && m_session.primaryViewport)
                    {
                        const QMatrix4x4 wm = m_session.document.effectiveWorldMatrix(nodeId, m_session.currentExplosionFactor());
                        MxGeo::BBox3D wb;
                        wb.expandBox(proto->localBounds, wm);
                        m_session.primaryViewport->camera().fitBounds(wb);
                        MxRender::MxBgfxContext::instance().requestFrame();
                    }
                });
            }

            if (m_geoWb)
            {
                menu.addSeparator();
                auto* addFeatMenu = menu.addMenu(resIcon(QStringLiteral("geometry/立方体_大@3x.png")), QStringLiteral("新建设计特征"));
                ThemeManager::applyMenuStyle(addFeatMenu);
                addFeatMenu->addAction(resIcon(QStringLiteral("geometry/拉伸_大@3x.png")),   QStringLiteral("拉伸特征..."), this, [this] { m_geoWb->openModelingCommandPanel(ModelingCommandKind::Extrude); });
                addFeatMenu->addAction(resIcon(QStringLiteral("choice/yuanzhumian3x.png")),  QStringLiteral("孔特征..."),   this, [this] { m_geoWb->openModelingCommandPanel(ModelingCommandKind::Hole); });
                addFeatMenu->addAction(resIcon(QStringLiteral("geometry/立方体_大@3x.png")), QStringLiteral("立方体..."),   this, [this] { m_geoWb->openPrimitivePanel(MxGeo::PrimitiveKind::Box); });
                addFeatMenu->addAction(resIcon(QStringLiteral("geometry/圆柱体_大@3x.png")), QStringLiteral("圆柱体..."),   this, [this] { m_geoWb->openPrimitivePanel(MxGeo::PrimitiveKind::Cylinder); });
                addFeatMenu->addAction(resIcon(QStringLiteral("geometry/球体_小@3x.png")),   QStringLiteral("球体..."),     this, [this] { m_geoWb->openPrimitivePanel(MxGeo::PrimitiveKind::Sphere); });
                addFeatMenu->addAction(resIcon(QStringLiteral("geometry/圆锥_小@3x.png")),   QStringLiteral("圆锥体..."),   this, [this] { m_geoWb->openPrimitivePanel(MxGeo::PrimitiveKind::Cone); });

                auto* syncMenu = menu.addMenu(resIcon(QStringLiteral("geometry/调整圆角_大@3x.png")), QStringLiteral("无历史同步建模"));
                ThemeManager::applyMenuStyle(syncMenu);
                syncMenu->addAction(QStringLiteral("移动 / 拉出面..."), this, [this] { m_geoWb->openModelingCommandPanel(ModelingCommandKind::SyncPullFace); });
                syncMenu->addAction(QStringLiteral("删除面自动愈合..."), this, [this] { m_geoWb->openModelingCommandPanel(ModelingCommandKind::SyncDeleteFace); });
                syncMenu->addAction(QStringLiteral("无历史调整孔径..."), this, [this] { m_geoWb->openModelingCommandPanel(ModelingCommandKind::SyncResizeHole); });
            }

            menu.addAction(resIcon(QStringLiteral("BrowserTree/moxing3x.png")), QStringLiteral("新建子装配"), this, [this, nodeId, n] {
                const uint32_t pid = (n && n->isSubAssembly) ? nodeId : m_session.document.rootNodeId();
                const uint32_t created = m_session.document.createSubAssembly(pid, QStringLiteral("新建子装配"));
                refreshAssemblyTree();
                selectNodeById(created);
            });

            if (n && nodeId != m_session.document.rootNodeId())
            {
                menu.addSeparator();
                menu.addAction(resIcon(QStringLiteral("BrowserTree/chongminmin.png")), QStringLiteral("重命名\tF2"),
                               this, [this, item] { renameGeometryTreeItem(item); });
                if (!n->isSubAssembly)
                {
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/cailiao3x.png")), QStringLiteral("设置外观颜色..."), this, [this, nodeId] {
                        auto* mn = m_session.document.mutableNode(nodeId);
                        if (!mn) return;
                        const QColor chosen = QColorDialog::getColor(
                            m_session.document.effectiveNodeColor(nodeId), m_hostWindow, QStringLiteral("选择部件外观颜色"));
                        if (chosen.isValid())
                        {
                            mn->colorOverride = chosen;
                            m_session.notifyInspectorChanged();
                            MxRender::MxBgfxContext::instance().requestFrame();
                        }
                    });
                }
                {
                    auto* matMenu = menu.addMenu(resIcon(QStringLiteral("BrowserTree/cailiao3x.png")), QStringLiteral("指派工程材料"));
                    ThemeManager::applyMenuStyle(matMenu);
                    for (const auto& mat : m_session.document.materials())
                    {
                        QAction* act = matMenu->addAction(mat.name, this, [this, nodeId, mid = mat.materialId, mName = mat.name] {
                            const auto beforeSnap = m_session.document.captureSnapshot();
                            if (m_session.document.assignMaterialToNodes(mid, {nodeId}) > 0)
                            {
                                const auto afterSnap = m_session.document.captureSnapshot();
                                m_session.undoStack.push(
                                    QStringLiteral("指派材料: %1").arg(mName),
                                    [this, afterSnap] {
                                        m_session.document.restoreSnapshot(afterSnap);
                                        if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                        refreshAssemblyTree();
                                        m_session.notifyInspectorChanged();
                                    },
                                    [this, beforeSnap] {
                                        m_session.document.restoreSnapshot(beforeSnap);
                                        if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                        refreshAssemblyTree();
                                        m_session.notifyInspectorChanged();
                                    });
                                if (m_motionWb) m_motionWb->syncMaterialsFromAssemblyAndPropagate();
                                refreshAssemblyTree();
                                m_session.notifyInspectorChanged();
                            }
                        });
                        if (!n->isSubAssembly && n->material.materialId == mat.materialId)
                        {
                            act->setCheckable(true);
                            act->setChecked(true);
                        }
                    }
                    matMenu->addSeparator();
                    matMenu->addAction(resIcon(QStringLiteral("mSectionWindow/bianji3x.png")),
                                       QStringLiteral("管理工程材料..."), this, [this, nodeId] {
                        if (!m_hostWindow) return;
                        uint32_t focusId = 0;
                        if (const auto* nd = m_session.document.node(nodeId))
                            focusId = nd->material.materialId;
                        m_hostWindow->openMaterialManagerPanel(focusId);
                    });
                }
                if (!n->isSubAssembly)
                {
                    if (m_geoWb)
                    {
                        if (const auto* proto = m_session.document.prototype(n->protoId);
                            proto && proto->primitiveSpec.kind != MxGeo::PrimitiveKind::None)
                        {
                            menu.addAction(resIcon(QStringLiteral("mSectionWindow/bianji3x.png")),
                                           QStringLiteral("编辑参数化体素尺寸..."), this, [this, nodeId] {
                                m_geoWb->openEditPrimitivePanel(nodeId);
                            });
                        }
                        menu.addAction(resIcon(QStringLiteral("geometry/移动_小@3x.png")), QStringLiteral("开启三维移动与旋转手柄"), this, [this, nodeId] {
                            selectNodeById(nodeId);
                            m_geoWb->setTransformGizmoEnabled(true);
                        });
                    }
                }
            }

            menu.addSeparator();
            if (m_meshWb)
            {
                menu.addAction(resIcon(QStringLiteral("Mesh/ti.png")), QStringLiteral("在此部件生成四面体网格"), this, [this, nodeId] {
                    MxMesh::MeshSizingConfig cfg;
                    cfg.globalMaxSizeMm = m_meshWb->defaultMaxSizeMm();
                    cfg.globalMinSizeMm = m_meshWb->defaultMinSizeMm();
                    m_meshWb->meshSelectedPart(cfg, nodeId, false);
                });
                if (n && !n->isSubAssembly && m_session.resolveNodeMesh(nodeId) != nullptr)
                {
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")), QStringLiteral("删除此部件网格"), this, [this, nodeId] {
                        if (m_session.removeNodeMesh(nodeId))
                        {
                            m_session.notifyTreeChanged();
                            m_session.notifyInspectorChanged();
                            MxRender::MxBgfxContext::instance().requestFrame();
                        }
                    });
                }
            }
            if (m_motionWb)
            {
                menu.addAction(resIcon(QStringLiteral("Motion/movingBody.png")), QStringLiteral("设为活动运动体"), this, [this, nodeId] {
                    m_motionWb->createBodyFromPartNode(nodeId, true);
                });
                menu.addAction(resIcon(QStringLiteral("Motion/FixedDeputy.png")), QStringLiteral("设为固定运动体"), this, [this, nodeId] {
                    const int bid = m_motionWb->createBodyFromPartNode(nodeId, false);
                    if (bid >= 0)
                    {
                        QJsonObject row = m_motionWb->motionDocument().entity(QStringLiteral("bodies"), bid);
                        if (!row.isEmpty())
                        {
                            row[QStringLiteral("isFixed")] = true;
                            m_motionWb->upsertMotionEntityLive(QStringLiteral("bodies"), row, QStringLiteral("设为固定运动体"));
                        }
                        m_motionWb->openBodyEditorPanel(bid);
                    }
                });
                if (n && !n->isSubAssembly)
                {
                    const QString partName = n->name;
                    menu.addAction(resIcon(QStringLiteral("Motion/mnf.png")), QStringLiteral("创建自动柔性体 · 即时剖分体网格..."), this, [this, nodeId, partName] {
                        int boundBodyId = -1;
                        const auto& bindings = m_motionWb->motionDocument().bodyPartBindings;
                        for (auto it = bindings.cbegin(); it != bindings.cend(); ++it)
                        {
                            if (it.value().contains(static_cast<int>(nodeId)))
                            {
                                boundBodyId = it.key();
                                break;
                            }
                        }
                        if (boundBodyId < 0)
                            boundBodyId = m_motionWb->createBodyFromPartNode(nodeId, false);
                        if (boundBodyId >= 0)
                        {
                            const int fid = m_motionWb->createDefaultEntity(QStringLiteral("autoFlexBodies"), QString(), false);
                            QJsonObject fRow = m_motionWb->motionDocument().entity(QStringLiteral("autoFlexBodies"), fid);
                            fRow[QStringLiteral("targetBodyId")] = boundBodyId;
                            fRow[QStringLiteral("name")] = QStringLiteral("%1_自动柔性体").arg(partName);
                            const double recSz = m_motionWb->recommendAutoFlexElementSize(boundBodyId);
                            fRow[QStringLiteral("elementSize")] = recSz;
                            fRow[QStringLiteral("meshSize")]    = recSz;
                            m_motionWb->upsertMotionEntityLive(QStringLiteral("autoFlexBodies"), fRow, QStringLiteral("创建自动柔性体"));
                            m_motionWb->generateAndPreviewAutoFlexMesh(fid, true);
                            if (m_hostWindow)
                                m_hostWindow->switchToPage(QStringLiteral("柔性体"));
                            m_motionWb->openAutoFlexEditorPanel(fid);
                        }
                    });
                }
                menu.addAction(resIcon(QStringLiteral("xuanzequanbu.png")), QStringLiteral("一键生成全部运动体"), this, [this] {
                    m_motionWb->createBodiesOneKey(false);
                });
                menu.addAction(resIcon(QStringLiteral("Motion/joint_revolute.svg")), QStringLiteral("智能识别同轴配合运动副"), this, [this] {
                    m_motionWb->createCoaxialJointsOneKey(QStringLiteral("Revolute"));
                });
            }
            if (m_hostWindow)
            {
                menu.addSeparator();
                menu.addAction(resIcon(QStringLiteral("homepage/daochu3x.png")), QStringLiteral("导出此子树为 STEP..."), this, [this, nodeId] {
                    const QString p = QFileDialog::getSaveFileName(
                        m_hostWindow, QStringLiteral("导出子树 STEP"), QStringLiteral("subassembly.step"), QStringLiteral("STEP (*.step)"));
                    if (!p.isEmpty())
                        m_hostWindow->exportStepFile(p, nodeId);
                });
                if (n && nodeId != m_session.document.rootNodeId())
                {
                    std::vector<uint32_t> batchIds = selectedAssemblyNodeIds();
                    if (std::find(batchIds.begin(), batchIds.end(), nodeId) == batchIds.end())
                        batchIds = {nodeId};
                    const QString delTitle = (batchIds.size() > 1)
                        ? QStringLiteral("删除所选 %1 个部件或子装配").arg(batchIds.size())
                        : (n->isSubAssembly ? QStringLiteral("删除此子装配及下属部件")
                                            : QStringLiteral("删除此部件"));
                    menu.addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")), delTitle, this, [this, batchIds] {
                        if (m_hostWindow)
                            m_hostWindow->deleteAssemblyNodesWithUndo(batchIds);
                    });
                }
            }
            ThemeManager::applyMenuStyle(&menu);
            menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
        });

        return host;
    }

    QWidget* MxModelBrowserDock::buildViewSettingsPanel(QWidget* parent)
    {
        auto* scroll = new QScrollArea(parent);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        auto* host = new QWidget(scroll);
        host->setProperty("mxSurface", true);
        host->setAttribute(Qt::WA_StyledBackground, true);
        auto* lay = new QVBoxLayout(host);
        const int gap = UiMetrics::foldSideGap();
        lay->setContentsMargins(gap, gap, gap, gap);
        lay->setSpacing(gap);

        auto* stdSec = new FoldSection(QStringLiteral("标准视图"), host);
        auto addViewBtn = [this, stdSec](const QString& title, const QString& iconRel, MxRender::StandardView v) {
            auto* btn = new QPushButton(resIcon(iconRel), title, stdSec);
            btn->setObjectName(QStringLiteral("mxActionBtn"));
            btn->setFixedHeight(UiMetrics::controlHeight());
            btn->setToolTip(QStringLiteral("将活动视口切换至%1").arg(title));
            connect(btn, &QPushButton::clicked, this, [this, v] {
                if (m_session.activeViewport)
                    m_session.activeViewport->setStandardView(v);
            });
            stdSec->addRow(btn);
        };
        addViewBtn(QStringLiteral("等轴测视图"), QStringLiteral("CenterMainWindow/zhouceshitu.png"), MxRender::StandardView::Isometric);
        addViewBtn(QStringLiteral("前视图"),     QStringLiteral("CenterMainWindow/qianshitu.png"),   MxRender::StandardView::Front);
        addViewBtn(QStringLiteral("后视图"),     QStringLiteral("CenterMainWindow/houshitu.png"),    MxRender::StandardView::Back);
        addViewBtn(QStringLiteral("左视图"),     QStringLiteral("CenterMainWindow/zuoshitu.png"),    MxRender::StandardView::Left);
        addViewBtn(QStringLiteral("右视图"),     QStringLiteral("CenterMainWindow/youshitu.png"),    MxRender::StandardView::Right);
        addViewBtn(QStringLiteral("俯视图"),     QStringLiteral("CenterMainWindow/shangshitu.png"),  MxRender::StandardView::Top);
        addViewBtn(QStringLiteral("仰视图"),     QStringLiteral("CenterMainWindow/xiashitu.png"),    MxRender::StandardView::Bottom);
        lay->addWidget(stdSec);

        auto* dispSec = new FoldSection(QStringLiteral("视图显示设置"), host);
        m_viewPanelProjCombo = new QComboBox(dispSec);
        m_viewPanelProjCombo->setFixedHeight(UiMetrics::controlHeight());
        m_viewPanelProjCombo->addItem(QStringLiteral("正交投影"));
        m_viewPanelProjCombo->addItem(QStringLiteral("透视投影"));
        if (m_hostWindow)
        {
            m_viewPanelProjCombo->setCurrentIndex(m_hostWindow->isCameraOrthographic() ? 0 : 1);
            connect(m_viewPanelProjCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_hostWindow, [hw = m_hostWindow](int idx) {
                hw->setCameraOrthographic(idx == 0);
            });
        }

        auto* gridChk = new QCheckBox(QStringLiteral("显示基准平面网格"), dispSec);
        connect(gridChk, &QCheckBox::toggled, this, [this](bool on) {
            if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().showGroundGrid = on;
            if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().showGroundGrid = on;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        auto* triadChk = new QCheckBox(QStringLiteral("显示三维坐标轴"), dispSec);
        triadChk->setChecked(true);
        connect(triadChk, &QCheckBox::toggled, this, [this](bool on) {
            if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().showCoordTriad = on;
            if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().showCoordTriad = on;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        auto* logoChk = new QCheckBox(QStringLiteral("显示品牌标识"), dispSec);
        logoChk->setChecked(true);
        connect(logoChk, &QCheckBox::toggled, this, [this](bool on) {
            if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().showBrandLogo = on;
            if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().showBrandLogo = on;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        auto* openPrefBtn = new QPushButton(QStringLiteral("打开首选项与相机设置..."), dispSec);
        openPrefBtn->setObjectName(QStringLiteral("mxActionBtn"));
        openPrefBtn->setFixedHeight(UiMetrics::controlHeight());
        openPrefBtn->setToolTip(QStringLiteral("打开相机投影、界面主题与视口辅助元素设置对话框"));
        if (m_hostWindow)
            connect(openPrefBtn, &QPushButton::clicked, m_hostWindow, &MxMainWindow::openCameraAndDisplaySettingsDialog);

        dispSec->addRow(QStringLiteral("相机投影:"), m_viewPanelProjCombo);
        dispSec->addRow(gridChk);
        dispSec->addRow(triadChk);
        dispSec->addRow(logoChk);
        dispSec->addRow(openPrefBtn);
        lay->addWidget(dispSec);
        lay->addStretch(1);

        scroll->setWidget(host);
        return scroll;
    }

    void MxModelBrowserDock::handleSingleClickOnTreeItem(QTreeWidgetItem* current)
    {
        if (!current)
            return;

        // 当参数面板中有处于激活态的部件/运动体拾取控件（PartOnly）时，单击模型树几何零件或子装配节点直接派发给拾取器，不打断当前编辑面板
        const uint32_t pickCandNodeId = current->data(0, kTreeNodeIdRole).toUInt();
        if (pickCandNodeId > 0 &&
            MxUi::MxPickTargetHub::instance().hasActiveReceiver() &&
            MxUi::MxPickTargetHub::instance().activeFilter() == MxRender::PickFilterMode::PartOnly)
        {
            uint32_t leafNodeId = 0;
            std::function<void(uint32_t)> findFirstLeaf = [&](uint32_t nid) {
                if (leafNodeId != 0)
                    return;
                const MxGeo::AssemblyNode* nd = m_session.document.node(nid);
                if (!nd)
                    return;
                if (!nd->isSubAssembly && nd->protoId != 0)
                {
                    leafNodeId = nid;
                    return;
                }
                for (uint32_t cid : nd->childIds)
                    findFirstLeaf(cid);
            };
            findFirstLeaf(pickCandNodeId);
            if (leafNodeId > 0)
            {
                if (const MxGeo::AssemblyNode* leafNd = m_session.document.node(leafNodeId))
                {
                    MxGeo::SmartPickHit treeHit;
                    treeHit.instanceNodeId = leafNd->nodeId;
                    treeHit.protoId        = leafNd->protoId;
                    treeHit.topoKind       = MxGeo::TopoKind::Part;
                    treeHit.subShapeIndex  = 1;
                    const float explosionFactor = m_session.currentExplosionFactor();
                    treeHit.worldHitPoint       = m_session.document
                        .effectiveWorldMatrix(leafNd->nodeId, explosionFactor)
                        .map(QVector3D(0.0f, 0.0f, 0.0f));
                    if (MxUi::MxPickTargetHub::instance().dispatchViewportHit(
                            m_session.document, treeHit, explosionFactor))
                    {
                        return;
                    }
                }
            }
        }

        if (current->data(0, kPluginTreeTypeRole).isValid())
        {
            const int pType = current->data(0, kPluginTreeTypeRole).toInt();
            const int pId   = current->data(0, kPluginEntityIdRole).toInt();
            if (auto* contrib = MxPlugin::MxPluginHostImpl::instance().findTreeContributorForType(pType))
            {
                m_session.selectionState.selectedHits.clear();
                m_session.selectionState.selectedFinishedSketchIndex = -1;
                if (m_motionWb)
                    m_motionWb->notifyNonMotionTreeSelected();
                if (!contrib->associatedRibbonPage().isEmpty() && m_hostWindow)
                    m_hostWindow->switchToPage(contrib->associatedRibbonPage());
                if (contrib->onNodeSingleClicked(1, pType, pId))
                {
                    m_session.notifyInspectorChanged();
                    MxRender::MxBgfxContext::instance().requestFrame();
                    return;
                }
            }
        }

        if (m_motionWb && m_motionWb->handleMotionTreeItemClicked(current))
            return;

        // 切回几何/草图/网格树节点时，清理多体部件面与线框包围盒高亮并收起当前操作面板，同时隐藏多体三维符号
        m_session.selectionState.partSurfaceHighlights.clear();
        m_session.selectionState.partBoxHighlights.clear();
        m_session.selectionState.transientPointMarkers.clear();
        m_session.selectionState.transientDirectionMarkers.clear();
        if (m_hostWindow)
            m_hostWindow->unEditInfoWindow();
        if (m_motionWb)
            m_motionWb->notifyNonMotionTreeSelected();

        const int specialFolder = current->data(0, kTreeSpecialFolderRole).toInt();
        if (specialFolder == 6 || current->data(0, kTreeMaterialIdRole).isValid())
        {
            const uint32_t matId = current->data(0, kTreeMaterialIdRole).toUInt();
            m_session.selectionState.selectedHits.clear();
            if (m_hostWindow)
                m_hostWindow->openMaterialManagerPanel(matId);
            return;
        }
        if (specialFolder != 0)
        {
            m_session.selectionState.selectedFinishedSketchIndex = -1;
            if (m_hostWindow)
            {
                if(specialFolder==5)m_hostWindow->switchToPage("装配");
                else if ((specialFolder == 1 || specialFolder == 4) && m_hostWindow->currentTabText()!="装配")
                    m_hostWindow->switchToPage(QStringLiteral("几何"));
                else if (specialFolder == 2)
                    m_hostWindow->switchToPage(QStringLiteral("草图"));
                else if (specialFolder == 3)
                {
                    if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().showFiniteElementMesh = true;
                    if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().showFiniteElementMesh = true;
                    m_hostWindow->switchToPage(QStringLiteral("网格"));
                }
            }
            m_session.notifyInspectorChanged();
            MxRender::MxBgfxContext::instance().requestFrame();
            return;
        }

        const QVariant skVar = current->data(0, kTreeSketchIdxRole);
        if (skVar.isValid() && m_sketchWb)
        {
            const int skIdx = skVar.toInt();
            if (skIdx >= 0 && skIdx < static_cast<int>(m_session.sketches.size()))
            {
                auto* sk = m_session.sketches[static_cast<std::size_t>(skIdx)].get();
                if (sk && sk->isActiveInViewport())
                {
                    m_sketchWb->openInteractiveSketchPanel();
                }
                else if (sk)
                {
                    if (m_hostWindow)
                        m_hostWindow->switchToPage(QStringLiteral("草图"));
                    m_session.selectionState.selectedHits.clear();
                    m_session.selectionState.selectedFinishedSketchIndex = skIdx;
                    if (m_geoWb)
                        m_geoWb->syncTransformGizmoToSelection();
                    m_session.setStatus(QStringLiteral("已选中草图 %1，双击进入草图编辑，或直接点击拉伸与旋转建模").arg(sk->name()));
                    m_session.notifyInspectorChanged();
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            }
            return;
        }

        m_session.selectionState.selectedFinishedSketchIndex = -1;

        // 单击“网格与连接”子节点：开启三维有限元网格显示并在视口仅高亮该具体网格部件实例（双击进入网格参数面板）
        if (current->data(0, kTreeMeshProtoRole).isValid())
        {
            const uint32_t meshNodeId = current->data(0, kTreeMeshProtoRole).toUInt();
            if (m_session.primaryViewport)   m_session.primaryViewport->renderSettings().showFiniteElementMesh = true;
            if (m_session.secondaryViewport) m_session.secondaryViewport->renderSettings().showFiniteElementMesh = true;
            if (m_hostWindow)
                m_hostWindow->switchToPage(QStringLiteral("网格"));

            m_session.selectionState.selectedHits.clear();
            if (const auto* nd = m_session.document.node(meshNodeId); nd && !nd->isSubAssembly && nd->visible)
            {
                MxGeo::SmartPickHit partHit;
                partHit.instanceNodeId = nd->nodeId;
                partHit.protoId        = nd->protoId;
                partHit.topoKind       = MxGeo::TopoKind::Part;
                partHit.subShapeIndex  = 1;
                m_session.selectionState.selectedHits.push_back(partHit);
            }
            if (const auto* pm = m_session.resolveNodeMesh(meshNodeId))
            {
                m_session.setStatus(QStringLiteral("已选中有限元网格 %1：%2 节点，%3 四面体单元，双击打开网格剖分面板")
                    .arg(current->text(0))
                    .arg(pm->nodes.size())
                    .arg(pm->tets.size()));
            }
            m_session.notifyInspectorChanged();
            MxRender::MxBgfxContext::instance().requestFrame();
            return;
        }

        // 单击特征历史节点：高亮宿主零件并在状态栏显示特征信息（双击进入原位重编辑）
        if (current->data(0, kTreeFeatureIdRole).isValid())
        {
            const uint32_t fid = current->data(0, kTreeFeatureIdRole).toUInt();
            uint32_t ownerNode = 0;
            if (const auto* rec = m_session.document.findFeatureRecord(fid, &ownerNode))
            {
                if (const auto* n = m_session.document.node(ownerNode))
                {
                    m_session.selectionState.selectedHits.clear();
                    MxGeo::SmartPickHit partHit;
                    partHit.instanceNodeId = n->nodeId;
                    partHit.protoId        = n->protoId;
                    partHit.topoKind       = MxGeo::TopoKind::Part;
                    partHit.subShapeIndex  = 1;
                    m_session.selectionState.selectedHits.push_back(partHit);
                }
                m_session.setStatus(QStringLiteral("已选中特征 %1，双击编辑特征参数，右键可抑制或回滚").arg(rec->name));
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            }
            return;
        }

        // 单击部件节点：高亮三维部件并在参数栏展示几何/外观属性（双击进入体素/特征编辑）
        const uint32_t nodeId = current->data(0, kTreeNodeIdRole).toUInt();
        const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
        if(n && n->isSubAssembly)m_session.selectionState.selectedHits.clear();
        if (n && !n->isSubAssembly)
        {
            if (m_hostWindow && m_hostWindow->currentTabText()!="装配")
                m_hostWindow->switchToPage(QStringLiteral("几何"));
            m_session.selectionState.selectedHits.clear();
            MxGeo::SmartPickHit partHit;
            partHit.instanceNodeId = n->nodeId;
            partHit.protoId        = n->protoId;
            partHit.topoKind       = MxGeo::TopoKind::Part;
            partHit.subShapeIndex  = 1;
            m_session.selectionState.selectedHits.push_back(partHit);
            MxRender::MxBgfxContext::instance().requestFrame();
        }
        if (m_geoWb)
            m_geoWb->syncTransformGizmoToSelection();
        m_session.notifyInspectorChanged();
    }

    void MxModelBrowserDock::refreshAssemblyTree()
    {
        if (!m_assemblyTree)
            return;
        if (m_treeCallbackDepth > 0)
        {
            if (!m_deferredTreeRefreshPending)
            {
                m_deferredTreeRefreshPending = true;
                QTimer::singleShot(0, this, [this] {
                    m_deferredTreeRefreshPending = false;
                    refreshAssemblyTree();
                });
            }
            return;
        }
        const uint32_t prevSelected = currentSelectedNodeId();
        // 装配树刷新后保留顶层装配的折叠状态。搜索时仍展开命中的零件。
        QHash<uint32_t,QString> collapsed;
        const auto* previousRoot=m_assemblyTree->topLevelItem(0);
        const auto* nextRoot=m_session.document.node(m_session.document.rootNodeId());
        if(previousRoot && nextRoot && previousRoot->text(0)==nextRoot->name) {
            for(int f=0;f<previousRoot->childCount();++f) {
                const auto* folder=previousRoot->child(f);
                if(folder->data(0,kTreeSpecialFolderRole).toInt()!=1)continue;
                for(int i=0;i<folder->childCount();++i) {
                    const auto* child=folder->child(i);
                    if(child->childCount() && !child->isExpanded())
                        collapsed.insert(child->data(0,kTreeNodeIdRole).toUInt(),child->text(0));
                }
            }
        }
        QString prevMotionCol;
        int prevMotionId = -999;
        uint32_t prevMeshProto = 0;
        uint32_t prevMaterialId = 0;
        int prevPluginTreeType = 0;
        int prevPluginEntityId = -999;
        if (QTreeWidgetItem* cur = m_assemblyTree->currentItem())
        {
            prevMotionCol  = cur->data(0, MxMotionUi::kMotionTreeCollectionRole).toString();
            const QVariant mv = cur->data(0, MxMotionUi::kMotionTreeEntityIdRole);
            prevMotionId   = mv.isValid() ? mv.toInt() : -999;
            prevMeshProto  = cur->data(0, kTreeMeshProtoRole).toUInt();
            prevMaterialId = cur->data(0, kTreeMaterialIdRole).toUInt();
            if (cur->data(0, kPluginTreeTypeRole).isValid())
            {
                prevPluginTreeType = cur->data(0, kPluginTreeTypeRole).toInt();
                prevPluginEntityId = cur->data(0, kPluginEntityIdRole).toInt();
            }
        }
        m_syncingTree = true;
        m_lastMouseHandledItem = nullptr;
        m_assemblyTree->clear();

        const QString filter = m_treeSearchEdit ? m_treeSearchEdit->text().trimmed() : QString();
        const int filterType = m_treeFilterTypeCombo ? m_treeFilterTypeCombo->currentIndex() : 0;

        const MxGeo::AssemblyNode* rootNode = m_session.document.node(m_session.document.rootNodeId());
        const auto* level=m_session.document.node(m_session.selectionState.activeAssemblyId);
        if(!level || !level->isSubAssembly)m_session.selectionState.activeAssemblyId=0;
        auto* rootItem = new QTreeWidgetItem();
        rootItem->setText(0, rootNode ? rootNode->name : QStringLiteral("装配与多体工程-1"));
        rootItem->setIcon(0, resIcon(QStringLiteral("BrowserTree/moxing3x.png")));
        rootItem->setData(0, kTreeNodeIdRole, m_session.document.rootNodeId());
        rootItem->setData(0, kTreeNodeVisRole, true);
        m_assemblyTree->addTopLevelItem(rootItem);

        if (filterType == 0 || filterType == 1)
        {
            auto* partsFolder = new QTreeWidgetItem(rootItem);
            partsFolder->setText(0, QStringLiteral("部件"));
            partsFolder->setIcon(0, resIcon(QStringLiteral("BrowserTree/jihe3x.png")));
            partsFolder->setData(0, kTreeNodeIdRole, m_session.document.rootNodeId());
            partsFolder->setData(0, kTreeSpecialFolderRole, 1);
            if (rootNode)
            {
                std::vector<uint32_t> childIds = rootNode->childIds;
                const int sortMode = m_treeSortCombo ? m_treeSortCombo->currentIndex() : 0;
                if (sortMode == 1 || sortMode == 2)
                {
                    std::sort(childIds.begin(), childIds.end(), [this, sortMode](uint32_t a, uint32_t b) {
                        const auto* na = m_session.document.node(a);
                        const auto* nb = m_session.document.node(b);
                        const QString sa = na ? na->name : QString();
                        const QString sb = nb ? nb->name : QString();
                        return (sortMode == 1) ? (sa < sb) : (sa > sb);
                    });
                }
                for (uint32_t cid : childIds)
                    populateTreeNodeRecursive(cid, partsFolder, filter);
            }
            if(filter.isEmpty() && !collapsed.isEmpty()) {
                for(int i=0;i<partsFolder->childCount();++i) {
                    auto* child=partsFolder->child(i);
                    const auto key=child->data(0,kTreeNodeIdRole).toUInt();
                    if(collapsed.contains(key) && collapsed.value(key)==child->text(0))child->setExpanded(false);
                }
            }
            partsFolder->setExpanded(true);
        }

        if (filterType == 0 || filterType == 1)
        {
            auto* matFolder = new QTreeWidgetItem(rootItem);
            matFolder->setText(0, QStringLiteral("材料"));
            matFolder->setIcon(0, resIcon(QStringLiteral("BrowserTree/cailiao3x.png")));
            matFolder->setData(0, kTreeSpecialFolderRole, 6);

            std::vector<MxGeo::CadMaterialInfo> mats = m_session.document.materials();
            const int sortMode = m_treeSortCombo ? m_treeSortCombo->currentIndex() : 0;
            if (sortMode == 1 || sortMode == 2)
            {
                std::sort(mats.begin(), mats.end(), [sortMode](const MxGeo::CadMaterialInfo& a, const MxGeo::CadMaterialInfo& b) {
                    const int cmp = QString::localeAwareCompare(a.name, b.name);
                    return (sortMode == 1) ? (cmp < 0) : (cmp > 0);
                });
            }

            int shownMats = 0;
            int usedMats  = 0;
            for (const auto& mat : mats)
            {
                if (!filter.isEmpty() &&
                    !mat.name.contains(filter, Qt::CaseInsensitive) &&
                    !mat.category.contains(filter, Qt::CaseInsensitive))
                {
                    continue;
                }
                const int usedCnt = m_session.document.countLeafPartsUsingMaterial(mat.materialId);
                if (usedCnt > 0)
                    ++usedMats;

                auto* mItem = new QTreeWidgetItem(matFolder);
                mItem->setText(0, mat.name);
                mItem->setIcon(0, resIcon(QStringLiteral("BrowserTree/cailiao3x.png")));
                mItem->setData(0, kTreeMaterialIdRole, mat.materialId);
                if (usedCnt > 0)
                    mItem->setData(0, kTreeBadgeRole, QStringLiteral("%1件").arg(usedCnt));
                mItem->setToolTip(0, QStringLiteral("%1 · 类别 %2 · 密度 %3 kg/mm³ · 弹性模量 %4 MPa · 泊松比 %5")
                    .arg(mat.name, mat.category)
                    .arg(mat.densityKgPerMm3, 0, 'e', 2)
                    .arg(mat.youngModulusMPa, 0, 'f', 0)
                    .arg(mat.poissonRatio, 0, 'f', 3));
                ++shownMats;
            }
            if (shownMats > 0)
                matFolder->setData(0, kTreeBadgeRole, QString::number(shownMats));
            matFolder->setExpanded(!filter.isEmpty() || prevMaterialId != 0 || usedMats > 0);
        }

        if (filterType == 0 || filterType == 2)
        {
            auto* sketchFolder = new QTreeWidgetItem(rootItem);
            sketchFolder->setText(0, QStringLiteral("草图"));
            sketchFolder->setIcon(0, resIcon(QStringLiteral("geometry/caotu.png")));
            sketchFolder->setData(0, kTreeSpecialFolderRole, 2);

            for (int si = 0; si < static_cast<int>(m_session.sketches.size()); ++si)
            {
                const auto& sk = m_session.sketches[static_cast<std::size_t>(si)];
                if (!filter.isEmpty() && !sk->name().contains(filter, Qt::CaseInsensitive))
                    continue;
                auto* skItem = new QTreeWidgetItem(sketchFolder);
                const QString skLabel = (si == m_session.activeSketchIndex && sk->isActiveInViewport())
                    ? (sk->name() + QStringLiteral(" · 编辑中"))
                    : sk->name();
                skItem->setText(0, skLabel);
                skItem->setIcon(0, resIcon(sk->is3DSketch()
                    ? QStringLiteral("geometry/线连接_大@3x.png")
                    : QStringLiteral("geometry/caotu.png")));
                skItem->setData(0, kTreeSketchIdxRole, si);
                skItem->setData(0, kTreeIsLeafPartRole, true);
                skItem->setData(0, kTreeNodeVisRole, sk->isVisible());
            }
            sketchFolder->setExpanded(!m_session.sketches.empty());
        }

        if (filterType == 0)
        {
            auto* datumFolder = new QTreeWidgetItem(rootItem);
            datumFolder->setText(0, QStringLiteral("基准"));
            datumFolder->setIcon(0, resIcon(QStringLiteral("homepage/jihepingmian3x.png")));
            datumFolder->setData(0, kTreeSpecialFolderRole, 4);

            for (const auto& d : m_session.document.datums())
            {
                if (!filter.isEmpty() && !d.name.contains(filter, Qt::CaseInsensitive))
                    continue;
                auto* dItem = new QTreeWidgetItem(datumFolder);
                dItem->setText(0, d.name);
                dItem->setData(0, kTreeDatumIdRole, d.datumId);
                dItem->setData(0, kTreeIsLeafPartRole, true);
                dItem->setData(0, kTreeNodeVisRole, d.visible);
                const QString iconRel = (d.kind == MxGeo::DatumKind::Plane)
                    ? QStringLiteral("homepage/jihepingmian3x.png")
                    : (d.kind == MxGeo::DatumKind::Axis
                        ? QStringLiteral("geometry/zhongxian.png")
                        : QStringLiteral("homepage/zuobiaoxi3x.png"));
                dItem->setIcon(0, resIcon(iconRel));
            }
            datumFolder->setExpanded(!m_session.document.datums().empty());

            auto* mateFolder = new QTreeWidgetItem(rootItem);
            mateFolder->setText(0, QStringLiteral("装配配合"));
            mateFolder->setIcon(0, resIcon(QStringLiteral("Connector/duiqi.png")));
            mateFolder->setData(0, kTreeSpecialFolderRole, 5);

            for (const auto& m : m_session.document.assemblyMates())
            {
                if (!filter.isEmpty() && !m.name.contains(filter, Qt::CaseInsensitive))
                    continue;
                auto* mItem = new QTreeWidgetItem(mateFolder);
                mItem->setText(0, m.name);
                mItem->setIcon(0, resIcon(QStringLiteral("Connector/duiqi.png")));
                mItem->setData(0, kTreeMateIdRole, m.mateId);
                mItem->setData(0, kTreeIsLeafPartRole, true);
                mItem->setData(0, kTreeNodeVisRole, !m.suppressed);
                mItem->setData(0, kTreeBadgeRole, m.suppressed
                    ? QStringLiteral("已抑制")
                    : (m.satisfied ? QStringLiteral("已对齐") : QStringLiteral("过约束")));
                auto role=[&](uint32_t id,const QString& tag) {
                    if(const auto* n=m_session.document.node(id)) {
                        auto* r=new QTreeWidgetItem(mItem);
                        r->setText(0,n->name);
                        r->setData(0,kTreeBadgeRole,tag);
                        r->setData(0,kTreeNodeIdRole,id);
                        r->setIcon(0,resIcon("BrowserTree/jihe3x.png"));
                    }
                };
                role(m.movingNodeId,m.kind==MxGeo::AssemblyMateKind::FixComponent?"固定件":"移动件");
                if(m.referenceNodeId)role(m.referenceNodeId,"参考件");
                if(m.thirdNodeId())role(m.thirdNodeId(),m.kind==MxGeo::AssemblyMateKind::Symmetry?"对称面":"另一端");
            }
            mateFolder->setExpanded(!m_session.document.assemblyMates().empty());
        }

        if (filterType == 0 || filterType == 3)
        {
            auto* meshFolder = new QTreeWidgetItem(rootItem);
            meshFolder->setText(0, QStringLiteral("网格与连接"));
            meshFolder->setIcon(0, resIcon(QStringLiteral("BrowserTree/wangge3x.png")));
            meshFolder->setData(0, kTreeSpecialFolderRole, 3);

            int meshedNodeCount = 0;
            for (const auto& nd : m_session.document.nodes())
            {
                if (nd.isSubAssembly || nd.protoId == 0)
                    continue;
                const MxMesh::PartMeshData* pm = m_session.resolveNodeMesh(nd.nodeId);
                if (!pm || pm->isEmpty())
                    continue;
                ++meshedNodeCount;
                const QString cleanName = nd.name.isEmpty()
                    ? QStringLiteral("部件_%1").arg(nd.nodeId)
                    : nd.name;
                if (!filter.isEmpty() && !cleanName.contains(filter, Qt::CaseInsensitive))
                    continue;

                auto* mItem = new QTreeWidgetItem(meshFolder);
                mItem->setText(0, cleanName);
                mItem->setIcon(0, resIcon(QStringLiteral("BrowserTree/wangge3x.png")));
                mItem->setData(0, kTreeMeshProtoRole, nd.nodeId);

                for (const auto& rbe : pm->rbeSpiders)
                {
                    auto* rItem = new QTreeWidgetItem(mItem);
                    rItem->setData(0,kTreeRbeRole,rbe.id);
                    rItem->setText(0, rbe.name);
                    rItem->setIcon(0, resIcon(rbe.isRbe3 ? QStringLiteral("Connector/rouxinglianjie.png")
                                                         : QStringLiteral("Connector/gangxinglianjie.png")));
                }
                mItem->setExpanded(true);
            }
            meshFolder->setExpanded(meshedNodeCount > 0);
        }

        if ((filterType == 0 || filterType == 4) && m_motionWb)
        {
            const int sortMode = m_treeSortCombo ? m_treeSortCombo->currentIndex() : 0;
            m_motionWb->populateMotionTreeNodes(rootItem, filter, sortMode);

            auto& plugHost = MxPlugin::MxPluginHostImpl::instance();
            std::function<void(QTreeWidgetItem*, const MxPluginSdk::PluginTreeItemSpec&)> addPlugItem =
                [&](QTreeWidgetItem* parentIt, const MxPluginSdk::PluginTreeItemSpec& spec) {
                    auto* ch = new QTreeWidgetItem(parentIt);
                    ch->setText(0, spec.title);
                    if (!spec.iconPath.isEmpty())
                        ch->setIcon(0, plugHost.resolveIcon(spec.iconPath));
                    ch->setData(0, kPluginTreeTypeRole, spec.treeType);
                    ch->setData(0, kPluginEntityIdRole, spec.entityId);
                    if (spec.checkable)
                    {
                        ch->setData(0, kTreeIsLeafPartRole, true);
                        ch->setData(0, kTreeNodeVisRole, spec.checked);
                    }
                    if (!spec.badgeText.isEmpty())
                        ch->setData(0, kTreeBadgeRole, spec.badgeText);
                    if (!spec.warningText.isEmpty())
                        ch->setData(0, MxMotionUi::kMotionTreeWarnTextRole, spec.warningText);
                    if (!spec.tooltip.isEmpty())
                        ch->setToolTip(0, spec.tooltip);
                    for (const auto& sub : spec.children)
                        addPlugItem(ch, sub);
                    if (!spec.children.isEmpty())
                        ch->setExpanded(true);
                };

            for (const auto* contrib : plugHost.treeContributors())
            {
                if (!contrib)
                    continue;
                const auto folders = contrib->collectTreeFolders(1, filter, sortMode);
                for (const auto& fSpec : folders)
                {
                    if (fSpec.hideWhenEmpty && fSpec.items.isEmpty())
                        continue;
                    if (!filter.isEmpty() && fSpec.items.isEmpty())
                        continue;
                    auto* fItem = new QTreeWidgetItem(rootItem);
                    fItem->setText(0, fSpec.title);
                    if (!fSpec.iconPath.isEmpty())
                        fItem->setIcon(0, plugHost.resolveIcon(fSpec.iconPath));
                    fItem->setData(0, kPluginTreeTypeRole, fSpec.folderTreeType);
                    fItem->setData(0, kPluginEntityIdRole, -1);
                    const QString badge = !fSpec.badgeText.isEmpty()
                        ? fSpec.badgeText
                        : (!fSpec.items.isEmpty() ? QString::number(fSpec.items.size()) : QString());
                    if (!badge.isEmpty())
                        fItem->setData(0, kTreeBadgeRole, badge);
                    for (const auto& itSpec : fSpec.items)
                        addPlugItem(fItem, itSpec);
                    fItem->setExpanded(fSpec.defaultExpanded || !filter.isEmpty());
                }
            }
        }

        rootItem->setExpanded(true);
        m_syncingTree = false;

        if (prevPluginTreeType != 0)
            selectPluginTreeItem(prevPluginTreeType, prevPluginEntityId);
        else if (!prevMotionCol.isEmpty())
            selectMotionEntity(prevMotionCol, prevMotionId);
        else if (prevMeshProto != 0)
        {
            std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findMesh = [&](QTreeWidgetItem* it) -> QTreeWidgetItem* {
                if (!it) return nullptr;
                if (it->data(0, kTreeMeshProtoRole).toUInt() == prevMeshProto) return it;
                for (int i = 0; i < it->childCount(); ++i)
                    if (auto* f = findMesh(it->child(i))) return f;
                return nullptr;
            };
            for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
            {
                if (auto* f = findMesh(m_assemblyTree->topLevelItem(i)))
                {
                    m_syncingTree = true;
                    m_assemblyTree->setCurrentItem(f);
                    m_syncingTree = false;
                    break;
                }
            }
        }
        else if (prevMaterialId != 0)
            selectMaterialById(prevMaterialId);
        else if (prevSelected != 0)
            selectNodeById(prevSelected);
        else if (m_session.selectionState.selectedFinishedSketchIndex >= 0)
            selectSketchByIndex(m_session.selectionState.selectedFinishedSketchIndex);
    }

    void MxModelBrowserDock::selectMaterialById(uint32_t materialId)
    {
        if (!m_assemblyTree || materialId == 0)
            return;
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findMat = [&](QTreeWidgetItem* it) -> QTreeWidgetItem* {
            if (!it) return nullptr;
            if (it->data(0, kTreeMaterialIdRole).toUInt() == materialId) return it;
            for (int i = 0; i < it->childCount(); ++i)
                if (auto* f = findMat(it->child(i))) return f;
            return nullptr;
        };
        for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
        {
            if (auto* found = findMat(m_assemblyTree->topLevelItem(i)))
            {
                m_syncingTree = true;
                if (found->parent())
                    found->parent()->setExpanded(true);
                m_assemblyTree->setCurrentItem(found);
                m_syncingTree = false;
                return;
            }
        }
    }

    void MxModelBrowserDock::selectMotionEntity(const QString& collection, int entityId)
    {
        if (!m_assemblyTree || collection.isEmpty())
            return;
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findMot = [&](QTreeWidgetItem* item) -> QTreeWidgetItem* {
            if (!item) return nullptr;
            const QVariant mv = item->data(0, MxMotionUi::kMotionTreeEntityIdRole);
            if (item->data(0, MxMotionUi::kMotionTreeCollectionRole).toString() == collection &&
                (mv.isValid() ? mv.toInt() : -999) == entityId)
                return item;
            for (int i = 0; i < item->childCount(); ++i)
                if (QTreeWidgetItem* f = findMot(item->child(i))) return f;
            return nullptr;
        };
        for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
        {
            if (QTreeWidgetItem* found = findMot(m_assemblyTree->topLevelItem(i)))
            {
                m_syncingTree = true;
                m_assemblyTree->setCurrentItem(found);
                m_syncingTree = false;
                return;
            }
        }
    }

    bool MxModelBrowserDock::selectPluginTreeItem(int treeType, int entityId)
    {
        if (!m_assemblyTree || treeType <= 0)
            return false;
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findPlug = [&](QTreeWidgetItem* item) -> QTreeWidgetItem* {
            if (!item) return nullptr;
            if (item->data(0, kPluginTreeTypeRole).isValid() &&
                item->data(0, kPluginTreeTypeRole).toInt() == treeType &&
                item->data(0, kPluginEntityIdRole).toInt() == entityId)
            {
                return item;
            }
            for (int i = 0; i < item->childCount(); ++i)
                if (QTreeWidgetItem* f = findPlug(item->child(i))) return f;
            return nullptr;
        };
        for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
        {
            if (QTreeWidgetItem* found = findPlug(m_assemblyTree->topLevelItem(i)))
            {
                m_syncingTree = true;
                for (QTreeWidgetItem* p = found->parent(); p != nullptr; p = p->parent())
                    p->setExpanded(true);
                m_assemblyTree->setCurrentItem(found);
                m_syncingTree = false;
                return true;
            }
        }
        return false;
    }

    bool MxModelBrowserDock::updatePluginTreeItemInPlace(int treeType,
                                                         int entityId,
                                                         const QString& newTitle,
                                                         const QString& newBadge,
                                                         const QString& newWarning,
                                                         int checkedState)
    {
        if (!m_assemblyTree || treeType <= 0)
            return false;
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findPlug = [&](QTreeWidgetItem* item) -> QTreeWidgetItem* {
            if (!item) return nullptr;
            if (item->data(0, kPluginTreeTypeRole).isValid() &&
                item->data(0, kPluginTreeTypeRole).toInt() == treeType &&
                item->data(0, kPluginEntityIdRole).toInt() == entityId)
            {
                return item;
            }
            for (int i = 0; i < item->childCount(); ++i)
                if (QTreeWidgetItem* f = findPlug(item->child(i))) return f;
            return nullptr;
        };
        for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
        {
            if (QTreeWidgetItem* found = findPlug(m_assemblyTree->topLevelItem(i)))
            {
                if (!newTitle.isEmpty())
                    found->setText(0, newTitle);
                found->setData(0, kTreeBadgeRole, newBadge);
                found->setData(0, MxMotionUi::kMotionTreeWarnTextRole, newWarning);
                if (checkedState >= 0)
                    found->setData(0, kTreeNodeVisRole, checkedState != 0);
                if (m_assemblyTree->viewport())
                    m_assemblyTree->viewport()->update();
                return true;
            }
        }
        return false;
    }

    void MxModelBrowserDock::populateTreeNodeRecursive(uint32_t nodeId, QTreeWidgetItem* parentItem, const QString& filterText)
    {
        const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
        if (!n)
            return;

        auto* item = new QTreeWidgetItem();
        item->setText(0, n->name);
        item->setData(0, kTreeNodeIdRole, n->nodeId);
        item->setData(0, kTreeIsLeafPartRole, true);
        item->setData(0, kTreeNodeVisRole, m_session.document.isNodeEffectivelyVisible(n->nodeId));

        if (n->isSubAssembly)
        {
            item->setIcon(0, resIcon(QStringLiteral("BrowserTree/moxing3x.png")));
            item->setToolTip(0,"双击激活此装配。拖入部件可更改层级并保持世界位置。");
            if(nodeId==m_session.selectionState.activeAssemblyId)item->setData(0,kTreeBadgeRole,"当前装配");
        }
        else
        {
            if(AssemblyScope::fixation(m_session.document,nodeId))item->setData(0,kTreeBadgeRole,"已固定");
            const bool hasMesh = (m_session.resolveNodeMesh(n->nodeId) != nullptr);
            item->setIcon(0, resIcon(hasMesh ? QStringLiteral("BrowserTree/wangge3x.png")
                                             : QStringLiteral("BrowserTree/jihe3x.png")));
        }

        if (parentItem)
            parentItem->addChild(item);
        else
            m_assemblyTree->addTopLevelItem(item);

        std::vector<uint32_t> sortedChildren = n->childIds;
        const int sortMode = m_treeSortCombo ? m_treeSortCombo->currentIndex() : 0;
        if (sortMode == 1 || sortMode == 2)
        {
            std::sort(sortedChildren.begin(), sortedChildren.end(), [this, sortMode](uint32_t a, uint32_t b) {
                const auto* na = m_session.document.node(a);
                const auto* nb = m_session.document.node(b);
                const QString sa = na ? na->name : QString();
                const QString sb = nb ? nb->name : QString();
                return (sortMode == 1) ? (sa < sb) : (sa > sb);
            });
        }

        for (uint32_t cid : sortedChildren)
            populateTreeNodeRecursive(cid, item, filterText);

        // 在叶子部件下方挂载参数化特征历史树子节点（支持勾选抑制、双击重参、右键回滚）
        if (!n->isSubAssembly)
        {
            if (const auto* tl = m_session.document.partTimeline(n->nodeId); tl && !tl->features.empty())
            {
                for (std::size_t fi = 0; fi < tl->features.size(); ++fi)
                {
                    const auto& rec = tl->features[fi];
                    const bool rolledBack = (tl->rollbackCount >= 0 && static_cast<int>(fi) >= tl->rollbackCount);
                    auto* fItem = new QTreeWidgetItem(item);
                    fItem->setText(0, rec.name);
                    fItem->setIcon(0, resIcon(iconPathForFeatureKind(rec.kind)));
                    fItem->setData(0, kTreeFeatureIdRole, rec.featureId);
                    fItem->setData(0, kTreeIsLeafPartRole, true);
                    fItem->setData(0, kTreeNodeVisRole, !rec.suppressed && !rolledBack);
                    fItem->setData(0, kTreeBadgeRole, rolledBack
                        ? QStringLiteral("已回滚")
                        : (rec.suppressed ? QStringLiteral("已抑制") : QString()));
                }
            }
        }

        item->setExpanded(true);
        if (!filterText.isEmpty() && !n->isSubAssembly)
            item->setHidden(!n->name.contains(filterText, Qt::CaseInsensitive));
    }

    uint32_t MxModelBrowserDock::currentSelectedNodeId() const
    {
        if (!m_assemblyTree || !m_assemblyTree->currentItem())
            return 0;
        return m_assemblyTree->currentItem()->data(0, kTreeNodeIdRole).toUInt();
    }

    std::vector<uint32_t> MxModelBrowserDock::selectedAssemblyNodeIds() const
    {
        std::vector<uint32_t> ids;
        if (!m_assemblyTree)
            return ids;
        const uint32_t rootId = m_session.document.rootNodeId();
        for (QTreeWidgetItem* it : m_assemblyTree->selectedItems())
        {
            if (!it)
                continue;
            const uint32_t nid = it->data(0, kTreeNodeIdRole).toUInt();
            if (nid != 0 && nid != rootId && m_session.document.node(nid) &&
                std::find(ids.begin(), ids.end(), nid) == ids.end())
            {
                ids.push_back(nid);
            }
        }
        if (ids.empty() && m_assemblyTree->currentItem())
        {
            const uint32_t nid = m_assemblyTree->currentItem()->data(0, kTreeNodeIdRole).toUInt();
            if (nid != 0 && nid != rootId && m_session.document.node(nid))
                ids.push_back(nid);
        }
        return ids;
    }

    bool MxModelBrowserDock::deleteCurrentTreeSelection()
    {
        if (!m_assemblyTree)
            return false;
        QTreeWidgetItem* cur = m_assemblyTree->currentItem();
        if (!cur)
            return false;

        if (cur->data(0, kPluginTreeTypeRole).isValid())
        {
            const int pType = cur->data(0, kPluginTreeTypeRole).toInt();
            const int pId   = cur->data(0, kPluginEntityIdRole).toInt();
            if (auto* contrib = MxPlugin::MxPluginHostImpl::instance().findTreeContributorForType(pType))
            {
                if (contrib->onKeyShortcut(1, pType, pId, Qt::Key_Delete))
                    return true;
            }
        }

        if (m_motionWb && m_motionWb->handleMotionTreeKeyShortcut(cur, Qt::Key_Delete))
            return true;

        if (cur->data(0, kTreeFeatureIdRole).isValid())
        {
            const uint32_t fid = cur->data(0, kTreeFeatureIdRole).toUInt();
            const auto skResolver = [this](int si) -> TopoDS_Shape {
                if (si < 0 || si >= static_cast<int>(m_session.sketches.size())) return TopoDS_Shape();
                QString de;
                TopoDS_Shape fc = m_session.sketches[static_cast<std::size_t>(si)]->buildPlanarProfileFace(de);
                return !fc.IsNull() ? fc : m_session.sketches[static_cast<std::size_t>(si)]->buildCurveWireWorld(de);
            };
            QString err;
            if (!m_session.document.deleteFeatureAndReplay(fid, err, skResolver))
            {
                m_session.log(QStringLiteral("[删除特征提示] %1").arg(err));
                return false;
            }
            m_session.notifyAllViewsChanged();
            return true;
        }

        if (cur->data(0, kTreeDatumIdRole).isValid())
        {
            const uint32_t did = cur->data(0, kTreeDatumIdRole).toUInt();
            if (m_session.document.removeDatumObject(did))
            {
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
                return true;
            }
            m_session.log("该基准仍用于装配配合，请先修改有关配合。");
            return false;
        }

        if (cur->data(0, kTreeMateIdRole).isValid())
        {
            const uint32_t mid = cur->data(0, kTreeMateIdRole).toUInt();
            if (m_session.document.removeAssemblyMate(mid))
            {
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
                return true;
            }
            return false;
        }

        if (cur->data(0, kTreeSketchIdxRole).isValid() && m_sketchWb)
        {
            m_sketchWb->deleteSketchByIndex(cur->data(0, kTreeSketchIdxRole).toInt());
            return true;
        }

        if (cur->data(0, kTreeMeshProtoRole).isValid())
        {
            const uint32_t meshNodeId = cur->data(0, kTreeMeshProtoRole).toUInt();
            if (m_session.removeNodeMesh(meshNodeId))
            {
                m_session.notifyTreeChanged();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
                return true;
            }
            return false;
        }

        const std::vector<uint32_t> selNodes = selectedAssemblyNodeIds();
        if (!selNodes.empty() && m_hostWindow)
            return m_hostWindow->deleteAssemblyNodesWithUndo(selNodes);

        const int specialFolder = cur->data(0, kTreeSpecialFolderRole).toInt();
        const uint32_t curNodeId = cur->data(0, kTreeNodeIdRole).toUInt();
        if ((specialFolder == 1 || (curNodeId != 0 && curNodeId == m_session.document.rootNodeId())) && m_hostWindow)
            return m_hostWindow->clearAllGeometryModelsWithUndo();

        return false;
    }

    void MxModelBrowserDock::selectNodeById(uint32_t nodeId)
    {
        if (!m_assemblyTree || nodeId == 0)
            return;
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findRec = [&](QTreeWidgetItem* item) -> QTreeWidgetItem* {
            if (!item)
                return nullptr;
            if (item->data(0, kTreeNodeIdRole).toUInt() == nodeId && item->data(0, kTreeIsLeafPartRole).toBool())
                return item;
            for (int i = 0; i < item->childCount(); ++i)
            {
                if (QTreeWidgetItem* found = findRec(item->child(i)))
                    return found;
            }
            return nullptr;
        };

        for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
        {
            if (QTreeWidgetItem* found = findRec(m_assemblyTree->topLevelItem(i)))
            {
                m_syncingTree = true;
                m_assemblyTree->setCurrentItem(found);
                m_syncingTree = false;
                return;
            }
        }
    }

    void MxModelBrowserDock::selectSketchByIndex(int sketchIndex)
    {
        if (!m_assemblyTree || sketchIndex < 0)
            return;
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findSk = [&](QTreeWidgetItem* item) -> QTreeWidgetItem* {
            if (!item)
                return nullptr;
            if (item->data(0, kTreeSketchIdxRole).isValid() && item->data(0, kTreeSketchIdxRole).toInt() == sketchIndex)
                return item;
            for (int i = 0; i < item->childCount(); ++i)
            {
                if (QTreeWidgetItem* found = findSk(item->child(i)))
                    return found;
            }
            return nullptr;
        };
        for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
        {
            if (QTreeWidgetItem* found = findSk(m_assemblyTree->topLevelItem(i)))
            {
                m_syncingTree = true;
                m_assemblyTree->setCurrentItem(found);
                m_syncingTree = false;
                return;
            }
        }
    }
} // namespace MxUi
