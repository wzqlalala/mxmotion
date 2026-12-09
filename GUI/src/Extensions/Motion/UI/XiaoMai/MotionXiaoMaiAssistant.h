#pragma once
#pragma execution_character_set("utf-8")
#include "MotionBaseCompat.h"


#include <QColor>
#include <QElapsedTimer>
#include <QPixmap>
#include <QPoint>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

namespace MxMotionExt {

enum class XiaoMaiMood : int {
    Idle = 0,
    Happy = 1,
    Thinking = 2,
    Alert = 3
};

enum class XiaoMaiExpression : int {
    Normal = 0,     // Cute glowing round eyes + cursor eye-tracking + natural blink
    Happy = 1,      // Curved ^ ^ smiling eyes + rosy cheeks + wide grin
    Wink = 2,       // Playful single-eye wink ^ • + cheerful grin
    Thinking = 3,   // Rotating cyan/gold calculation rings in eyes + focused mouth
    Surprised = 4,  // Enlarged sparkling O O eyes + small o mouth
    Alert = 5,      // Slanted warning brows + pulsing coral-amber eyes + ! hologram
    Sleepy = 6,     // Relaxed curved - - closed eyes + floating Zzz
    StarEyes = 7    // Spinning golden 4-point star eyes + celebration grin
};

enum class XiaoMaiAction : int {
    Float = 0,         // Gentle hover + subtle breathing
    WaveHello = 1,     // Friendly sway + double-hop + waving sparkle arc
    CelebrateJump = 2, // Squash-and-stretch twin jump + confetti/star burst
    ScanInspect = 3,   // Hovering patrol glide + sweeping cyan laser scan beam
    HeadNod = 4,       // Affirmative crisp double-nod
    SpinFlip = 5,      // Playful 360-degree airborne spin + elastic landing
    NapDoze = 6,       // Tilted low hover + drifting Zzz particles
    RunLeft = 7,       // Energetic sprint left (triggered by dragging left)
    RunRight = 8       // Energetic sprint right (triggered by dragging right)
};

class MX_EXT_MOTION_EXPORT XiaoMaiAssistant final : public QWidget {
    Q_OBJECT
public:
    explicit XiaoMaiAssistant(QWidget* hostWindow);
    ~XiaoMaiAssistant() override;

    void setMood(XiaoMaiMood mood);
    XiaoMaiMood mood() const { return mood_; }
    void playAction(XiaoMaiAction action, XiaoMaiExpression expr, int durationMs = 2600);
    void triggerExpression(XiaoMaiExpression expr, int durationMs = 2400);
    void setDarkTheme(bool dark);

    void showSpeechBubble(const QString& text, int durationMs = 5500);
    void hideSpeechBubble();
    void setChatOpen(bool open);
    bool isChatOpen() const;
    QWidget* chatWindow() const;
    void setUserEnabled(bool enabled);
    bool isUserEnabled() const { return userEnabled_; }
    void appendAssistantMessage(const QString& text, bool offerUndo = false, const QString& undoNote = QString());
    void sendProgrammaticPrompt(const QString& prompt);
    void beginPendingAssistantMessage(const QString& liveStatus);
    void updatePendingAssistantMessage(const QString& liveStatus, const QString& liveReply = QString());
    void finishPendingAssistantMessage(const QString& finalReply,
                                       const QString& thinkingTrace = QString(),
                                       bool offerUndo = false,
                                       const QString& undoNote = QString());
    void setModelStatusText(const QString& modelBadge);
    void setWideChatMode(bool wide);
    bool isWideChatMode() const;
    void setHostFollowEnabled(bool enabled);
    void resetDefaultAnchor();
    void syncToHostGeometry();
    void compositeOnto(QPainter& painter, const QPoint& hostTopLeftGlobal) const;
    bool saveExpressionShowcasePng(const QString& pngPath);

    // Callback returning XiaoMai's reply for a user prompt or quick-action key
    void setQueryHandler(std::function<QString(const QString& prompt, bool isQuickAction)> handler);

signals:
    void quickActionRequested(const QString& actionId);
    void visibilityToggled(bool visible);
    void chatCleared();
    void cancelInferenceRequested();
    void undoAiEditRequested();
    void nodeLinkClicked(int nodeNumber);
    void elementLinkClicked(int elementIndex);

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
    struct FxParticle {
        double x = 0.0;
        double y = 0.0;
        double vx = 0.0;
        double vy = 0.0;
        double life = 0.0;
        double maxLife = 1.0;
        double size = 4.0;
        QColor color;
        int kind = 0; // 0=sparkle star, 1=confetti dot, 2=Zzz letter, 3=question/exclamation, 4=run dust puff
    };

