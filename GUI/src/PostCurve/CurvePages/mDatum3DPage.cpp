#include "mDatum3DPage.h"
#include "../CurveCore/CurveDocument.h"
#include "../CurveCore/mCurveDocController.h"
#include "../CurveCore/mDatumSectionCore.h"   //R60 平面切割核心（T60-1 产出：三维曲线交点/网格切片）
#include "../CurveView/mCurveViewportFactory.h"   //currentChartId/sig_currentChartChanged（宿主挂载链零改动口径下页面自刷上下文）
#include "../CurveView/m3DChartView.h"   //queryAxis3DDisplayRange：法向轴当前生效显示范围（滑条上下限）
#include "../CurveWidgets/mCurveEditorWidgets.h"   //mCurveColorButton/mCurveCheckBox/createCurveDoubleSpin 行工厂

//QT
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QSlider>
#include <QPushButton>
#include <QUndoStack>
#include <QVBoxLayout>

#include <cmath>

namespace PostCurve
{
	namespace
	{
		//滑条格位落点去二进制累计噪声（下限+k×格距 的浮点误差型）：取 9 位
		//小数，远细于坐标框 4 位显示精度
		double roundStepValue(double v)
		{
			return std::round(v * 1e9) / 1e9;
		}

		//滑条格数封顶：QSlider 取值为 int，范围/增量过大时防溢出（封顶后每格
		//距离变粗为 范围/封顶格数）
		const qint64 kStepCap = 10000000;

		//移动增量值框：4 位小数精度（可填 0.0001 细步），回显去尾随 0——设计稿
		//口径"0.1"而非"0.1000"（仅显示层裁剪，解析仍按 decimals）
		class StepSpin : public QDoubleSpinBox
		{
		public:
			explicit StepSpin(QWidget* parent = nullptr) : QDoubleSpinBox(parent) {}

		protected:
			QString textFromValue(double value) const override
			{
				QString text = QDoubleSpinBox::textFromValue(value);
				const QChar dot = locale().decimalPoint();
				if (!text.contains(dot))
					return text;
				while (text.endsWith(QLatin1Char('0')))
					text.chop(1);
				if (text.endsWith(dot))
					text.chop(1);
				return text;
			}
		};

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

		//按钮可收缩化（B02 根治，mCurveStyle3DPage::makeShrinkable 同款）
		void makeShrinkable(QPushButton* btn)
		{
			btn->setMinimumWidth(1);
			btn->setStyleSheet(QStringLiteral("QPushButton { padding-left: 2px; padding-right: 2px; }"));
		}

		//一行双控件容器（mAnnotation3DPropPage::pairRow 同款：第二控件占满余宽）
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
	}

