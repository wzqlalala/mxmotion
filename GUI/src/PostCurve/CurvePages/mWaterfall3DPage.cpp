#include "mWaterfall3DPage.h"
#include "../CurveCore/CurveDocument.h"
#include "../CurveCore/mCurveDocController.h"
#include "../CurveView/mCurveViewportFactory.h"
#include "../CurveWidgets/mCurveEditorWidgets.h"   //mCurveCheckBox/createCurveDoubleSpin/createCurveSpinBox 行工厂

//QT
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QUndoStack>
#include <QVBoxLayout>

namespace PostCurve
{
	namespace
	{
		//直写更新快照栈深度上限（防大体量数据多级快照内存失控，
		//mEditCurveDlg::kMaxUndoDepth 同款纪律）
		constexpr int kMaxSnapshotDepth = 10;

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

		//整行勾选框（mCurveCheckBox：自身样式表兜底 :disabled 文字置灰）
		QCheckBox* createRowCheck(const QString& text, QWidget* parent)
		{
			mCurveCheckBox* check = new mCurveCheckBox(parent);
			check->setText(text);
			return check;
		}

		//置灰占位勾选框（等值着色等需求范围外控件：构造即禁用固定态，不连
		//提交——R31 占位纪律对本类控件延续）
		QCheckBox* frozenRowCheck(const QString& text, bool checked, QWidget* parent)
		{
			QCheckBox* check = createRowCheck(text, parent);
			check->setChecked(checked);
			check->setEnabled(false);
			return check;
		}

		//生效按钮可收缩化（B02 根治，mSectionQuery3DPage::shrinkableButton 同款：
		//显式 minimumWidth(1) 覆盖全局 QSS width:80px 度量才允许窄面板压缩；
		//构造期禁用，refreshEnablement 按上下文启停）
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

		//一行双控件容器（mAnnotation3DPropPage::pairRow 同款——边距归零不改
		//FoldSection 行高，行走 addRow(容器) 单参重载）
		QWidget* pairRow(QWidget* first, QWidget* second, QWidget* parent)
		{
			QWidget* host = new QWidget(parent);
			QHBoxLayout* lay = new QHBoxLayout(host);
			lay->setContentsMargins(0, 0, 0, 0);
			lay->setSpacing(MxFunctions::UiMetrics::rowGap());
			lay->addWidget(first);
			lay->addWidget(second, 1);
			return host;
		}

		//下拉指定项置灰占位（阶次重采样/变步长 DFT/DB4 等"需求拍板不翻活但
		//设计稿有项"的档位：可选列表可见、不可选中，观感置灰）
		void disableComboItem(QComboBox* combo, int index)
		{
			QStandardItemModel* model = qobject_cast<QStandardItemModel*>(combo->model());
			if (!model)
				return;
			QStandardItem* item = model->item(index);
			if (!item)
				return;
			item->setEnabled(false);
			item->setForeground(QColor(166, 169, 170));
		}

		//Summary 只读行（只读单行编辑框承载，'g',6 数值回填；空态显示「—」）
		QLineEdit* summaryReadonlyEdit(QWidget* parent)
		{
			QLineEdit* edit = new QLineEdit(parent);
			edit->setReadOnly(true);
			edit->setText(QStringLiteral("—"));
			edit->setMinimumWidth(1);
			return edit;
		}

		//Summary 数值格式（'g',6 有效数字，与引擎显示读数口径一致）
		QString formatSummary(double v)
		{
			return QString::number(v, 'g', 6);
		}
	}

