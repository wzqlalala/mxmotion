#include "mNVHDisplayOptionsDlg.h"

#include "mDlgGeometry.h"   //PostCurve::DlgGeom（本次运行内几何记忆）

#include "CurveWidgets/mCurveEditorWidgets.h"   //PostCurve::createCurveSciDoubleSpin（dB 参考值家族件）
#include "UiMetrics.h"      //MxFunctions::UiMetrics::zoneRadius（主钮圆角档）
#include "UiPalette.h"      //MxFunctions::UiPalette 语义槽（主钮取色三主题各自成立）
#include <qt_windows.h>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFont>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace PostWindow
{
	namespace
	{
		/*
		* 主按钮形态（蓝底白字圆角 4）：照抄 mFramelessMessageBox::makePrimaryButton
		* 家族先例——取色全走 UiPalette 语义槽，三主题各自成立；hover/pressed 原型
		* 未画按应用先例（primary 提亮/动作色压暗）。mxBtnNoTheme=ThemeManager 按钮
		* 分支豁免约定，运行时主题重发不覆盖（ui-spec §1）
		*/
		void makePrimaryButton(QPushButton* primaryBtn)
		{
			primaryBtn->setProperty("mxBtnNoTheme", true);
			primaryBtn->setStyleSheet(QStringLiteral(
				"QPushButton { background:%1; color:%2; border:none; border-radius:%3px; }"
				"QPushButton:hover { background:%4; }"
				"QPushButton:pressed { background:%5; }")
				.arg(MxFunctions::UiPalette::primaryHex(), MxFunctions::UiPalette::onActionHex())
				.arg(MxFunctions::UiMetrics::zoneRadius())
				.arg(MxFunctions::UiPalette::primary().lighter(108).name())
				.arg(MxFunctions::UiPalette::actionHex()));
		}
	}

	mNVHDisplayOptionsDlg::mNVHDisplayOptionsDlg(NVHDisplayCtx ctx,
		const NVHContextScale& ctxScale, const NVHDisplayOptions& common,
		bool barComplexProjected, bool polarChainLinked, QWidget* parent,
		const NVHContextWeighting* ctxWeighting)
		: MechMainWindow::mFramelessDialog(parent)
	{
		setWindowTitle(QStringLiteral("显示选项"));

		//白卡弹窗族标题栏（原型 02 实测与转换设置形态同档：带高 62、logo 14×16
		//左缘 20 紧排、标题 13px/600、仅✗关闭钮、无标题栏下分隔线；常数与接线
		//照 mFramelessMessageBox 原型形态块，mxBtnNoTheme 豁免约定见各控件）
		setWindowIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/logo.png")));
		setTitleBarSeparatorVisible(false);
		setTitleBarCloseOnly(true);
		setTitleBarHeight(62);
		setTitleBarIconSize(QSize(14, 16));
		setTitleBarFont(13, 600);
		setTitleBarLayoutCompact(20, 5);
		setTitleBarDialogFlatClose(true);

		//工作副本：确定才回写（取消不改变已存设置，spec）
		_ctxScale = ctxScale;
		_common = common;
		_ctx = ctx;
		_barProjected = barComplexProjected;   //柱状语境复数分量态（design D4）
		_polarLinked = polarChainLinked;       //极坐标特征归属（模态 false 静态、面板 true 运行时联动）
		_ctxWeighting = ctxWeighting;          //语境计权通道（design D12 裁定①；nullptr=模态公共行路径）
		buildUi();
		//原型 02 整窗 480×493（标题带 62 + 内容 429）。注意：可缩放白卡弹窗
		//真机可见卡=编程尺寸+16×39（Qt 建窗按"客户区+原生框"预留、WM_NCCALCSIZE
		//清零后膨胀奉为正统——FramelessWindowHelper 首帧对齐注释在案，家族可缩放
		//档同款，如首选项 800×600 显示 816×639），本框真机即 496×532
		resize(480, 493);
		PostCurve::DlgGeom::bind(this, "NVHDisplayOptionsDlg",
			PostCurve::DlgGeom::Mode::Geometry);
	}

	void mNVHDisplayOptionsDlg::onAccept()
	{
		//控件态 -> 工作副本（spec：确定应用到后续生成）；柱状语境显示行置灰
		//留空=本语境无该行语义，公共 displayPhase 保持原值不回写（2026-11-20
		//裁定——空索引直写会把共享相位态洗成 false，2D/极坐标已产形态被牵连）
		if (_ctx != NVHCtx_ShowBar)
			_common.displayPhase = (_dispCombo->currentIndex() == 1);
		if (_scaleLogRadio->isChecked())
			_ctxScale.scale = NVHScale_Log;
		else if (_scalePercentRadio->isChecked())
			_ctxScale.scale = NVHScale_PercentPlot;
		else if (_scaleDb10Radio->isChecked())
			_ctxScale.scale = NVHScale_dB10;
		else if (_scaleDb20Radio->isChecked())
			_ctxScale.scale = NVHScale_dB20;
		else
			_ctxScale.scale = NVHScale_Linear;
		//dB 参考值：科学计数框范围内恒正（1e-12~1e9 家族口径），value() 直取——
		//非法键入 spinbox 自行保持原值（与旧"非法/空串保留原值"语义等价）
		_ctxScale.db10Ref = _db10RefSpin->value();
		_ctxScale.db20Ref = _db20RefSpin->value();
		//加权通道分叉（design D12 裁定①，2026-11-20 用户裁定）：面板语境
		//（通道非空）写语境副本 _ctxWeightingResult 供外壳取出，公共行计权
		//字段不随本语境确定改写（防洗共享态）；「设为全局」只落标记，把当档
		//值同步到五语境+公共行的动作由面板外壳 onDisplayOptions 消费标记执行。
		//模态（通道空）原样写公共行，行为字节不变
		const NVHContextWeighting writeBack{ _weightCheck->isChecked(),
			_weightCombo->currentIndex() + 1 };
		if (_ctxWeighting)
			_ctxWeightingResult = writeBack;
		else
		{
			_common.weightingOn = writeBack.on;
			_common.weightMode = writeBack.mode;
		}
		_common.weightingGlobal = _weightGlobalCheck->isChecked();
		_common.unitsOn = _unitsCheck->isChecked();
		_common.unitTime = _timeCombo->currentIndex();
		_common.unitLength = _lengthCombo->currentIndex();
		_common.unitForce = _forceCombo->currentIndex();
		//绘图布局下拉直映 layout（0 当前视图页新窗口/1 当前激活窗口/2 新视图页，
		//与 NVHDisplayOptions::layout 口径一致）
		_common.layout = _layoutCombo->currentIndex();
		_common.layoutGlobal = _layoutGlobalCheck->isChecked();
		accept();
	}

	void mNVHDisplayOptionsDlg::buildUi()
	{
		//行结构（原型 02 实测 480×493，折算 480×489；行控件统一高 24——白卡
		//家族常数；主行距 18、缩放带节距 31=24+7、底钮行前气口 13）：显示行 /
		//缩放带（带级标题"缩放:"独立整行 + 五单选竖排，dB10/dB20 行内参考值
		//框）/ 加权行 / 单位行 / 绘图布局行 / 底钮行；标签与控件同排自然流排
		//（原型控件左缘 56/90/132/80，非固定标签列），行内 spacing 12 承担缝差
		auto* lay = new QVBoxLayout(this);
		lay->setContentsMargins(20, 10, 20, 20);
		lay->setSpacing(18);

		//—— 行1 显示：原型=下拉框 184×24（旧两单选撤销）；两态随图表类型联动
		//（2D=相位形态；极坐标=首尾相接，读值同为 displayPhase）；柱状语境
		//整行置灰留空（2026-11-20 用户裁定=袋内语境原型 04"显示"行实态：combo
		//空+灰、标签正常——相位两态对柱状产出无消费语义，公共 displayPhase
		//不随本语境确定改写，onAccept 跳过回写） ——
		//语境判据（D2 规格表）：极坐标=仅 Linear；柱状=档集 {Linear,%Plot}；
		//加权置灰=柱状+极坐标两语境
		const bool polar = (_ctx == NVHCtx_ShowPolar);
		const bool bar = (_ctx == NVHCtx_ShowBar);
		auto* dispRow = new QHBoxLayout();
		dispRow->setSpacing(12);
		auto* dispLabel = new QLabel(QStringLiteral("显示"));
		_dispCombo = new QComboBox();
		if (bar)
		{
			//柱状语境：不填两态、保持空索引置灰（原型 04 形态；不插 item 即
			//空呈现，勿用 setCurrentIndex(-1) 伪装——无档可回显）
			_dispCombo->setEnabled(false);
		}
		else
		{
			_dispCombo->insertItem(0, polar ? QStringLiteral("非首尾相接")
				: QStringLiteral("不显示相位"));
			_dispCombo->insertItem(1, polar ? QStringLiteral("首尾相接")
				: QStringLiteral("显示相位"));
			_dispCombo->setCurrentIndex(_common.displayPhase ? 1 : 0);
		}
		_dispCombo->setFixedSize(184, 24);
		dispRow->addWidget(dispLabel);
		dispRow->addWidget(_dispCombo);
		dispRow->addStretch(1);
		lay->addLayout(dispRow);

		//—— 行2 缩放：带级标题"缩放:"独立整行 + 五单选竖排（原型节距 31=24+7），
		//dB10/dB20 行内参考值框 151×24（原型左缘 rel 89=20+50+19）；极坐标语境
		//后四档置灰仅 Linear 可选（spec 置灰语义） ——
		auto* scaleBand = new QVBoxLayout();
		scaleBand->setSpacing(7);

		auto* scaleLabel = new QLabel(QStringLiteral("缩放："));
		scaleLabel->setFixedHeight(24);
		scaleBand->addWidget(scaleLabel);
		_scaleLinearRadio = new QRadioButton(QStringLiteral("Linear"));
		_scaleLinearRadio->setFixedHeight(24);
		_scaleLogRadio = new QRadioButton(QStringLiteral("Logarithmic"));
		_scaleLogRadio->setFixedHeight(24);
		_scalePercentRadio = new QRadioButton(QStringLiteral("% Plot"));
		_scalePercentRadio->setFixedHeight(24);
		_scaleDb10Radio = new QRadioButton(QStringLiteral("dB10"));
		_scaleDb10Radio->setFixedHeight(24);
		_scaleDb20Radio = new QRadioButton(QStringLiteral("dB20"));
		_scaleDb20Radio->setFixedHeight(24);
		_scaleGroup = new QButtonGroup(this);
		for (QRadioButton* radio : { _scaleLinearRadio, _scaleLogRadio,
			_scalePercentRadio, _scaleDb10Radio, _scaleDb20Radio })
		{
			_scaleGroup->addButton(radio);
		}
		//dB 参考值框初值=语境回显值 setValue 直带（design D4：不再硬编码 1.0——
		//模态语境存量 1.0 回显如旧，面板外壳构造期置定后随语境回显；2026-11-11
		//"建框必须回显"修复语义）；displayDecimals=1 整数形态一位小数呈现（与
		//NVHContextScale 轴后缀的 Ref 文本共用 curveSciRefText 一条规则；极小
		//值走工程记法分支——2026-11-23 用户裁定字面口径"20e-12"，2e-11 不再
		//规范化最简形态显示）。
		//2026-11-23 实锤修复：工厂第 4 参是 singleStep 非初值，原写法把语境值
		//传进 step 且创建后从未 setValue——框恒显钳制最小值 1e-12、确定重开
		//回显丢失（真机"默认 1e-12/改动未生效"两象同根）
		_db10RefSpin = PostCurve::createCurveSciDoubleSpin(1, 1e-12, 1e9,
			1.0, this);
		_db10RefSpin->setValue(_ctxScale.db10Ref);
		_db10RefSpin->setFixedSize(151, 24);
		auto* db10Row = new QHBoxLayout();
		db10Row->setSpacing(18);
		db10Row->addWidget(_scaleDb10Radio);
		db10Row->addWidget(_db10RefSpin);
		db10Row->addStretch(1);
		_db20RefSpin = PostCurve::createCurveSciDoubleSpin(1, 1e-12, 1e9,
			1.0, this);
		_db20RefSpin->setValue(_ctxScale.db20Ref);
		_db20RefSpin->setFixedSize(151, 24);
		auto* db20Row = new QHBoxLayout();
		db20Row->setSpacing(18);
		db20Row->addWidget(_scaleDb20Radio);
		db20Row->addWidget(_db20RefSpin);
		db20Row->addStretch(1);
		scaleBand->addWidget(_scaleLinearRadio);
		scaleBand->addWidget(_scaleLogRadio);
		scaleBand->addWidget(_scalePercentRadio);
		scaleBand->addLayout(db10Row);
		scaleBand->addLayout(db20Row);
		const auto echoScale = [&]()
		{
			//语境存量档原样回显（context-display-options-state：折算删除——
			//每语境存量恒在域内）
			switch (_ctxScale.scale)
			{
			case NVHScale_Log:          _scaleLogRadio->setChecked(true); break;
			case NVHScale_PercentPlot:  _scalePercentRadio->setChecked(true); break;
			case NVHScale_dB10:         _scaleDb10Radio->setChecked(true); break;
			case NVHScale_dB20:         _scaleDb20Radio->setChecked(true); break;
			default:                    _scaleLinearRadio->setChecked(true); break;
			}
		};
		echoScale();
		if (polar)
		{
			if (_polarLinked)
			{
				//面板版（design D4/D12 落地）：运行时置灰随"首尾相接"下拉联动
				//（updatePolarGating 重算使能集/失能回落/加权行可用性）——此
				//处只建联动，初算统一在 buildUi 末尾（行构建顺序=缩放带先于
				//加权行，加权行控件彼时未建）
				connect(_dispCombo,
					QOverload<int>::of(&QComboBox::currentIndexChanged),
					this, &mNVHDisplayOptionsDlg::updatePolarGating);
			}
			else
			{
				//模态静态置灰：仅 Linear 可选（design 69 维持；参考值框随行可
				//用性在下方向步设定——design D30③）
				_scaleLogRadio->setEnabled(false);
				_scalePercentRadio->setEnabled(false);
				_scaleDb10Radio->setEnabled(false);
				_scaleDb20Radio->setEnabled(false);
			}
		}
		else if (bar)
		{
			//柱状缩放档集随复数分量两态（design D4 参数化，add-panel-contribution-
			//analysis R4 改齐）：投影态 {Linear,%Plot}——Log/dB10/dB20 置灰（原
			//D12 静态形态）；幅值态 {Linear,Log,dB10,dB20}——%Plot 投影专属置灰。
			//面板侧存量档越集已按 D4 重置规则归位，回显档恒在使能集内
			if (_barProjected) {
				_scaleLogRadio->setEnabled(false);
				_scaleDb10Radio->setEnabled(false);
				_scaleDb20Radio->setEnabled(false);
			} else {
				_scalePercentRadio->setEnabled(false);
			}
		}
		//dB 参考值框可用性=所在行单选钮可用性（build 期一次设定，不随选中态
		//切换——大图 01/02/08 与极坐标原型四图一致形态，design D30③；未绑定
		//语境与 2D 语境全行可用=恒可编辑）
		_db10RefSpin->setEnabled(_scaleDb10Radio->isEnabled());
		_db20RefSpin->setEnabled(_scaleDb20Radio->isEnabled());
		lay->addLayout(scaleBand);

		//—— 行3 加权：原型=勾选框自带行首文案（无独立标签），A/B/C/U 下拉
		//282×24（原型实测宽），设为全局右贴内容区右缘 ——
		auto* weightRow = new QHBoxLayout();
		weightRow->setSpacing(12);
		//回显源分叉（design D12 裁定①）：面板语境（通道非空）回显当语境计权
		//副本；模态（通道空）回显公共行
		const bool ctxWeight = (_ctxWeighting != nullptr);
		const bool weightOn = ctxWeight ? _ctxWeighting->on : _common.weightingOn;
		const int weightMode = ctxWeight ? _ctxWeighting->mode : _common.weightMode;
		_weightCheck = new QCheckBox(QStringLiteral("加权"));
		_weightCheck->setChecked(weightOn);
		_weightCombo = new QComboBox();
		_weightCombo->addItems({ QStringLiteral("A"), QStringLiteral("B"),
			QStringLiteral("C"), QStringLiteral("U") });
		_weightCombo->setFixedSize(282, 24);
		_weightCombo->setCurrentIndex(qBound(0, weightMode - 1, 3));
		_weightGlobalCheck = new QCheckBox(QStringLiteral("设为全局"));
		_weightGlobalCheck->setChecked(_common.weightingGlobal);
		//置灰集（2026-11-23 用户排查勘误：柱状置灰仅投影态，幅值态加权行使能
		//——回归矩阵 B 表幅值态特征只列 %Plot 置灰，袋内语境原型 04 系投影态
		//实拍 %Plot 选中+加权灰；极坐标=模态静态置灰 design D30②，面板版随
		//"首尾相接"下拉运行时联动 updatePolarGating 不在此列）：灰显=只读呈现，
		//回显值照常随确定回写（语境副本存储值仍生效，D12 裁定①）；极坐标
		//Linear 产出不消费计权（2026-11-16 原型逐字实证+用户裁定，渲染契约处
		//屏蔽），柱状幅值态 dB 产出消费计权（轴后缀字母段）；设为全局豁免
		//保持可用
		const bool weightLocked = (bar && _barProjected) || (polar && !_polarLinked);
		if (weightLocked)
		{
			//柱状/模态极坐标加权行置灰（2026-11-13 用户下发极坐标原型+大图 02
			//一致画灰，用户裁定跟原型——design D30②）：灰显=只读呈现，回显值
			//照常随确定回写（面板柱状=语境副本存储值仍生效，D12 裁定①）；极
			//坐标 Linear 产出不消费计权（2026-11-16 原型逐字实证+用户裁定，渲
			//染契约处屏蔽），柱状维持原语义；设为全局豁免保持可用。面板极坐标
			//不在此列——随"首尾相接"下拉运行时联动（updatePolarGating）
			_weightCheck->setEnabled(false);
			_weightCombo->setEnabled(false);
		}
		weightRow->addWidget(_weightCheck);
		weightRow->addWidget(_weightCombo);
		weightRow->addStretch(1);
		weightRow->addWidget(_weightGlobalCheck);
		lay->addLayout(weightRow);

		//—— 行4 单位：原型=勾选框"单位:"行首（原"标签+勾选框"双文案撤销），
		//时间/长度/力三下拉 72/72/84×24（一期仅存档，换算语义随真机复核） ——
		auto* unitsRow = new QHBoxLayout();
		unitsRow->setSpacing(12);
		_unitsCheck = new QCheckBox(QStringLiteral("单位："));
		_unitsCheck->setChecked(_common.unitsOn);
		unitsRow->addWidget(_unitsCheck);
		const auto addUnitCombo = [&unitsRow](QComboBox** combo,
			const QString& label, const QStringList& items, int w)
		{
			auto* lab = new QLabel(label);
			unitsRow->addWidget(lab);
			*combo = new QComboBox();
			(*combo)->addItems(items);
			(*combo)->setFixedSize(w, 24);   //行控件统一高 24（白卡家族常数）
			unitsRow->addWidget(*combo);
		};
		addUnitCombo(&_timeCombo, QStringLiteral("时间"),
			{ QStringLiteral("s"), QStringLiteral("ms") }, 72);
		addUnitCombo(&_lengthCombo, QStringLiteral("长度"),
			{ QStringLiteral("mm"), QStringLiteral("m") }, 72);
		addUnitCombo(&_forceCombo, QStringLiteral("力"),
			{ QStringLiteral("N"), QStringLiteral("kN") }, 84);
		_timeCombo->setCurrentIndex(_common.unitTime);
		_lengthCombo->setCurrentIndex(_common.unitLength);
		_forceCombo->setCurrentIndex(_common.unitForce);
		unitsRow->addStretch(1);
		lay->addLayout(unitsRow);

		//—— 行5 绘图布局：原型=下拉框 292×24（旧三单选撤销），设为全局右贴
		//内容区右缘；下拉直映 layout 0/1/2 与 NVHDisplayOptions 口径一致 ——
		auto* layoutRow = new QHBoxLayout();
		layoutRow->setSpacing(12);
		auto* layoutLabel = new QLabel(QStringLiteral("绘图布局"));
		_layoutCombo = new QComboBox();
		_layoutCombo->addItems({ QStringLiteral("在当前视图页上打开新窗口"),
			QStringLiteral("在当前激活的窗口打开"),
			QStringLiteral("在新视图页上打开新窗口") });
		_layoutCombo->setCurrentIndex(_common.layout);
		_layoutCombo->setFixedSize(292, 24);
		_layoutGlobalCheck = new QCheckBox(QStringLiteral("设为全局"));
		_layoutGlobalCheck->setChecked(_common.layoutGlobal);
		layoutRow->addWidget(layoutLabel);
		layoutRow->addWidget(_layoutCombo);
		layoutRow->addStretch(1);
		layoutRow->addWidget(_layoutGlobalCheck);
		lay->addLayout(layoutRow);

		//—— 底钮行：取消/确定 44×26（原型实测；右对齐、右边距 20=布局边距；
		//确定=主钮形态 makePrimaryButton 家族先例） ——
		auto* btnRow = new QHBoxLayout();
		btnRow->setSpacing(13);
		btnRow->addStretch(1);
		_cancelBtn = new QPushButton(QStringLiteral("取消"));
		_cancelBtn->setFixedSize(44, 26);
		_okBtn = new QPushButton(QStringLiteral("确定"));
		_okBtn->setFixedSize(44, 26);
		_okBtn->setDefault(true);
		makePrimaryButton(_okBtn);
		btnRow->addWidget(_cancelBtn);
		btnRow->addWidget(_okBtn);
		lay->addLayout(btnRow);

		//面板版极坐标初算（design D4/D12）：缩放带与加权行均建毕后按存量态
		//首算置灰集（行构建顺序=缩放带先于加权行，加权行控件彼时未建）
		if (polar && _polarLinked)
			updatePolarGating();

		setExternalLayout(lay, true);   //内容区按当前主题上色（家族同链路）
		connect(_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
		connect(_okBtn, &QPushButton::clicked, this,
			&mNVHDisplayOptionsDlg::onAccept);
	}

	void mNVHDisplayOptionsDlg::updatePolarGating()
	{
		//面板版极坐标运行时置灰重算（design D4/D12，2026-11-20 用户裁定②配
		//套）：档使能集按"首尾相接"下拉当前档重算（polarScaleAllowed 纯规则
		//共用），失能档不保留勾选（防旧勾档灰显滞留误导确定回写）；加权行可
		//用性随形态联动——首尾相接档置灰、非首尾相接档可用（design D12 裁
		//定① ShowPolar 分支）
		if (_ctx != NVHCtx_ShowPolar || !_polarLinked)
			return;

		const bool chainLinked = (_dispCombo->currentIndex() == 1);

		QRadioButton* const radios[] = { _scaleLinearRadio, _scaleLogRadio,
			_scalePercentRadio, _scaleDb10Radio, _scaleDb20Radio };
		const int scales[] = { NVHScale_Linear, NVHScale_Log,
			NVHScale_PercentPlot, NVHScale_dB10, NVHScale_dB20 };
		for (int i = 0; i < 5; ++i)
		{
			const bool allowed = polarScaleAllowed(scales[i], chainLinked);
			radios[i]->setEnabled(allowed);
			if (!allowed && radios[i]->isChecked())
				radios[i]->setChecked(false);   //失能档不保留勾选
		}
		//失能回落：勾档被清后无勾选 → 套 Linear（两态使能集均含 Linear，恒有落点）
		if (!_scaleGroup->checkedButton())
			_scaleLinearRadio->setChecked(true);

		//dB 参考值框随行可用性（build 期同款口径，design D30③）
		_db10RefSpin->setEnabled(_scaleDb10Radio->isEnabled());
		_db20RefSpin->setEnabled(_scaleDb20Radio->isEnabled());

		//加权行：首尾相接档置灰（存储值灰显只读）、非首尾相接档可用
		_weightCheck->setEnabled(!chainLinked);
		_weightCombo->setEnabled(!chainLinked);
	}
}


