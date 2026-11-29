#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mPostResultPath.h"
#include "PosPickWidget1.h"	//PosPickWidget1已析出GUIFoundation

#include <QFormLayout>
#include <QGraphicsDropShadowEffect>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QTimer>
#include <QDateTime>
#include <QElapsedTimer>
#include <set>
#include <algorithm>
#include <functional>

#include "mCommonFunctions.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mDockLayoutManager.h"
#include "mViewTreeFunction.h"

//MxFunctions
#include "mGlobalSignals.h"

//BasicData
#include "mPhysicalFieldEnum.h"

//Post
#include "mPostGUIData.h"
#include "PickCommonFunction.h"
#include "ZsTempRender.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
// P4-b 稳定组 T3（2026-11-15）：结果路径面板的后处理数据读点从旧数据结构
//（mPostDataBase 直访）换源到查询接口 q（postbridge::PostCorpusQuery）。
// q 按面板持有的 db 句柄经 findPostCorpusQuery 领取，全程只读；每处换源点旁
// 挂一行影子探针 PANEL_PROBE 比对新旧值（MXPANEL_SHADOW 开关，收口批统一拆）。
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（值/节点/部件/帧四族）

//窗口
#include "mModelData.h"
#include "mPostPlotFloatWindow.h"
#include "mPlotView.h"
#include "mPostDataTable.h"
using namespace PostData;


using namespace MxFunctions;
using namespace MechCommon;
using namespace MechPreData;
using namespace MIOFile;
using namespace PlotView;

namespace PostWindow
{
	namespace
	{
		// q 的位移三元组（MxPostStruct::Vec3，double 分量）折成 GUI 侧 QVector3D。
		// 旧链 db 位移哈希本就是 QVector3D（投影入 db 时已折过 float），两侧
		// 同源同精度，这一折不引入新的舍入差
		QVector3D toQVector3D(const MxPostStruct::Vec3& v)
		{
			return QVector3D(static_cast<float>(v.x), static_cast<float>(v.y),
				static_cast<float>(v.z));
		}

	}

	// 构造函数：初始化界面并建立信号槽连接
	mPostResultPath::mPostResultPath(QWidget* parent) : mPanelBase(parent)
	{
		setupUI();
		setupConnections();
	}

	// 设置界面：创建结果路径折叠面板，内部放置起始点、终止点拾取面板和按钮
	void mPostResultPath::setupUI()
	{
		_mainLayout = new QVBoxLayout(this);
		_mainLayout->setContentsMargins(2, 0, 2, 0);

		// 创建“结果路径”折叠分区
		_numandpos = new FoldSection("结果路径", this);
		_pointContainer = new QWidget();
		_pointContainer2 = new QWidget();

		// 起始点面板横向布局
		QHBoxLayout* layout_point = new QHBoxLayout(_pointContainer);
		layout_point->setContentsMargins(0, 0, 0, 0);
		layout_point->setSpacing(10);

		// 初始化起始点拾取面板，并隐藏默认的“添加”按钮
		_startPointPanel.initWidget("起始点");
		_startPointPanel.setState(false);
		_startPointPanel.hideAddBtn(true);
		layout_point->addWidget(_startPointPanel.propwid);

		// 终止点面板横向布局
		QHBoxLayout* layout_point2 = new QHBoxLayout(_pointContainer2);
		layout_point2->setContentsMargins(0, 0, 0, 0);
		layout_point2->setSpacing(10);

		// 初始化终止点拾取面板，并隐藏默认的“添加”按钮
		_endPointPanel.initWidget("终止点");
		_endPointPanel.setState(false);
		_endPointPanel.hideAddBtn(true);
		layout_point2->addWidget(_endPointPanel.propwid);

		// 路径结果按钮：用于求解两点间拓扑最短路径
		_btnPathResult = new QPushButton("路径结果");
		// 曲线生成按钮：沿当前选中路径的节点序列取样生成曲线（FR-09）
		_btnCurveGeneration = new QPushButton("曲线生成");

		// 汇总行：最短路径条数统计（未计算/共 N 条/超上限提示，02 §3.1）
		_summaryLabel = new QLabel("最短路径（尚未计算）");

		// 最短路径列表：序号|节点数|路径长度，单选、不可编辑；无条目时禁用（FR-03）
		_pathList = new QTableWidget(0, 3);
		_pathList->setHorizontalHeaderLabels(QStringList() << QString("序号") << QString("节点数") << QString("路径长度"));
		_pathList->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_pathList->setSelectionBehavior(QAbstractItemView::SelectRows);
		_pathList->setSelectionMode(QAbstractItemView::SingleSelection);
		_pathList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
		_pathList->verticalHeader()->setVisible(false);
		_pathList->horizontalHeader()->setStretchLastSection(true);
		_pathList->setMinimumHeight(100);
		_pathList->setMaximumHeight(220);
		_pathList->setEnabled(false);

		// 将控件加入折叠分区（汇总行与列表插在“路径结果”与“曲线生成”之间，02 §3.1）
		_numandpos->addRow(_pointContainer);
		_numandpos->addRow(_pointContainer2);
		_numandpos->addRow(_btnPathResult);
		_numandpos->addRow(_summaryLabel);
		_numandpos->addRow(_pathList);
		_numandpos->addRow(_btnCurveGeneration);

		m_foldWidgets.append(_numandpos);
		_mainLayout->addWidget(_numandpos);
		_mainLayout->addStretch();
	}

