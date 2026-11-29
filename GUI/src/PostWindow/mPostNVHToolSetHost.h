#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

// =============================================================================
// mPostNVHToolSetHost —— NVH工具集 dock 宿主（QStackedWidget 三页，自管理单例）
//
// 三套外壳共用 NVHToolSet dock（openspec add-panel-contribution-analysis D1 /
// add-node-contribution-analysis D2）：页 0=模态贡献量分析外壳
// （mPostNVHContributionPanel）、页 1=面板贡献量分析外壳（mPostPanelContributionPanel）、
// 页 2=节点贡献量分析外壳（mPostNodeContributionPanel）。dock key、主窗注册、
// provider 四件套其余触点全部零改动——原 provider 直交模态外壳，宿主化后 provider
// （mPostNVHContributionPanel 尾部自注册块）改交本类实例，mMechMainWindow
// registerDock("NVH工具集","NVHToolSet") 字节不动，窗口标题维持「NVH工具集」。
// 页懒建：页 0 构造即建（dock 注册期 provider 即取宿主、打开即显示页 0，维持模态
// 外壳启动期常驻现状）；页 1 / 页 2 首次切到才建——仅用模态时不得强建其余外壳。
// 切换语义：每次入口点击按入口置页（Hub 三槽各自 switchTo 后 activateDock）；
// dock 关闭/restoreLayout 后重开由入口重置，无混杂记忆态。
// =============================================================================

#include "mpostwindow_global.h"

#include <QStackedWidget>

namespace PostWindow
{
	class MPOSTWINDOW_EXPORT mPostNVHToolSetHost : public QStackedWidget
	{
		Q_OBJECT

	public:
		//获取单例指针（首次调用时创建；堆常驻无父级，两侧外壳同族习语）
		static mPostNVHToolSetHost* getInstance();

		//析构函数
		~mPostNVHToolSetHost() override;

		//入口置页（幂等，setCurrentIndex）：模态贡献量入口→页 0；面板贡献量
		//入口→页 1；节点贡献量入口→页 2（页懒建）。切换由 Hub 槽驱动，本类不感知
		//dock 开关态
		void switchToModalPage();
		void switchToPanelPage();
		void switchToNodePage();

	private:
		//默认构造函数（私有，单例）：构造即建页 0；页 1 / 页 2 懒建
		explicit mPostNVHToolSetHost(QWidget* parent = nullptr);

		//单例指针
		static mPostNVHToolSetHost* _instance;
	};
} // namespace PostWindow
