#include "mPostAnimation.h"
#include <cmath> //【OCC摘除·S10/P0-1】sin/M_PI 显式自含（原经头网传递）
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include <QFormLayout>
#include <QCoreApplication>
#include <QDir>
#include <QApplication>
#include <QCollator>
#include <QElapsedTimer>
#include <iostream>
#include <fstream>
#include <QThreadPool>
#include "mCommonFunctions.h"   // 动画逐帧图例数字经 ColorLegend 场景对象下发用的 PostCommon 助手（2026-11 统一 addObject 架构改道）

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"

#include "mDockLayoutManager.h"
#include "mPostInfoHub.h"
#include "mPostValueProvider.h"
#include "mViewTreeFunction.h"

//MxFunctions
#include "mGlobalSignals.h"
#include "mContainerOperation.h"
#include "mAppConfiguration.h"

//BasicData
#include "mPhysicalFieldEnum.h"

//Post
#include "mPost3DResult.h"
#include "mIMxdbFile1.h"
#include "mPostBridgeAttach.h"   // X1 1d-D: V2 render-session dispatch (attachPostModelDispatch)
// （mIMxdbFile1.h 所在的 PostIOFile 目录）命中 MIOFile 版枚举，先于本行会被 Common 版遮蔽
#include "mMxdbThread.h"

// P4-b 中稳组 T3（2026-11-17）：动画面板后处理数据读点从旧数据结构
//（mPostDataBase/mPostModelData 直访）换源到查询接口 q（postbridge::
// PostCorpusQuery 薄壳，findPostCorpusQuery 发放面领取，全程只读）。帧族
//（帧号表/总帧数/帧时间）、刚体墙注册表、失效单元集、首帧变量类型迁 q；
// getFile/getDataFlag（native/vtk 读链分派）、失效单元隐藏函数调用点（实参
// db，实现在活跃组 mPost3DResult.cpp）与句柄外传按批口径留守（行号见任务
// 报告）。每处换源点旁挂一行影子探针 PANEL_PROBE 比对新旧值
//（MXPANEL_SHADOW 开关，收口批统一拆）。
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（帧族/墙族）
#include "mPostCorpusUiHelpers.h"        // qFrameTimes/qClosestFrame/qVariableEntry
#include "CameraManager.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
// S5 门面直接替换：REBUILD_PostRenderSession 转私有实现宿主（mxrPrivate），公开会话头
// 已删除——会话访问唯一通道=REBUILD_PostRend::getPostRender()（值类型在 REBUILD_PostRenderTypes.h，
// 已随公开门面头带入）
#include "mxr/view/REBUILD_PostModelRender.h"
#include "mxr/view/mPostFrameText.h"

//窗口
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mOtherFunction.h"
using namespace PostData;


using namespace MxFunctions;
using namespace MIOFile;
using namespace MechCommon;
using namespace MechPreData;

// ===== P4-b 活跃组 T4 三族句柄外传分账（本批只记账不拆） =====
// 本文件有 13 处把 db 句柄外传给渲染/面板侧接口：createFrameDataProxy 5 处、
// attachPostModelDispatch 4 处、allFrameRange 4 处（逐处行号见 task-4-report）。
// 它们的归属是显示链帧代理契约区（渲染 D9 契约）：代理构造/绑定分派与全帧
// 值域都要求攥 db 句柄按帧装配，动它们等于动渲染契约面，不在换源批射程内。
// 处置=收口批随渲染契约区终态一并裁决；各站点有"T4 分账"标记可 grep。

namespace
{
	struct PerfTimer
	{
		QElapsedTimer timer;
		QByteArray name;
		PerfTimer(const char* n) : name(n) { timer.start(); qDebug() << "[Enter]" << name.constData(); }
		~PerfTimer() { qDebug() << "[Exit]" << name.constData() << "took" << timer.elapsed() << "ms"; }
	};

