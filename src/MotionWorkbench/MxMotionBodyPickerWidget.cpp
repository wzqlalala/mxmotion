#include "MotionWorkbench/MxMotionBodyPickerWidget.h"

#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "UiShell/MxParamWidgets.h"

#include "MotionUiHelpers.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mParamPanelBase.h"
#include "mUiMenu.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QScreen>
#include <QSignalBlocker>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QVBoxLayout>

#include <algorithm>

namespace MxMotionUi
{
    namespace
    {
        QHash<const QObject*, std::function<bool(int)>>& checklistTreePickRegistry()
        {
            static QHash<const QObject*, std::function<bool(int)>> s_reg;
            return s_reg;
        }

        QIcon makeTargetCrosshairIcon(const QColor& strokeCol)
        {
            QPixmap pm(16, 16);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            QPen pen(strokeCol, 1.4);
            pen.setCapStyle(Qt::RoundCap);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QRectF(3.2, 3.2, 9.6, 9.6));
            p.drawLine(QPointF(8.0, 1.0), QPointF(8.0, 4.4));
            p.drawLine(QPointF(8.0, 11.6), QPointF(8.0, 15.0));
            p.drawLine(QPointF(1.0, 8.0), QPointF(4.4, 8.0));
            p.drawLine(QPointF(11.6, 8.0), QPointF(15.0, 8.0));
            p.setPen(Qt::NoPen);
            p.setBrush(strokeCol);
            p.drawEllipse(QPointF(8.0, 8.0), 1.4, 1.4);
            return QIcon(pm);
        }

        QIcon makeQuickDotsIcon(const QColor& col)
        {
            QPixmap pm(12, 16);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            for (double y : {4.2, 8.0, 11.8})
                p.drawEllipse(QPointF(6.0, y), 1.35, 1.35);
            return QIcon(pm);
        }

        QIcon motionBodyIcon(bool fixedOrGround)
        {
            return QIcon(fixedOrGround
                ? QStringLiteral(":/mMainWidgets/Icon/Motion/FixedDeputy.png")
                : QStringLiteral(":/mMainWidgets/Icon/Motion/movingBody.png"));
        }

