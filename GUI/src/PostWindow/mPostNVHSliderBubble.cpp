#include "mPostNVHSliderBubble.h"

#include <QApplication>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QScreen>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTimer>

#include <cmath>

#include "UiPalette.h"   //MxFunctions::UiPalette 气泡三色（paint 时取，切主题即时生效）

namespace PostWindow
{

namespace
{

constexpr int kFontPx = 12;        //文字像素字号（家族 QSS px 口径）
constexpr int kPadH = 6;           //左右内边距
constexpr int kPadV = 4;           //上下内边距
constexpr int kRadius = 4;         //圆角半径
constexpr int kTailW = 10;         //尾巴宽
constexpr int kTailH = 4;          //尾巴高
constexpr int kTailGap = 2;        //尾巴尖与滑块间隙（不压滑块）
constexpr int kAutoHideMs = 1000;  //键盘调节停手后自动隐藏延时

//顶层气泡窗口：圆角矩形 + 等腰尾巴合并成一条轮廓后一次填充描边（交界处无
//内线）。窗口形态沿用 mRoundTooltip 已验证的写法，另加不截鼠标（拖动期间鼠标
//由滑条抓取）
class SliderBubbleWindow : public QWidget
{
public:
    SliderBubbleWindow()
        : QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint
              | Qt::WindowDoesNotAcceptFocus | Qt::WindowStaysOnTopHint)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        QFont bubbleFont = QApplication::font();
        bubbleFont.setPixelSize(kFontPx);
        setFont(bubbleFont);
    }

    QString text() const
    {
        return _text;
    }

    //按文字量整体尺寸（含尾巴）
    QSize fit(const QString& text)
    {
        _text = text;
        const QFontMetricsF metrics(font());
        const int width = static_cast<int>(std::ceil(metrics.horizontalAdvance(text)))
            + 2 * kPadH + 2;   //+2 两侧边线
        const int height = static_cast<int>(std::ceil(metrics.height()))
            + 2 * kPadV + 2 + kTailH;
        return QSize(width, height);
    }

    //tailAbove=尾巴朝下（气泡在滑块上方）；tailTipX=尾巴尖 x（窗口坐标）
    void setTail(bool tailAbove, int tailTipX)
    {
        _tailAbove = tailAbove;
        _tailTipX = tailTipX;
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event)
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const qreal w = width();
        const qreal h = height();
        const qreal bodyTop = _tailAbove ? 0.0 : static_cast<qreal>(kTailH);
        const QRectF body(0.5, bodyTop + 0.5, w - 1.0, h - kTailH - 1.0);
        //尾巴尖 x 夹回矩形内（气泡被屏幕边缘平移后尖仍在身上）
        const qreal tipMargin = kRadius + kTailW / 2.0;
        const qreal tipX = qBound(tipMargin, static_cast<qreal>(_tailTipX), w - tipMargin);
        QPainterPath shape;
        shape.addRoundedRect(body, kRadius, kRadius);
        QPainterPath tail;
        if (_tailAbove) {
            tail.moveTo(tipX - kTailW / 2.0, body.bottom());
            tail.lineTo(tipX, h - 0.5);
            tail.lineTo(tipX + kTailW / 2.0, body.bottom());
        } else {
            tail.moveTo(tipX - kTailW / 2.0, body.top());
            tail.lineTo(tipX, 0.5);
            tail.lineTo(tipX + kTailW / 2.0, body.top());
        }
        tail.closeSubpath();
        shape = shape.united(tail);
        painter.fillPath(shape, QColor(MxFunctions::UiPalette::surfaceHex()));
        painter.setPen(QPen(QColor(MxFunctions::UiPalette::borderHex()), 1.0));
        painter.drawPath(shape);
        painter.setPen(QColor(MxFunctions::UiPalette::textHex()));
        painter.drawText(body.toRect(), Qt::AlignCenter, _text);
    }

private:
    QString _text;
    bool _tailAbove = true;
    int _tailTipX = 0;
};

//方向键/Home/End/PageUp/PageDown：滑条自身会据此改值的键
bool isSliderStepKey(int key)
{
    switch (key) {
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Home:
    case Qt::Key_End:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
        return true;
    default:
        return false;
    }
}

} // namespace

QString sliderBubbleText(double frequencyHz)
{
    return QString::number(frequencyHz, 'f', 2);
}

QRect sliderBubbleGeometry(const QSize& bubbleSize, const QRect& handleRect,
    const QRect& bounds, bool* tailAboveOut)
{
    const int width = qMax(1, bubbleSize.width());
    const int height = qMax(1, bubbleSize.height());
    const bool tailAbove = handleRect.top() - kTailGap - height >= bounds.top();
    if (tailAboveOut != nullptr) {
        *tailAboveOut = tailAbove;
    }
    const int maxX = qMax(bounds.left(), bounds.left() + bounds.width() - width);
    const int x = qBound(bounds.left(), handleRect.center().x() - width / 2, maxX);
    const int y = tailAbove ? handleRect.top() - kTailGap - height
                            : handleRect.bottom() + 1 + kTailGap;
    return QRect(x, y, width, height);
}

