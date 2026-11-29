#include "mPostAnimationMenuWidget.h"

//Post
#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mPostDataManager.h"

#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
#include "mxr/view/REBUILD_PostModelRender.h"

//PreData
#include "mViewportModel.h"
#include "mViewportModelManager.h"

//MechCommon;
#include "mMechGlobalSignals.h"

//CustomTooltip
#include "mCustomTooltip.h"
#include "mOtherFunction.h"
using namespace PostData;


using namespace MechPreData;
using namespace MechCommon;

namespace PostWindow
{
	PostWindow::mPostAnimationMenuWidget::mPostAnimationMenuWidget(QWidget* parent)
		: QWidget(parent)
	{
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::setAnimationMenuStatus, this, &mPostAnimationMenuWidget::setAnimationMenuStatus);
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateAnimationMenuGUI, this, &mPostAnimationMenuWidget::updateAnimationMenuGUI);
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::pauseAnimation, this, &mPostAnimationMenuWidget::pauseAnimation);
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateAnimationHideFailedElementGUI, this, &mPostAnimationMenuWidget::setHideFailedElement);

	}

	void mPostAnimationMenuWidget::setAnimationMenuStatus(bool isGenerate)
	{
		if (isGenerate)
		{
			_btnPlay->setEnabled(isGenerate);
			_btnExportVideo->setEnabled(isGenerate);
			_btnCustomVideo->setEnabled(isGenerate);
			if (_checkHideFailedElement != nullptr)
				_checkHideFailedElement->setEnabled(isGenerate);
		}
		else
		{
			_btnFirst->setEnabled(isGenerate);
			_btnPrevious->setEnabled(isGenerate);
			_btnNext->setEnabled(isGenerate);
			_btnLast->setEnabled(isGenerate);
			_btnPlay->setEnabled(isGenerate);
			_comboRange->setEnabled(isGenerate);
			_checkLoopPlay->setEnabled(isGenerate);
			_sliderRate->setEnabled(isGenerate);
			_lineEditRate->setEnabled(isGenerate);
			_btnExportVideo->setEnabled(isGenerate);
			_btnCustomVideo->setEnabled(isGenerate);
			if (_checkHideFailedElement != nullptr)
				_checkHideFailedElement->setEnabled(isGenerate);
		}
	}

	void mPostAnimationMenuWidget::updateAnimationMenuGUI(QString view)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(view);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostAnimationMenuWidget::pauseAnimation()
	{
		//暂停播放
		if (_btnPlay->isChecked())
		{
			_btnPlay->clicked();
			_btnPlay->setChecked(false);
		}

	}

	void mPostAnimationMenuWidget::setHideFailedElement(bool checked)
	{
		if (_checkHideFailedElement != nullptr)
		{
			_checkHideFailedElement->blockSignals(true);
			_checkHideFailedElement->setChecked(checked);
			_checkHideFailedElement->blockSignals(false);
		}
	}
}
