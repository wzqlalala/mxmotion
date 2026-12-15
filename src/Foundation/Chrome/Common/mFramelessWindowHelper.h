#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

/*
* 自绘标题栏窗口框架助手（mFramelessWindowHelper）
* 背景：Qt 原生标题栏无法跟随主题换色，主窗与对话框统一改为自绘标题栏。
* 本助手提供一套可复用的窗口化能力，供主窗口（mMechMainWindow）与对话框
* 基类（mFramelessDialog）共同接入：
*   - installFrameless()：保留原生窗口框架（WS_THICKFRAME/WS_CAPTION），
*     不设置 Qt::FramelessWindowHint，从而 DWM 阴影、边框拖拽动画、
*     Aero Snap、最大化/还原动画全部由系统原生提供
*   - handleNativeEvent()：清零非客户区（去原生标题栏）、提供边缘缩放
*     命中带、最大化几何钳制、首次显示时向 DWM 声明框架延伸以保留阴影
* 标题栏颜色取自 UiPalette，切主题后由 ThemeManager::applyTitleBarTheme
* 重发。
*/

#include "mCommon_global.h"

#include <QWidget>

class QBoxLayout;

namespace MechMainWindow
{
	namespace FramelessWindowHelper
	{
		/*
		* 安装自绘标题栏窗口标志：保留原生框架（不用 FramelessWindowHint），
		* 仅保留 Window/MinMax/Close 能力位。必须在窗口 show 之前调用。
		* 幂等重入安全：用部件属性标记已安装，宿主代码/第三方库（qtads 浮动
		* 容器等）若再改窗口标志触发句柄重建时重进本函数不再叠加/重建
		*（否则旧句柄因 NCCALCSIZE 清零时序落空而残留原生标题栏——双标题栏）。
		*/
		COMMON_EXPORT void installFrameless(QWidget* window);

		/*
		* 处理 Windows 原生消息（WM_NCCALCSIZE 清零非客户区、WM_NCHITTEST
		* 边缘缩放、WM_GETMINMAXINFO 最大化钳制、WM_SHOWWINDOW 阴影声明）。
		* 在宿主 nativeEvent 中调用；返回 true 表示消息已消费。
		*/
		COMMON_EXPORT bool handleNativeEvent(QWidget* wnd, void* message, long* result);

		/*
		* 模态存活期置顶挂起（RAII）：构造时把本应用全部可见置顶窗
		*（Qt::WindowStaysOnTopHint，excludeWindow 除外）临时摘出置顶带，
		* 析构时原样恢复。供应用模态提示框（mFramelessMessageBox）使用：
		* 提示框本身不再全局置顶（全局置顶会压住其它软件的窗口——2026-11-24
		* 用户裁定为错误层级），层级改由原生窗口归属保证（归父窗所有，仅高于
		* 父窗、可被其它软件盖住）；而本应用自己的置顶窗族（PostCurve 打开
		* 曲线/模板曲线/图层管理等）若盖住模态提示框，应用模态禁输入即成
		* "盖着点不了"假死（2026-11-05 用户实报），故提示框存活期间摘其置顶。
		* Win 端走 SetWindowPos 只动 WS_EX_TOPMOST 位（句柄不重建、不闪烁、
		* 不抢焦点）；其它平台按 Qt 旗标位切换。
		*/
		class COMMON_EXPORT TopmostSuspension
		{
		public:
			explicit TopmostSuspension(const QWidget* excludeWindow = nullptr);
			~TopmostSuspension();
			TopmostSuspension(const TopmostSuspension&) = delete;
			TopmostSuspension& operator=(const TopmostSuspension&) = delete;

		private:
			struct Data;         // 悬窗清单，见 .cpp
			Data* m_data;
		};
	}
}
