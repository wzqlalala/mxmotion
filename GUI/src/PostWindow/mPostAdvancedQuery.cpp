#include "mPostCorpusUiHelpers.h"   // q 元数据共享件（db 折回已随库族退役删）
#include "mPostAdvancedQuery.h"

#include <QFormLayout>
#include <algorithm>

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mDockLayoutManager.h"

//MxFunctions
#include "mGlobalSignals.h"

//BasicData
#include "mPhysicalFieldEnum.h"

//Post
#include "mPostEnumType.h"   // X1 件3：Compones 供型（原 mPostResultDataStruct.h 随 db 族死面退役）
// X1 步骤3 前置：Compones 定义迁往 mPostEnumType.h（死面头退役前先迁存续型，
// 本文件 readQueryCompones 出参值定义需要完整类型）
#include "mPostEnumType.h"
#include "mMxdbThread.h"
#include "mIMxdbFile1.h"
// （mIMxdbFile1.h 所在的 PostIOFile 目录）命中 MIOFile 版枚举，先于本行会被 Common 版遮蔽
#include "mPostInfoHub.h"
#include "mPost3DResult.h"
#include "mAppConfiguration.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/view/REBUILD_PostModelRender.h"
#include "mxr/view/REBUILD_PostOneFrameRender.h"
// P4-b 稳定组 T4（2026-11-15）：高级查询面板的后处理数据读点从旧数据结构
//（mPostModelData 直访）换源到查询接口 q（postbridge::PostCorpusQuery）。
// q 经 findPostCorpusQuery 领取，全程只读；每处换源点旁挂一行影子探针
// PANEL_PROBE 比对新旧值（MXPANEL_SHADOW 开关，收口批统一拆）。
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键/postName 两级发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（值/节点/部件/帧四族）

//窗口
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mOtherFunction.h"
using namespace PostData;


using namespace MxFunctions;
using namespace MechCommon;
using namespace MechPreData;
using namespace MIOFile;

namespace
{
	// 读数据失败的历史行为是静默（查询表格无数据无从排查），统一落输出窗口；
	// 文案口径与云图/动画 native 分支一致
	void reportQueryReadFailure(int frame, const QString& varstr, const QString& compostr,
		const QString& postPathName)
	{
		const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
		mGlobalSignals::getInstance()->outputMessageSig(2,
			isChinese ? QStringLiteral("高级查询读取结果分量失败：帧%1，变量%2，分量%3（%4），详见调试日志")
							.arg(frame).arg(varstr).arg(compostr).arg(postPathName)
					  : QStringLiteral("Advanced query failed to read result component: frame %1, variable %2, component %3 (%4); see the debug log for details")
							.arg(frame).arg(varstr).arg(compostr).arg(postPathName),
			true);
	}

}

