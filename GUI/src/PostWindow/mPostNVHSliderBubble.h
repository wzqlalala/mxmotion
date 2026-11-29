#pragma once
//NVH 贡献量外壳「特定频率」滑条气泡（面板/模态两壳共用，change
//nvh-slider-frequency-bubble，2026-11-26 用户裁定）：鼠标拖动、点击轨道、键盘
//调节期间在滑块上方显示当前频率（两位小数）的小气泡，尾巴指向滑块中心并随
//滑块移动；松开鼠标/停手约 1 秒后消失。程序性改写滑条位置（加载回填、图上
//点选、输入框回车）不发鼠标/键盘事件，天然不显示
#pragma execution_character_set("utf-8")

#include "mpostwindow_global.h"

#include <QRect>
#include <QSize>
#include <QString>
#include <functional>

#include <QPointer>

class QSlider;
class QTimer;
class QWidget;

namespace PostWindow
{

//气泡文字：频率两位小数（原型字面 "48.00"）
QString MPOSTWINDOW_EXPORT sliderBubbleText(double frequencyHz);

//气泡落位（全局坐标）：bubbleSize=含尾巴的整体尺寸；handleRect=滑块矩形；
//bounds=可用屏幕；tailAboveOut（可空）=true 表示尾巴朝下（气泡在滑块上方）——
//上方放不下时翻到滑块下方（尾巴朝上）；左右超出屏幕平移夹回
QRect MPOSTWINDOW_EXPORT sliderBubbleGeometry(const QSize& bubbleSize, const QRect& handleRect,
    const QRect& bounds, bool* tailAboveOut);

//滑条位置→频率解析回调（外壳查模型提供）：index=滑条当前位置，解析成功写
//*freqOut 并返回 true；失败（未加载/越界）=不显示
using SliderFrequencyResolver = std::function<bool(int index, double* freqOut)>;

//滑条气泡驱动器：事件过滤器挂在滑条上（事件一律原样放行，滑条自身的跳转/
//拖动/valueChanged 联动不变），持有一个顶层气泡窗口
class MPOSTWINDOW_EXPORT mPostNVHSliderBubble : public QObject
{
public:
    explicit mPostNVHSliderBubble(QObject* parent = nullptr);
    ~mPostNVHSliderBubble() override;

    //挂到滑条（重复调用先解绑旧滑条）；resolver 为空=不显示
    void attach(QSlider* slider, const SliderFrequencyResolver& resolver);

    //立即隐藏（待显示的延迟请求一并取消）
    void hideBubble();

    //观察口（无头测试用）
    bool isBubbleVisible() const;
    QString bubbleText() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    //下一轮事件循环再显示（等滑条处理完按下/移动/按键，按新位置取频率）
    void requestShow();
    //按滑条当前位置解析频率并落位显示
    void showAtSlider();
    //结束交互并隐藏（滑条隐藏/变灰）
    void cancelInteraction();

    QPointer<QSlider> _slider;
    SliderFrequencyResolver _resolver;
    QPointer<QWidget> _bubble;       //顶层气泡窗口（cpp 内私有子类，无父对象，析构自删）
    QTimer* _hideTimer = nullptr;    //键盘调节停手后自动隐藏
    bool _dragging = false;          //左键按住中（MouseMove 只在此态跟随）
    bool _showPending = false;       //延迟显示已排队（合并同一轮内的多次请求）
};

} // namespace PostWindow
