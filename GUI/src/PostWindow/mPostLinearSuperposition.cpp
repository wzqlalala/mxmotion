#include "mPostBridgeAttach.h"   // X1 1d-D: attachPostModelDispatch(V2 dispatch)
#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mBasicGUIEnum.h"   // X1 件2：PostData 命名空间头自足（原 mPostDataBase.h 传递链退役）
// corpus 独立桥（X1 件2 后重接）：q 会话名键领取（findPostCorpusQuery）+ 完整类型
#include "mIMxdbFileNewChain.h"
#include "PostBridge/PostCorpusQuery.h"

#include "mPostLinearSuperposition.h"

#include <QStyledItemDelegate>
#include <QCheckBox>
#include <QHeaderView>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QStyle>
#include <QRegularExpression>
#include <QCollator>
#include <QDebug>
#include <QBrush>
#include <QFont>
#include <functional>
#include <algorithm>

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"

//MxFunctions
#include "mGlobalSignals.h"
#include <UiPalette.h>
#include <UiMetrics.h>

//BasicData
#include "mPhysicalFieldEnum.h"
#include "mPostDataManager.h"
#include "mPostGUIData.h"

//Post
#include "mIMxdbFile1.h"
// （mIMxdbFile1.h 所在的 PostIOFile 目录）命中 MIOFile 版枚举，先于本行会被 Common 版遮蔽
#include "mMxdbThread.h"
#include "mPostInfoHub.h"
#include "mPostStepSequence.h"
#include "mPost3DResult.h"
#include "mAppConfiguration.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mModelData.h"
#include "mOtherFunction.h"
#include "mCommonFunctions.h"   // S5：G5 台账寻址助手（PostCommon）
#include "DerivedCase/mPostDerivedCaseStore.h"
#include "DerivedCase/mPostDerivedCaseEngine.h"

using namespace MxFunctions;
using namespace MechCommon;
using namespace PostData;
using namespace MechPreData;
using namespace MIOFile;

namespace
{
	//按定义 id 在定义集内查找（store 定义 id 全局唯一；找不到返回 nullptr）
	const PostWindow::DerivedCaseDefinition* defById(const QList<PostWindow::DerivedCaseDefinition>& defs, int id)
	{
		for (const PostWindow::DerivedCaseDefinition& def : defs)
			if (def.id == id)
				return &def;
		return nullptr;
	}

	//缩放系数有限数值判定（原型 validNumber：非空且 Number.isFinite）
	bool finiteScaleValue(const QString& text, double& value)
	{
		bool ok = false;
		value = text.trimmed().toDouble(&ok);
		return ok && qIsFinite(value);
	}

	//自然排序（工况/帧名，与同族步序列/包络面板及 mPost3DResult sortQStringList 同语义）
	QStringList naturalSorted(QStringList list)
	{
		QCollator collator;
		collator.setNumericMode(true);
		collator.setCaseSensitivity(Qt::CaseInsensitive);
		std::sort(list.begin(), list.end(), [&collator](const QString& a, const QString& b)
			{ return collator.compare(a, b) < 0; });
		return list;
	}

	//2x 采样绘制小图标（近似原型 inline SVG 语义，同 mPostCurveExtract makeIcon）
	QIcon makeIcon(int px, const QColor& color, const std::function<void(QPainter&)>& paint)
	{
		QPixmap pm(px * 2, px * 2);
		pm.setDevicePixelRatio(2.0);
		pm.fill(Qt::transparent);
		QPainter p(&pm);
		p.setRenderHint(QPainter::Antialiasing);
		QPen pen(color, 1.4);
		pen.setCapStyle(Qt::RoundCap);
		pen.setJoinStyle(Qt::RoundJoin);
		p.setPen(pen);
		paint(p);
		return QIcon(pm);
	}

	//派生行编辑按钮铅笔图标（原型 superposition-edit svg path）
	QIcon pencilIcon()
	{
		return makeIcon(20, QColor(UiPalette::labelHex()), [](QPainter& p)
			{
				p.drawLine(QPointF(14, 5), QPointF(19, 10));
				QPainterPath path;
				path.moveTo(4, 20);
				path.lineTo(8, 19);
				path.lineTo(20, 7);
				path.lineTo(16, 3);
				path.lineTo(4, 15);
				path.closeSubpath();
				p.drawPath(path);
			});
	}

	//管理表行分隔线委托（行底线 + 复选列右线，同 mPostCurveExtract GridLineDelegate）
	class GridLineDelegate : public QStyledItemDelegate
	{
	public:
		using QStyledItemDelegate::QStyledItemDelegate;

		void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
		{
			QStyledItemDelegate::paint(painter, option, index);
			painter->save();
			QPen pen(QColor(UiPalette::borderHex()), 1.0);
			painter->setPen(pen);
			const QRect r = option.rect;
			painter->drawLine(QPointF(r.left() + 0.5, r.bottom() - 0.5), QPointF(r.right() - 0.5, r.bottom() - 0.5));
			if (index.column() == 0)
				painter->drawLine(QPointF(r.right() - 0.5, r.top() + 0.5), QPointF(r.right() - 0.5, r.bottom() - 0.5));
			painter->restore();
		}
	};

	//复选列居中容器（cellWidget：QCheckBox 在 26px 复选列水平垂直居中，原型 margin:auto）
	QCheckBox* centeredCheckBox(QWidget* host)
	{
		QWidget* cell = new QWidget(host);
		QVBoxLayout* lay = new QVBoxLayout(cell);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		QCheckBox* box = new QCheckBox(cell);
		lay->addWidget(box, 0, Qt::AlignCenter);
		return box;
	}

	//行内缩放系数输入（原型 .superposition-scale：透明底无边框，非法值红框 aria-invalid）
	QLineEdit* createScaleEdit(QWidget* host)
	{
		QLineEdit* edit = new QLineEdit(host);
		edit->setFrame(false);
		edit->setStyleSheet(QString(
			"QLineEdit{background:transparent;border:0;padding:0 %1px;font-size:%2px;color:%3;}"
			"QLineEdit[invalid=\"true\"]{border:1px solid %4;}")
			.arg(UiMetrics::choiceGap())
			.arg(UiMetrics::bodyFontSize())
			.arg(UiPalette::textHex())
			.arg(UiPalette::errorHex()));
		return edit;
	}

	void markScaleValidity(QLineEdit* edit, bool ok)
	{
		if (edit->property("invalid").toBool() == !ok) return;
		edit->setProperty("invalid", ok ? QVariant() : QVariant(true));
		edit->style()->unpolish(edit);
		edit->style()->polish(edit);
	}

	//窄按钮样式（全选/设置共用，令牌同 mPostSetPanel narrowButtonStyle）
	QString narrowButtonStyle()
	{
		return QString(
			"QPushButton{ font-family:'Microsoft YaHei'; color:%1; background:%2; border:1px solid %3; border-radius:%4px; padding:%5px %6px; }"
			"QPushButton:hover{ background:%7; }"
			"QPushButton:pressed{ background:%8; color:%9; }"
			"QPushButton:disabled{ color:%10; background:%11; }")
			.arg(UiPalette::textHex(), UiPalette::surfaceHex(), UiPalette::borderHex())
			.arg(UiMetrics::zoneRadius())
			.arg(UiMetrics::stackGap()).arg(UiMetrics::pushbuttonInner())
			.arg(UiPalette::hoverHex())
			.arg(UiPalette::selectedHex(), UiPalette::selectedTextHex())
			.arg(UiPalette::disabledHex(), UiPalette::panelHex());
	}

	//主操作蓝按钮（生成；--std-action/-hover）
	QString primaryButtonStyle()
	{
		return QString(
			"QPushButton{ font-family:'Microsoft YaHei'; background:%1; border:1px solid %1; color:#FFFFFF; border-radius:%2px; font-size:%3px; }"
			"QPushButton:hover{ background:%4; border:1px solid %4; }"
			"QPushButton:pressed{ background:%4; border:1px solid %4; }"
			"QPushButton:disabled{ background:%5; border:1px solid %6; color:%7; }")
			.arg(UiPalette::actionHex())
			.arg(UiMetrics::zoneRadius())
			.arg(UiMetrics::bodyFontSize())
			.arg(UiPalette::actionHoverHex())
			.arg(UiPalette::panelHex(), UiPalette::borderHex(), UiPalette::disabledHex());
	}
}

