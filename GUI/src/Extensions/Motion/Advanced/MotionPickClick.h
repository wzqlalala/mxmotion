#pragma once
namespace MechMainWindow {
class mPickWidgetController;
class mPointPickerWidget;
class mDirectionSelectorWidget;
}
namespace MxMotionExt::Trial {
// 首次单击若只激活视口，在公共拾取器仍然为空时补读同一位置。
// 公共多选器未收到单击时补读同一位置，仅追加新选中的零件。
void assistPartsPick(MechMainWindow::mPickWidgetController* picker);
void assistEdgePick(MechMainWindow::mPickWidgetController* picker);
void assistPointPick(MechMainWindow::mPointPickerWidget* widget);
void assistDirectionPick(MechMainWindow::mDirectionSelectorWidget* widget);
}
