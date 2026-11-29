#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mCustomColorBar.h"
#include "ui_mCustomColorBar.h"

#include "ColorBarWidget.h"
#include "mGlobalSignals.h"
#include "mAppConfiguration.h"
//#include "mxr/data/mPostColorTableData.h"
//#include "mPostCloudPanel.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
#include "mxr/data/IPostRenderDataProxy.h"

#include "mViewportModelManager.h"
#include "mViewportModel.h"
using namespace PostData;



namespace PostWindow
{
	mCustomColorBar::mCustomColorBar(QWidget *parent) : MechMainWindow::mFramelessDialog(parent)
	{
		_ui = new Ui::mCustomColorBar;
		//.ui 顶层布局装进内容容器再交给基类（基类 this 的布局已被标题栏占用，
		//直接 setupUi(this) 会被 Qt 拒绝挂载）
		QWidget* content = new QWidget(this);
		_ui->setupUi(content);
		setContentWidget(content);
		//基类构造已重设窗口标志，置顶需求在此恢复
		setWindowFlag(Qt::WindowStaysOnTopHint, true);
        colorBar_ = new ColorBarWidget();

		_ui->scrollArea->setWidget(colorBar_);

		//连接信号与槽
		connect(_ui->pushButton_default, &QPushButton::clicked, this, &mCustomColorBar::slot_defaultButton);
		connect(_ui->pushButton_ok, &QPushButton::clicked, this, &mCustomColorBar::slot_okButton);
	}

	mCustomColorBar::~mCustomColorBar()
	{;
		if (_ui != nullptr)
		{
			delete _ui;
		}
	}

    void mCustomColorBar::getColorAndValue()
    {
        colorBar_->getColorAndValue();
    }

    void mCustomColorBar::getDefaultColorAndValue(QVector<QColor> colors, QVector<QString> values)
    {
        colorBar_->getDefaultColorAndValue(colors, values);
    }

    void mCustomColorBar::slot_defaultButton()
	{
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;

		QString postName = postRend->getPostDataName();
        // X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
	}

	void mCustomColorBar::slot_okButton()
	{
        colorBar_->setEditlineHide();
		
		//设置模型颜色
		this->close();
	}

	void mCustomColorBar::mousePressEvent(QMouseEvent *event)
	{
        colorBar_->setEditlineHide();
	}

    void mCustomColorBar::getColorBarNum()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;
        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

		QString postName = postRend->getPostDataName();
        // X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

}