namespace PostWindow
{
	mPostLinearSuperpositionPanel::mPostLinearSuperpositionPanel(QWidget* parent) : mPanelBase(parent)
	{
		_curPostRend = nullptr;
		_langEn = (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1);
		setObjectName("linearSuperpositionParameters");

		setupUI();
		applyLanguageTexts();

		//语言切换全量刷新
		connect(MxFunctions::mGlobalSignals::getInstance(), SIGNAL(updateTranslator(int)),
			this, SLOT(slot_changeLanguage(int)));
	}

	void mPostLinearSuperpositionPanel::setupUI()
	{
		_mainLayout = new QVBoxLayout(this);
		_mainLayout->setContentsMargins(2, 0, 2, 0);
		_mainLayout->setSpacing(UiMetrics::rowGap());
		setStyleSheet(QString("mPostLinearSuperpositionPanel{background-color:%1;}")
			.arg(UiPalette::surfaceHex()));

		/********************折叠组1：线性叠加定义********************/
		_definitionFold = new FoldSection(QString::fromUtf8("线性叠加定义"), this);

		_labelName = new PanelLabel(QString::fromUtf8("派生工况"));
		_editName = new QLineEdit();
		_editName->setFixedHeight(UiMetrics::baseH());
		_editName->setText(QString::fromUtf8("线性叠加-1"));   //初始文本（语言切换只刷新文案）
		connect(_editName, &QLineEdit::textEdited, this, [this](const QString&)
			{
				if (commitDefinition())
					updateCurrentRowName();
			});
		_definitionFold->addRow(_labelName, _editName);

		_mainLayout->addWidget(_definitionFold);

		/********************折叠组2：工况********************/
		_nativeFold = new FoldSection(QString::fromUtf8("工况"), this);

		//搜索框（按"工况名+帧文本"过滤表格行）
		_editSearch = new QLineEdit();
		_editSearch->setFixedHeight(UiMetrics::baseH());
		_editSearch->setPlaceholderText(QString::fromUtf8("搜索工况或帧"));
		connect(_editSearch, &QLineEdit::textChanged, this, [this](const QString&)
			{
				if (!_rendering) renderTable();
			});
		_nativeFold->addRow(_editSearch);

		//来源工况管理表：复选(26)|原生工况(stretch)|帧(90)|缩放系数(72)
		//列宽取值：复选=M2 复选列 26；帧=原型 col3 公式 5*body+2*groupInset+entryArrow+choiceGap；
		//缩放=原型 --superposition-scale-column 3*body+managerInner+3*choiceGap（managerInner=24）
		_tableLinear = new QTableWidget(this);
		_tableLinear->setObjectName("tableLinearSources");
		_tableLinear->setFocusPolicy(Qt::ClickFocus);
		_tableLinear->setSelectionMode(QAbstractItemView::NoSelection);
		_tableLinear->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_tableLinear->setWordWrap(false);
		_tableLinear->setShowGrid(false);
		_tableLinear->verticalHeader()->setVisible(false);
		_tableLinear->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
		_tableLinear->setColumnCount(4);
		const int frameCol = 5 * UiMetrics::bodyFontSize() + 2 * UiMetrics::menuItemInset() + 12 + UiMetrics::choiceGap();
		//缩放列的原型列宽公式已含左右留白，表格项自身的左右内边距会把单元格再挤窄
		//（状态标签"待配置"被行尾铅笔挡掉末字），按内边距补回
		const int scaleCol = 3 * UiMetrics::bodyFontSize() + 24 + 3 * UiMetrics::choiceGap()
			+ 2 * UiMetrics::menuItemInset();
		QHeaderView* header = _tableLinear->horizontalHeader();
		header->setFixedHeight(UiMetrics::baseH());
		header->setHighlightSections(false);
		header->setMinimumSectionSize(26);
		header->setSectionResizeMode(0, QHeaderView::Fixed);
		header->setSectionResizeMode(1, QHeaderView::Stretch);
		header->setSectionResizeMode(2, QHeaderView::Fixed);
		header->setSectionResizeMode(3, QHeaderView::Fixed);
		header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
		_tableLinear->setColumnWidth(0, 26);
		_tableLinear->setColumnWidth(2, frameCol);
		_tableLinear->setColumnWidth(3, scaleCol);
		_tableLinear->setItemDelegate(new GridLineDelegate(_tableLinear));
		_tableLinear->setStyleSheet(QString(
			"QTableWidget{background:%1;border:1px solid %2;font-size:%3px;color:%4;}"
			"QTableWidget::item{padding:0 %5px;}"
			"QHeaderView::section{background:%6;color:%4;border:0;"
			"border-right:1px solid %2;border-bottom:1px solid %2;padding:0 %5px;}"
			"QCheckBox{background:transparent;}")
			.arg(UiPalette::surfaceHex(), UiPalette::borderHex())
			.arg(UiMetrics::bodyFontSize())
			.arg(UiPalette::textHex())
			.arg(UiMetrics::menuItemInset())
			.arg(UiPalette::headerHex()));
		_nativeFold->addRow(_tableLinear);

		//操作条：全选/取消 + 已选计数 + 批量缩放（标签+连体[输入|设置]）
		QWidget* actionsRow = new QWidget(this);
		QHBoxLayout* actionsLayout = new QHBoxLayout(actionsRow);
		actionsLayout->setContentsMargins(0, 0, 0, 0);
		actionsLayout->setSpacing(UiMetrics::rowGap());

		_btnSelectAll = new QPushButton(QString::fromUtf8("全选"), actionsRow);
		_btnSelectAll->setStyleSheet(narrowButtonStyle());
		_btnSelectAll->setFixedSize(UiMetrics::baseWmin(), UiMetrics::baseH());   //两字钮 40×26，钉死防全局 QSS 撑宽（踩坑 38）
		_btnSelectAll->setEnabled(false);
			connect(_btnSelectAll, &QPushButton::clicked, this, [this]()
				{
					//可见可选行全选/取消（原型 lowerAll：全部已选→取消，否则全选；
					//当前/待配置/不可引用/失效的派生行不可选，跳过）
					const QString query = _editSearch->text().trimmed();
					auto visibleNative = [&query](const NativeRow& r)
						{ return query.isEmpty() || (r.caseName + ' ' + r.frameText).contains(query, Qt::CaseInsensitive); };
					auto visibleDerived = [&query](const DerivedRow& dr)
						{ return query.isEmpty() || (dr.name + ' ' + dr.frameText).contains(query, Qt::CaseInsensitive); };
					//勾上会成环或超两层的行也不参与全选
					auto derivedSelectable = [this](const DerivedRow& dr)
						{
							return dr.state == DerivedRow::SourceItem::State::Normal && !dr.missing
								&& derivedRowDeniedReason(dr.defId).isEmpty();
						};
					bool all = true, any = false;
					for (const NativeRow& r : _rows)
						if (visibleNative(r)) { any = true; if (!r.enabled) all = false; }
					for (const DerivedRow& dr : _derivedRows)
					{
						if (derivedSelectable(dr) && visibleDerived(dr)) { any = true; if (!dr.enabled) all = false; }
					}
					if (!any) return;
					for (NativeRow& r : _rows)
						if (visibleNative(r)) r.enabled = !all;
					for (DerivedRow& dr : _derivedRows)
					{
						if (derivedSelectable(dr) && visibleDerived(dr)) dr.enabled = !all;
					}
					commitDefinition();
					renderTable();
				});

		_labelCount = new QLabel(QString::fromUtf8("已选 0 项"), actionsRow);
		_labelCount->setStyleSheet(QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;}")
			.arg(UiPalette::mutedHex()).arg(UiMetrics::helperFontSize()));