        // 窄侧栏防半字裁切下拉框：自动以整字边界 + "…" 右侧省略绘制当前构件名称
        class ElidedBodyComboBox final : public QComboBox
        {
        public:
            explicit ElidedBodyComboBox(QWidget* parent = nullptr)
                : QComboBox(parent)
            {
                setIconSize(QSize(13, 13));
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QStylePainter painter(this);
                painter.setRenderHint(QPainter::TextAntialiasing, true);
                QFont f(MxFunctions::UiMetrics::uiFontFamily());
                f.setPixelSize(MxFunctions::UiMetrics::bodyFontSize());
                f.setWeight(QFont::Normal);
                painter.setFont(f);
                painter.setPen(palette().color(QPalette::Text));
                QStyleOptionComboBox opt;
                initStyleOption(&opt);
                QString title = opt.currentText;
                const QIcon curIcon    = opt.currentIcon;
                opt.currentText.clear();
                opt.currentIcon = QIcon();
                painter.drawComplexControl(QStyle::CC_ComboBox, opt);

                QRect editRect = style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, this);
                editRect.adjust(2, 0, -1, 0);
                // 窄栏优先显示运动体名称。
                const auto& fm = painter.fontMetrics();
                const auto bodyName = currentData(Qt::UserRole + 2).toString();
                if (!bodyName.isEmpty() && fm.horizontalAdvance(title) > editRect.width())
                {
                    title = bodyName;
                }
                const int textWidth = fm.horizontalAdvance(title);
                        if (!curIcon.isNull() &&
                    editRect.width() >= iconSize().width() + 3 + textWidth)
                {
                    const QSize isz = iconSize();
                    const QRect iconRect(editRect.left(),
                                         editRect.center().y() - isz.height() / 2,
                                         isz.width(),
                                         isz.height());
                    curIcon.paint(&painter, iconRect, Qt::AlignCenter,
                                  isEnabled() ? QIcon::Normal : QIcon::Disabled);
                    editRect.setLeft(iconRect.right() + 3);
                }
                if (editRect.width() > 4 && !title.isEmpty())
                {
                    painter.setClipRect(editRect);
                    const QString elided = painter.fontMetrics().elidedText(title, Qt::ElideRight, editRect.width());
                    painter.drawText(editRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, elided);
                }
            }
        };

        std::vector<MxGeo::SmartPickHit> collectBodyPartHits(const MxMotionWorkbench* wb, int bid)
        {
            std::vector<MxGeo::SmartPickHit> out;
            if (!wb || bid < 0)
                return out;
            const auto* asmDoc = wb->hostBindings().assemblyDoc;
            const auto boundParts = wb->motionDocument().bodyPartBindings.value(bid);
            out.reserve(static_cast<std::size_t>(boundParts.size()));
            for (int pid : boundParts)
            {
                if (pid <= 0)
                    continue;
                const uint32_t nid = static_cast<uint32_t>(pid);
                MxGeo::SmartPickHit h;
                h.instanceNodeId = nid;
                h.topoKind       = MxGeo::TopoKind::Part;
                h.subShapeIndex  = 1;
                if (asmDoc)
                {
                    if (const auto* nd = asmDoc->node(nid))
                        h.protoId = nd->protoId;
                }
                out.push_back(h);
            }
            return out;
        }
    } // namespace

    MxMotionBodyPickerWidget::MxMotionBodyPickerWidget(MxMotionWorkbench* workbench,
                                                       BodyPickerRole role,
                                                       const QString& minusOneText,
                                                       int initialBodyId,
                                                       bool excludeFixed,
                                                       QWidget* parent)
        : QWidget(parent)
        , m_workbench(workbench)
        , m_role(role)
        , m_minusOneText(minusOneText)
        , m_excludeFixed(excludeFixed)
    {
        const int h = MxFunctions::UiMetrics::controlHeight();
        setMinimumWidth(0);
        setFixedHeight(h);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

        auto* lay = new QHBoxLayout(this);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(2);

        m_combo = new ElidedBodyComboBox(this);
        m_combo->setFixedHeight(h);
        MxMotionExt::makeComboCompactShrinkable(m_combo, 4);
        m_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_combo->installEventFilter(this);

        m_pickBtn = new QToolButton(this);
        m_pickBtn->setObjectName(QStringLiteral("mxBodyPickerPickBtn"));
        m_pickBtn->setCheckable(true);
        m_pickBtn->setFixedSize(24, h);
        m_pickBtn->setCursor(Qt::PointingHandCursor);
        m_pickBtn->setToolTip(QStringLiteral(
            "激活运动体拾取，动作体呈红色三维表面高亮，基本体呈蓝色三维表面高亮：\n"
            "• 直接点击三维视口零件选体，未建体零件支持自动建体\n"
            "• 直接点击左侧模型树 运动体 或 几何零件 节点选体"));

        m_menuBtn = new QToolButton(this);
        m_menuBtn->setObjectName(QStringLiteral("mxBodyPickerMoreBtn"));
        m_menuBtn->setFixedSize(16, h);
        m_menuBtn->setCursor(Qt::PointingHandCursor);
        m_menuBtn->setToolTip(QStringLiteral("更多选体方式：模糊搜索运动体/零件、视口居中定位、I↔J 配对体互换、设为大地/清空"));

        lay->addWidget(m_combo, 1);
        lay->addWidget(m_pickBtn, 0);
        lay->addWidget(m_menuBtn, 0);

        refreshCandidates(initialBodyId);
        applyVisualState(false);

        // 注册至全局拾取中枢：动作体=红、基本体=蓝、参考体=青绿，全程渲染真实三维实体表面（激活态强化饱和度并点亮特征边，零线框包围盒遮挡）
        MxUi::MxPickTargetHub::instance().registerHighlightContributor(
            this,
            [this]() -> MxUi::MxPickTargetHub::PickerHighlightSnapshot {
                MxUi::MxPickTargetHub::PickerHighlightSnapshot snap;
                snap.pickedTopoHits           = collectBodyPartHits(m_workbench, bodyId(-1));
                snap.inactiveTempColor        = roleInactiveSurfaceColor();
                snap.activeSurfaceColor       = roleActiveSurfaceColor();
                snap.activeEdgeColor          = roleActiveEdgeColor();
                snap.showTempTopoWhenInactive = true;
                snap.partAsRoleSurface        = true;
                snap.tempPartAsWireBox        = false;
                return snap;
            });

        connect(m_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
            const int curId = bodyId(-1);
            if (m_combo)
                m_combo->setToolTip(m_combo->currentText());
            MxUi::MxPickTargetHub::instance().syncViewportPickerHighlights();
            emit bodyIdChanged(curId);
        });

        connect(m_pickBtn, &QToolButton::clicked, this, [this](bool checked) {
            if (checked || !isPickActive())
                activatePick();
            else
                deactivatePick();
        });

        connect(m_menuBtn, &QToolButton::clicked, this, [this] {
            showQuickActionMenu();
        });
    }

    MxMotionBodyPickerWidget* MxMotionBodyPickerWidget::withRowLabel(const QString& label)
    {
        auto* row = static_cast<QHBoxLayout*>(layout());
        auto* title = new QLabel(label, this);
        title->setBuddy(m_combo);
        title->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
        row->insertWidget(0, title);
        row->insertSpacing(1, qMax(0, MxFunctions::UiMetrics::columnGap() - row->spacing()));
        return this;
    }

    MxMotionBodyPickerWidget::~MxMotionBodyPickerWidget()
    {
        if (MxUi::MxPickTargetHub::instance().isActiveOwner(this))
            MxUi::MxPickTargetHub::instance().deactivateReceiver(this);
        MxUi::MxPickTargetHub::instance().unregisterHighlightContributor(this);
    }

    int MxMotionBodyPickerWidget::bodyId(int fallback) const
    {
        if (!m_combo || !m_combo->currentData().isValid())
            return fallback;
        bool ok = false;
        const int v = m_combo->currentData().toInt(&ok);
        return ok ? v : fallback;
    }

    bool MxMotionBodyPickerWidget::setBodyId(int targetBodyId, bool emitSignal)
    {
        if (!m_combo)
            return false;
        int idx = m_combo->findData(targetBodyId);
        if (idx < 0)
        {
            refreshCandidates(targetBodyId);
            idx = m_combo->findData(targetBodyId);
        }
        if (idx < 0)
            return false;

        const bool changed = (m_combo->currentIndex() != idx);
        {
            QSignalBlocker blk(m_combo);
            m_combo->setCurrentIndex(idx);
            m_combo->setToolTip(m_combo->currentText());
        }
        MxUi::MxPickTargetHub::instance().syncViewportPickerHighlights();
        if (emitSignal && changed)
        {
            emit m_combo->currentIndexChanged(idx);
            emit bodyIdChanged(targetBodyId);
        }
        else if (emitSignal)
        {
            emit bodyIdChanged(targetBodyId);
        }
        return true;
    }

    void MxMotionBodyPickerWidget::refreshCandidates(int preserveOrSelectBodyId)
    {
        if (!m_combo)
            return;
        const int targetId = (preserveOrSelectBodyId == -999999) ? bodyId(-1) : preserveOrSelectBodyId;

        QSignalBlocker blk(m_combo);
        m_combo->clear();
        int listWidth = 0;
        if (!m_minusOneText.isEmpty())
        {
            const bool isGround = allowsGroundDefault();
            m_combo->addItem(motionBodyIcon(isGround), m_minusOneText, -1);
            m_combo->setItemData(0, m_minusOneText, Qt::ToolTipRole);
        }
        if (m_workbench)
        {
            const auto& doc = m_workbench->motionDocument();
            for (const auto& v : doc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject o = v.toObject();
                const int bid = o.value(QStringLiteral("id")).toInt(-1);
                const bool fixed = o.value(QStringLiteral("isFixed")).toBool(false);
                if (m_excludeFixed && fixed)
                    continue;
                const QString name = o.value(QStringLiteral("name")).toString(QStringLiteral("未命名运动体"));
                const int itemIdx = m_combo->count();
                const auto title = fixed ? name + QStringLiteral(" [固定]") : name;
                m_combo->addItem(motionBodyIcon(fixed), title, bid);
                m_combo->setItemData(itemIdx, title, Qt::ToolTipRole);
                if (fixed) m_combo->setItemData(itemIdx, name, Qt::UserRole + 1);
                m_combo->setItemData(itemIdx, name, Qt::UserRole + 2);
                listWidth = qMax(listWidth, m_combo->fontMetrics().horizontalAdvance(title));
            }
        }
        m_combo->view()->setMinimumWidth(qMin(500, listWidth + m_combo->iconSize().width() + 40));
        const int idx = m_combo->findData(targetId);
        if (idx >= 0)
            m_combo->setCurrentIndex(idx);
        else if (m_combo->count() > 0)
            m_combo->setCurrentIndex(0);
        m_combo->setToolTip(m_combo->currentText());
    }

    void MxMotionBodyPickerWidget::refreshSiblingPickersInPanel()
    {
        QWidget* panelRoot = nullptr;
        for (QWidget* cur = parentWidget(); cur != nullptr; cur = cur->parentWidget())
        {
            if (qobject_cast<MechMainWindow::mPanelBase*>(cur))
            {
                panelRoot = cur;
                break;
            }
            panelRoot = cur;
        }
        if (!panelRoot)
            return;
        const auto siblings = panelRoot->findChildren<MxMotionBodyPickerWidget*>();
        for (auto* sib : siblings)
        {
            if (sib && sib != this)
                sib->refreshCandidates();
        }
    }

    void MxMotionBodyPickerWidget::setComboObjectName(const QString& objName)
    {
        if (m_combo)
            m_combo->setObjectName(objName);
    }

    bool MxMotionBodyPickerWidget::isPickActive() const
    {
        return MxUi::MxPickTargetHub::instance().isActiveOwner(this);
    }

    void MxMotionBodyPickerWidget::activatePick()
    {
        applyVisualState(true);
        MxUi::MxPickTargetHub::instance().activateReceiver(
            this,
            [this](const MxGeo::MxAssemblyDocument& doc, const MxGeo::SmartPickHit& hit, float) -> bool {
                return handleViewportPartHit(doc, hit);
            },
            [this] {
                applyVisualState(false);
            },
            MxRender::PickFilterMode::PartOnly);
        emit pickerActivated();
    }

    void MxMotionBodyPickerWidget::deactivatePick()
    {
        if (isPickActive())
            MxUi::MxPickTargetHub::instance().deactivateReceiver(this);
        else
            applyVisualState(false);
    }

    bool MxMotionBodyPickerWidget::allowsGroundDefault() const noexcept
    {
        return m_minusOneText == QLatin1String("大地") ||
               m_minusOneText == QLatin1String("全局固定坐标");
    }

    void MxMotionBodyPickerWidget::setNextChainPicker(MxMotionBodyPickerWidget* nextPicker, bool chainEvenWhenNextValid)
    {
        m_nextChainPicker = nextPicker;
        m_chainEvenWhenNextValid = chainEvenWhenNextValid;
    }

    void MxMotionBodyPickerWidget::setPairedSwapPicker(MxMotionBodyPickerWidget* pairedPicker)
    {
        m_pairedSwapPicker = pairedPicker;
    }

    void MxMotionBodyPickerWidget::pairActionAndBase(MxMotionBodyPickerWidget* actionPicker,
                                                     MxMotionBodyPickerWidget* basePicker,
                                                     bool chainEvenWhenBaseValid)
    {
        if (!actionPicker || !basePicker)
            return;
        actionPicker->setPairedSwapPicker(basePicker);
        basePicker->setPairedSwapPicker(actionPicker);
        actionPicker->setNextChainPicker(basePicker, chainEvenWhenBaseValid);
    }

    bool MxMotionBodyPickerWidget::acceptPickedBodyId(int pickedBodyId, const QString& sourceLabel)
    {
        if (!m_workbench)
            return false;
        if (pickedBodyId >= 0)
        {
            const QJsonObject bObj = m_workbench->motionDocument().entity(QStringLiteral("bodies"), pickedBodyId);
            if (bObj.isEmpty())
                return false;
            if (m_excludeFixed && bObj.value(QStringLiteral("isFixed")).toBool(false))
            {
                if (m_workbench->hostBindings().setStatusBanner)
                {
                    m_workbench->hostBindings().setStatusBanner(
                        QStringLiteral("当前参数仅允许选择活动运动体，已忽略固定构件 %1")
                            .arg(bObj.value(QStringLiteral("name")).toString()));
                }
                return false;
            }
        }
        else if (m_minusOneText.isEmpty())
        {
            return false;
        }

        if (!setBodyId(pickedBodyId, true))
            return false;

        if (m_workbench->hostBindings().setStatusBanner && pickedBodyId >= 0)
        {
            const QString bName = m_workbench->motionDocument()
                .entity(QStringLiteral("bodies"), pickedBodyId)
                .value(QStringLiteral("name")).toString();
            const QString tag = sourceLabel.isEmpty() ? QStringLiteral("拾取") : sourceLabel;
            m_workbench->hostBindings().setStatusBanner(QStringLiteral("已通过%1选定运动体 %2").arg(tag, bName));
        }

        // 若存在未选定的下一跳配对运动体控件（如动作体 -> 基本体），自动推进激活焦点
        if (m_nextChainPicker && m_nextChainPicker->isVisible() && m_nextChainPicker->isEnabled())
        {
            const int nextCur = m_nextChainPicker->bodyId(-1);
            const bool needChain = (nextCur < 0 && !m_nextChainPicker->allowsGroundDefault()) ||
                                   (m_chainEvenWhenNextValid && (nextCur < 0 || nextCur == pickedBodyId));
            if (needChain)
                m_nextChainPicker->activatePick();
        }
        return true;
    }

    bool MxMotionBodyPickerWidget::handleViewportPartHit(const MxGeo::MxAssemblyDocument& doc,
                                                         const MxGeo::SmartPickHit& hit)
    {
        if (!m_workbench || !hit.isValid() || hit.instanceNodeId == 0)
            return false;

        int resolvedId = -1;
        const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(
            doc, m_workbench->motionDocument(), hit);
        if (seed.valid && seed.bodyId >= 0)
        {
            resolvedId = seed.bodyId;
        }
        else if (m_autoCreateFromPart)
        {
            const int createdBodyId = m_workbench->createBodyFromPartNode(hit.instanceNodeId, /*openPanel=*/false);
            if (createdBodyId >= 0)
            {
                refreshCandidates(createdBodyId);
                refreshSiblingPickersInPanel();
                resolvedId = createdBodyId;
            }
        }

        if (resolvedId < 0)
        {
            if (m_workbench->hostBindings().setStatusBanner)
            {
                const auto* nd = doc.node(hit.instanceNodeId);
                m_workbench->hostBindings().setStatusBanner(
                    QStringLiteral("零件 %1 尚未关联运动体，可在选体器菜单开启拾取未建体零件自动建体")
                        .arg(nd ? nd->name : QString::number(hit.instanceNodeId)));
            }
            return false;
        }

        if (!acceptPickedBodyId(resolvedId, QStringLiteral("三维拾取")))
            return false;

        emit bodyPickedFromScene(resolvedId, hit);
        return true;
    }

    bool MxMotionBodyPickerWidget::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_combo && event)
        {
            if (event->type() == QEvent::MouseButtonPress)
            {
                if (!isPickActive())
                    activatePick();
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    QColor MxMotionBodyPickerWidget::roleInactiveSurfaceColor() const
    {
        switch (m_role)
        {
        case BodyPickerRole::ActionPrimary: return QColor(242, 52, 52, 168);
        case BodyPickerRole::BaseSecondary: return QColor(36, 132, 255, 150);
        case BodyPickerRole::ReferenceAux:  return QColor(16, 185, 129, 156);
        }
        return QColor(242, 52, 52, 168);
    }

    QColor MxMotionBodyPickerWidget::roleActiveSurfaceColor() const
    {
        switch (m_role)
        {
        case BodyPickerRole::ActionPrimary: return QColor(255, 38, 38, 222);
        case BodyPickerRole::BaseSecondary: return QColor(16, 122, 255, 222);
        case BodyPickerRole::ReferenceAux:  return QColor(12, 204, 142, 222);
        }
        return QColor(255, 38, 38, 222);
    }

    QColor MxMotionBodyPickerWidget::roleActiveEdgeColor() const
    {
        switch (m_role)
        {
        case BodyPickerRole::ActionPrimary: return QColor(255, 132, 118);
        case BodyPickerRole::BaseSecondary: return QColor(116, 216, 255);
        case BodyPickerRole::ReferenceAux:  return QColor(96, 245, 192);
        }
        return QColor(255, 132, 118);
    }

    QString MxMotionBodyPickerWidget::roleAccentHex() const
    {
        switch (m_role)
        {
        case BodyPickerRole::ActionPrimary: return QStringLiteral("#E53935");
        case BodyPickerRole::BaseSecondary: return QStringLiteral("#1890FF");
        case BodyPickerRole::ReferenceAux:  return QStringLiteral("#0D9488");
        }
        return QStringLiteral("#E53935");
    }

    void MxMotionBodyPickerWidget::applyVisualState(bool active)
    {
        const QString borderHex = MxFunctions::UiPalette::borderHex();
        const QString surfHex   = MxFunctions::UiPalette::surfaceHex();
        const QString textHex   = MxFunctions::UiPalette::textHex();
        const QString mutedHex  = MxFunctions::UiPalette::mutedHex();
        const QString accentHex = roleAccentHex();
        const QColor  accentCol(accentHex);
        const QString activeBgRgba = QStringLiteral("rgba(%1,%2,%3,22)")
            .arg(accentCol.red()).arg(accentCol.green()).arg(accentCol.blue());

        if (m_combo)
        {
            const QString fontFam  = MxFunctions::UiMetrics::uiFontFamily();
            const int fontPx       = MxFunctions::UiMetrics::bodyFontSize();
            const QString dropRule = QStringLiteral(
                "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; width: 13px; border: none; }");
            if (active)
            {
                m_combo->setStyleSheet(QStringLiteral(
                    "QComboBox { font-family: '%2'; font-size: %3px; font-weight: 400;"
                    " border: 1px solid %4; border-left: 4px solid %4;"
                    " border-radius: 3px; background: %5; color: %1; padding-left: 3px; padding-right: 13px; }")
                    .arg(textHex, fontFam)
                    .arg(fontPx)
                    .arg(accentHex, activeBgRgba) + dropRule);
            }
            else
            {
                m_combo->setStyleSheet(QStringLiteral(
                    "QComboBox { font-family: '%5'; font-size: %6px; font-weight: 400;"
                    " border: 1px solid %1; border-left: 4px solid %2;"
                    " border-radius: 3px; background: %3; color: %4; padding-left: 3px; padding-right: 13px; }"
                    "QComboBox:hover { border-color: %2; border-left: 4px solid %2; }")
                    .arg(borderHex, accentHex, surfHex, textHex, fontFam)
                    .arg(fontPx) + dropRule);
            }
        }

        if (m_pickBtn)
        {
            QSignalBlocker blk(m_pickBtn);
            m_pickBtn->setChecked(active);
            m_pickBtn->setIcon(makeTargetCrosshairIcon(active ? QColor(255, 255, 255) : accentCol));
            m_pickBtn->setStyleSheet(QStringLiteral(
                "QToolButton { border: 1px solid %1; border-radius: 3px; background: %2; padding: 0px; }"
                "QToolButton:hover { border-color: %3; }"
                "QToolButton:checked { border: 1px solid %3; background: %3; }")
                .arg(active ? accentHex : borderHex, surfHex, accentHex));
        }

        if (m_menuBtn)
        {
            m_menuBtn->setIcon(makeQuickDotsIcon(QColor(mutedHex)));
            m_menuBtn->setStyleSheet(QStringLiteral(
                "QToolButton { border: 1px solid %1; border-radius: 3px; background: %2; padding: 0px; }"
                "QToolButton:hover { border-color: #1890FF; }")
                .arg(borderHex, surfHex));
        }
    }

    void MxMotionBodyPickerWidget::focusCurrentBodyInViewport()
    {
        if (!m_workbench)
            return;
        const int bid = bodyId(-1);
        const auto& host = m_workbench->hostBindings();
        if (bid < 0 || !host.assemblyDoc || !host.primaryViewport)
            return;

        MxGeo::BBox3D box;
        for (int pid : m_workbench->motionDocument().bodyPartBindings.value(bid))
        {
            if (pid <= 0)
                continue;
            const uint32_t nid = static_cast<uint32_t>(pid);
            const auto* nd = host.assemblyDoc->node(nid);
            const auto* proto = nd ? host.assemblyDoc->prototype(nd->protoId) : nullptr;
            if (!nd || nd->isSubAssembly || !proto || !proto->localBounds.isValid())
                continue;
            box.expandBox(proto->localBounds, host.assemblyDoc->effectiveWorldMatrix(nid, 0.0f));
        }
        if (box.isValid())
        {
            const MxGeo::BBox3D savedScene = host.primaryViewport->camera().sceneBounds();
            host.primaryViewport->camera().fitBounds(box);
            if (savedScene.isValid())
                host.primaryViewport->camera().updateSceneBounds(savedScene);
            MxRender::MxBgfxContext::instance().requestFrame();
        }
    }

    void MxMotionBodyPickerWidget::openQuickSearchPopup()
    {
        if (!m_workbench)
            return;
        if (!isPickActive())
            activatePick();

        auto* popup = new QFrame(window(), Qt::Popup | Qt::FramelessWindowHint);
        popup->setAttribute(Qt::WA_DeleteOnClose, true);
        popup->setObjectName(QStringLiteral("mxBodyQuickSearchPopup"));
        popup->setStyleSheet(QStringLiteral(
            "QFrame#mxBodyQuickSearchPopup { background: %1; border: 1px solid %2; border-radius: 4px; }"
            "QLineEdit { border: 1px solid %2; border-radius: 3px; background: %3; color: %4; padding: 2px 6px; }"
            "QListWidget { border: 1px solid %2; border-radius: 3px; background: %3; color: %4; }")
            .arg(MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::borderHex(),
                 MxFunctions::UiPalette::surfaceHex(),
                 MxFunctions::UiPalette::textHex()));

        auto* vLay = new QVBoxLayout(popup);
        vLay->setContentsMargins(6, 6, 6, 6);
        vLay->setSpacing(4);

        auto* searchEdit = new QLineEdit(popup);
        searchEdit->setPlaceholderText(QStringLiteral("输入运动体名称或关联几何零件名筛选…"));
        searchEdit->setClearButtonEnabled(true);
        searchEdit->setFixedHeight(MxFunctions::UiMetrics::controlHeight());

        auto* listW = new QListWidget(popup);
        listW->setMinimumHeight(140);
        listW->setMaximumHeight(220);
        listW->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        vLay->addWidget(searchEdit);
        vLay->addWidget(listW, 1);

        struct CandidateRow
        {
            int bodyId = -1;
            QString displayText;
            QString searchBlob;
            bool fixed = false;
        };
        std::vector<CandidateRow> allRows;
        if (!m_minusOneText.isEmpty())
        {
            allRows.push_back({-1, m_minusOneText, m_minusOneText.toLower(), allowsGroundDefault()});
        }
        const auto& doc = m_workbench->motionDocument();
        const auto* asmDoc = m_workbench->hostBindings().assemblyDoc;
        for (const auto& bv : doc.collection(QStringLiteral("bodies")))
        {
            const QJsonObject bo = bv.toObject();
            const int bid = bo.value(QStringLiteral("id")).toInt(-1);
            const bool fixed = bo.value(QStringLiteral("isFixed")).toBool(false);
            if (m_excludeFixed && fixed)
                continue;
            const QString bName = bo.value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(bid + 1));
            const double massKg = bo.value(QStringLiteral("mass")).toDouble(0.0);
            const auto parts = doc.bodyPartBindings.value(bid);
            QStringList partNames;
            if (asmDoc)
            {
                for (int pid : parts)
                {
                    if (pid > 0)
                    {
                        if (const auto* nd = asmDoc->node(static_cast<uint32_t>(pid)))
                            partNames.push_back(nd->name);
                    }
                }
            }
            QString disp = bName;
            if (fixed)
                disp += QStringLiteral(" [固定]");
            disp += QStringLiteral(" · %1件 · %2 kg").arg(parts.size()).arg(massKg, 0, 'g', 3);
            const QString blob = (bName + QLatin1Char(' ') + partNames.join(QLatin1Char(' ')) +
                                  QStringLiteral(" #%1").arg(bid)).toLower();
            allRows.push_back({bid, disp, blob, fixed});
        }

        const int curSelected = bodyId(-1);
        auto rebuildFiltered = [listW, allRows, curSelected](const QString& kw) {
            const QString needle = kw.trimmed().toLower();
            listW->clear();
            int selRow = 0;
            for (const auto& r : allRows)
            {
                if (!needle.isEmpty() && !r.searchBlob.contains(needle))
                    continue;
                auto* it = new QListWidgetItem(motionBodyIcon(r.fixed), r.displayText, listW);
                it->setData(Qt::UserRole, r.bodyId);
                if (r.bodyId == curSelected)
                    selRow = listW->count() - 1;
            }
            if (listW->count() > 0)
                listW->setCurrentRow(selRow);
        };
        rebuildFiltered(QString());

        connect(searchEdit, &QLineEdit::textChanged, popup, rebuildFiltered);
        connect(listW, &QListWidget::itemClicked, popup, [this, popup](QListWidgetItem* it) {
            if (!it)
                return;
            acceptPickedBodyId(it->data(Qt::UserRole).toInt(), QStringLiteral("快速搜索"));
            popup->close();
        });
        connect(searchEdit, &QLineEdit::returnPressed, popup, [this, listW, popup] {
            if (auto* it = listW->currentItem())
            {
                acceptPickedBodyId(it->data(Qt::UserRole).toInt(), QStringLiteral("快速搜索"));
                popup->close();
            }
        });

        const int popW = std::max(width(), 248);
        popup->resize(popW, 210);
        QPoint globalPos = mapToGlobal(QPoint(0, height() + 2));
        if (QScreen* scr = QApplication::screenAt(globalPos))
        {
            const QRect avail = scr->availableGeometry();
            if (globalPos.x() + popW > avail.right())
                globalPos.setX(std::max(avail.left(), avail.right() - popW));
            if (globalPos.y() + popup->height() > avail.bottom())
                globalPos.setY(mapToGlobal(QPoint(0, -popup->height() - 2)).y());
        }
        popup->move(globalPos);
        popup->show();
        searchEdit->setFocus(Qt::PopupFocusReason);
    }

    void MxMotionBodyPickerWidget::showQuickActionMenu()
    {
        MxFunctions::mUiMenu menu(this);

        QAction* actSearch = menu.addAction(QStringLiteral("按名称或关联几何零件搜索…"));
        connect(actSearch, &QAction::triggered, this, &MxMotionBodyPickerWidget::openQuickSearchPopup);

        QAction* actPick = menu.addAction(QStringLiteral("激活三维视口 / 模型树点选"));
        actPick->setCheckable(true);
        actPick->setChecked(isPickActive());
        connect(actPick, &QAction::triggered, this, [this](bool on) {
            if (on) activatePick();
            else    deactivatePick();
        });

        QAction* actAutoCreate = menu.addAction(QStringLiteral("拾取未建体零件时自动创建运动体"));
        actAutoCreate->setCheckable(true);
        actAutoCreate->setChecked(m_autoCreateFromPart);
        connect(actAutoCreate, &QAction::triggered, this, [this](bool on) {
            m_autoCreateFromPart = on;
        });

        menu.addSeparator();

        QAction* actFocus = menu.addAction(QStringLiteral("在三维视口居中定位该运动体"));
        actFocus->setEnabled(bodyId(-1) >= 0);
        connect(actFocus, &QAction::triggered, this, &MxMotionBodyPickerWidget::focusCurrentBodyInViewport);

        if (m_pairedSwapPicker)
        {
            QAction* actSwap = menu.addAction(QStringLiteral("与配对运动体互换 · I ↔ J"));
            const int myId   = bodyId(-1);
            const int peerId = m_pairedSwapPicker->bodyId(-1);
            const bool canSwap = (myId != peerId) &&
                                 (m_combo && m_combo->findData(peerId) >= 0) &&
                                 (m_pairedSwapPicker->comboBox() && m_pairedSwapPicker->comboBox()->findData(myId) >= 0);
            actSwap->setEnabled(canSwap);
            connect(actSwap, &QAction::triggered, this, [this, myId, peerId] {
                if (!m_pairedSwapPicker)
                    return;
                m_pairedSwapPicker->setBodyId(myId, false);
                setBodyId(peerId, true);
                emit m_pairedSwapPicker->bodyIdChanged(myId);
            });
        }

        if (!m_minusOneText.isEmpty())
        {
            menu.addSeparator();
            QAction* actReset = menu.addAction(QStringLiteral("设为 %1").arg(m_minusOneText));
            actReset->setEnabled(bodyId(-1) != -1);
            connect(actReset, &QAction::triggered, this, [this] {
                acceptPickedBodyId(-1, QStringLiteral("快捷重置"));
            });
        }

        menu.exec(m_menuBtn ? m_menuBtn->mapToGlobal(QPoint(0, m_menuBtn->height() + 2)) : QCursor::pos());
    }

    bool MxMotionBodyPickerWidget::tryDispatchTreeBodyPick(QObject* activeOwner, int pickedBodyId)
    {
        if (!activeOwner)
            return false;
        if (auto* singlePicker = qobject_cast<MxMotionBodyPickerWidget*>(activeOwner))
            return singlePicker->acceptPickedBodyId(pickedBodyId, QStringLiteral("模型树"));

        auto& reg = checklistTreePickRegistry();
        auto it = reg.find(activeOwner);
        if (it != reg.end() && it.value())
            return it.value()(pickedBodyId);
        return false;
    }

    QPushButton* MxMotionBodyPickerWidget::attachChecklistViewportPicker(
        MxMotionWorkbench* workbench,
        QListWidget* checklist,
        BodyPickerRole role,
        QWidget* buttonParent,
        std::function<void()> onChecklistMutated)
    {
        if (!workbench || !checklist)
            return nullptr;

        const QString accentHex = (role == BodyPickerRole::BaseSecondary)
            ? QStringLiteral("#1890FF")
            : (role == BodyPickerRole::ReferenceAux ? QStringLiteral("#0D9488") : QStringLiteral("#E53935"));
        const QColor inactiveSurfCol = (role == BodyPickerRole::BaseSecondary)
            ? QColor(36, 132, 255, 150)
            : (role == BodyPickerRole::ReferenceAux ? QColor(16, 185, 129, 156) : QColor(242, 52, 52, 168));
        const QColor activeSurfCol = (role == BodyPickerRole::BaseSecondary)
            ? QColor(16, 122, 255, 222)
            : (role == BodyPickerRole::ReferenceAux ? QColor(12, 204, 142, 222) : QColor(255, 38, 38, 222));
        const QColor activeEdgeCol = (role == BodyPickerRole::BaseSecondary)
            ? QColor(116, 216, 255)
            : (role == BodyPickerRole::ReferenceAux ? QColor(96, 245, 192) : QColor(255, 132, 118));

        auto* btn = new QPushButton(QStringLiteral("视口拾取"), buttonParent ? buttonParent : checklist->parentWidget());
        btn->setObjectName(QStringLiteral("mxChecklistBodyPickBtn"));
        btn->setProperty("mxBtnNoMinCap", true);
        btn->setCheckable(true);
        btn->setFixedHeight(24);
        btn->setMinimumWidth(56);
        btn->setToolTip(QStringLiteral("激活后可在三维视口或模型树连续点击零件与运动体，快速勾选或取消勾选列表项"));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { border: 1px solid %1; border-radius: 3px; color: %1; padding: 0 6px; min-width: 0px; font-weight: 600; }"
            "QPushButton:checked { border-color: %1; background: %1; color: #FFFFFF; }")
            .arg(accentHex));

        MxUi::MxPickTargetHub::instance().registerHighlightContributor(
            btn,
            [workbench, checklist, inactiveSurfCol, activeSurfCol, activeEdgeCol]() -> MxUi::MxPickTargetHub::PickerHighlightSnapshot {
                MxUi::MxPickTargetHub::PickerHighlightSnapshot snap;
                snap.inactiveTempColor        = inactiveSurfCol;
                snap.activeSurfaceColor       = activeSurfCol;
                snap.activeEdgeColor          = activeEdgeCol;
                snap.showTempTopoWhenInactive = true;
                snap.partAsRoleSurface        = true;
                snap.tempPartAsWireBox        = false;
                if (!checklist)
                    return snap;
                for (int i = 0; i < checklist->count(); ++i)
                {
                    const QListWidgetItem* it = checklist->item(i);
                    if (!it || it->checkState() != Qt::Checked)
                        continue;
                    const int itemBodyId = it->data(Qt::UserRole).isValid() ? it->data(Qt::UserRole).toInt() : -1;
                    const auto partHits  = collectBodyPartHits(workbench, itemBodyId);
                    snap.pickedTopoHits.insert(snap.pickedTopoHits.end(), partHits.begin(), partHits.end());
                }
                return snap;
            });

        auto toggleBodyInChecklist = [workbench, checklist, onChecklistMutated](int bid) -> bool {
            if (!checklist || bid < 0)
                return false;
            for (int i = 0; i < checklist->count(); ++i)
            {
                QListWidgetItem* it = checklist->item(i);
                const int itemBodyId = (it && it->data(Qt::UserRole).isValid()) ? it->data(Qt::UserRole).toInt() : -999;
                if (it && itemBodyId == bid)
                {
                    it->setCheckState(it->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
                    checklist->scrollToItem(it);
                    MxUi::MxPickTargetHub::instance().syncViewportPickerHighlights();
                    if (onChecklistMutated)
                        onChecklistMutated();
                    return true;
                }
            }
            Q_UNUSED(workbench);
            return false;
        };

        checklistTreePickRegistry().insert(btn, toggleBodyInChecklist);
        QObject::connect(btn, &QObject::destroyed, [btn] {
            checklistTreePickRegistry().remove(btn);
        });
        QObject::connect(checklist, &QListWidget::itemChanged, btn, [](QListWidgetItem*) {
            MxUi::MxPickTargetHub::instance().syncViewportPickerHighlights();
        });

        QObject::connect(btn, &QPushButton::clicked, btn, [=](bool checked) {
            if (!checked && MxUi::MxPickTargetHub::instance().isActiveOwner(btn))
            {
                MxUi::MxPickTargetHub::instance().deactivateReceiver(btn);
                return;
            }
            {
                QSignalBlocker blk(btn);
                btn->setChecked(true);
            }
            MxUi::MxPickTargetHub::instance().activateReceiver(
                btn,
                [=](const MxGeo::MxAssemblyDocument& doc, const MxGeo::SmartPickHit& hit, float) -> bool {
                    const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(
                        doc, workbench->motionDocument(), hit);
                    int targetBid = (seed.valid && seed.bodyId >= 0) ? seed.bodyId : -1;
                    if (targetBid < 0)
                    {
                        targetBid = workbench->createBodyFromPartNode(hit.instanceNodeId, false);
                        if (targetBid >= 0 && checklist)
                        {
                            const QJsonObject bo = workbench->motionDocument().entity(QStringLiteral("bodies"), targetBid);
                            auto* it = new QListWidgetItem(bo.value(QStringLiteral("name")).toString(), checklist);
                            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                            it->setCheckState(Qt::Unchecked);
                            it->setData(Qt::UserRole, targetBid);
                        }
                    }
                    return toggleBodyInChecklist(targetBid);
                },
                [btn] {
                    if (btn)
                    {
                        QSignalBlocker blk(btn);
                        btn->setChecked(false);
                    }
                },
                MxRender::PickFilterMode::PartOnly);
        });

        return btn;
    }
} // namespace MxMotionUi
