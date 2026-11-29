#include "mNVHContributorPickDlg.h"

#include "mDlgGeometry.h"   //PostCurve::DlgGeom（本次运行内几何记忆）

#include "UiMetrics.h"      //MxFunctions::UiMetrics::zoneRadius（主钮圆角档）
#include "UiPalette.h"      //MxFunctions::UiPalette 语义槽（主钮取色三主题各自成立）
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QItemSelectionModel>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>

namespace PostWindow
{
	namespace
	{
		/*
		* 主按钮形态（蓝底白字圆角 4）：照抄 mNVHDisplayOptionsDlg::makePrimaryButton
		* 家族先例（mFramelessMessageBox 原型形态块同源）——取色全走 UiPalette 语义
		* 槽，三主题各自成立；mxBtnNoTheme=ThemeManager 按钮分支豁免约定，运行时
		* 主题重发不覆盖（ui-spec §1）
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

		/*
		* % To Exclude 编辑器代理：原型=纯文本观感（100.0，1 位小数右对齐），编辑
		* 时才现 QDoubleSpinBox（0~100）。不走常驻 spinbox+QSS 文本化三件套：本框
		* 是白卡弹窗，ThemeManager 整树补发有 QDoubleSpinBox 分支，构造期控件级
		* QSS 运行时被抹（ui-spec §2/§3）——delegate 按需创建编辑器零 QSS 风险。
		*/
		class PctEditDelegate : public QStyledItemDelegate
		{
		public:
			explicit PctEditDelegate(double defaultPct, QObject* parent = nullptr)
				: QStyledItemDelegate(parent), _defaultPct(defaultPct) {}

			QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&,
				const QModelIndex&) const override
			{
				auto* spin = new QDoubleSpinBox(parent);
				spin->setRange(0.0, 100.0);
				spin->setDecimals(1);
				return spin;
			}

			void setEditorData(QWidget* editor, const QModelIndex& index) const override
			{
				auto* spin = qobject_cast<QDoubleSpinBox*>(editor);
				if (spin == nullptr)
					return;
				const double v = index.data(Qt::EditRole).toDouble();
				spin->setValue(v > 0.0 ? v : _defaultPct);   //空/非法回默认（页内去除比例）
			}

			void setModelData(QWidget* editor, QAbstractItemModel* model,
				const QModelIndex& index) const override
			{
				auto* spin = qobject_cast<QDoubleSpinBox*>(editor);
				if (spin == nullptr)
					return;
				//存档文本落 item（ui-spec §4：取值与控件解耦），1 位小数右对齐形态
				model->setData(index, QString::number(spin->value(), 'f', 1),
					Qt::EditRole);
			}

