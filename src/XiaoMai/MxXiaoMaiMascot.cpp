#include "XiaoMai/MxXiaoMaiMascot.h"

#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mUiMenu.h"

#include <QContextMenuEvent>
#include <QCursor>
#include <QEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QTextDocument>
#include <QTextOption>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using MechMainWindow::ThemeManager;
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;
using MxFunctions::mUiMenu;

namespace MxXiaoMai
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
    } // namespace

    // =========================================================================
    // 1. 悬浮半透明气泡提示窗 (位于小迈头顶)
    // =========================================================================
    class MxXiaoMaiMascot::SpeechBubbleWidget final : public QWidget
    {
    public:
        explicit SpeechBubbleWidget(QWidget* parentWindow)
            : QWidget(parentWindow, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus)
        {
            setAttribute(Qt::WA_TranslucentBackground, true);
            setAttribute(Qt::WA_ShowWithoutActivating, true);
            setCursor(Qt::PointingHandCursor);
        }

        void setContent(const QString& text, XiaoMaiMood mood)
        {
            m_text = text;
            m_mood = mood;
            QFont f(UiMetrics::uiFontFamily());
            f.setPixelSize(UiMetrics::bodyFontSize());

            QTextDocument doc;
            doc.setDefaultFont(f);
            doc.setDocumentMargin(0.0);
            QTextOption opt;
            opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            doc.setDefaultTextOption(opt);

            constexpr int kMaxTextW = 272;
            doc.setTextWidth(kMaxTextW);
            doc.setPlainText(m_text);
            const int idealW = static_cast<int>(std::ceil(doc.idealWidth()));
            const int textW  = std::clamp(idealW, 98, kMaxTextW);
            doc.setTextWidth(textW);
            const int textH = static_cast<int>(std::ceil(doc.size().height()));
            resize(textW + 28, std::clamp(textH + 20, 40, 320) + 12);
            update();
        }

        std::function<void()> onClicked;

    protected:
        void mousePressEvent(QMouseEvent* event) override
        {
            if (event->button() == Qt::LeftButton && onClicked)
                onClicked();
            hide();
        }

        void paintEvent(QPaintEvent*) override
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);

            const bool dark = (UiPalette::theme() == UiPalette::Theme::Dark);
            const QRectF body(3, 3, width() - 6, height() - 13);
            const double cx = width() * 0.52;

            QPainterPath path;
            path.addRoundedRect(body, 8.0, 8.0);
            QPainterPath tail;
            tail.moveTo(cx - 6.5, body.bottom() - 1.0);
            tail.lineTo(cx, body.bottom() + 7.5);
            tail.lineTo(cx + 6.5, body.bottom() - 1.0);
            tail.closeSubpath();
            path = path.united(tail);

            p.save();
            p.translate(0, 2);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(15, 23, 42, dark ? 92 : 34));
            p.drawPath(path);
            p.restore();

            QColor fillCol = UiPalette::surface();
            fillCol.setAlpha(246);
            QColor rimCol = (m_mood == XiaoMaiMood::Alert)
                ? UiPalette::error()
                : UiPalette::primary();
            rimCol.setAlpha(dark ? 195 : 165);

            p.setPen(QPen(rimCol, 1.1));
            p.setBrush(fillCol);
            p.drawPath(path);

            QFont f(UiMetrics::uiFontFamily());
            f.setPixelSize(UiMetrics::bodyFontSize());
            p.setFont(f);
            p.setPen(UiPalette::text());
            p.drawText(body.adjusted(11, 7, -11, -7), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, m_text);
        }

    private:
        QString m_text;
        XiaoMaiMood m_mood = XiaoMaiMood::Idle;
    };

    // =========================================================================
    // 2. MxXiaoMaiFloatingDrawer 实现
    // =========================================================================
    MxXiaoMaiFloatingDrawer::MxXiaoMaiFloatingDrawer(QWidget* hostWindow)
        : QWidget(hostWindow, Qt::Tool | Qt::FramelessWindowHint)
    {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setMouseTracking(true);
        setMinimumSize(420, 490);
        resize(524, 710);

        m_rootLayout = new QVBoxLayout(this);
        m_rootLayout->setContentsMargins(8, 8, 8, 10);
        m_rootLayout->setSpacing(0);
    }

    void MxXiaoMaiFloatingDrawer::mountChatPanel(MxXiaoMaiChatPanel* panel)
    {
        if (!panel || m_chatPanel == panel)
            return;

        if (m_chatPanel)
            takeChatPanel();

        m_chatPanel = panel;
        m_chatPanel->setDockedPresentation(false);
        m_chatPanel->setParent(this);
        m_rootLayout->addWidget(m_chatPanel);
        m_chatPanel->show();
        if (QFrame* hdr = m_chatPanel->headerBandFrame())
            hdr->installEventFilter(this);
        m_chatPanel->rebalanceBubbleWidths();
        update();
    }

    MxXiaoMaiChatPanel* MxXiaoMaiFloatingDrawer::takeChatPanel()
    {
        if (!m_chatPanel)
            return nullptr;
        if (QFrame* hdr = m_chatPanel->headerBandFrame())
            hdr->removeEventFilter(this);
        m_rootLayout->removeWidget(m_chatPanel);
        MxXiaoMaiChatPanel* out = m_chatPanel;
        m_chatPanel = nullptr;
        return out;
    }

    void MxXiaoMaiFloatingDrawer::setWideMode(bool wide)
    {
        m_wideMode = wide;
        QRect avail(0, 0, 1920, 1080);
        if (QScreen* scr = QGuiApplication::screenAt(geometry().center()))
            avail = scr->availableGeometry();
        else if (QScreen* pri = QGuiApplication::primaryScreen())
            avail = pri->availableGeometry();

        const int targetW = std::min(wide ? 748 : 524, std::max(420, avail.width() - 36));
        const int targetH = std::min(wide ? 800 : 710, std::max(490, avail.height() - 42));
        resize(targetW, targetH);
        if (m_chatPanel)
        {
            m_chatPanel->setWidePresentation(wide);
            m_chatPanel->rebalanceBubbleWidths();
        }
    }

    Qt::Edges MxXiaoMaiFloatingDrawer::hitResizeEdges(const QPoint& localPos) const
    {
        constexpr int kGrip = 9;
        Qt::Edges edges;
        if (localPos.x() <= kGrip)             edges |= Qt::LeftEdge;
        else if (localPos.x() >= width() - kGrip)  edges |= Qt::RightEdge;
        if (localPos.y() <= kGrip)             edges |= Qt::TopEdge;
        else if (localPos.y() >= height() - kGrip) edges |= Qt::BottomEdge;
        return edges;
    }

    void MxXiaoMaiFloatingDrawer::updateResizeCursor(Qt::Edges edges)
    {
        if ((edges == (Qt::LeftEdge | Qt::TopEdge)) || (edges == (Qt::RightEdge | Qt::BottomEdge)))
            setCursor(Qt::SizeFDiagCursor);
        else if ((edges == (Qt::RightEdge | Qt::TopEdge)) || (edges == (Qt::LeftEdge | Qt::BottomEdge)))
            setCursor(Qt::SizeBDiagCursor);
        else if (edges & (Qt::LeftEdge | Qt::RightEdge))
            setCursor(Qt::SizeHorCursor);
        else if (edges & (Qt::TopEdge | Qt::BottomEdge))
            setCursor(Qt::SizeVerCursor);
        else
            unsetCursor();
    }

    bool MxXiaoMaiFloatingDrawer::eventFilter(QObject* watched, QEvent* event)
    {
        if (m_chatPanel && watched == m_chatPanel->headerBandFrame())
        {
            if (event->type() == QEvent::MouseButtonPress)
            {
                auto* me = static_cast<QMouseEvent*>(event);
                if (me->button() == Qt::LeftButton)
                {
                    m_headerDragging   = true;
                    m_dragStartGlobal  = me->globalPos();
                    m_windowStartGlobal = pos();
                    m_chatPanel->headerBandFrame()->setCursor(Qt::ClosedHandCursor);
                    return true;
                }
            }
            else if (event->type() == QEvent::MouseMove && m_headerDragging)
            {
                auto* me = static_cast<QMouseEvent*>(event);
                const QPoint delta = me->globalPos() - m_dragStartGlobal;
                if (delta.manhattanLength() >= 2)
                    m_userPositioned = true;
                QPoint next = m_windowStartGlobal + delta;
                if (QScreen* scr = QGuiApplication::screenAt(me->globalPos()))
                {
                    const QRect ag = scr->availableGeometry();
                    next.setX(std::clamp(next.x(), ag.left() - width() + 120, ag.right() - 120));
                    next.setY(std::clamp(next.y(), ag.top() - 6, ag.bottom() - 56));
                }
                move(next);
                return true;
            }
            else if (event->type() == QEvent::MouseButtonRelease && m_headerDragging)
            {
                m_headerDragging = false;
                if (m_chatPanel && m_chatPanel->headerBandFrame())
                    m_chatPanel->headerBandFrame()->unsetCursor();
                return true;
            }
            else if (event->type() == QEvent::MouseButtonDblClick)
            {
                setWideMode(!m_wideMode);
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void MxXiaoMaiFloatingDrawer::keyPressEvent(QKeyEvent* event)
    {
        if (event->key() == Qt::Key_Escape)
        {
            hide();
            if (onCloseRequested)
                onCloseRequested();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void MxXiaoMaiFloatingDrawer::mousePressEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton)
        {
            const Qt::Edges e = hitResizeEdges(event->pos());
            if (e != 0)
            {
                m_activeResizeEdges = e;
                m_resizePressGlobal = event->globalPos();
                m_resizePressGeom   = geometry();
                m_userPositioned    = true;
                event->accept();
                return;
            }
        }
        QWidget::mousePressEvent(event);
    }

    void MxXiaoMaiFloatingDrawer::mouseMoveEvent(QMouseEvent* event)
    {
        if (m_activeResizeEdges != 0)
        {
            const QPoint d = event->globalPos() - m_resizePressGlobal;
            QRect g = m_resizePressGeom;
            const int minW = minimumWidth();
            const int minH = minimumHeight();
            if (m_activeResizeEdges & Qt::LeftEdge)
                g.setLeft(std::min(m_resizePressGeom.right() - minW, m_resizePressGeom.left() + d.x()));
            if (m_activeResizeEdges & Qt::RightEdge)
                g.setRight(std::max(m_resizePressGeom.left() + minW, m_resizePressGeom.right() + d.x()));
            if (m_activeResizeEdges & Qt::TopEdge)
                g.setTop(std::min(m_resizePressGeom.bottom() - minH, m_resizePressGeom.top() + d.y()));
            if (m_activeResizeEdges & Qt::BottomEdge)
                g.setBottom(std::max(m_resizePressGeom.top() + minH, m_resizePressGeom.bottom() + d.y()));
            setGeometry(g);
            if (m_chatPanel)
                m_chatPanel->rebalanceBubbleWidths();
            event->accept();
            return;
        }
        updateResizeCursor(hitResizeEdges(event->pos()));
        QWidget::mouseMoveEvent(event);
    }

    void MxXiaoMaiFloatingDrawer::mouseReleaseEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton && m_activeResizeEdges != 0)
        {
            m_activeResizeEdges = Qt::Edges();
            updateResizeCursor(hitResizeEdges(event->pos()));
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void MxXiaoMaiFloatingDrawer::leaveEvent(QEvent* event)
    {
        if (m_activeResizeEdges == 0)
            unsetCursor();
        QWidget::leaveEvent(event);
    }

    void MxXiaoMaiFloatingDrawer::paintEvent(QPaintEvent*)
    {
        if (!m_chatPanel)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool dark = (UiPalette::theme() == UiPalette::Theme::Dark);
        const QRectF cardRect = QRectF(rect()).adjusted(8.0, 8.0, -8.0, -10.0);

        // 克制两层工程投影（绝不使用廉价彩色霓虹发光）
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 23, 42, dark ? 86 : 24));
        p.drawRoundedRect(cardRect.adjusted(-2.0, -1.0, 2.0, 4.0), 10.0, 10.0);
        p.setBrush(QColor(15, 23, 42, dark ? 52 : 14));
        p.drawRoundedRect(cardRect.adjusted(-4.0, -2.0, 4.0, 7.0), 12.0, 12.0);
    }

    // =========================================================================
    // 3. MxXiaoMaiMascot 6 关节骨骼悬浮角色实现
    // =========================================================================
    MxXiaoMaiMascot::MxXiaoMaiMascot(QWidget* hostWindow)
        : QWidget(hostWindow, Qt::Tool | Qt::FramelessWindowHint)
        , m_hostWindow(hostWindow)
    {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setFixedSize(124, 154);
        setCursor(Qt::PointingHandCursor);
        setToolTip(QStringLiteral("小迈全栈工程智能体\n左键：展开/收起对话 | 拖拽：左右冲刺移动\n双击：互动表情 | 右键：快捷建模分析与停靠切换 | F2：显隐"));

        m_avatarPixmap.load(QStringLiteral(":/Motion/XiaoMai/xiaomai_avatar.png"));
        m_blankFacePixmap.load(QStringLiteral(":/Motion/XiaoMai/xiaomai_avatar_blankface.png"));
        if (m_blankFacePixmap.isNull())
            m_blankFacePixmap = m_avatarPixmap;

        m_headPixmap.load(QStringLiteral(":/Motion/XiaoMai/xiaomai_head.png"));
        m_torsoPixmap.load(QStringLiteral(":/Motion/XiaoMai/xiaomai_torso.png"));
        m_armLPixmap.load(QStringLiteral(":/Motion/XiaoMai/xiaomai_arm_l.png"));
        m_armRPixmap.load(QStringLiteral(":/Motion/XiaoMai/xiaomai_arm_r.png"));
        m_legLPixmap.load(QStringLiteral(":/Motion/XiaoMai/xiaomai_leg_l.png"));
        m_legRPixmap.load(QStringLiteral(":/Motion/XiaoMai/xiaomai_leg_r.png"));

        m_bubble = new SpeechBubbleWidget(hostWindow);
        m_bubble->onClicked = [this] {
            if (onMascotClickedToggleChat) onMascotClickedToggleChat();
            else                           setFloatingChatOpen(true);
        };

        m_drawer = new MxXiaoMaiFloatingDrawer(hostWindow);

        m_animTimer = new QTimer(this);
        m_animTimer->setInterval(33); // 30 FPS 丝滑骨骼插值
        connect(m_animTimer, &QTimer::timeout, this, &MxXiaoMaiMascot::tickAnimation);
        m_animTimer->start();

        m_bubbleTimer = new QTimer(this);
        m_bubbleTimer->setSingleShot(true);
        connect(m_bubbleTimer, &QTimer::timeout, this, &MxXiaoMaiMascot::hideSpeechBubble);

        if (m_hostWindow)
            m_hostWindow->installEventFilter(this);

        hide();
    }

    MxXiaoMaiMascot::~MxXiaoMaiMascot()
    {
        if (m_animTimer)   m_animTimer->stop();
        if (m_bubbleTimer) m_bubbleTimer->stop();
        if (m_hostWindow)
            m_hostWindow->removeEventFilter(this);
    }

    void MxXiaoMaiMascot::setMood(XiaoMaiMood mood)
    {
        m_mood = mood;
        if (mood == XiaoMaiMood::Thinking)
        {
            m_activeAction   = XiaoMaiAction::ScanInspect;
            m_activeExpr     = XiaoMaiExpression::Thinking;
            m_actionDuration = 0.0;
        }
        else if (mood == XiaoMaiMood::Happy)
        {
            playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 2800);
        }
        else if (mood == XiaoMaiMood::Alert)
        {
            playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Alert, 3000);
        }
        else
        {
            m_activeAction   = XiaoMaiAction::Float;
            m_activeExpr     = XiaoMaiExpression::Normal;
            m_actionDuration = 0.0;
        }
        update();
    }

    void MxXiaoMaiMascot::playAction(XiaoMaiAction action, XiaoMaiExpression expr, int durationMs)
    {
        m_idleSec        = 0.0;
        m_activeAction   = action;
        m_activeExpr     = expr;
        m_actionElapsed  = 0.0;
        m_actionDuration = (durationMs > 0) ? (durationMs / 1000.0) : 0.0;

        if (action == XiaoMaiAction::CelebrateJump)
        {
            m_bounceVel = -8.2;
            spawnBurstParticles(14, true);
        }
        else if (action == XiaoMaiAction::WaveHello)
        {
            m_bounceVel = -5.4;
            spawnBurstParticles(6, false);
        }
        else if (action == XiaoMaiAction::SpinFlip)
        {
            m_bounceVel = -6.8;
            spawnBurstParticles(10, true);
        }
        else if (action == XiaoMaiAction::HeadNod)
        {
            m_bounceVel = -4.0;
        }
        update();
    }

    void MxXiaoMaiMascot::triggerExpression(XiaoMaiExpression expr, int durationMs)
    {
        playAction(XiaoMaiAction::Float, expr, durationMs);
    }

    void MxXiaoMaiMascot::syncThemeFromPalette()
    {
        if (m_drawer)
            m_drawer->update();
        if (m_bubble && m_bubble->isVisible())
            m_bubble->update();
        update();
    }

    void MxXiaoMaiMascot::showSpeechBubble(const QString& text, int durationMs)
    {
        if (!m_bubble || text.isEmpty() || !isVisible())
            return;
        m_bubble->setContent(text, m_mood);
        positionPopups();
        m_bubble->show();
        m_bubble->raise();
        if (durationMs > 0) m_bubbleTimer->start(durationMs);
        else                m_bubbleTimer->stop();
    }

    void MxXiaoMaiMascot::hideSpeechBubble()
    {
        if (m_bubble)
            m_bubble->hide();
    }

    void MxXiaoMaiMascot::setFloatingChatOpen(bool open)
    {
        if (!m_drawer || !m_drawer->chatPanel())
            return;
        m_idleSec = 0.0;
        if (open)
        {
            hideSpeechBubble();
            positionPopups();
            m_drawer->show();
            m_drawer->raise();
            m_drawer->chatPanel()->focusInput();
            m_drawer->chatPanel()->rebalanceBubbleWidths();
            playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Happy, 1600);
        }
        else
        {
            m_drawer->hide();
        }
    }

    bool MxXiaoMaiMascot::isFloatingChatOpen() const
    {
        return m_drawer && m_drawer->chatPanel() && m_drawer->isVisible();
    }

    void MxXiaoMaiMascot::setUserEnabled(bool enabled)
    {
        m_userEnabled = enabled;
        if (!m_userEnabled)
            m_wasChatOpenBeforeMinimize = false;
    }

    void MxXiaoMaiMascot::resetDefaultAnchor()
    {
        m_anchorFromRight  = 22;
        m_anchorFromBottom = 42;
        if (m_drawer)
            m_drawer->resetUserPosition();
        syncToHostGeometry();
    }

    void MxXiaoMaiMascot::syncToHostGeometry()
    {
        if (!m_hostWindow || !m_followHost)
            return;
        if (!m_hostWindow->isVisible() || m_hostWindow->isMinimized())
        {
            hideSpeechBubble();
            if (m_drawer) m_drawer->hide();
            return;
        }
        const QRect hg(m_hostWindow->mapToGlobal(QPoint(0, 0)), m_hostWindow->size());
        if (hg.width() < 260 || hg.height() < 220)
            return;

        const int minX = hg.left() + 12;
        const int maxX = std::max(minX, hg.right() - width() - 12);
        const int minY = hg.top() + 88;
        const int maxY = std::max(minY, hg.bottom() - height() - 32);

        m_anchorFromRight  = std::clamp(m_anchorFromRight,  8, std::max(8, hg.width() - width() - 24));
        m_anchorFromBottom = std::clamp(m_anchorFromBottom, 28, std::max(28, hg.height() - height() - 96));

        const int x = std::clamp(hg.right()  - m_anchorFromRight  - width(),  minX, maxX);
        const int y = std::clamp(hg.bottom() - m_anchorFromBottom - height(), minY, maxY);
        move(x, y);
        positionPopups();
    }

    void MxXiaoMaiMascot::positionPopups()
    {
        const QRect myG = geometry();
        QRect boundRect(0, 0, 1920, 1080);
        if (m_hostWindow && m_hostWindow->isVisible())
        {
            boundRect = QRect(m_hostWindow->mapToGlobal(QPoint(0, 0)), m_hostWindow->size());
        }
        else if (QScreen* scr = QGuiApplication::screenAt(myG.center()))
        {
            boundRect = scr->availableGeometry();
        }
        else if (QScreen* pri = QGuiApplication::primaryScreen())
        {
            boundRect = pri->availableGeometry();
        }

        if (m_bubble)
        {
            const int bMinX = boundRect.left() + 8;
            const int bMaxX = std::max(bMinX, boundRect.right() - m_bubble->width() - 8);
            const int bMinY = boundRect.top() + 8;
            const int bMaxY = std::max(bMinY, boundRect.bottom() - m_bubble->height() - 8);
            const int bx = std::clamp(myG.center().x() - m_bubble->width() / 2, bMinX, bMaxX);
            const int by = std::clamp(myG.top() - m_bubble->height() + 6, bMinY, bMaxY);
            m_bubble->move(bx, by);
        }

        if (m_drawer && m_drawer->chatPanel())
        {
            const int maxH = std::max(440, boundRect.height() - 56);
            const int maxW = std::max(400, boundRect.width() - 40);
            if (m_drawer->height() > maxH || m_drawer->width() > maxW)
                m_drawer->resize(std::min(m_drawer->width(), maxW), std::min(m_drawer->height(), maxH));

            if (m_drawer->isUserPositioned())
                return;

            int cx = myG.left() - m_drawer->width() - 6;
            if (cx < boundRect.left() + 12)
                cx = myG.right() + 6;
            const int cy = myG.bottom() - m_drawer->height() + 8;
            const int cMinX = boundRect.left() + 8;
            const int cMaxX = std::max(cMinX, boundRect.right() - m_drawer->width() - 8);
            const int cMinY = boundRect.top() + 36;
            const int cMaxY = std::max(cMinY, boundRect.bottom() - m_drawer->height() - 28);
            m_drawer->move(std::clamp(cx, cMinX, cMaxX), std::clamp(cy, cMinY, cMaxY));
        }
    }

    bool MxXiaoMaiMascot::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_hostWindow)
        {
            const auto t = event->type();
            if (t == QEvent::Move || t == QEvent::Resize)
            {
                if (isVisible())
                    syncToHostGeometry();
            }
            else if (t == QEvent::WindowStateChange)
            {
                if (m_hostWindow->isMinimized())
                {
                    m_wasChatOpenBeforeMinimize = isFloatingChatOpen();
                    hideSpeechBubble();
                    if (m_drawer) m_drawer->hide();
                    hide();
                }
                else if (m_followHost && m_userEnabled)
                {
                    show();
                    QTimer::singleShot(40, this, [this] {
                        if (!m_userEnabled || !m_hostWindow || m_hostWindow->isMinimized())
                            return;
                        syncToHostGeometry();
                        if (m_wasChatOpenBeforeMinimize)
                        {
                            m_wasChatOpenBeforeMinimize = false;
                            setFloatingChatOpen(true);
                        }
                    });
                }
            }
            else if (t == QEvent::Close)
            {
                hideSpeechBubble();
                if (m_drawer) m_drawer->hide();
                hide();
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    XiaoMaiExpression MxXiaoMaiMascot::effectiveExpression() const
    {
        if (m_dragRunActive)
            return (std::abs(m_dragVelX) > 480.0) ? XiaoMaiExpression::StarEyes : XiaoMaiExpression::Happy;
        if (m_actionDuration > 0.0 || m_activeAction != XiaoMaiAction::Float || m_activeExpr != XiaoMaiExpression::Normal)
            return m_activeExpr;
        if (m_mood == XiaoMaiMood::Thinking) return XiaoMaiExpression::Thinking;
        if (m_mood == XiaoMaiMood::Alert)    return XiaoMaiExpression::Alert;
        if (m_mood == XiaoMaiMood::Happy)    return XiaoMaiExpression::Happy;
        return XiaoMaiExpression::Normal;
    }

    XiaoMaiAction MxXiaoMaiMascot::effectiveAction() const
    {
        if (m_dragRunActive)
            return (m_dragRunDir < 0) ? XiaoMaiAction::RunLeft : XiaoMaiAction::RunRight;
        if (m_activeAction != XiaoMaiAction::Float)
            return m_activeAction;
        if (m_mood == XiaoMaiMood::Thinking)
            return XiaoMaiAction::ScanInspect;
        return XiaoMaiAction::Float;
    }

    void MxXiaoMaiMascot::spawnBurstParticles(int count, bool celebratory)
    {
        const double cx = width() * 0.5;
        const double cy = 72.0;
        static const QColor pal[] = {
            QColor(255, 200, 48), QColor(56, 189, 248), QColor(22, 119, 255),
            QColor(251, 146, 60), QColor(74, 222, 128)
        };
        for (int i = 0; i < count; ++i)
        {
            FxParticle pt;
            const double ang = (2.0 * kPi * i) / std::max(1, count) + std::fmod(m_elapsedSec * 3.1 + i * 0.7, 0.5);
            const double spd = celebratory ? (38.0 + (i % 4) * 16.0) : (22.0 + (i % 3) * 10.0);
            pt.x = cx + std::cos(ang) * 26.0;
            pt.y = cy + std::sin(ang) * 22.0;
            pt.vx = std::cos(ang) * spd;
            pt.vy = std::sin(ang) * spd - (celebratory ? 28.0 : 18.0);
            pt.maxLife = celebratory ? (0.95 + (i % 3) * 0.22) : 0.85;
            pt.life = pt.maxLife;
            pt.size = (i % 2 == 0) ? 5.4 : 3.4;
            pt.color = pal[i % 5];
            pt.kind = (i % 2 == 0) ? 0 : 1;
            m_particles.push_back(pt);
        }
    }

    void MxXiaoMaiMascot::spawnRunDustPuff(int runDir)
    {
        const double cx = width() * 0.5;
        const double footY = height() - 34.0;
        const double trailDir = (runDir < 0) ? 1.0 : -1.0;
        for (int i = 0; i < 2; ++i)
        {
            FxParticle puff;
            puff.x = cx + trailDir * (14.0 + i * 8.0);
            puff.y = footY - 2.0 - i * 4.0;
            puff.vx = trailDir * (26.0 + i * 14.0);
            puff.vy = -12.0 - i * 8.0;
            puff.maxLife = 0.42 + i * 0.14;
            puff.life = puff.maxLife;
            puff.size = 5.5 + i * 2.2;
            puff.color = (i == 0) ? QColor(240, 248, 255) : QColor(125, 211, 252);
            puff.kind = 4;
            m_particles.push_back(puff);
        }
    }

    void MxXiaoMaiMascot::tickAnimation()
    {
        if (!isVisible())
            return;
        constexpr double dt = 0.033;
        m_elapsedSec += dt;
        m_idleSec    += dt;

        if (m_dragging)
        {
            const qint64 sinceMoveMs = m_dragMoveClock.isValid() ? m_dragMoveClock.elapsed() : 999;
            if (sinceMoveMs > 70)
            {
                m_dragVelX *= 0.72;
                if (std::abs(m_dragVelX) < 22.0)
                {
                    m_dragVelX = 0.0;
                    m_dragRunActive = false;
                }
            }
            if (m_dragRunActive)
            {
                const double speedNorm = std::clamp(std::abs(m_dragVelX) / 320.0, 0.45, 2.6);
                m_runStridePhase += dt * (8.5 + speedNorm * 7.5);
                if (m_elapsedSec - m_lastDustSpawnSec >= 0.095)
                {
                    m_lastDustSpawnSec = m_elapsedSec;
                    spawnRunDustPuff(m_dragRunDir);
                }
            }
        }
        else
        {
            m_dragVelX = 0.0;
            m_dragRunActive = false;
            if (m_activeAction == XiaoMaiAction::RunLeft || m_activeAction == XiaoMaiAction::RunRight)
            {
                m_runStridePhase += dt * 14.0;
                if (m_elapsedSec - m_lastDustSpawnSec >= 0.11)
                {
                    m_lastDustSpawnSec = m_elapsedSec;
                    spawnRunDustPuff(m_activeAction == XiaoMaiAction::RunLeft ? -1 : 1);
                }
            }
        }

        m_phaseRad += dt * (effectiveAction() == XiaoMaiAction::NapDoze ? 1.15
                            : (m_mood == XiaoMaiMood::Thinking ? 4.4 : 2.4));
        m_ringAngleDeg = std::fmod(m_ringAngleDeg + (m_mood == XiaoMaiMood::Thinking ? 7.5 : 2.1), 360.0);

        if (m_actionDuration > 0.0)
        {
            m_actionElapsed += dt;
            if (m_actionElapsed >= m_actionDuration)
            {
                m_activeAction = XiaoMaiAction::Float;
                m_activeExpr = (m_mood == XiaoMaiMood::Thinking) ? XiaoMaiExpression::Thinking
                    : (m_mood == XiaoMaiMood::Alert) ? XiaoMaiExpression::Alert : XiaoMaiExpression::Normal;
                m_actionElapsed  = 0.0;
                m_actionDuration = 0.0;
            }
        }

        if (m_mood == XiaoMaiMood::Idle && m_activeAction == XiaoMaiAction::Float && !isFloatingChatOpen() && !m_hovered)
        {
            if (m_idleSec > 28.0)
            {
                playAction(XiaoMaiAction::NapDoze, XiaoMaiExpression::Sleepy, 0);
            }
            else if (m_elapsedSec >= m_nextAutonomousAt)
            {
                m_nextAutonomousAt = m_elapsedSec + 11.0 + std::fmod(m_elapsedSec * 2.3, 6.0);
                triggerExpression(XiaoMaiExpression::Wink, 1400);
            }
        }

        if (effectiveAction() == XiaoMaiAction::NapDoze && std::fmod(m_elapsedSec, 0.95) < dt)
        {
            FxParticle z;
            z.x = width() * 0.68;
            z.y = 32.0;
            z.vx = 10.0;
            z.vy = -18.0;
            z.maxLife = 1.65;
            z.life = z.maxLife;
            z.size = 15.0;
            z.color = UiPalette::primary();
            z.kind = 2;
            m_particles.push_back(z);
        }

        for (int i = m_particles.size() - 1; i >= 0; --i)
        {
            auto& pt = m_particles[i];
            pt.life -= dt;
            if (pt.life <= 0.0)
            {
                m_particles.removeAt(i);
                continue;
            }
            pt.x += pt.vx * dt;
            pt.y += pt.vy * dt;
            if (pt.kind == 0 || pt.kind == 1)
            {
                pt.vy += 62.0 * dt;
                pt.vx *= 0.97;
            }
            else if (pt.kind == 4)
            {
                pt.vx *= 0.92;
                pt.vy *= 0.94;
                pt.size += 11.0 * dt;
            }
        }

        const auto curAct = effectiveAction();
        if (curAct == XiaoMaiAction::RunLeft || curAct == XiaoMaiAction::RunRight)
        {
            const double runLook = (curAct == XiaoMaiAction::RunLeft) ? -1.15 : 1.15;
            m_eyeLookX += (runLook - m_eyeLookX) * 0.35;
            m_eyeLookY += (0.0 - m_eyeLookY) * 0.25;
        }
        else
        {
            const QPoint curGlobal = QCursor::pos();
            const QPoint myCenter  = mapToGlobal(QPoint(width() / 2, height() / 2));
            const double dx   = curGlobal.x() - myCenter.x();
            const double dy   = curGlobal.y() - myCenter.y();
            const double dist = std::hypot(dx, dy);
            const double targetX = (dist > 15.0) ? std::clamp(dx / 260.0, -1.0, 1.0) : 0.0;
            const double targetY = (dist > 15.0) ? std::clamp(dy / 260.0, -1.0, 1.0) : 0.0;
            m_eyeLookX += (targetX - m_eyeLookX) * 0.14;
            m_eyeLookY += (targetY - m_eyeLookY) * 0.14;
        }

        if (std::abs(m_bounceOff) > 0.05 || std::abs(m_bounceVel) > 0.05)
        {
            m_bounceOff += m_bounceVel;
            m_bounceVel = (m_bounceVel - m_bounceOff * 0.24) * 0.78;
        }
        else
        {
            m_bounceOff = 0.0;
            m_bounceVel = 0.0;
        }

        if (m_elapsedSec >= m_nextBlinkAt)
        {
            const double bt = m_elapsedSec - m_nextBlinkAt;
            constexpr double halfDur = 0.085;
            if (bt < halfDur)
                m_blinkProgress = bt / halfDur;
            else if (bt < halfDur * 2.0)
                m_blinkProgress = 1.0 - (bt - halfDur) / halfDur;
            else
            {
                m_blinkProgress = 0.0;
                m_nextBlinkAt = m_elapsedSec + 3.4 + std::fmod(m_elapsedSec * 1.73, 2.2);
            }
        }

        const double actProg = (m_actionDuration > 0.0) ? (m_actionElapsed / m_actionDuration) : 0.0;
        const double effPhase = (curAct == XiaoMaiAction::RunLeft || curAct == XiaoMaiAction::RunRight)
            ? m_runStridePhase : m_phaseRad;
        const RigPose tgt = computeTargetPose(curAct, effectiveExpression(), actProg, effPhase, m_eyeLookX, m_eyeLookY);
        const double k = (curAct == XiaoMaiAction::SpinFlip || curAct == XiaoMaiAction::RunLeft || curAct == XiaoMaiAction::RunRight)
            ? 0.52 : 0.28;
        auto lerp = [k](double& cur, double to) { cur += (to - cur) * k; };
        lerp(m_curPose.bodyOffX,    tgt.bodyOffX);
        lerp(m_curPose.bodyOffY,    tgt.bodyOffY + m_bounceOff);
        if (curAct == XiaoMaiAction::SpinFlip) m_curPose.bodyRotDeg = tgt.bodyRotDeg;
        else                                   lerp(m_curPose.bodyRotDeg, tgt.bodyRotDeg);
        lerp(m_curPose.bodyScaleX,  tgt.bodyScaleX);
        lerp(m_curPose.bodyScaleY,  tgt.bodyScaleY);
        lerp(m_curPose.headTiltDeg, tgt.headTiltDeg);
        lerp(m_curPose.headOffY,    tgt.headOffY);
        lerp(m_curPose.leftArmDeg,  tgt.leftArmDeg);
        lerp(m_curPose.rightArmDeg, tgt.rightArmDeg);
        lerp(m_curPose.leftLegDeg,  tgt.leftLegDeg);
        lerp(m_curPose.rightLegDeg, tgt.rightLegDeg);
        update();
    }

    void MxXiaoMaiMascot::paintVisorExpression(QPainter& p,
                                               const QRectF& dst,
                                               XiaoMaiExpression expr,
                                               double phaseRad,
                                               double blinkProg,
                                               double eyeLookX,
                                               double eyeLookY) const
    {
        const double w = dst.width();
        const double h = dst.height();
        const QPointF le(dst.left() + w * 0.322 + eyeLookX * w * 0.022,
                         dst.top()  + h * 0.324 + eyeLookY * h * 0.014);
        const QPointF re(dst.left() + w * 0.674 + eyeLookX * w * 0.022,
                         dst.top()  + h * 0.324 + eyeLookY * h * 0.014);
        const QPointF mo(dst.left() + w * 0.498 + eyeLookX * w * 0.010,
                         dst.top()  + h * 0.398 + eyeLookY * h * 0.008);
        const double er = w * 0.060;

        auto drawGlowCircle = [&](const QPointF& c, double rx, double ry, const QColor& core, const QColor& glow) {
            QRadialGradient g(c, std::max(rx, ry) * 1.9);
            g.setColorAt(0.0, glow);
            g.setColorAt(1.0, QColor(glow.red(), glow.green(), glow.blue(), 0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawEllipse(c, rx * 1.85, ry * 1.85);
            p.setBrush(core);
            p.drawEllipse(c, rx, ry);
        };

        auto drawHappyArc = [&](const QPointF& c, double r, const QColor& col) {
            p.setPen(QPen(QColor(col.red(), col.green(), col.blue(), 95), 4.6, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            QPainterPath arc;
            arc.moveTo(c.x() - r * 1.05, c.y() + r * 0.25);
            arc.quadTo(c.x(), c.y() - r * 1.15, c.x() + r * 1.05, c.y() + r * 0.25);
            p.drawPath(arc);
            p.setPen(QPen(col, 2.3, Qt::SolidLine, Qt::RoundCap));
            p.drawPath(arc);
        };

        auto drawCuteSmile = [&](double scaleW, double depth) {
            QPainterPath m;
            const double mw = w * 0.056 * scaleW;
            const double mh = h * 0.020 * depth;
            m.moveTo(mo.x() - mw, mo.y() - mh * 0.3);
            m.quadTo(mo.x(), mo.y() + mh * 1.35, mo.x() + mw, mo.y() - mh * 0.3);
            m.closeSubpath();
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 245, 165, 95));
            p.drawEllipse(mo, mw * 1.45, mh * 1.45);
            p.setBrush(QColor(255, 250, 198));
            p.drawPath(m);
        };

        auto drawRosyCheeks = [&]() {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 110, 130, 88));
            p.drawEllipse(QPointF(le.x() - er * 0.65, le.y() + er * 1.15), er * 0.85, er * 0.42);
            p.drawEllipse(QPointF(re.x() + er * 0.65, re.y() + er * 1.15), er * 0.85, er * 0.42);
        };

        const QColor ledCore(255, 252, 200);
        const QColor ledGlow(255, 232, 120, 145);

        switch (expr)
        {
        case XiaoMaiExpression::Normal:
        {
            const double openScale = std::max(0.14, 1.0 - blinkProg * 0.88);
            drawGlowCircle(le, er, er * openScale, ledCore, ledGlow);
            drawGlowCircle(re, er, er * openScale, ledCore, ledGlow);
            drawCuteSmile(1.0, 1.0);
            break;
        }
        case XiaoMaiExpression::Happy:
            drawRosyCheeks();
            drawHappyArc(le, er * 1.05, ledCore);
            drawHappyArc(re, er * 1.05, ledCore);
            drawCuteSmile(1.22, 1.35);
            break;
        case XiaoMaiExpression::Wink:
            drawRosyCheeks();
            drawHappyArc(le, er * 1.08, ledCore);
            drawGlowCircle(re, er * 1.04, er * 1.04, ledCore, ledGlow);
            drawCuteSmile(1.12, 1.15);
            break;
        case XiaoMaiExpression::Thinking:
        {
            for (const QPointF& ec : {le, re})
            {
                drawGlowCircle(ec, er * 0.55, er * 0.55, QColor(224, 248, 255), QColor(56, 189, 248, 160));
                p.save();
                p.translate(ec);
                p.rotate(phaseRad * 65.0);
                p.setPen(QPen(QColor(235, 252, 255), 1.8, Qt::SolidLine, Qt::RoundCap));
                p.setBrush(Qt::NoBrush);
                const QRectF rr(-er * 1.15, -er * 1.15, er * 2.3, er * 2.3);
                p.drawArc(rr, 0, 115 * 16);
                p.drawArc(rr, 180 * 16, 115 * 16);
                p.restore();
            }
            QPainterPath wm;
            const double mw = w * 0.048;
            wm.moveTo(mo.x() - mw, mo.y());
            wm.cubicTo(mo.x() - mw * 0.35, mo.y() - 2.4, mo.x() + mw * 0.35, mo.y() + 2.4, mo.x() + mw, mo.y());
            p.setPen(QPen(QColor(255, 248, 200), 2.0, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            p.drawPath(wm);
            break;
        }
        case XiaoMaiExpression::Surprised:
            drawGlowCircle(le, er * 1.24, er * 1.24, ledCore, ledGlow);
            drawGlowCircle(re, er * 1.24, er * 1.24, ledCore, ledGlow);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(210, 92, 20, 165));
            p.drawEllipse(le, er * 0.42, er * 0.42);
            p.drawEllipse(re, er * 0.42, er * 0.42);
            p.setBrush(QColor(255, 255, 255));
            p.drawEllipse(QPointF(le.x() - er * 0.28, le.y() - er * 0.28), er * 0.22, er * 0.22);
            p.drawEllipse(QPointF(re.x() - er * 0.28, re.y() - er * 0.28), er * 0.22, er * 0.22);
            drawGlowCircle(mo, er * 0.56, er * 0.62, ledCore, ledGlow);
            break;
        case XiaoMaiExpression::Alert:
        {
            const double pulse = 0.85 + 0.15 * std::sin(phaseRad * 4.0);
            const QColor alertCore(255, 238, 160);
            const QColor alertGlow(255, 72, 48, int(190 * pulse));
            drawGlowCircle(le, er * 1.05, er * 0.85, alertCore, alertGlow);
            drawGlowCircle(re, er * 1.05, er * 0.85, alertCore, alertGlow);
            p.setPen(QPen(QColor(180, 42, 12), 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(le.x() - er * 1.1, le.y() - er * 1.15), QPointF(le.x() + er * 1.15, le.y() - er * 0.45));
            p.drawLine(QPointF(re.x() + er * 1.1, re.y() - er * 1.15), QPointF(re.x() - er * 1.15, re.y() - er * 0.45));
            QPainterPath am;
            am.moveTo(mo.x() - er * 0.9, mo.y() + 1.8);
            am.quadTo(mo.x(), mo.y() - 2.8, mo.x() + er * 0.9, mo.y() + 1.8);
            p.setPen(QPen(alertCore, 2.0, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            p.drawPath(am);
            break;
        }
        case XiaoMaiExpression::Sleepy:
        {
            for (const QPointF& ec : {le, re})
            {
                QPainterPath sl;
                sl.moveTo(ec.x() - er * 1.05, ec.y() - er * 0.1);
                sl.quadTo(ec.x(), ec.y() + er * 0.72, ec.x() + er * 1.05, ec.y() - er * 0.1);
                p.setPen(QPen(QColor(255, 240, 170, 225), 2.2, Qt::SolidLine, Qt::RoundCap));
                p.setBrush(Qt::NoBrush);
                p.drawPath(sl);
            }
            const double breathO = 0.78 + 0.22 * std::sin(phaseRad * 1.6);
            drawGlowCircle(mo, er * 0.38 * breathO, er * 0.44 * breathO, QColor(255, 244, 185), QColor(255, 220, 120, 110));
            break;
        }
        case XiaoMaiExpression::StarEyes:
        {
            drawRosyCheeks();
            for (const QPointF& ec : {le, re})
            {
                drawGlowCircle(ec, er * 1.18, er * 1.18, ledCore, ledGlow);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(255, 255, 255));
                p.drawEllipse(QPointF(ec.x() - er * 0.25, ec.y() - er * 0.25), er * 0.24, er * 0.24);
            }
            drawCuteSmile(1.25, 1.45);
            break;
        }
        }
    }

    MxXiaoMaiMascot::RigPose MxXiaoMaiMascot::computeTargetPose(XiaoMaiAction act,
                                                                XiaoMaiExpression expr,
                                                                double actProg,
                                                                double phaseRad,
                                                                double eyeLookX,
                                                                double eyeLookY) const
    {
        RigPose p;
        p.bodyOffY    = std::sin(phaseRad) * (m_hovered ? 5.0 : 3.6);
        p.bodyScaleX  = 1.0 + 0.012 * std::sin(phaseRad * 1.15);
        p.bodyScaleY  = 1.0 + 0.014 * std::sin(phaseRad * 1.15);
        p.headTiltDeg = eyeLookX * 7.5 + std::sin(phaseRad * 0.7) * 2.2;
        p.headOffY    = eyeLookY * 2.0 + std::sin(phaseRad - 0.6) * 1.5;

        p.leftArmDeg  =  8.0 + std::sin(phaseRad * 1.0) * 10.0;
        p.rightArmDeg = -8.0 - std::sin(phaseRad * 1.0 + 0.6) * 10.0;
        p.leftLegDeg  =  std::sin(phaseRad * 0.9) * 8.0;
        p.rightLegDeg = -std::sin(phaseRad * 0.9) * 8.0;

        if (expr == XiaoMaiExpression::Alert && act == XiaoMaiAction::Float)
        {
            const double shake = std::sin(phaseRad * 8.5);
            p.bodyOffY    = -std::abs(std::sin(phaseRad * 4.5)) * 4.0;
            p.headTiltDeg = shake * 7.5;
            p.leftArmDeg  = 88.0 + shake * 12.0;
            p.rightArmDeg = -88.0 - shake * 12.0;
            p.leftLegDeg  = 18.0;
            p.rightLegDeg = -18.0;
            return p;
        }

        switch (act)
        {
        case XiaoMaiAction::WaveHello:
        {
            const double hop = std::abs(std::sin(phaseRad * 2.2));
            p.bodyOffY    = -hop * 7.5;
            p.bodyRotDeg  = std::sin(phaseRad * 2.2) * 4.0;
            p.headTiltDeg = -11.0 + std::sin(phaseRad * 2.6) * 4.5;
            p.headOffY    = -1.5;
            p.leftArmDeg  = 26.0 + std::sin(phaseRad * 2.4) * 10.0;
            p.rightArmDeg = -126.0 + std::sin(phaseRad * 5.4) * 26.0;
            p.leftLegDeg  = 15.0 + std::sin(phaseRad * 3.0) * 10.0;
            p.rightLegDeg = -15.0 - std::sin(phaseRad * 3.0) * 10.0;
            break;
        }
        case XiaoMaiAction::CelebrateJump:
        {
            const double s = std::abs(std::sin(phaseRad * 2.8));
            p.bodyOffY    = -s * 16.0;
            p.bodyScaleX  = 1.0 - (s - 0.35) * 0.09;
            p.bodyScaleY  = 1.0 + (s - 0.35) * 0.11;
            p.bodyRotDeg  = std::sin(phaseRad * 2.8) * 6.0;
            p.headTiltDeg = std::sin(phaseRad * 3.5) * 8.0;
            p.headOffY    = -s * 3.0;
            p.leftArmDeg  = 128.0 + std::sin(phaseRad * 5.6) * 14.0;
            p.rightArmDeg = -128.0 - std::sin(phaseRad * 5.6) * 14.0;
            p.leftLegDeg  = 14.0 + s * 18.0;
            p.rightLegDeg = -14.0 - s * 18.0;
            break;
        }
        case XiaoMaiAction::ScanInspect:
            p.bodyOffX    = std::sin(phaseRad * 1.1) * 9.0;
            p.bodyOffY    = std::sin(phaseRad * 2.0) * 3.0;
            p.bodyRotDeg  = std::cos(phaseRad * 1.1) * 3.5;
            p.headTiltDeg = 9.0 * std::sin(phaseRad * 1.4);
            p.leftArmDeg  = 72.0 + std::sin(phaseRad * 2.4) * 10.0;
            p.rightArmDeg = -32.0 + std::sin(phaseRad * 2.0) * 10.0;
            p.leftLegDeg  = 16.0 * std::sin(phaseRad * 1.9);
            p.rightLegDeg = -16.0 * std::sin(phaseRad * 1.9);
            break;
        case XiaoMaiAction::HeadNod:
        {
            const double nod = std::abs(std::sin(phaseRad * 4.4));
            p.bodyOffY    = -nod * 3.5;
            p.headOffY    = nod * 7.0;
            p.headTiltDeg = (expr == XiaoMaiExpression::Surprised) ? -7.0 : (5.5 * nod);
            p.leftArmDeg  = (expr == XiaoMaiExpression::Surprised) ? 84.0 : (44.0 + nod * 16.0);
            p.rightArmDeg = (expr == XiaoMaiExpression::Surprised) ? -84.0 : (-44.0 - nod * 16.0);
            p.leftLegDeg  = 14.0 * nod;
            p.rightLegDeg = -14.0 * nod;
            break;
        }
        case XiaoMaiAction::SpinFlip:
        {
            const double t = std::clamp(actProg, 0.0, 1.0);
            const double jump = std::sin(t * kPi);
            p.bodyOffY    = -jump * 19.0;
            p.bodyRotDeg  = t * 360.0;
            p.bodyScaleX  = 1.0 - jump * 0.05;
            p.bodyScaleY  = 1.0 + jump * 0.07;
            p.leftArmDeg  = 96.0;
            p.rightArmDeg = -96.0;
            p.leftLegDeg  = 24.0 * jump;
            p.rightLegDeg = -24.0 * jump;
            break;
        }
        case XiaoMaiAction::NapDoze:
            p.bodyOffY    = 5.0 + std::sin(phaseRad * 0.8) * 2.2;
            p.bodyRotDeg  = -4.0;
            p.headTiltDeg = -15.5 + std::sin(phaseRad * 0.8) * 2.5;
            p.headOffY    = 3.5;
            p.leftArmDeg  = -4.0 + std::sin(phaseRad * 0.7) * 3.0;
            p.rightArmDeg =  4.0 - std::sin(phaseRad * 0.7) * 3.0;
            p.leftLegDeg  =  9.0 + std::sin(phaseRad * 0.7) * 6.0;
            p.rightLegDeg =  4.0 + std::sin(phaseRad * 0.7 + 0.5) * 6.0;
            break;
        case XiaoMaiAction::RunLeft:
        case XiaoMaiAction::RunRight:
        {
            const double dir = (act == XiaoMaiAction::RunLeft) ? -1.0 : 1.0;
            const double s = std::sin(phaseRad);
            const double bounce = std::abs(s);
            const double speedBoost = m_dragRunActive ? std::clamp(std::abs(m_dragVelX) / 420.0, 0.0, 1.0) : 0.65;
            p.bodyOffX    = dir * 3.5;
            p.bodyOffY    = -bounce * (8.5 + speedBoost * 3.5);
            p.bodyRotDeg  = dir * (13.5 + speedBoost * 6.5);
            p.bodyScaleX  = 1.0 + (0.45 - bounce) * 0.06;
            p.bodyScaleY  = 1.0 - (0.45 - bounce) * 0.07;
            p.headTiltDeg = -dir * 4.5 + s * 3.5;
            p.headOffY    = -bounce * 2.0;
            p.leftLegDeg  =  dir * 10.0 + s * (42.0 + speedBoost * 10.0);
            p.rightLegDeg =  dir * 10.0 - s * (42.0 + speedBoost * 10.0);
            p.leftArmDeg  =  26.0 + dir * 16.0 - s * (54.0 + speedBoost * 12.0);
            p.rightArmDeg = -26.0 + dir * 16.0 - s * (54.0 + speedBoost * 12.0);
            break;
        }
        default:
            break;
        }
        return p;
    }

    void MxXiaoMaiMascot::paintCharacterScene(QPainter& p,
                                              const QRectF& canvas,
                                              XiaoMaiAction act,
                                              XiaoMaiExpression expr,
                                              const RigPose& pose,
                                              double phaseRad,
                                              double ringDeg,
                                              double blinkProg,
                                              double eyeLookX,
                                              double eyeLookY,
                                              const QVector<FxParticle>& particles,
                                              bool showPill) const
    {
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const bool dark = (UiPalette::theme() == UiPalette::Theme::Dark);
        const double cx   = canvas.center().x();
        const double offX = pose.bodyOffX;
        const double offY = pose.bodyOffY;

        // 1. 克制工业底座接触投影与边界椭圆，不使用彩色径向地面光晕
        const double baseRingY = canvas.bottom() - (showPill ? 30.0 : 14.0);
        const double ringScale = std::clamp(1.0 - (-offY) * 0.015, 0.62, 1.12);
        const double rx = 31.0 * ringScale;
        const double ry = 6.8 * ringScale;

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 23, 42, dark ? 52 : 24));
        p.drawEllipse(QPointF(cx + offX, baseRingY), rx, ry);

        QColor ringStroke = (expr == XiaoMaiExpression::Alert) ? UiPalette::error() : UiPalette::primary();
        ringStroke.setAlpha(dark ? 115 : 85);
        p.setPen(QPen(ringStroke, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(cx + offX, baseRingY), rx, ry);

        // 2. 动作特效光锥（扫描光束 / 思考轨道 / 奔跑流线）
        const double bodyCenterY = canvas.top() + (showPill ? 84.0 : 76.0) + offY;
        if (act == XiaoMaiAction::ScanInspect || expr == XiaoMaiExpression::Thinking)
        {
            QPainterPath cone;
            cone.moveTo(cx + offX - 20.0, bodyCenterY - 10.0);
            cone.lineTo(cx + offX + 20.0, bodyCenterY - 10.0);
            cone.lineTo(cx + offX + 48.0, baseRingY + 4.0);
            cone.lineTo(cx + offX - 48.0, baseRingY + 4.0);
            cone.closeSubpath();
            QLinearGradient cg(0, bodyCenterY - 10.0, 0, baseRingY + 4.0);
            cg.setColorAt(0.0, QColor(14, 165, 233, 58));
            cg.setColorAt(1.0, QColor(56, 189, 248, 8));
            p.setPen(Qt::NoPen);
            p.setBrush(cg);
            p.drawPath(cone);

            p.save();
            p.translate(cx + offX, bodyCenterY - 4.0);
            p.rotate(ringDeg);
            p.setPen(QPen(QColor(14, 165, 233, 205), 2.0, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            const QRectF rr(-52, -52, 104, 104);
            p.drawArc(rr, 0, 72 * 16);
            p.drawArc(rr, 120 * 16, 72 * 16);
            p.drawArc(rr, 240 * 16, 72 * 16);
            p.restore();
        }
        else if (expr == XiaoMaiExpression::Alert)
        {
            p.save();
            p.translate(cx + offX, bodyCenterY - 4.0);
            p.rotate(-ringDeg * 1.2);
            p.setPen(QPen(QColor(239, 68, 68, 200), 2.1, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            const QRectF rr(-52, -52, 104, 104);
            p.drawArc(rr, 20 * 16, 65 * 16);
            p.drawArc(rr, 140 * 16, 65 * 16);
            p.drawArc(rr, 260 * 16, 65 * 16);
            p.restore();
        }
        else if (act == XiaoMaiAction::RunLeft || act == XiaoMaiAction::RunRight)
        {
            const double trailDir = (act == XiaoMaiAction::RunLeft) ? 1.0 : -1.0;
            const double pulse = 0.65 + 0.35 * std::sin(phaseRad * 2.0);
            const double lineYs[3] = {bodyCenterY - 28.0, bodyCenterY + 2.0, bodyCenterY + 30.0};
            const double lineLens[3] = {24.0, 32.0, 20.0};
            for (int i = 0; i < 3; ++i)
            {
                const double x0 = cx + offX + trailDir * (34.0 + (i == 1 ? 4.0 : 0.0));
                const double x1 = x0 + trailDir * (lineLens[i] * pulse);
                QLinearGradient lg(x0, lineYs[i], x1, lineYs[i]);
                lg.setColorAt(0.0, QColor(14, 165, 233, 210));
                lg.setColorAt(1.0, QColor(56, 189, 248, 0));
                p.setPen(QPen(QBrush(lg), 2.1, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(x0, lineYs[i]), QPointF(x1, lineYs[i]));
            }
        }

        // 3. 6 关节分层骨骼绘制 (双腿 -> 双臂 -> 躯干 -> 独立头部 + 发光面罩表情)
        p.save();
        p.translate(cx + offX, bodyCenterY);
        p.rotate(pose.bodyRotDeg);
        p.scale(pose.bodyScaleX, pose.bodyScaleY);

        const double drawH = std::min(114.0, std::max(84.0, canvas.height() * 0.60));
        const double s = drawH / 440.0;
        const bool hasRig = (!m_headPixmap.isNull() && !m_torsoPixmap.isNull() &&
                             !m_armLPixmap.isNull() && !m_armRPixmap.isNull() &&
                             !m_legLPixmap.isNull() && !m_legRPixmap.isNull());
        if (hasRig)
        {
            p.scale(s, s);
            p.translate(-148.0, -220.0);

            auto drawPart = [&](const QPixmap& pm, const QPointF& localPivot, const QPointF& jointPos, double deg) {
                p.save();
                p.translate(jointPos);
                p.rotate(deg);
                p.drawPixmap(QPointF(-localPivot.x(), -localPivot.y()), pm);
                p.restore();
            };

            drawPart(m_legLPixmap, QPointF(34, 26), QPointF(114, 366), pose.leftLegDeg);
            drawPart(m_legRPixmap, QPointF(34, 26), QPointF(182, 366), pose.rightLegDeg);
            drawPart(m_armLPixmap, QPointF(50, 24), QPointF(90, 264),  pose.leftArmDeg);
            drawPart(m_armRPixmap, QPointF(20, 24), QPointF(206, 264), pose.rightArmDeg);
            drawPart(m_torsoPixmap, QPointF(68, 80), QPointF(148, 300), 0.0);

            p.save();
            p.translate(148.0, 224.0 + pose.headOffY / s);
            p.rotate(pose.headTiltDeg);
            p.drawPixmap(QPointF(-148.0, -224.0), m_headPixmap);

            const QRectF fullRefRect(-148.0, -224.0, 296.0, 440.0);
            paintVisorExpression(p, fullRefRect, expr, phaseRad, blinkProg, eyeLookX, eyeLookY);

            if (act == XiaoMaiAction::ScanInspect)
            {
                const double scanY = fullRefRect.top() + 440.0 * (0.24 + 0.22 * (0.5 + 0.5 * std::sin(phaseRad * 3.4)));
                p.setPen(QPen(QColor(56, 232, 255, 200), 1.6 / s));
                p.drawLine(QPointF(fullRefRect.left() + 48.0, scanY), QPointF(fullRefRect.right() - 48.0, scanY));
            }
            p.restore();

            if (act == XiaoMaiAction::WaveHello)
            {
                const double wv = 0.5 + 0.5 * std::sin(phaseRad * 5.2);
                p.setPen(QPen(QColor(14, 165, 233, int(125 + 115 * wv)), 1.8 / s, Qt::SolidLine, Qt::RoundCap));
                p.setBrush(Qt::NoBrush);
                p.drawArc(QRectF(264, 138, 42, 68), -52 * 16, 105 * 16);
                p.drawArc(QRectF(282, 126, 50, 90), -48 * 16, 96 * 16);
            }
        }
        else if (!m_blankFacePixmap.isNull())
        {
            const double drawW = drawH * double(m_blankFacePixmap.width()) / std::max(1, m_blankFacePixmap.height());
            const QRectF dst(-drawW * 0.5, -drawH * 0.5, drawW, drawH);
            p.drawPixmap(dst, m_blankFacePixmap, QRectF(m_blankFacePixmap.rect()));
            paintVisorExpression(p, dst, expr, phaseRad, blinkProg, eyeLookX, eyeLookY);
        }
        p.restore();

        // 4. 告警标记
        if (expr == XiaoMaiExpression::Alert)
        {
            const QPointF tc(cx + offX + 38.0, bodyCenterY - 56.0 + std::sin(phaseRad * 4.0) * 2.5);
            QPainterPath tri;
            tri.moveTo(tc.x(), tc.y() - 10.0);
            tri.lineTo(tc.x() + 10.5, tc.y() + 8.5);
            tri.lineTo(tc.x() - 10.5, tc.y() + 8.5);
            tri.closeSubpath();
            p.setPen(QPen(QColor(255, 255, 255), 1.2));
            p.setBrush(UiPalette::error());
            p.drawPath(tri);
            QFont af(UiMetrics::uiFontFamily());
            af.setPixelSize(std::max(12, UiMetrics::bodyFontSize()));
            af.setBold(true);
            p.setFont(af);
            p.setPen(QColor(255, 255, 255));
            p.drawText(QRectF(tc.x() - 6, tc.y() - 6, 12, 14), Qt::AlignCenter, QStringLiteral("!"));
        }

        // 5. 动态几何粒子与休眠标识
        for (const auto& pt : particles)
        {
            const double alpha = std::clamp(pt.life / std::max(0.01, pt.maxLife), 0.0, 1.0);
            QColor c = pt.color;
            c.setAlpha(int(alpha * 235));
            if (pt.kind == 0 || pt.kind == 1)
            {
                p.setPen(Qt::NoPen);
                p.setBrush(c);
                const double r = (pt.kind == 0) ? (pt.size * 0.55) : (pt.size * 0.65);
                p.drawEllipse(QPointF(pt.x, pt.y), r, r);
            }
            else if (pt.kind == 2)
            {
                QFont zf(UiMetrics::uiFontFamily());
                zf.setPixelSize(std::max(12, int(pt.size * (0.85 + 0.30 * (1.0 - alpha)))));
                zf.setBold(true);
                p.setFont(zf);
                p.setPen(c);
                p.drawText(QPointF(pt.x, pt.y), QStringLiteral("Z"));
            }
            else if (pt.kind == 4)
            {
                p.setPen(Qt::NoPen);
                c.setAlpha(int(alpha * 165));
                p.setBrush(c);
                p.drawEllipse(QPointF(pt.x, pt.y), pt.size, pt.size * 0.72);
            }
        }

        // 6. 遵循三主题规范的底部工业方角铭牌
        if (showPill)
        {
            const QRectF pill(cx - 43.0, canvas.bottom() - 22.0, 86.0, 20.0);
            QColor pillFill = UiPalette::surface();
            pillFill.setAlpha(dark ? 236 : 246);
            QColor pillRim = UiPalette::border();
            pillRim.setAlpha(dark ? 210 : 190);

            p.setPen(QPen(pillRim, 1.0));
            p.setBrush(pillFill);
            p.drawRoundedRect(pill, 4.0, 4.0);

            const QColor dotCol = (act == XiaoMaiAction::RunLeft || act == XiaoMaiAction::RunRight) ? UiPalette::primary()
                : (expr == XiaoMaiExpression::Alert) ? UiPalette::error()
                : (expr == XiaoMaiExpression::Thinking) ? UiPalette::primary()
                : (expr == XiaoMaiExpression::Sleepy) ? QColor(148, 163, 184)
                : (expr == XiaoMaiExpression::StarEyes) ? QColor(234, 179, 8) : QColor(34, 197, 94);
            p.setPen(Qt::NoPen);
            p.setBrush(dotCol);
            p.drawEllipse(QPointF(pill.left() + 11.0, pill.center().y()), 3.0, 3.0);

            QString tag = QStringLiteral("小迈");
            if (act == XiaoMaiAction::RunLeft)            tag = QStringLiteral("左移中");
            else if (act == XiaoMaiAction::RunRight)      tag = QStringLiteral("右移中");
            else if (expr == XiaoMaiExpression::Thinking) tag = QStringLiteral("演算中");
            else if (expr == XiaoMaiExpression::Alert)    tag = QStringLiteral("需关注");
            else if (expr == XiaoMaiExpression::Sleepy)   tag = QStringLiteral("待命中");
            else if (expr == XiaoMaiExpression::StarEyes) tag = QStringLiteral("已完成");

            QFont nf(UiMetrics::uiFontFamily());
            nf.setPixelSize(std::max(12, UiMetrics::bodyFontSize()));
            nf.setBold(true);
            p.setFont(nf);
            p.setPen(UiPalette::text());
            p.drawText(pill.adjusted(16, 0, -4, 0), Qt::AlignCenter, tag);
        }
    }

    void MxXiaoMaiMascot::paintEvent(QPaintEvent*)
    {
        QPainter p(this);
        paintCharacterScene(p, QRectF(rect()), effectiveAction(), effectiveExpression(),
                            m_curPose, m_phaseRad, m_ringAngleDeg, m_blinkProgress,
                            m_eyeLookX, m_eyeLookY, m_particles, true);
    }

    void MxXiaoMaiMascot::mousePressEvent(QMouseEvent* event)
    {
        m_idleSec = 0.0;
        if (event->button() == Qt::LeftButton)
        {
            m_dragging          = true;
            m_movedDuringDrag   = false;
            m_dragRunActive     = false;
            m_dragVelX          = 0.0;
            m_dragStartGlobal   = event->globalPos();
            m_lastDragGlobal    = event->globalPos();
            m_widgetStartGlobal = pos();
            m_dragMoveClock.restart();
            setCursor(Qt::ClosedHandCursor);
            event->accept();
        }
    }

    void MxXiaoMaiMascot::mouseMoveEvent(QMouseEvent* event)
    {
        if (!m_dragging)
            return;

        m_idleSec = 0.0;
        const QPoint curGlobal = event->globalPos();
        const QPoint delta     = curGlobal - m_dragStartGlobal;
        const int stepDx = curGlobal.x() - m_lastDragGlobal.x();
        const int stepDy = curGlobal.y() - m_lastDragGlobal.y();
        m_lastDragGlobal = curGlobal;

        if (delta.manhattanLength() >= 5)
            m_movedDuringDrag = true;

        const double stepDt = std::max(0.008, m_dragMoveClock.restart() / 1000.0);
        if (std::abs(stepDx) >= 1)
        {
            const double instVx = std::clamp(double(stepDx) / stepDt, -1600.0, 1600.0);
            m_dragVelX = m_dragVelX * 0.45 + instVx * 0.55;
            if (m_movedDuringDrag && (std::abs(stepDx) >= 2 || std::abs(m_dragVelX) > 45.0))
            {
                m_dragRunActive = true;
                m_dragRunDir = (m_dragVelX < 0.0) ? -1 : 1;
                m_runStridePhase += std::abs(stepDx) * 0.145;
                if (m_elapsedSec - m_lastDustSpawnSec >= 0.085)
                {
                    m_lastDustSpawnSec = m_elapsedSec;
                    spawnRunDustPuff(m_dragRunDir);
                }
            }
        }
        else if (std::abs(stepDy) > 4 && std::abs(m_dragVelX) < 30.0)
        {
            m_dragRunActive = false;
        }

        QPoint nextPos = m_widgetStartGlobal + delta;
        if (QScreen* scr = QGuiApplication::screenAt(curGlobal))
        {
            const QRect ag = scr->availableGeometry();
            nextPos.setX(std::clamp(nextPos.x(), ag.left() + 4, std::max(ag.left() + 4, ag.right() - width() - 4)));
            nextPos.setY(std::clamp(nextPos.y(), ag.top() + 4,  std::max(ag.top() + 4, ag.bottom() - height() - 4)));
        }
        move(nextPos);
        if (m_hostWindow)
        {
            const QRect hg(m_hostWindow->mapToGlobal(QPoint(0, 0)), m_hostWindow->size());
            if (hg.width() > width() + 24 && hg.height() > height() + 96)
            {
                m_anchorFromRight  = std::clamp(hg.right()  - (x() + width()),  8,  hg.width()  - width()  - 24);
                m_anchorFromBottom = std::clamp(hg.bottom() - (y() + height()), 28, hg.height() - height() - 96);
            }
        }
        positionPopups();
        update();
        event->accept();
    }

    void MxXiaoMaiMascot::mouseReleaseEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton && m_dragging)
        {
            const bool wasRunning = m_dragRunActive;
            m_dragging      = false;
            m_dragRunActive = false;
            m_dragVelX      = 0.0;
            setCursor(Qt::PointingHandCursor);
            if (!m_movedDuringDrag)
            {
                if (onMascotClickedToggleChat) onMascotClickedToggleChat();
                else                           setFloatingChatOpen(!isFloatingChatOpen());
            }
            else if (wasRunning)
            {
                playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Happy, 900);
            }
            event->accept();
        }
    }

    void MxXiaoMaiMascot::mouseDoubleClickEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton)
        {
            m_idleSec = 0.0;
            const int idx = (m_pokeCounter++) % 3;
            if (idx == 0)
            {
                playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 2600);
                showSpeechBubble(QStringLiteral("小迈工程引擎已就绪，可执行几何建模、体网格与多体机电液分析。"), 3800);
            }
            else if (idx == 1)
            {
                playAction(XiaoMaiAction::SpinFlip, XiaoMaiExpression::Happy, 1800);
                showSpeechBubble(QStringLiteral("支持点击对话顶栏 停靠 一键切换为右侧常驻副驾驶窗，对话上下文全程保留。"), 3800);
            }
            else
            {
                playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Wink, 2400);
                showSpeechBubble(QStringLiteral("点我打开对话面板，即可一键建模、剖分四面体网格、转换柔性体或生成签审报告。"), 3800);
            }
            event->accept();
        }
    }

    void MxXiaoMaiMascot::enterEvent(QEvent*)
    {
        m_hovered = true;
        const bool wasNapping = (effectiveAction() == XiaoMaiAction::NapDoze);
        m_idleSec = 0.0;
        if (wasNapping)
        {
            playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Surprised, 1500);
            showSpeechBubble(QStringLiteral("已唤醒就绪，随时可执行建模、网格与多体仿真任务。"), 3000);
        }
        else
        {
            m_bounceVel = -3.8;
        }
        update();
    }

    void MxXiaoMaiMascot::leaveEvent(QEvent*)
    {
        m_hovered = false;
        update();
    }

    void MxXiaoMaiMascot::contextMenuEvent(QContextMenuEvent* event)
    {
        m_idleSec = 0.0;
        mUiMenu menu(this);
        menu.addAction(isFloatingChatOpen() ? QStringLiteral("收起悬浮对话") : QStringLiteral("打开悬浮对话"),
                       this, [this] {
            if (onMascotClickedToggleChat) onMascotClickedToggleChat();
            else                           setFloatingChatOpen(!isFloatingChatOpen());
        });
        menu.addAction(QStringLiteral("切换为右侧停靠副驾驶窗"), this, [this] {
            if (onRequestDockMode) onRequestDockMode();
        });
        menu.addAction(QStringLiteral("模型与工具配置..."), this, [this] {
            if (onRequestOpenConfig) onRequestOpenConfig();
        });
        menu.addSeparator();

        QMenu* quickMenu = menu.addMenu(QStringLiteral("全栈快捷操作"));
        auto addQuick = [&](const QString& title, const QString& key) {
            quickMenu->addAction(title, this, [this, key] {
                if (onQuickActionTriggered) onQuickActionTriggered(key);
            });
        };
        addQuick(QStringLiteral("参数草图拉伸建模示范"), QStringLiteral("sketch-extrude"));
        addQuick(QStringLiteral("三维几何特征造型示范"), QStringLiteral("geo-wizard"));
        addQuick(QStringLiteral("全装配并行四面体网格"), QStringLiteral("mesh-all"));
        addQuick(QStringLiteral("装配自动生成多体机构"), QStringLiteral("cad-to-motion"));
        addQuick(QStringLiteral("刚体一键转柔性体模态"), QStringLiteral("rigid-to-flex"));
        addQuick(QStringLiteral("全栈模型健康度体检"),   QStringLiteral("diagnose"));
        addQuick(QStringLiteral("立即执行动力学求解"),   QStringLiteral("solve"));
        ThemeManager::applyMenuStyle(quickMenu);

        QMenu* emoteMenu = menu.addMenu(QStringLiteral("动作与表情"));
        emoteMenu->addAction(QStringLiteral("挥手问好"), this, [this] {
            playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Wink, 2800);
        });
        emoteMenu->addAction(QStringLiteral("欢呼庆祝"), this, [this] {
            playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 3000);
        });
        emoteMenu->addAction(QStringLiteral("全息扫描"), this, [this] {
            playAction(XiaoMaiAction::ScanInspect, XiaoMaiExpression::Thinking, 3400);
        });
        emoteMenu->addAction(QStringLiteral("空中旋身跳"), this, [this] {
            playAction(XiaoMaiAction::SpinFlip, XiaoMaiExpression::Happy, 1900);
        });
        emoteMenu->addAction(QStringLiteral("待命小憩"), this, [this] {
            playAction(XiaoMaiAction::NapDoze, XiaoMaiExpression::Sleepy, 8000);
        });
        ThemeManager::applyMenuStyle(emoteMenu);

        menu.addSeparator();
        menu.addAction(QStringLiteral("重置位置 · 归位右下角"), this, [this] { resetDefaultAnchor(); });
        menu.addAction(QStringLiteral("隐藏小迈 · 快捷键 F2"), this, [this] {
            setUserEnabled(false);
            hideSpeechBubble();
            setFloatingChatOpen(false);
            hide();
            if (onVisibilityChanged)
                onVisibilityChanged(false);
        });
        ThemeManager::applyMenuStyle(&menu);
        menu.exec(event->globalPos());
    }

    void MxXiaoMaiMascot::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        syncToHostGeometry();
    }

    void MxXiaoMaiMascot::hideEvent(QHideEvent* event)
    {
        hideSpeechBubble();
        if (m_drawer)
            m_drawer->hide();
        QWidget::hideEvent(event);
    }

    void MxXiaoMaiMascot::compositeOnto(QPainter& painter,
                                        const QPoint& hostTopLeftGlobal,
                                        int hostLogicalWidth) const
    {
        const double scaleToPainter = (hostLogicalWidth > 0)
            ? (double(painter.window().width()) / double(hostLogicalWidth))
            : 1.0;

        auto compositeTranslucentWindow = [&](QWidget* w) {
            if (!w || !w->isVisible() || w->width() <= 0 || w->height() <= 0)
                return;
            const qreal dpr = std::max(w->devicePixelRatioF(), 1.0);
            QImage layer(QSize(std::max(1, static_cast<int>(std::lround(w->width()  * dpr))),
                               std::max(1, static_cast<int>(std::lround(w->height() * dpr)))),
                         QImage::Format_ARGB32_Premultiplied);
            layer.setDevicePixelRatio(dpr);
            layer.fill(Qt::transparent);
            w->render(&layer, QPoint(), QRegion(), QWidget::DrawChildren);

            const QPoint relLogical = w->pos() - hostTopLeftGlobal;
            const QRectF dstRect(relLogical.x() * scaleToPainter,
                                 relLogical.y() * scaleToPainter,
                                 w->width()  * scaleToPainter,
                                 w->height() * scaleToPainter);
            painter.drawImage(dstRect, layer);
        };

        compositeTranslucentWindow(m_drawer);
        compositeTranslucentWindow(m_bubble);
        compositeTranslucentWindow(const_cast<MxXiaoMaiMascot*>(this));
    }
} // namespace MxXiaoMai