	// 建立信号槽连接：按钮点击事件与对应处理函数绑定
	void mPostResultPath::setupConnections()
	{
		connect(_startPointPanel.btnok, &QPushButton::clicked, this, &mPostResultPath::slot_pickStartPoint);
		connect(_startPointPanel.btnclear, &QPushButton::clicked, this, &mPostResultPath::slot_clearStartPoint);
		connect(_endPointPanel.btnok, &QPushButton::clicked, this, &mPostResultPath::slot_pickEndPoint);
		connect(_endPointPanel.btnclear, &QPushButton::clicked, this, &mPostResultPath::slot_clearEndPoint);
		connect(_btnPathResult, &QPushButton::clicked, this, &mPostResultPath::slot_generatePath);
		connect(_btnCurveGeneration, &QPushButton::clicked, this, &mPostResultPath::slot_generateNodeCurve);
		// 列表条目点击 → 切换当前高亮路径（FR-05）；cellClicked 保证重复点击同一行也响应
		connect(_pathList, &QTableWidget::cellClicked, this, &mPostResultPath::slot_pathItemSelected);
	}

	// 新建路径结果面板：清理旧状态并获取当前后处理视口及数据库
	void mPostResultPath::newPathResult(int caseid)
	{
		// 清除临时线条和高亮
		clearResult();
		// 清除起始点和终止点的拾取状态
		clearPointPick(true);
		clearPointPick(false);

		if (!getCVM)
			return;

		// 获取当前后处理渲染窗口
		_rWidget = getCVM->getPostRenderWidget();
		if (_rWidget == nullptr)
			return;

		// 根据 caseid 获取对应的后处理数据库

		// FR-08/R7：帧与变形系数变化 → 路径显示刷新（不重算）；挂接方式仿测量面板
		//（mPostMeasureTool.cpp:1331-1350，deformation 用 QueuedConnection 防渲染内联嵌套）
		std::shared_ptr<mxr::REBUILD_PostRender> postRender = _rWidget->getPostRender();
		if (postRender != nullptr)
		{
			if (_frameConn)
				disconnect(_frameConn);
			_frameConn = connect(postRender.get(), &mxr::REBUILD_PostRender::frameChanged,
				this, &mPostResultPath::slot_postFrameChanged);

			if (_deformConn)
				disconnect(_deformConn);
			_deformConn = connect(postRender.get(), &mxr::REBUILD_PostRender::deformationChanged,
				this, &mPostResultPath::slot_postDeformChanged, Qt::QueuedConnection);
		}
	}

