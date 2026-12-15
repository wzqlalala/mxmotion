#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

//QT
#include <QString>
#include <QStringList>
#include <QToolButton>

#include "mCommon_global.h"

class QMenu;

namespace MechMainWindow
{
	class mGroupWidget;
	class RibbonPage;

	/*
	* 后处理独立页键（"显示"/"选择"/"模型"）：PostWindow 贡献的后处理页与前处理同名页
	* 完全分离，页键加 "#Post" 后缀避免与 m_StaWidMap 中前处理同名页冲突；
	* 页签文本仍为"显示"/"选择"/"模型"（页签名单用显示名），mMenuWidget 按当前工作
	* 模式把页签文本解析到对应页键（见 mMenuWidget::pageForTabText）
	*/
	inline constexpr const char* kPostDisplayPageKey = "显示#Post";
	inline constexpr const char* kPostSelectPageKey = "选择#Post";
	inline constexpr const char* kPostModelPageKey = "模型#Post";

	/*
	* Ribbon宿主接口（mMenuWidget实现）
	* 用途：后处理菜单页自mMenuWidget增量迁出（mPostMenuContributor），
	* 迁出的页面构建代码只依赖本接口构建Ribbon页，不依赖mMenuWidget本身；
	* 后续Ribbon基础类下沉共享层时，本接口随之下沉，实现方不变。
	*/
	class IRibbonHost
	{
	public:
		virtual ~IRibbonHost() = default;

		/*
		* 创建Ribbon页并注册页名（同名页已存在时直接复用，不重复创建）
		*/
		virtual RibbonPage* createRibbonPage(const QString& name) = 0;

		/*
		* 在指定页上新增选项组（页不存在返回nullptr）
		*/
		virtual mGroupWidget* addGroup(QString menuName, QString txtGroupTitle) = 0;

		/*
		* 统一设置工具按钮图标/悬浮提示，尺寸由按钮形态与主题档位管理
		*（QAbstractButton 兼容 QToolButton 与全自绘 mRibbonButton）
		*/
		virtual void setQToolButton(QToolButton* btn, QString name, QString image, QString describe,
			Qt::ToolButtonStyle style = Qt::ToolButtonTextUnderIcon) = 0;

		/*
		* 切换当前显示页（常驻页切固定页签，非常驻页占最右动态页签位）
		*/
		virtual void switchToPage(const QString& name) = 0;

		/*
		* 为控件安装悬浮提示（封装宿主侧 TooltipInstaller，贡献者无需依赖提示控件实现）
		*/
		virtual void installTooltip(QWidget* target, const QString& name, const QString& image,
			const QString& describe, int msec = 200) = 0;

		/*
		* 只读查询：当前页签文本（无页签/实现未支持时返回空串）。
		* 视口上下文恢复（菜单栏落页签判据与 E2E 断言）经此读菜单栏，
		* PostWindow 不反依赖 MainWindow
		*/
		virtual QString currentTabText() const { return QString(); }

		/*
		* 只读查询：当前页签栏全部文本（按页签顺序）
		*/
		virtual QStringList tabTexts() const { return QStringList(); }

		/*
		* 扩展工作台接入：定制前处理常驻页签顺序名单及默认激活页签
		*/
		virtual void setPreResidentTabNames(const QStringList& names,
			const QString& defaultLandingTab = QString())
		{
			Q_UNUSED(names);
			Q_UNUSED(defaultLandingTab);
		}

		/*
		* 扩展工作台接入：获取顶部“文件”主菜单及其“导入”/“导出”子菜单以追加专属文件入口
		*/
		virtual QMenu* fileMenu() const { return nullptr; }
		virtual QMenu* fileImportMenu() const { return nullptr; }
		virtual QMenu* fileExportMenu() const { return nullptr; }

		/*
		* 扩展工作台接入：获取“主页”指定序号分组（0=文件, 1=创建, 2=布局, 3=工具）
		*/
		virtual mGroupWidget* homeGroup(int index) const
		{
			Q_UNUSED(index);
			return nullptr;
		}

		/*
		* 扩展工作台接入：定制“关于”菜单项与弹窗产品文案
		*/
		virtual void setAboutBranding(const QString& actionText, const QString& dialogTitle,
			const QString& summaryText, const QString& detailText)
		{
			Q_UNUSED(actionText);
			Q_UNUSED(dialogTitle);
			Q_UNUSED(summaryText);
			Q_UNUSED(detailText);
		}
	};

	//Ribbon宿主接口实例持有（mMenuWidget构造时注册，与 panelHostRef 同一做法）
	COMMON_EXPORT IRibbonHost*& ribbonHostRef();
}
