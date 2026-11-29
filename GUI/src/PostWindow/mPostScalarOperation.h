#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mpostwindow_global.h"

//QT
#include <QWidget>
#include <QVBoxLayout>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QPointer>

#include "mPanelBase.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"


//兼容：本库代码引用库外 MechMainWindow 命名空间符号（mPanelBase/FoldSection 等）；
//空定义保证未包含MechMainWindow头文件的编译单元中该命名空间亦已声明（命名空间定义可合并）
namespace MechMainWindow { }
using namespace MechMainWindow;



namespace PostWindow
{
	class MPOSTWINDOW_EXPORT mPostScalarOperationPanel : public mPanelBase
	{
		Q_OBJECT
	public:
		explicit mPostScalarOperationPanel(QWidget* parent = nullptr);

		void newScalarPanel(int caseid);

		//设置当前视图
		void setCurViewName(const QString& viewName);

	/*
	* 按定义 id 装载进入编辑（树"派生工况"分支单击回编入口，corpus 独立桥
	* 重接纳入派生工况族）：绑定后处理上下文并回显运算符/标量值。
	*/
	void editDefinition(int definitionId);

	private slots:
		//创建视口
		void slot_createScalarViewport(QString viewport);

		//生成标量运算
		void slot_generateScalar();

	signals:

	private:
		void setShowMode();
		QString getCloudViewName(const QString& viewName);

		/** corpus 独立桥上下文绑定（视口→postName→q 会话判活；步序列/包络面板同径） */
		void resolveContext(REBUILD_PostRend* postRend);

		QPointer<mxr::REBUILD_PostRend>			_curPostRend{};				//当前激活窗口

		QString									_postName;					//当前结果数据名（q 会话名键；空=无有效上下文）
		int										_storeKey = -1;				//派生工况 store 桶键（modelDataID）
		int										_editingId = -1;			//当前编辑定义（store 定义 id；生成时自动建/覆写）

	QVBoxLayout*								_mainLayout;
	QComboBox*								_opCombo;						//运算符
	QLineEdit*								_valueEdit;						//标量数值
	QPushButton*							_buttonGenerate;				//生成按钮

	};
}