	// 面板隐藏时：清理临时线条、高亮及拾取状态
	void mPostResultPath::hideEvent(QHideEvent* event)
	{
		clearResult();
		clearPointPick(true);
		clearPointPick(false);
		mPanelBase::hideEvent(event);
	}

	// 面板显示时：补挂帧/变形信号连接（QY-06：hide 后经 dock 布局恢复显示不经
	// newPathResult 入口，FR-08 帧跟随须在该路径下生效）；逐连接幂等，已挂不重复
	void mPostResultPath::showEvent(QShowEvent* event)
	{
		mPanelBase::showEvent(event);

		if (_rWidget == nullptr)
			return;

		std::shared_ptr<mxr::REBUILD_PostRender> postRender = _rWidget->getPostRender();
		if (postRender == nullptr)
			return;

		if (!_frameConn)
		{
			_frameConn = connect(postRender.get(), &mxr::REBUILD_PostRender::frameChanged,
				this, &mPostResultPath::slot_postFrameChanged);
		}
		if (!_deformConn)
		{
			_deformConn = connect(postRender.get(), &mxr::REBUILD_PostRender::deformationChanged,
				this, &mPostResultPath::slot_postDeformChanged, Qt::QueuedConnection);
		}
	}

	// 槽函数：点击“起始点”拾取按钮
	void mPostResultPath::slot_pickStartPoint()
	{
		startPointPick(true);
	}

	// 槽函数：点击“终止点”拾取按钮
	void mPostResultPath::slot_pickEndPoint()
	{
		startPointPick(false);
	}

	// 槽函数：点击“起始点”清除按钮
	void mPostResultPath::slot_clearStartPoint()
	{
		clearPointPick(true);
	}

	// 槽函数：点击“终止点”清除按钮
	void mPostResultPath::slot_clearEndPoint()
	{
		clearPointPick(false);
	}

