#pragma once

#include "XiaoMai/MxXiaoMaiChatPanel.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include <functional>

class QVBoxLayout;

namespace MxXiaoMai
{
    enum class XiaoMaiMood
    {
        Idle,
        Happy,
        Thinking,
        Alert
    };

    enum class XiaoMaiExpression
    {
        Normal,
        Happy,
        Wink,
        Thinking,
        Surprised,
        Alert,
        Sleepy,
        StarEyes
    };

    enum class XiaoMaiAction
    {
        Float,
        WaveHello,
        CelebrateJump,
        ScanInspect,
        HeadNod,
        SpinFlip,
        NapDoze,
        RunLeft,
        RunRight
    };

    // =========================================================================
    // 无边框悬浮对话抽屉外壳（支持 8 方向自由缩放、顶栏拖拽、软阴影与面板无损拆装）
    // 当用户在“悬浮伴侣态”与“右侧 QtADS 停靠副驾驶态”间切换时，MxXiaoMaiChatPanel
    // 通过 takeChatPanel() / mountChatPanel() 在此宿主与 CDockWidget 间零损耗迁移。
    // =========================================================================
    class MxXiaoMaiFloatingDrawer final : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxXiaoMaiFloatingDrawer(QWidget* hostWindow);
        ~MxXiaoMaiFloatingDrawer() override = default;

        void mountChatPanel(MxXiaoMaiChatPanel* panel);
        MxXiaoMaiChatPanel* takeChatPanel();
        MxXiaoMaiChatPanel* chatPanel() const { return m_chatPanel; }

        void setWideMode(bool wide);
        bool isWideMode() const { return m_wideMode; }

        bool isUserPositioned() const { return m_userPositioned; }
        void resetUserPosition() { m_userPositioned = false; }

        std::function<void()> onCloseRequested;

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;
        void keyPressEvent(QKeyEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void leaveEvent(QEvent* event) override;
        void paintEvent(QPaintEvent* event) override;

    private:
        Qt::Edges hitResizeEdges(const QPoint& localPos) const;
        void updateResizeCursor(Qt::Edges edges);

        QVBoxLayout* m_rootLayout = nullptr;
        MxXiaoMaiChatPanel* m_chatPanel = nullptr;

        bool m_wideMode = false;
        bool m_userPositioned = false;
        bool m_headerDragging = false;
        QPoint m_dragStartGlobal;
        QPoint m_windowStartGlobal;

        Qt::Edges m_activeResizeEdges;
        QPoint m_resizePressGlobal;
        QRect m_resizePressGeom;
    };

    // =========================================================================
    // 小迈 6 关节骨骼悬浮精灵（保留全套灵动面罩表情、眼球追踪、拖拽冲刺尘雾与气泡提示）
    // =========================================================================
    class MxXiaoMaiMascot final : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxXiaoMaiMascot(QWidget* hostWindow);
        ~MxXiaoMaiMascot() override;

        QPixmap avatarPixmap() const { return m_avatarPixmap; }
        MxXiaoMaiFloatingDrawer* floatingDrawer() const { return m_drawer; }

        void setMood(XiaoMaiMood mood);
        XiaoMaiMood mood() const { return m_mood; }

        void playAction(XiaoMaiAction action, XiaoMaiExpression expr, int durationMs = 2600);
        void triggerExpression(XiaoMaiExpression expr, int durationMs = 2200);

        void syncThemeFromPalette();

        void showSpeechBubble(const QString& text, int durationMs = 5200);
        void hideSpeechBubble();

        void setFloatingChatOpen(bool open);
        bool isFloatingChatOpen() const;

        void setUserEnabled(bool enabled);
        bool isUserEnabled() const { return m_userEnabled; }

        void resetDefaultAnchor();
        void syncToHostGeometry();
        void positionPopups();

        // 将可见的悬浮精灵、气泡与悬浮对话卡片按透明通道精准合成至主窗体截图
        void compositeOnto(QPainter& painter,
                           const QPoint& hostTopLeftGlobal,
                           int hostLogicalWidth) const;

