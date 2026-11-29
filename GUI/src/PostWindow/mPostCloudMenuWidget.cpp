#include "mPostCorpusUiHelpers.h"   // q 元数据共享件（db 折回已随库族退役删）
#include "mPostCloudMenuWidget.h"
#include <cmath>

//Post
#include "mPostDataManager.h"
#include "mIMxdbFile1.h"
#include "mPostBridgeAttach.h"   // X1 1d-D: V2 render-session dispatch (attachPostModelDispatch)
#include "mPostEnumType.h"   // X1 件3：oneCaseInfo 工况信息迁入存续头（_caseInfos 全型消费）
// （mIMxdbFile1.h 所在的 PostIOFile 目录）命中 MIOFile 版枚举，先于本行会被 Common 版遮蔽
#include "mMxdbThread.h"
#include "mPostInfoHub.h"
#include "mPostValueProvider.h"
#include "mPost3DResult.h"
#include "CameraManager.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
#include "mCommonFunctions.h"   // S5：G5 台账寻址助手（PostCommon）
// S5 门面直接替换：REBUILD_PostRenderSession 转私有实现宿主（mxrPrivate），公开会话头
// 已删除——会话访问唯一通道=REBUILD_PostRend::getPostRender()（值类型在
// REBUILD_PostRenderTypes.h，已随公开门面头带入）
#include "mxr/view/REBUILD_PostModelRender.h"

//PreData
#include "mViewportModel.h"
#include "mViewportModelManager.h"

//MechCommon;
#include "mMechGlobalSignals.h"

//CustomTooltip
#include "mCustomTooltip.h"

//function
#include "mAppConfiguration.h"
#include "mOtherFunction.h"
#include "mPostDeformation.h"
#include "mGlobalSignals.h"

using namespace MechPreData;
using namespace PostData;
using namespace MechCommon;
using namespace MIOFile;

namespace
{
	// mxdb 新旧分支读数据失败的历史行为是静默（切变量无图例无颜色变化无从排查），
	// 统一落输出窗口；文案口径与 mPost3DResultPanel::slot_showCloud native 分支一致
	void reportCloudMenuReadFailure(int frame, const QString& varstr, const QString& compostr,
		const QString& postPathName)
	{
		const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
		mGlobalSignals::getInstance()->outputMessageSig(2,
			isChinese ? QStringLiteral("读取结果分量失败：帧%1，变量%2，分量%3（%4），详见调试日志")
							.arg(frame).arg(varstr).arg(compostr).arg(postPathName)
					  : QStringLiteral("Failed to read result component: frame %1, variable %2, component %3 (%4); see the debug log for details")
							.arg(frame).arg(varstr).arg(compostr).arg(postPathName),
			true);
	}
}

namespace PostWindow
{
	PostWindow::mPostCloudMenuWidget::mPostCloudMenuWidget(QWidget* parent)
		: QWidget(parent)
	{
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updatePostViewName, this, &mPostCloudMenuWidget::setCurViewName);