namespace PostWindow
{
	mPostAdvancedQueryPanel::mPostAdvancedQueryPanel(QWidget* parent) : mPanelBase(parent)
	{
		_mainLayout = new QVBoxLayout(this);
		_mainLayout->setContentsMargins(2, 0, 2, 0);
		this->setStyleSheet(
			"mPostAdvancedQueryPanel { background-color: white; }"

			"QComboBox QAbstractItemView {"
			"    background-color: white;"     /* 白底   */
			"    color: black;"                /* 黑字   */
			"    selection-background-color: #3399ff;" /* 悬停高亮，可自定 */
			"    selection-color: black;"      /* 悬停时文字保持黑色 */
			"}");

		FoldSection* defineFold = new FoldSection("定义", this);
		_comboApply = new QComboBox();
		_comboType = new QComboBox();
		_comboValType = new QComboBox();
		_lineEditValue = new QLineEdit();
		_checkThreshold = new QCheckBox("警告阈值");
		_spinThreshold = new QSpinBox();
		_comboRange = new QComboBox();
		_btnQuery = new QPushButton("查询");

		//应用于
		defineFold->addRow(new QLabel("应用于"), _comboApply, _comboType);
		QStringList list = {"所有", "显示"};
		_comboApply->addItems(list);

		//值
		defineFold->addRow(new QLabel("值"), _comboValType, _lineEditValue);
		QStringList type = { ">=", "<=" };
		_comboValType->addItems(type);
		_comboValType->setFixedWidth(100);
		QDoubleValidator* validator = new QDoubleValidator(this);
		validator->setRange(-1000000000.0, 1000000000.0);
		validator->setDecimals(10);
		_lineEditValue->setValidator(validator);

		//
		QLabel* label = new QLabel("%");
		defineFold->addRow(new QLabel(""), _checkThreshold, _spinThreshold, label);
		_checkThreshold->setFixedWidth(80);
		label->setFixedWidth(15);
		_spinThreshold->setRange(1, 99);
		_spinThreshold->setValue(85);
		_checkThreshold->setChecked(true);

		//范围
		defineFold->addRow(new QLabel("范围"), _comboRange);
		QStringList range = {"当前帧", "当前工况"};
		_comboRange->addItems(range);

		//查询
		defineFold->addRow(_btnQuery);
		connect(_btnQuery, SIGNAL(clicked()), this, SLOT(slot_query()));
		
		defineFold->refreshLayout();
		m_foldWidgets.append(defineFold);
		_mainLayout->addWidget(defineFold);
		_mainLayout->addStretch();

		//connect
		connect(_comboType, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_applyTypeChange(const QString&)));
		connect(_comboValType, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_valTypeChange(const QString&)));
	}

	void mPostAdvancedQueryPanel::updateAdvancedQueryPanel()
	{
		REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderWidget();
		if (rebuildPostRend == nullptr) return;

		auto  postRender = rebuildPostRend->getPostRender();
		if (postRender == nullptr) return;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
		if (guidata == nullptr) return;

		QString postname = rebuildPostRend->getPostDataName();

		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostAdvancedQueryPanel::mergeHash(QHash<int, double>& hash, QHash<int, double>& hash1, QHash<int, double>& hash2)
	{
		auto it = hash1.begin();
		while (it != hash1.end())
		{
			hash.insert(it.key(), it.value());
			++it;
		}

		it = hash2.begin();
		while (it != hash2.end())
		{
			hash.insert(it.key(), it.value());
			++it;
		}
	}

	void mPostAdvancedQueryPanel::mergeHash(QHash<int, float>& hash, QHash<int, float>& hash1, QHash<int, float>& hash2)
	{
		auto it = hash1.begin();
		while (it != hash1.end())
		{
			hash.insert(it.key(), it.value());
			++it;
		}

		it = hash2.begin();
		while (it != hash2.end())
		{
			hash.insert(it.key(), it.value());
			++it;
		}
	}

	void mPostAdvancedQueryPanel::mergeHash(QHash<int, double>& hash, QHash<int, QHash<int, double>>& hash1, QHash<int, QHash<int, double>>& hash2)
	{
		auto it = hash1.begin();
		while (it != hash1.end())
		{
			double averVal = 0.0;
			QList<double> lis = it.value().values();

			for (auto val : lis)
			{
				averVal += val;
			}

			averVal /= lis.size();

			hash.insert(it.key(), averVal);
			++it;
		}

		it = hash2.begin();
		while (it != hash2.end())
		{
			double averVal = 0.0;
			QList<double> lis = it.value().values();

			for (auto val : lis)
			{
				averVal += val;
			}

			averVal /= lis.size();

			hash.insert(it.key(), averVal);
			++it;
		}
	}

	void mPostAdvancedQueryPanel::mergeHash(QHash<int, float>& hash, QHash<int, QHash<int, float>>& hash1, QHash<int, QHash<int, float>>& hash2)
	{
		auto it = hash1.begin();
		while (it != hash1.end())
		{
			float averVal = 0.0;
			QList<float> lis = it.value().values();

			for (auto val : lis)
			{
				averVal += val;
			}

			averVal /= lis.size();

			hash.insert(it.key(), averVal);
			++it;
		}

		it = hash2.begin();
		while (it != hash2.end())
		{
			float averVal = 0.0;
			QList<float> lis = it.value().values();

			for (auto val : lis)
			{
				averVal += val;
			}

			averVal /= lis.size();

			hash.insert(it.key(), averVal);
			++it;
		}
	}

	void mPostAdvancedQueryPanel::slot_valTypeChange(const QString& text)
	{
		if (text == "Top N" || text == "Bottom N")
		{
			_checkThreshold->setDisabled(true);
			QIntValidator* validator = new QIntValidator();
			_lineEditValue->setValidator(validator);
		}
		else
		{
			_checkThreshold->setDisabled(false);
			QDoubleValidator* validator = new QDoubleValidator();
			validator->setDecimals(10);
			_lineEditValue->setValidator(validator);
		}
	}

	void mPostAdvancedQueryPanel::slot_query()
	{
		REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderWidget();
		if (rebuildPostRend == nullptr) return;

		auto  postRender = rebuildPostRend->getPostRender();
		if (postRender == nullptr) return;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
		if (guidata == nullptr) return;
		QString postname = rebuildPostRend->getPostDataName();

		//判断输入参数合法性
		int ret = isReasonable();
		if (!ret)
		{
			return;
		}

		mDockLayoutManager::getInstance()->activateDock("Table");

		mTableDataWindow::getInstance()->setUseCurve(false);
		_tableWidget = mTableDataWindow::getInstance()->getTableWidget();
		_tableWidget->clear();
		_tableWidget->setRowCount(0);
		//设置表头
		setTabelHeader();

		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostAdvancedQueryPanel::slot_sortColumn(int col)
	{
		_tableWidget->setSortingEnabled(false);
		Qt::SortOrder order = _tableWidget->horizontalHeader()->sortIndicatorOrder();
		_tableWidget->setSortingEnabled(true);
		_tableWidget->sortByColumn(col, order);
	}

	void mPostAdvancedQueryPanel::setTabelHeader()
	{
		QStringList list{};
		
		//设置表格
		if (_comboType->currentText().trimmed() == "部件")
		{
			_tableWidget->setColumnCount(6);
			if (_isEle)
			{
				if (_comboValType->currentText() == ">=")
				{
					list << "工况" << "帧" << "部件ID" << "部件名" << "最大单元ID" << "最大值";
				}
				else
				{
					list << "工况" << "帧" << "部件ID" << "部件名" << "最小单元ID" << "最小值";
				}
			}
			else
			{
				if (_comboValType->currentText() == ">=")
				{
					list << "工况" << "帧" << "部件ID" << "部件名" << "最大节点ID" << "最大值";
				}
				else
				{
					list << "工况" << "帧" << "部件ID" << "部件名" << "最小节点ID" << "最小值";
				}
			}
		}
		else if (_comboType->currentText().trimmed() == "单元")
		{
			_tableWidget->setColumnCount(6);
			list << "工况" << "帧" << "单元ID" << "结构" << "部件ID" << "值";
		}
		else
		{
			_tableWidget->setColumnCount(5);
			list << "工况" << "帧" << "节点ID" << "部件ID" << "值";
		}

		_tableWidget->setHorizontalHeaderLabels(list);
		_tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::QHeaderView::Stretch);
		connect(_tableWidget->horizontalHeader(), &QHeaderView::sectionClicked, this, &mPostAdvancedQueryPanel::slot_sortColumn);
		_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_tableWidget->verticalHeader()->setVisible(false);
	}

	bool mPostAdvancedQueryPanel::isReasonable()
	{
		if (_lineEditValue->text().trimmed() == "")
		{
			mGlobalSignals::getInstance()->outputMessageSig("请输入值！");
			return false;
		}

		if (_comboValType->currentText() != "Top N" && _comboValType->currentText() != "Bottom N")
		{
			int val = _spinThreshold->value();
			if (val < 1 || val>99)
			{
				mGlobalSignals::getInstance()->outputMessageSig("无效百分比！");
				return false;
			}
		}
		else
		{
			int val = _lineEditValue->text().toInt();
			if (val < 0)
			{
				mGlobalSignals::getInstance()->outputMessageSig("请输入有效值！");
				return false;
			}
		}
		return true;
	}

	void mPostAdvancedQueryPanel::clearFilterAndShowAllPart()
	{
        if (!getCVM) return;
		//清除过滤
		REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderWidget();
		if (rebuildPostRend == nullptr) return;

		auto  postRender = rebuildPostRend->getPostRender();
		if (postRender == nullptr) return;

		auto dataProxy = postRender->frameProxy(postRender->currentFrame());
		if (dataProxy == nullptr)
			return;

		// 查询查询数据代理
		mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(dataProxy->getRendQueryDataProxy());
		query_proxy1->setFilterType(mxr::FilterType::NONE);

		// S5 GUI 迁移（引擎缺通道移交项，编译强制）：getOneFrameRender 下钻通道随门面
		// 直接替换消亡——实例级过滤等值清理（deleteSingleContour）暂无 G 通道等价物，
		// 视觉挂起待渲染批次补通道后恢复（05 实施记录“新发现调用点”章登记）

		//获取GUI数据
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
		if (guidata == nullptr) return;

		QString postName = rebuildPostRend->getPostDataName();
		//显示
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	// X1 件2：四件族（db 参数型）调用面已随前批坍缩亡，整删（git 取回）。


	void mPostAdvancedQueryPanel::filterPartModel(QList<int> ids, int f)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		if (postRend == nullptr) return;

		auto  postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		QString postName = postRend->getPostDataName();

		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	// X1 件2：四件族（db 参数型）调用面已随前批坍缩亡，整删（git 取回）。


	void mPostAdvancedQueryPanel::filterNodeOrElement(QHash<int, double>& results, Compones& compone)	{
		int warnVal = 100;
		if (_checkThreshold->isCheckable())
		{
			if (_checkThreshold->isChecked())
			{
				warnVal = _spinThreshold->value();
			}
		}

		if (_comboValType->currentText() == ">=")
		{
			double val = _lineEditValue->text().toDouble();
			val = val * (warnVal / 100.0);
			//筛大于等于的值
			QHash<int, double> idValmapD{};
			QHash<int, float> idValmapF{};
			if (compone.isNodeFace)
			{
				if (compone.isD)
				{
					mergeHash(idValmapD, compone.dRValue, compone.dQValue);
					auto it = idValmapD.begin();
					while (it != idValmapD.end())
					{
						double v = it.value();
						if (qFuzzyCompare(val, v))
						{
							results.insert(it.key(), v);
						}
						else
						{
							if (v > val)
							{
								results.insert(it.key(), v);
							}
						}

						++it;
					}
				}
				else
				{
					mergeHash(idValmapF, compone.fRValue, compone.fQValue);
					auto it = idValmapF.begin();
					while (it != idValmapF.end())
					{
						double v = it.value();
						if (qFuzzyCompare(val, v))
						{
							results.insert(it.key(), v);
						}
						else
						{
							if (v > val)
							{
								results.insert(it.key(), v);
							}
						}

						++it;
					}
				}
			}
			else
			{
				if (compone.isD)
				{
					mergeHash(idValmapD, compone.value1, compone.value2);
					auto it = idValmapD.begin();
					while (it != idValmapD.end())
					{
						double v = it.value();
						if (qFuzzyCompare(val, v))
						{
							results.insert(it.key(), v);
						}
						else
						{
							if (v > val)
							{
								results.insert(it.key(), v);
							}
						}

						++it;
					}
				}
				else
				{
					mergeHash(idValmapF, compone.value3, compone.value4);
					auto it = idValmapF.begin();
					while (it != idValmapF.end())
					{
						double v = it.value();
						if (qFuzzyCompare(val, v))
						{
							results.insert(it.key(), v);
						}
						else
						{
							if (v > val)
							{
								results.insert(it.key(), v);
							}
						}

						++it;
					}
				}
			}
			filterModel(val, 0);
		}
		else if (_comboValType->currentText() == "<=")
		{
			double val = _lineEditValue->text().toDouble();
			val = val + val * (1 - warnVal / 100.0);
			//筛小于等于的值
			QHash<int, double> idValmapD{};
			QHash<int, float> idValmapF{};
			if (compone.isNodeFace)
			{
				if (compone.isD)
				{
					mergeHash(idValmapD, compone.dRValue, compone.dQValue);
					auto it = idValmapD.begin();
					while (it != idValmapD.end())
					{
						double v = it.value();
						if (qFuzzyCompare(val, v))
						{
							results.insert(it.key(), v);
						}
						else
						{
							if (v < val)
							{
								results.insert(it.key(), v);
							}
						}

						++it;
					}
				}
				else
				{
					mergeHash(idValmapF, compone.fRValue, compone.fQValue);
					auto it = idValmapF.begin();
					while (it != idValmapF.end())
					{
						double v = it.value();
						if (qFuzzyCompare(val, v))
						{
							results.insert(it.key(), v);
						}
						else
						{
							if (v < val)
							{
								results.insert(it.key(), v);
							}
						}

						++it;
					}
				}
			}
			else
			{
				if (compone.isD)
				{
					mergeHash(idValmapD, compone.value1, compone.value2);
					auto it = idValmapD.begin();
					while (it != idValmapD.end())
					{
						double v = it.value();
						if (qFuzzyCompare(val, v))
						{
							results.insert(it.key(), v);
						}
						else
						{
							if (v < val)
							{
								results.insert(it.key(), v);
							}
						}

						++it;
					}
				}
				else
				{
					mergeHash(idValmapF, compone.value3, compone.value4);
					auto it = idValmapF.begin();
					while (it != idValmapF.end())
					{
						double v = it.value();
						if (qFuzzyCompare(val, v))
						{
							results.insert(it.key(), v);
						}
						else
						{
							if (v < val)
							{
								results.insert(it.key(), v);
							}
						}

						++it;
					}
				}
			}
			filterModel(val, 1);
		}
		else if (_comboValType->currentText() == "Top N")
		{
			int num = _lineEditValue->text().toInt();

			//值最大的num节点
			QHash<int, double> idValmapD{};
			QHash<int, float> idValmapF{};
			double val;
			if (compone.isNodeFace)
			{
				if (compone.isD)
				{
					mergeHash(idValmapD, compone.dRValue, compone.dQValue);
					//排序
					std::multimap<double, int> temp{};
					auto it = idValmapD.begin();
					while (it != idValmapD.end())
					{
						temp.insert({ it.value(), it.key() });
						++it;
					}

					std::set<double> tempKeys{};
					auto mapIt = temp.begin();
					while (mapIt != temp.end())
					{
						tempKeys.insert(mapIt->first);
						++mapIt;
					}

					int n = 0;
					auto keyIt = tempKeys.rbegin();
					while (keyIt != tempKeys.rend())
					{
						if (n == num)
							break;
						val = *keyIt;
						auto range = temp.equal_range(val);
						for (auto it = range.first; it != range.second; ++it)
						{
							results.insert(it->second, it->first);
						}
						++n;
						++keyIt;
					}
				}
				else
				{
					mergeHash(idValmapF, compone.fRValue, compone.fQValue);
					//排序
					std::multimap<double, int> temp{};
					auto it = idValmapF.begin();
					while (it != idValmapF.end())
					{
						temp.insert({ it.value(), it.key() });
						++it;
					}

					std::set<double> tempKeys{};
					auto mapIt = temp.begin();
					while (mapIt != temp.end())
					{
						tempKeys.insert(mapIt->first);
						++mapIt;
					}

					int n = 0;
					auto keyIt = tempKeys.rbegin();
					while (keyIt != tempKeys.rend())
					{
						if (n == num)
							break;
						val = *keyIt;
						auto range = temp.equal_range(val);
						for (auto it = range.first; it != range.second; ++it)
						{
							results.insert(it->second, it->first);
						}
						++n;
						++keyIt;
					}
				}
			}
			else
			{
				if (compone.isD)
				{
					mergeHash(idValmapD, compone.value1, compone.value2);
					//排序
					std::multimap<double, int> temp{};
					auto it = idValmapD.begin();
					while (it != idValmapD.end())
					{
						temp.insert({ it.value(), it.key() });
						++it;
					}

					std::set<double> tempKeys{};
					auto mapIt = temp.begin();
					while (mapIt != temp.end())
					{
						tempKeys.insert(mapIt->first);
						++mapIt;
					}

					int n = 0;
					auto keyIt = tempKeys.rbegin();
					while (keyIt != tempKeys.rend())
					{
						if (n == num)
							break;
						val = *keyIt;
						auto range = temp.equal_range(val);
						for (auto it = range.first; it != range.second; ++it)
						{
							results.insert(it->second, it->first);
						}
						++n;
						++keyIt;
					}
				}
				else
				{
					mergeHash(idValmapF, compone.value3, compone.value4);
					//排序
					std::multimap<double, int> temp{};
					auto it = idValmapF.begin();
					while (it != idValmapF.end())
					{
						temp.insert({ it.value(), it.key() });
						++it;
					}

					std::set<double> tempKeys{};
					auto mapIt = temp.begin();
					while (mapIt != temp.end())
					{
						tempKeys.insert(mapIt->first);
						++mapIt;
					}

					int n = 0;
					auto keyIt = tempKeys.rbegin();
					while (keyIt != tempKeys.rend())
					{
						if (n == num)
							break;
						val = *keyIt;
						auto range = temp.equal_range(val);
						for (auto it = range.first; it != range.second; ++it)
						{
							results.insert(it->second, it->first);
						}
						++n;
						++keyIt;
					}
				}
			}
			filterModel(val, 0);
		}
		else
		{
			int num = _lineEditValue->text().toInt();

			//值最大的num节点
			QHash<int, double> idValmapD{};
			QHash<int, float> idValmapF{};
			double val;
			if (compone.isD)
			{
				mergeHash(idValmapD, compone.value1, compone.value2);
				//排序
				std::multimap<double, int> temp{};
				auto it = idValmapD.begin();
				while (it != idValmapD.end())
				{
					temp.insert({ it.value(), it.key() });
					++it;
				}

				std::set<double> tempKeys{};
				auto mapIt = temp.begin();
				while (mapIt != temp.end())
				{
					tempKeys.insert(mapIt->first);
					++mapIt;
				}

				int n = 0;
				auto keyIt = tempKeys.begin();
				while (keyIt != tempKeys.end())
				{
					if (n == num)
						break;
					val = *keyIt;
					auto range = temp.equal_range(val);
					for (auto it = range.first; it != range.second; ++it)
					{
						results.insert(it->second, it->first);
					}
					++n;
					++keyIt;
				}
			}
			else
			{
				mergeHash(idValmapF, compone.value3, compone.value4);
				//排序
				std::multimap<double, int> temp{};
				auto it = idValmapF.begin();
				while (it != idValmapF.end())
				{
					temp.insert({ it.value(), it.key() });
					++it;
				}

				std::set<double> tempKeys{};
				auto mapIt = temp.begin();
				while (mapIt != temp.end())
				{
					tempKeys.insert(mapIt->first);
					++mapIt;
				}

				int n = 0;
				auto keyIt = tempKeys.begin();
				while (keyIt != tempKeys.end())
				{
					if (n == num)
						break;
					val = *keyIt;
					auto range = temp.equal_range(val);
					for (auto it = range.first; it != range.second; ++it)
					{
						results.insert(it->second, it->first);
					}
					++n;
					++keyIt;
				}
			}
			filterModel(val, 1);
		}
	}

	// X1 件2：四件族（db 参数型）调用面已随前批坍缩亡，整删（git 取回）。


	// X1 件2：四件族（db 参数型）调用面已随前批坍缩亡，整删（git 取回）。


	void mPostAdvancedQueryPanel::filterModel(double value, int type)
	{
		REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderWidget();
		if (rebuildPostRend == nullptr) return;

		auto  postRender = rebuildPostRend->getPostRender();
		if (postRender == nullptr) return;

		// S5 GUI 迁移（引擎缺通道移交项，编译强制）：实例级过滤等值渲染（createSingle
		// Contour）暂无 G 通道等价物——视觉挂起待渲染批次补通道后恢复；数据侧过滤
		// 类型经 frameProxy 查询代理保留（05 实施记录登记）

		auto dataProxy = postRender->frameProxy(postRender->currentFrame());
		if (dataProxy == nullptr)
			return;

		// 查询查询数据代理
		mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(dataProxy->getRendQueryDataProxy());
		if (type == 0)
		{
			query_proxy1->setFilterType(mxr::FilterType::ABOVE);
		}
		else
		{
			query_proxy1->setFilterType(mxr::FilterType::BELOW);
		}
		rebuildPostRend->updatePaint();
	}

	void mPostAdvancedQueryPanel::addRow(QTableWidget* table, const QStringList& rowData, QColor color)
	{
		int row = table->rowCount();
		table->insertRow(row);
		for (int col = 0; col < rowData.size(); ++col) 
		{
			QTableWidgetItem* item = new QTableWidgetItem(rowData[col]);
			if (col == rowData.size() -1)
			{
				item->setForeground(QBrush(color));
			}
			table->setItem(row, col, item);
		}
	}

	void mPostAdvancedQueryPanel::slot_applyTypeChange(const QString& text)
	{
		QStringList list{};
		if (text == "部件")
		{
			list << ">=" << "<=";
		}
		else if (text == "单元")
		{
			list << ">=" << "<=" << "Top N" << "Bottom N";
		}
		else
		{
			list << ">=" << "<=" << "Top N" << "Bottom N";
		}
		_comboValType->blockSignals(true);
		_comboValType->clear();
		_comboValType->addItems(list);
		_comboValType->blockSignals(false);
	}

	void mPostAdvancedQueryPanel::hideEvent(QHideEvent* event)
	{
		clearFilterAndShowAllPart();
	}
}