	// 槽函数：点击“路径结果”按钮：校验 → 置“计算中”态 → 延迟到事件循环完成一次重绘后同步求解
	void mPostResultPath::slot_generatePath()
	{
		if (_startNodeID < 0 || _endNodeID < 0)
		{
			mGlobalSignals::getInstance()->outputMessageSig(2, QString("请先选择起始点和终止点"), true);
			return;
		}
		if (_startNodeID == _endNodeID)
		{
			mGlobalSignals::getInstance()->outputMessageSig(2, QString("起始点与终止点不能相同"), true);
			return;
		}
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	// 设置拾取按钮的视觉状态：selecting 为 true 时显示淡蓝色发光效果
	void mPostResultPath::setPickButtonSelecting(QWidget* btn, bool selecting)
	{
		if (btn == nullptr)
			return;

		QGraphicsDropShadowEffect* glow = qobject_cast<QGraphicsDropShadowEffect*>(btn->graphicsEffect());
		if (glow == nullptr)
		{
			glow = new QGraphicsDropShadowEffect(btn);
			btn->setGraphicsEffect(glow);
		}

		if (selecting)
		{
			glow->setColor(QRgb(0x5677fc));     // 淡蓝色
			glow->setBlurRadius(5);             // 羽化半径
			glow->setOffset(0, 0);
		}
		else
		{
			glow->setColor(QRgb(0xdcdcdc));     // 亮灰色，默认
			glow->setBlurRadius(0);
			glow->setOffset(0, 0);
		}
	}

	// 开始节点拾取：isStart 为 true 表示拾取起始点，false 表示拾取终止点
	void mPostResultPath::startPointPick(bool isStart)
	{
		if (_rWidget == nullptr)
			return;

		// 避免同时进入两种拾取状态：如果当前开始拾取起始点，则先结束终止点拾取状态
		if (isStart && _endPointSelecting)
			clearPointPick(false);
		if (!isStart && _startPointSelecting)
			clearPointPick(true);

		// 根据 isStart 获取对应的状态引用
		bool& selecting = isStart ? _startPointSelecting : _endPointSelecting;
		QMetaObject::Connection& conn = isStart ? _startPointPickConn : _endPointPickConn;
		PosPickWidget1& panel = isStart ? _startPointPanel : _endPointPanel;

		// 切换拾取状态：当前未拾取则进入，当前已拾取则退出
		selecting = !selecting;
		if (selecting)
		{
			// 清空当前点记录，表示准备重新拾取
			if (isStart)
			{
				_startNodeID = -1;
				_startNodePos = QVector3D();
			}
			else
			{
				_endNodeID = -1;
				_endNodePos = QVector3D();
			}
			panel.setState(false);

			// 进入新的拾取前，先清空 MeshNode 选择容器，避免残留上次拾取结果
			auto meshData = _rWidget->getSelectionContainer()->getMeshSelectData();
			meshData->UpdateSelectDataByType(mxr::SelectionOperate::CLEAR, mxr::SelectionInfoType::MeshNode, {});
			MechPreData::UpdatePostWidgetHighlight(_rWidget);

			// 设置拾取过滤器为节点拾取，并监听选择容器就绪信号
			_rWidget->setPickFilter(mxr::PickFilter::PickMeshNode);
			conn = connect(_rWidget->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer,
				this, [this, isStart]() { finishPointPick(isStart); });
			setPickButtonSelecting(panel.btnok, true);
		}
		else
		{
			// 退出拾取状态：断开信号连接并恢复按钮样式
			if (conn)
				disconnect(conn);
			setPickButtonSelecting(panel.btnok, false);
		}
	}

	// 节点拾取完成：从选择容器中提取最新拾取到的节点，并记录到对应成员
	void mPostResultPath::finishPointPick(bool isStart)
	{
		if (_rWidget == nullptr)
			return;

		PosPickWidget1& panel = isStart ? _startPointPanel : _endPointPanel;
		bool& selecting = isStart ? _startPointSelecting : _endPointSelecting;
		QMetaObject::Connection& conn = isStart ? _startPointPickConn : _endPointPickConn;

		// 从选择容器中获取 MeshNode 类型的拾取结果
		auto nodes = _rWidget->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(mxr::SelectionInfoType::MeshNode);
		if (nodes.empty())
		{
			mGlobalSignals::getInstance()->outputMessageSig(2, QString("未拾取到节点"), true);
			return;
		}

		int nodeID = nodes[0].data_id.node_id;

		// 保留当前节点高亮，只清除其他可能的拾取类型（线、面、单元、部件），避免显示混乱
		auto meshData = _rWidget->getSelectionContainer()->getMeshSelectData();
		meshData->UpdateSelectDataByType(mxr::SelectionOperate::CLEAR, mxr::SelectionInfoType::MeshLine, {});
		meshData->UpdateSelectDataByType(mxr::SelectionOperate::CLEAR, mxr::SelectionInfoType::MeshFace, {});
		meshData->UpdateSelectDataByType(mxr::SelectionOperate::CLEAR, mxr::SelectionInfoType::MeshElement, {});
		meshData->UpdateSelectDataByType(mxr::SelectionOperate::CLEAR, mxr::SelectionInfoType::MeshPart, {});

		if (isStart)
		{
			// 记录起始节点 ID 及其变形后坐标
			_startNodeID = nodeID;
			_startNodePos = getDeformedNodePosition(nodeID);
		}
		else
		{
			// 记录终止节点 ID 及其变形后坐标
			_endNodeID = nodeID;
			_endNodePos = getDeformedNodePosition(nodeID);
		}

		// 更新面板显示：显示已选节点 ID
		panel.labelpicked->setText(QString("已选择节点 %1").arg(nodeID));
		panel.setState(true);

		// 结束本次拾取状态：断开信号连接并恢复按钮样式
		if (conn)
			disconnect(conn);
		selecting = false;
		setPickButtonSelecting(panel.btnok, false);
	}

	// 清除指定点的拾取状态：isStart 为 true 则清除起始点，false 则清除终止点
	void mPostResultPath::clearPointPick(bool isStart)
	{
		PosPickWidget1& panel = isStart ? _startPointPanel : _endPointPanel;
		bool& selecting = isStart ? _startPointSelecting : _endPointSelecting;
		QMetaObject::Connection& conn = isStart ? _startPointPickConn : _endPointPickConn;

		// 断开拾取信号连接
		if (conn)
			disconnect(conn);

		selecting = false;
		setPickButtonSelecting(panel.btnok, false);

		if (isStart)
		{
			_startNodeID = -1;
			_startNodePos = QVector3D();
		}
		else
		{
			_endNodeID = -1;
			_endNodePos = QVector3D();
		}
		panel.setState(false);
	}

	// 获取节点在当前动画帧下的变形后坐标：原始坐标 + 位移缩放
	QVector3D mPostResultPath::getDeformedNodePosition(int nodeID) const
	{
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return QVector3D();
	}

	// 计算线段与网格相交的单元，并返回这些单元包含的节点 ID 集合
	std::vector<int> mPostResultPath::findIntersectionNodeIDs(int startNodeID, int endNodeID) const
	{
		std::vector<int> result;
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return result;
	}

	// 计算线段与单元面的交点坐标，返回沿起点到终点方向排序的点序列
	std::vector<QVector3D> mPostResultPath::findIntersectionPoints(int startNodeID, int endNodeID) const
	{
		std::vector<QVector3D> result;
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return result;
	}

	// 计算线段与网格实际相交的单元，返回 <part_id, ele_rid> 列表
	std::vector<std::pair<int, int>> mPostResultPath::findIntersectionElements(int startNodeID, int endNodeID) const
	{
		std::vector<std::pair<int, int>> result;
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return result;
	}

	// 计算包含指定节点的所有单元，返回 <part_id, ele_rid> 列表
	std::vector<std::pair<int, int>> mPostResultPath::findElementsByNode(int nodeID) const
	{
		std::vector<std::pair<int, int>> result;
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return result;
	}

	// “计算中”状态切换：按钮置灰改文本，拾取/列表/曲线生成按钮禁用（02 §3.3，防求解期间竞态）
	void mPostResultPath::setComputingState(bool computing)
	{
		_btnPathResult->setEnabled(!computing);
		_btnPathResult->setText(computing ? QString("计算中…") : QString("路径结果"));
		_startPointPanel.btnok->setEnabled(!computing);
		_startPointPanel.btnclear->setEnabled(!computing);
		_endPointPanel.btnok->setEnabled(!computing);
		_endPointPanel.btnclear->setEnabled(!computing);
		_btnCurveGeneration->setEnabled(!computing);
		_pathList->setEnabled(!computing && !_paths.empty());
	}

	// X1 件2：路径拓扑/列表填充三件（db modeldata 消费）随库族退役删（计算链坍缩在案）。

	// singleShot 延迟执行：点击时建图、求解、用后即释（03 §2.3-A），并按结果分发
	// X1 件2：本计算链的 db 拓扑源同上一计算函数随库族退役断供（X2 手测清单）。
	void mPostResultPath::solveAndShowPath()
	{
		return;
	}

	// 绘制指定序号路径：temp 折线（节点真实 ID 对，切帧由 proxy 按当前帧重解析）+
	// 路径节点标记（当前帧变形后绝对坐标，切帧需重设）
	void mPostResultPath::showPath(int index)
	{
		if (index < 0 || index >= (int)_paths.size())
			return;
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	// FR-08：按当前帧刷新起终点记录坐标与路径显示位置（拓扑不重算、列表不动）
	void mPostResultPath::refreshPathDisplay()
	{
		if (_currentPathIndex < 0 || _currentPathIndex >= (int)_paths.size())
			return;

		if (_startNodeID >= 0)
			_startNodePos = getDeformedNodePosition(_startNodeID);
		if (_endNodeID >= 0)
			_endNodePos = getDeformedNodePosition(_endNodeID);
		showPath(_currentPathIndex);
	}

	// 保留起终点高亮，清除其他节点拾取类型（原 drawTempLineAndHighlight :617-625 迁移；
	// Q6=A：不再向 MeshElement 容器写相交单元高亮）
	void mPostResultPath::keepEndPointHighlights()
	{
		if (_rWidget == nullptr)
			return;

		auto meshData = _rWidget->getSelectionContainer()->getMeshSelectData();
		std::vector<MeshSelectInfoData> keepNodes;
		for (const MeshSelectInfoData& n : meshData->getSelectDataByType(mxr::SelectionInfoType::MeshNode))
		{
			if (n.data_id.node_id == _startNodeID || n.data_id.node_id == _endNodeID)
				keepNodes.push_back(n);
		}
		meshData->UpdateSelectDataByType(mxr::SelectionOperate::CLEAR, mxr::SelectionInfoType::MeshNode, {});
		meshData->UpdateSelectDataByType(mxr::SelectionOperate::ADD, mxr::SelectionInfoType::MeshNode, keepNodes);
	}

	// X1 件2：路径拓扑/列表填充三件（db modeldata 消费）随库族退役删（计算链坍缩在案）。

	// 清空路径结果：_paths/当前序号/列表/汇总行/显隐指纹
	void mPostResultPath::clearPathResults()
	{
		_paths.clear();
		_currentPathIndex = -1;
		_fingerValid = false;
		_summaryLabel->setText(QString("最短路径（尚未计算）"));
	}

	// 计算显隐指纹：模型指针 + Σ(部件可见位 + 隐藏单元计数)。
	// 复杂度 O(总单元数)（getMaskEleNum 逐 cell_info 扫描，Σ 各 part），仅低频重检时机调用
	bool mPostResultPath::computeVisibilityFingerprint(qint64& fp) const
	{
		fp = 0;
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return false;
	}

	// R6 惰性显隐指纹重检：不一致则按当前显隐自动重算并整体刷新（FR-07/边界 6；
	// 重算后不连通则按 FR-06 清空提示）
	void mPostResultPath::checkVisibilityFingerprint()
	{
		if (!_fingerValid || _paths.empty())
			return;
		// 防重入（BUG-01 修复配套）：已有求解排队（点击或自动重算）时跳过本次重检，
		// 待 solveAndShowPath 完成后按新指纹基线评估，避免重复入队
		if (_solvePending)
			return;

		qint64 fp = 0;
		if (!computeVisibilityFingerprint(fp))
		{
			clearPathResults();
			return;
		}
		if (fp == _fingerValue)
			return;

		// BUG-01（S6 第 1 轮修复，02 §3.3 QY-04 定案）：自动重算与点击「路径结果」同策略——
		// 先置“计算中”态，singleShot(0) 让事件循环完成一次重绘后同步求解（NFR-1：任何情况
		// 不允许无提示假死）；求解完成由 solveAndShowPath 统一恢复使能并刷新列表/3D
		setComputingState(true);
		_solvePending = true;
		QTimer::singleShot(0, this, [this]() { solveAndShowPath(); });
	}

	// 槽函数：点击列表条目 → 切换当前高亮路径（FR-05：只换渲染数据，不重算）
	void mPostResultPath::slot_pathItemSelected(int row, int column)
	{
		Q_UNUSED(column);
		if (row < 0 || row >= (int)_paths.size())
			return;
		showPath(row);

		// R6：列表点击是显隐指纹惰性重检时机之一
		checkVisibilityFingerprint();
	}

	// 槽函数：云图帧变化 → 刷新显示位置 + 显隐指纹惰性重检
	void mPostResultPath::slot_postFrameChanged()
	{
		refreshPathDisplay();

		// R6/评审 C3 写死策略：动画播放中跳过指纹重检（播放中用户不可能同时改显隐，
		// 停止/下次交互必补检）。播放判定：frameChanged 高频连发（与上次间隔 <250ms）
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		const bool playing = (now - _lastFrameChangeMs) < 250;
		_lastFrameChangeMs = now;
		if (!playing)
			checkVisibilityFingerprint();
	}

	// 槽函数：变形系数变化 → 刷新显示位置 + 显隐指纹惰性重检（低频手动操作）
	void mPostResultPath::slot_postDeformChanged()
	{
		refreshPathDisplay();
		checkVisibilityFingerprint();
	}

	// 清理结果：路径数据/列表清空、帧信号断开、临时线条节点与网格高亮清除
	void mPostResultPath::clearResult()
	{
		// 路径结果与列表清理（不依赖视口，先于 _rWidget 判空执行）
		clearPathResults();

		// R7：断开帧/变形信号连接（与测量面板连接管理同款）
		if (_frameConn)
		{
			disconnect(_frameConn);
			_frameConn = QMetaObject::Connection();
		}
		if (_deformConn)
		{
			disconnect(_deformConn);
			_deformConn = QMetaObject::Connection();
		}

		if (_rWidget == nullptr)
			return;

		std::shared_ptr<mxr::REBUILD_PostRender> postRender = _rWidget->getPostRender();
		if (postRender == nullptr)
			return;

		// S5 新门面：清空临时节点和临时线条数据=G5 TempMark 整面替换为空（空集重置）
		mxr::TempMarkParams tempMark;
		postRender->addObject(tempMark);
		postRender->updateHighLightRender();

		// 清除后处理网格拾取高亮
		MechPreData::ClearPostWidgetMeshPick(_rWidget);
		MechPreData::UpdatePostWidgetHighlight(_rWidget);

		// 刷新视口
		_rWidget->updatePaint();
	}

	// X1 件2：路径拓扑/列表填充三件（db modeldata 消费）随库族退役删（计算链坍缩在案）。

	// 点击“曲线生成”按钮：沿当前选中路径的节点序列取样生成曲线（FR-09，2026-11-02 用户修订定稿）
	// X 轴 = 路径点序号 1～N（N=当前路径节点数）；Y 轴 = 节点真实结果值。
	// 旧“起终点直线求交取样”口径（R8）已废弃，不再保留任何回退分支。
	// type==0（结果在节点上）：直接取节点结果值；type==1（结果在单元上）：路径节点取其
	// 与路径上前一节点所成路径边关联单元的结果值（起点取其后第一条路径边），
	// 边-单元关联与 mPostPathSolver 建图数据一致（沿单元棱边相邻，见 buildEdgeElementMap）。
	// 列表切换当前路径不自动重画本曲线（无信号联动），重新点击本按钮才按新当前路径取样。
	void mPostResultPath::slot_generateNodeCurve()
	{
		// FR-09 前置：未计算路径（列表无当前选中条目）时提示后返回，不自动计算、不回退直线求交
		if (_currentPathIndex < 0 || _currentPathIndex >= (int)_paths.size())
		{
			mGlobalSignals::getInstance()->outputMessageSig(2, QString("请先点击路径结果计算最短路径"), true);
			return;
		}
		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostResultPath::openPlotInFloatWindow(const QString& vname, PlotView::mPlotView* plotView)
	{
		mPostPlotFloatWindow* floatWin = nullptr;
		if (_plotFloatWindows.contains(vname))
		{
			floatWin = _plotFloatWindows[vname];
            if (floatWin == nullptr)
            {
                // 旧窗口已被外部关闭，移除失效条目
                _plotFloatWindows.remove(vname);
                floatWin = new mPostPlotFloatWindow();
                _plotFloatWindows[vname] = floatWin;
            }
			floatWin->setPlotView(plotView);
			floatWin->setWindowTitleText(vname);
		}
		else
		{
			floatWin = new mPostPlotFloatWindow();
			floatWin->setWindowTitleText(vname);
			floatWin->setPlotView(plotView);
			_plotFloatWindows[vname] = floatWin;
		}

		QString keyName = vname + "PostWidow";
		mDockLayoutManager::getInstance()->addDockToBottom(floatWin, vname, keyName);
	}

	void mPostResultPath::cachePlotData(const QString& vname, const PlotDataCache& cache)
	{
		_plotDataCache[vname] = cache;
	}
}