		private:
			double _defaultPct;
		};
	}

	mNVHContributorPickDlg::mNVHContributorPickDlg(const std::map<int, double>& modeFreqs,
		double defaultPct, const std::vector<int>& preselectedModes, QWidget* parent)
		: MechMainWindow::mFramelessDialog(parent)
		, _defaultPct(defaultPct)
	{
		initDialogShell();

		//内部统一 QString 档案键（design D7）：档案键=模态号十进制串、呈现文本=
		//"Mode %1 : <频率> Hz"（原命名路径逐字保留）；行序=map<int,double> 迭代序
		//（模态号升序，不随键字符串字典序）；预选键集同源换算
		std::vector<ContributorRow> rows;
		rows.reserve(modeFreqs.size());
		for (const auto& pair : modeFreqs)
		{
			rows.push_back({ QString::number(pair.first),
				QStringLiteral("Mode %1 : %2 Hz")
					.arg(QString::number(pair.first),
						QString::number(pair.second, 'f', 2)) });
		}
		QSet<QString> preselectKeys;
		for (int modeId : preselectedModes)
		{
			preselectKeys.insert(QString::number(modeId));
		}
		buildContributorTable(rows, preselectKeys);
	}

	//QString 键重载（design D7 面板轨，tasks §5.3）：显示名=面板名原样（无频率
	//后缀——面板无 EIGEN 模态频率表）；map 的 double 仅占位不消费（保持与 int 版
	//构造签名同构，见头注）
	mNVHContributorPickDlg::mNVHContributorPickDlg(const std::map<QString, double>& contributorNames,
		double defaultPct, const QStringList& preselected, QWidget* parent)
		: MechMainWindow::mFramelessDialog(parent)
		, _defaultPct(defaultPct)
	{
		initDialogShell();

		std::vector<ContributorRow> rows;
		rows.reserve(contributorNames.size());
		for (const auto& pair : contributorNames)
		{
			rows.push_back({ pair.first, pair.first });   //键=显示名（面板名原样）
		}
		//QSet 迭代器对构造 Qt 5.13 无（5.14 才入）——int 版同款循环插入
		QSet<QString> preselectKeys;
		for (const QString& panelName : preselected)
		{
			preselectKeys.insert(panelName);
		}
		buildContributorTable(rows, preselectKeys);
	}

	//白卡弹窗家族壳（两版 ctor 共用零差异段；语句与原 int 版 ctor 逐条同源——
	//家族标题栏常数照 mNVHDisplayOptionsDlg 同款：带高 62、logo 14×16 左缘 20
	//紧排、标题 13px/600、仅✗关闭钮、无标题栏下分隔线；mxBtnNoTheme 豁免约定
	//见 makePrimaryButton）
	void mNVHContributorPickDlg::initDialogShell()
	{
		setWindowTitle(QStringLiteral("选择贡献项"));
		setWindowIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/logo.png")));
		setTitleBarSeparatorVisible(false);
		setTitleBarCloseOnly(true);
		setTitleBarHeight(62);
		setTitleBarIconSize(QSize(14, 16));
		setTitleBarFont(13, 600);
		setTitleBarLayoutCompact(20, 5);
		setTitleBarDialogFlatClose(true);
		//原型整窗 480×468（标题带 62 + 内容 406）。可缩放白卡真机可见卡=编程尺寸
		//+16×39 家族膨胀档（rules/ui-spec-mxmech §6 口径，同 mNVHDisplayOptionsDlg）
		resize(480, 468);
		PostCurve::DlgGeom::bind(this, "NVHContributorPickDlg",
			PostCurve::DlgGeom::Mode::Geometry);
	}

	std::map<int, double> mNVHContributorPickDlg::selectedRatios() const
	{
		//选中行带出 模态号→%To Exclude（存档：模态号在 Contributor 单元格
		//UserRole——内部统一 QString 十进制串经 QVariant 回转 int（design D7，
		//档案值不变）、% 值在单元格文本，控件销毁不丢——ui-spec §4）
		std::map<int, double> ratios;
		const auto rows = _table->selectionModel()->selectedRows();
		for (const auto& rowIndex : rows)
		{
			auto* modeItem = _table->item(rowIndex.row(), 0);
			if (modeItem == nullptr)
				continue;
			auto* pctItem = _table->item(rowIndex.row(), 1);
			//解析失败（空/非数）回默认；显式 0 是合法输入（0%=保留该模态），勿吞
			bool ok = false;
			const double pct = pctItem != nullptr
				? pctItem->text().toDouble(&ok) : 0.0;
			ratios.emplace(modeItem->data(Qt::UserRole).toString().toInt(),
				(ok && pct >= 0.0) ? pct : _defaultPct);
		}
		return ratios;
	}

	std::map<QString, double> mNVHContributorPickDlg::selectedPanelRatios() const
	{
		//QString 版（design D7 面板轨）：面板名→%To Exclude，同表同机制（%
		//解析失败回默认、显式 0 合法勿吞——int 版同口径）
		std::map<QString, double> ratios;
		const auto rows = _table->selectionModel()->selectedRows();
		for (const auto& rowIndex : rows)
		{
			auto* keyItem = _table->item(rowIndex.row(), 0);
			if (keyItem == nullptr)
				continue;
			auto* pctItem = _table->item(rowIndex.row(), 1);
			bool ok = false;
			const double pct = pctItem != nullptr
				? pctItem->text().toDouble(&ok) : 0.0;
			ratios.emplace(keyItem->data(Qt::UserRole).toString(),
				(ok && pct >= 0.0) ? pct : _defaultPct);
		}
		return ratios;
	}

	void mNVHContributorPickDlg::onAccept()
	{
		accept();
	}

	//表格机制单源（design D7 两版共用；行结构/列几何/选择语义/编辑器代理/预选/
	//底钮行语句均自原 int 版 buildUi 逐条同源移植——形态常数零改动）
	void mNVHContributorPickDlg::buildContributorTable(
		const std::vector<ContributorRow>& rows, const QSet<QString>& preselectedKeys)
	{
		//行结构（原型 2026-11-11 实测 480×468：表格上缘距标题带 10、表格右缘
		//x474=右边距 20、表格底 y405、表格→底钮气口 30、底钮 44×26 右贴下边距
		//20）：表格（行号竖头+两列）+ 底钮行，无顶部说明行（原型即无）。
		//裸布局——setExternalLayout 契约（mFramelessDialog.cpp:96：未挂部件的
		//布局才被 content 容器接管，家族正确模式见 mMenuWidget 各调用点）
		auto* lay = new QVBoxLayout;
		lay->setContentsMargins(20, 10, 20, 20);
		lay->setSpacing(30);   //表格→底钮气口（原型 405→435 实测）

		//—— 表格：行号竖头 + Contributor + % To Exclude（可编辑，默认页内去除比例） ——
		//原型列几何：竖头灰带宽 41（x34-75）、Contributor 列 stretch（199）、
		//% 列定宽 200（值右对齐右衬 ~10）；行节距 26、表头带 28（随主题）
		//子件不带 parent（家族同款：布局安装时统一 reparent 到 content 容器）
		_table = new QTableWidget(static_cast<int>(rows.size()), 2);
		_table->setHorizontalHeaderLabels({ QStringLiteral("Contributor"),
			QStringLiteral("% To Exclude") });
		//表头文字左对齐（原型实测左贴；Qt 默认本即左，真机呈居中系宿主主题
		//默认对齐改写——显式钉回，先例 mDefineCurveDlg:1249）
		_table->horizontalHeader()->setDefaultAlignment(
			Qt::AlignLeft | Qt::AlignVCenter);
		_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
		_table->setColumnWidth(1, 200);
		_table->verticalHeader()->setVisible(true);          //原型行号列（灰带 41px）
		_table->verticalHeader()->setFixedWidth(41);
		_table->verticalHeader()->setDefaultSectionSize(26); //原型行节距 26
		_table->setSortingEnabled(false);
		//选择语义=行选中（spec「选中 Mode N」；ExtendedSelection 支持多选，
		//无勾选框列——原型 2026-11-11 即无，裁剪放大复核过）
		_table->setSelectionBehavior(QAbstractItemView::SelectRows);
		_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
		//% 列双击/编辑键进编辑器（delegate 现出 spinbox）；Contributor 列只呈现
		_table->setEditTriggers(QAbstractItemView::DoubleClicked
			| QAbstractItemView::EditKeyPressed);
		_table->setItemDelegateForColumn(1, new PctEditDelegate(_defaultPct, _table));

		//逐行填充（内部统一 QString 档案键：档案键存 Contributor 单元格
		//UserRole 单源、% 值存单元格文本——ui-spec §4；int 版经 QVariant 回转）
		int row = 0;
		for (const auto& rowDesc : rows)
		{
			//Contributor 列：档案键存档（UserRole），文字不可编辑（只呈现）
			auto* item = new QTableWidgetItem(rowDesc.displayText);
			item->setData(Qt::UserRole, rowDesc.key);
			item->setFlags(item->flags() & ~Qt::ItemIsEditable);
			_table->setItem(row, 0, item);
			//% 列：文本即存档（1 位小数右对齐=原型 100.0 形态），编辑走 delegate
			auto* pctItem = new QTableWidgetItem(
				QString::number(_defaultPct, 'f', 1));
			pctItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
			_table->setItem(row, 1, pctItem);
			++row;
		}
		//预选（spec 确认集合语义：回显调用侧选中集，D1 裁定=传入子集全部键）；
		//行号扫描匹配档案键（行序=入参序）。QAbstractItemView::model() 是
		//protected，行号取公开链 selectionModel()->model()
		if (!preselectedKeys.isEmpty())
		{
			int firstPreselectRow = -1;
			QItemSelection preselect;
			const auto tableModel = _table->selectionModel()->model();
			for (int r = 0; r < _table->rowCount(); ++r)
			{
				auto* keyItem = _table->item(r, 0);
				if (keyItem != nullptr
					&& preselectedKeys.contains(
						keyItem->data(Qt::UserRole).toString()))
				{
					if (firstPreselectRow < 0)
						firstPreselectRow = r;
					preselect.append(QItemSelectionRange(tableModel->index(r, 0),
						tableModel->index(r, 1)));
				}
			}
			if (!preselect.isEmpty())
			{
				_table->selectionModel()->select(preselect,
					QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
				//当前格随预选行走（不然 (0,0) 残留 current-cell 高亮框——真机复验实象）。
				//QTableWidget::setCurrentCell 在 Qt 5.13 会把既有多行选中收敛为
				//当前格单行（2026-11-20 §5.3 单测实证：select 后 3 段/3 行，setCurrentCell
				//后剩 1 段/1 行——模态整表预选同样中招，头测先行钉死）——改走
				//selection-model 层 setCurrentIndex+NoUpdate：只移当前格高亮，
				//选中集零触碰（2026-11-20 根因勘误，两轨共用本机制同修）
				_table->selectionModel()->setCurrentIndex(
					tableModel->index(firstPreselectRow, 0),
					QItemSelectionModel::NoUpdate);
			}
		}
		lay->addWidget(_table, 1);

		//—— 底钮行：取消/确定 44×26（原型实测；右对齐、下边距 20=布局边距；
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

		setExternalLayout(lay, true);   //内容区按当前主题上色（家族同链路）
		connect(_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
		connect(_okBtn, &QPushButton::clicked, this,
			&mNVHContributorPickDlg::onAccept);
	}
}