mPostNVHSliderBubble::mPostNVHSliderBubble(QObject* parent)
    : QObject(parent)
{
    _hideTimer = new QTimer(this);
    _hideTimer->setSingleShot(true);
    _hideTimer->setInterval(kAutoHideMs);
    connect(_hideTimer, &QTimer::timeout, this, &mPostNVHSliderBubble::hideBubble);
    //应用焦点离开滑条（非拖动态）→隐藏：键盘气泡停手前点了别处不再挂着
    connect(qobject_cast<QApplication*>(qApp), &QApplication::focusChanged, this,
        [this](QWidget*, QWidget* now) {
            if (!_dragging && now != _slider.data()) {
                hideBubble();
            }
        });
}

mPostNVHSliderBubble::~mPostNVHSliderBubble()
{
    if (_slider != nullptr) {
        _slider->removeEventFilter(this);
    }
    delete _bubble.data();
}

void mPostNVHSliderBubble::attach(QSlider* slider, const SliderFrequencyResolver& resolver)
{
    if (_slider != nullptr) {
        _slider->removeEventFilter(this);
    }
    cancelInteraction();
    _slider = slider;
    _resolver = resolver;
    if (_slider != nullptr) {
        _slider->installEventFilter(this);
    }
}

void mPostNVHSliderBubble::hideBubble()
{
    _showPending = false;
    _hideTimer->stop();
    if (_bubble != nullptr) {
        _bubble->hide();
    }
}

bool mPostNVHSliderBubble::isBubbleVisible() const
{
    return _bubble != nullptr && _bubble->isVisible();
}

QString mPostNVHSliderBubble::bubbleText() const
{
    return _bubble != nullptr ? static_cast<SliderBubbleWindow*>(_bubble.data())->text()
                              : QString();
}

bool mPostNVHSliderBubble::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != _slider.data()) {
        return QObject::eventFilter(watched, event);
    }
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        //左键按下（含点击轨道跳转）：记拖动态，等滑条处理完再按新位置显示
        auto* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            _dragging = true;
            requestShow();
        }
        break;
    }
    case QEvent::MouseMove:
        //悬停也会来 MouseMove（QSS :hover 令滑条开鼠标跟踪）——只认拖动态
        if (_dragging) {
            requestShow();
        }
        break;
    case QEvent::MouseButtonRelease: {
        auto* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            _dragging = false;
            hideBubble();
        }
        break;
    }
    case QEvent::KeyPress: {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        if (isSliderStepKey(keyEvent->key())) {
            requestShow();
            _hideTimer->start(kAutoHideMs);   //每次按键重启自动隐藏
        }
        break;
    }
    case QEvent::Hide:
    case QEvent::EnabledChange:
        //2D 档整行隐藏 / 滑条变灰
        if (event->type() == QEvent::Hide || !_slider->isEnabled()) {
            cancelInteraction();
        }
        break;
    default:
        break;
    }
    return false;   //事件原样放行，滑条自身的跳转/拖动/联动不变
}

void mPostNVHSliderBubble::requestShow()
{
    _hideTimer->stop();
    if (_showPending) {
        return;
    }
    _showPending = true;
    QTimer::singleShot(0, this, [this]() {
        if (!_showPending) {
            return;
        }
        _showPending = false;
        showAtSlider();
    });
}

void mPostNVHSliderBubble::showAtSlider()
{
    QSlider* slider = _slider.data();
    if (slider == nullptr || !slider->isEnabled() || !slider->isVisible() || !_resolver) {
        return;
    }
    double frequency = 0.0;
    if (!_resolver(slider->value(), &frequency)) {
        return;   //未加载/越界=不显示
    }
    if (_bubble.isNull()) {
        _bubble = new SliderBubbleWindow();
    }
    auto* bubble = static_cast<SliderBubbleWindow*>(_bubble.data());
    const QSize size = bubble->fit(sliderBubbleText(frequency));

    //滑块矩形：样式度量的柄位置（QSS 定义的柄尺寸经由 subControlRect 生效，
    //与实际绘制位置一致）
    QStyleOptionSlider option;
    option.initFrom(slider);
    option.orientation = slider->orientation();
    option.minimum = slider->minimum();
    option.maximum = slider->maximum();
    option.sliderPosition = slider->sliderPosition();
    option.sliderValue = slider->value();
    option.singleStep = slider->singleStep();
    option.pageStep = slider->pageStep();
    option.tickPosition = slider->tickPosition();
    option.tickInterval = slider->tickInterval();
    option.subControls = QStyle::SC_SliderHandle;
    QRect handle = slider->style()->subControlRect(
        QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, slider);
    if (handle.isEmpty()) {
        handle = QRect(slider->width() / 2 - 7, 0, 14, slider->height());
    }
    const QRect handleGlobal(handle.topLeft() + slider->mapToGlobal(QPoint()), handle.size());

    const QScreen* screen = QGuiApplication::screenAt(handleGlobal.center());
    const QRect bounds = (screen != nullptr ? screen : QGuiApplication::primaryScreen())
        ->availableGeometry();
    bool tailAbove = true;
    const QRect geometry = sliderBubbleGeometry(size, handleGlobal, bounds, &tailAbove);
    bubble->setTail(tailAbove, handleGlobal.center().x() - geometry.left());
    bubble->setGeometry(geometry);
    if (!bubble->isVisible()) {
        bubble->show();
    } else {
        bubble->update();
    }
}

void mPostNVHSliderBubble::cancelInteraction()
{
    _dragging = false;
    hideBubble();
}

} // namespace PostWindow
