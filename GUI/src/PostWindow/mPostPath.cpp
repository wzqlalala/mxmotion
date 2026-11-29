#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mPostPath.h"

#include <QFormLayout>
#include <QHBoxLayout>

#include "mMechGlobalSignals.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mPostGUIData.h"
#include "mOtherFunction.h"
// P4-b 稳定组 T5（2026-11-15）：路径面板的后处理数据读点（真实号到连续号的
// 映射、按帧位移）从旧数据结构直访换源到查询接口 q（postbridge::PostCorpusQuery）。
// q 经 findPostCorpusQuery 按面板既有的 db 句柄领取，全程只读；每处换源点旁
// 挂一行影子探针 PANEL_PROBE 比对新旧值（MXPANEL_SHADOW 开关，收口批统一拆）。
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（值/节点/部件/帧四族）
using namespace PostData;



using namespace MechCommon;
using namespace MechPreData;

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

	mPostPathPanel::mPostPathPanel(QWidget* parent) : mPanelBase(parent)
	{
		_mainLayout = new QVBoxLayout(this);
		_mainLayout->setContentsMargins(2, 0, 2, 0);

		/********************类型********************/
		FoldSection* typeFold = new FoldSection("类型", this);

		//类型
		_comboPathType = new QComboBox();
		_comboPathType->addItems({ "节点" });
		typeFold->addRow(new QLabel("类型"), _comboPathType);

		typeFold->refreshLayout();
		m_foldWidgets.append(typeFold);
		_mainLayout->addWidget(typeFold);

		/********************路径列表********************/
		FoldSection* listFold = new FoldSection("路径列表", this);

		QGridLayout* layout = new QGridLayout();
		_listPathIds = new QListWidget();
		_listPathIds->setSelectionMode(QAbstractItemView::SingleSelection);

		NodeIdDelegate* delegate = new NodeIdDelegate(this);
		_listPathIds->setItemDelegate(delegate);

		QFrame* line = new QFrame(this);
		line->setFrameShape(QFrame::HLine);
		line->setFrameShadow(QFrame::Sunken); 
		line->setFixedHeight(10);

		_btnFront = new QToolButton(); _btnFront->setIcon(QIcon(":/mMainWidgets/Icon/post/shangyizheng.png")); _btnFront->setToolTip("添加于前");
		_btnEnd = new QToolButton(); _btnEnd->setIcon(QIcon(":/mMainWidgets/Icon/post/xiayizheng.png")); _btnEnd->setToolTip("添加于后");
		_btnAdd = new QToolButton(); _btnAdd->setIcon(QIcon(":/mMainWidgets/Icon/daoru3x.png")); _btnAdd->setToolTip("添加");
		_btnRemove = new QToolButton(); _btnRemove->setIcon(QIcon(":/mMainWidgets/Icon/minimize3x.png")); _btnRemove->setToolTip("移除");
		_btnClear = new QToolButton(); _btnClear->setIcon(QIcon(":/mMainWidgets/Icon/shanchu3x.png")); _btnClear->setToolTip("清空");

		_btnFront->setCheckable(true);
		_btnEnd->setCheckable(true);
		QButtonGroup* group = new QButtonGroup(this);
		group->addButton(_btnFront);
		group->addButton(_btnEnd);
		group->setExclusive(true); 
		_btnEnd->setChecked(true);

		layout->addWidget(_listPathIds, 0, 0, 8, 7);
		layout->addWidget(_btnFront, 0, 7);
		layout->addWidget(_btnEnd, 1, 7);
		layout->addWidget(line, 2, 7);
		layout->addWidget(_btnAdd, 3, 7);
		layout->addWidget(_btnRemove, 4, 7);
		layout->addWidget(_btnClear, 5, 7);

		listFold->addRow(layout);
		m_foldWidgets.append(listFold);
		_mainLayout->addWidget(listFold);
		_mainLayout->addStretch();

		// 连接信号槽
		connect(_btnAdd, &QToolButton::clicked, this, [this]() {
			slot_addItem();
		});
		connect(_btnRemove, &QToolButton::clicked, this, &mPostPathPanel::slot_removeItem);
		connect(_btnClear, &QToolButton::clicked, this, &mPostPathPanel::slot_clearItems);

		// 编辑完成
		connect(_listPathIds, &QListWidget::itemChanged, this, &mPostPathPanel::slot_itemChanged);
		//拾取新增
		//connect(_listPathIds->model(), &QAbstractItemModel::rowsInserted, this, &mPostPathPanel::storagePathData);
	}

	void mPostPathPanel::connectPickSig()
	{
		disconnectPickSig();
        if (!getCVM || !getCVM->getPostRenderWidget()) return;
		_conn = connect(getCVM->getPostRenderWidget()->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mPostPathPanel::slot_finishedPick);
	}

	void mPostPathPanel::disconnectPickSig()
	{
        if (!getCVM || !getCVM->getPostRenderWidget()) return;

		if (_conn)
			disconnect(_conn);
	}

	void mPostPathPanel::slot_finishedPick()
	{
		int num = 0;
		std::vector<MeshSelectInfoData> res;
		//获取拾取模式
		PickDataType pickDataType = getCVM->getPostPickDataType(num);
		if (pickDataType != PickDataType::Node) return;

		res = getCVM->getPostRenderWidget()->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(SelectionInfoType::MeshNode);
		if (res.size() == 0) return;

		int id = res[0].data_id.node_id;
		slot_addItem(MxFunctions::mNumberToString(id));
		getCVM->clearPick();
		storagePathData();
	}

	void mPostPathPanel::uneditPathPanel()
	{
		disconnectPickSig();
	}

	void mPostPathPanel::editPathForViewport(int caseid)
	{
		//视口绑定打开（用户定案 2026-11-04）：路径不按次生成实例——数据键=当前激活
		//后处理视口名：同视口重复打开沿用既有节点列表，切换视口后打开自动跟随。
		//条目登记按视口名幂等（路径数据挂在 PathInfo 条目上，无条目则 addPathData
		//静默无效，故首开该视口时登记）
		auto* curPriv = VMManager->getCurrentViewportPrivate();
		if (curPriv == nullptr || curPriv->getViewportType() != MxFunctions::ViewportPost3D)
		{
			return;
		}
		const QString viewName = curPriv->getViewportName();
		if (viewName.isEmpty())
		{
			return;
		}

		initUI();

		_curViewName = viewName;

		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostPathPanel::setCurViewName(const QString& viewName)
	{
		_curViewName = viewName;
	}

	void mPostPathPanel::updatePathGUI()
	{
		connectPickSig();

		bool isEnd;
		QStringList pathList;
		QVector<int> pathIDs;
		getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getPathData(_curViewName, isEnd, pathList, pathIDs);

		if (isEnd)
		{
			_btnFront->setChecked(false);
			_btnEnd->setChecked(true);
		}
		else
		{
			_btnFront->setChecked(true);
			_btnEnd->setChecked(false);
		}

		_listPathIds->blockSignals(true);
		_listPathIds->clear();
		for (auto str : pathList)
		{
			QListWidgetItem* item = new QListWidgetItem(str);
			item->setFlags(item->flags() | Qt::ItemIsEditable);
			_listPathIds->addItem(item);
		}
		_listPathIds->blockSignals(false);

		selectLastRow();

		//高亮路径
        highlightPath(pathIDs);

	}

	void mPostPathPanel::initUI()
	{
		_listPathIds->clear();
	}

	void mPostPathPanel::addItem(QString str)
	{
		QListWidgetItem* item = new QListWidgetItem(str);
		item->setFlags(item->flags() | Qt::ItemIsEditable);
		_listPathIds->addItem(item);
		_listPathIds->editItem(item);
	}

	void mPostPathPanel::addPickItem(int id)
	{
		QString str = MxFunctions::mNumberToString(id);
		QListWidgetItem* item = new QListWidgetItem(str);
		item->setFlags(item->flags() | Qt::ItemIsEditable);
		_listPathIds->addItem(item);
	}

	void mPostPathPanel::insertItemAt(int row, const QString& text)
	{
		QListWidgetItem* item = new QListWidgetItem(text);
		item->setFlags(item->flags() | Qt::ItemIsEditable);
		_listPathIds->insertItem(row, item);
		_listPathIds->editItem(item);
	}

	void mPostPathPanel::selectLastRow()
	{
		int count = _listPathIds->count();
		if (count > 0)
		{
			_listPathIds->setCurrentRow(count - 1);
		}
	}

	QVector<int> mPostPathPanel::parseIds(const QString& input)
	{
		QVector<int> result;
		QString text = input.trimmed();

		if (text.contains(':'))
		{
			// 范围格式
			QStringList parts = text.split(':');
			int start = parts[0].toInt();
			int end = parts[1].toInt();
			int step = (parts.size() == 3) ? parts[2].toInt() : 1;

			for (int i = start; i <= end; i += step)
				result.append(i);
		}
		else if (text.contains(','))
		{
			// 逗号分隔
			for (const QString& part : text.split(','))
				result.append(part.trimmed().toInt());
		}
		else
		{
			// 单个数字
			result.append(text.toInt());
		}

		return result;
	}

	void mPostPathPanel::storagePathData()
	{
		//路径绘制
		int count = _listPathIds->count();

		QStringList pathList;
		QVector<int> pathIDs;
		for (int i = 0; i < count; ++i) 
		{
			QListWidgetItem* item = _listPathIds->item(i);
			if (item)
			{
				pathList.append(item->text());
				if (!item->text().isEmpty())
				{
					pathIDs.append(parseIds(item->text()));
				}
			}
		}

		bool isEnd = true;
		if (!_btnEnd->isChecked()) isEnd = false;
		//数据存储
		getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).addPathData(_curViewName, isEnd, pathList, pathIDs);

		//高亮
        highlightPath(pathIDs);

        updateItemStatus();
	}

    void mPostPathPanel::updateItemStatus()
    {
        BrowserTreeStatus statu;
        int phyID, caseID;
        getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getPathStatus(_curViewName, phyID, caseID, statu);

        //更新模型树状态
        mMechGlobalSignals::getInstance()->updatePostBrowserTreeStatus(PathChildItem, phyID, caseID, statu);
    }

    void mPostPathPanel::highlightPath(QVector<int> pathIDs, bool isIntersect)
    {
        // X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    void mPostPathPanel::clearhighlight()
    {
        if (!getCVM) return;
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        // S5 新门面：清空临时标注=G5 TempMark 整面替换为空（缺省空 nodes/lines，空集重置）
        mxr::TempMarkParams tempMark;
        postRender->addObject(tempMark);
        postRender->updateHighLightRender();

        auto fontRender = postRend->getFontRender();
        fontRender->clearCommonFont("PathID");

        postRend->updatePaint();
    }

	void mPostPathPanel::slot_addItem(QString str)
	{
		int currentRow = _listPathIds->currentRow();
		int count = _listPathIds->count();

		// 列表不为空但没有选中行（理论上不应该发生）
		if (currentRow < 0)
		{
			currentRow = count - 1; // 默认当作最后一行
		}

		if (_btnFront->isChecked())
		{
			// 添加于前：在当前行之前插入
			insertItemAt(currentRow, str);
			_listPathIds->setCurrentRow(currentRow); // 选中新插入的行
		}
		else // 添加于后
		{
			// 添加于后：在当前行之后插入
			insertItemAt(currentRow + 1, str);
			_listPathIds->setCurrentRow(currentRow + 1); // 选中新插入的行
		}
	}

	void mPostPathPanel::slot_removeItem()
	{
		int currentRow = _listPathIds->currentRow();
		if (currentRow >= 0)
		{
			delete _listPathIds->takeItem(currentRow);
			selectLastRow();
		}
		storagePathData();
	}

	void mPostPathPanel::slot_clearItems()
	{
		_listPathIds->clear();
		storagePathData();
	}

	void mPostPathPanel::slot_itemChanged(QListWidgetItem* item)
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		if (postRend == nullptr) return;

		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		// X1 件2：_postDB 恒空使 modeldata 领取恒不可达（旧链此处为空解引用 UB，
		// 1d-D 折回坍缩后本槽即不可用）——形式化为恒早退，死体随 db 类型退役清除
		return;
	}

    void mPostPathPanel::hideEvent(QHideEvent* event)
    {
        clearhighlight();
    }

}
