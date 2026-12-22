#pragma once
class QWidget;
class QObject;
class QEvent;

namespace mxr { class CCSMRendWidget; }
namespace MxMotionExt {
void orientTrialView(mxr::CCSMRendWidget* view,bool zUp);
enum class ViewNavigation { Default, MiddleChord, MiddleOrbit, RightOrbit, Control };
void installViewNavigation(QWidget* window);
ViewNavigation viewNavigation();
void setViewNavigation(ViewNavigation mode, bool remember = false);
// 拾取器在应用过滤器之前收到事件，组合手势需优先分发给同一相机。
bool routeViewNavigation(QObject* target, QEvent* event);
}