		//视口改名跟随（本控件为 QWidget 非 mPanelBase，不进面板注册表，单独订阅；
		//批次3——否则 _curViewName 按旧名查找渲染器落空）
		connect(MechPreData::mViewportModelManager::getInstance(),
			&MechPreData::mViewportModelManager::sig_viewportRenamed, this,
			[this](int, const QString& oldName, const QString& newName)
		{
			if (_curViewName == oldName && oldName != newName)
				_curViewName = newName;
		});
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::update3DResultMenu, this, &mPostCloudMenuWidget::update3DResultMenu);
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateResultMenuGUI, this, &mPostCloudMenuWidget::updateResultMenuGUI);
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateFreeNodeBtnStatus, this, &mPostCloudMenuWidget::updateFreeNodeBtnStatus);

		//【FR-04】停机同步旁听：postCloudFrameChanged 覆盖四停机点——暂停/手动停止
		//（mPostAnimation Q3-B 补发）、浮层停机（宿主 P2-2 补发）、非循环自然播完
		//（渲染库 playTick 停机补发→动画面板探测器链转发）、删除动画（用户交互链）。
		//播放中（任一动源）到达的逐帧通知按 FR-01/FR-02 早退口径忽略；停机后到达的
		//同名事件自调 updateResultMenuGUI 完成一次性完整同步（含失步收敛段）
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::postCloudFrameChanged, this,
			[this](int)
		{
			REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
			if (postRend == nullptr || postRend->getPostRender() == nullptr) return;
			if (postRend->getPostRender()->playbackState() == mxr::PlaybackState::Playing) return;
			auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
			if (cloudPanel && cloudPanel->isRealtimeAnimPlaying()) return;
			updateResultMenuGUI();
		});
		//【FR-04④】删除动画停机旁证：updateAnimationMenuGUI 在 stop 完成、会话当前帧
		//仍可读的时点到达（帧表保留可读，"删动画不删数据"）。非播放态自调
		//updateResultMenuGUI；生成完成自动播放起点该信号到达时 state==Playing 被守卫
		//跳过，其余发射点为非播放态幂等刷新（µs 级差分同步）
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateAnimationMenuGUI, this,
			[this](QString viewname)
		{
			if (viewname != _curViewName) return;
			REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
			if (postRend == nullptr || postRend->getPostRender() == nullptr) return;
			if (postRend->getPostRender()->playbackState() == mxr::PlaybackState::Playing) return;
			auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
			if (cloudPanel && cloudPanel->isRealtimeAnimPlaying()) return;
			updateResultMenuGUI();
		});
	}

	void mPostCloudMenuWidget::slot_chooseCase(const QString & cname)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		// S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
		if (auto* sessionFacade = postRend->getPostRender().get())
			sessionFacade->notifyDataChanged();

		//获取GUI数据
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		QString postName = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::slot_chooseFrame(const QString&)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		//获取GUI数据
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		QString postName = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::slot_chooseVariable(const QString & vname)
	{
		_isDrawCloudMap = false;

		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		// S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
		if (auto* sessionFacade = postRend->getPostRender().get())
			sessionFacade->notifyDataChanged();

		QString postName = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::slot_chooseCompo(const QString & cname)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		// S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
		if (auto* sessionFacade = postRend->getPostRender().get())
			sessionFacade->notifyDataChanged();
		QString viewName = postRend->getViewportName();
		if (viewName != _curViewName)
			return;
		QString postName = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::slot_chooseLayer(const QString&)
	{
		QString varName = _varCombo->currentText();
		QString cName = _compoCombo->currentText();
		QString caseName = _caseCombo->currentText();

		//找到当前分量对应的工况信息
		PostData::oneCaseInfo* caseInfo = _caseInfos.value(caseName);

		if (caseInfo == nullptr)
		{
			return;
		}
		caseInfo->layerName = _layerCombo->currentText();

		// S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
		if (REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName))
			if (auto* sessionFacade = postRend->getPostRender().get())
				sessionFacade->notifyDataChanged();

		drawCloudMap();
	}

	void mPostCloudMenuWidget::slot_chooseComplex(const QString&)
	{
		QString varName = _varCombo->currentText();
		QString caseName = _caseCombo->currentText();

		//找到当前分量对应的工况信息
		PostData::oneCaseInfo* caseInfo = _caseInfos.value(caseName);
		if (caseInfo == nullptr)
		{
			return;
		}

		caseInfo->complexName = _complexCombo->currentText();

		// S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
		if (REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName))
			if (auto* sessionFacade = postRend->getPostRender().get())
				sessionFacade->notifyDataChanged();

		drawCloudMap();
	}

	void mPostCloudMenuWidget::slot_chooseRangeType(int index)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());
		if (query_proxy1 == nullptr)
			return;

		mxr::IPostModelRenderDataProxy* model_proxy = dynamic_cast<mxr::IPostModelRenderDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getModelRenderDataProxy());
		if (model_proxy == nullptr)
			return;
		float minval = FLT_MAX;
		float maxval = -FLT_MAX;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr)
			return;
		guidata->_rangeIndex = index;

		if (index == 0)
		{
			maxval = query_proxy1->getOriginalMaxData();
			minval = query_proxy1->getOriginalMinData();
			//_editMax->blockSignals(true);
			//_editMin->blockSignals(true);
   //         _editMax->setText(MxFunctions::mNumberToString(maxval, 'f', 12));
   //         _editMin->setText(MxFunctions::mNumberToString(minval, 'f', 12));
			//_editMax->blockSignals(false);
			//_editMin->blockSignals(false);
			query_proxy1->setCurrentMaxData(maxval);
			query_proxy1->setCurrentMinData(minval);
			// 只刷新图例窗 Max/Min 数字（只改窗显示，不动云图着色范围）；实例值域由同函数尾段成对写入
			{
				mxr::ColorLegendParams _lg;
				_lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
				_lg.valueMin = minval;
				_lg.valueMax = maxval;
				PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
			}
			this->slot_setMostValue(true);
			guidata->_cloudMaxValue = maxval;
			guidata->_cloudMinValue = minval;
		}
		else if (index == 1)
		{
			auto cur_min_max = model_proxy->getPartMinMax();
			minval = cur_min_max.first;
			maxval = cur_min_max.second;
			//_editMax->blockSignals(true);
			//_editMin->blockSignals(true);
   //         _editMax->setText(MxFunctions::mNumberToString(maxval, 'f', 12));
   //         _editMin->setText(MxFunctions::mNumberToString(minval, 'f', 12));
			//_editMax->blockSignals(false);
			//_editMin->blockSignals(false);
			query_proxy1->setCurrentMinData(minval);
			query_proxy1->setCurrentMaxData(maxval);
			// 一笔同时写默认值域+图例窗数字（两掩码并提，顺序按现状）；实例值域仍由尾段成对写入
			{
				mxr::ColorLegendParams _lg;
				_lg.updateMask = mxr::ColorLegendParams::Mask_DefaultRange
					| mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
				_lg.valueMin = minval;
				_lg.valueMax = maxval;
				PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
			}
			this->slot_setMostValue(true);
			guidata->_cloudMaxValue = maxval;
			guidata->_cloudMinValue = minval;
		}

		// 设置云图着色值域（内部会联动刷新图例窗数字与刷新链）——旧 setMinMaxData 的等价写入
		{
			mxr::ColorLegendParams _lg;
			_lg.updateMask = mxr::ColorLegendParams::Mask_ValueRange;
			_lg.valueMin = minval;
			_lg.valueMax = maxval;
			PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
		}
		postRender->updateAllModelOperate(ColorAllPartOperate);

		//if (index == 0)
		//{
		//	_editMax->setEnabled(true);
		//	_resetBtnMax->setEnabled(true);
		//	_editMin->setEnabled(true);
		//	_resetBtnMin->setEnabled(true);
		//}
		//else
		//{
		//	_editMax->setEnabled(false);
		//	_resetBtnMax->setEnabled(false);
		//	_editMin->setEnabled(false);
		//	_resetBtnMin->setEnabled(false);
		//}
		mMechGlobalSignals::getInstance()->updateResultInfoGUI();
	}

	void mPostCloudMenuWidget::slot_resetMostValue()
	{
		////获取信号发射者
		//QToolButton* tb = qobject_cast<QToolButton*>(sender());
		//if (tb == nullptr)
		//	return;
		//REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		//if (postRend == nullptr)
		//	return;

		//auto  postRender = postRend->getPostRender();
		//if (postRender == nullptr) return;
		//if (postRender->frameProxy(postRender->currentFrame()) == nullptr) return;
		//mxr::IPostRendQueryDataProxy* query_proxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());

		//float maxval = _editMax->text().trimmed().toFloat();
		//float minval = _editMin->text().trimmed().toFloat();
		//maxval = query_proxy->getOriginalMaxData();
		//minval = query_proxy->getOriginalMinData();
		//if (maxval < minval)
		//{
		//	if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
		//	{
		//		mGlobalSignals::getInstance()->outputMessageSig(2, QString("最大值不能小于最小值！"), true);
		//	}
		//	else if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
		//	{
		//		mGlobalSignals::getInstance()->outputMessageSig(2, QString("The maximum value cannot be less than the minimum value!"), true);
		//	}
		//	return;
		//}

		//if (tb == _resetBtnMax)
		//{
		//	query_proxy->setCurrentMaxData(maxval);
		//	_editMax->blockSignals(true);
  //          _editMax->setText(MxFunctions::mNumberToString(maxval, 'f', 12));
		//	_editMax->blockSignals(false);
		//}
		//else if (tb == _resetBtnMin)
		//{
		//	query_proxy->setCurrentMinData(minval);
		//	_editMin->blockSignals(true);
  //          _editMin->setText(MxFunctions::mNumberToString(minval, 'f', 12));
		//	_editMin->blockSignals(false);
		//}
		//postRender->getColorTableWindow()->setValueMinMax(postRender->currentFrame(), maxval, minval);
		//this->slot_setMostValue(true);
	}

	void mPostCloudMenuWidget::slot_editValueChanged()
	{
		slot_setMostValue(true);
	}

	void mPostCloudMenuWidget::slot_setPositionVisible(bool isshow)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		//存储界面信息
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		//获取信号源
		QCheckBox* cb = qobject_cast<QCheckBox*>(sender());
		if (cb == _checkboxMax)
		{
			// 最值标注开关：只切一侧（最小值/最大值），首次调用会自动建对象
			mxr::MinMaxLabelParams _mm;
			_mm.updateMask = mxr::MinMaxLabelParams::Mask_Max;
			_mm.maxVisible = isshow;
			PostCommon::ensureUpdateSceneObject(postRender.get(), _mm);
			guidata->_cloudShowMaxLine = isshow;
		}
		else if (cb == _checkboxMin)
		{
			mxr::MinMaxLabelParams _mm;
			_mm.updateMask = mxr::MinMaxLabelParams::Mask_Min;
			_mm.minVisible = isshow;
			PostCommon::ensureUpdateSceneObject(postRender.get(), _mm);
			guidata->_cloudShowMinLine = isshow;
		}
		postRend->updatePaint();
		mMechGlobalSignals::getInstance()->updateResultInfoGUI();
	}

	void mPostCloudMenuWidget::showOrHideFreeNode()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::deleteFreeNode()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::relatedCloudFreeNode(bool flag)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		guidata->_cloudRelatedCloud = flag;

		if (_isFreeNodeShow)
		{
			_isFreeNodeShow = false;
			showOrHideFreeNode();
		}
	}

	void mPostCloudMenuWidget::slot_ShowOrHidePhysicalization()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		//_isSBRShow = !_isSBRShow;
		//if (_isSBRShow)
		//{
		//	_toolbtnSBR->setText("实体化");
		//	_toolbtnSBR->setIcon(QIcon(":/mMainWidgets/Icon/post/entity hiding.png"));
		//	postRender->updateAllModelOperate(ShowBeamShellVolume);
		//	guidata->_cloudShowSBR = true;
		//}
		//else
		//{
		//	_toolbtnSBR->setText("实体化");
		//	_toolbtnSBR->setIcon(QIcon(":/mMainWidgets/Icon/post/entity display.png"));
		//	postRender->updateAllModelOperate(ClearBeamShellVolume);
		//	guidata->_cloudShowSBR = false;
		//}
		postRend->updatePaint();
	}

	void mPostCloudMenuWidget::slot_setPointSize(double size)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;
		postRender->setPointSize(size);
		postRend->updatePaint();

		_sizeSpinBox->setValue(size);
		//存储界面信息
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
			guidata->_pointSize = size;
	}

	void mPostCloudMenuWidget::update3DResultMenu(QString viewname)
	{
		REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(viewname);
		if (rebuildPostRend == nullptr) return;

		_curViewName = viewname;
	}

	void mPostCloudMenuWidget::updateResultMenuGUI()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		//【R13】播放中跳过面板同步：本函数每次换帧被触发，下拉/输入框会被强制回写
		// guidata 值——用户播放中手动改变量/帧下一帧即被弹回。暂停/停止后恢复刷新。
		//【FR-02】判据扩展为"任一动源播放中"：浮层路径会话播放态恒 Stopped（R13 判据
		// 不可达），经宿主公有查询取浮层定时器活跃态——全部停机形态（含让路录制/
		// 形态切换的静默停表）均自动为假，无标志残留
		if (postRender->playbackState() == mxr::PlaybackState::Playing)
			return;
		{
			auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
			if (cloudPanel && cloudPanel->isRealtimeAnimPlaying())
				return;
		}

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::updateFreeNodeBtnStatus(bool isDisabled)
	{
		if (isDisabled)
		{
			_toolbtnFreeNode->setDisabled(true);
			_deleteBtn->setDisabled(true);
			_sizeSpinBox->setDisabled(true);
			_checkboxColud->setDisabled(true);
		}
		else
		{
			_toolbtnFreeNode->setDisabled(false);
			_deleteBtn->setDisabled(false);
			_sizeSpinBox->setDisabled(false);
			_checkboxColud->setDisabled(false);
		}
	}

	void mPostCloudMenuWidget::slot_showCloud()
	{
		REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
		if (rebuildPostRend == nullptr) return;

		auto  postRender = rebuildPostRend->getPostRender();
		if (postRender == nullptr) return;

		QString postName = rebuildPostRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::slot_setMostValue(bool flag)
	{
		////获取最大值
		//double maxval = _editMax->text().trimmed().toFloat();
		//double minval = _editMin->text().trimmed().toFloat();
		//if (minval == FLT_MAX)
		//{
		//	maxval = 0.0f;
		//	minval = 0.0f;
		//}
		//if (maxval < minval) {
		//	mGlobalSignals::getInstance()->outputMessageSig(2, QString("最大值不能小于最小值！"), true);
		//	return;
		//}

		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		//存储界面信息
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr)
			return;

        //获取最大值
        double maxval = guidata->_cloudMaxValue;
        double minval = guidata->_cloudMinValue;
        if (minval == FLT_MAX)
        {
            maxval = 0.0f;
            minval = 0.0f;
        }
        //非有限值（哨兵/±inf）按无数据处理，不参与上下限比较
        if (!std::isfinite(maxval) || !std::isfinite(minval))
        {
            maxval = 0.0;
            minval = 0.0;
        }
        if (maxval < minval) {
            mGlobalSignals::getInstance()->outputMessageSig(2, QString("最大值不能小于最小值！"), true);
            return;
        }

		mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());
		if (query_proxy1 == nullptr)
			return;
		if (flag)
		{
			query_proxy1->setCurrentMaxData(maxval);
			query_proxy1->setCurrentMinData(minval);
			// 设置云图着色值域并刷新图例窗数字（分两笔提交，顺序按现状）
			{
				mxr::ColorLegendParams _lg;
				_lg.updateMask = mxr::ColorLegendParams::Mask_ValueRange;
				_lg.valueMin = minval;
				_lg.valueMax = maxval;
				PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
			}
			{
				mxr::ColorLegendParams _lg;
				_lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
				_lg.valueMin = minval;
				_lg.valueMax = maxval;
				PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
			}
			if (guidata != nullptr)
			{
				guidata->_cloudMaxValue = maxval;
				guidata->_cloudMinValue = minval;
			}
		}
		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostCloudMenuWidget::setCurViewName(const QString & viewName)
	{
		_curViewName = viewName;
	}

	QStringList mPostCloudMenuWidget::sortQStringList(const QStringList& frameIds)
	{
		// 使用自定义的比较函数进行排序
		QStringList sortedList = frameIds;
		std::sort(sortedList.begin(), sortedList.end(), [](const QString& a, const QString& b) {
			// 将字符串转换为整数，然后比较大小
			int intA = a.split(":").at(0).toInt();
			int intB = b.split(":").at(0).toInt();
			return intA < intB;  // 从小到大排序
		});
		return sortedList;
	}

	void mPostCloudMenuWidget::drawCloudMap()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		if (_isDrawCloudMap)
			this->slot_showCloud();
	}

	bool mPostCloudMenuWidget::isContainStr(const QStringList& names, QString str, QString& name)
	{
		for (auto it : names)
		{
			if (it.contains(str, Qt::CaseInsensitive))
			{
				name = it;
				return true;
			}
		}
		return false;
	}

    void mPostCloudMenuWidget::setShowMode()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        auto viewportPrivate = VMManager->getCurrentViewportPrivate();
        if (viewportPrivate == nullptr) return;
        switch (viewportPrivate->_showViewCheckedStatus)
        {
        case 0:postRender->setShowFuntion(ShowFuntion::WireEdge);
            break;
        case 1:postRender->setShowFuntion(ShowFuntion::WireFrame);
            break;
        case 2:postRender->setShowFuntion(ShowFuntion::ElementFace);
            break;
        case 3:postRender->setShowFuntion(ShowFuntion::SmoothShaded);
            break;
        }
        postRend->updatePaint();
    }
}