    struct RigPose {
        double bodyOffX = 0.0;
        double bodyOffY = 0.0;
        double bodyRotDeg = 0.0;
        double bodyScaleX = 1.0;
        double bodyScaleY = 1.0;
        double headTiltDeg = 0.0;
        double headOffY = 0.0;
        double leftArmDeg = 0.0;   // + = raises outward/upward
        double rightArmDeg = 0.0;  // - = raises outward/upward
        double leftLegDeg = 0.0;   // + = kicks outward left
        double rightLegDeg = 0.0;  // - = kicks outward right
    };

    class SpeechBubbleWidget;
    class ChatDrawerWidget;

    void tickAnimation();
    void spawnBurstParticles(int count, bool celebratory);
    void spawnRunDustPuff(int runDir);
    void positionPopups();
    void handleUserMessage(const QString& text, bool isQuickAction = false);
    RigPose computeTargetPose(XiaoMaiAction act, XiaoMaiExpression expr,
                              double actProgress, double phaseRad,
                              double eyeLookX, double eyeLookY) const;
    void paintCharacterScene(QPainter& p, const QRectF& canvasRect,
                             XiaoMaiAction act, XiaoMaiExpression expr,
                             const RigPose& pose, double phaseRad, double ringDeg,
                             double blinkProg, double eyeLookX, double eyeLookY,
                             const QVector<FxParticle>& particles, bool showPill) const;
    void paintVisorExpression(QPainter& p, const QRectF& spriteRect,
                              XiaoMaiExpression expr, double phaseRad,
                              double blinkProg, double eyeLookX, double eyeLookY) const;
    XiaoMaiExpression effectiveExpression() const;
    XiaoMaiAction effectiveAction() const;

    QWidget* hostWindow_ = nullptr;
    QPixmap avatarPixmap_;
    QPixmap blankFacePixmap_;
    QPixmap headPixmap_;
    QPixmap torsoPixmap_;
    QPixmap armLPixmap_;
    QPixmap armRPixmap_;
    QPixmap legLPixmap_;
    QPixmap legRPixmap_;
    RigPose curPose_;
    QTimer* animTimer_ = nullptr;
    QTimer* bubbleTimer_ = nullptr;
    SpeechBubbleWidget* bubble_ = nullptr;
    ChatDrawerWidget* chatDrawer_ = nullptr;
    std::function<QString(const QString&, bool)> queryHandler_;

    XiaoMaiMood mood_ = XiaoMaiMood::Idle;
    XiaoMaiAction activeAction_ = XiaoMaiAction::Float;
    XiaoMaiExpression activeExpr_ = XiaoMaiExpression::Normal;
    double actionElapsed_ = 0.0;
    double actionDuration_ = 0.0; // <= 0 means persistent until mood/action changes
    bool darkTheme_ = false;
    bool followHost_ = true;
    bool hovered_ = false;
    bool dragging_ = false;
    bool movedDuringDrag_ = false;
    bool dragRunActive_ = false;
    int dragRunDir_ = 1; // -1 = running left, +1 = running right
    double dragVelX_ = 0.0;
    double runStridePhase_ = 0.0;
    double lastDustSpawnSec_ = 0.0;
    QPoint dragStartGlobal_;
    QPoint lastDragGlobal_;
    QPoint widgetStartGlobal_;
    QElapsedTimer dragMoveClock_;
    int pokeCounter_ = 0;

    // Anchor relative to hostWindow_'s bottom-right corner
    int anchorFromRight_ = 20;
    int anchorFromBottom_ = 42;
    bool userEnabled_ = false;
    bool wasChatOpenBeforeMinimize_ = false;

    // Live animation kinematics
    double phaseRad_ = 0.0;
    double ringAngleDeg_ = 0.0;
    double bounceVel_ = 0.0;
    double bounceOff_ = 0.0;
    double blinkProgress_ = 0.0; // 0 = open, 1 = closed
    double nextBlinkAt_ = 3.2;
    double elapsedSec_ = 0.0;
    double idleSec_ = 0.0;
    double nextAutonomousAt_ = 11.5;
    double eyeLookX_ = 0.0;
    double eyeLookY_ = 0.0;
    QVector<FxParticle> particles_;
};

} // namespace MxMotionExt
