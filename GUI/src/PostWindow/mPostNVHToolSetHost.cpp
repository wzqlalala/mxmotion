//-----------------------------------------------------------------------------
// mPostNVHToolSetHost —— NVH工具集 dock 宿主实现（三页=模态/面板/节点外壳，design D1）
//-----------------------------------------------------------------------------
#include "mPostNVHToolSetHost.h"

#include "mPostNVHContributionPanel.h"      //页 0（模态贡献量分析外壳）
#include "mPostPanelContributionPanel.h"    //页 1（面板贡献量分析外壳，懒建）
#include "mPostNodeContributionPanel.h"     //页 2（节点贡献量分析外壳，懒建）

namespace PostWindow
{
	//单例（堆常驻无父级，模态/面板/节点外壳同族习语）
	mPostNVHToolSetHost* mPostNVHToolSetHost::_instance = nullptr;

	mPostNVHToolSetHost* mPostNVHToolSetHost::getInstance()
	{
		if (_instance == nullptr) {
			_instance = new mPostNVHToolSetHost();
		}
		return _instance;
	}

	mPostNVHToolSetHost::~mPostNVHToolSetHost()
	{
		_instance = nullptr;
	}

	mPostNVHToolSetHost::mPostNVHToolSetHost(QWidget* parent)
		: QStackedWidget(parent)
	{
		//页 0 构造即建：dock 注册期 provider 即取本宿主、打开即显示模态页（原
		//provider 直交模态外壳，启动期常驻现状不变）；页 1 / 页 2 不建——仅用模态
		//时不得强建面板 / 节点外壳（懒建纪律，design D1 / D2）
		addWidget(mPostNVHContributionPanel::getInstance());
	}

	void mPostNVHToolSetHost::switchToModalPage()
	{
		setCurrentIndex(0);
	}

	void mPostNVHToolSetHost::switchToPanelPage()
	{
		//页 1 懒建：首次切到面板入口才 getInstance
		if (count() < 2)
			addWidget(mPostPanelContributionPanel::getInstance());
		setCurrentIndex(1);
	}

	void mPostNVHToolSetHost::switchToNodePage()
	{
		//页 2 懒建：首次切到节点入口才 getInstance（页 1 须先在位，索引才稳定）
		if (count() < 2)
			addWidget(mPostPanelContributionPanel::getInstance());
		if (count() < 3)
			addWidget(mPostNodeContributionPanel::getInstance());
		setCurrentIndex(2);
	}
} // namespace PostWindow