	// mxdb 新旧分支读数据失败的历史行为是静默（帧数据全空、图例 ±FLT_MAX 无从排查），
	// 统一落输出窗口；文案口径与 native 分支一致。mxdb 侧失败不中断动画（继续后续帧）
	void reportAniReadFailure(int frame, const QString& varstr, const QString& compostr,
		const QString& postPathName)
	{
		const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
		mGlobalSignals::getInstance()->outputMessageSig(2,
			isChinese ? QStringLiteral("动画生成读取结果分量失败：帧%1，变量%2，分量%3（%4），详见调试日志")
							.arg(frame).arg(varstr).arg(compostr).arg(postPathName)
					  : QStringLiteral("Failed to read result component for animation: frame %1, variable %2, component %3 (%4); see the debug log for details")
							.arg(frame).arg(varstr).arg(compostr).arg(postPathName),
			true);
	}

	// ===== T3 换源取数件（q 口优先+db 兜底） =====
	// 取数件=q 口优先+db 兜底：native/vtk 语料没走 mxdb 新链导入，无桥会话可领
	//（登记恒化只覆盖 mxdb 新链，侦察坑 4 carry-forward），q 恒空时回落旧 db 读。
	// 这些兜底读点是本面板生产路径仅存的 db 直访，行号入任务报告留守账。
	QList<int> activeFrameIds(const std::shared_ptr<postbridge::PostCorpusQuery>& q)
	{
		if (q && q->valid())
		{
			const std::vector<int> ids = q->frames().ids();
			QList<int> out;
			for (int id : ids)
				out.append(id);
			return out;
		}
		return {};   // X1 件2：db 回落随库族退役（q 空按空表）
	}

	double frameTimeOf(const std::shared_ptr<postbridge::PostCorpusQuery>& q, int frame)
	{
		if (q && q->valid())
		{
			const postbridge::FrameMetadata* md = q->frames().metadata(frame);
			// metadata 空判：未登记帧 q 如实无值，按旧链 getFrameTime 缺帧语义给 0.0
			return (md != nullptr) ? md->timeOrFreqValue : 0.0;
		}
		return 0.0;   // X1 件2：db 回落随库族退役
	}


	std::set<int> failedElemsOf(const std::shared_ptr<postbridge::PostCorpusQuery>& q, int frame)
	{
		if (q && q->valid())
		{
			const postbridge::FrameMetadata* md = q->frames().metadata(frame);
			if (md == nullptr)
				return std::set<int>();
			return std::set<int>(md->failedElementIds.begin(), md->failedElementIds.end());
		}
		return {};   // X1 件2：db 回落随库族退役
	}










}