	mDatum3DPage::mDatum3DPage(QWidget* parent)
		: QWidget(parent)
	{
		buildUi();

		//滑条刻度的范围脏标记（先于下方刷新连接登记，刷新到达时已置位）：曲线
		//数据/可见性、轴范围等非基准面节点的属性变化与一切结构增删都可能改变
		//法向轴显示范围；基准面自身属性写入不影响范围，不置脏（见文件头）
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodePropertyChanged,
			this, [this](int nodeId, const QString&)
			{
				if (mCurveDocController::getInstance()->document()->nodeType(nodeId)
					!= CurveNodeType::DatumPlane3D)
					_stepRangeDirty = true;
			});
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodeAdded,
			this, [this](int) { _stepRangeDirty = true; });
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodeRemoved,
			this, [this](int) { _stepRangeDirty = true; });

		//上下文维护（全局监听三信号，mCurveStyle3DPage 先例）：本图表节点及其
		//后代增删/属性变化即重载列表与回显。本页自身提交触发的通知同样进入
		//（回显全程阻塞信号，同值赋值不回环，幂等收敛）；增删通知到达时被删
		//节点已不可查（chartNodeId 失效）：失败按潜在本图表事件接受（refreshAll
		//幂等，多刷一次无副作用）。图表删除兜底=清空上下文→列表清空全钮禁用
		//不崩溃
		auto onDocChanged = [this](int nodeId)
		{
			CurveDocument* doc = mCurveDocController::getInstance()->document();
			if (_chartId > 0 && !doc->node(_chartId))
			{
				_chartId = -1;   //绑定图表已被删除：清空上下文（列表清空整组禁用）
				refreshAll();
				return;
			}
			if (_chartId <= 0)
				return;
			if (nodeId == _chartId || doc->chartNodeId(nodeId) == _chartId
				|| doc->chartNodeId(nodeId) <= 0)
				refreshAll();
		};
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodePropertyChanged,
			this, onDocChanged);
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodeAdded,
			this, onDocChanged);
		connect(mCurveDocController::getInstance(), &mCurveDocController::sig_nodeRemoved,
			this, onDocChanged);

		//跟随激活三维图切换（宿主挂载链零改动口径）：Ribbon"基准"钮仅三维图激活
		//时可用（syncToolBtns 联动），页面缓存复用——激活图表切换时在此重绑，
		//等效 mCurveStyle3DPage 的"挂载前 setChart"。setChart 仅接受有效三维图
		//（-1/非三维图保持现绑定，防止卡片切换过渡态冲空页面）
		connect(mCurveViewportFactory::getInstance(),
			&mCurveViewportFactory::sig_currentChartChanged,
			this, [this](int chartId) { setChart(chartId); });

		//构造即绑定当前激活图表（懒创建发生在点击"基准"钮时=三维图激活态）
		setChart(mCurveViewportFactory::getInstance()->currentChartId());
		//无绑定构造（工厂无激活图表）也收敛到禁用基线：Qt 控件默认 enabled，
		//buildUi 后未经 refreshAll 校正的提交钮/属性行不得带电出页（refreshAll
		//幂等，已绑定路径零变化）
		refreshAll();
	}

	mDatum3DPage::~mDatum3DPage()
	{
		//拖拽途中页面被销毁的兜底（hideEvent 收口覆盖不到销毁路径）：滞留未闭合
		//的宏会让撤销栈此后拒绝 undo/redo，他人的命令也会并入本宏
		if (_stepDragMacro)
			endStepDrag();
	}

	void mDatum3DPage::buildUi()
	{
		QVBoxLayout* layout = pageLayout(this);
		layout->addWidget(titleLabel(QStringLiteral("基准"), this));

		//▾ 基准管理（显示基准+名称框同行/勾选列表/三钮行）
		_manageFold = new mCurveFoldSection(QStringLiteral("基准管理"), this);
		//显示基准（生效）：图表级总开关 kDatum3DVisible（仅 Chart 节点放行），
		//关=隐藏本图表全部基准面；回显=父图表现值（refreshAll QSignalBlocker）
		_showCheck = createRowCheck(QStringLiteral("显示基准"), this);
		_showCheck->setToolTip(QStringLiteral("图表级基准总开关"));
		//名称框（生效）：当前选中基准本名，编辑失焦（editingFinished=失焦/回车）
		//且变更才一次提交 kName（防逐键压撤回栈；与模型现值比对"无变化不发"，
		//对齐注释页文字行纪律）
		_nameEdit = new QLineEdit(this);
		_manageFold->addRow(pairRow(_showCheck, _nameEdit, this));
		connect(_showCheck, &QCheckBox::toggled, this, [this](bool on)
		{
			if (_syncing || _chartId <= 0)
				return;
			mCurveDocController::getInstance()->setNodeProperty(_chartId,
				CurveProp::kDatum3DVisible, on);
		});
		connect(_nameEdit, &QLineEdit::editingFinished, this, [this]()
		{
			if (_syncing)
				return;
			const int datumId = checkedDatumId();
			if (datumId <= 0)
				return;
			CurveDocument* doc = mCurveDocController::getInstance()->document();
			const QString text = _nameEdit->text();
			if (text.isEmpty() || text == doc->nodeProperty(datumId, CurveProp::kName).toString())
				return;   //无变化不发（零改动失焦不压栈；空名拒绝防"基准 N"丢失）
			mCurveDocController::getInstance()->setNodeProperty(datumId,
				CurveProp::kName, text);
		});

		//基准列表（生效）：条目=本图表全部 DatumPlane3D 子节点树序（UserRole
		//携带节点 id，禁行号隐式约定）；R60 单选语义——条目勾选=kVisible 提交
		//且勾选即选中（互斥由 applyCheckState 页面层强制），名称框/属性行/复制/
		//删除全部跟随勾选项（不再有"选中行"独立状态）
		_datumList = new QListWidget(this);
		_datumList->setMinimumHeight(90);
		_manageFold->addRow(_datumList);
		connect(_datumList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item)
		{
			//条目文本不可编辑，itemChanged 仅勾选态变化可达；回填期间信号已阻塞，
			//_syncing 双保险。注意：提交经全局监听同步触发 refreshAll→列表 clear
			//重建，item 指针随之失效——先取 id/勾选态再提交，提交后不再触碰 item
			if (!item || _syncing)
				return;
			const int datumId = item->data(Qt::UserRole).toInt();
			const bool checked = (item->checkState() == Qt::Checked);
			if (datumId <= 0)
				return;
			applyCheckState(datumId, checked);
		});

		//新增/复制/删除（生效钮，B02 可收缩化；启停随选中态/列表空态见
		//refreshList/refreshProps）
		_addBtn = new QPushButton(QStringLiteral("新增"), this);
		_copyBtn = new QPushButton(QStringLiteral("复制"), this);
		_delBtn = new QPushButton(QStringLiteral("删除"), this);
		for (QPushButton* b : { _addBtn, _copyBtn, _delBtn })
			makeShrinkable(b);
		_manageFold->addRow(buttonRow({ _addBtn, _copyBtn, _delBtn }, this));
		connect(_addBtn, &QPushButton::clicked, this, [this]() { addDatum(); });
		connect(_copyBtn, &QPushButton::clicked, this, [this]() { copyCurrent(); });
		connect(_delBtn, &QPushButton::clicked, this, [this]() { deleteCurrent(); });

		//▾ 位置与属性（10 行；生效=类型行外的 9 行，类型可用但零提交）
		_propFold = new mCurveFoldSection(QStringLiteral("位置与属性"), this);
		//类型：单选项"参考平面"下拉，可用但变更零提交——本期无第二类型（需求
		//拍板口径）；不连 commit（单选项下拉程序化 setCurrentIndex 也不产生
		//currentIndexChanged，双保险）
		_typeCombo = new QComboBox(this);
		_typeCombo->addItem(QStringLiteral("参考平面"));
		_propFold->addRow(QStringLiteral("类型"), _typeCombo);
		//法向方向（kNormalAxis 0=X/1=Y/2=Z，默认 X）：变更即时提交（渲染全量
		//重建按模型现值重放，平面朝向随改）
		_normalCombo = new QComboBox(this);
		_normalCombo->addItems({ QStringLiteral("X轴"), QStringLiteral("Y轴"), QStringLiteral("Z轴") });
		_propFold->addRow(QStringLiteral("法向方向"), _normalCombo);
		connect(_normalCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this, [this](int idx)
		{
			commitCurrent(CurveProp::kNormalAxis, idx);
		});
		//X/Y/Z坐标（kPosX/kPosY/kPosZ 双精度 spin；参考平面渲染只消费法向轴
		//对应坐标，另两轴字段入模保留——需求备案）
		const QVector<QString> coordNames = {
			QStringLiteral("X坐标"), QStringLiteral("Y坐标"), QStringLiteral("Z坐标") };
		QDoubleSpinBox* coordSpins[3] = { nullptr, nullptr, nullptr };
		const char* const coordKeys[3] = { CurveProp::kPosX, CurveProp::kPosY, CurveProp::kPosZ };
		for (int i = 0; i < 3; ++i)
		{
			//口径对齐 mAxis3DPropPage 轴范围行（4 位小数无按钮 spin）
			coordSpins[i] = createCurveDoubleSpin(4, -999999.0, 999999.0, 1.0, this);
			coordSpins[i]->setValue(0.0);
			_propFold->addRow(coordNames.at(i), coordSpins[i]);
			connect(coordSpins[i], static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged),
				this, [this, key = coordKeys[i]](double v)
			{
				commitCurrent(key, v);
			});
		}
		_posXSpin = coordSpins[0];
		_posYSpin = coordSpins[1];
		_posZSpin = coordSpins[2];
		//移动增量值框+横向滑条（翻活，绝对刻度口径见文件头）：滑条=勾选基准法向
		//轴当前显示范围上的位置刻度（两端=上下限，拖到哪基准面就在哪），格距=
		//移动增量（页面级步长，不入模、不进撤销栈）
		_stepSpin = new StepSpin(this);
		_stepSpin->setDecimals(4);
		_stepSpin->setRange(0.0001, 999999.0);
		_stepSpin->setSingleStep(0.1);
		_stepSpin->setValue(0.1);
		_stepSpin->setToolTip(QStringLiteral("滑条每格移动的距离（滑条范围 = 法向轴当前显示范围；改增量只重刻滑条，基准面位置不动）"));
		_propFold->addRow(QStringLiteral("移动增量"), _stepSpin);
		connect(_stepSpin, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged),
			this, [this](double)
			{
				if (!_syncing)
					rebuildStepScale();
			});
		//刻度范围与滑块位置由 rebuildStepScale 按显示范围与基准面现位下发（此处
		//仅占位，构造末尾 refreshAll 收敛）
		_stepSlider = new QSlider(Qt::Horizontal, this);
		_stepSlider->setRange(0, 1);
		_propFold->addRow(_stepSlider);
		connect(_stepSlider, &QSlider::valueChanged, this, &mDatum3DPage::onStepSliderMoved);
		connect(_stepSlider, &QSlider::sliderPressed, this, [this]()
		{
			_stepDragging = true;
		});
		connect(_stepSlider, &QSlider::sliderReleased, this, [this]() { endStepDrag(); });
		//文字（kText 生效）：单行编辑，失焦（editingFinished=失焦/回车）且变更
		//才一次提交（防逐键压撤回栈，对齐 mAnnotation3DPropPage 文本编辑区纪律；
		//空=渲染取基准本名）
		_textEdit = new QLineEdit(this);
		_propFold->addRow(QStringLiteral("文字"), _textEdit);
		connect(_textEdit, &QLineEdit::editingFinished, this, [this]()
		{
			if (_syncing)
				return;
			const int datumId = checkedDatumId();
			if (datumId <= 0)
				return;
			CurveDocument* doc = mCurveDocController::getInstance()->document();
			const QString text = _textEdit->text();
			if (text == doc->nodeProperty(datumId, CurveProp::kText).toString())
				return;   //无变化不发（零改动失焦不压栈；空文字合法=取本名）
			mCurveDocController::getInstance()->setNodeProperty(datumId,
				CurveProp::kText, text);
		});
		//标签位置（kLabelPos 9 宫格，默认中心=4；语义对齐 2D 基准线 labelPos；
		//初显=设计稿截图默认值"中心"——选中基准后按模型回显覆盖）
		_labelPosCombo = new QComboBox(this);
		_labelPosCombo->addItems({ QStringLiteral("左上"), QStringLiteral("中上"),
			QStringLiteral("右上"), QStringLiteral("左中"), QStringLiteral("中心"),
			QStringLiteral("右中"), QStringLiteral("左下"), QStringLiteral("中下"),
			QStringLiteral("右下") });
		_labelPosCombo->setCurrentIndex(4);
		_propFold->addRow(QStringLiteral("标签位置"), _labelPosCombo);
		connect(_labelPosCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this, [this](int idx)
		{
			commitCurrent(CurveProp::kLabelPos, idx);
		});
		//基准颜色（kColor 生效）：通栏色条形态照设计稿（B02 bar 形态）
		_colorBtn = new mCurveColorButton(QColor(221, 147, 96), this);
		_colorBtn->setBarMode(true);
		_propFold->addRow(QStringLiteral("基准颜色"), _colorBtn);
		connect(_colorBtn, &mCurveColorButton::colorChanged, this, [this](const QColor& c)
		{
			commitCurrent(CurveProp::kColor, c);
		});
		//不透明度（kDatumOpacity 生效）：0..1 双精度 spin，默认 0.25
		_opacitySpin = createCurveDoubleSpin(2, 0.0, 1.0, 0.05, this);
		_opacitySpin->setValue(0.25);
		_propFold->addRow(QStringLiteral("不透明度"), _opacitySpin);
		connect(_opacitySpin, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged),
			this, [this](double v)
		{
			commitCurrent(CurveProp::kDatumOpacity, v);
		});
		//反向裁剪（占位纪律：构造即禁用、不连 commit/信号、不进回填）
		_reverseClipCheck = createRowCheck(QStringLiteral("反向裁剪"), this);
		_reverseClipCheck->setEnabled(false);
		_propFold->addRow(_reverseClipCheck);

		//▾ 创建截面曲线（R60 翻活：3 下拉+主钮；启停=勾选基准∧可用曲线，见
		//refreshCreateGroup；下拉变更即生效无确认钮——创建时读取现值，不连
		//currentIndexChanged，R53 数据查询页同款）
		_createFold = new mCurveFoldSection(QStringLiteral("创建截面曲线"), this);
		//曲线横坐标（默认 X=设计稿口径）
		_xAxisCombo = new QComboBox(this);
		_xAxisCombo->addItems({ QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z") });
		_xAxisCombo->setCurrentIndex(0);
		_createFold->addRow(QStringLiteral("曲线横坐标"), _xAxisCombo);
		//曲线纵坐标（默认 Z=设计稿口径）
		_yAxisCombo = new QComboBox(this);
		_yAxisCombo->addItems({ QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z") });
		_yAxisCombo->setCurrentIndex(2);
		_createFold->addRow(QStringLiteral("曲线纵坐标"), _yAxisCombo);
		//创建窗口（当前窗口=当前图父页新开 2D 视口 / 新建窗口=工程新页再开视口）
		_windowCombo = new QComboBox(this);
		_windowCombo->addItems({ QStringLiteral("当前窗口"), QStringLiteral("新建窗口") });
		_windowCombo->setCurrentIndex(0);
		_createFold->addRow(QStringLiteral("创建窗口"), _windowCombo);
		_createBtn = new QPushButton(QStringLiteral("创建截面曲线"), this);
		makeShrinkable(_createBtn);
		_createFold->addRow(buttonRow({ _createBtn }, this));
		connect(_createBtn, &QPushButton::clicked, this, [this]() { createSectionCurves(); });

		layout->addWidget(_manageFold);
		layout->addWidget(_propFold);
		layout->addWidget(_createFold);
		layout->addStretch(1);
	}

	void mDatum3DPage::setChart(int chartNodeId)
	{
		//仅有效三维图（chartType=5）重绑；-1/非三维图保持现绑定不冲空（挂载链
		//只在三维图激活时可点；卡片切换过渡态/二维图激活不冲掉已挂页面上下文；
		//图表删除清空走控制器 sig_nodeRemoved 兜底）。同 id 重绑幂等刷新一次
		//（外部状态可能已变，刷新无害）
		if (chartNodeId <= 0)
			return;
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		const CurveNode* n = doc->node(chartNodeId);
		if (!n || n->type != CurveNodeType::Chart || n->chart.chartType != 5)
			return;
		_chartId = chartNodeId;
		refreshAll();
	}

	void mDatum3DPage::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		//挂载即刷新上下文（宿主 setMainWidget→show；幂等——换图表后重挂工具页
		//经此补一次对齐，sig_currentChartChanged 跟随为主路径，此处兜底）
		setChart(mCurveViewportFactory::getInstance()->currentChartId());
	}

	void mDatum3DPage::hideEvent(QHideEvent* event)
	{
		QWidget::hideEvent(event);
		//拖拽途中被隐藏（工具页切换/所在窗口隐藏）=鼠标抓取失效、松手信号不再
		//到达，在此收口免得宏滞留（滞留期间撤销栈拒绝 undo/redo）
		endStepDrag();
	}

	int mDatum3DPage::checkedDatumId() const
	{
		//文档扫描"最后一个 kVisible=true"为锚（R60 单选互斥仅页面层强制：撤销/
		//重做中途态可能短暂多勾选，回显与提交以此锚点收敛，不崩不误提交）
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		int found = -1;
		for (int id : _datumIds)
		{
			const CurveNode* c = doc->node(id);
			if (c && c->type == CurveNodeType::DatumPlane3D && c->datumPlane3D.visible)
				found = id;
		}
		return found;
	}

	void mDatum3DPage::applyCheckState(int datumId, bool checked)
	{
		//R60 单选互斥（页面层强制，模型 kVisible 仍逐节点存真——渲染链
		//rebuildRelevant 基准键集零改动）：
		//  勾选=已有旧勾选基准→宏「切换基准面」包两写（取消旧勾+勾选新项），
		//  一次 Ctrl+Z 整体回退；无旧勾选/重勾自身=单写；
		//  取消勾选=单写 kVisible=false（全不勾=全部隐藏，属组随刷新禁用）
		mCurveDocController* controller = mCurveDocController::getInstance();
		if (checked)
		{
			const int prevId = checkedDatumId();
			if (prevId > 0 && prevId != datumId)
			{
				controller->undoStack()->beginMacro(QStringLiteral("切换基准面"));
				controller->setNodeProperty(prevId, CurveProp::kVisible, false);
				controller->setNodeProperty(datumId, CurveProp::kVisible, true);
				controller->undoStack()->endMacro();
			}
			else
			{
				controller->setNodeProperty(datumId, CurveProp::kVisible, true);
			}
		}
		else
		{
			controller->setNodeProperty(datumId, CurveProp::kVisible, false);
		}
	}

	void mDatum3DPage::commitCurrent(const QString& prop, const QVariant& value)
	{
		if (_syncing)
			return;
		const int datumId = checkedDatumId();
		if (datumId <= 0)
			return;
		mCurveDocController::getInstance()->setNodeProperty(datumId, prop, value);
	}

	void mDatum3DPage::rebuildStepScale()
	{
		//全程阻塞信号：刻度范围与滑块位置是"显示范围+基准面现位"的回显，不得
		//触发提交
		const QSignalBlocker blocker(_stepSlider);
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		const int datumId = checkedDatumId();
		const CurveNode* n = (datumId > 0) ? doc->node(datumId) : nullptr;
		const bool hasDatum = n && n->type == CurveNodeType::DatumPlane3D;
		const int axis = hasDatum ? qBound(0, n->datumPlane3D.normalAxis, 2) : 0;
		const double reqInc = _stepSpin->value();
		//范围只在输入变化时重查（脏标记=曲线数据/可见性/轴范围/结构增删；另比对
		//图表/勾选基准/法向轴/增量缓存）——基准面自身属性写入不进此分支，拖动
		//与撤销重做的逐格刷新只重摆滑块，不逐格重扫全部曲线
		if (_stepRangeDirty || _stepScaleChart != _chartId || _stepScaleDatum != datumId
			|| _stepScaleAxis != axis || _stepScaleInc != reqInc)
		{
			_stepRangeDirty = false;
			_stepScaleChart = _chartId;
			_stepScaleDatum = datumId;
			_stepScaleAxis = axis;
			_stepScaleInc = reqInc;
			_stepRangeOk = false;
			//上下限=法向轴当前生效显示范围（与三维视图所示一致：自动适配=可见
			//曲线数据并集统计、手动=轴最小/最大值）
			double lo[3] = { 0.0, 0.0, 0.0 };
			double hi[3] = { 1.0, 1.0, 1.0 };
			if (hasDatum && _chartId > 0
				&& m3DChartView::queryAxis3DDisplayRange(_chartId, lo, hi)
				&& qIsFinite(lo[axis]) && qIsFinite(hi[axis]) && hi[axis] > lo[axis])
			{
				_stepLo = lo[axis];
				_stepHi = hi[axis];
				//格数=范围/增量向上取整（相对容差吸收除法噪声，如 10/0.1）：末格不足
				//一格时位置钳在上限，保证滑条两端恰为上下限；超出封顶则每格距离变
				//粗为 范围/封顶格数
				const double ratio = (_stepHi - _stepLo) / reqInc;
				qint64 steps = 0;
				if (ratio > double(kStepCap))
				{
					steps = kStepCap;
					_stepInc = (_stepHi - _stepLo) / double(kStepCap);
				}
				else
				{
					steps = qMax<qint64>(1, static_cast<qint64>(std::ceil(ratio * (1.0 - 1e-9))));
					_stepInc = reqInc;
				}
				_stepSlider->setRange(0, static_cast<int>(steps));
				_stepRangeOk = true;
			}
			else
			{
				_stepSlider->setRange(0, 1);
				_stepSlider->setToolTip(hasDatum
					? QStringLiteral("无可用数据范围：当前三维图没有可见的曲线数据，无法统计基准面移动的上下限（坐标仍可在上方坐标框手填）")
					: QStringLiteral("勾选一个基准面后，可拖动滑条沿其法向方向移动"));
			}
		}
		if (!_stepRangeOk)
		{
			_stepSlider->setValue(0);
			return;
		}
		//滑块摆到基准面现位最近格（越界钳到端点格，位置本身不动）
		const double coords[3] = { n->datumPlane3D.posX, n->datumPlane3D.posY,
			n->datumPlane3D.posZ };
		const double pos = qIsFinite(coords[axis]) ? coords[axis] : 0.0;
		//（恰在上下限的现位直接落端点格，不因取整差一格）
		qint64 index = 0;
		if (pos >= _stepHi)
			index = qint64(_stepSlider->maximum());
		else if (pos > _stepLo)
			index = qBound<qint64>(0, qRound64((pos - _stepLo) / _stepInc),
				qint64(_stepSlider->maximum()));
		_stepSlider->setValue(static_cast<int>(index));
		//tooltip 实时报位置与刻度（越界注明）
		QString tip = QStringLiteral(
			"拖动沿法向方向移动基准面（方向键单格步进）\n位置：%1 = %2\n范围 %3 ~ %4，每格 %5")
			.arg(QChar('X' + axis)).arg(pos, 0, 'g', 8).arg(_stepLo, 0, 'g', 8)
			.arg(_stepHi, 0, 'g', 8).arg(_stepInc, 0, 'g', 8);
		if (pos < _stepLo || pos > _stepHi)
			tip += QStringLiteral("\n当前位置超出滑条范围，滑块停在最近的端点");
		_stepSlider->setToolTip(tip);
	}

	void mDatum3DPage::onStepSliderMoved(int value)
	{
		//绝对刻度：第 value 格=下限+value×格距（rebuildStepScale 回显的互逆）
		if (_syncing || !_stepRangeOk)
			return;
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		const int datumId = checkedDatumId();
		const CurveNode* n = (datumId > 0) ? doc->node(datumId) : nullptr;
		if (!n || n->type != CurveNodeType::DatumPlane3D)
			return;
		//只写法向轴对应坐标（参考平面渲染只消费该坐标，另两轴字段不动）
		static const char* const posKeys[3] = {
			CurveProp::kPosX, CurveProp::kPosY, CurveProp::kPosZ };
		const int axis = qBound(0, n->datumPlane3D.normalAxis, 2);
		const double coords[3] = { n->datumPlane3D.posX, n->datumPlane3D.posY,
			n->datumPlane3D.posZ };
		const double cur = qIsFinite(coords[axis]) ? coords[axis] : 0.0;
		const double next = qBound(_stepLo,
			roundStepValue(_stepLo + value * _stepInc), _stepHi);
		if (next == cur)
			return;   //端点处继续步进/现位已在该格=无位移零提交
		//拖拽中的首格实际提交才开宏：原地点击/全程无位移的拖拽不留空宏
		if (_stepDragging && !_stepDragMacro)
		{
			_stepDragMacro = true;
			mCurveDocController::getInstance()->undoStack()->beginMacro(QStringLiteral("移动基准面"));
		}
		mCurveDocController::getInstance()->setNodeProperty(datumId, posKeys[axis], next);
	}

	void mDatum3DPage::endStepDrag()
	{
		_stepDragging = false;
		//拖拽宏收口（首格实际提交才开过宏，见 onStepSliderMoved）
		if (_stepDragMacro)
		{
			_stepDragMacro = false;
			mCurveDocController::getInstance()->undoStack()->endMacro();
		}
	}

	void mDatum3DPage::addDatum()
	{
		if (_syncing || _chartId <= 0)
			return;
		mCurveDocController* controller = mCurveDocController::getInstance();
		//R60 单选口径：宏内含"取消旧勾+勾选新项"两写（addDatumPlane3D 内层宏
		//"新建基准面"并入顶层，一次 Ctrl+Z 整体撤销）。旧勾选锚先取（宏内
		//addDatumPlane3D 落新节点后勾选锚即漂移，不能再用 checkedDatumId 找旧项）
		const int prevId = checkedDatumId();
		controller->undoStack()->beginMacro(QStringLiteral("新建基准面"));
		const int newId = controller->addDatumPlane3D(_chartId);
		if (newId > 0)
		{
			if (prevId > 0 && prevId != newId)
				controller->setNodeProperty(prevId, CurveProp::kVisible, false);
			controller->setNodeProperty(newId, CurveProp::kVisible, true);
		}
		controller->undoStack()->endMacro();
		if (newId <= 0)
			return;
		//宏期间的全局监听刷新按勾选锚收敛（新项勾选=末个 kVisible=true），
		//此处显式选中新项兜底（refreshList 已锚定 currentRow，幂等）
		refreshList();
		const int row = _datumIds.indexOf(newId);
		if (row >= 0)
			_datumList->setCurrentRow(row);
	}

	void mDatum3DPage::copyCurrent()
	{
		if (_syncing)
			return;
		const int srcId = checkedDatumId();
		if (srcId <= 0 || _chartId <= 0)
			return;
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		const CurveNode* src = doc->node(srcId);
		if (!src || src->type != CurveNodeType::DatumPlane3D)
			return;   //绑定异常形态防御
		mCurveDocController* controller = mCurveDocController::getInstance();
		//R60 单选口径：宏"复制基准面"包 新节点+逐键克隆+取消旧勾+勾选新项
		//（嵌套宏并入顶层，一次 Ctrl+Z 整体撤销）；旧勾选锚先取（同 addDatum）
		const int prevId = checkedDatumId();
		controller->undoStack()->beginMacro(QStringLiteral("复制基准面"));
		const int newId = controller->addDatumPlane3D(_chartId);
		if (newId > 0)
		{
			controller->setNodeProperty(newId, CurveProp::kVisible, src->datumPlane3D.visible);
			controller->setNodeProperty(newId, CurveProp::kColor, src->datumPlane3D.color);
			controller->setNodeProperty(newId, CurveProp::kText, src->datumPlane3D.text);
			controller->setNodeProperty(newId, CurveProp::kLabelPos, src->datumPlane3D.labelPos);
			controller->setNodeProperty(newId, CurveProp::kPosX, src->datumPlane3D.posX);
			controller->setNodeProperty(newId, CurveProp::kPosY, src->datumPlane3D.posY);
			controller->setNodeProperty(newId, CurveProp::kPosZ, src->datumPlane3D.posZ);
			controller->setNodeProperty(newId, CurveProp::kDatumType, src->datumPlane3D.type);
			controller->setNodeProperty(newId, CurveProp::kNormalAxis, src->datumPlane3D.normalAxis);
			controller->setNodeProperty(newId, CurveProp::kDatumOpacity, src->datumPlane3D.opacity);
			controller->setNodeProperty(newId, CurveProp::kReverseClip, src->datumPlane3D.reverseClip);
			//取消旧勾+勾选新项（克隆可见态随源后显式改判：源未勾选时此两写
			//照常成立，复制后勾选新项）
			if (prevId > 0 && prevId != newId)
				controller->setNodeProperty(prevId, CurveProp::kVisible, false);
			controller->setNodeProperty(newId, CurveProp::kVisible, true);
		}
		controller->undoStack()->endMacro();
		if (newId > 0)
		{
			//插后选中（选中新项+属性行回显；宏期间的全局监听刷新按勾选锚收敛）
			refreshList();
			const int row = _datumIds.indexOf(newId);
			if (row >= 0)
				_datumList->setCurrentRow(row);
		}
	}

	void mDatum3DPage::deleteCurrent()
	{
		if (_syncing)
			return;
		//删除对象=当前勾选基准（R60 口径）；removeNode=命令栈单命令可撤销
		//（树右键"删除基准面"同 API）。删勾选项后无 kVisible=true 节点→全不勾
		//（属组禁用/创建组启停经全局监听 refreshAll 收敛）
		const int datumId = checkedDatumId();
		if (datumId <= 0)
			return;
		mCurveDocController::getInstance()->removeNode(datumId);
	}

	void mDatum3DPage::refreshAll()
	{
		_syncing = true;
		refreshList();
		refreshProps();
		refreshCreateGroup();
		_syncing = false;
	}

	void mDatum3DPage::refreshList()
	{
		CurveDocument* doc = mCurveDocController::getInstance()->document();

		//树序全部 DatumPlane3D 子节点重建（全程阻塞信号：itemChanged 在回填
		//期间不得触发提交）
		_datumIds.clear();
		if (_chartId > 0)
		{
			for (int childId : doc->childNodeIds(_chartId))
			{
				const CurveNode* c = doc->node(childId);
				if (c && c->type == CurveNodeType::DatumPlane3D)
					_datumIds.append(childId);
			}
		}
		//单选回显锚=文档"最后一个 kVisible=true"（R60：勾选互斥仅页面层强制，
		//手工改出多勾选中途态时只回显一个勾，不崩不误提交）
		int checkedId = -1;
		for (int id : _datumIds)
		{
			const CurveNode* c = doc->node(id);
			if (c && c->type == CurveNodeType::DatumPlane3D && c->datumPlane3D.visible)
				checkedId = id;
		}
		{
			const QSignalBlocker blocker(_datumList);
			_datumList->clear();
			int checkedRow = -1;
			for (int id : _datumIds)
			{
				const CurveNode* c = doc->node(id);
				if (!c)
					continue;
				QListWidgetItem* item = new QListWidgetItem(c->name, _datumList);
				item->setData(Qt::UserRole, id);
				item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
				item->setCheckState(id == checkedId ? Qt::Checked : Qt::Unchecked);
				if (id == checkedId)
					checkedRow = _datumList->count() - 1;
			}
			//勾选即选中：选中行无条件跟随勾选项（全不勾=清空选中，属组禁用见
			//refreshProps；不再保留"上次选中行"独立状态）
			_datumList->setCurrentRow(checkedRow);
		}
		//列表启停随绑定图表（无绑定=禁用；有图表无基准=可用空列表合法）

		//按钮启停：新增=有绑定图表（addDatumPlane3D 内再守卫 chartType）；复制/
		//删除=有勾选基准；图表无效全禁用（删除兜底不崩溃）
		const bool hasChart = _chartId > 0 && doc->node(_chartId) != nullptr;
		_datumList->setEnabled(hasChart);
		_addBtn->setEnabled(hasChart);
		const bool hasDatum = checkedId > 0 && doc->node(checkedId) != nullptr;
		_copyBtn->setEnabled(hasDatum);
		_delBtn->setEnabled(hasDatum);
	}

	void mDatum3DPage::refreshProps()
	{
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		//回显目标=当前勾选基准（R60 勾选即选中；无勾选整组禁用）
		const int datumId = checkedDatumId();
		const CurveNode* n = (datumId > 0) ? doc->node(datumId) : nullptr;
		const bool hasDatum = n != nullptr && n->type == CurveNodeType::DatumPlane3D;

		//生效行回显全程阻塞信号（R30 教训：回显触发提交=毒化模型）。所有属性行
		//先查勾选节点 nodeProperty（节点属性变化——非本页提交来源也一致——经
		//全局监听进入本路径重载）。移动增量值框无模型值可回填；滑条经紧随其后
		//的 rebuildStepScale 按显示范围与基准面现位重摆（阻塞信号，拖拽提交后
		//滑块仍在用户所放的那一格）；反向裁剪占位行不在回填路径；创建截面曲线
		//组启停另见 refreshCreateGroup（R60 翻活，有动态回填路径外的独立启停逻辑）
		const CurveNode* chart = (_chartId > 0) ? doc->node(_chartId) : nullptr;
		const bool hasChart = chart != nullptr && chart->type == CurveNodeType::Chart;
		_showCheck->setEnabled(hasChart);   //无绑定图表=总开关禁用（无消费目标）
		{
			const QSignalBlocker blockShow(_showCheck);
			const QSignalBlocker blockName(_nameEdit);
			const QSignalBlocker blockNormal(_normalCombo);
			const QSignalBlocker blockX(_posXSpin);
			const QSignalBlocker blockY(_posYSpin);
			const QSignalBlocker blockZ(_posZSpin);
			const QSignalBlocker blockText(_textEdit);
			const QSignalBlocker blockLabel(_labelPosCombo);
			const QSignalBlocker blockColor(_colorBtn);
			const QSignalBlocker blockOpacity(_opacitySpin);
			//显示基准=图表级键（父图表现值；图表无效保持控件原态不误写）
			if (hasChart)
				_showCheck->setChecked(chart->chart.datum3DVisible);
			if (hasDatum)
			{
				_nameEdit->setText(n->name);
				_normalCombo->setCurrentIndex(qBound(0, n->datumPlane3D.normalAxis, 2));
				//双精度回显带有限性防御（脏流 NaN 可穿透模型层 qBound，T41-2
				//评审建议④同源：非有限值回退出厂默认，模型值不动）
				const double px = n->datumPlane3D.posX;
				const double py = n->datumPlane3D.posY;
				const double pz = n->datumPlane3D.posZ;
				_posXSpin->setValue(qIsFinite(px) ? qBound(-999999.0, px, 999999.0) : 0.0);
				_posYSpin->setValue(qIsFinite(py) ? qBound(-999999.0, py, 999999.0) : 0.0);
				_posZSpin->setValue(qIsFinite(pz) ? qBound(-999999.0, pz, 999999.0) : 0.0);
				_textEdit->setText(n->datumPlane3D.text);
				_labelPosCombo->setCurrentIndex(qBound(0, n->datumPlane3D.labelPos, 8));
				_colorBtn->setColor(n->datumPlane3D.color);
				const double op = n->datumPlane3D.opacity;
				_opacitySpin->setValue(qIsFinite(op) ? qBound(0.0, op, 1.0) : 0.25);
			}
		}
		rebuildStepScale();   //滑条刻度与滑块位置（阻塞信号零提交）

		//名称框/属性行启停：无勾选基准整组禁用（名称框随勾选态）；类型下拉恒
		//可用（可用但变更零提交口径，不参与整组启停）
		const bool rowOk = hasDatum;
		_nameEdit->setEnabled(rowOk);
		_propFold->setRowEnabled(_normalCombo, rowOk);
		_propFold->setRowEnabled(_posXSpin, rowOk);
		_propFold->setRowEnabled(_posYSpin, rowOk);
		_propFold->setRowEnabled(_posZSpin, rowOk);
		_propFold->setRowEnabled(_textEdit, rowOk);
		_propFold->setRowEnabled(_labelPosCombo, rowOk);
		_propFold->setRowEnabled(_colorBtn, rowOk);
		_propFold->setRowEnabled(_opacitySpin, rowOk);
		//移动增量值框+滑条：另需可用数据范围（三维图无可见曲线数据=统计不出
		//上下限，两行禁用，坐标框照常可手填）
		const bool stepOk = rowOk && _stepRangeOk;
		_propFold->setRowEnabled(_stepSpin, stepOk);
		_propFold->setRowEnabled(_stepSlider, stepOk);
	}

	bool mDatum3DPage::hasUsableSourceCurve() const
	{
		//创建组启用判据的可用曲线检查：本图表 kVisible=true 的 Curve 子节点
		//（树序）中——三维曲线（plot3dType=1）任意条（任意法向可求交）或网格
		//类（0 瀑布/2 曲面/3 柱状）任意条（R61 起网格法向 Z 等值线提取补齐，
		//三法向均可解析，判据退回类型级不再随法向分流——平面与数据无交/等值
		//线为空等数据级原因留创建时逐条警告，不在判据层预判）。隐藏曲线不参
		//与（需求拍板②）
		if (_chartId <= 0)
			return false;
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		for (int childId : doc->childNodeIds(_chartId))
		{
			const CurveNode* c = doc->node(childId);
			if (!c || c->type != CurveNodeType::Curve || !c->series.visible)
				continue;
			const int t = c->series.plot3dType;
			if (t == 1)
				return true;
			if (t == 0 || t == 2 || t == 3)
				return true;   //R61：法向 Z 等值线补齐，网格类三法向均计入可用
		}
		return false;
	}

	void mDatum3DPage::refreshCreateGroup()
	{
		//创建截面曲线组启停（R60 建、R61 判据放宽）：存在勾选基准 ∧ 存在可用
		//曲线（类型级判据见 hasUsableSourceCurve，R61 起不再随法向分流）——
		//否则整组禁用（含主钮）；图表删除兜底=禁用不崩（R41 列表兜底同款）。
		//下拉现值创建时读取，本函数只管启停（法向方向等属性变化经全局监听
		//refreshAll→本函数重判）
		CurveDocument* doc = mCurveDocController::getInstance()->document();
		const int datumId = checkedDatumId();
		const CurveNode* d = (datumId > 0) ? doc->node(datumId) : nullptr;
		const bool groupOn = d != nullptr && d->type == CurveNodeType::DatumPlane3D
			&& hasUsableSourceCurve();
		_xAxisCombo->setEnabled(groupOn);
		_yAxisCombo->setEnabled(groupOn);
		_windowCombo->setEnabled(groupOn);
		_createBtn->setEnabled(groupOn);
		_createFold->setRowEnabled(_xAxisCombo, groupOn);
		_createFold->setRowEnabled(_yAxisCombo, groupOn);
		_createFold->setRowEnabled(_windowCombo, groupOn);
	}

	void mDatum3DPage::createSectionCurves()
	{
		if (_syncing || _chartId <= 0)
			return;
		mCurveDocController* controller = mCurveDocController::getInstance();
		CurveDocument* doc = controller->document();
		//勾选基准（钮可用即有勾选，防御形态照查）→平面=法向轴+该轴坐标
		const int datumId = checkedDatumId();
		const CurveNode* datum = (datumId > 0) ? doc->node(datumId) : nullptr;
		if (!datum || datum->type != CurveNodeType::DatumPlane3D)
			return;
		const int normalAxis = qBound(0, datum->datumPlane3D.normalAxis, 2);
		const double pos = (normalAxis == 0) ? datum->datumPlane3D.posX
			: (normalAxis == 1) ? datum->datumPlane3D.posY : datum->datumPlane3D.posZ;
		//轴映射（0=X/1=Y/2=Z；默认 X/Z=设计稿口径）与窗口模式（0=当前窗口/
		//1=新建窗口），变更即生效——创建时读取现值
		const int xAxis = qBound(0, _xAxisCombo->currentIndex(), 2);
		const int yAxis = qBound(0, _yAxisCombo->currentIndex(), 2);
		const int windowMode = qBound(0, _windowCombo->currentIndex(), 1);
		//逐源曲线预解析（不写文档）：kVisible=true 的 Curve 子节点树序——
		//三维曲线（plot3dType=1）→intersectCurvePlane 逐段线性插值求交（任意
		//法向），网格类（0/2/3）→法向 X/Y assembleGridSlice 最近列/行切片
		//（装配后末段已接贪心链，T61-1 口径）／法向 Z extractContourPoints
		//等值线散点+chainPointsByColumnScan X 主序链（R64，R61 贪心链在本路径退役，T60-1"法向 Z 跳过"
		//分支退役，不可用记因不阻断他条）
		struct PendingCurve
		{
			int sourceCurveId = -1;      //源曲线节点 id（截面曲线同名，R23 重名允许）
			QVector<double> axis[3];     //截面三数组（0=X/1=Y/2=Z，按横/纵下拉取分量）
		};
		QVector<PendingCurve> pending;
		QStringList unavail;   //不可用条目"名:原因"（全不可用警告框注明原因）
		for (int childId : doc->childNodeIds(_chartId))
		{
			const CurveNode* c = doc->node(childId);
			if (!c || c->type != CurveNodeType::Curve || !c->series.visible)
				continue;   //隐藏曲线不参与（需求拍板②）
			PendingCurve pc;
			pc.sourceCurveId = childId;
			bool ok = false;
			QString reason;
			if (c->series.plot3dType == 1)
			{
				//可用判据=交点数≥1（mDatumSectionCore 口径；NaN 断口段跳过）
				mDatumSectionCore::intersectCurvePlane(c->series.xData, c->series.yData,
					c->series.zData, normalAxis, pos,
					pc.axis[0], pc.axis[1], pc.axis[2]);
				ok = !pc.axis[0].isEmpty();
				if (!ok)
					reason = QStringLiteral("与基准面无交点");
			}
			else if (normalAxis == 2)
			{
				//网格法向 Z（水平面）等值线切割（R61 补齐，对齐 HG：峰顶下方
				//切出完整菱形环、靠近峰顶/网格边缘切出不完整弧，marching
				//squares 散点口径）：extractContourPoints 产散点（完整环与
				//边界弧同为散点，z=pos 恒基准面上）→chainPointsByColumnScan
				//X 主序链完（R64：X 升序为主键、同 X 内 Y 升序，对标 HG Y-X
				//图逐列竖线；R61 贪心链在本路径退役）。可用判据=散点数≥1
				//（交点口径同款）；空=等值线为空（平面高于峰顶/低于谷底/全
				//NaN 断口）记真实原因不阻断他条。注意链 API 入出参禁别名
				//（clear 语义），经临时数组中转
				mDatumSectionCore::extractContourPoints(c->series.plot3dType,
					c->series.plot3dRows, c->series.plot3dCols,
					c->series.xData, c->series.yData, c->series.zData, pos,
					pc.axis[0], pc.axis[1], pc.axis[2]);
				if (pc.axis[0].isEmpty())
				{
					ok = false;
					reason = QStringLiteral("等值线为空");
				}
				else
				{
					QVector<double> chX, chY, chZ;
					mDatumSectionCore::chainPointsByColumnScan(pc.axis[0],
						pc.axis[1], pc.axis[2], chX, chY, chZ);
					pc.axis[0] = chX;
					pc.axis[1] = chY;
					pc.axis[2] = chZ;
					ok = true;
				}
			}
			else
			{
				//网格类切片（法向 X/Y 最近列/行装配，装配后末段已接贪心链
				//——T61-1 口径；失败=网格数据无效/无可用列行，中文 errMsg）
				ok = mDatumSectionCore::assembleGridSlice(c->series.plot3dType,
					normalAxis, pos, c->series.plot3dRows, c->series.plot3dCols,
					c->series.xData, c->series.yData, c->series.zData,
					pc.axis[0], pc.axis[1], pc.axis[2], &reason);
			}
			if (!ok)
			{
				unavail.append(QStringLiteral("%1：%2").arg(c->name, reason));
				continue;   //不可用条目跳过
			}
			pending.append(pc);
		}
		if (pending.isEmpty())
		{
			//全部源曲线均不可用→警告框零副作用（不建任何图表/曲线）
			QString msg = QStringLiteral("基准面（%1=%2）无法从任何可见曲线解析出截面数据，未创建任何曲线。")
				.arg(QChar('X' + normalAxis))
				.arg(pos, 0, 'f', 4);
			if (!unavail.isEmpty())
				msg += QStringLiteral("\n%1").arg(unavail.join(QStringLiteral("\n")));
			QMessageBox::warning(this, QStringLiteral("创建截面曲线"), msg);
			return;
		}
		//落点页守卫（当前窗口=当前图父页；异常形态零副作用返回）
		const int pageId = doc->parentNodeId(_chartId);
		if (!doc->node(pageId) || doc->nodeType(pageId) != CurveNodeType::Page)
			return;
		//视口图表名「截面 <法向轴>=<值>」'f',4（kName 命令入栈，工厂 kName
		//分支联动卡片重标题）
		const QString chartName = QStringLiteral("截面 %1=%2")
			.arg(QChar('X' + normalAxis))
			.arg(pos, 0, 'f', 4);
		//宏「创建截面曲线」包整批：addChart/addCurve 各自入栈，一次 Ctrl+Z
		//整体撤销；截面数据 setSeriesData 直写不进命令栈——随节点存亡（撤销
		//删节点数据随亡，与 pch 导入同口径）
		controller->undoStack()->beginMacro(QStringLiteral("创建截面曲线"));
		//当前窗口=当前图父页 addChart 一次；新建窗口=addPage 新页后 addChart
		//一次（先例 mCreate3DPlotDlg）；均整批并入一个视口（需求拍板④）
		int targetPageId = pageId;
		if (windowMode == 1)
			targetPageId = controller->addPage();
		const int newChartId = (targetPageId > 0) ? controller->addChart(targetPageId) : -1;
		if (newChartId > 0)
		{
			controller->setNodeProperty(newChartId, CurveProp::kName, chartName);
			for (const PendingCurve& pc : pending)
			{
				const CurveNode* src = doc->node(pc.sourceCurveId);
				if (!src)
					continue;   //源曲线异常防御（宏内不崩溃）
				//截面曲线名=源曲线名（R23 重名允许）；数据=按横/纵下拉取截面
				//三数组对应分量（三维曲线交点按源曲线出现序连线、逐源曲线各自
				//连线不互连——R60 拍板③维持；网格点序=贪心最近邻链单链链完
				//——R61 拍板③，链在预解析段已接）
				const int curveId = controller->addCurve(newChartId, src->name);
				if (curveId <= 0)
					continue;
				controller->setSeriesData(curveId, pc.axis[xAxis], pc.axis[yAxis]);
			}
		}
		controller->undoStack()->endMacro();
		//创建后无 setCurrentNodeId（导航归页面，R41 新增基准面同款）
	}
}
