#include "mSectionQuery3DPage.h"
#include "../CurveCore/CurveDocument.h"
#include "../CurveCore/mCurveDocController.h"
#include "../CurveCore/mSectionQueryCore.h"
#include "../CurveView/mCurveViewportFactory.h"
#include "../CurveWidgets/mCurveEditorWidgets.h"   //mCurveCheckBox/createCurveDoubleSpin 行工厂

//QT
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QUndoStack>
#include <QVBoxLayout>
//STD
#include <algorithm>
#include <functional>

namespace PostCurve
{
	namespace
	{
		QVBoxLayout* pageLayout(QWidget* host)
		{
			QVBoxLayout* layout = new QVBoxLayout(host);
			return layout;
		}

		QLabel* titleLabel(const QString& text, QWidget* parent)
		{
			QLabel* label = new QLabel(text, parent);
			QFont f = label->font();
			f.setBold(true);
			label->setFont(f);
			return label;
		}

		//整行勾选框（勾选框在左、文字在右，§5.2 起勾选行统一形态）
		QCheckBox* createRowCheck(const QString& text, QWidget* parent)
		{
			mCurveCheckBox* check = new mCurveCheckBox(parent);
			check->setText(text);
			return check;
		}

		//按钮可收缩化（B02 根治，mDatum3DPage::makeShrinkable 同款：本页全部
		//为生效钮，构造期禁用、refreshEnablement 按可用网格曲线整组启停）
		QPushButton* shrinkableButton(const QString& text, QWidget* parent)
		{
			QPushButton* btn = new QPushButton(text, parent);
			btn->setEnabled(false);
			btn->setMinimumWidth(1);
			btn->setStyleSheet(QStringLiteral(
				"QPushButton { padding-left: 2px; padding-right: 2px; }"
				"QPushButton:disabled { background-color:#F5F7FA; color:#A8ABB2; border-color:#E4E7ED; }"));
			return btn;
		}

		//一行多按钮容器（mAnnotation3DPropPage::buttonRow 同款：等宽拉伸）
		QWidget* buttonRow(const QVector<QPushButton*>& btns, QWidget* parent)
		{
			QWidget* host = new QWidget(parent);
			QHBoxLayout* lay = new QHBoxLayout(host);
			lay->setContentsMargins(0, 0, 0, 0);
			lay->setSpacing(MxFunctions::UiMetrics::rowGap());
			for (QPushButton* btn : btns)
				lay->addWidget(btn, 1);
			return host;
		}

		//列表项文本省略显示（表达式超 maxChars 截断加省略号，需求口径"省略显示"）
		QString elideText(const QString& text, int maxChars)
		{
			return text.size() <= maxChars
				? text : text.left(maxChars) + QStringLiteral("…");
		}
	}