        // 外部工作台回调
        std::function<void()> onMascotClickedToggleChat;
        std::function<void()> onRequestDockMode;
        std::function<void()> onRequestOpenConfig;
        std::function<void(const QString& actionKey)> onQuickActionTriggered;
        std::function<void(bool visible)> onVisibilityChanged;

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;
        void paintEvent(QPaintEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void mouseDoubleClickEvent(QMouseEvent* event) override;
        void enterEvent(QEvent* event) override;
        void leaveEvent(QEvent* event) override;
        void contextMenuEvent(QContextMenuEvent* event) override;
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;

    private:
        class SpeechBubbleWidget;

        struct RigPose
        {
            double bodyOffX    = 0.0;
            double bodyOffY    = 0.0;
            double bodyRotDeg  = 0.0;
            double bodyScaleX  = 1.0;
            double bodyScaleY  = 1.0;
            double headTiltDeg = 0.0;
            double headOffY    = 0.0;
            double leftArmDeg  = 0.0;
            double rightArmDeg = 0.0;
            double leftLegDeg  = 0.0;
            double rightLegDeg = 0.0;
        };

        struct FxParticle
        {
            double x = 0.0;
            double y = 0.0;
            double vx = 0.0;
            double vy = 0.0;
            double life = 0.0;
            double maxLife = 1.0;
            double size = 4.0;
            QColor color;
            int kind = 0; // 0=star, 1=confetti, 2='Z', 4=dust puff
        };

        void tickAnimation();
        XiaoMaiExpression effectiveExpression() const;
        XiaoMaiAction effectiveAction() const;

        void paintVisorExpression(QPainter& p,
                                  const QRectF& dst,
                                  XiaoMaiExpression expr,
                                  double phaseRad,
                                  double blinkProg,
                                  double eyeLookX,
                                  double eyeLookY) const;

        RigPose computeTargetPose(XiaoMaiAction act,
                                  XiaoMaiExpression expr,
                                  double actProg,
                                  double phaseRad,
                                  double eyeLookX,
                                  double eyeLookY) const;

        void paintCharacterScene(QPainter& p,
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
                                 bool showPill) const;

        void spawnBurstParticles(int count, bool celebratory);
        void spawnRunDustPuff(int runDir);

        QWidget* m_hostWindow = nullptr;
        QPixmap m_avatarPixmap;
        QPixmap m_blankFacePixmap;
        QPixmap m_headPixmap;
        QPixmap m_torsoPixmap;
        QPixmap m_armLPixmap;
        QPixmap m_armRPixmap;
        QPixmap m_legLPixmap;
        QPixmap m_legRPixmap;

        QPointer<SpeechBubbleWidget> m_bubble;
        QPointer<MxXiaoMaiFloatingDrawer> m_drawer;

        QTimer* m_animTimer   = nullptr;
        QTimer* m_bubbleTimer = nullptr;

        XiaoMaiMood m_mood = XiaoMaiMood::Idle;
        XiaoMaiExpression m_activeExpr = XiaoMaiExpression::Normal;
        XiaoMaiAction m_activeAction   = XiaoMaiAction::Float;
        double m_actionElapsed  = 0.0;
        double m_actionDuration = 0.0;
        double m_idleSec        = 0.0;
        double m_nextAutonomousAt = 9.0;
        int    m_pokeCounter    = 0;

        RigPose m_curPose;
        QVector<FxParticle> m_particles;

        double m_phaseRad     = 0.0;
        double m_ringAngleDeg = 0.0;
        double m_elapsedSec   = 0.0;
        double m_nextBlinkAt  = 2.6;
        double m_blinkProgress = 0.0;
        double m_eyeLookX     = 0.0;
        double m_eyeLookY     = 0.0;
        double m_bounceOff    = 0.0;
        double m_bounceVel    = 0.0;
        bool   m_hovered      = false;
        bool   m_followHost   = true;
        bool   m_userEnabled  = false;
        bool   m_wasChatOpenBeforeMinimize = false;

        int m_anchorFromRight  = 22;
        int m_anchorFromBottom = 42;

        bool   m_dragging        = false;
        bool   m_movedDuringDrag = false;
        QPoint m_dragStartGlobal;
        QPoint m_widgetStartGlobal;
        QPoint m_lastDragGlobal;
        QElapsedTimer m_dragMoveClock;
        double m_dragVelX        = 0.0;
        int    m_dragRunDir      = 1;
        bool   m_dragRunActive   = false;
        double m_runStridePhase  = 0.0;
        double m_lastDustSpawnSec = 0.0;
    };
} // namespace MxXiaoMai