	mWaterfall3DPage::mWaterfall3DPage(QWidget* parent)
		: QWidget(parent)
	{
		buildUi();

		//上下文维护（全局监听三信号，mSectionQuery3DPage 先例）：本图表节点及
		//其后代增删/属性变化即整体刷新（下拉曲线集/跟踪失效/启停）；删除通知
		//到达时被删节点已不可查：按潜在本图事件接受（refreshAll 幂等）
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodePropertyChanged,
			this, [this](int nodeId, const QString&) { onDocNodeChanged(nodeId); });
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodeAdded,
			this, [this](int nodeId) { onDocNodeChanged(nodeId); });
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodeRemoved,
			this, [this](int nodeId) { onDocNodeChanged(nodeId); });
		//当前激活三维图切换（工厂广播为主路径，mDatum3DPage/mSectionQuery3DPage
		//同款）——跟踪桶随 chartId 切换（工厂分桶即该图跟踪态）
		connect(mCurveViewportFactory::getInstance(),
			&mCurveViewportFactory::sig_currentChartChanged,
			this, [this](int chartId) { setChart(chartId); });

		//构造初绑：以当前激活三维图为初始上下文（showEvent 挂载时再兜底一次）
		setChart(mCurveViewportFactory::getInstance()->currentChartId());
	}

	void mWaterfall3DPage::buildUi()
	{
		QVBoxLayout* layout = pageLayout(this);
		layout->addWidget(titleLabel(QStringLiteral("瀑布图"), this));

		//▾ 绘图类型（R37 行集保留，全部翻活——置灰仅两类阶次占位档）
		_plotFold = new mCurveFoldSection(QStringLiteral("绘图类型"), this);
		_plotTypeCombo = new QComboBox(this);
		_plotTypeCombo->addItems({
			QStringLiteral("频率(Frequency)"),
			QStringLiteral("阶次(缩放)"),
			QStringLiteral("阶次(重采样响应)"),
			QStringLiteral("阶次(变步长 DFT)"),
			});
		disableComboItem(_plotTypeCombo, 2);   //阶次(重采样响应)置灰占位（需求"不做"）
		disableComboItem(_plotTypeCombo, 3);   //阶次(变步长 DFT)置灰占位（同上）
		_plotFold->addRow(QStringLiteral("绘图类型"), _plotTypeCombo);
		_sliceAxisCombo = new QComboBox(this);
		_sliceAxisCombo->addItems({ QStringLiteral("时间"), QStringLiteral("输入幅值") });
		_plotFold->addRow(QStringLiteral("切片坐标"), _sliceAxisCombo);
		_respCombo = new QComboBox(this);
		_plotFold->addRow(QStringLiteral("响应曲线"), _respCombo);
		_inputCombo = new QComboBox(this);
		_plotFold->addRow(QStringLiteral("输入曲线"), _inputCombo);
		_rpmCheck = createRowCheck(QStringLiteral("输入矢量为每分钟转数"), this);
		_plotFold->addRow(_rpmCheck);

		//档位联动（下拉档位变化 → 输入侧启停/应用启停随响应选中态跟随）
		connect(_plotTypeCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this, [this]() { refreshInputEnablement(); });
		connect(_sliceAxisCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this, [this]() { refreshInputEnablement(); });
		connect(_respCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this, [this]() { refreshEnablement(); });

		//▾ 瀑布图切片（数量/步长互斥单选：勾选侧值件可用、另侧值件置灰；默认
		//☑数量[12]/☐步长[0.01] 对齐设计稿；等值着色=引擎能力范围外置灰占位）
		_sliceFold = new mCurveFoldSection(QStringLiteral("瀑布图切片"), this);
		_countCheck = createRowCheck(QStringLiteral("切片数量"), this);
		_countCheck->setChecked(true);
		_countSpin = createCurveSpinBox(1, 999999, this);
		_countSpin->setValue(12);
		_sliceFold->addRow(pairRow(_countCheck, _countSpin, this));
		_stepCheck = createRowCheck(QStringLiteral("切片步长"), this);
		_stepSpin = createCurveDoubleSpin(4, 0.0001, 999999.0, 0.01, this);
		_stepSpin->setValue(0.01);
		_sliceFold->addRow(pairRow(_stepCheck, _stepSpin, this));
		_contourCheck = frozenRowCheck(QStringLiteral("等值着色"), false, this);
		_sliceFold->addRow(_contourCheck);
		//互斥单选联动（HG 单选语义：勾选即切换档位，不允许两档同勾）
		connect(_countCheck, &QCheckBox::toggled, this, [this](bool on)
		{
			if (_syncing)
				return;
			if (on)
			{
				const QSignalBlocker blocker(_stepCheck);
				_stepCheck->setChecked(false);
			}
			else
			{
				//取消勾选侧不允许两档全空：回勾另一侧（互斥单选恒有一档勾选）
				const QSignalBlocker blocker(_countCheck);
				_countCheck->setChecked(true);
			}
			refreshSliceEnablement();
		});
		connect(_stepCheck, &QCheckBox::toggled, this, [this](bool on)
		{
			if (_syncing)
				return;
			if (on)
			{
				const QSignalBlocker blocker(_countCheck);
				_countCheck->setChecked(false);
			}
			else
			{
				const QSignalBlocker blocker(_stepCheck);
				_stepCheck->setChecked(true);
			}
			refreshSliceEnablement();
		});

		//▾ 参数（R37 行集保留，全部翻活；展示全部功能 → 展开高级区）
		_paramFold = new mCurveFoldSection(QStringLiteral("参数"), this);
		_sampleLenCombo = new QComboBox(this);
		_sampleLenCombo->setEditable(true);
		for (int n : { 64, 128, 256, 512, 1024, 2048, 4096 })
			_sampleLenCombo->addItem(QString::number(n));
		if (QLineEdit* edit = _sampleLenCombo->lineEdit())
			edit->setValidator(new QIntValidator(8, 65536, edit));   //2 的幂在 Apply 时校验
		_paramFold->addRow(QStringLiteral("采样长度"), _sampleLenCombo);
		_windowCombo = new QComboBox(this);
		_windowCombo->addItems({
			QStringLiteral("无(矩形)"),
			QStringLiteral("汉窗(Hanning)"),
			QStringLiteral("汉明(Hamming)"),
			QStringLiteral("韦尔奇(Welch)"),
			QStringLiteral("布莱克曼(Blackman)"),
			});
		_windowCombo->setCurrentIndex(1);   //默认汉窗（设计稿值）
		_paramFold->addRow(QStringLiteral("窗函数"), _windowCombo);
		_ampTypeCombo = new QComboBox(this);
		_ampTypeCombo->addItems({
			QStringLiteral("幅值谱"),
			QStringLiteral("功率谱密度"),
			QStringLiteral("自谱"),
			});
		_paramFold->addRow(QStringLiteral("幅值类型"), _ampTypeCombo);
		_weightCombo = new QComboBox(this);
		_weightCombo->addItems({
			QStringLiteral("无(None)"),
			QStringLiteral("A 计权(DBA)"),
			QStringLiteral("C 计权(DBC)"),
			QStringLiteral("dB(DB)"),
			QStringLiteral("DB4"),
			});
		disableComboItem(_weightCombo, 4);   //DB4 置灰占位（HG 资料未说明，需求口径）
		_paramFold->addRow(QStringLiteral("频率计权"), _weightCombo);
		_advancedCheck = createRowCheck(QStringLiteral("展示全部功能"), this);
		_paramFold->addRow(_advancedCheck);

		//高级区（HG Show all options 对齐，设计稿无展开区——微调留痕；折叠态
		//隐藏，行级 setRowVisible 收起）：Summary 只读五行+From/To 两组
		_dfEdit = summaryReadonlyEdit(this);
		_paramFold->addRow(QStringLiteral("频率分辨率"), _dfEdit);
		_fNyqEdit = summaryReadonlyEdit(this);
		_paramFold->addRow(QStringLiteral("Nyquist 频率"), _fNyqEdit);
		_maxOrderEdit = summaryReadonlyEdit(this);
		_paramFold->addRow(QStringLiteral("最大阶次"), _maxOrderEdit);
		_nPointsEdit = summaryReadonlyEdit(this);
		_paramFold->addRow(QStringLiteral("响应点数"), _nPointsEdit);
		_dtEdit = summaryReadonlyEdit(this);
		_paramFold->addRow(QStringLiteral("时间增量"), _dtEdit);
		_fromYSpin = createCurveDoubleSpin(4, -1.0e9, 1.0e9, 0.01, this);
		_toYSpin = createCurveDoubleSpin(4, -1.0e9, 1.0e9, 0.01, this);
		QWidget* yRangeRow = pairRow(_fromYSpin, _toYSpin, this);
		_paramFold->addRow(QStringLiteral("切片坐标 From/To"), yRangeRow);
		_fromXSpin = createCurveDoubleSpin(4, -1.0e9, 1.0e9, 0.01, this);
		_toXSpin = createCurveDoubleSpin(4, -1.0e9, 1.0e9, 0.01, this);
		QWidget* xRangeRow = pairRow(_fromXSpin, _toXSpin, this);
		_paramFold->addRow(QStringLiteral("谱轴 From/To"), xRangeRow);
		//行登记（折叠/展开）：五行 Summary+两行 From/To 容器（setRowVisible
		//按 addRow 登记的行编辑器控件定位——From/To 以 pairRow 容器整体登记）
		_advancedRows = {
			_dfEdit, _fNyqEdit, _maxOrderEdit, _nPointsEdit, _dtEdit,
			yRangeRow, xRangeRow,
		};
		for (QWidget* row : _advancedRows)
			_paramFold->setRowVisible(row, false);   //折叠态隐藏（默认不展开）
		connect(_advancedCheck, &QCheckBox::toggled, this, [this](bool on)
		{
			for (QWidget* row : _advancedRows)
				_paramFold->setRowVisible(row, on);
		});

		//底部 [应用][撤销]（生效钮；构造期禁用，refreshEnablement 按上下文启停。
		//设计稿应用=主蓝钮——本项目工具页无主蓝钮先例，色样随 R31/R33/R34
		//统一常规钮，留痕）
		_applyBtn = shrinkableButton(QStringLiteral("应用"), this);
		_undoBtn = shrinkableButton(QStringLiteral("撤销"), this);
		QWidget* btnRow = pairRow(_applyBtn, _undoBtn, this);
		{
			//等宽拉伸（buttonRow 同款：两钮各占 1 份）
			QHBoxLayout* lay = qobject_cast<QHBoxLayout*>(btnRow->layout());
			lay->setStretch(0, 1);
			lay->setStretch(1, 1);
		}
		connect(_applyBtn, &QPushButton::clicked, this, [this]() { applyWaterfall(); });
		connect(_undoBtn, &QPushButton::clicked, this, [this]() { undoLast(); });

		layout->addWidget(_plotFold);
		layout->addWidget(_sliceFold);
		layout->addWidget(_paramFold);
		layout->addWidget(btnRow);
		layout->addStretch(1);

		refreshCurveCombos();
		refreshSliceEnablement();
		refreshInputEnablement();
		refreshEnablement();
	}

	void mWaterfall3DPage::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		//挂载=show：以当前激活三维图兜底刷新一次（宏内挂载等广播错窗口径，
		//mDatum3DPage 同款；sig_currentChartChanged 跟随为主路径）
		setChart(mCurveViewportFactory::getInstance()->currentChartId());
	}

	void mWaterfall3DPage::setChart(int chartId)
	{
		if (_chartId == chartId)
			return;   //同值守卫（showEvent 与广播双路径去重）
		_chartId = chartId;
		refreshAll();
	}

	void mWaterfall3DPage::onDocNodeChanged(int nodeId)
	{
		Q_UNUSED(nodeId);
		//任何文档节点变化都按"下拉曲线集可能变化/跟踪可能失效/启停可能变化"
		//处理（refreshAll 幂等；文档信号无作用域过滤的过刷新成本可接受——
		//mSectionQuery3DPage 同款兜底口径）
		refreshAll();
	}

	void mWaterfall3DPage::refreshAll()
	{
		_syncing = true;
		refreshCurveCombos();
		refreshSliceEnablement();
		refreshInputEnablement();
		refreshEnablement();
		_syncing = false;
	}

	void mWaterfall3DPage::refreshCurveCombos()
	{
		//文档全部 2D XY 曲线收集（非三维图 chartType!=5 下的 Curve 子节点，
		//树序；定义曲线向量引用 forEachCurveRef 同源遍历口径——root→页→图表→
		//曲线；复数曲线跳过：非 2D XY 语义）
		mCurveDocController* controller = mCurveDocController::getInstance();
		CurveDocument* doc = controller->document();
		const int prevResp = _respCombo && _respCombo->currentIndex() > 0
			? _respCombo->currentData().toInt() : -1;
		const int prevInput = _inputCombo && _inputCombo->currentIndex() > 0
			? _inputCombo->currentData().toInt() : -1;
		_xyCurveIds.clear();
		{
			const QSignalBlocker blockerResp(_respCombo);
			const QSignalBlocker blockerInput(_inputCombo);
			_respCombo->clear();
			_inputCombo->clear();
			//响应曲线默认「无」（需求拍板：设计稿示例值「3D曲线 1」不采用——
			//响应应为 2D XY 时序曲线，不自动选首条）；输入曲线首项「无」
			_respCombo->addItem(QStringLiteral("无"), -1);
			_inputCombo->addItem(QStringLiteral("无"), -1);
			for (int pageId : doc->childNodeIds(doc->rootNodeId()))
			{
				if (doc->nodeType(pageId) != CurveNodeType::Page)
					continue;
				for (int chartId : doc->childNodeIds(pageId))
				{
					if (doc->nodeType(chartId) != CurveNodeType::Chart)
						continue;
					const CurveNode* chart = doc->node(chartId);
					if (chart && chart->chart.chartType == 5)
						continue;   //三维图曲线非 2D XY（瀑布/曲面/柱状网格与三维曲线）
					for (int curveId : doc->childNodeIds(chartId))
					{
						const CurveNode* c = doc->node(curveId);
						if (!c || c->type != CurveNodeType::Curve)
							continue;
						if (c->series.isComplex())
							continue;   //复数曲线非 2D XY 语义
						_xyCurveIds.append(curveId);
						_respCombo->addItem(c->series.name, curveId);
						_inputCombo->addItem(c->series.name, curveId);
					}
				}
			}
			//保持当前选中 id 钳位恢复（查不到回落「无」——曲线被删口径）
			const int respRow = _respCombo->findData(prevResp);
			_respCombo->setCurrentIndex(respRow >= 0 ? respRow : 0);
			const int inputRow = _inputCombo->findData(prevInput);
			_inputCombo->setCurrentIndex(inputRow >= 0 ? inputRow : 0);
		}
	}

	void mWaterfall3DPage::refreshEnablement()
	{
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		//应用钮单一判据：激活图存在且为三维图 且 响应曲线已选（"激活图非三维
		//图→应用置灰；文档无 2D 曲线→响应下拉空+应用置灰"）
		bool chartOk = false;
		if (_chartId > 0)
		{
			const CurveNode* chart = doc->node(_chartId);
			chartOk = chart && doc->nodeType(_chartId) == CurveNodeType::Chart
				&& chart->chart.chartType == 5;
		}
		const bool respSelected = _respCombo->currentIndex() > 0;
		_applyBtn->setEnabled(chartOk && respSelected);
		//撤销钮两级判据：快照栈非空（直写更新可回退）或文档级可撤销（与
		//Ctrl+Z 同源，作用于最近一次操作——非瀑布定向，需求留痕）
		const bool hasUndo = !_snapshots.isEmpty()
			|| mCurveDocController::getInstance()->undoStack()->canUndo();
		_undoBtn->setEnabled(hasUndo);
	}

	void mWaterfall3DPage::refreshInputEnablement()
	{
		//绘图类型=频率 且 切片坐标=时间 → 输入曲线+RPM 勾选置灰（需求口径：
		//频率×时间场景无输入矢量语义）；阶次(缩放)或输入幅值坐标 → 可用且
		//Apply 必选校验
		const bool needInput = _plotTypeCombo->currentIndex() == mWaterfallInput::kSpecOrder
			|| _sliceAxisCombo->currentIndex() == mWaterfallInput::kAxisInput;
		_inputCombo->setEnabled(needInput);
		_rpmCheck->setEnabled(needInput);
		if (!needInput)
		{
			//置灰同时复位「无」与不勾（脏档位不带入下次启用）
			const QSignalBlocker b1(_inputCombo);
			_inputCombo->setCurrentIndex(0);
			const QSignalBlocker b2(_rpmCheck);
			_rpmCheck->setChecked(false);
		}
	}

	void mWaterfall3DPage::refreshSliceEnablement()
	{
		//互斥单选：勾选侧值件可用、另侧值件置灰（值保留不清洗——切回即还原）
		_countSpin->setEnabled(_countCheck->isChecked());
		_stepSpin->setEnabled(_stepCheck->isChecked());
	}

	bool mWaterfall3DPage::collectInput(mWaterfallInput* input, QString* errMsg) const
	{
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		mWaterfallInput in;
		in.specType = qBound(0, _plotTypeCombo->currentIndex(), 1);   //置灰占位档不可达
		in.sliceAxis = qBound(0, _sliceAxisCombo->currentIndex(), 1);
		//响应曲线（必选——应用钮启停已保证，此处防御兜底）
		const int respId = _respCombo->currentData().toInt();
		const CurveNode* resp = doc->node(respId);
		if (!resp || resp->type != CurveNodeType::Curve)
		{
			if (errMsg)
				*errMsg = QStringLiteral("请选择响应曲线（2D XY 曲线）");
			return false;
		}
		in.respX = resp->series.xData;
		in.respY = resp->series.yData;
		//输入曲线（阶次(缩放)或切片坐标=输入幅值时必选）
		const bool needInput = in.specType == mWaterfallInput::kSpecOrder
			|| in.sliceAxis == mWaterfallInput::kAxisInput;
		if (needInput)
		{
			const int inputId = _inputCombo->currentData().toInt();
			const CurveNode* inp = doc->node(inputId);
			if (!inp || inp->type != CurveNodeType::Curve)
			{
				if (errMsg)
					*errMsg = QStringLiteral("当前档位需要输入曲线（输入曲线不能为「无」）");
				return false;
			}
			in.inpX = inp->series.xData;
			in.inpY = inp->series.yData;
			in.inputIsRPM = _rpmCheck->isChecked();
		}
		//切片参数（数量/步长互斥单选；步长须>0——值件下限 0.0001 已保证）
		in.useSliceCount = _countCheck->isChecked();
		in.sliceCount = _countSpin->value();
		in.sliceStep = _stepSpin->value();
		//参数区
		bool sampleOk = false;
		const int sampleLen = _sampleLenCombo->currentText().toInt(&sampleOk);
		if (!sampleOk)
		{
			if (errMsg)
				*errMsg = QStringLiteral("采样长度须为 2 的幂（64/128/.../4096）");
			return false;
		}
		in.sampleSize = sampleLen;
		in.windowType = qBound(0, _windowCombo->currentIndex(), 4);
		in.ampType = qBound(0, _ampTypeCombo->currentIndex(), 2);
		//频率计权（下拉序→ampScale：0 无/1 DBA/2 DBC/3 dB；DB4 置灰占位不可达）
		in.ampScale = qBound(0, _weightCombo->currentIndex(), 3);
		//From/To（默认 0/0=全范围；mWaterfallCore 口径：非有限/相等/颠倒自动
		//归正或回退全范围）
		in.fromY = _fromYSpin->value();
		in.toY = _toYSpin->value();
		in.fromX = _fromXSpin->value();
		in.toX = _toXSpin->value();
		if (input)
			*input = in;
		return true;
	}

	void mWaterfall3DPage::applyWaterfall()
	{
		if (_syncing)
			return;
		mCurveDocController* controller = mCurveDocController::getInstance();
		CurveDocument* doc = controller->document();
		//目标图守卫（应用钮启停已保证，防御兜底）
		bool chartOk = false;
		if (_chartId > 0)
		{
			const CurveNode* chart = doc->node(_chartId);
			chartOk = chart && doc->nodeType(_chartId) == CurveNodeType::Chart
				&& chart->chart.chartType == 5;
		}
		if (!chartOk)
		{
			QMessageBox::warning(this, QStringLiteral("瀑布图"),
				QStringLiteral("请先激活三维图视窗（目标为当前激活三维图）。"));
			return;
		}
		//收集输入（含响应/输入曲线必选校验——所选曲线已删时 collectInput 兜底
		//报错，下拉重建前窗口期防御）
		mWaterfallInput in;
		QString collectErr;
		if (!collectInput(&in, &collectErr))
		{
			QMessageBox::warning(this, QStringLiteral("瀑布图"), collectErr);
			return;
		}
		//计算（算法单一实现 mWaterfallCore；失败警告框零副作用不落盘）
		mWaterfallResult result;
		if (!mWaterfallCore::computeWaterfall(in, result))
		{
			QMessageBox::warning(this, QStringLiteral("瀑布图"), result.err);
			return;
		}
		//落盘：有则更新（直写+快照）/无则新建（命令栈宏，一次 Ctrl+Z 整体撤销）
		const int trackedId = mCurveViewportFactory::getInstance()->waterfallCurve(_chartId);
		const bool trackedAlive = trackedId > 0 && doc->node(trackedId)
			&& doc->nodeType(trackedId) == CurveNodeType::Curve
			&& doc->parentNodeId(trackedId) == _chartId;
		int curveId = -1;
		if (trackedAlive)
		{
			//原位更新：数据直写前压操作组快照（红线口径——直写必压快照栈，
			//撤回还原数据+网格形状）
			takeSnapshot(trackedId);
			curveId = trackedId;
		}
		else
		{
			//新建：节点名「瀑布 N」图内顺延（图内既有瀑布型曲线计数+1；同名
			//允许创建——R23 口径兜底）；宏包 建节点+数据+两侧轴标题，一次
			//Ctrl+Z 整体撤销；sig_nodeAdded 自动开卡片既有链（add3DCurve 经
			//工厂 onNodeAdded 联动）
			int waterfallSeq = 1;
			for (int childId : doc->childNodeIds(_chartId))
			{
				const CurveNode* c = doc->node(childId);
				if (c && c->type == CurveNodeType::Curve && c->series.plot3dType == 0)
					++waterfallSeq;
			}
			const QString name = QStringLiteral("瀑布 %1").arg(waterfallSeq);
			controller->undoStack()->beginMacro(QStringLiteral("新建瀑布曲线"));
			curveId = controller->add3DCurve(_chartId, name);
			if (curveId <= 0)
			{
				controller->undoStack()->endMacro();   //空宏标准语义不入栈
				QMessageBox::warning(this, QStringLiteral("瀑布图"),
					QStringLiteral("新建瀑布曲线失败（目标三维图节点异常）。"));
				return;
			}
			mCurveViewportFactory::getInstance()->setWaterfallCurve(_chartId, curveId);
		}
		//数据直写（不进命令栈；随节点存亡/原位更新经快照栈回退）。张量网格
		//装配口径（mDefine3DCurveDlg/mSectionQueryCore 装配注释为准）：
		//xs[r*cols+c]=列轴第 c 值（行复制）、ys[r*cols+c]=行轴第 r 值（列
		//复制）、zs 行主序——三列等长 rows*cols，set3DSeriesData 最短截齐
		//兜底不破网格形状
		QVector<double> flatX(result.rows * result.cols);
		QVector<double> flatY(result.rows * result.cols);
		for (int r = 0; r < result.rows; ++r)
		{
			for (int c = 0; c < result.cols; ++c)
			{
				flatX[r * result.cols + c] = result.xs.at(c);
				flatY[r * result.cols + c] = result.ys.at(r);
			}
		}
		controller->set3DSeriesData(curveId, flatX, flatY, result.zs,
			0 /*plot3dType=0 瀑布*/, result.rows, result.cols);
		//轴标题按类型设置（X=频率(Hz)|阶次，Y=时间(s)|输入幅值；经曲线 x/y 轴
		//壳 kAxis3DLabel 提交，重定向到所属图表 axis3d——同值不产生命令，更新
		//路径零多余撤销步）
		const QString xTitle = (in.specType == mWaterfallInput::kSpecFrequency)
			? QStringLiteral("频率(Hz)") : QStringLiteral("阶次");
		const QString yTitle = (in.sliceAxis == mWaterfallInput::kAxisTime)
			? QStringLiteral("时间(s)") : QStringLiteral("输入幅值");
		for (int childId : doc->childNodeIds(curveId))
		{
			if (doc->nodeType(childId) == CurveNodeType::AxisX3DData)
				controller->setNodeProperty(childId, CurveProp::kAxis3DLabel, xTitle);
			else if (doc->nodeType(childId) == CurveNodeType::AxisY3DData)
				controller->setNodeProperty(childId, CurveProp::kAxis3DLabel, yTitle);
		}
		if (!trackedAlive)
			controller->undoStack()->endMacro();
		//Summary 回填+启停刷新（撤销钮因快照栈/命令栈变化重新判定）
		fillSummary(result);
		refreshEnablement();
	}

	void mWaterfall3DPage::takeSnapshot(int curveId)
	{
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		const CurveNode* n = doc->node(curveId);
		if (!n || n->type != CurveNodeType::Curve)
			return;
		WaterfallSnapshot snap;
		snap.curveId = curveId;
		snap.xData = n->series.xData;
		snap.yData = n->series.yData;
		snap.zData = n->series.zData;
		snap.plot3dType = n->series.plot3dType;
		snap.plot3dRows = n->series.plot3dRows;
		snap.plot3dCols = n->series.plot3dCols;
		_snapshots.append(snap);
		if (_snapshots.size() > kMaxSnapshotDepth)
			_snapshots.removeFirst();
	}

	void mWaterfall3DPage::popSnapshot()
	{
		if (_snapshots.isEmpty())
			return;
		const WaterfallSnapshot snap = _snapshots.last();
		_snapshots.removeLast();
		//原值直写还原（set3DSeriesData 单一入口；"data" 信号触发视图重渲染，
		//与编辑曲线弹窗撤回同口径）
		mCurveDocController::getInstance()->set3DSeriesData(snap.curveId,
			snap.xData, snap.yData, snap.zData, snap.plot3dType,
			snap.plot3dRows, snap.plot3dCols);
	}

	void mWaterfall3DPage::undoLast()
	{
		if (!_snapshots.isEmpty())
			popSnapshot();   //瀑布直写更新逐级回退（快照栈优先）
		else
			mCurveDocController::getInstance()->undo();   //文档级撤销一步（Ctrl+Z 同源）
		fillSummary(mWaterfallResult());   //清空 Summary（回退后数值不再对应现值）
		refreshEnablement();
	}

	void mWaterfall3DPage::fillSummary(const mWaterfallResult& result)
	{
		if (result.rows <= 0 || result.cols <= 0)
		{
			_dfEdit->setText(QStringLiteral("—"));
			_fNyqEdit->setText(QStringLiteral("—"));
			_maxOrderEdit->setText(QStringLiteral("—"));
			_nPointsEdit->setText(QStringLiteral("—"));
			_dtEdit->setText(QStringLiteral("—"));
			return;
		}
		_dfEdit->setText(formatSummary(result.summary.df));
		_fNyqEdit->setText(formatSummary(result.summary.fNyquist));
		_maxOrderEdit->setText(formatSummary(result.summary.maxOrder));
		_nPointsEdit->setText(QString::number(result.summary.nPoints));
		_dtEdit->setText(formatSummary(result.summary.dt));
	}
}