		//批量缩放：标签 + 连体控件（原型 .superposition-scale-setting：grid 2 列 80×26，按钮左分隔线）
		QWidget* batchWrap = new QWidget(actionsRow);
		QHBoxLayout* batchLayout = new QHBoxLayout(batchWrap);
		batchLayout->setContentsMargins(0, 0, 0, 0);
		batchLayout->setSpacing(UiMetrics::choiceGap());
		_labelBatch = new QLabel(QString::fromUtf8("缩放系数"), batchWrap);
		_labelBatch->setStyleSheet(QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;}")
			.arg(UiPalette::textHex()).arg(UiMetrics::bodyFontSize()));

		QWidget* settingBox = new QWidget(batchWrap);
		settingBox->setObjectName("linearBatchScaleSetting");
		settingBox->setFixedSize(2 * UiMetrics::baseWmin(), UiMetrics::baseH());   //连体框 80×26（两段均分 40）
		//连体容器描边圆角在外层（原型 superposition-scale-setting），内部两段直角无内缝
		settingBox->setStyleSheet(QString(
			"QWidget#linearBatchScaleSetting{background:%1;border:1px solid %2;border-radius:%3px;}")
			.arg(UiPalette::surfaceHex(), UiPalette::borderHex()).arg(UiMetrics::zoneRadius()));
		QHBoxLayout* settingLayout = new QHBoxLayout(settingBox);
		settingLayout->setContentsMargins(0, 0, 0, 0);
		settingLayout->setSpacing(0);
		_editBatchScale = new QLineEdit(settingBox);
		_editBatchScale->setFixedSize(UiMetrics::baseWmin(), UiMetrics::quickButtonSize());   //40×24，钉死防长文本 minHint 撑破连体框（踩坑 38）
		_editBatchScale->setAlignment(Qt::AlignCenter);
		_editBatchScale->setText(QStringLiteral("1"));
		_editBatchScale->setStyleSheet(QString(
			"QLineEdit{background:transparent;border:0;padding:0 %1px;font-size:%2px;color:%3;}"
			"QLineEdit[invalid=\"true\"]{border:1px solid %4;}")
			.arg(UiMetrics::choiceGap())
			.arg(UiMetrics::bodyFontSize())
			.arg(UiPalette::textHex())
			.arg(UiPalette::errorHex()));
		_editBatchScale->setEnabled(false);
		_btnSetScale = new QPushButton(QString::fromUtf8("设置"), settingBox);
		_btnSetScale->setFixedSize(UiMetrics::baseWmin(), UiMetrics::quickButtonSize());   //40×24，钉死防全局 QSS width:80 撑破连体框
		_btnSetScale->setEnabled(false);
		_btnSetScale->setStyleSheet(QString(
			"QPushButton{background:transparent;border:0;border-left:1px solid %1;border-radius:0;"
			"padding:0 %2px;font-family:'Microsoft YaHei';font-size:%3px;color:%4;}"
			"QPushButton:hover{background:%5;}"
			"QPushButton:disabled{color:%6;background:transparent;}")
			.arg(UiPalette::borderHex())
			.arg(UiMetrics::pushbuttonInner())
			.arg(UiMetrics::bodyFontSize())
			.arg(UiPalette::textHex())
			.arg(UiPalette::hoverHex())
			.arg(UiPalette::disabledHex()));
		settingLayout->addWidget(_editBatchScale, 1);
		settingLayout->addWidget(_btnSetScale, 1);
		connect(_btnSetScale, &QPushButton::clicked, this, [this]()
			{
				//批量缩放：应用于全部已选行；非法值红框+反馈（原型 applyScale）
				double value = 0.0;
				if (!finiteScaleValue(_editBatchScale->text(), value))
				{
					markScaleValidity(_editBatchScale, false);
					setFeedback(_langEn ? QString("Scale must be a finite number.") : QString::fromUtf8("缩放系数须为有限数值。"), true);
					return;
				}
				markScaleValidity(_editBatchScale, true);
				const QString text = _editBatchScale->text().trimmed();
				for (NativeRow& r : _rows)
					if (r.enabled) r.scale = text;
				for (DerivedRow& dr : _derivedRows)
					if (dr.enabled && dr.defId != _editingId) dr.scale = text;
				commitDefinition();
				renderTable();
			});

		batchLayout->addWidget(_labelBatch);
		batchLayout->addWidget(settingBox);

		actionsLayout->addWidget(_btnSelectAll);
		actionsLayout->addWidget(_labelCount, 1);
		actionsLayout->addWidget(batchWrap);
		_nativeFold->addRow(actionsRow);

		//反馈行（错误红字/状态灰字，空文案整行收起）
		_labelFeedback = new QLabel(this);
		_labelFeedback->setObjectName("linearSuperpositionFeedback");
		_labelFeedback->setStyleSheet(QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;}")
			.arg(UiPalette::mutedHex()).arg(UiMetrics::helperFontSize()));
		_labelFeedback->setVisible(false);
		_nativeFold->addRow(_labelFeedback);

		//生成（软件实际能力：叠加勾选来源的云图；原型只保存定义不计算）
		_buttonGenerate = new QPushButton(QString::fromUtf8("生成"), this);
		_buttonGenerate->setFixedHeight(UiMetrics::baseH());
		_buttonGenerate->setStyleSheet(primaryButtonStyle());
		connect(_buttonGenerate, SIGNAL(clicked()), this, SLOT(slot_generateLinear()));
		_nativeFold->addRow(_buttonGenerate);

		_mainLayout->addWidget(_nativeFold);
		_mainLayout->addStretch();
	}

	void mPostLinearSuperpositionPanel::applyLanguageTexts()
	{
		_definitionFold->setTitle(_langEn ? QString("Superposition Definition") : QString::fromUtf8("线性叠加定义"));
		_nativeFold->setTitle(_langEn ? QString("Load Cases") : QString::fromUtf8("工况"));
		_labelName->setText(_langEn ? QString("Derived Case") : QString::fromUtf8("派生工况"));
		_editSearch->setPlaceholderText(_langEn ? QString("Search cases or frames") : QString::fromUtf8("搜索工况或帧"));
		_btnSelectAll->setText(_langEn ? QString("All") : QString::fromUtf8("全选"));
		_labelBatch->setText(_langEn ? QString("Scale") : QString::fromUtf8("缩放系数"));
		_btnSetScale->setText(_langEn ? QString("Set") : QString::fromUtf8("设置"));
		_buttonGenerate->setText(_langEn ? QString("Generate") : QString::fromUtf8("生成"));
		QStringList headers;
		headers << QString()
			<< (_langEn ? QString("Native Cases") : QString::fromUtf8("原生工况"))
			<< (_langEn ? QString("Frame") : QString::fromUtf8("帧"))
			<< (_langEn ? QString("Scale") : QString::fromUtf8("缩放系数"));
		_tableLinear->setHorizontalHeaderLabels(headers);
		setFeedback(QString());
		renderTable();
	}

	void mPostLinearSuperpositionPanel::slot_changeLanguage(int language)
	{
		_langEn = (language == 1);
		applyLanguageTexts();
	}

	void mPostLinearSuperpositionPanel::renderTable()
	{
		if (_tableLinear == nullptr) return;
		_rendering = true;

		const QString query = _editSearch->text().trimmed();
		auto visible = [&query](const QString& hay)
			{ return query.isEmpty() || hay.contains(query, Qt::CaseInsensitive); };

		QList<int> visibleNative;
		for (int i = 0; i < _rows.size(); ++i)
			if (visible(_rows.at(i).caseName + ' ' + _rows.at(i).frameText))
				visibleNative.append(i);
		QList<int> visibleDerived;
		for (int i = 0; i < _derivedRows.size(); ++i)
		{
			const DerivedRow& dr = _derivedRows.at(i);
			if (visible(dr.name + ' ' + dr.frameText))
				visibleDerived.append(i);
		}

		_tableLinear->setUpdatesEnabled(false);
		_tableLinear->setRowCount(0);      //行移除时旧跨列自动清除
		_tableLinear->clearContents();

		auto appendEmptyRow = [this](const QString& text)
			{
				QTableWidgetItem* empty = new QTableWidgetItem;
				empty->setFlags(Qt::ItemIsEnabled);
				empty->setTextAlignment(Qt::AlignCenter);
				empty->setForeground(QBrush(QColor(UiPalette::mutedHex())));
				QFont f = empty->font();
				f.setPixelSize(UiMetrics::helperFontSize());
				empty->setFont(f);
				empty->setText(text);
				_tableLinear->setItem(0, 0, empty);
				_tableLinear->setSpan(0, 0, 1, 4);
			};

		auto appendNativeRow = [this](int visual, int idx)
			{
				const NativeRow& r = _rows.at(idx);
				QCheckBox* box = centeredCheckBox(_tableLinear);
				box->setChecked(r.enabled);
				box->setToolTip(_langEn
					? QString("Include %1 %2 in superposition").arg(r.caseName, r.frameText)
					: QString::fromUtf8("参与线性叠加 %1 %2").arg(r.caseName, r.frameText));
				connect(box, &QCheckBox::toggled, this, [this, idx](bool on)
					{
						if (_rendering || idx >= _rows.size()) return;
						_rows[idx].enabled = on;
						commitDefinition();
						updateActionsState();
					});
				_tableLinear->setCellWidget(visual, 0, box->parentWidget());

				QTableWidgetItem* caseItem = new QTableWidgetItem(r.caseName);
				caseItem->setFlags(Qt::ItemIsEnabled);
				caseItem->setToolTip(r.caseName);
				_tableLinear->setItem(visual, 1, caseItem);

				QTableWidgetItem* frameItem = new QTableWidgetItem(r.frameText);
				frameItem->setFlags(Qt::ItemIsEnabled);
				frameItem->setToolTip(r.frameText);
				frameItem->setData(Qt::UserRole, r.frameId);
				_tableLinear->setItem(visual, 2, frameItem);

				QLineEdit* edit = createScaleEdit(_tableLinear);
				edit->setText(r.scale);
				double dummy = 0.0;
				markScaleValidity(edit, finiteScaleValue(r.scale, dummy));
				edit->setToolTip(r.caseName + ' ' + r.frameText
					+ (_langEn ? QString(" scale") : QString::fromUtf8(" 缩放系数")));
				connect(edit, &QLineEdit::textEdited, this, [this, idx, edit](const QString& text)
					{
						if (_rendering || idx >= _rows.size()) return;
						_rows[idx].scale = text;
						double v = 0.0;
						markScaleValidity(edit, finiteScaleValue(text, v));
						commitDefinition();
						updateActionsState();
					});
				_tableLinear->setCellWidget(visual, 3, edit);
			};

		//派生组头：这一组装的是所有类型的派生工况（原型 sources() 的 derived 组，文案同步序列/包络面板）
		auto appendGroupHeader = [this](int visual)
			{
				const QStringList captions
					= { QString(), (_langEn ? QString("Derived Case") : QString::fromUtf8("派生工况")),
						(_langEn ? QString("Frame") : QString::fromUtf8("帧")),
						(_langEn ? QString("Scale") : QString::fromUtf8("缩放系数")) };
				for (int c = 0; c < 4; ++c)
				{
					QTableWidgetItem* it = new QTableWidgetItem(captions.at(c));
					it->setFlags(Qt::ItemIsEnabled);
					it->setBackground(QBrush(QColor(UiPalette::headerHex())));
					it->setForeground(QBrush(QColor(UiPalette::labelHex())));
					_tableLinear->setItem(visual, c, it);
				}
			};

		auto appendDerivedRow = [this](int visual, int idx)
			{
				const DerivedRow& dr = _derivedRows.at(idx);
				typedef DerivedRow::SourceItem SourceItem;
				const bool isCurrent = dr.state == SourceItem::State::Current;
				const bool unconfigured = dr.state == SourceItem::State::Unconfigured;
				const bool notReferenceable = dr.state == SourceItem::State::NotReferenceable;

				QCheckBox* box = centeredCheckBox(_tableLinear);
				box->setChecked(dr.enabled);
				//行级禁用预判（对齐步序列/包络面板）：当前/待配置/不可引用恒禁；环/超两层
				//在勾选前即可见——已勾选行不强制禁用（原因挂 tooltip，取消勾选后转禁用），
				//提交侧 store 校验仍兜底
				QString denied;
				if (isCurrent)
					denied = _langEn
					? QString("The current case cannot reference itself.")
					: QString::fromUtf8("当前工况不能作为自身来源。");
				else if (unconfigured)
					denied = _langEn
					? QString("This derived case is not configured yet; configure it first.")
					: QString::fromUtf8("该派生工况待配置，请先配置有效来源。");
				else if (notReferenceable)
					denied = _langEn
					? QString("Scalar operation cases cannot be referenced.")
					: QString::fromUtf8("标量运算不允许被引用。");
				else if (!dr.missing)
					denied = derivedRowDeniedReason(dr.defId);
				if (!denied.isEmpty())
					box->setToolTip(denied);
				if (isCurrent || unconfigured || notReferenceable || (!denied.isEmpty() && !dr.enabled))
					box->setEnabled(false);
				if (box->isEnabled())
				{
					connect(box, &QCheckBox::toggled, this, [this, idx](bool on)
					{
						if (_rendering || idx >= _derivedRows.size()) return;
						_derivedRows[idx].enabled = on;
						commitDefinition();
						updateActionsState();
					});
				}
				_tableLinear->setCellWidget(visual, 0, box->parentWidget());

				//失效行：定义里存着这条引用，但对方已没有对应的那一步
				QString nameText = dr.name;
				if (dr.missing)
					nameText += _langEn ? QString(" (source unavailable)") : QString::fromUtf8("（来源不可用）");
				QTableWidgetItem* nameItem = new QTableWidgetItem(nameText);
				nameItem->setFlags(Qt::ItemIsEnabled);
				nameItem->setToolTip(nameText);
				nameItem->setData(Qt::UserRole, dr.defId);
				_tableLinear->setItem(visual, 1, nameItem);

				QTableWidgetItem* frameItem = new QTableWidgetItem(dr.frameText);
				frameItem->setFlags(Qt::ItemIsEnabled);
				frameItem->setToolTip(dr.frameText);
				_tableLinear->setItem(visual, 2, frameItem);

				QWidget* cell = new QWidget(_tableLinear);
				QHBoxLayout* cellLayout = new QHBoxLayout(cell);
				cellLayout->setContentsMargins(UiMetrics::choiceGap(), 0, 0, 0);
				cellLayout->setSpacing(UiMetrics::choiceGap());
				auto statusLabel = [cell](const QString& text)
					{
						QLabel* label = new QLabel(text, cell);
						label->setStyleSheet(QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;}")
							.arg(UiPalette::mutedHex()).arg(UiMetrics::bodyFontSize()));
						return label;
					};
				auto editButton = [this, cell, &dr]()
					{
						QPushButton* editBtn = new QPushButton(cell);
						editBtn->setFixedSize(24, 24);
						editBtn->setIcon(pencilIcon());
						editBtn->setStyleSheet("QPushButton{background:transparent;border:0;}");
						editBtn->setToolTip((_langEn ? QString("Edit ") : QString::fromUtf8("编辑")) + dr.name);
						return editBtn;
					};
				//跳转编辑该派生定义：先提交当前草稿，由 hub 按类型挂对应面板
				auto wireEditButton = [this, &dr](QPushButton* editBtn)
					{
						editBtn->setCursor(Qt::PointingHandCursor);
						const int target = dr.defId;
						connect(editBtn, &QPushButton::clicked, this, [this, target]()
							{
								commitDefinition();
								mPostInfoHub::getInstance()->editDerivedCase(target);
							});
					};
				if (isCurrent)
				{
					QPushButton* editBtn = editButton();
					wireEditButton(editBtn);
					editBtn->setEnabled(false);
					editBtn->setToolTip(_langEn ? QString("Currently editing") : QString::fromUtf8("当前正在编辑"));
					cellLayout->addWidget(statusLabel(_langEn ? QString("Current") : QString::fromUtf8("当前")));
					cellLayout->addStretch();
					cellLayout->addWidget(editBtn);
				}
				else if (unconfigured || notReferenceable || dr.missing)
				{
					QPushButton* editBtn = editButton();
					wireEditButton(editBtn);
					const QString status = unconfigured
						? (_langEn ? QString("Not configured") : QString::fromUtf8("待配置"))
						: notReferenceable
							? (_langEn ? QString("Disabled") : QString::fromUtf8("禁用"))
							: (_langEn ? QString("Stale") : QString::fromUtf8("已失效"));
					cellLayout->addWidget(statusLabel(status));
					cellLayout->addStretch();
					cellLayout->addWidget(editBtn);
				}
				else
				{
					QLineEdit* edit = createScaleEdit(cell);
					edit->setText(dr.scale);
					double dummy = 0.0;
					markScaleValidity(edit, finiteScaleValue(dr.scale, dummy));
					connect(edit, &QLineEdit::textEdited, this, [this, idx, edit](const QString& text)
						{
							if (_rendering || idx >= _derivedRows.size()) return;
							_derivedRows[idx].scale = text;
							double v = 0.0;
							markScaleValidity(edit, finiteScaleValue(text, v));
							commitDefinition();
							updateActionsState();
						});
					cellLayout->addWidget(edit, 1);
					QPushButton* editBtn = editButton();
					wireEditButton(editBtn);
					cellLayout->addWidget(editBtn);
				}
				_tableLinear->setCellWidget(visual, 3, cell);
			};

		const bool anyRows = !_rows.isEmpty() || !_derivedRows.isEmpty();
		if (!anyRows || (visibleNative.isEmpty() && visibleDerived.isEmpty()))
		{
			_tableLinear->setRowCount(1);
			appendEmptyRow(anyRows
				? (_langEn ? QString("No matching cases") : QString::fromUtf8("无匹配的工况"))
				: (_langEn ? QString("No cases yet") : QString::fromUtf8("暂无工况")));
		}
		else
		{
			int visual = 0;
			const int nativeCount = visibleNative.size() + visibleDerived.size() + (visibleDerived.isEmpty() ? 0 : 1);
			_tableLinear->setRowCount(nativeCount);
			for (int idx : visibleNative)
				appendNativeRow(visual++, idx);
			if (!visibleDerived.isEmpty())
			{
				appendGroupHeader(visual++);
				for (int idx : visibleDerived)
					appendDerivedRow(visual++, idx);
			}
		}

		//表格高度：min 表头+6 数据行(=M2 184) / max 表头+20 数据行，超出滚动（原型 table-wrap 7~21 行）
		const int rowH = UiMetrics::controlHeight();
		const int headH = UiMetrics::baseH();
		_tableLinear->setFixedHeight(qBound(headH + 6 * rowH + 2, headH + _tableLinear->rowCount() * rowH + 2, headH + 20 * rowH + 2));

		_tableLinear->setUpdatesEnabled(true);
		_rendering = false;
		updateActionsState();
	}

	void mPostLinearSuperpositionPanel::updateActionsState()
	{
		if (_btnSelectAll == nullptr) return;
		const QString query = _editSearch->text().trimmed();
		auto visible = [&query](const QString& hay)
			{ return query.isEmpty() || hay.contains(query, Qt::CaseInsensitive); };

		int selectable = 0, selected = 0, hiddenSelected = 0;
		bool all = true;
		for (const NativeRow& r : _rows)
		{
			const bool vis = visible(r.caseName + ' ' + r.frameText);
			if (r.enabled)
			{
				++selected;
				if (!vis) ++hiddenSelected;
			}
			if (vis) { ++selectable; if (!r.enabled) all = false; }
		}
		for (const DerivedRow& dr : _derivedRows)
		{
			//当前/待配置/不可引用/失效行不可选，不计入（复选恒禁用或不该再勾）
			if (dr.state != DerivedRow::SourceItem::State::Normal || dr.missing)
				continue;
			const bool vis = visible(dr.name + ' ' + dr.frameText);
			if (dr.enabled)
			{
				++selected;
				if (!vis) ++hiddenSelected;
			}
			if (vis && derivedRowDeniedReason(dr.defId).isEmpty()) { ++selectable; if (!dr.enabled) all = false; }
		}

		_btnSelectAll->setEnabled(selectable > 0);
		_btnSelectAll->setText((selectable > 0 && all)
			? (_langEn ? QString("None") : QString::fromUtf8("取消"))
			: (_langEn ? QString("All") : QString::fromUtf8("全选")));
		_labelCount->setText((_langEn ? QString("Selected %1") : QString::fromUtf8("已选 %1 项")).arg(selected)
			+ (hiddenSelected > 0
				? (_langEn ? QString(" (%1 hidden by filter)").arg(hiddenSelected)
						   : QString::fromUtf8("（筛选外 %1 项）").arg(hiddenSelected))
				: QString()));
		_editBatchScale->setEnabled(selected > 0);
		_btnSetScale->setEnabled(selected > 0);
	}

	void mPostLinearSuperpositionPanel::setFeedback(const QString& text, bool error)
	{
		if (_labelFeedback == nullptr) return;
		_labelFeedback->setText(text);
		_labelFeedback->setStyleSheet(QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;}")
			.arg(error ? UiPalette::errorHex() : UiPalette::mutedHex())
			.arg(UiMetrics::helperFontSize()));
		//整行摘除/插回（QFormLayout 行隐藏仍摊行距，见 FoldSection::setRowVisible 注释）
		_nativeFold->setRowVisible(_labelFeedback, !text.isEmpty());
	}

	bool mPostLinearSuperpositionPanel::commitDefinition()
	{
		mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
		const QList<PostWindow::DerivedCaseDefinition> defs = currentDefs();
		//引用目标可以是任何类型的定义：查目标、建引用图都用全类型定义集
		const QList<PostWindow::DerivedCaseDefinition> allDefs = store.definitions(_storeKey);
		const PostWindow::DerivedCaseDefinition* editing = defById(defs, _editingId);
		if (editing == nullptr) return false;

		//名称：空/重名拒绝（原型 commit 校验链；名称域为同桶全 kind 共用）
		const QString name = _editName->text().trimmed();
		if (name.isEmpty())
		{
			setFeedback(_langEn ? QString("Enter a derived case name.") : QString::fromUtf8("请输入派生工况名称。"), true);
			return false;
		}
		if (store.nameExists(_storeKey, name, _editingId))
		{
			setFeedback(_langEn ? QString("This derived case name already exists.") : QString::fromUtf8("该派生工况名称已存在。"), true);
			return false;
		}

		//启用行缩放系数必须为有限数值
		for (const NativeRow& r : _rows)
			if (r.enabled)
			{
				double v = 0.0;
				if (!finiteScaleValue(r.scale, v))
				{
					setFeedback(_langEn ? QString("Scale factors of selected cases must be finite numbers.")
										: QString::fromUtf8("所选工况的缩放系数须为有限数值。"), true);
					return false;
				}
			}
		//启用行里的派生引用必须仍然可选：失效/待配置/不可引用的行还勾着就拒绝提交，
		//由用户取消勾选（步序列/包络面板同款）
		for (const DerivedRow& dr : _derivedRows)
		{
			if (!dr.enabled || dr.defId == _editingId) continue;
			if (dr.missing)
			{
				setFeedback(_langEn ? QString("A selected source case is unavailable. Re-select sources.")
									: QString::fromUtf8("所选来源工况不可用，请重新选择。"), true);
				return false;
			}
			if (dr.state == DerivedRow::SourceItem::State::Unconfigured)
			{
				setFeedback(_langEn ? QString("This derived case is not configured yet; configure it first.")
									: QString::fromUtf8("该派生工况待配置，请先配置有效来源。"), true);
				return false;
			}
			if (dr.state == DerivedRow::SourceItem::State::NotReferenceable)
			{
				setFeedback(_langEn ? QString("Scalar operation cases cannot be referenced.")
									: QString::fromUtf8("标量运算不允许被引用。"), true);
				return false;
			}
			double v = 0.0;
			if (!finiteScaleValue(dr.scale, v))
			{
				setFeedback(_langEn ? QString("Scale factors of selected cases must be finite numbers.")
									: QString::fromUtf8("所选工况的缩放系数须为有限数值。"), true);
				return false;
			}
		}

		//快照提交（规范化为 store 定义）：启用的原生来源 + 派生引用
		PostWindow::DerivedCaseDefinition def = *editing;
		def.name = name;
		def.rows.clear();
		for (const NativeRow& r : _rows)
		{
			if (!r.enabled) continue;
			PostWindow::DerivedSourceRow row;
			row.id = QString::number(r.frameId);
			row.name = r.caseName;
			row.frame = r.frameText;
			row.scale = r.scale.trimmed();
			row.frameId = r.frameId;
			def.rows.append(row);
		}
		//派生引用行：行号带上被引用定义 id 与子行 id，引擎据此定位到对方的那一帧
		for (const DerivedRow& dr : _derivedRows)
		{
			if (!dr.enabled || dr.defId == _editingId || dr.missing) continue;
			if (dr.state != DerivedRow::SourceItem::State::Normal) continue;
			PostWindow::DerivedSourceRow row;
			row.id = dr.rowId;
			row.name = dr.name;
			row.frame = dr.frameText;
			row.scale = dr.scale.trimmed();
			row.isDerived = true;
			row.derivedId = dr.defId;
			def.rows.append(row);
		}
		def.configured = !def.rows.isEmpty();

		//整体引用校验（原型 validateDefinition 收敛为 store::checkReferences：
		//编辑草稿以 draftRefs 模拟，无需先写回再回滚）
		QList<int> draftRefs;
		for (const PostWindow::DerivedSourceRow& row : def.rows)
			if (row.isDerived && row.derivedId > 0)
				draftRefs << row.derivedId;
		switch (store.checkReferences(allDefs, _editingId, draftRefs))
		{
		case mPostDerivedCaseStore::ReferenceError::MissingTarget:
			setFeedback(_langEn ? QString("A referenced derived case is unavailable; reselect it.")
								: QString::fromUtf8("所选派生工况不可用，请重新选择。"), true);
			return false;
		case mPostDerivedCaseStore::ReferenceError::Cycle:
			setFeedback(_langEn ? QString("Derived cases cannot reference themselves or form cycles.")
								: QString::fromUtf8("不能引用自身或形成循环引用。"), true);
			return false;
		case mPostDerivedCaseStore::ReferenceError::DepthExceeded:
			setFeedback(_langEn ? QString("Derived cases can reference at most two levels.")
								: QString::fromUtf8("最多支持两层派生工况引用。"), true);
			return false;
		case mPostDerivedCaseStore::ReferenceError::ScalarNotReferenceable:
			setFeedback(_langEn ? QString("Scalar operation cases cannot be referenced.")
								: QString::fromUtf8("标量运算不允许被引用。"), true);
			return false;
		default:
			break;
		}

		store.updateDefinition(_storeKey, def);
		setFeedback(QString());
		return true;
	}

	void mPostLinearSuperpositionPanel::applyEditingDefToRows()
	{
		//先全部清成未勾，再按定义回填——否则上一个编辑定义的勾选会留到这一个里
		for (NativeRow& r : _rows)
		{
			r.enabled = false;
			r.scale = QStringLiteral("1");
		}
		for (DerivedRow& dr : _derivedRows)
		{
			dr.enabled = false;
			dr.scale = QStringLiteral("1");
		}
		const QList<PostWindow::DerivedCaseDefinition> defs = currentDefs();
		const PostWindow::DerivedCaseDefinition* def = defById(defs, _editingId);
		if (def == nullptr) return;
		//已保存启用行回填勾选/系数：原生按帧号，派生引用按行号
		QHash<int, QString> scaleByFrame;
		for (const PostWindow::DerivedSourceRow& row : def->rows)
		{
			if (row.isDerived)
				continue;
			scaleByFrame.insert(row.frameId, row.scale);
		}
		for (NativeRow& r : _rows)
			if (scaleByFrame.contains(r.frameId))
			{
				r.enabled = true;
				r.scale = scaleByFrame.value(r.frameId);
			}
		for (const PostWindow::DerivedSourceRow& row : def->rows)
		{
			if (!row.isDerived) continue;
			DerivedRow* match = nullptr;
			for (DerivedRow& dr : _derivedRows)
				if (dr.rowId == row.id)
				{
					match = &dr;
					break;
				}
			if (match != nullptr)
			{
				match->enabled = true;
				match->scale = row.scale;
				continue;
			}
			//定义里有、当前来源表里没有的派生引用：保留为失效行（仍勾选，提交时被校验拦截）
			DerivedRow stale;
			stale.defId = row.derivedId;
			stale.rowId = row.id;
			stale.name = row.name;
			stale.frameText = row.frame;
			stale.scale = row.scale;
			stale.enabled = true;
			stale.missing = true;
			_derivedRows.append(stale);
		}
	}

	void mPostLinearSuperpositionPanel::updateCurrentRowName()
	{
		if (_tableLinear == nullptr || _editingId < 0) return;
		const QString name = _editName->text().trimmed();
		for (int r = 0; r < _tableLinear->rowCount(); ++r)
		{
			QTableWidgetItem* it = _tableLinear->item(r, 1);
			if (it != nullptr && it->data(Qt::UserRole).isValid() && it->data(Qt::UserRole).toInt() == _editingId)
			{
				it->setText(name);
				it->setToolTip(name);
				return;
			}
		}
	}

	void mPostLinearSuperpositionPanel::syncDerivedRows()
	{
		//行集取全类型定义的共用枚举；失效行不带过来（applyEditingDefToRows 会按定义补回）
		QHash<QString, DerivedRow> previousByRowId;
		for (const DerivedRow& dr : _derivedRows)
			if (!dr.missing)
				previousByRowId.insert(dr.rowId, dr);
		_derivedRows.clear();
		const QList<DerivedCaseDefinition> allDefs = _storeKey < 0
			? QList<DerivedCaseDefinition>() : mPostDerivedCaseStore::instance().definitions(_storeKey);
		const QList<mPostDerivedCaseStore::DerivedSourceItem> items =
			mPostDerivedCaseStore::derivedSourceItems(allDefs, _editingId, _langEn);
		for (const mPostDerivedCaseStore::DerivedSourceItem& item : items)
		{
			DerivedRow row;
			row.defId = item.defId;
			row.rowId = item.rowId;
			row.name = item.name;
			row.frameText = item.frame;
			row.state = item.state;
			//行号相同保留既有勾选/系数；新行默认未选
			if (previousByRowId.contains(item.rowId))
			{
				row.enabled = previousByRowId.value(item.rowId).enabled;
				row.scale = previousByRowId.value(item.rowId).scale;
			}
			_derivedRows.append(row);
		}
		//当前编辑行恒不启用（防自引用）
		for (DerivedRow& dr : _derivedRows)
			if (dr.defId == _editingId) { dr.enabled = false; dr.scale = QStringLiteral("1"); }
	}

	QList<PostWindow::DerivedCaseDefinition> mPostLinearSuperpositionPanel::currentDefs() const
	{
		if (_storeKey < 0)
			return {};
		return mPostDerivedCaseStore::instance().definitions(_storeKey, DerivedCaseKind::Superposition);
	}

	QString mPostLinearSuperpositionPanel::derivedRowDeniedReason(int candidateDefId) const
	{
		/*
		* 行级禁用预判（批次C）：以"当前勾选的派生引用集 + candidate 行"模拟
		* store::checkReferences（编辑草稿模拟，步序列/包络面板同款机制），
		* 环/两层上限在勾选前即可见。
		*/
		QList<int> draftRefs;
		for (const DerivedRow& dr : _derivedRows)
			if (dr.enabled && dr.defId != _editingId && dr.defId != candidateDefId)
				draftRefs << dr.defId;
		const mPostDerivedCaseStore::ReferenceError error =
			mPostDerivedCaseStore::checkReferences(
				mPostDerivedCaseStore::instance().definitions(_storeKey),
				_editingId, draftRefs, candidateDefId);
		switch (error)
		{
		case mPostDerivedCaseStore::ReferenceError::MissingTarget:
			return _langEn ? QString("The selected derived case is unavailable. Re-select it.")
						   : QString::fromUtf8("所选派生工况不可用，请重新选择。");
		case mPostDerivedCaseStore::ReferenceError::Cycle:
			return _langEn ? QString("Self-reference or circular reference is not allowed.")
						   : QString::fromUtf8("不能引用自身或形成循环引用。");
		case mPostDerivedCaseStore::ReferenceError::DepthExceeded:
			return _langEn ? QString("Derived cases can reference at most two levels.")
						   : QString::fromUtf8("最多支持两层派生工况引用。");
		case mPostDerivedCaseStore::ReferenceError::ScalarNotReferenceable:
			return _langEn ? QString("Scalar operation cases cannot be referenced.")
						   : QString::fromUtf8("标量运算不允许被引用。");
		default:
			return QString();
		}
	}

	void mPostLinearSuperpositionPanel::newLinearPanel(int caseid)
	{
		Q_UNUSED(caseid);	//旧 db 时代的工况库 id，corpus 独立桥后上下文按激活视口名键解析

		//上下文解析（步序列/包络面板同径）：激活视口→postName→q 会话判活
		_postName.clear();
		REBUILD_PostRend* activeRend = getCVM->getPostRenderWidget();
		if (activeRend && activeRend->getPostRender())
		{
			const QString postName = activeRend->getPostDataName();
			if (!postName.isEmpty())
			{
				const auto q = MIOFile::findPostCorpusQuery(postName);
				if (q && q->valid())
				{
					_postName = postName;
					_storeKey = getCVM->getModelData()->getModelDataID();	//store 桶键随入口更新
				}
			}
		}
		if (_postName.isEmpty())
			return;

		//历史链先行（口径同旧版）：emit → 树端 slot_updateLinearSuperpositionTree →
		//editLinear → setCurViewName 绑定源云图视口（_curViewName 就位后行集才取得到
		//正确的云图变量；跨结果库时其内部已重建行集；store 桶为空时其兜底分支会
		//建首个定义——置位 _fallbackCreated 供下方判重，避免本次入口双建）
		_fallbackCreated = false;
		MechCommon::mMechGlobalSignals::getInstance()->createLinearSuperpositionSig();

		//每次入口=新建派生工况定义（原型 createDerivedCase），命名"线性叠加-N"避开已有
		if (!_fallbackCreated)
		{
			PostWindow::DerivedCaseDefinition def;
			def.kind = DerivedCaseKind::Superposition;
			def.name = mPostDerivedCaseStore::instance().uniqueName(_storeKey,
				_langEn ? QString("Superposition") : QString::fromUtf8("线性叠加"));
			const int newId = mPostDerivedCaseStore::instance().appendDefinition(_storeKey, def);
			if (newId >= 0)
			{
				_editingId = newId;
				syncDerivedRows();
			}
		}
		//定义集须用具名局部持有：defById 返回指向列表元素的指针，直接喂临时量
		//（defById(currentDefs(),...)）时临时 QList 在分号处销毁——COW 共享缓冲
		//随存储桶变更/引用归零被释放后即为悬空指针（2026-11-13 崩溃：setText
		//读到 0xDD 调试堆填充，Debug 崩 0xC0000005 读 0xFFFF...F）
		const QList<PostWindow::DerivedCaseDefinition> defs = currentDefs();
		const PostWindow::DerivedCaseDefinition* editing = defById(defs, _editingId);
		if (editing == nullptr) return;
		_editName->setText(editing->name);
		setFeedback(QString());

		//行集重建（_curViewName 已就位；新定义无启用行=全不勾）并渲染
		rebuildRows();
	}

	void mPostLinearSuperpositionPanel::rebuildRows()
	{
		// corpus 独立桥：行集按 q 会话重建（qCaseGroups 工况×帧，帧号直存行内
		// 供生成链按帧读数——旧 getCaseFrameNamesAndIDs 的 q 对等）
		_rowsPostKey = _postName;
		_rows.clear();
		if (!_postName.isEmpty())
		{
			const auto q = MIOFile::findPostCorpusQuery(_postName);
			if (q && q->valid())
			{
				const std::vector<std::pair<QString, std::vector<int>>> groups = qCaseGroups(*q);
				QStringList caseNames;
				for (const auto& g : groups)
					caseNames << g.first;
				for (const QString& caseName : naturalSorted(caseNames))
				{
					for (const auto& g : groups)
					{
						if (g.first != caseName)
							continue;
						for (int f : g.second)
						{
							NativeRow row;
							row.frameId = f;
							row.caseName = caseName;
							row.frameText = qFrameDisplayName(*q, f);	//完整显示串（含 Time 尾巴，旧链同款）
							_rows.append(row);
						}
					}
				}
			}
		}
		syncDerivedRows();
		applyEditingDefToRows();
		renderTable();
	}

	void mPostLinearSuperpositionPanel::setCurViewName(const QString& viewName)
	{
		_curViewName = viewName;

		//重定位结果库（视口/模型漂移防护；口径同 mPostSetPanel::updateContextByViewName）
		REBUILD_PostRend* rend = getCVM->getPostRenderByViewName(viewName);
		if (rend != nullptr)
		{
			// corpus 独立桥：视口→postName→q 会话判活；跨结果库（postName 漂移）
			//时行集随库重建（rebuildRows 内含渲染）
			const QString postName = rend->getPostDataName();
			const auto q = MIOFile::findPostCorpusQuery(postName);
			if (!postName.isEmpty() && q && q->valid())
			{
				_storeKey = getCVM->getModelData()->getModelDataID();
				if (_postName != postName)
				{
					_postName = postName;
					rebuildRows();
				}
			}
		}

		//定义集恢复/兜底（两路径共用）：空则建首个定义；编辑定义失效则回到最新定义
		QList<PostWindow::DerivedCaseDefinition> defs = currentDefs();
		if (defs.isEmpty())
		{
			PostWindow::DerivedCaseDefinition def;
			def.kind = DerivedCaseKind::Superposition;
			def.name = mPostDerivedCaseStore::instance().uniqueName(_storeKey,
				_langEn ? QString("Superposition") : QString::fromUtf8("线性叠加"));
			const int newId = mPostDerivedCaseStore::instance().appendDefinition(_storeKey, def);
			if (newId < 0)
			{
				renderTable();
				return;
			}
			_editingId = newId;
			syncDerivedRows();
			_editName->setText(def.name);
			_fallbackCreated = true;   //newLinearPanel 判重用（emit 同步返回后读）
		}
		else if (defById(defs, _editingId) == nullptr)
		{
			_editingId = defs.last().id;
			_editName->setText(defs.last().name);
			applyEditingDefToRows();
		}
		renderTable();
	}

	void mPostLinearSuperpositionPanel::editDefinitionById(int definitionId)
	{
		//树"派生工况"分支单击回编（批次A0）：绑定当前后处理上下文（有后处理
		//视口时重建行集）后装载目标定义进入编辑
		REBUILD_PostRend* rend = getCVM->getPostRenderWidget();
		if (rend != nullptr && rend->getPostRender() != nullptr)
		{
			const QString postName = rend->getPostDataName();
			const auto q = MIOFile::findPostCorpusQuery(postName);
			if (!postName.isEmpty() && q && q->valid())
			{
				_storeKey = getCVM->getModelData()->getModelDataID();
				if (_postName != postName)
				{
					_postName = postName;
					rebuildRows();
				}
			}
		}
		const QList<PostWindow::DerivedCaseDefinition> defs = currentDefs();
		const PostWindow::DerivedCaseDefinition* def = defById(defs, definitionId);
		if (def == nullptr || def->kind != DerivedCaseKind::Superposition)
			return;
		_editingId = def->id;
		_editName->setText(def->name);
		syncDerivedRows();
		applyEditingDefToRows();
		setFeedback(QString());
		renderTable();
	}

	QString mPostLinearSuperpositionPanel::getCloudViewName(QString view)
	{
		//源云图定位：优先管理器关系（LinearInfo.viewName → resultId → CloudItem.viewName）
		//——显示名接管后视口名不再携带 "_Linear<N>" 后缀，名字解析只作兜底
		//（派生视口创建信号先于 addItem 登记的窗口期，彼时视口名仍带后缀）
		const QString byInfo = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post)
			.getCloudViewNameByView(PostData::ItemType::LinearItem, view);
		if (!byInfo.isEmpty())
			return byInfo;
		QRegularExpression re("^(.*)(_Linear\\d+)$");
		QRegularExpressionMatch match = re.match(view);
		if (match.hasMatch()) {
			return match.captured(1);
		}
		return view;
	}


	void mPostLinearSuperpositionPanel::setShowMode()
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

	void mPostLinearSuperpositionPanel::slot_debugDerivedReferenceE2E()
	{
		mPostStepSequencePanel::debugDerivedReferenceE2E(this, nullptr);
		//定义集变了：派生行集按它重建，当前编辑定义的勾选照旧回填
		syncDerivedRows();
		applyEditingDefToRows();
		renderTable();
		debugDerivedRestoreSelfCheck();
	}

	void mPostLinearSuperpositionPanel::slot_debugAllVariableE2E()
	{
		mPostStepSequencePanel::debugAllVariableE2E(this);
		//定义集变了：派生行集按它重建，当前编辑定义的勾选照旧回填
		syncDerivedRows();
		applyEditingDefToRows();
		renderTable();
	}

	void mPostLinearSuperpositionPanel::debugDerivedRestoreSelfCheck()
	{
		if (_storeKey < 0)
			return;
		const auto countEnabled = [this](QString* firstScale, QString* secondScale)
		{
			int count = 0;
			for (const DerivedRow& dr : _derivedRows)
			{
				if (!dr.enabled)
					continue;
				if (count == 0 && firstScale != nullptr)
					*firstScale = dr.scale;
				if (count == 1 && secondScale != nullptr)
					*secondScale = dr.scale;
				++count;
			}
			return count;
		};

		//自检期间换掉编辑中的定义，结束后换回来，截图仍是正常状态
		const int keepEditing = _editingId;
		const QString keepName = _editName->text();
		mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
		DerivedCaseDefinition first;
		first.kind = DerivedCaseKind::Superposition;
		first.name = QStringLiteral("E2E-restore-1");
		DerivedCaseDefinition second = first;
		second.name = QStringLiteral("E2E-restore-2");
		const int idFirst = store.appendDefinition(_storeKey, first);
		const int idSecond = store.appendDefinition(_storeKey, second);
		bool committed = false, saved = false, scaleOk = false;
		int leaked = -1, restored = -1;
		if (idFirst > 0 && idSecond > 0)
		{
			//在第一条上勾两个可选的派生引用，系数分别设 2 和 -1，然后提交
			_editingId = idFirst;
			_editName->setText(first.name);
			syncDerivedRows();
			applyEditingDefToRows();
			QStringList refRowIds;
			for (DerivedRow& dr : _derivedRows)
			{
				if (dr.state != DerivedRow::SourceItem::State::Normal || dr.missing)
					continue;
				dr.enabled = true;
				dr.scale = (refRowIds.size() == 0) ? QStringLiteral("2") : QStringLiteral("-1");
				refRowIds << dr.rowId;
				if (refRowIds.size() == 2)
					break;
			}
			committed = refRowIds.size() == 2 && commitDefinition();
			DerivedCaseDefinition stored;
			saved = committed && store.definition(_storeKey, idFirst, &stored) && stored.rows.size() == 2
				&& stored.rows.at(0).isDerived && stored.rows.at(0).id == refRowIds.at(0)
				&& stored.rows.at(0).scale == QStringLiteral("2")
				&& stored.rows.at(1).id == refRowIds.at(1) && stored.rows.at(1).scale == QStringLiteral("-1");

			//切到第二条：不能带着第一条的勾选
			_editingId = idSecond;
			_editName->setText(second.name);
			syncDerivedRows();
			applyEditingDefToRows();
			leaked = countEnabled(nullptr, nullptr);

			//切回第一条：两条引用连同系数原样恢复
			_editingId = idFirst;
			_editName->setText(first.name);
			syncDerivedRows();
			applyEditingDefToRows();
			QString scale1, scale2;
			restored = countEnabled(&scale1, &scale2);
			scaleOk = scale1 == QStringLiteral("2") && scale2 == QStringLiteral("-1");
		}
		const bool pass = committed && saved && leaked == 0 && restored == 2 && scaleOk;
		qDebug().noquote() << (pass ? QStringLiteral("E2E PASS") : QStringLiteral("E2E FAIL"))
			<< QStringLiteral("linear panel restores derived references after switching definitions")
			<< QStringLiteral("committed=%1 saved=%2 leaked=%3 restored=%4 scaleOk=%5")
				.arg(QString::number(committed), QString::number(saved), QString::number(leaked),
					QString::number(restored), QString::number(scaleOk));

		if (idSecond > 0)
			store.removeDefinition(_storeKey, idSecond);
		if (idFirst > 0)
			store.removeDefinition(_storeKey, idFirst);
		_editingId = keepEditing;
		_editName->setText(keepName);
		syncDerivedRows();
		applyEditingDefToRows();
		renderTable();
	}

	void mPostLinearSuperpositionPanel::slot_generateLinear()
	{
		//提交当前编辑（名称/缩放校验失败即中止，反馈行已提示）
		if (!commitDefinition()) return;

		REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
		if (rebuildPostRend == nullptr) return;

		auto  postRender = rebuildPostRend->getPostRender();
		if (postRender == nullptr) return;

		QString postName = rebuildPostRend->getPostDataName();

		//当前编辑定义（名称=物化工况名；kind 防御）
		PostWindow::DerivedCaseDefinition def;
		if (!mPostDerivedCaseStore::instance().definition(_storeKey, _editingId, &def)
			|| def.kind != DerivedCaseKind::Superposition)
			return;
		if (def.rows.isEmpty())
		{
			setFeedback(_langEn ? QString("Select at least one case first.") : QString::fromUtf8("请先勾选参与叠加的工况。"), true);
			return;
		}

		//读取变量：源云图视口 guidata（线性视口不持云图变量态）
		QString cloudView = getCloudViewName(_curViewName);
		mPostGUIData* cloudData = getCVM->getGUIDataByViewName(cloudView);
		if (cloudData == nullptr
			|| cloudData->_cloudVarName.trimmed().isEmpty()
			|| cloudData->_cloudVarName == QStringLiteral("SolidColor"))
		{
			setFeedback(_langEn ? QString("Select a result variable in the cloud map first.")
				: QString::fromUtf8("请先在云图中选择结果变量。"), true);
			return;
		}

		mPostDerivedCaseEngine::GenerateContext ctx;
		ctx.postPathName = postName;	//读数失败文案缀注用（读数按 postName 名键直查）
		ctx.postName = postName;
		ctx.var = cloudData->_cloudVarName;
		ctx.compo = cloudData->_cloudCompo;
		ctx.layer = cloudData->_cloudLayerName;
		ctx.complexMode = cloudData->_cloudComplex;
		ctx.progressParent = this;
		//内存预检：全变量物化按"变量分量数×键数"常驻，预估超阈值时弹确认
		ctx.memoryConfirm = [this](qint64 estimatedBytes, int targetCount)
		{
			return mPostDerivedCaseEngine::confirmDerivedMemory(this, estimatedBytes, targetCount);
		};

		/*
		* corpus 独立桥（族6 重接路径）：叠加结果不再写回源云图首帧（V2 渲染链
		* 读不到该写回值——族6 已知缺口），改为物化派生工况帧（步序列/包络同款，
		* 可见/可播放/可被其它定义引用）。2026-11-25 起全变量物化：来源帧全部
		* 可读的变量×分量各一块，生成后可在派生工况上切变量。
		*/
		QString errMsg;
		mPostDerivedCaseEngine::GenerateReport report;
		if (!mPostDerivedCaseEngine::generateLinearSuperposition(def,
			mPostDerivedCaseStore::instance().definitions(_storeKey), ctx, &errMsg, &report))
		{
			setFeedback(errMsg, true);
			return;
		}

		//生成成功：源云图视口工况下拉切到派生工况（单帧云图，标准链接管显示）。
		//变量身份预置=源变量/分量原样（两级存储，同步序列，见其注释）
		cloudData->_cloudVarName = ctx.var;
		cloudData->_cloudCompo = ctx.compo;
		mPostInfoHub::getInstance()->cloudResultPanel()->selectCaseByName(cloudView, def.name);
		setFeedback(mPostDerivedCaseEngine::generatedFeedback(def.name, report, _langEn,
			QString::fromUtf8("叠加"), QStringLiteral("superposed")));
	}
}
