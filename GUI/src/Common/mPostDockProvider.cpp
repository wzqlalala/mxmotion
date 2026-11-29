#include "mPostDockProvider.h"
#include "mPanelHostProvider.h"
#include "mCenterWindowProvider.h"
#include "IRibbonHost.h"

namespace MechCommon
{
	std::function<QWidget*()>& postTreeDockProvider()
	{
		static std::function<QWidget*()> provider;
		return provider;
	}

	std::function<QWidget*()>& videoDockProvider()
	{
		static std::function<QWidget*()> provider;
		return provider;
	}

	std::function<QWidget*()>& nvhToolSetDockProvider()
	{
		static std::function<QWidget*()> provider;
		return provider;
	}
}

//中心窗口/工具栏提供者（mDockLayoutManager 预设重排钉正工具栏用，见头注释）
namespace MechCommon
{
	std::function<QMainWindow*()>& centerMainWindowProvider()
	{
		static std::function<QMainWindow*()> inst;
		return inst;
	}
	std::function<QToolBar*()>& viewToolBarProvider()
	{
		static std::function<QToolBar*()> inst;
		return inst;
	}
	std::function<QToolBar*()>& viewDisplayBarProvider()
	{
		static std::function<QToolBar*()> inst;
		return inst;
	}
	//动画工具栏壳（anim-tab-v13，见 mCenterWindowProvider.h 注释）
	std::function<QToolBar*()>& animToolBarProvider()
	{
		static std::function<QToolBar*()> inst;
		return inst;
	}
}

//参数面板宿主接口实例持有（mInfoWindow构造注册，见 mPanelHostProvider.h）
namespace MechCommon
{
	IPanelHost*& panelHostRef()
	{
		static IPanelHost* inst = nullptr;
		return inst;
	}
}

//Ribbon宿主接口实例持有（mMenuWidget构造注册，见 IRibbonHost.h；接口居
//MechMainWindow 命名空间——与 IRibbonHost 本体同处，跨模块经头文件引用）
namespace MechMainWindow
{
	IRibbonHost*& ribbonHostRef()
	{
		static IRibbonHost* inst = nullptr;
		return inst;
	}
}