namespace PostWindow
{
	mPostAnimationPanel::mPostAnimationPanel(QWidget* parent) : mPanelBase(parent)
	{
		_curPostRend = nullptr;

		_mainLayout = new QVBoxLayout(this);
		this->setStyleSheet(
			"mPostAnimationPanel { background-color: white; }"

			"QComboBox QAbstractItemView {"
			"    background-color: white;"     /* 白底   */
			"    color: black;"                /* 黑字   */
			"    selection-background-color: #3399ff;" /* 悬停高亮，可自定 */
			"    selection-color: black;"      /* 悬停时文字保持黑色 */
			"}");

		/********************帧控制********************/
		FoldSection* frameFold = new FoldSection("帧控制", this);
		_spinCurFrame = new QSpinBox();
		_lineEditCurTime = new QLineEdit();
		_spinStartFrame = new QSpinBox();
		_lineEditStartTime = new QLineEdit();
		_spinEndFrame = new QSpinBox();
		_lineEditEndTime = new QLineEdit();
		_spinIntervalFrame = new QSpinBox();
		_lineEditIntervalTime = new QLineEdit();

		//当前帧/时间
		frameFold->addRow(new PanelLabel("当前帧/时间"), _spinCurFrame, _lineEditCurTime);
		_spinCurFrame->setValue(1);
		_spinCurFrame->setButtonSymbols(QAbstractSpinBox::NoButtons);
		_spinCurFrame->setFixedWidth(80);

		//起始帧/时间
		frameFold->addRow(new PanelLabel("起始帧/时间"), _spinStartFrame, _lineEditStartTime);
		_spinStartFrame->setValue(1);
		_spinStartFrame->setButtonSymbols(QAbstractSpinBox::NoButtons);
		_spinStartFrame->setFixedWidth(80);

		//结束帧/时间
		frameFold->addRow(new PanelLabel("结束帧/时间"), _spinEndFrame, _lineEditEndTime);
		_spinEndFrame->setValue(1);
		_spinEndFrame->setButtonSymbols(QAbstractSpinBox::NoButtons);
		_spinEndFrame->setFixedWidth(80);

		//帧/时间间隔
		frameFold->addRow(new PanelLabel("帧/时间间隔"), _spinIntervalFrame, _lineEditIntervalTime);
		_spinIntervalFrame->setValue(1);
		_spinIntervalFrame->setButtonSymbols(QAbstractSpinBox::NoButtons);
		_spinIntervalFrame->setFixedWidth(80);
		_lineEditIntervalTime->setText("0");

		frameFold->refreshLayout();
		m_foldWidgets.append(frameFold);
		_mainLayout->addWidget(frameFold);

		/********************动画信息********************/
		FoldSection* infoFold = new FoldSection("动画信息", this);
		_spinFrameNum = new QSpinBox();
		_spinFrameNum->setReadOnly(true);
		_spinFrameNum->setButtonSymbols(QAbstractSpinBox::NoButtons);
		_spinFrameNum->setAlignment(Qt::AlignCenter);

		//动画帧数
		infoFold->addRow(new PanelLabel("动画帧数"), _spinFrameNum);

		infoFold->refreshLayout();
		m_foldWidgets.append(infoFold);
		_mainLayout->addWidget(infoFold);
		_mainLayout->addStretch();

		//connect
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::createAnimationViewport, this, &mPostAnimationPanel::slot_createAnimationViewport);
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateAnimationPanelSigManger, this, &mPostAnimationPanel::slot_aniTimer);
		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateAnimationInfoGUI, this, &mPostAnimationPanel::updateAnimationGUI);

		//起始帧
		connect(_spinStartFrame, SIGNAL(valueChanged(int)), this, SLOT(slot_setStartFrame(int)));
		connect(_lineEditStartTime, &QLineEdit::editingFinished, this, &mPostAnimationPanel::slot_setStartFrameTime);

		//结束帧
		connect(_spinEndFrame, SIGNAL(valueChanged(int)), this, SLOT(slot_setEndFrame(int)));
		connect(_lineEditEndTime, &QLineEdit::editingFinished, this, &mPostAnimationPanel::slot_setEndFrameTime);

		//当前帧
		connect(_spinCurFrame, SIGNAL(valueChanged(int)), this, SLOT(slot_setCurrentFrame(int)));
		connect(_lineEditCurTime, &QLineEdit::editingFinished, this, &mPostAnimationPanel::slot_setCurrentFrameTime);

		//帧间隔
		connect(_spinIntervalFrame, SIGNAL(valueChanged(int)), this, SLOT(slot_setFrameInterval(int)));
		connect(_lineEditIntervalTime, &QLineEdit::editingFinished, this, &mPostAnimationPanel::slot_setFrameIntervalTime);

		//【FR-07】旧 GUI 定时器直驱链（定时器创建+连接旧 tick 槽）已删除：全文件无
		//start 调用=永不执行路径（unify-anim-playback 死代码清理）

	}

	void mPostAnimationPanel::newAniPanel(int caseid)
	{
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostAnimationPanel::slot_createAnimationViewport(QString viewport, int type)
	{
		//FR-01/FR-05 单视口形态：语义改为"进入动画模式（同视口）"。原第二视口创建链
		//（newViewport 派生动画视口 + 云图→动画图例最值继承 + FitView）随拆除删除——
		//动画与云图共用同一视口会话（同一 postRend、同一帧表），此处的 viewport
		//已是云图视口名（发射点 slot_updateAnimationTree 直传 resViewName）
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(viewport);
		if (postRend == nullptr) return;
		mPostGUIData* guidata = getCVM->getGUIDataByViewName(viewport);
		if (guidata == nullptr) return;

		//校验通过才落面板状态（与原链失败即早退、不污染 _curViewName 的口径一致）
		_curViewName = viewport;
		_curPostRend = postRend;   //单一事实源：即云图视口 postRend

		//根据动画生成类型设置参数页显示
		if (type == 1)
		{
			guidata->_generateAnimate = true;
		}
		else if (type == 2)
		{
			guidata->_generateAnimate = false;
		}

		//恢复当前视口的失效单元隐藏开关状态，保持与持久化状态一致
		_isHideFailedElement = guidata->_aniHideFailedElement;

		//Q4：模式切换相机不动——原 FitView 属"切到第二视口"语义，随链删除；
		//首次载入模型的 FitView 属另一链，不受影响
		_curPostRend->updatePaint();

		MechCommon::mMechGlobalSignals::getInstance()->setAnimationOutputViewport(_curViewName);
	}



	bool mPostAnimationPanel::autoGenerateAnimation()
	{
		PerfTimer _t("mPostAnimationPanel::autoGenerateAnimation");
		//获取当前激活视图
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return false;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return false;

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return false;
	}

	bool mPostAnimationPanel::customGenerateAnimation(QString aniType, QString varType, QString start, QString end)
	{
		PerfTimer _t("mPostAnimationPanel::customGenerateAnimation");
		//启用动画菜单栏
		MechCommon::mMechGlobalSignals::getInstance()->setAnimationMenuStatus(true);

		//显示动画控制参数页
		mPostGUIData* guidata = getCVM->getGUIDataByViewName(_curViewName);
		if (guidata == nullptr) return false;
			guidata->_generateAnimate = true;
		mPostInfoHub::getInstance()->editAnimation(_curViewName);

		//获取当前激活视图
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return false;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return false;

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return false;
	}

	//【getCloudViewName 已随 FR-01/FR-05 第二视口链拆除删除（2026-11-04）】该函数
	//原按"动画派生视口名→源云图名"反查（管理器关系优先+剥 _Animation\d+ 正则兜底）。
	//单视口形态下动画与云图共用视口名，双名映射不复存在；且实读
	//mPostDataManager::getCloudViewNameByView 发现其按 AnimationItem.viewName 精确
	//匹配后经 resultId 反查 CloudItem——对"已是云图名"的输入不保证幂等（同一结果
	//节点挂多张云图时可能映射到另一云图名），故所有消费点直接改用 _curViewName。

	void mPostAnimationPanel::updateAimationFrameInfo()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		int num = ((_endFrameId - _startFrameId) / _intervalFrame) + 1;
		_spinFrameNum->setValue(num);

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniFrameNum = num;
		}
	}

	int mPostAnimationPanel::getClosestFrame(double inputTime)
	{
		// P4-b 中稳组 T3：两面板逐字镜像的 getClosestFrame 收成共享件一份
		//（qClosestFrame，mPostCorpusUiHelpers）；_frameTimes 填充源已统一为
		// qFrameTimes 派生，查表逻辑零变化
		return qClosestFrame(_frameTimes, inputTime);
	}

	QPair<int, double> mPostAnimationPanel::getClosestIntervalFrameNum(double time)
	{
		if (_frameTimes.size() < 2) return {1, 0};

		QVector<int> frames;
		QVector<double> times;
		for (auto it = _frameTimes.begin(); it != _frameTimes.end(); ++it) {
			frames.append(it.key());
			times.append(it.value());
		}

		double minDiff = 0;

		int N = frames.size();
		QPair<int, double> frameInterval{1,0};

		// 枚举所有合法的[start, end]区间（帧号升序，且不等）
		for (int i = 0; i < N - 1; ++i) {
			for (int j = i + 1; j < N; ++j) {
				double delta = times[j] - times[i];
				double diff = std::abs(delta - time);
				if (diff < minDiff) {
					minDiff = diff;
					frameInterval.first = frames[j] - frames[i] + 1;
					frameInterval.second = times[j] - times[i];
				}
				// 完全相等可以提前返回
				if (diff == 0.0)
					return frameInterval;
			}
		}
		return frameInterval;
	}

	void mPostAnimationPanel::setCurViewName(const QString& viewName)
	{
		//同名视口无需切换（自定义生成时会以当前视口名重复调用）
		if (viewName == _curViewName) return;

		//【FR-07】共享定时器停止兜底已随旧直驱链删除（unify-anim-playback：
		//播放推进归会话播放器，各节点播放状态记录链不变）
		_lastViewname = _curViewName;

		_curViewName = viewName;
		MechCommon::mMechGlobalSignals::getInstance()->setAnimationOutputViewport(_curViewName);

		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		QString postname = postRend->getPostDataName();

		//恢复当前节点的帧设置、动画类型和帧索引，避免残留上一个节点的值覆盖本节点数据
		restoreAnimationState(guidata);

		//按当前节点记录的播放状态决定是否继续播放；无记录或已停止时统一落定为暂停，保证按钮显示与实际一致
		if (guidata->_generateAnimate && _viewPlayStatus.value(_curViewName, false))
		{
			// B1b(R17/H2)：节点切换恢复播放迁会话门面（同 H2 判据互斥理由——GUI 定时器
			// 驱动首 tick 即被回写判据误停）；S5 门面直接替换后门面恒在，回退分支退役
			auto resumeRender = postRend->getPostRender();
			//【审计 B-03】恢复播放入口守卫：浮层引擎档在播→先停浮层（该链不发
			//updateAnimationMenuGUI，无旁听链兜底——不停则浮层双旗悬空、镜像通道误喂
			//预生成事件、浮层暂停误停预生成=持续幽灵互斥）
			if (auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel())
				cloudPanel->stopRealtimeEngineIfActive();
			//【审计 A-01/A-02 补口】播放态组显式归位：本链不经 generateAnimation/stop
			//（无渲染侧复位点），浮层暂停残留的往返/反向/步长会粘滞进预生成播放——
			//预生成链只发 rate/loop（无方向/步长/往返控件），显式归位=其既有语义显式化
			resumeRender->setPlaybackDirection(1);
			resumeRender->setFrameInterval(1);
			resumeRender->setPingPong(false);
			resumeRender->setFrameRate(_rateFrame);
			resumeRender->setLoop(_animationLoopPlay);
			resumeRender->play();
		}
		else
		{
			_viewPlayStatus[_curViewName] = false;
			guidata->_aniIsStart = false;
		}
	}

	void mPostAnimationPanel::restoreAnimationState(MechPreData::mPostGUIData* guidata)
	{
		if (guidata == nullptr) return;

		// P4-b 中稳组 T3 换源：恢复态帧表重建改吃 q（口径同生成链：ids() 含活跃
		// 派生帧、时间逐帧取 metadata；q 空回落 db——native/vtk 语料）。
		const auto q = MIOFile::findPostCorpusQuery(QString());   // X1 件2：q 唯一路径（空名=首条会话，恢复态无点名语境）

		//恢复帧设置成员
		_startFrameId = guidata->_aniStartFrame;
		_endFrameId = guidata->_aniEndFrame;
		_currentFrameId = guidata->_aniCurrentFrame;
		_intervalFrame = guidata->_aniFrameInterval;
		_rateFrame = guidata->_aniFrameRate;
		_animationLoopPlay = guidata->_aniLoopPlay;

		//恢复动画类型
		if (guidata->_aniType == QString("瞬态动画") || guidata->_aniType == QString("Transient"))
		{
			_animationType = Animation;
		}
		else if (guidata->_aniType == QString("线性动画") || guidata->_aniType == QString("Linear"))
		{
			_animationType = OneFrameLinearAnimation;
		}
		else
		{
			_animationType = OneFrameSinAnimation;
		}

		//重建帧索引和时间映射，构建逻辑与生成动画时保持一致
		_frameIndexes.clear();
		_frameTimes.clear();
		if (guidata->_aniType == QString("瞬态动画") || guidata->_aniType == QString("Transient"))
		{
			if (guidata->_aniRange == QString("自定义") && guidata->_aniControl == QString("帧"))
			{
				int f1 = guidata->_aniRangeVal1.simplified().toInt();
				int f2 = guidata->_aniRangeVal2.simplified().toInt();
				for (int i = f1; i <= f2; ++i)
				{
					_frameIndexes.append(i);
				}
			}
			else if (guidata->_aniRange == QString("自定义") && guidata->_aniControl == QString("时间"))
			{
				double t1 = guidata->_aniRangeVal1.simplified().toDouble();
				double t2 = guidata->_aniRangeVal2.simplified().toDouble();
				{
					QList<int> picked;
					for (int f : activeFrameIds(q))
					{
						double ft = frameTimeOf(q, f);
						if (ft >= t1 && ft <= t2)
						{
							picked.append(f);
						}
					}
					for (int f : picked)
						_frameIndexes.append(f);
				}
			}
			else
			{
				// X1 件2：db 回落随库族退役，q 帧表为唯一源
				QList<int> restored = activeFrameIds(q);
				for (int f : restored)
					_frameIndexes.append(f);
			}

			for (int frame : _frameIndexes)
				{
					_frameTimes[frame] = frameTimeOf(q, frame);
				}
		}
		else
		{
			//线性/正弦动画按生成的固定帧数恢复
			_frameCountLinear = guidata->_aniLinearCount;
		}
	}

	void mPostAnimationPanel::setProgressBarValue(int i, int size)
	{
		double num = (double)i / size;
		quint64 tempNum = num * 70 + 20;
		int value = tempNum;
		mGlobalSignals::getInstance()->setProgressBarValue(value);
	}

	void mPostAnimationPanel::slot_setEndFrame(int f)
	{
		if (_spinCurFrame->value() > f)
		{
			_spinCurFrame->setValue(f);
		}
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniEndFrame = f;
			_endFrameId = f;
		}

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostAnimationPanel::slot_setCurrentFrame(int f)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		//判断当前帧是否在范围内
		if (f < _spinStartFrame->value())
		{
			f = _spinStartFrame->value();
		}
		else if (f > _spinEndFrame->value())
		{
			f = _spinEndFrame->value();
		}

		int timef = f;
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		//存储GUI数据
		if (guidata == nullptr) return;
		guidata->_aniCurrentFrame = f;

		//FR-01/FR-05 单视口形态：guidata 即云图 GUIData（同一份），_cloudFrame 无需
		//再从云图条目反查同步（原双名消费核销）；cloudGuidata 保留为 guidata 别名，
		//下游点大小等云图状态消费点零改动
		mPostGUIData* cloudGuidata = guidata;

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostAnimationPanel::slot_setFrameInterval(int f)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;
		postRender->setFrameRate(1000 / qMax(1, f));   // S5：旧 interval 经 1000/f 换算入帧率
		_intervalFrame = f;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		//存储GUI数据
		if (guidata == nullptr) return;
		guidata->_aniFrameInterval = f;
		_spinIntervalFrame->setValue(f);

		//更新帧显示
		updateAimationFrameInfo();
	}

	void mPostAnimationPanel::slot_aniTimer(int frame)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		//获取GUI数据
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr)	return;
		if (!guidata->_aniIsStart)
		{
			return;
		}

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	// 合流退役注记（2026-11-18）：此处原有 slot_PlayRenderFrameId——GUI 定时器逐帧
	// tick 的旧播放器（我方分支改过 seekFrame 换名与 Q3-B 停止补通知）。团队动画批
	// 把播放全面切到渲染端 play/stop 接口（帧推进由渲染库内部驱动、经信号回 GUI），
	// 该函数的声明、_animationTimer 成员与全部调用点已在团队侧删除；合流后本函数
	// 成了无调用的悬空定义（还会因声明缺失编译失败），随团队架构整段移除。
	// 停止/暂停的落帧通知语义由 slot_PlayAnimation 路径的 Q3-B 补发保留。

	void mPostAnimationPanel::slot_setStartFrameTime()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		double time = _lineEditStartTime->text().toDouble();
		int frame = getClosestFrame(time);
		_spinStartFrame->setValue(frame);

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniStartFrame = frame;
			guidata->_aniStartFrameTime = time;
		}
	}

	void mPostAnimationPanel::slot_setEndFrameTime()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		double time = _lineEditEndTime->text().toDouble();
		int frame = getClosestFrame(time);
		_spinEndFrame->setValue(frame);

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniEndFrame = frame;
			guidata->_aniEndFrameTime = time;
		}
	}

	void mPostAnimationPanel::slot_setCurrentFrameTime()
	{
		double time = _lineEditCurTime->text().toDouble();
		int frame = getClosestFrame(time);
		_spinCurFrame->setValue(frame);
	}

	void mPostAnimationPanel::slot_setFrameIntervalTime()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		double time = _lineEditIntervalTime->text().toDouble();
		QPair<int, double> pair = getClosestIntervalFrameNum(time);
		slot_setFrameInterval(pair.first);
		_lineEditIntervalTime->setText(MxFunctions::mNumberToString(pair.second));

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniFrameInterval = pair.first;
			guidata->_aniFrameIntervalTime = pair.second;
		}
	}

	void mPostAnimationPanel::slot_deleteAnimate()
	{
		slot_deleteAnimateFor(_curViewName);
	}

	void mPostAnimationPanel::slot_deleteAnimateFor(const QString& viewname)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(viewname);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		// 停止播放（旧共享定时器停止兜底已随旧直驱链删除，FR-07）
		_animationIsStart = false;
		_viewPlayStatus[viewname] = false;

		// B1b(M16)：删除动画=stop（回 StaticFrame+当前帧=停止时帧；删动画不删数据——
		// 帧表保留回放链可复用）。S5 门面直接替换：deleteAnimationKeepData 为引擎
		// 暂留面、deleteAnimation 为移除集——门面 stop() 统一承载；门面恒在无回退分支
		// FR-01/FR-05 单视口形态：stop 后视口显示回到停止时帧（云图会话同源），视口
		// 本体不关闭——原删除链 deletePostViewport(动画视口) 随第二视口拆除删除
		postRender->stop();
		postRend->updatePaint();
		_isGenerate = false;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_generateAnimate = false;
			guidata->_aniIsStart = false;
		}

		//若删除的是当前面板视口上的动画，收尾同步菜单控件态（动画页按钮随
		//_generateAnimate=false 全禁用）；非当前视口时该发射按视口名取数、无副作用
		MechCommon::mMechGlobalSignals::getInstance()->updateAnimationMenuGUI(viewname);
	}

	void mPostAnimationPanel::slot_firstFrame()
	{
		_currentFrameId = _spinStartFrame->value();
		_spinCurFrame->setValue(_spinStartFrame->value());
	}

	void mPostAnimationPanel::slot_lastFrame()
	{
		int curf = _spinCurFrame->value();
		int intervalf = _spinIntervalFrame->value();
		int f = curf - intervalf;
		if (f < _spinStartFrame->value())
		{
			_spinCurFrame->setValue(_spinStartFrame->value());
			_currentFrameId = _spinStartFrame->value();
		}
		else
		{
			_currentFrameId = f;
			_spinCurFrame->setValue(f);
		}
	}

	void mPostAnimationPanel::slot_PlayAnimation(bool play)
	{
		//引擎合一互斥（2026-11-16）：浮层引擎态在播（会话播放器正被浮层配置驱动）→
		//先停浮层（pausePlayback→toggled(false)→云图面板引擎停机分支会话 pause），
		//避免同一会话播放器被两处配置抢推
		if (auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel())
			cloudPanel->stopRealtimeEngineIfActive();
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		if (postRend->getViewportName() != _curViewName)
			return;
		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		_animationIsStart = play;
		// B1b(M4)：播放控制走门面（play/pause；真循环回绕修 P10）。S5 门面直接替换：
		// 门面恒在，GUI 定时器回退分支退役（旧定时器 stop 兜底已随 FR-07 死代码清理
		//删除——推进唯一引擎=会话播放器 playTick）
		if (play)
		{
			//【审计 A-01/A-02 补口】播放态组显式归位：浮层暂停残留的往返/反向/步长不经
			//stop()/generateAnimation 复位点会粘滞进预生成播放（本入口可自浮层暂停态
			//直接接管）——预生成链只发 rate/loop（无方向/步长/往返控件），显式归位=
			//其既有语义显式化；对"用户暂停后续播"为幂等 no-op（此前即默认值）
			postRender->setPlaybackDirection(1);
			postRender->setFrameInterval(1);
			postRender->setPingPong(false);
			postRender->setFrameRate(_rateFrame);
			postRender->setLoop(_animationLoopPlay);
			postRender->play();
			_animationIsStart = true;
			_viewPlayStatus[_curViewName] = true;
		}
		else
		{
			_animationIsStart = false;
			postRender->pause();
			_viewPlayStatus[_curViewName] = false;
		}

		//获取GUI数据
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniIsStart = play;
			if (!play)
			{
				//Q3-B 落帧（用户裁定）：停止/暂停即落帧事件——播放期间逐帧通知被
				//测量面板播放门控吸收，停止后补发一次换帧通知使标注对齐停止时刻
				//画面帧；帧参与播放 tick emit（slot_setCurrentFrame 尾）同款映射帧，
				//语义一致（评审 S5）
				int stopFrame = guidata->_aniCurrentFrame;
				if (stopFrame > 0 && stopFrame <= _frameIndexes.size())
					stopFrame = _frameIndexes.at(stopFrame - 1);
				MechCommon::mMechGlobalSignals::getInstance()->postCloudFrameChanged(stopFrame);
			}
		}
	}

	void mPostAnimationPanel::slot_nextFrame()
	{
		int curf = _spinCurFrame->value();
		int intervalf = _spinIntervalFrame->value();
		int f = curf + intervalf;
		if (f > _spinEndFrame->value())
		{
			_spinCurFrame->setValue(_spinEndFrame->value());
			_currentFrameId = _spinEndFrame->value();
		}
		else
		{
			_spinCurFrame->setValue(f);
			_currentFrameId = f;
		}
	}

	void mPostAnimationPanel::slot_endFrame()
	{
		_currentFrameId = _spinEndFrame->value();
		_spinCurFrame->setValue(_spinEndFrame->value());
	}

	void mPostAnimationPanel::slot_setRenderRange(const QString& type)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		if (type == QString("当前帧范围"))
		{
			//postRend->setAnimationFrameRange(false);
		}
		else if (type == QString("所有帧最大范围"))
		{
			//postRend->setAnimationFrameRange(true);
		}

		//更新视图
		postRend->update();

		//存储GUI数据
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniEveryRange = type;
		}
	}

	void mPostAnimationPanel::slot_setHideFailedElement(bool checked)
	{
		_isHideFailedElement = checked;

		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend != nullptr)
		{
			mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
			if (guidata != nullptr)
				guidata->_aniHideFailedElement = checked;
		}

		// 同步 Ribbon 工具条开关状态
		MechCommon::mMechGlobalSignals::getInstance()->updateAnimationHideFailedElementGUI(checked);

		// 仅瞬态动画需要处理失效单元显隐
		if (_animationType != Animation || _curViewName.isEmpty() || postRend == nullptr)
			return;

		// 停止播放，避免处理过程中与定时器切帧冲突
		slot_PlayAnimation(false);

		auto postRender = postRend->getPostRender();
		if (postRender == nullptr)
			return;

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostAnimationPanel::slot_setLoopPlay(bool istrue)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniLoopPlay = istrue;
			_animationLoopPlay = istrue; 
		}
	}

	void mPostAnimationPanel::slot_setFrameRate(int fr)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;
		postRend->getAnimationWindow()->setAnimationFrameRate(fr);

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniFrameRate = fr;
		}
		_rateFrame = fr;
	}

	void mPostAnimationPanel::slot_setStatus(bool isEnable)
	{
		_spinCurFrame->setEnabled(!isEnable);
		_spinStartFrame->setEnabled(!isEnable);
		_spinEndFrame->setEnabled(!isEnable);
		_spinIntervalFrame->setEnabled(!isEnable);
		_lineEditCurTime->setEnabled(!isEnable);
		_lineEditStartTime->setEnabled(!isEnable);
		_lineEditEndTime->setEnabled(!isEnable);
		_lineEditIntervalTime->setEnabled(!isEnable);
	}

	void mPostAnimationPanel::updateAnimationGUI()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	int mPostAnimationPanel::getCurrentFrameID()
	{
		return _currentFrameId;
	}

	int mPostAnimationPanel::getStartFrameID()
	{
		return _startFrameId;
	}

	int mPostAnimationPanel::getEndFrameID()
	{
		return _endFrameId;
	}

	void mPostAnimationPanel::slot_setStartFrame(int f)
	{
		if (_spinCurFrame->value() < f)
		{
			_spinCurFrame->setValue(f);
		}

		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			guidata->_aniStartFrame = f;
			_startFrameId = f;
		}

		QString postname = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

}