	mSectionQuery3DPage::mSectionQuery3DPage(QWidget* parent)
		: QWidget(parent)
	{
		buildUi();

		//上下文维护（全局监听三信号，mPointSeek3DPage/mCurveStyle3DPage 先例）：
		//本图表节点及其后代增删/属性变化即整体刷新（启停随可用网格曲线现集）。
		//删除通知到达时被删节点已不可查（chartNodeId 失效）：按潜在本图表事件
		//接受（refreshAll 幂等，多刷一次无副作用）。截面列表为页面自有视图态
		//不随文档刷新重建（解析失败项画布消线/创建跳过，项保留可再编辑）
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodePropertyChanged,
			this, [this](int nodeId, const QString&) { onDocNodeChanged(nodeId); });
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodeAdded,
			this, [this](int nodeId) { onDocNodeChanged(nodeId); });
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodeRemoved,
			this, [this](int nodeId) { onDocNodeChanged(nodeId); });
		//当前激活三维图切换（mDatum3DPage/mPointSeek3DPage 同款：工厂广播为主
		//路径）——截面列表随 chartId 分桶切换（工厂桶回放）+整体刷新
		connect(mCurveViewportFactory::getInstance(),
			&mCurveViewportFactory::sig_currentChartChanged,
			this, [this](int chartId) { setChart(chartId); });
		//截面拾取（R55）：模式开关回显（互斥被注释模式踢出时检出钮自动回弹）+
		//拾取命中回填点表格（工厂中继已带图表 id，页面按绑定图表过滤）
		connect(mCurveViewportFactory::getInstance(),
			&mCurveViewportFactory::sig_sectionPickModeChanged,
			this, [this](bool on) { onPickModeChanged(on); });
		connect(mCurveViewportFactory::getInstance(),
			&mCurveViewportFactory::sig_sectionPointPicked,
			this, &mSectionQuery3DPage::onSectionPointPicked);

		//构造初绑：以当前激活三维图为初始上下文（showEvent 挂载时再兜底一次）
		setChart(mCurveViewportFactory::getInstance()->currentChartId());
	}

	void mSectionQuery3DPage::buildUi()
	{
		QVBoxLayout* layout = pageLayout(this);
		layout->addWidget(titleLabel(QStringLiteral("数据查询"), this));

		//▾ 截面管理（显示截面全局开关+截面列表+四钮行；R31 行集骨架保留，全部
		//翻活——构造期禁用，绑定含可用网格曲线图后启停，refreshEnablement）
		_sectionFold = new mCurveFoldSection(QStringLiteral("截面管理"), this);
		//显示截面（全局开关，默认勾选）：画布绘制全部勾选截面的切割线/路径折线
		//总开关；切换经工厂广播给全部已物化三维视图（视图态，不写文档）
		_showCheck = createRowCheck(QStringLiteral("显示截面"), this);
		_showCheck->setChecked(true);
		_sectionFold->addRow(_showCheck);
		connect(_showCheck, &QCheckBox::toggled, this, [this](bool on)
		{
			if (_syncing)
				return;
			mCurveViewportFactory::getInstance()->setSectionsVisible(on);
		});
		//截面列表（生效）：条目=截面 mSectionEntry（文本按类型 entryText）；
		//条目勾选=激活态即时提交（画布切割线/路径折线与创建参与判据）；选中项
		//=截取定义节回显/回写目标；多选删除（ExtendedSelection 含 Ctrl/Shift 连选）
		_sectionList = new QListWidget(this);
		_sectionList->setMinimumHeight(100);
		_sectionList->setSelectionMode(QAbstractItemView::ExtendedSelection);
		_sectionFold->addRow(_sectionList);
		connect(_sectionList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item)
		{
			//条目文本不可编辑，itemChanged 仅勾选态变化可达；回填期间信号已
			//阻塞，_syncing 双保险
			if (!item || _syncing)
				return;
			const int row = _sectionList->row(item);
			if (row < 0 || row >= _sections.size())
				return;
			_sections[row].active = (item->checkState() == Qt::Checked);
			submitSections();
		});
		connect(_sectionList, &QListWidget::itemSelectionChanged,
			this, [this]() { onListSelectionChanged(); });
		//四钮行（R31 行集：[新增][删除][全选 / 清空][反选]等宽一行）
		_addBtn = shrinkableButton(QStringLiteral("新增"), this);
		_delBtn = shrinkableButton(QStringLiteral("删除"), this);
		_allBtn = shrinkableButton(QStringLiteral("全选 / 清空"), this);
		_invertBtn = shrinkableButton(QStringLiteral("反选"), this);
		_sectionFold->addRow(buttonRow({ _addBtn, _delBtn, _allBtn, _invertBtn }, this));
		connect(_addBtn, &QPushButton::clicked, this, [this]() { addSection(); });
		connect(_delBtn, &QPushButton::clicked, this, [this]() { deleteSections(); });
		connect(_allBtn, &QPushButton::clicked, this, [this]() { toggleAllNone(); });
		connect(_invertBtn, &QPushButton::clicked, this, [this]() { invertSelection(); });

		//▾ 截取定义（R55 三类型：行集随类型 combo 切换显隐——阶次[阶次+容差]/
		//方程[X=、Y=]/点列表[点表格+画布拾取+行管理钮]；类型是每截面项属性，
		//新增按当前类型入列、选中既有项回显其类型与参数重编辑随动；阶次行
		//QDoubleSpinBox（设计稿微调：X 值可非整数），容差同精度口径）
		_defFold = new mCurveFoldSection(QStringLiteral("截取定义"), this);
		_typeCombo = new QComboBox(this);
		_typeCombo->addItems({ QStringLiteral("阶次截取"),
			QStringLiteral("方程截取"), QStringLiteral("点列表截取") });
		_defFold->addRow(QStringLiteral("截取类型"), _typeCombo);
		connect(_typeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [this](int index) { onTypeChanged(index); });
		_orderSpin = createCurveDoubleSpin(4, 0.0, 999999.0, 1.0, this);
		_orderSpin->setValue(1.0);
		_defFold->addRow(QStringLiteral("阶次"), _orderSpin);
		connect(_orderSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
			this, [this](double) { applyOrderToSelected(); });
		_tolSpin = createCurveDoubleSpin(4, 0.0, 999999.0, 0.05, this);
		_tolSpin->setValue(0.15);
		_defFold->addRow(QStringLiteral("容差"), _tolSpin);
		connect(_tolSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
			this, [this](double) { applyOrderToSelected(); });
		//方程表达式行（求值校验在回写与新增时做——sampleEquationPath 失败
		//警告+控件回退；自由变量=参数 t 沿用引擎一元求值自由变量 x，见
		//mSectionQueryCore::sampleEquationPath 注释留痕）
		_eqXEdit = new QLineEdit(this);
		_eqXEdit->setPlaceholderText(QStringLiteral("X=t 表达式，如 x*100"));
		_defFold->addRow(QStringLiteral("X="), _eqXEdit);
		connect(_eqXEdit, &QLineEdit::editingFinished,
			this, [this]() { applyEquationToSelected(); });
		_eqYEdit = new QLineEdit(this);
		_eqYEdit->setPlaceholderText(QStringLiteral("Y=t 表达式，如 x*50"));
		_defFold->addRow(QStringLiteral("Y="), _eqYEdit);
		connect(_eqYEdit, &QLineEdit::editingFinished,
			this, [this]() { applyEquationToSelected(); });
		//点列表表格（三列 X/Y/Z 可编辑；行管理=加行/删选中行/清空/上移/下移）
		_pointTable = new QTableWidget(0, 3, this);
		_pointTable->setHorizontalHeaderLabels({ QStringLiteral("X"),
			QStringLiteral("Y"), QStringLiteral("Z") });
		_pointTable->horizontalHeader()->setSectionResizeMode(
			QHeaderView::Stretch);
		_pointTable->verticalHeader()->setVisible(false);
		_pointTable->setMinimumHeight(90);
		_pointTable->setSelectionBehavior(QAbstractItemView::SelectRows);
		_defFold->addRow(QStringLiteral("点列表"), _pointTable);
		connect(_pointTable, &QTableWidget::cellChanged,
			this, [this](int r, int c) { applyPointsToSelected(r, c); });
		//画布拾取检出钮（检出态=进入截面拾取模式，画布单击最近网格点追加入
		//表；模式为工厂全局态，与三维注释模式互斥在工厂收口）
		_pickBtn = shrinkableButton(QStringLiteral("画布拾取"), this);
		_pickBtn->setCheckable(true);
		_defFold->addRow(QStringLiteral("画布拾取"), _pickBtn);
		connect(_pickBtn, &QPushButton::toggled, this, [this](bool on) { onPickToggled(on); });
		_rowAddBtn = shrinkableButton(QStringLiteral("加行"), this);
		_rowDelBtn = shrinkableButton(QStringLiteral("删选中行"), this);
		_rowClearBtn = shrinkableButton(QStringLiteral("清空"), this);
		_rowUpBtn = shrinkableButton(QStringLiteral("上移"), this);
		_rowDownBtn = shrinkableButton(QStringLiteral("下移"), this);
		_tableBtnRow = buttonRow({ _rowAddBtn, _rowDelBtn, _rowClearBtn,
			_rowUpBtn, _rowDownBtn }, this);
		_defFold->addRow(_tableBtnRow);
		connect(_rowAddBtn, &QPushButton::clicked, this, [this]() { tableAddRow(); });
		connect(_rowDelBtn, &QPushButton::clicked, this, [this]() { tableDeleteRows(); });
		connect(_rowClearBtn, &QPushButton::clicked, this, [this]() { tableClearRows(); });
		connect(_rowUpBtn, &QPushButton::clicked, this, [this]() { tableMoveRow(-1); });
		connect(_rowDownBtn, &QPushButton::clicked, this, [this]() { tableMoveRow(1); });
		refreshDefinitionRows();

		//▾ 创建截面曲线（3 下拉+主钮；默认 横坐标=Y/纵坐标=Z 对齐 HG 教程
		//Create curve Y vs Z；创建窗口=[当前窗口|单图]——当前窗口=当前页一截面
		//一新开 2D 视口（R53 行为不变），单图=全部勾选截面切片曲线并入同一新
		//开 2D 视口（一次撤销整批，R55））
		_createFold = new mCurveFoldSection(QStringLiteral("创建截面曲线"), this);
		_xAxisCombo = new QComboBox(this);
		_xAxisCombo->addItems({ QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z") });
		_xAxisCombo->setCurrentIndex(1);   //默认 Y（切片横坐标）
		_createFold->addRow(QStringLiteral("曲线横坐标"), _xAxisCombo);
		_yAxisCombo = new QComboBox(this);
		_yAxisCombo->addItems({ QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z") });
		_yAxisCombo->setCurrentIndex(2);   //默认 Z（切片纵坐标）
		_createFold->addRow(QStringLiteral("曲线纵坐标"), _yAxisCombo);
		_windowCombo = new QComboBox(this);
		_windowCombo->addItems({ QStringLiteral("当前窗口"), QStringLiteral("单图") });
		_createFold->addRow(QStringLiteral("创建窗口"), _windowCombo);
		_createBtn = shrinkableButton(QStringLiteral("创建截面曲线"), this);
		_createFold->addRow(buttonRow({ _createBtn }, this));
		connect(_createBtn, &QPushButton::clicked, this, [this]() { createCurves(); });

		layout->addWidget(_sectionFold);
		layout->addWidget(_defFold);
		layout->addWidget(_createFold);
		layout->addStretch(1);
	}

	void mSectionQuery3DPage::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		//挂载=show：以当前激活三维图兜底刷新一次（宏内挂载等广播错窗口径，
		//mDatum3DPage 同款；sig_currentChartChanged 跟随为主路径）
		setChart(mCurveViewportFactory::getInstance()->currentChartId());
	}

	void mSectionQuery3DPage::setChart(int chartId)
	{
		if (_chartId == chartId)
			return;   //同值守卫（showEvent 与广播双路径去重）
		_chartId = chartId;
		//截面列表随 chartId 分桶切换：工厂桶回放（页面为唯一编辑者，桶即该图
		//最新截面态；无桶=空列表）；换图后定义控件复位草稿态（选中行随新列表
		//rebuildList 回显自然落位）
		_sections = mCurveViewportFactory::getInstance()->sections(chartId);
		rebuildList();
		refreshAll();
	}

	void mSectionQuery3DPage::onDocNodeChanged(int nodeId)
	{
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		if (_chartId > 0 && !doc->node(_chartId))
		{
			_chartId = -1;   //绑定图表已被删除：清空上下文（列表保留待工厂清桶
			                 //信号——桶随 AboutToBeRemoved 已清，再绑回即空；
			                 //refreshAll 整组禁用）
			refreshAll();
			return;
		}
		if (_chartId <= 0)
			return;
		//本图表节点或其后代变化即刷新启停（属性变化含 "data" 数据直写——截面
		//重解析在画布逐帧/创建时现做，此处只刷新可用网格曲线集与启停）；删除
		//通知节点已摘除不可查，按潜在本图表事件接受（refreshAll 幂等）
		if (nodeId == _chartId || doc->chartNodeId(nodeId) == _chartId
			|| doc->chartNodeId(nodeId) <= 0)
			refreshAll();
	}

	void mSectionQuery3DPage::refreshAll()
	{
		_syncing = true;
		refreshEnablement();
		//显示截面开关回显工厂现值（回显阻塞信号——用户切换已即时下发，刷新
		//仅为跨页回挂对齐；R30 教训：回显触发提交=毒化状态）
		{
			const QSignalBlocker blocker(_showCheck);
			_showCheck->setChecked(mCurveViewportFactory::getInstance()->sectionsVisible());
		}
		//画布拾取检出钮回显工厂模式现值（互斥被注释模式踢出时同步回弹）
		{
			const QSignalBlocker blocker(_pickBtn);
			_pickBtn->setChecked(mCurveViewportFactory::getInstance()->sectionPickMode());
		}
		_syncing = false;
	}

	void mSectionQuery3DPage::refreshEnablement()
	{
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		//当前图可用网格曲线收集（树序；mSectionQueryCore::isUsableGrid 单一
		//判据：plot3dType 0/2/3 且 rows>0/cols>0 且 rows*cols==点数——曲线类型
		//1 与条带退化 rows=0 跳过，需求口径）
		_gridCurveIds.clear();
		if (_chartId > 0)
		{
			for (int childId : doc->childNodeIds(_chartId))
			{
				const CurveNode* c = doc->node(childId);
				if (!c || c->type != CurveNodeType::Curve)
					continue;
				if (mSectionQueryCore::isUsableGrid(c->series.plot3dType,
					c->series.plot3dRows, c->series.plot3dCols,
					c->series.xData, c->series.yData, c->series.zData))
					_gridCurveIds.append(childId);
			}
		}
		//三节整体启停（无可用网格曲线=整组禁用——数值页未选中全禁用先例；
		//类型/窗口两 combo 与新增定义行同组启停，不单列恒可用）
		const bool hasGrid = !_gridCurveIds.isEmpty();
		_sectionList->setEnabled(hasGrid);
		_addBtn->setEnabled(hasGrid);
		_delBtn->setEnabled(hasGrid);
		_allBtn->setEnabled(hasGrid);
		_invertBtn->setEnabled(hasGrid);
		_defFold->setRowEnabled(_typeCombo, hasGrid);
		_defFold->setRowEnabled(_orderSpin, hasGrid);
		_defFold->setRowEnabled(_tolSpin, hasGrid);
		_defFold->setRowEnabled(_eqXEdit, hasGrid);
		_defFold->setRowEnabled(_eqYEdit, hasGrid);
		_defFold->setRowEnabled(_pointTable, hasGrid);
		_defFold->setRowEnabled(_pickBtn, hasGrid);
		//行管理五钮逐一直接启停（shrinkableButton 构造期显式 setEnabled(false)
		//——父容器 _tableBtnRow 重启用不翻子控件自身禁用旗标，B02 同款教训；
		//检出钮经 setRowEnabled 直设自身旗标不在此列）
		_rowAddBtn->setEnabled(hasGrid);
		_rowDelBtn->setEnabled(hasGrid);
		_rowClearBtn->setEnabled(hasGrid);
		_rowUpBtn->setEnabled(hasGrid);
		_rowDownBtn->setEnabled(hasGrid);
		_createFold->setRowEnabled(_xAxisCombo, hasGrid);
		_createFold->setRowEnabled(_yAxisCombo, hasGrid);
		_createFold->setRowEnabled(_windowCombo, hasGrid);
		_createBtn->setEnabled(hasGrid);
	}

	QString mSectionQuery3DPage::entryText(const mSectionEntry& s) const
	{
		//列表项文本按条目类型生成（需求口径：阶次=X=<v> ±<tol> 'f',4 与视口
		//名显示口径一致/方程=省略显示/点列表=点数）
		switch (s.type)
		{
		case mSectionEntry::kEquation:
			return QStringLiteral("方程: X=%1,Y=%2")
				.arg(elideText(s.eqX.trimmed(), 12), elideText(s.eqY.trimmed(), 12));
		case mSectionEntry::kPointList:
			return QStringLiteral("点列表(%1 点)").arg(s.points.size());
		default:
			return QStringLiteral("X=%1 ±%2")
				.arg(s.value, 0, 'f', 4)
				.arg(s.tolerance, 0, 'f', 4);
		}
	}

	void mSectionQuery3DPage::rebuildList()
	{
		//列表按 _sections 镜像重建（回填全程阻塞信号：itemChanged 勾选提交/
		//itemSelectionChanged 回显/条目重建不得互喂；保持当前选中行按行号
		//钳位恢复——条目为值表无 id 键，行号即稳定键）
		const int keepRow = _sectionList->currentRow();
		{
			const QSignalBlocker blocker(_sectionList);
			_sectionList->clear();
			for (const mSectionEntry& s : _sections)
			{
				QListWidgetItem* item = new QListWidgetItem(entryText(s), _sectionList);
				item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
				item->setCheckState(s.active ? Qt::Checked : Qt::Unchecked);
			}
			const int restore = qBound(0, keepRow, _sections.size() - 1);
			if (!_sections.isEmpty())
				_sectionList->setCurrentRow(restore);
		}
	}

	void mSectionQuery3DPage::submitSections()
	{
		//页面为状态唯一编辑者的统一出口：列表现值镜像→工厂分桶下发（广播+
		//持久分桶；视图态不进命令栈不写文档）
		mCurveViewportFactory::getInstance()->setSections(_chartId, _sections);
	}

	void mSectionQuery3DPage::refreshDefinitionRows()
	{
		//定义节行显隐按当前类型 combo 切换（FoldSection::setRowVisible 行级
		//摘除插回——隐藏行不摊行距；构造期调用=初始只显阶次行集）
		const int type = qBound(0, _typeCombo->currentIndex(), 2);
		_defFold->setRowVisible(_orderSpin, type == mSectionEntry::kOrder);
		_defFold->setRowVisible(_tolSpin, type == mSectionEntry::kOrder);
		_defFold->setRowVisible(_eqXEdit, type == mSectionEntry::kEquation);
		_defFold->setRowVisible(_eqYEdit, type == mSectionEntry::kEquation);
		_defFold->setRowVisible(_pointTable, type == mSectionEntry::kPointList);
		_defFold->setRowVisible(_pickBtn, type == mSectionEntry::kPointList);
		_defFold->setRowVisible(_tableBtnRow, type == mSectionEntry::kPointList);
	}

	void mSectionQuery3DPage::onTypeChanged(int index)
	{
		if (_syncing || _chartId <= 0)
			return;
		refreshDefinitionRows();
		//选中既有项=就地换型（各类型字段集并存不丢已录参数——解析按 type
		//分流，换型后未录参数的类型解析失败自然消线/跳过，切回即恢复）
		const int row = _sectionList->currentRow();
		if (row < 0 || row >= _sections.size())
			return;
		_sections[row].type = qBound(0, index, 2);
		rebuildList();
		submitSections();
	}

	void mSectionQuery3DPage::onListSelectionChanged()
	{
		if (_syncing || _chartId <= 0)
			return;
		const int row = _sectionList->currentRow();
		if (row < 0 || row >= _sections.size())
			return;   //无选中（含列表清空）：保持控件态=新增草稿
		loadDefinitionFromEntry(_sections.at(row));
	}

	void mSectionQuery3DPage::loadDefinitionFromEntry(const mSectionEntry& s)
	{
		//选中项参数全量回显（全程阻塞信号：combo/spin 的程序化设值不触发
		//onTypeChanged/applyOrderToSelected 回写；QLineEdit 编辑完成仅用户
		//交互可达，程序化 setText 不触发 editingFinished，双重保险仍钳 _syncing）
		_syncing = true;
		{
			const QSignalBlocker blocker(_typeCombo);
			_typeCombo->setCurrentIndex(qBound(0, s.type, 2));
		}
		refreshDefinitionRows();
		{
			const QSignalBlocker b1(_orderSpin);
			const QSignalBlocker b2(_tolSpin);
			_orderSpin->setValue(s.value);
			_tolSpin->setValue(s.tolerance);
		}
		_eqXEdit->setText(s.eqX);
		_eqYEdit->setText(s.eqY);
		fillTableFromPoints(s.points);
		_syncing = false;
	}

	void mSectionQuery3DPage::applyOrderToSelected()
	{
		if (_syncing || _chartId <= 0)
			return;
		//草稿态（无选中）：值留在控件，新增时取用
		const int row = _sectionList->currentRow();
		if (row < 0 || row >= _sections.size()
			|| _sections.at(row).type != mSectionEntry::kOrder)
			return;
		//选中阶次项即时回写（画布切割线/列表文本随动；一次 spin 微调=多次
		//提交，工厂/视图同值守卫吸收无谓重摆）
		_sections[row].value = _orderSpin->value();
		_sections[row].tolerance = _tolSpin->value();
		rebuildList();
		submitSections();
	}

	void mSectionQuery3DPage::applyEquationToSelected()
	{
		if (_syncing || _chartId <= 0)
			return;
		const int row = _sectionList->currentRow();
		if (row < 0 || row >= _sections.size()
			|| _sections.at(row).type != mSectionEntry::kEquation)
			return;   //草稿态/非方程项：表达式留在控件
		const mSectionEntry& s = _sections.at(row);
		//求值校验（201 点取样试算，与新增同口径）：非法表达式警告不入条目，
		//控件回退条目现值（折线/切片不随动=保持旧表达式）
		QVector<double> px, py;
		QString err;
		if (!mSectionQueryCore::sampleEquationPath(_eqXEdit->text(),
			_eqYEdit->text(), px, py, err))
		{
			QMessageBox::warning(this, QStringLiteral("数据查询"),
				QStringLiteral("表达式求值失败：%1").arg(err));
			_syncing = true;
			_eqXEdit->setText(s.eqX);
			_eqYEdit->setText(s.eqY);
			_syncing = false;
			return;
		}
		_sections[row].eqX = _eqXEdit->text();
		_sections[row].eqY = _eqYEdit->text();
		rebuildList();
		submitSections();
	}

	void mSectionQuery3DPage::fillTableFromPoints(
		const QVector<mSectionEntry::PathPoint>& pts)
	{
		//点表格按点集重建（回填阻塞信号：cellChanged 回写不互喂；行可编辑）。
		//显示 'f',4 对齐 R47 坐标表/R53 列表口径——量化仅作用于显示，容器存
		//精确值；_draftPoints 同步为显示内容的精确镜像（条目回显与草稿两态
		//统一，新增/手输单格回写共用）
		const QSignalBlocker blocker(_pointTable);
		_pointTable->setRowCount(pts.size());
		for (int r = 0; r < pts.size(); ++r)
		{
			const mSectionEntry::PathPoint& p = pts.at(r);
			const double vals[3] = { p.px, p.py, p.pz };
			for (int c = 0; c < 3; ++c)
			{
				QTableWidgetItem* it = new QTableWidgetItem(
					QString::number(vals[c], 'f', 4));
				_pointTable->setItem(r, c, it);
			}
		}
		_draftPoints = pts;
	}

	void mSectionQuery3DPage::applyPointsToSelected(int changedRow, int changedCol)
	{
		if (_syncing || _chartId <= 0)
			return;
		//cellChanged 单格回写（仅用户手输可达——程序化路径全部阻塞信号直存
		//精确值不经本函数）：手输变更格经文本解析（量化只作用于手输值），未动
		//格保持容器现值不往返。空/非法格取 0.0（用户边录边解析的容错口径）
		QTableWidgetItem* it = _pointTable->item(changedRow, changedCol);
		const double v = it ? it->text().toDouble() : 0.0;
		//精确镜像 _draftPoints 单格直改（越界防御：仅末尾越一行=补行可追加，
		//跳行越界忽略不崩）
		if (changedRow < 0 || changedRow > _draftPoints.size() || changedCol < 0
			|| changedCol >= 3)
			return;
		if (changedRow == _draftPoints.size())
		{
			mSectionEntry::PathPoint p;
			if (changedCol == 0) p.px = v;
			else if (changedCol == 1) p.py = v;
			else p.pz = v;
			_draftPoints.append(p);
		}
		else
		{
			double* comp = (changedCol == 0) ? &_draftPoints[changedRow].px
				: (changedCol == 1) ? &_draftPoints[changedRow].py
				: &_draftPoints[changedRow].pz;
			*comp = v;
		}
		//选中点列表项=并行直改条目对应分量（其余分量保持条目精确值）并随动
		//下发（列表点数文本/画布折线随动）
		const int row = _sectionList->currentRow();
		if (row < 0 || row >= _sections.size()
			|| _sections.at(row).type != mSectionEntry::kPointList)
			return;   //草稿态/非点列表项：值留在精确镜像，新增时取用
		if (changedRow == _sections[row].points.size())
		{
			mSectionEntry::PathPoint p;
			if (changedCol == 0) p.px = v;
			else if (changedCol == 1) p.py = v;
			else p.pz = v;
			_sections[row].points.append(p);
		}
		else if (changedRow < _sections[row].points.size())
		{
			double* comp = (changedCol == 0) ? &_sections[row].points[changedRow].px
				: (changedCol == 1) ? &_sections[row].points[changedRow].py
				: &_sections[row].points[changedRow].pz;
			*comp = v;
		}
		rebuildList();
		submitSections();
	}

	void mSectionQuery3DPage::appendPointTableRow(double px, double py, double pz)
	{
		//点表格追一行显示（程序化路径专用：阻塞信号防 cellChanged 回环——
		//容器由调用方直存精确值，本函数只管 'f',4 显示）
		const QSignalBlocker blocker(_pointTable);
		const int r = _pointTable->rowCount();
		const double vals[3] = { px, py, pz };
		_pointTable->insertRow(r);
		for (int c = 0; c < 3; ++c)
			_pointTable->setItem(r, c, new QTableWidgetItem(
				QString::number(vals[c], 'f', 4)));
		_pointTable->setCurrentCell(r, 0);
	}

	void mSectionQuery3DPage::tableAddRow()
	{
		if (_chartId <= 0)
			return;
		//补零行（用户边拾取边手补的快捷口径）：容器直存精确零点（条目选中态
		//并行直改+下发；草稿态入精确镜像），显示走程序化追加（阻塞信号）
		const int row = _sectionList->currentRow();
		const bool entryMode = row >= 0 && row < _sections.size()
			&& _sections.at(row).type == mSectionEntry::kPointList;
		if (entryMode)
		{
			_sections[row].points.append(mSectionEntry::PathPoint());
			fillTableFromPoints(_sections[row].points);
			rebuildList();
			submitSections();
		}
		else
		{
			_draftPoints.append(mSectionEntry::PathPoint());
			appendPointTableRow(0.0, 0.0, 0.0);
		}
	}

	void mSectionQuery3DPage::tableDeleteRows()
	{
		if (_chartId <= 0)
			return;
		//删全部选中行（多选支持；降序摘除防行号漂移）：容器直删（精确值不
		//经文本往返），条目选中态重建显示并下发，草稿态同步摘精确镜像
		QList<int> rows;
		for (QTableWidgetItem* it : _pointTable->selectedItems())
		{
			const int r = it->row();
			if (r >= 0 && !rows.contains(r))
				rows.append(r);
		}
		if (rows.isEmpty())
			return;
		std::sort(rows.begin(), rows.end(), std::greater<int>());
		const int row = _sectionList->currentRow();
		const bool entryMode = row >= 0 && row < _sections.size()
			&& _sections.at(row).type == mSectionEntry::kPointList;
		if (entryMode)
		{
			for (int r : rows)
				_sections[row].points.removeAt(r);
			fillTableFromPoints(_sections[row].points);
			rebuildList();
			submitSections();
		}
		else
		{
			const QSignalBlocker blocker(_pointTable);
			for (int r : rows)
			{
				_pointTable->removeRow(r);
				_draftPoints.removeAt(r);
			}
		}
	}

	void mSectionQuery3DPage::tableClearRows()
	{
		if (_chartId <= 0)
			return;
		//清空：容器直清（精确），条目选中态重建显示并下发，草稿态同步镜像
		const int row = _sectionList->currentRow();
		const bool entryMode = row >= 0 && row < _sections.size()
			&& _sections.at(row).type == mSectionEntry::kPointList;
		if (entryMode)
		{
			_sections[row].points.clear();
			fillTableFromPoints(_sections[row].points);
			rebuildList();
			submitSections();
		}
		else
		{
			const QSignalBlocker blocker(_pointTable);
			_pointTable->setRowCount(0);
			_draftPoints.clear();
		}
	}

	void mSectionQuery3DPage::tableMoveRow(int delta)
	{
		if (_chartId <= 0 || (delta != -1 && delta != 1))
			return;
		//当前行上移/下移一位：容器直换序（精确值不经文本往返），条目选中态
		//重建显示并下发；草稿态=表格行原位搬运（takeItem 指针搬运+阻塞信号，
		//免文本往返）+镜像同步换序
		const int r = _pointTable->currentRow();
		const int target = r + delta;
		if (r < 0 || target < 0 || target >= _pointTable->rowCount())
			return;
		const int row = _sectionList->currentRow();
		const bool entryMode = row >= 0 && row < _sections.size()
			&& _sections.at(row).type == mSectionEntry::kPointList;
		if (entryMode)
		{
			std::swap(_sections[row].points[r], _sections[row].points[target]);
			fillTableFromPoints(_sections[row].points);
			rebuildList();
			submitSections();
			_pointTable->selectRow(target);
		}
		else
		{
			const QSignalBlocker blocker(_pointTable);
			//原位搬运：先摘源行单元格→插入目标行→回挂→删源行（target<r 时
			//插入使源行下标 +1）
			QTableWidgetItem* cells[3];
			for (int c = 0; c < 3; ++c)
				cells[c] = _pointTable->takeItem(r, c);
			_pointTable->insertRow(target);
			for (int c = 0; c < 3; ++c)
				_pointTable->setItem(target, c, cells[c]);
			_pointTable->removeRow(target < r ? r + 1 : r);
			std::swap(_draftPoints[r], _draftPoints[target]);
			_pointTable->selectRow(target);
		}
	}

	void mSectionQuery3DPage::onPickToggled(bool on)
	{
		if (_syncing || _chartId <= 0)
			return;
		//检出态=进入工厂全局截面拾取模式（广播给全部已物化三维图视图；与
		//三维注释模式互斥在工厂收口——被踢出时回显信号回弹本钮）
		mCurveViewportFactory::getInstance()->setSectionPickMode(on);
	}

	void mSectionQuery3DPage::onPickModeChanged(bool on)
	{
		//工厂模式回显（回显阻塞信号：互斥踢出/跨页回挂对齐，不得反写工厂）
		const QSignalBlocker blocker(_pickBtn);
		_pickBtn->setChecked(on);
	}

	void mSectionQuery3DPage::onSectionPointPicked(int chartId, double px,
		double py, double pz)
	{
		//拾取命中回填：仅本页绑定图表（工厂中继全局广播，页面过滤）。精度
		//口径（R55 返工）：拾取值**直存精确 double 进容器**（条目选中态=直改
		//条目+随动下发；草稿态=入精确镜像），不经"表格文本→toDouble"往返
		//量化；表格仅 'f',4 显示（程序化追加，阻塞信号防回环）
		if (chartId != _chartId || _chartId <= 0 || _syncing)
			return;
		const mSectionEntry::PathPoint picked{ px, py, pz };
		const int row = _sectionList->currentRow();
		const bool entryMode = row >= 0 && row < _sections.size()
			&& _sections.at(row).type == mSectionEntry::kPointList;
		if (entryMode)
		{
			_sections[row].points.append(picked);
			fillTableFromPoints(_sections[row].points);
			rebuildList();
			submitSections();
		}
		else
		{
			_draftPoints.append(picked);
			appendPointTableRow(px, py, pz);
		}
	}

	void mSectionQuery3DPage::addSection()
	{
		if (_syncing || _chartId <= 0)
			return;
		const int type = qBound(0, _typeCombo->currentIndex(), 2);
		mSectionEntry entry;
		entry.type = type;
		entry.active = true;   //新增默认勾选激活
		QString warnText;
		if (type == mSectionEntry::kEquation)
		{
			//方程截取：先求值校验（201 点取样），非法表达式警告不入列
			entry.eqX = _eqXEdit->text();
			entry.eqY = _eqYEdit->text();
			QVector<double> px, py;
			QString err;
			if (!mSectionQueryCore::sampleEquationPath(entry.eqX, entry.eqY,
				px, py, err))
			{
				QMessageBox::warning(this, QStringLiteral("数据查询"),
					QStringLiteral("表达式求值失败：%1").arg(err));
				return;
			}
		}
		else if (type == mSectionEntry::kPointList)
		{
			//点列表截取：表格内容精确镜像入条目（直存精确 double，不经文本
			//往返），<2 点警告不入列
			entry.points = _draftPoints;
			if (entry.points.size() < 2)
			{
				QMessageBox::warning(this, QStringLiteral("数据查询"),
					QStringLiteral("点列表至少需要 2 个点，未新增截面。"));
				return;
			}
		}
		else
		{
			entry.value = _orderSpin->value();
			entry.tolerance = _tolSpin->value();
		}
		//逐可用网格曲线解析（mSectionQueryCore::assembleEntrySlice 统一入口，
		//HG Add 语义：截面定义先于落点曲线存在——同一条截面可作用于图内多条
		//网格曲线），任一曲线解析成功即入列
		bool anyResolved = false;
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		for (int curveId : _gridCurveIds)
		{
			const CurveNode* c = doc->node(curveId);
			if (!c || c->type != CurveNodeType::Curve)
				continue;
			QVector<double> slX, slY, slZ;
			if (mSectionQueryCore::assembleEntrySlice(entry,
				c->series.plot3dRows, c->series.plot3dCols,
				c->series.xData, c->series.yData, c->series.zData,
				slX, slY, slZ))
			{
				anyResolved = true;
				break;
			}
		}
		if (!anyResolved)
		{
			//全失败→警告框不入列（按类型+真实原因给口径化文案——点列表与核心
			//assemblePointListSlice 同口径做相邻重复点合并，去重后 <2=「点数
			//不足」而非「路径不交叠」，文案区分不误导）
			if (type == mSectionEntry::kEquation)
				warnText = QStringLiteral("方程路径与可用网格曲线无有效交叠（有限取样不足 2 点），未新增截面。");
			else if (type == mSectionEntry::kPointList)
			{
				int distinct = 0;
				for (int i = 0; i < entry.points.size(); ++i)
				{
					if (i > 0 && entry.points.at(i).px == entry.points.at(i - 1).px
						&& entry.points.at(i).py == entry.points.at(i - 1).py)
						continue;   //与前一点 X/Y 全等=重复点合并（核心同口径）
					++distinct;
				}
				warnText = distinct < 2
					? QStringLiteral("点列表至少需要 2 个不同点，未新增截面。")
					: QStringLiteral("点列表路径与可用网格曲线无有效交叠（有限取样不足 2 点），未新增截面。");
			}
			else
				warnText = QStringLiteral("截取值 X=%1 ±%2 容差范围内无匹配网格列，未新增截面。")
					.arg(entry.value, 0, 'f', 4).arg(entry.tolerance, 0, 'f', 4);
			QMessageBox::warning(this, QStringLiteral("数据查询"), warnText);
			return;
		}
		_sections.append(entry);
		rebuildList();
		submitSections();
		//插后选中（用户可见性：刚加的项高亮可删；选中触发定义节回显）
		if (!_sections.isEmpty())
			_sectionList->setCurrentRow(_sections.size() - 1);
	}

	void mSectionQuery3DPage::deleteSections()
	{
		if (_syncing || _chartId <= 0)
			return;
		//删全部选中行（多选支持；降序摘除防行号漂移）
		QList<int> rows;
		for (QListWidgetItem* item : _sectionList->selectedItems())
		{
			const int row = _sectionList->row(item);
			if (row >= 0 && row < _sections.size())
				rows.append(row);
		}
		if (rows.isEmpty())
			return;
		std::sort(rows.begin(), rows.end(), std::greater<int>());
		for (int row : rows)
			_sections.removeAt(row);
		rebuildList();
		submitSections();
	}

	void mSectionQuery3DPage::toggleAllNone()
	{
		if (_syncing || _chartId <= 0 || _sections.isEmpty())
			return;
		//按当前勾选态二值切换：全勾→清空（全部取消）；部分/全不勾→全选
		//（需求口径：全选↔清空，部分选中→全选）
		const bool allChecked = std::all_of(_sections.cbegin(), _sections.cend(),
			[](const mSectionEntry& s) { return s.active; });
		for (mSectionEntry& s : _sections)
			s.active = !allChecked;
		rebuildList();
		submitSections();
	}

	void mSectionQuery3DPage::invertSelection()
	{
		if (_syncing || _chartId <= 0 || _sections.isEmpty())
			return;
		//反选=勾选态逐项取反
		for (mSectionEntry& s : _sections)
			s.active = !s.active;
		rebuildList();
		submitSections();
	}

	void mSectionQuery3DPage::createCurves()
	{
		if (_syncing || _chartId <= 0)
			return;
		mCurveDocController* controller = mCurveDocController::getInstance();
		CurveDocument* doc = controller->document();
		//落点页=当前图父节点（"当前窗口"=当前页新开 2D 视口，20261118 拍板；
		//"单图"=同页一个合并视口，R55）
		const int pageId = doc->parentNodeId(_chartId);
		if (!doc->node(pageId) || doc->nodeType(pageId) != CurveNodeType::Page)
			return;
		//横/纵坐标轴选择（0=X/1=Y/2=Z；默认 Y/Z 对齐 HG Create curve Y vs Z；
		//路径类切片三分量=（路径 px,路径 py,取样 Z），取轴映射同构）
		const int xAxis = qBound(0, _xAxisCombo->currentIndex(), 2);
		const int yAxis = qBound(0, _yAxisCombo->currentIndex(), 2);
		const int windowMode = qBound(0, _windowCombo->currentIndex(), 1);
		//逐勾选截面预解析（不写文档）：每条勾选截面收集全部可用网格曲线的
		//可解析切片（assembleEntrySlice 统一入口——阶次/方程/点列表同构）；
		//无任何可解析切片的截面整条跳过（项保留列表可再编辑）
		struct PendingCurve
		{
			int sourceCurveId = -1;        //源网格曲线节点 id（切片曲线同名，R23 重名允许）
			QVector<double> axis[3];       //切片三数组（0=X/1=Y/2=Z，按所选横/纵轴取用）
		};
		struct PendingSection
		{
			mSectionEntry entry;
			QVector<PendingCurve> curves;
		};
		QVector<PendingSection> pending;
		for (const mSectionEntry& s : _sections)
		{
			if (!s.active)
				continue;   //仅勾选截面参与创建（HG 勾选=激活口径）
			PendingSection ps;
			ps.entry = s;
			for (int curveId : _gridCurveIds)
			{
				const CurveNode* c = doc->node(curveId);
				if (!c || c->type != CurveNodeType::Curve)
					continue;
				PendingCurve pc;
				pc.sourceCurveId = curveId;
				//切片三数组按解析序装配（mSectionQueryCore 统一入口单一实现；
				//保留全部样本=非有限点断口，2D 渲染既有 NaN 断口口径）
				if (!mSectionQueryCore::assembleEntrySlice(s,
					c->series.plot3dRows, c->series.plot3dCols,
					c->series.xData, c->series.yData, c->series.zData,
					pc.axis[0], pc.axis[1], pc.axis[2]))
					continue;   //该曲线解析失败（容差外无列/求值失败/路径不交叠）：
					            //跳过（不崩不入）
				ps.curves.append(pc);
			}
			if (!ps.curves.isEmpty())
				pending.append(ps);
		}
		if (pending.isEmpty())
		{
			//全不可解析→警告框零副作用（不建任何图表/曲线）
			QMessageBox::warning(this, QStringLiteral("创建截面曲线"),
				QStringLiteral("勾选截面均无法在网格上解析出有效切片，未创建任何曲线。"));
			return;
		}
		//宏「创建截面曲线」包整批：addChart/addCurve 各自入栈，一次 Ctrl+Z
		//整体撤销；切片数据 setSeriesData 直写不进命令栈——随节点存亡（撤销
		//删节点数据随亡，无需快照，与 pch 导入同口径）；截面视图态不受撤销
		//影响（工厂分桶/画布覆盖层均不消费命令栈）
		controller->undoStack()->beginMacro(QStringLiteral("创建截面曲线"));
		if (windowMode == 1)
		{
			//单图（R55）：一次 addChart+全部勾选截面切片曲线逐条并入同一新开
			//2D 视口（对齐 HG Layout=One plot；曲线名=源名，同图重名允许 R23
			//口径——引擎渲染键由视图层映射）
			const int newChartId = controller->addChart(pageId);
			if (newChartId > 0)
			{
				controller->setNodeProperty(newChartId, CurveProp::kName,
					QStringLiteral("截面曲线"));
				for (const PendingSection& ps : pending)
				{
					for (const PendingCurve& pc : ps.curves)
					{
						const CurveNode* src = doc->node(pc.sourceCurveId);
						if (!src)
							continue;   //源曲线异常防御（宏内不崩溃）
						const int curveId = controller->addCurve(newChartId, src->name);
						if (curveId <= 0)
							continue;
						controller->setSeriesData(curveId,
							pc.axis[xAxis], pc.axis[yAxis]);
					}
				}
			}
		}
		else
		{
			//当前窗口（R53 行为不变）：一截面一视口，视口名按截面类型生成
			for (const PendingSection& ps : pending)
			{
				QString chartName;
				switch (ps.entry.type)
				{
				case mSectionEntry::kEquation:
					chartName = QStringLiteral("方程截面");
					break;
				case mSectionEntry::kPointList:
					chartName = QStringLiteral("点列表截面");
					break;
				default:
					chartName = QStringLiteral("截面 X=%1")
						.arg(ps.entry.value, 0, 'f', 4);
					break;
				}
				//addChart→sig_nodeAdded 自动开视口卡片（kName 命令入栈，工厂
				//kName 分支联动卡片重标题）
				const int newChartId = controller->addChart(pageId);
				if (newChartId <= 0)
					continue;   //创建失败防御（页面节点异常）：跳过本截面不中断整批
				controller->setNodeProperty(newChartId, CurveProp::kName, chartName);
				for (const PendingCurve& pc : ps.curves)
				{
					const CurveNode* src = doc->node(pc.sourceCurveId);
					if (!src)
						continue;   //源曲线异常防御（宏内不崩溃）
					//切片曲线名=源曲线名（R23 重名允许）；数据按所选横/纵坐标轴从
					//切片三数组取轴（setSeriesData 单一入口直写）
					const int curveId = controller->addCurve(newChartId, src->name);
					if (curveId <= 0)
						continue;
					controller->setSeriesData(curveId, pc.axis[xAxis], pc.axis[yAxis]);
				}
			}
		}
		controller->undoStack()->endMacro();
	}
}
