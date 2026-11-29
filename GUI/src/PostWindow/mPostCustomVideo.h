#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mpostwindow_global.h"

//QT
#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>

#include "mPanelBase.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"

//兼容：本库代码引用库外 MechMainWindow 命名空间符号（mPanelBase/FoldSection 等）；
//空定义保证未包含MechMainWindow头文件的编译单元中该命名空间亦已声明（命名空间定义可合并）
namespace MechMainWindow { }
using namespace MechMainWindow;


namespace PostWindow
{
	//2026-11-24 面板精简（用户裁定）：分辨率/背景颜色/"范围"组随离线录制引擎
	//（RecordAnimation 的 setAnimationSize/背景色/setAnimationRect 入参）一并退役
	//——导出改道主视口截帧+ffmpeg 共用链（mPostExportWordPanel::exportAnimationFrames）
	//后这些参数不再有映射对象。保留帧范围/帧速率/格式/保存位置
	class MPOSTWINDOW_EXPORT mPostCustomVideoPanel : public mPanelBase
	{
		Q_OBJECT
	public:
		explicit mPostCustomVideoPanel(QWidget* parent = nullptr);

		//设置帧范围
		void setFrameRange(int min, int max);

		//设置结束帧
		void setEndFrame(int val);

		//导出视频（动画页"导出视频"入口：帧域取动画面板起止帧，其余取面板当前值）
		void slot_aniExportVideo();

		//更新面板数据（打开入口调用：视口绑定兜底+帧域初始化+保存位置回填）
		void updateVideoPanel();

		//更新视频文件名
		QString getNextVideoFilename(const QString& dirPath, const QString& prefix = "视频-", const QString& ext = "avi");

	private:
		//渲染器解析：先按 _curViewName（动画面板广播）查，查不到回落当前激活视口并
		//收养其名（mPostDeformation 同款惯例）——结果页直接打开面板时无人广播，
		//旧实现静默早退即"点击导出无效果"的根因
		REBUILD_PostRend* resolvePostRend();

		//设置视口名称（动画面板广播）
		void setCurViewName(QString viewname);

		//设置路径
		void slot_setScreenshotPath();

		//自定义视频（面板"导出"按钮：截帧+ffmpeg 共用链）
		void slot_customVideo();

	private:
		QString									_filePath;						//视频文件保存路径（导出成功后刷新下一文件名）

		QVBoxLayout*							_mainLayout;
		QSpinBox*								_spinFrameStart;
		QSpinBox*								_spinFrameEnd;
		QSpinBox*								_spinFrameRate;
		QComboBox*								_comboVideoType;
		QLineEdit*								_lineEditFlieName;
		QLineEdit*								_lineEditFilePath;
	};
}
