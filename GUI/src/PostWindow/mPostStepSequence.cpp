#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mPostStepSequence.h"

#include <QElapsedTimer>
#include <QCollator>
#include <QDebug>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPair>
#include <QPen>
#include <QPushButton>
#include <QSet>
#include <QStack>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

#include "UiMetrics.h"
#include <UiPalette.h>

#include "DerivedCase/mPostDerivedCaseStore.h"
#include "DerivedCase/mPostDerivedCaseEngine.h"

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mPhysicalFieldEnum.h"
#include "mPostDataManager.h"
#include "mPostGUIData.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mMechGlobalSignals.h"
#include "mPostInfoHub.h"
#include "mPost3DResult.h"
#include "mxr/view/REBUILD_PostRend.h"
//派生工况镜像登记（批0 F1 修复波）：定义改名联动时 db 与 PostCorpus 两侧同步；
// postBridgeCorpusOf 按 v2 三条件取会话，PostCorpus.h 提供 renameDerivedCase
// 完整定义（经 BasicData 安装树可见）
#include "mPostBridgeAttach.h"
#include "mIMxdbFileNewChain.h"   // postRegistryNameOf 过渡折名（X1 1c；1d 末随 db 消亡）
#include "PostBridge/PostCorpus.h"
#include "PostBridge/PostCorpusQuery.h"  // q 完整类型（resolveContext/rebuildSource 判活与取数）

using namespace MxFunctions;
using namespace MechCommon;
using namespace MechPreData;

namespace PostWindow
{
	namespace
	{
		//颜色令牌（V1.3 原型 #derivedLoadParameters/superposition-* 样式块 --std-* 浅色标准档）；
		//尺寸令牌经 MxFunctions::UiMetrics 取档位值（RebuildFunctions UI 体系，禁就地写死像素）
		const char* kText = "#303313";		//--std-text / --std-label（V1.3 统一主文本）
		const char* kMuted = "#788391";		//--std-muted
		const char* kDisabled = "#A6AFBB";	//--std-disabled
		const char* kBorder = "#DCE2E9";	//--std-border
		const char* kHeadBg = "#E9EDF3";	//--std-header-color（superposition th 底）
		const char* kError = "#BF3434";		//--std-error
		const char* kHover = "#F0F7FF";		//--std-hover

		//操作行文字钮（全选）：透明底、悬停浅蓝（原型 label-defaults-button 族）
		const char* kFooterBtnQss =
			"QPushButton{border:0;background:transparent;color:#303313;border-radius:4px;padding:0 6px;}"
			"QPushButton:hover{background:#F0F7FF;}"
			"QPushButton:disabled{color:#A6AFBB;background:transparent;}";

		//行内缩放系数输入（原型 .superposition-scale：无边框透明底、padding 0 4px、高 24）
		const char* kScaleEditQss =
			"QLineEdit{border:0;background:transparent;padding:0 4px;color:#303313;}";
		//无效数值（原型 aria-invalid 视觉：红字）
		const char* kScaleEditInvalidQss =
			"QLineEdit{border:0;background:transparent;padding:0 4px;color:#BF3434;}";

		//2x 采样绘制线条图标（原型 inline SVG 语义）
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

		//编辑铅笔（原型 ui-edit-icon path "m14 5 5 5M4 20l4-1L20 7a2 2 0 0 0-4-4L4 15z"，16 viewBox：
		//笔身斜线 + 笔尖短边，弧段以两条短线近似，16px 内视觉等效）
		QIcon pencilIcon(const QColor& color)
		{
			return makeIcon(16, color, [](QPainter& p)
				{
					p.drawLine(QPointF(13.5, 5.5), QPointF(18.5, 10.5));
					p.drawLine(QPointF(15.8, 3.2), QPointF(20.8, 8.2));
					p.drawLine(QPointF(15.8, 3.2), QPointF(13.5, 5.5));
					p.drawLine(QPointF(18.5, 10.5), QPointF(20.8, 8.2));
					p.drawLine(QPointF(4, 20), QPointF(8, 19));
					p.drawLine(QPointF(8, 19), QPointF(18.5, 8.5));
				});
		}

		//自然排序（工况/帧名与 mPost3DResult 的 sortQStringList 同语义）
		QStringList naturalSorted(QStringList list)
		{
			QCollator collator;
			collator.setNumericMode(true);
			collator.setCaseSensitivity(Qt::CaseInsensitive);
			std::sort(list.begin(), list.end(), [&collator](const QString& a, const QString& b)
				{ return collator.compare(a, b) < 0; });
			return list;
		}

		//主操作蓝按钮（生成；--std-action/-hover。与 mPostLinearSuperposition 同款，
		//UiPalette 令牌取值——生成钮为软件超原型能力，样式对齐线性叠加范式）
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

		//表格线委托（原型 M2/M3：列间竖线 + 行底线含末行；跨列行不画竖线）
		class GridLineDelegate : public QStyledItemDelegate
		{
		public:
			using QStyledItemDelegate::QStyledItemDelegate;
			void paint(QPainter* painter, const QStyleOptionViewItem& option,
				const QModelIndex& index) const override
			{
				QStyledItemDelegate::paint(painter, option, index);
				painter->save();
				QPen pen(QColor(kBorder), 1.0);
				painter->setPen(pen);
				const QRect r = option.rect;
				//行底线：末行也画（"最后一条数据行保留1px细线"），跨列行（组头/空态）同样画底
				painter->drawLine(QPointF(r.left() + 0.5, r.bottom() - 0.5),
					QPointF(r.right() + 0.5, r.bottom() - 0.5));
				//列间竖线：非最后列、且该行非跨列行（跨列标记 UserRole+2）
				const QAbstractItemModel* model = index.model();
				const bool spanRow = model->data(index, Qt::UserRole + 2).toBool();
				if (!spanRow && index.column() < model->columnCount(index.parent()) - 1)
					painter->drawLine(QPointF(r.right() + 0.5, r.top() + 0.5),
						QPointF(r.right() + 0.5, r.bottom() - 0.5));
				painter->restore();
			}
		};
	}

	mPostStepSequencePanel::mPostStepSequencePanel(QWidget* parent) : mPanelBase(parent)
	{
		setupUI();

		//切换界面语言（随全局语言信号刷新）
		connect(MxFunctions::mGlobalSignals::getInstance(), SIGNAL(updateTranslator(int)),
			this, SLOT(slot_changeLanguage(int)));
		slot_changeLanguage(MAppConfiguration::mAppConfiguration::getInstance()->_language);

		this->setMinimumWidth(319);	//原型侧栏宽（derivedLoadParameters 面板宽，与标签/测量面板同族）
	}

	mPostStepSequencePanel::~mPostStepSequencePanel() = default;

	void mPostStepSequencePanel::setupUI()
	{
		_mainLayout = new QVBoxLayout(this);
		//原型 parameter-panel：内容左右 4、顶部 6（与标签/测量面板同款）
		_mainLayout->setContentsMargins(4, 6, 4, 0);

		const int control = UiMetrics::controlHeight();	//标准档 26

		/********************步序列定义********************/
		_definitionFold = new FoldSection(QString::fromUtf8("步序列定义"), this);

		_nameLabel = new PanelLabel;
		_nameLabel->setText(QString::fromUtf8("派生工况"));
		_editName = new QLineEdit(_definitionFold);
		_editName->setObjectName("stepSeqName");
		_editName->setFixedHeight(control);
		applyNameEditQss(false);
		connect(_editName, &QLineEdit::textChanged, this, &mPostStepSequencePanel::commit);
		_definitionFold->addRow(_nameLabel, _editName);
		_mainLayout->addWidget(_definitionFold);

		/********************工况（来源管理表）********************/
		_nativeFold = new FoldSection(QString::fromUtf8("工况"), this);
		//跨列行几何=表单边距（同标签面板管理组口径）：边距保持 0，底边距 4 补组间距
		if (auto* form = _nativeFold->layout())
		{
			form->setContentsMargins(0, 10, 0, 4);
		}

		//搜索框（原型 superposition-search：全宽 26 高）
		_searchEdit = new QLineEdit(_nativeFold);
		_searchEdit->setObjectName("stepSeqSearch");
		_searchEdit->setClearButtonEnabled(true);
		_searchEdit->setFixedHeight(control);
		_searchEdit->setStyleSheet(
			QString("QLineEdit{background:#FFFFFF;border:1px solid %1;border-radius:%2px;"
				"padding:0 %3px;color:%4;}")
			.arg(kBorder).arg(UiMetrics::zoneRadius()).arg(UiMetrics::menuItemInset()).arg(kText));
		connect(_searchEdit, &QLineEdit::textChanged, this, &mPostStepSequencePanel::slot_searchChanged);
		_nativeFold->addRow(_searchEdit);

		//来源工况表（原型 superposition-table：复选 26 / 原生工况 stretch / 帧 90 / 缩放系数 72）
		_table = new QTableWidget(0, 4, this);
		_table->setObjectName("stepSeqTable");
		//表头 26 高 / 12px / #E9EDF3 底 / #303313 字（V1.3 superposition th 专值；
		//实参与占位符严格一一对应——踩坑 35）
		_table->setStyleSheet(
			QString("QTableWidget{background:#FFFFFF;border:1px solid %1;border-radius:0;"
				"selection-background-color:#E8F3FF;selection-color:%2;}"
				"QHeaderView::section{background:%3;color:%4;font-size:%5px;font-weight:400;height:%6px;"
				"border:0;border-bottom:1px solid %1;border-right:1px solid %1;padding:0 %7px;}")
			.arg(QString(kBorder), QString(kText), QString(kHeadBg), QString(kText))
			.arg(QString::number(UiMetrics::bodyFontSize()))
			.arg(QString::number(control))
			.arg(QString::number(UiMetrics::menuItemInset())));
		_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
		_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
		_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
		_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
		_table->setColumnWidth(0, control);												//复选列 26（--std-manager-row）
		_table->setColumnWidth(2, 5 * 12 + 2 * 7 + 12 + 4);								//帧列 90（原型 col3 公式）
		_table->setColumnWidth(3, 3 * 12 + UiMetrics::quickButtonSize() + 3 * 4);		//缩放列 72（原型 col4 公式）
		_table->setSelectionBehavior(QAbstractItemView::SelectRows);
		_table->setSelectionMode(QAbstractItemView::SingleSelection);
		_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_table->verticalHeader()->setVisible(false);
		_table->verticalHeader()->setDefaultSectionSize(control);	//M2：数据行高=表头=26
		_table->setWordWrap(false);
		_table->setTextElideMode(Qt::ElideRight);
		_table->setShowGrid(false);
		_table->setItemDelegate(new GridLineDelegate(_table));
		_table->horizontalHeader()->setSortIndicatorShown(false);
		connect(_table, &QTableWidget::itemChanged, this, &mPostStepSequencePanel::slot_itemChanged);

		//表格高度：min 7 行 184 / max 21 行 548（原型 superposition-table-wrap）
		_table->setMinimumHeight(7 * control + 2);
		_table->setMaximumHeight(21 * control + 2);
		QWidget* tableHost = new QWidget(this);
		QVBoxLayout* tableLay = new QVBoxLayout(tableHost);
		tableLay->setContentsMargins(0, 0, 0, 0);
		tableLay->addWidget(_table);
		_nativeFold->addRow(tableHost);

		//操作行：[全选][已选 N 项]…[缩放系数 label][批量连体框 80]（原型 superposition-actions）
		QWidget* actionsRow = new QWidget(this);
		QHBoxLayout* actionsLay = new QHBoxLayout(actionsRow);
		actionsLay->setContentsMargins(0, 0, 0, 0);
		actionsLay->setSpacing(UiMetrics::choiceGap());
		_btnSelectAll = new QPushButton(actionsRow);
		_btnSelectAll->setObjectName("stepSeqSelectAll");
		_btnSelectAll->setStyleSheet(kFooterBtnQss);
		_btnSelectAll->setFixedSize(UiMetrics::baseWmin(), control);	//两字钮 40×26，钉死防全局 QSS 撑宽
		_btnSelectAll->setEnabled(false);
		connect(_btnSelectAll, &QPushButton::clicked, this, &mPostStepSequencePanel::slot_toggleAll);
		actionsLay->addWidget(_btnSelectAll);
		//已选计数（原型 measurement-selected-count）
		_countLabel = new QLabel(actionsRow);
		_countLabel->setStyleSheet(
			QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;}")
			.arg(kMuted).arg(UiMetrics::helperFontSize()));
		actionsLay->addWidget(_countLabel);
		actionsLay->addSpacing(2);
		actionsLay->addStretch(1);
		//批量缩放块（原型 superposition-batch：右对齐 label + 连体框 80×26）
		_scaleLabel = new QLabel(actionsRow);
		_scaleLabel->setStyleSheet(
			QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;}")
			.arg(kText).arg(UiMetrics::bodyFontSize()));
		actionsLay->addWidget(_scaleLabel);
		QWidget* scaleSetting = new QWidget(actionsRow);
		scaleSetting->setObjectName("stepSeqScaleSetting");
		scaleSetting->setFixedSize(2 * UiMetrics::baseWmin(), control);	//连体框 80×26（两段均分 40）
		//连体容器描边圆角 4 在外层（原型 superposition-scale-setting），内部两段直角无内缝
		scaleSetting->setStyleSheet(
			QString("#stepSeqScaleSetting{background:#FFFFFF;border:1px solid %1;border-radius:%2px;}")
			.arg(kBorder).arg(UiMetrics::zoneRadius()));
		QHBoxLayout* scaleLay = new QHBoxLayout(scaleSetting);
		scaleLay->setContentsMargins(0, 0, 0, 0);
		scaleLay->setSpacing(0);
		_batchScaleEdit = new QLineEdit(scaleSetting);
		_batchScaleEdit->setObjectName("stepSeqBatchScale");
		_batchScaleEdit->setFixedSize(UiMetrics::baseWmin(), UiMetrics::quickButtonSize());	//40×24，钉死防长文本 minHint 撑破连体框（踩坑 38）
		_batchScaleEdit->setText(QStringLiteral("1"));
		_batchScaleEdit->setAlignment(Qt::AlignCenter);
		_batchScaleEdit->setStyleSheet(
			QString("QLineEdit{border:0;background:transparent;padding:0 %1px;color:%2;}")
			.arg(UiMetrics::choiceGap()).arg(kText));
		_batchScaleEdit->setDisabled(true);
		scaleLay->addWidget(_batchScaleEdit, 1);
		_btnApplyScale = new QPushButton(scaleSetting);
		_btnApplyScale->setObjectName("stepSeqApplyScale");
		_btnApplyScale->setFixedSize(UiMetrics::baseWmin(), UiMetrics::quickButtonSize());	//40×24，钉死防全局 QSS width:80 撑破连体框
		_btnApplyScale->setDisabled(true);
		_btnApplyScale->setStyleSheet(
			QString("QPushButton{border:0;border-left:1px solid %1;background:transparent;"
				"color:%2;border-radius:0;padding:0;}")
			.arg(kBorder, kText)
			+ QString("QPushButton:hover{background:%1;}").arg(kHover)
			+ QString("QPushButton:disabled{color:%1;background:transparent;}").arg(kDisabled));
		connect(_btnApplyScale, &QPushButton::clicked, this, &mPostStepSequencePanel::slot_applyBatchScale);
		scaleLay->addWidget(_btnApplyScale, 1);
		actionsLay->addWidget(scaleSetting);
		_nativeFold->addRow(actionsRow);

		//状态反馈行（原型 superposition-feedback：11px，错误红字，空则隐藏）
		_feedback = new QLabel(this);
		_feedback->setObjectName("stepSeqFeedback");
		_feedback->setWordWrap(true);
		_feedback->setStyleSheet(
			QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;padding:0 2px;}")
			.arg(kError).arg(UiMetrics::helperFontSize()));
		_feedback->hide();
		_nativeFold->addRow(_feedback);

		//生成（软件实际能力，超原型：物化派生工况帧进当前云图视口；原型只保存定义
		//不计算，范式对齐线性叠加生成钮）
		_buttonGenerate = new QPushButton(QString::fromUtf8("生成"), this);
		_buttonGenerate->setObjectName("stepSeqGenerate");
		_buttonGenerate->setFixedHeight(UiMetrics::baseH());
		_buttonGenerate->setStyleSheet(primaryButtonStyle());
		connect(_buttonGenerate, &QPushButton::clicked, this, &mPostStepSequencePanel::slot_generateSteps);
		_nativeFold->addRow(_buttonGenerate);

		_mainLayout->addWidget(_nativeFold);
		_mainLayout->addStretch(1);

		renderTable();
	}

	void mPostStepSequencePanel::applyNameEditQss(bool invalid)
	{
		_editName->setStyleSheet(
			QString("QLineEdit{background:#FFFFFF;border:1px solid %1;border-radius:%2px;"
				"padding:0 %3px;color:%4;}")
			.arg(invalid ? kError : kBorder)
			.arg(UiMetrics::zoneRadius())
			.arg(UiMetrics::menuItemInset())
			.arg(kText));
	}

	void mPostStepSequencePanel::activateFromMenu()
	{
		resolveContext();
		newDefinition();
	}

	void mPostStepSequencePanel::updateStepSequencePanel()
	{
		resolveContext();
		if (_editingId < 0)
			return;
		//编辑定义不属当前模型桶（切模型/模型删除）：复位编辑态防陈旧草稿渲染
		if (!mPostDerivedCaseStore::instance().definition(_storeKey, _editingId))
		{
			_editingId = -1;
			_rows.clear();
			_editName->blockSignals(true);
			_editName->clear();
			_editName->blockSignals(false);
			applyNameEditQss(false);
			showMessage(QString());
			renderTable();
			return;
		}
		renderTable();
	}

	void mPostStepSequencePanel::resolveContext()
	{
		// corpus 独立桥（X1 件2 后重接）：视口→postName→桥会话判活（q 发放面，
		// findPostCorpusQuery 名键直查），store 桶键随有效上下文更新；无会话
		//（未导入/会话构建失败）保持空态（_storeKey 维持 -1，定义集兜底建首定义）
		_postName.clear();
		REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		if (postRend && postRend->getPostRender())
		{
			const QString postName = postRend->getPostDataName();
			if (!postName.isEmpty())
			{
				const auto q = MIOFile::findPostCorpusQuery(postName);
				if (q && q->valid())
				{
					_postName = postName;
					_storeKey = getCVM->getModelData()->getModelDataID();	//store 桶键随有效上下文更新
				}
			}
		}
	}

	QList<DerivedCaseDefinition> mPostStepSequencePanel::allDefinitions() const
	{
		if (_storeKey < 0)
			return {};
		return mPostDerivedCaseStore::instance().definitions(_storeKey);
	}

	void mPostStepSequencePanel::newDefinition()
	{
		//名称"步序列-N"查重递增（原型 createDerivedCase；名称域为同桶全 kind 共用）
		const QString label = _langEn ? QStringLiteral("Steps") : QString::fromUtf8("步序列");

		DerivedCaseDefinition def;
		def.kind = DerivedCaseKind::Steps;
		def.name = mPostDerivedCaseStore::instance().uniqueName(_storeKey, label);
		const int newId = mPostDerivedCaseStore::instance().appendDefinition(_storeKey, def);
		if (newId < 0)
			return;	//防御：uniqueName 保证不重名，正常不可达
		_editingId = newId;
		_rows.clear();	//全新草稿，不继承上一编辑的勾选（原型 draft.rows=sources()）
		rebuildSources();
		_editName->blockSignals(true);
		_editName->setText(def.name);
		_editName->blockSignals(false);
		applyNameEditQss(false);
		showMessage(QString());
		renderTable();
	}

	void mPostStepSequencePanel::editDefinition(int definitionId)
	{
		resolveContext();	//树回编入口可能未经菜单激活：先绑定当前后处理上下文
		DerivedCaseDefinition def;
		if (!mPostDerivedCaseStore::instance().definition(_storeKey, definitionId, &def)
			|| def.kind != DerivedCaseKind::Steps)
			return;
		_editingId = def.id;
		_rows.clear();	//丢弃上一编辑的未保存草稿（原型 editDefinition 直接覆盖 draft）
		rebuildSources();
		//目标定义已保存行全部勾选并保留系数（原型 editDefinition 的 saved 合并）
		for (const DerivedSourceRow& saved : def.rows)
		{
			bool found = false;
			for (SourceRow& row : _rows)
			{
				if (row.id == saved.id)
				{
					row.enabled = !row.isCurrent;
					row.scale = saved.scale;
					found = true;
					break;
				}
			}
			if (!found)
			{
				//已保存行在当前来源中消失：保留为缺失行（仍勾选，提交时被校验拦截）
				SourceRow row;
				row.id = saved.id;
				row.name = saved.name;
				row.frame = saved.frame;
				row.scale = saved.scale;
				row.enabled = true;
				row.isDerived = saved.isDerived;
				row.derivedId = saved.derivedId;
				row.missing = true;
				_rows.append(row);
			}
		}
		_editName->blockSignals(true);
		_editName->setText(def.name);
		_editName->blockSignals(false);
		applyNameEditQss(false);
		showMessage(QString());
		renderTable();
	}

	void mPostStepSequencePanel::rebuildSources()
	{
		//当前编辑草稿的勾选/系数状态（跨来源刷新保留，原型 nativeRows 的 byId 合并）
		QHash<QString, SourceRow> savedById;
		for (const SourceRow& row : _rows)
			savedById.insert(row.id, row);

		QList<SourceRow> rows;
		//原生来源：当前结果库 工况×帧 笛卡尔积（corpus 独立桥：qCaseGroups 只收
		//文件帧，帧名=工况内 1 起序号（显示名前缀，q3CaseFrameShortNames 同口径））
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
					QStringList frameNames;
					for (const auto& g : groups)
					{
						if (g.first != caseName)
							continue;
						for (int f : g.second)
							frameNames << qFrameDisplayName(*q, f).section(':', 0, 0);
					}
					for (const QString& frameName : naturalSorted(frameNames))
					{
						SourceRow row;
						row.id = caseName + QLatin1Char('|') + frameName;
						row.name = caseName;
						row.frame = frameName;
						rows.append(row);
					}
				}
			}
		}

		//派生来源：全部派生工况按共用规则成行（原型 sources() 派生段——store::
		//derivedSourceItems：步序列每步一行、线性叠加/包络单行、标量运算不可引用）
		const QList<DerivedCaseDefinition> defs = allDefinitions();
		typedef mPostDerivedCaseStore::DerivedSourceItem SourceItem;
		const QList<SourceItem> items =
			mPostDerivedCaseStore::derivedSourceItems(defs, _editingId, _langEn);
		for (const SourceItem& item : items)
		{
			SourceRow row;
			row.id = item.rowId;
			row.name = item.name;
			row.frame = item.frame;
			row.isDerived = true;
			row.derivedId = item.defId;
			switch (item.state)
			{
			case SourceItem::State::Current:
				row.isCurrent = true;
				row.disabledReason = trStepSelfSourceDenied();
				break;
			case SourceItem::State::Unconfigured:
				row.unconfigured = true;
				row.disabledReason = trStepUnconfiguredDenied();
				break;
			case SourceItem::State::NotReferenceable:
				row.notReferenceable = true;
				row.disabledReason = trStepNotReferenceable();
				break;
			case SourceItem::State::Normal:
				//成环/超两层的禁用按当前草稿逐行判定
				row.disabledReason = referenceDeniedReason(row.id, item.defId);
				break;
			}
			rows.append(row);
		}

		//勾选/系数合并：以旧草稿状态为准（当前行恒不可选；原型 enabled=!current&&saved.enabled）
		QSet<QString> freshIds;
		for (SourceRow& row : rows)
		{
			freshIds.insert(row.id);
			const auto savedIt = savedById.constFind(row.id);
			if (savedIt != savedById.constEnd())
			{
				row.enabled = !row.isCurrent && savedIt->enabled;
				row.scale = savedIt->scale;
			}
		}
		//草稿中已启用但来源消失的行：保留为缺失（原型 nativeRows 尾段）
		for (const SourceRow& saved : _rows)
		{
			if (saved.enabled && !saved.isCurrent && !freshIds.contains(saved.id))
			{
				SourceRow row = saved;
				row.missing = true;
				rows.append(row);
			}
		}
		_rows = rows;
	}

	QString mPostStepSequencePanel::trStepSelfSourceDenied() const
	{
		return _langEn ? QStringLiteral("The current case cannot be its own source.")
			: QString::fromUtf8("当前工况不能作为自身来源。");
	}

	QString mPostStepSequencePanel::trStepUnconfiguredDenied() const
	{
		return _langEn ? QStringLiteral("This derived case is unconfigured. Configure it first.")
			: QString::fromUtf8("该派生工况待配置，请先配置有效来源。");
	}

	QString mPostStepSequencePanel::trStepNotReferenceable() const
	{
		return _langEn ? QStringLiteral("Scalar operation cases cannot be referenced.")
			: QString::fromUtf8("标量运算不允许被引用。");
	}

	QString mPostStepSequencePanel::referenceDeniedReason(const QString& candidateRowId, int candidateDerivedId)
	{
		/*
		* 原型 validateDefinition 的单一实现收敛在 mPostDerivedCaseStore::
		* checkReferences（环/两层上限/引用目标缺失；编辑草稿以 draftRefs 模拟，
		* candidate 模拟"再勾选一行"）。文案归面板（中英随语言）。
		*/
		QList<int> draftRefs;
		for (const SourceRow& row : _rows)
			if (row.enabled && row.isDerived && row.derivedId > 0)
				draftRefs << row.derivedId;
		const mPostDerivedCaseStore::ReferenceError error =
			mPostDerivedCaseStore::checkReferences(
				mPostDerivedCaseStore::instance().definitions(_storeKey),
				_editingId, draftRefs,
				(candidateDerivedId > 0 && !candidateRowId.isEmpty()) ? candidateDerivedId : -1);
		switch (error)
		{
		case mPostDerivedCaseStore::ReferenceError::MissingTarget:
			return _langEn ? QStringLiteral("The selected derived case is unavailable. Re-select it.")
				: QString::fromUtf8("所选派生工况不可用，请重新选择。");
		case mPostDerivedCaseStore::ReferenceError::Cycle:
			return _langEn ? QStringLiteral("Self-reference or circular reference is not allowed.")
				: QString::fromUtf8("不能引用自身或形成循环引用。");
		case mPostDerivedCaseStore::ReferenceError::DepthExceeded:
			return _langEn ? QStringLiteral("At most two levels of derived case reference are supported.")
				: QString::fromUtf8("最多支持两层派生工况引用。");
		case mPostDerivedCaseStore::ReferenceError::ScalarNotReferenceable:
			return trStepNotReferenceable();
		default:
			return QString();
		}
	}

	bool mPostStepSequencePanel::validNumber(const QString& value)
	{
		bool ok = false;
		const double number = value.trimmed().toDouble(&ok);
		return !value.trimmed().isEmpty() && ok && qIsFinite(number);
	}

	bool mPostStepSequencePanel::commit()
	{
		if (_editingId < 0)
			return false;
		mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
		DerivedCaseDefinition def;
		if (!store.definition(_storeKey, _editingId, &def))
		{
			showMessage(_langEn ? QStringLiteral("The derived case being edited no longer exists.")
				: QString::fromUtf8("当前派生工况已不存在。"), true);
			return false;
		}

		const QString name = _editName->text().trimmed();
		if (name.isEmpty())
		{
			applyNameEditQss(true);	//原型 aria-invalid 红框
			showMessage(_langEn ? QStringLiteral("Enter a derived case name.")
				: QString::fromUtf8("请输入派生工况名称。"), true);
			return false;
		}
		if (store.nameExists(_storeKey, name, _editingId))
		{
			applyNameEditQss(true);	//原型重名同样标 aria-invalid
			showMessage(_langEn ? QStringLiteral("This derived case name already exists.")
				: QString::fromUtf8("该派生工况名称已存在。"), true);
			return false;
		}
		//批次A1：派生工况以定义名为工况名物化（appendDerivedFrame），不得与分析工况
		//重名（重名工况在下拉/树两侧歧义、getFrameNumByCaseAndFrameName 解析错位）
		if (false)   // X1 件2：分析工况重名判源随 db 库族退役删（X2 语料复核）
		{
			applyNameEditQss(true);
			showMessage(_langEn ? QStringLiteral("This name conflicts with a native case name.")
				: QString::fromUtf8("该名称与分析工况重名，请修改。"), true);
			return false;
		}
		for (const SourceRow& row : _rows)
		{
			if (!row.enabled || row.isCurrent)
				continue;
			if (row.missing)
			{
				showMessage(_langEn ? QStringLiteral("A selected source case is unavailable. Re-select sources.")
					: QString::fromUtf8("所选来源工况不可用，请重新选择。"), true);
				return false;
			}
			if (!row.disabledReason.isEmpty())
			{
				showMessage(row.disabledReason, true);
				return false;
			}
		}
		for (const SourceRow& row : _rows)
		{
			if (row.enabled && !row.isCurrent && !validNumber(row.scale))
			{
				showMessage(_langEn ? QStringLiteral("Scale factors of the selected cases must be finite numbers.")
					: QString::fromUtf8("所选工况的缩放系数须为有限数值。"), true);
				return false;
			}
		}
		//整体引用校验兜底（原型 validateDefinition(definition)：以当前启用行为模拟集，
		//拦截"勾选后其他派生行禁用态尚未刷新"窗口期写入的循环/超两层引用）
		const QString referenceError = referenceDeniedReason(QString(), -1);
		if (!referenceError.isEmpty())
		{
			showMessage(referenceError, true);
			return false;
		}

		//写回定义（rows 顺序即步序）
		const QString oldName = def.name;	//改名联动派生工况名（批次A1：已物化定义改名同步）
		def.name = name;
		def.rows.clear();
		for (const SourceRow& row : _rows)
		{
			if (!row.enabled || row.isCurrent)
				continue;
			DerivedSourceRow saved;
			saved.id = row.id;
			saved.name = row.name;
			saved.frame = row.frame;
			saved.scale = row.scale;
			saved.isDerived = row.isDerived;
			saved.derivedId = row.derivedId;
			def.rows.append(saved);
		}
		def.configured = !def.rows.isEmpty();
		store.updateDefinition(_storeKey, def);
		//改名联动：旧名已物化（已生成派生工况）时同步结果库帧上的工况名，
		//未生成时 renameDerivedCase 不命中、零动作
			//corpus 镜像改名（批0 F1）：帧上的工况名两侧同步，v2 视口的工况
			//下拉才不会仍显示旧名；corpus 没登记该工况时（old 链/未生成过/
			//未镜像）corpus 侧不命中、零动作
		applyNameEditQss(false);
		showMessage(QString());
		//重命名即时同步"当前"行的表格显示（原型 commit 直接改 DOM；不整表重建保输入焦点）
		const QString currentRowId = QStringLiteral("derived:%1|current").arg(_editingId);
		for (int r = 0; r < _table->rowCount(); ++r)
		{
			QTableWidgetItem* checkItem = _table->item(r, 0);
			if (checkItem && checkItem->data(Qt::UserRole).toString() == currentRowId)
			{
				if (QTableWidgetItem* nameItem = _table->item(r, 1))
				{
					nameItem->setText(name);
					nameItem->setToolTip(name);
				}
				break;
			}
		}
		return true;
	}

	void mPostStepSequencePanel::renderTable()
	{
		if (!_table)
			return;
		_rebuilding = true;

		//搜索过滤（原型 visibleNative：工况名+帧文本包含匹配，大小写不敏感）
		const QString query = _nativeQuery.trimmed().toLower();
		QList<int> visible;
		for (int i = 0; i < _rows.size(); ++i)
		{
			const SourceRow& row = _rows.at(i);
			if ((row.name + QLatin1Char(' ') + row.frame).toLower().contains(query))
				visible.append(i);
		}

		_table->clearSpans();	//空态跨列 span 残留清理（clearContents 不清 span）
		_table->clearContents();
		const bool hasDerivedVisible = std::any_of(visible.cbegin(), visible.cend(),
			[this](int i) { return _rows.at(i).isDerived; });
		const int rowCount = visible.size() + (hasDerivedVisible ? 1 : 0) + (visible.isEmpty() ? 1 : 0);
		_table->setRowCount(rowCount);

		QFont cellFont = _table->font();
		cellFont.setPixelSize(UiMetrics::bodyFontSize());	//12px
		cellFont.setWeight(QFont::Normal);
		QFont helperFont = _table->font();
		helperFont.setPixelSize(UiMetrics::helperFontSize());	//11px

		int r = 0;
		bool derivedHeaderPlaced = false;
		for (int rowIdx : visible)
		{
			const SourceRow& row = _rows.at(rowIdx);
			//首条可见派生行前插组头（原生组无组头——表头"原生工况"列已表明）
			if (row.isDerived && !derivedHeaderPlaced)
			{
				const QStringList headText = QStringList
				{
					QString(),
					_langEn ? QStringLiteral("Derived Case") : QString::fromUtf8("派生工况"),
					_langEn ? QStringLiteral("Frame") : QString::fromUtf8("帧"),
					_langEn ? QStringLiteral("Scale") : QString::fromUtf8("缩放系数")
				};
				for (int c = 0; c < 4; ++c)
				{
					QTableWidgetItem* item = new QTableWidgetItem(headText.at(c));
					item->setFlags(Qt::ItemIsEnabled);
					item->setData(Qt::UserRole + 2, true);	//跨列行：委托不画竖线
					item->setBackground(QBrush(QColor(kHeadBg)));
					item->setForeground(QBrush(QColor(kText)));
					item->setFont(cellFont);
					item->setTextAlignment(c == 0 ? Qt::AlignCenter : (Qt::AlignLeft | Qt::AlignVCenter));
					_table->setItem(r, c, item);
				}
				++r;
				derivedHeaderPlaced = true;
			}

			//复选列（可勾选判定同原型 check.disabled：当前行恒禁；禁用行已勾选可取消）
			QTableWidgetItem* checkItem = new QTableWidgetItem;
			checkItem->setData(Qt::UserRole, row.id);
			checkItem->setFont(cellFont);
			Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable;
			if (row.isCurrent || (!row.disabledReason.isEmpty() && !row.enabled))
				flags &= ~(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
			checkItem->setFlags(flags);
			checkItem->setCheckState(row.enabled ? Qt::Checked : Qt::Unchecked);
			if (!row.disabledReason.isEmpty())
				checkItem->setToolTip(row.disabledReason);
			_table->setItem(r, 0, checkItem);

			//工况名（缺失来源带"（来源不可用）"后缀；缺失/当前行 muted 色）
			QString nameText = row.name;
			if (row.missing)
				nameText += _langEn ? QStringLiteral(" (source unavailable)")
					: QString::fromUtf8("（来源不可用）");
			QTableWidgetItem* nameItem = new QTableWidgetItem(nameText);
			nameItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
			nameItem->setToolTip(nameText);
			nameItem->setFont(cellFont);
			if (row.missing || row.isCurrent)
				nameItem->setForeground(QBrush(QColor(kMuted)));
			_table->setItem(r, 1, nameItem);

			//帧文本
			QTableWidgetItem* frameItem = new QTableWidgetItem(row.frame);
			frameItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
			frameItem->setToolTip(row.frame);
			frameItem->setFont(cellFont);
			_table->setItem(r, 2, frameItem);

			//缩放系数列：当前/待配置/禁用=状态标签；其余=行内输入；派生行尾加编辑钮
			QWidget* cell = new QWidget;
			cell->setFixedHeight(UiMetrics::quickButtonSize());	//行内控件高 24（--std-manager-inner）
			QHBoxLayout* cellLay = new QHBoxLayout(cell);
			cellLay->setContentsMargins(0, 0, 0, 0);
			cellLay->setSpacing(UiMetrics::choiceGap());
			if (row.isCurrent || row.unconfigured || row.notReferenceable)
			{
				const QString statusText = row.isCurrent
					? (_langEn ? QStringLiteral("Current") : QString::fromUtf8("当前"))
					: row.unconfigured
						? (_langEn ? QStringLiteral("Unconfigured") : QString::fromUtf8("待配置"))
						: (_langEn ? QStringLiteral("Disabled") : QString::fromUtf8("禁用"));
				QLabel* status = new QLabel(statusText, cell);
				status->setFont(helperFont);
				status->setStyleSheet(
					QString("QLabel{color:%1;background:transparent;border:0;}").arg(kMuted));
				cellLay->addWidget(status, 1);
			}
			else
			{
				QLineEdit* scaleEdit = new QLineEdit(cell);
				scaleEdit->setFixedHeight(UiMetrics::quickButtonSize());
				scaleEdit->setText(row.scale);
				scaleEdit->setStyleSheet(validNumber(row.scale) ? kScaleEditQss : kScaleEditInvalidQss);
				scaleEdit->setEnabled(row.disabledReason.isEmpty() || row.enabled);
				scaleEdit->setFont(cellFont);
				const QString rowId = row.id;
				connect(scaleEdit, &QLineEdit::textChanged, this,
					[this, rowId, scaleEdit](const QString& text)
					{
						for (SourceRow& item : _rows)
						{
							if (item.id != rowId)
								continue;
							item.scale = text;
							scaleEdit->setStyleSheet(validNumber(text) ? kScaleEditQss : kScaleEditInvalidQss);
							break;
						}
						commit();
					});
				cellLay->addWidget(scaleEdit, 1);
			}
			if (row.isDerived)
			{
				//编辑钮（原型 ui-edit-icon：跳转编辑该派生定义，由 hub 按类型挂对应面板；当前行禁用）
				QToolButton* editBtn = new QToolButton(cell);
				editBtn->setIcon(pencilIcon(QColor(row.isCurrent ? kDisabled : kMuted)));
				editBtn->setIconSize(QSize(14, 14));
				editBtn->setFixedSize(UiMetrics::quickButtonSize(), UiMetrics::quickButtonSize());
				editBtn->setCursor(Qt::PointingHandCursor);
				editBtn->setStyleSheet(
					"QToolButton{border:0;background:transparent;border-radius:2px;}"
					"QToolButton:hover{background:#F0F7FF;}");
				editBtn->setEnabled(!row.isCurrent);
				const QString tip = row.isCurrent
					? (_langEn ? QStringLiteral("Currently editing") : QString::fromUtf8("当前正在编辑"))
					: (_langEn ? QStringLiteral("Edit %1").arg(row.name)
						: QString::fromUtf8("编辑%1").arg(row.name));
				editBtn->setToolTip(tip);
				const int derivedId = row.derivedId;
				connect(editBtn, &QToolButton::clicked, this, [this, derivedId]()
					{ mPostInfoHub::getInstance()->editDerivedCase(derivedId); });
				cellLay->addWidget(editBtn, 0, Qt::AlignRight);
			}
			_table->setCellWidget(r, 3, cell);
			++r;
		}

		//空态行（原型 superposition-empty：跨 4 列、11px、muted、居中）
		if (visible.isEmpty())
		{
			QTableWidgetItem* emptyItem = new QTableWidgetItem(
				_rows.isEmpty()
				? (_langEn ? QStringLiteral("No cases") : QString::fromUtf8("暂无工况"))
				: (_langEn ? QStringLiteral("No matching cases") : QString::fromUtf8("无匹配的工况")));
			emptyItem->setFlags(Qt::ItemIsEnabled);
			emptyItem->setData(Qt::UserRole + 2, true);
			emptyItem->setForeground(QBrush(QColor(kMuted)));
			emptyItem->setFont(helperFont);
			emptyItem->setTextAlignment(Qt::AlignCenter);
			_table->setItem(r, 0, emptyItem);
			_table->setSpan(r, 0, 1, 4);
		}

		_rebuilding = false;
		refreshActions();
	}

	void mPostStepSequencePanel::refreshActions()
	{
		//口径与原型 updateNativeActions/selectableNative 一致
		const QString query = _nativeQuery.trimmed().toLower();
		int selectedCount = 0;
		int hiddenSelected = 0;
		int selectableCount = 0;
		bool allSelected = true;
		for (const SourceRow& row : _rows)
		{
			if (row.enabled && !row.isCurrent)
				++selectedCount;
			const bool matches = (row.name + QLatin1Char(' ') + row.frame).toLower().contains(query);
			if (row.enabled && !matches)
				++hiddenSelected;
			const bool selectable = matches && !row.isCurrent
				&& (row.enabled || (row.disabledReason.isEmpty() && !row.missing));
			if (selectable)
			{
				++selectableCount;
				if (!row.enabled)
					allSelected = false;
			}
		}

		const bool hasSelectable = selectableCount > 0;
		_btnSelectAll->setEnabled(hasSelectable);
		_btnSelectAll->setText(hasSelectable && allSelected
			? (_langEn ? QStringLiteral("Clear") : QString::fromUtf8("取消"))
			: (_langEn ? QStringLiteral("All") : QString::fromUtf8("全选")));
		QString countText = (_langEn ? QStringLiteral("Selected %1") : QString::fromUtf8("已选 %1 项")).arg(selectedCount);
		if (hiddenSelected > 0)
			countText += (_langEn ? QStringLiteral(" (%1 outside filter)")
				: QString::fromUtf8("（筛选外 %1 项）")).arg(hiddenSelected);
		_countLabel->setText(countText);
		_batchScaleEdit->setEnabled(selectedCount > 0);
		_btnApplyScale->setEnabled(selectedCount > 0);
	}

	void mPostStepSequencePanel::slot_searchChanged(const QString& text)
	{
		_nativeQuery = text;
		renderTable();
	}

	void mPostStepSequencePanel::slot_toggleAll()
	{
		const QString query = _nativeQuery.trimmed().toLower();
		//目标行集合与 refreshActions 的 selectable 口径一致；全部已选则反转取消
		QList<int> targets;
		bool all = true;
		for (int i = 0; i < _rows.size(); ++i)
		{
			const SourceRow& row = _rows.at(i);
			const bool matches = (row.name + QLatin1Char(' ') + row.frame).toLower().contains(query);
			const bool selectable = matches && !row.isCurrent
				&& (row.enabled || (row.disabledReason.isEmpty() && !row.missing));
			if (selectable)
			{
				targets.append(i);
				if (!row.enabled)
					all = false;
			}
		}
		if (targets.isEmpty())
			return;
		for (int i : targets)
			_rows[i].enabled = !all;
		//同步表格勾选显示（blockSignals 防 itemChanged 重入）
		_table->blockSignals(true);
		for (int r = 0; r < _table->rowCount(); ++r)
		{
			QTableWidgetItem* item = _table->item(r, 0);
			if (!item)
				continue;
			const QString id = item->data(Qt::UserRole).toString();
			for (const SourceRow& row : _rows)
			{
				if (row.id == id)
				{
					item->setCheckState(row.enabled ? Qt::Checked : Qt::Unchecked);
					break;
				}
			}
		}
		_table->blockSignals(false);
		commit();
		//全选批量变化与单选同理：重算派生行禁用态后重绘（原型 lowerAll→renderNative）
		rebuildSources();
		renderTable();
	}

	void mPostStepSequencePanel::slot_applyBatchScale()
	{
		const QString value = _batchScaleEdit->text();
		if (!validNumber(value))
		{
			showMessage(_langEn ? QStringLiteral("The scale factor must be a finite number.")
				: QString::fromUtf8("缩放系数须为有限数值。"), true);
			return;
		}
		//启用行系数统一覆盖（原型 applyScale），行内输入框同步显示
		QList<QString> updatedIds;
		for (SourceRow& row : _rows)
		{
			if (row.enabled && !row.isCurrent)
			{
				row.scale = value;
				updatedIds.append(row.id);
			}
		}
		for (int r = 0; r < _table->rowCount(); ++r)
		{
			QTableWidgetItem* checkItem = _table->item(r, 0);
			QWidget* cell = checkItem ? _table->cellWidget(r, 3) : nullptr;
			if (!cell || !updatedIds.contains(checkItem->data(Qt::UserRole).toString()))
				continue;
			if (QLineEdit* scaleEdit = cell->findChild<QLineEdit*>())
			{
				scaleEdit->blockSignals(true);
				scaleEdit->setText(value);
				scaleEdit->setStyleSheet(validNumber(value) ? kScaleEditQss : kScaleEditInvalidQss);
				scaleEdit->blockSignals(false);
			}
		}
		showMessage(QString());
		commit();
		refreshActions();
	}

	void mPostStepSequencePanel::slot_itemChanged(QTableWidgetItem* item)
	{
		if (_rebuilding || !_table || !item || item->column() != 0)
			return;
		const QString id = item->data(Qt::UserRole).toString();
		if (id.isEmpty())
			return;
		for (SourceRow& row : _rows)
		{
			if (row.id == id)
			{
				row.enabled = item->checkState() == Qt::Checked;
				break;
			}
		}
		commit();
		//勾选变化重算全部派生行禁用态（原型 check→renderNative：模拟集变化会使其他
		//派生行在超两层/循环时转禁；rebuildSources 合并保留勾选与系数）
		rebuildSources();
		renderTable();
	}

	void mPostStepSequencePanel::slot_generateSteps()
	{
		//先落盘当前草稿（失败原因已在反馈行提示，生成中止）
		if (!commit())
			return;

		resolveContext();
		if (_postName.isEmpty() || _editingId < 0)
		{
			showMessage(_langEn ? QStringLiteral("Open a post result before generating.")
				: QString::fromUtf8("请先打开后处理结果再生成。"), true);
			return;
		}
		DerivedCaseDefinition def;
		if (!mPostDerivedCaseStore::instance().definition(_storeKey, _editingId, &def)
			|| def.kind != DerivedCaseKind::Steps)
			return;
		if (!def.configured || def.rows.isEmpty())
		{
			showMessage(_langEn ? QStringLiteral("This derived case is unconfigured. Configure it first.")
				: QString::fromUtf8("该派生工况待配置，请先配置有效来源。"), true);
			return;
		}

		//变量身份取当前云图视口 guidata（SolidColor 为伪变量，引擎预检同款拦截）
		REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		mPostGUIData* guidata = (postRend != nullptr) ? getCVM->getGUIDataByPostRender(postRend) : nullptr;
		if (guidata == nullptr || guidata->_cloudVarName.trimmed().isEmpty()
			|| guidata->_cloudVarName == QStringLiteral("SolidColor"))
		{
			showMessage(_langEn ? QStringLiteral("Select a result variable in the cloud map first.")
				: QString::fromUtf8("请先在云图中选择结果变量。"), true);
			return;
		}

		mPostDerivedCaseEngine::GenerateContext ctx;
		ctx.postPathName = _postName;	//读数失败文案缀注用（读数按 postName 名键直查）
		ctx.postName = postRend->getPostDataName();
		ctx.var = guidata->_cloudVarName;
		ctx.compo = guidata->_cloudCompo;
		ctx.layer = guidata->_cloudLayerName;
		ctx.complexMode = guidata->_cloudComplex;
		ctx.progressParent = this;

		QString errMsg;
		if (!mPostDerivedCaseEngine::generateSteps(def,
			mPostDerivedCaseStore::instance().definitions(_storeKey), ctx, &errMsg))
		{
			showMessage(errMsg, true);
			return;
		}

		//生成成功：当前云图视口工况下拉切到派生工况（blockSignals 重灌+手动级联，
		//帧表/变量/绘制/图例/实时动画浮层走标准链；失败/取消路径上面已反馈）。
		//变量身份预置=源变量/分量原样（两级存储，2026-11-20 拆分：此前引擎登记
		//"var compo"合成名，变量下拉出现合成名挤掉分量级、级联恢复落 SolidColor）——
		//显式回写防级联前的中间态篡改
		guidata->_cloudVarName = ctx.var;
		guidata->_cloudCompo = ctx.compo;
		mPostInfoHub::getInstance()->cloudResultPanel()->selectCaseByName(
			postRend->getViewportName(), def.name);
		showMessage(_langEn
			? QStringLiteral("Derived case \"%1\" generated (%2 frames); cloud view switched to it.")
				.arg(def.name).arg(def.rows.size())
			: QString::fromUtf8("已生成派生工况\"%1\"（%2 帧），云图已切换显示。")
				.arg(def.name).arg(def.rows.size()));
	}

	int mPostStepSequencePanel::debugDerivedReferenceE2E(QWidget* progressParent, int* showDefId)
	{
		//上下文取激活的后处理视口（与各面板 resolveContext 同口径），不依赖调用方的面板状态
		int failed = 0;
		const auto report = [&failed](bool ok, const QString& what)
		{
			if (!ok)
				++failed;
			qDebug().noquote() << (ok ? QStringLiteral("E2E PASS") : QStringLiteral("E2E FAIL")) << what;
		};
		const auto bail = [&report, &failed](const QString& why)
		{
			report(false, why);
			qDebug().noquote() << QStringLiteral("E2E SUMMARY failed=%1").arg(failed);
		};
		if (showDefId != nullptr)
			*showDefId = -1;

		REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		const QString postName = (postRend != nullptr && postRend->getPostRender() != nullptr)
			? postRend->getPostDataName() : QString();
		const auto q = MIOFile::findPostCorpusQuery(postName);
		const auto corpus = std::static_pointer_cast<postbridge::PostCorpus>(
			MIOFile::findPostBridgeSession(postName));
		if (!q || !q->valid() || corpus == nullptr || postName.isEmpty())
		{
			bail(QStringLiteral("no post result context"));
			return failed;
		}
		const int storeKey = getCVM->getModelData()->getModelDataID();

		//取帧最多的工况的前三个帧；不足三个时循环复用（样例只有一个工况一两个帧也能跑）
		QString caseName;
		QList<int> frames;
		for (const auto& g : qCaseGroups(*q))
		{
			QList<int> ids;
			for (int f : g.second)
				ids << f;
			std::sort(ids.begin(), ids.end());
			if (!ids.isEmpty() && ids.size() > frames.size())
			{
				caseName = g.first;
				frames = ids.mid(0, 3);
			}
		}
		if (frames.isEmpty())
		{
			bail(QStringLiteral("no case with frames"));
			return failed;
		}
		const int f1 = frames.at(0);
		const int f2 = frames.at(1 % frames.size());
		const int f3 = frames.at(2 % frames.size());

		//变量身份：云图已选就用云图的；没选就取首帧元数据里第一个无层、非复数变量
		mPostDerivedCaseEngine::GenerateContext ctx;
		ctx.postPathName = postName;
		ctx.postName = postName;
		ctx.progressParent = progressParent;
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr && !guidata->_cloudVarName.trimmed().isEmpty()
			&& guidata->_cloudVarName != QStringLiteral("SolidColor"))
		{
			ctx.var = guidata->_cloudVarName;
			ctx.compo = guidata->_cloudCompo;
			ctx.layer = guidata->_cloudLayerName;
			ctx.complexMode = guidata->_cloudComplex;
		}
		else if (const postbridge::FrameMetadata* md = q->frames().metadata(f1))
		{
			for (const postbridge::FrameVariableMetadata& v : md->variables)
			{
				const bool complexVar = std::any_of(v.compoComplex.cbegin(), v.compoComplex.cend(),
					[](char c) { return c != 0; });
				if (v.name == "ElementNodalForce" || !v.layerNames.empty() || complexVar)
					continue;
				ctx.var = QString::fromStdString(v.name);
				ctx.compo = v.compoNames.empty() ? QString() : QString::fromStdString(v.compoNames.front());
				break;
			}
		}
		//伪分量（Mag 等）退回首个基础分量：线性叠加的 Mag 现在是叠加后分量的模
		//（2026-11-25 全变量物化），不再是各源 Mag 的线性和，本钩子第 5 项按线性
		//关系比对
		if (ctx.compo == QStringLiteral("Mag") || ctx.compo == QStringLiteral("Mag cos(wt+phase)")
			|| ctx.compo == QStringLiteral("Pressure"))
		{
			if (const postbridge::FrameVariableMetadata* entry = PostWindow::qVariableEntry(*q, f1, ctx.var))
			{
				for (const QString& c : PostWindow::qCompoNamesOf(*entry))
					if (PostWindow::compoIndexOf(*entry, c) >= 0)
					{
						ctx.compo = c;
						break;
					}
			}
		}
		if (ctx.var.trimmed().isEmpty())
		{
			bail(QStringLiteral("no result variable"));
			return failed;
		}

		//原生帧取值：与引擎同一条读数路径
		QHash<int, double> v1, v2, v3;
		const auto nativeValues = [&](int frameId, QHash<int, double>* out) -> bool
		{
			out->clear();
			if (!mPostDerivedCaseEngine::readSourceFrame(ctx, frameId))
				return false;
			for (const auto& row : q->value(frameId).rows())
				out->insert(row.first, double(row.second));
			return !out->isEmpty();
		};
		if (!nativeValues(f1, &v1) || !nativeValues(f2, &v2) || !nativeValues(f3, &v3))
		{
			bail(QStringLiteral("read native frames failed"));
			return failed;
		}
		qDebug().noquote() << QStringLiteral("E2E case=%1 var=%2 compo=%3 frames=%4,%5,%6 keys=%7")
			.arg(caseName, ctx.var, ctx.compo).arg(f1).arg(f2).arg(f3).arg(v1.size());

		//派生工况第 index 帧（0 起）的值块；返回该工况的活跃帧数
		const auto derivedValues = [&](const QString& name, int index, QHash<int, double>* out) -> int
		{
			out->clear();
			QList<int> ids;
			for (int f : q->frames().ids())
			{
				if (!q->isDerivedFrame(f))
					continue;
				const postbridge::FrameMetadata* md = q->frames().metadata(f);
				if (md != nullptr && QString::fromStdString(md->caseName) == name)
					ids << f;
			}
			std::sort(ids.begin(), ids.end());
			if (index >= 0 && index < ids.size())
			{
				const postbridge::PostCorpus::DerivedFrameValues* block = corpus->derivedValuesFor(ids.at(index));
				if (block != nullptr)
					for (const auto& row : block->rows)
						out->insert(row.first, double(row.second));
			}
			return ids.size();
		};
		const auto close = [](const QHash<int, double>& got, const QHash<int, double>& want) -> bool
		{
			if (got.isEmpty() || got.size() != want.size())
				return false;
			for (auto it = want.cbegin(); it != want.cend(); ++it)
			{
				const auto g = got.constFind(it.key());
				if (g == got.cend() || qAbs(*g - it.value()) > 1e-4 * qMax(1.0, qAbs(it.value())))
					return false;
			}
			return true;
		};
		const auto scaled = [](const QHash<int, double>& src, double k)
		{
			QHash<int, double> out;
			for (auto it = src.cbegin(); it != src.cend(); ++it)
				out.insert(it.key(), it.value() * k);
			return out;
		};
		//逐键 a + k×b（键取并集）；minMode 时改取 a 与 b 的逐键较小者
		const auto combine = [](const QHash<int, double>& a, const QHash<int, double>& b, double k, bool minMode)
		{
			QHash<int, double> out = a;
			for (auto it = b.cbegin(); it != b.cend(); ++it)
			{
				if (!minMode)
					out[it.key()] += it.value() * k;
				else if (!out.contains(it.key()) || it.value() < out.value(it.key()))
					out.insert(it.key(), it.value());
			}
			return out;
		};
		const auto maxOf = [&scaled, &combine](const QHash<int, double>& a, const QHash<int, double>& b)
		{
			return scaled(combine(scaled(a, -1.0), scaled(b, -1.0), 0.0, true), -1.0);
		};

		mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
		//原生行的两种存法：步序列/包络按短帧名；线性叠加直存帧号、帧文本是完整显示串
		const auto nativeByName = [&](int frameId, const char* scale)
		{
			DerivedSourceRow row;
			row.id = caseName + QLatin1Char('|') + qFrameDisplayName(*q, frameId).section(':', 0, 0);
			row.name = caseName;
			row.frame = qFrameDisplayName(*q, frameId).section(':', 0, 0);
			row.scale = QString::fromLatin1(scale);
			return row;
		};
		const auto nativeById = [&](int frameId, const char* scale)
		{
			DerivedSourceRow row;
			row.id = QString::number(frameId);
			row.name = caseName;
			row.frame = qFrameDisplayName(*q, frameId);
			row.scale = QString::fromLatin1(scale);
			row.frameId = frameId;
			return row;
		};
		const auto derivedRow = [&](int defId, const QString& refRowId, const QString& name,
			const QString& frameText, const char* scale)
		{
			DerivedSourceRow row;
			row.id = mPostDerivedCaseStore::makeDerivedRowId(defId, refRowId);
			row.name = name;
			row.frame = frameText;
			row.scale = QString::fromLatin1(scale);
			row.isDerived = true;
			row.derivedId = defId;
			return row;
		};
		const auto add = [&](DerivedCaseKind kind, const QString& name, const QList<DerivedSourceRow>& rows,
			int envelopeType = 1) -> DerivedCaseDefinition
		{
			DerivedCaseDefinition def;
			def.kind = kind;
			def.name = name;
			def.envelopeType = envelopeType;
			def.rows = rows;
			def.configured = !rows.isEmpty();
			def.id = store.appendDefinition(storeKey, def);
			return def;
		};
		const auto generate = [&](const DerivedCaseDefinition& def, QString* err) -> bool
		{
			const QList<DerivedCaseDefinition> defs = store.definitions(storeKey);
			switch (def.kind)
			{
			case DerivedCaseKind::Steps:
				return mPostDerivedCaseEngine::generateSteps(def, defs, ctx, err);
			case DerivedCaseKind::Envelope:
				return mPostDerivedCaseEngine::generateEnvelope(def, defs, ctx, err);
			case DerivedCaseKind::Superposition:
				return mPostDerivedCaseEngine::generateLinearSuperposition(def, defs, ctx, err);
			case DerivedCaseKind::Scalar:
				return mPostDerivedCaseEngine::generateScalar(def, ctx, f1, err);
			default:
				return false;
			}
		};
		//检查跑完再报结果：实参求值次序未定，不能在同一条调用里边生成边读 err
		QString err;
		const auto outcome = [&report, &err](bool ok, const QString& what)
		{
			report(ok, what + err);
		};

		//上一次运行留下的同名定义与派生帧先清掉
		for (int removed = 1; removed > 0;)
		{
			removed = 0;
			const QList<DerivedCaseDefinition> existing = store.definitions(storeKey);
			for (const DerivedCaseDefinition& def : existing)
			{
				if (!def.name.startsWith(QLatin1String("E2E-")))
					continue;
				if (store.removeDefinition(storeKey, def.id) == mPostDerivedCaseStore::RemoveResult::Removed)
					++removed;
			}
		}
		for (const std::string& n : corpus->derivedCaseNames())
		{
			if (QString::fromStdString(n).startsWith(QLatin1String("E2E-")))
				corpus->removeDerivedCase(n);
		}

		typedef mPostDerivedCaseStore::ReferenceError RefErr;
		QHash<int, double> got, got2, a1, a2, bVal, cVal;
		const QString step1 = QString::fromUtf8("第 1 步");
		const QString step2 = QString::fromUtf8("第 2 步");
		const QString envFrame = QString::fromUtf8("0：包络");
		const QString linFrame = QString::fromUtf8("0：线性叠加");

		//1 步序列：每行一帧，各自乘系数。两步故意用两种原生行存法——行号必然不同，
		//样例只有一个帧时"第 2 步"也不会被定位到第 1 步
		const DerivedCaseDefinition defA = add(DerivedCaseKind::Steps, QStringLiteral("E2E-A"),
			{ nativeByName(f1, "2"), nativeById(f2, "-1") });
		err.clear();
		outcome(generate(defA, &err) && derivedValues(defA.name, 0, &got) == 2 && close(got, scaled(v1, 2.0))
			&& derivedValues(defA.name, 1, &got) == 2 && close(got, scaled(v2, -1.0)),
			QStringLiteral("steps A: frame1=2*f1, frame2=-f2 | "));
		derivedValues(defA.name, 0, &a1);
		derivedValues(defA.name, 1, &a2);

		//2 步序列引用步序列的第 2 步：只出 1 帧，值等于对方的第 2 帧
		const DerivedCaseDefinition defE = add(DerivedCaseKind::Steps, QStringLiteral("E2E-E"),
			{ derivedRow(defA.id, defA.rows.at(1).id, defA.name, step2, "1") });
		err.clear();
		outcome(generate(defE, &err) && derivedValues(defE.name, 0, &got) == 1 && close(got, a2),
			QStringLiteral("steps E ref A.step2: 1 frame == A.frame2 | "));

		//3 步序列引用对方两步，引用行系数各自生效
		const DerivedCaseDefinition defE2 = add(DerivedCaseKind::Steps, QStringLiteral("E2E-E2"),
			{ derivedRow(defA.id, defA.rows.at(0).id, defA.name, step1, "0.5"),
				derivedRow(defA.id, defA.rows.at(1).id, defA.name, step2, "2") });
		err.clear();
		outcome(generate(defE2, &err) && derivedValues(defE2.name, 0, &got) == 2 && close(got, scaled(a1, 0.5))
			&& derivedValues(defE2.name, 1, &got) == 2 && close(got, scaled(a2, 2.0)),
			QStringLiteral("steps E2 ref A.step1*0.5 + A.step2*2 | "));

		//4 包络（Max）取原生两帧
		const DerivedCaseDefinition defC = add(DerivedCaseKind::Envelope, QStringLiteral("E2E-C"),
			{ nativeByName(f1, "1"), nativeByName(f2, "1") }, 1);
		err.clear();
		outcome(generate(defC, &err) && derivedValues(defC.name, 0, &got) == 1 && close(got, maxOf(v1, v2)),
			QStringLiteral("envelope C = max(f1, f2) | "));
		derivedValues(defC.name, 0, &cVal);

		//5 线性叠加（原生行直存帧号）：f1 + f2
		const DerivedCaseDefinition defB = add(DerivedCaseKind::Superposition, QStringLiteral("E2E-B"),
			{ nativeById(f1, "1"), nativeById(f2, "1") });
		err.clear();
		outcome(generate(defB, &err) && derivedValues(defB.name, 0, &got) == 1 && close(got, combine(v1, v2, 1.0, false)),
			QStringLiteral("linear B = f1 + f2 | "));
		derivedValues(defB.name, 0, &bVal);

		//6 步序列引用线性叠加：只出 1 帧
		const DerivedCaseDefinition defF = add(DerivedCaseKind::Steps, QStringLiteral("E2E-F"),
			{ derivedRow(defB.id, QStringLiteral("0"), defB.name, linFrame, "1") });
		err.clear();
		outcome(generate(defF, &err) && derivedValues(defF.name, 0, &got) == 1 && close(got, bVal),
			QStringLiteral("steps F ref B: 1 frame == B | "));

		//7 包络引用包络：先算内层再算外层
		const DerivedCaseDefinition defG = add(DerivedCaseKind::Envelope, QStringLiteral("E2E-G"),
			{ derivedRow(defC.id, QStringLiteral("0"), defC.name, envFrame, "1"), nativeByName(f3, "1") }, 0);
		const DerivedCaseDefinition defH = add(DerivedCaseKind::Envelope, QStringLiteral("E2E-H"),
			{ nativeByName(f1, "1"), nativeByName(f2, "1"), nativeByName(f3, "1") }, 0);
		err.clear();
		outcome(generate(defG, &err) && generate(defH, &err) && derivedValues(defG.name, 0, &got) == 1
			&& close(got, combine(cVal, v3, 0.0, true)),
			QStringLiteral("envelope G = min(C, f3), C = max(f1, f2) | "));
		{
			QHash<int, double> h;
			derivedValues(defH.name, 0, &h);
			int differ = 0;
			for (auto it = got.cbegin(); it != got.cend(); ++it)
			{
				const auto x = h.constFind(it.key());
				if (x == h.cend() || qAbs(*x - it.value()) > 1e-9)
					++differ;
			}
			qDebug().noquote() << QStringLiteral("E2E INFO envelope-of-envelope differs from flat min on %1 of %2 keys")
				.arg(differ).arg(got.size());
		}

		//8 依赖没生成过：生成引用方时自动生成
		const DerivedCaseDefinition defD = add(DerivedCaseKind::Envelope, QStringLiteral("E2E-D"),
			{ nativeByName(f3, "1"), nativeByName(f1, "1") }, 1);
		const DerivedCaseDefinition defI = add(DerivedCaseKind::Superposition, QStringLiteral("E2E-I"),
			{ derivedRow(defD.id, QStringLiteral("0"), defD.name, envFrame, "2"), nativeById(f2, "1") });
		const QHash<int, double> dExpect = maxOf(v3, v1);
		report(derivedValues(defD.name, 0, &got) == 0, QStringLiteral("dependency D not generated yet"));
		err.clear();
		outcome(generate(defI, &err) && derivedValues(defD.name, 0, &got) == 1 && close(got, dExpect)
			&& derivedValues(defI.name, 0, &got2) == 1 && close(got2, combine(scaled(dExpect, 2.0), v2, 1.0, false)),
			QStringLiteral("linear I = 2*D + f2, D auto-generated | "));

		//9 依赖的帧被清掉后，再生成引用方会补生成
		corpus->removeDerivedCase(defC.name.toStdString());
		err.clear();
		outcome(derivedValues(defC.name, 0, &got) == 0 && generate(defG, &err)
			&& derivedValues(defC.name, 0, &got) == 1 && close(got, cVal),
			QStringLiteral("dependency C regenerated after its frames were removed | "));

		//10 标量运算自己能生成，但不允许被引用（引擎、引用校验各拦一次）
		DerivedCaseDefinition defS;
		defS.kind = DerivedCaseKind::Scalar;
		defS.name = QStringLiteral("E2E-S");
		defS.scalarOp = 2;
		defS.scalarValue = 3.0;
		defS.rows = { nativeById(f1, "1") };
		defS.configured = true;
		defS.id = store.appendDefinition(storeKey, defS);
		err.clear();
		outcome(generate(defS, &err) && derivedValues(defS.name, 0, &got) == 1 && close(got, scaled(v1, 3.0)),
			QStringLiteral("scalar S = 3*f1 | "));
		const DerivedCaseDefinition defJ = add(DerivedCaseKind::Steps, QStringLiteral("E2E-J"),
			{ derivedRow(defS.id, QStringLiteral("0"), defS.name, QString::fromUtf8("0：标量运算"), "1") });
		err.clear();
		const bool jGenerated = generate(defJ, &err);
		const QList<DerivedCaseDefinition> defs = store.definitions(storeKey);
		outcome(!jGenerated && err.contains(QString::fromUtf8("标量运算")) && derivedValues(defJ.name, 0, &got) == 0
			&& mPostDerivedCaseStore::checkReferences(defs, defJ.id, { defS.id }) == RefErr::ScalarNotReferenceable,
			QStringLiteral("scalar reference rejected by engine and store | "));
		//违规引用不能留在存储里：引用校验是整集校验，后面按合法集合断言
		if (defJ.id > 0)
			store.removeDefinition(storeKey, defJ.id);

		//11 超两层、成环由引用校验拦截；两层合法（编辑中的定义要在传入的定义集里，草稿引用才会被代入）
		const DerivedCaseDefinition defK = add(DerivedCaseKind::Superposition, QStringLiteral("E2E-K"), {});
		const QList<DerivedCaseDefinition> cleanDefs = store.definitions(storeKey);
		report(mPostDerivedCaseStore::checkReferences(cleanDefs, defK.id, { defE.id }) == RefErr::DepthExceeded,
			QStringLiteral("depth: K -> E -> A rejected"));
		report(mPostDerivedCaseStore::checkReferences(cleanDefs, defA.id, { defE.id }) == RefErr::Cycle,
			QStringLiteral("cycle: A -> E -> A rejected"));
		report(mPostDerivedCaseStore::checkReferences(cleanDefs, defE.id, { defA.id }) == RefErr::None,
			QStringLiteral("two levels E -> A allowed"));

		//11b 绕过面板直接写进存储的三层链、成环：引擎在生成时兜底拦截。
		//要触发重新生成才走得到那一步，所以先把相关派生帧清掉
		const DerivedCaseDefinition defX = add(DerivedCaseKind::Steps, QStringLiteral("E2E-X"),
			{ derivedRow(defE.id, defE.rows.at(0).id, defE.name, step1, "1") });
		corpus->removeDerivedCase(defE.name.toStdString());
		corpus->removeDerivedCase(defA.name.toStdString());
		err.clear();
		outcome(!generate(defX, &err) && err.contains(QString::fromUtf8("最多支持两层")),
			QStringLiteral("engine rejects three levels X -> E -> A | "));
		DerivedCaseDefinition aCyclic = defA;
		aCyclic.rows = { defA.rows.at(0), derivedRow(defE.id, defE.rows.at(0).id, defE.name, step1, "1") };
		store.updateDefinition(storeKey, aCyclic);
		err.clear();
		outcome(!generate(defE, &err) && err.contains(QString::fromUtf8("循环")),
			QStringLiteral("engine rejects cycle E -> A -> E | "));
		store.updateDefinition(storeKey, defA);
		corpus->removeDerivedCase(defX.name.toStdString());
		if (defX.id > 0)
			store.removeDefinition(storeKey, defX.id);
		err.clear();
		outcome(generate(defE, &err) && derivedValues(defA.name, 0, &got) == 2 && derivedValues(defE.name, 0, &got) == 1,
			QStringLiteral("E regenerated after the cycle test | "));

		//12 被引用的那一步没了：引用方生成失败，它已生成的帧保持不动；对方恢复后可再生成
		DerivedCaseDefinition aShort = defA;
		aShort.rows = { defA.rows.at(0) };
		store.updateDefinition(storeKey, aShort);
		err.clear();
		const bool eGenerated = generate(defE, &err);
		outcome(!eGenerated && err.contains(QString::fromUtf8("来源不可用")) && derivedValues(defE.name, 0, &got) == 1,
			QStringLiteral("dangling step rejected, E keeps its frame | "));
		store.updateDefinition(storeKey, defA);
		err.clear();
		outcome(generate(defE, &err) && derivedValues(defA.name, 0, &got) == 2 && derivedValues(defE.name, 0, &got) == 1,
			QStringLiteral("A restored: E regenerates with A | "));

		qDebug().noquote() << QStringLiteral("E2E SUMMARY failed=%1").arg(failed);

		//截图用：只留下展示各类型成行用得上的定义，其余连同派生帧清掉（被引用的
		//定义要等引用方先删，所以反复扫到删不动为止），再切到一条新的空定义
		const QStringList keep = { defA.name, defB.name, defC.name, defS.name, defK.name };
		for (int removed = 1; removed > 0;)
		{
			removed = 0;
			const QList<DerivedCaseDefinition> existing = store.definitions(storeKey);
			for (const DerivedCaseDefinition& def : existing)
			{
				if (!def.name.startsWith(QLatin1String("E2E-")) || keep.contains(def.name))
					continue;
				corpus->removeDerivedCase(def.name.toStdString());
				if (store.removeDefinition(storeKey, def.id) == mPostDerivedCaseStore::RemoveResult::Removed)
					++removed;
			}
		}
		const DerivedCaseDefinition defShow = add(DerivedCaseKind::Steps, QStringLiteral("E2E-展示"), {});
		if (showDefId != nullptr)
			*showDefId = defShow.id;
		return failed;
	}

int mPostStepSequencePanel::debugAllVariableE2E(QWidget* progressParent)
{
	//全变量物化的端到端走查（2026-11-25 线性叠加/包络）：用当前结果库的真实帧生成
	//线性叠加与包络，逐块核对"来源帧全部可读的变量×分量都物化了且数值正确"。
	//原生值与引擎走同一条读数路径，期望值由本钩子按系数自己算
	int failed = 0;
	const auto report = [&failed](bool ok, const QString& what)
	{
		if (!ok)
			++failed;
		qDebug().noquote() << (ok ? QStringLiteral("E2E2 PASS") : QStringLiteral("E2E2 FAIL")) << what;
	};
	const auto bail = [&report, &failed](const QString& why)
	{
		report(false, why);
		qDebug().noquote() << QStringLiteral("E2E2 SUMMARY failed=%1").arg(failed);
	};

	REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
	const QString postName = (postRend != nullptr && postRend->getPostRender() != nullptr)
		? postRend->getPostDataName() : QString();
	const auto q = MIOFile::findPostCorpusQuery(postName);
	const auto corpus = std::static_pointer_cast<postbridge::PostCorpus>(
		MIOFile::findPostBridgeSession(postName));
	if (!q || !q->valid() || corpus == nullptr || postName.isEmpty())
	{
		bail(QStringLiteral("no post result context"));
		return failed;
	}
	const int storeKey = getCVM->getModelData()->getModelDataID();

	//取帧最多的工况的前三个帧；不足三个时循环复用
	QString caseName;
	QList<int> frames;
	for (const auto& g : qCaseGroups(*q))
	{
		QList<int> ids;
		for (int f : g.second)
			ids << f;
		std::sort(ids.begin(), ids.end());
		if (!ids.isEmpty() && ids.size() > frames.size())
		{
			caseName = g.first;
			frames = ids.mid(0, 3);
		}
	}
	if (frames.isEmpty())
	{
		bail(QStringLiteral("no case with frames"));
		return failed;
	}
	const int f1 = frames.at(0);
	const int f2 = frames.at(1 % frames.size());
	const int f3 = frames.at(2 % frames.size());

	const auto isComplexData = [](const postbridge::FrameVariableMetadata& v)
	{
		return std::any_of(v.compoComplex.cbegin(), v.compoComplex.cend(), [](char c) { return c != 0; });
	};
	//云图当前变量：优先取首个无层的非复数三分量变量的首个基础分量（这样能走到合量
	//分支），没有就依次退到非复数的其它分量变量、复数的三分量变量、复数的其它分量
	//变量。与云图当时选了什么无关，结果可复现
	mPostDerivedCaseEngine::GenerateContext ctx;
	ctx.postPathName = postName;
	ctx.postName = postName;
	ctx.progressParent = progressParent;
	const postbridge::FrameMetadata* md1 = q->frames().metadata(f1);
	//诊断：来源帧各变量的域、分量数、有名分量数、层数（读不出来的变量从这里能看出原因）
	if (md1 != nullptr)
		for (const postbridge::FrameVariableMetadata& v : md1->variables)
			qDebug().noquote() << QStringLiteral("E2E2 INFO variable %1 domain=%2 nCompo=%3 namedComps=%4 layers=%5")
				.arg(QString::fromStdString(v.name)).arg(v.varType).arg(v.nCompo)
				.arg(static_cast<int>(v.compoNames.size())).arg(static_cast<int>(v.layerNames.size()));
	for (int pass = 0; pass < 4 && ctx.var.isEmpty(); ++pass)
	{
		if (md1 == nullptr)
			break;
		for (const postbridge::FrameVariableMetadata& v : md1->variables)
		{
			if (v.name == "ElementNodalForce" || !v.layerNames.empty() || v.compoNames.empty())
				continue;
			const bool vector3 = v.compoNames.size() == 3;
			const bool complexVar = isComplexData(v);
			if (complexVar != (pass >= 2) || ((pass % 2 == 0) != vector3))
				continue;
			ctx.var = QString::fromStdString(v.name);
			ctx.compo = QString::fromStdString(v.compoNames.front());
			break;
		}
	}
	if (ctx.var.trimmed().isEmpty())
	{
		bail(QStringLiteral("no result variable"));
		return failed;
	}

	typedef QHash<int, double> Map;
	typedef QPair<int, double> Source;   //帧号, 系数
	const auto targetOf = [](const postbridge::PostCorpus::DerivedFrameValues& b)
	{
		mPostDerivedCaseEngine::VariableTarget t;
		t.var = QString::fromStdString(b.variable);
		t.compo = QString::fromStdString(b.component);
		t.layer = QString::fromStdString(b.layer);
		t.complexMode = QString::fromStdString(b.complexPart);
		return t;
	};
	//按目标读原生帧的值：与引擎同一条读数路径
	const auto nativeValues = [&](int frameId, const mPostDerivedCaseEngine::VariableTarget& t,
		Map* out) -> bool
	{
		out->clear();
		if (!mPostDerivedCaseEngine::readTargetFrame(ctx, frameId, t, true))
			return false;
		for (const auto& row : q->value(frameId).rows())
			out->insert(row.first, double(row.second));
		return !out->isEmpty();
	};
	const auto rowsToMap = [](const postbridge::PostCorpus::DerivedFrameValues& b)
	{
		Map out;
		for (const auto& row : b.rows)
			out.insert(row.first, double(row.second));
		return out;
	};
	const auto close = [](const Map& got, const Map& want) -> bool
	{
		if (got.isEmpty() || got.size() != want.size())
			return false;
		for (auto it = want.cbegin(); it != want.cend(); ++it)
		{
			const auto g = got.constFind(it.key());
			if (g == got.cend() || qAbs(*g - it.value()) > 1e-4 * qMax(1.0, qAbs(it.value())))
				return false;
		}
		return true;
	};
	const auto label = [](const postbridge::PostCorpus::DerivedFrameValues& b)
	{
		const QString compo = QString::fromStdString(b.component);
		return compo.isEmpty() ? QString::fromStdString(b.variable)
							   : QString::fromStdString(b.variable) + QLatin1Char(' ') + compo;
	};

	//源帧先登记成云图当前变量：生成结束后登记应原样恢复（引擎逐目标读数会改写它）
	mPostDerivedCaseEngine::VariableTarget primary;
	primary.var = ctx.var;
	primary.compo = ctx.compo;
	mPostDerivedCaseEngine::readTargetFrame(ctx, f1, primary, true);
	mPostDerivedCaseEngine::readTargetFrame(ctx, f2, primary, true);
	const auto selectionName = [corpus](int frameId) -> QString
	{
		const postbridge::PostCorpus::ValueSelection* sel = corpus->valueSelectionFor(frameId);
		return sel == nullptr ? QString()
							  : QString::fromStdString(sel->variable) + QLatin1Char('|')
									+ QString::fromStdString(sel->component);
	};
	const QString selection1 = selectionName(f1);
	const QString selection2 = selectionName(f2);

	mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
	const auto nativeById = [&](int frameId, const char* scale)
	{
		DerivedSourceRow row;
		row.id = QString::number(frameId);
		row.name = caseName;
		row.frame = qFrameDisplayName(*q, frameId);
		row.scale = QString::fromLatin1(scale);
		row.frameId = frameId;
		return row;
	};
	const auto derivedRow = [&](int defId, const QString& refRowId, const QString& name,
		const QString& frameText, const char* scale)
	{
		DerivedSourceRow row;
		row.id = mPostDerivedCaseStore::makeDerivedRowId(defId, refRowId);
		row.name = name;
		row.frame = frameText;
		row.scale = QString::fromLatin1(scale);
		row.isDerived = true;
		row.derivedId = defId;
		return row;
	};
	const auto add = [&](DerivedCaseKind kind, const QString& name, const QList<DerivedSourceRow>& rows,
		int envelopeType = 1) -> DerivedCaseDefinition
	{
		DerivedCaseDefinition def;
		def.kind = kind;
		def.name = name;
		def.envelopeType = envelopeType;
		def.rows = rows;
		def.configured = !rows.isEmpty();
		def.id = store.appendDefinition(storeKey, def);
		return def;
	};
	QElapsedTimer hookClock;
	hookClock.start();
	const auto generate = [&](const DerivedCaseDefinition& def, mPostDerivedCaseEngine::GenerateReport* reportOut,
		QString* err) -> bool
	{
		const QList<DerivedCaseDefinition> defs = store.definitions(storeKey);
		QElapsedTimer timer;
		timer.start();
		bool ok = false;
		switch (def.kind)
		{
		case DerivedCaseKind::Steps:
			ok = mPostDerivedCaseEngine::generateSteps(def, defs, ctx, err);
			break;
		case DerivedCaseKind::Envelope:
			ok = mPostDerivedCaseEngine::generateEnvelope(def, defs, ctx, err, reportOut);
			break;
		case DerivedCaseKind::Superposition:
			ok = mPostDerivedCaseEngine::generateLinearSuperposition(def, defs, ctx, err, reportOut);
			break;
		default:
			break;
		}
		//INFO：单次生成耗时（嵌套的依赖预生成计在引用方里）；钩子整体用时见 SUMMARY 行
		qDebug().noquote() << QStringLiteral("E2E2 INFO generate %1 took %2 ms").arg(def.name).arg(timer.elapsed());
		return ok;
	};
	//检查跑完再报结果：实参求值次序未定，不能在同一条调用里边生成边读 err
	QString err;
	const auto outcome = [&report, &err](bool ok, const QString& what)
	{
		report(ok, what + err);
	};

	//上一次运行留下的同名定义与派生帧先清掉（被引用的定义要等引用方先删，反复扫到删不动为止）
	for (int removed = 1; removed > 0;)
	{
		removed = 0;
		const QList<DerivedCaseDefinition> existing = store.definitions(storeKey);
		for (const DerivedCaseDefinition& def : existing)
		{
			if (!def.name.startsWith(QLatin1String("E2E2-")))
				continue;
			corpus->removeDerivedCase(def.name.toStdString());
			if (store.removeDefinition(storeKey, def.id) == mPostDerivedCaseStore::RemoveResult::Removed)
				++removed;
		}
	}

	const auto derivedIds = [&](const QString& name)
	{
		QList<int> ids;
		for (int f : q->frames().ids())
		{
			if (!q->isDerivedFrame(f))
				continue;
			const postbridge::FrameMetadata* md = q->frames().metadata(f);
			if (md != nullptr && QString::fromStdString(md->caseName) == name)
				ids << f;
		}
		std::sort(ids.begin(), ids.end());
		return ids;
	};
	const auto derivedBlocks = [&](const QString& name) -> const std::vector<postbridge::PostCorpus::DerivedFrameValues>*
	{
		const QList<int> ids = derivedIds(name);
		return ids.size() == 1 ? corpus->derivedBlocksOf(ids.first()) : nullptr;
	};
	//合量块：变量基础分量恰好 3 个、非复数，且分量不在基础分量表里（Mag 等）
	const auto magnitudeBlock = [&](const postbridge::PostCorpus::DerivedFrameValues& b) -> bool
	{
		const QString var = QString::fromStdString(b.variable);
		const postbridge::FrameVariableMetadata* entry = PostWindow::qVariableEntry(*q, f1, var);
		return entry != nullptr && entry->compoNames.size() == 3 && !isComplexData(*entry)
			&& PostWindow::compoIndexOf(*entry, QString::fromStdString(b.component)) < 0;
	};
	//一个来源帧上这个块身份的值：派生帧读对方的值块，文件帧走引擎的读数路径
	const auto sourceValues = [&](int frameId, const postbridge::PostCorpus::DerivedFrameValues& b) -> Map
	{
		Map out;
		if (corpus->isDerivedFrame(frameId))
		{
			const postbridge::PostCorpus::DerivedFrameValues* block =
				corpus->derivedValuesFor(frameId, b.variable, b.component);
			if (block != nullptr)
				for (const auto& row : block->rows)
					out.insert(row.first, double(row.second));
			return out;
		}
		nativeValues(frameId, targetOf(b), &out);
		return out;
	};
	//各来源帧上这个块身份的值
	const auto nativesOf = [&](const postbridge::PostCorpus::DerivedFrameValues& b, const QList<Source>& sources)
	{
		QList<Map> out;
		for (const Source& s : sources)
			out << sourceValues(s.first, b);
		return out;
	};
	//线性叠加的期望：逐键 Σ 系数×值；合量块取三个分量各自叠加后的模
	const auto linearExpect = [&](const postbridge::PostCorpus::DerivedFrameValues& b, const QList<Source>& sources)
	{
		if (!magnitudeBlock(b))
		{
			Map out;
			const QList<Map> natives = nativesOf(b, sources);
			for (int i = 0; i < natives.size(); ++i)
				for (auto it = natives.at(i).cbegin(); it != natives.at(i).cend(); ++it)
					out[it.key()] += it.value() * sources.at(i).second;
			return out;
		}
		const postbridge::FrameVariableMetadata* entry =
			PostWindow::qVariableEntry(*q, f1, QString::fromStdString(b.variable));
		QList<Map> comps;
		for (const auto& name : entry->compoNames)
		{
			postbridge::PostCorpus::DerivedFrameValues probe = b;
			probe.component = name;
			Map sum;
			const QList<Map> natives = nativesOf(probe, sources);
			for (int i = 0; i < natives.size(); ++i)
				for (auto it = natives.at(i).cbegin(); it != natives.at(i).cend(); ++it)
					sum[it.key()] += it.value() * sources.at(i).second;
			comps << sum;
		}
		Map out;
		for (auto it = comps.at(0).cbegin(); it != comps.at(0).cend(); ++it)
		{
			if (!comps.at(1).contains(it.key()) || !comps.at(2).contains(it.key()))
				continue;
			const double x = it.value();
			const double y = comps.at(1).value(it.key());
			const double z = comps.at(2).value(it.key());
			out.insert(it.key(), std::sqrt(x * x + y * y + z * z));
		}
		return out;
	};
	//包络的期望：逐键取各源的极小（类型 0）/极大（1）/极差（3）；键取各源交集
	const auto envelopeExpect = [&](const postbridge::PostCorpus::DerivedFrameValues& b,
		const QList<Source>& sources, int type)
	{
		const QList<Map> natives = nativesOf(b, sources);
		Map out;
		for (auto it = natives.first().cbegin(); it != natives.first().cend(); ++it)
		{
			bool all = true;
			double lo = it.value();
			double hi = it.value();
			for (int i = 1; i < natives.size() && all; ++i)
			{
				const auto found = natives.at(i).constFind(it.key());
				if (found == natives.at(i).constEnd())
					all = false;
				else
				{
					lo = qMin(lo, found.value());
					hi = qMax(hi, found.value());
				}
			}
			if (all)
				out.insert(it.key(), type == 0 ? lo : (type == 3 ? hi - lo : hi));
		}
		return out;
	};
	//逐块核对一个单帧派生工况；envelopeType<0 表示按线性叠加算期望
	const auto checkBlocks = [&](const QString& name, const QList<Source>& sources, int envelopeType,
		const QString& what) -> int
	{
		const auto* blocks = derivedBlocks(name);
		if (blocks == nullptr)
		{
			report(false, what + QStringLiteral("no single derived frame"));
			return 0;
		}
		int checked = 0;
		QStringList bad;
		for (const auto& b : *blocks)
		{
			const Map expect = envelopeType < 0 ? linearExpect(b, sources) : envelopeExpect(b, sources, envelopeType);
			if (close(rowsToMap(b), expect))
				++checked;
			else
				bad << label(b);
		}
		const QString detail = bad.isEmpty() ? QString() : QStringLiteral(" bad=") + bad.join(QLatin1Char(','));
		report(bad.isEmpty(), QStringLiteral("%1blocks=%2 checked=%3%4").arg(what).arg(static_cast<int>(blocks->size())).arg(checked).arg(detail));
		return checked;
	};

	const QList<Source> sourcesL = { qMakePair(f1, 1.0), qMakePair(f2, -1.0) };
	const QList<Source> sourcesE = { qMakePair(f1, 1.0), qMakePair(f2, 1.0) };
	//来源帧一共提供多少个"变量分量"（GUI 分量下拉同口径，含伪分量）
	int offered = 0;
	if (md1 != nullptr)
		for (const postbridge::FrameVariableMetadata& v : md1->variables)
		{
			const QStringList comps = PostWindow::qCompoNamesOf(v);
			offered += comps.isEmpty() ? 1 : static_cast<int>(comps.size());
		}

	//1 线性叠加 f1 − f2：全部可读的变量分量各一块，逐块数值正确
	const DerivedCaseDefinition defL = add(DerivedCaseKind::Superposition, QStringLiteral("E2E2-L"),
		{ nativeById(f1, "1"), nativeById(f2, "-1") });
	mPostDerivedCaseEngine::GenerateReport reportL;
	err.clear();
	const bool lGenerated = generate(defL, &reportL, &err);
	outcome(lGenerated, QStringLiteral("linear L = f1 - f2 generated | "));
	//源帧的值选择登记原样恢复——必须紧跟生成检查：后面核对各块时钩子自己还会读
	//源帧，那些读数同样会改写登记
	report(selectionName(f1) == selection1 && selectionName(f2) == selection2
		&& selection1 == ctx.var + QLatin1Char('|') + ctx.compo,
		QStringLiteral("source frame selection restored after generation | "));
	if (lGenerated)
	{
		checkBlocks(defL.name, sourcesL, -1, QStringLiteral("linear L every block | "));

		//每个变量分量要么物化了、要么在跳过名单里（元数据里有显示链读不了的特殊变量时）
		const auto* blocksL = derivedBlocks(defL.name);
		const int materialized = blocksL != nullptr ? static_cast<int>(blocksL->size()) : 0;
		report(materialized > 0 && materialized + reportL.skipped.size() == offered,
			QStringLiteral("linear L every offered result is materialized or skipped: offered=%1 materialized=%2 skipped=%3")
				.arg(offered).arg(materialized).arg(reportL.skipped.size()));
		if (!reportL.skipped.isEmpty())
			qDebug().noquote() << QStringLiteral("E2E2 INFO skipped=%1").arg(reportL.skipped.join(QStringLiteral(", ")));

		//派生帧元数据只列有块的变量，顺序与块的首现序一致
		if (blocksL != nullptr)
		{
			QStringList listed;
			if (const postbridge::FrameMetadata* md = q->frames().metadata(derivedIds(defL.name).first()))
				for (const auto& v : md->variables)
					listed << QString::fromStdString(v.name);
			QStringList blockVars;
			bool hasNode = false;
			bool hasElement = false;
			bool domainOk = true;
			for (const auto& b : *blocksL)
			{
				const QString var = QString::fromStdString(b.variable);
				if (!blockVars.contains(var))
					blockVars << var;
				const postbridge::FrameVariableMetadata* entry = PostWindow::qVariableEntry(*q, f1, var);
				if (entry != nullptr && entry->varType != b.varType)
					domainOk = false;
				if (b.varType == 0)
					hasNode = true;
				else if (b.varType == 1)
					hasElement = true;
			}
			report(listed == blockVars, QStringLiteral("linear L metadata lists exactly the variables with blocks | "));
			report(domainOk, QStringLiteral("linear L block domain follows its variable | "));
			qDebug().noquote() << QStringLiteral("E2E2 INFO domains node=%1 element=%2 blocks=%3")
				.arg(hasNode).arg(hasElement).arg(materialized);

			//INFO：叠加的 Mag 与"各源 Mag 线性相加"差多少个键。没有差只说明样例里
			//各源同向，比较不出两种口径
			for (const auto& b : *blocksL)
			{
				if (!magnitudeBlock(b) || b.component != "Mag")
					continue;
				Map linearMag;
				const QList<Map> natives = nativesOf(b, sourcesL);
				for (int i = 0; i < natives.size(); ++i)
					for (auto it = natives.at(i).cbegin(); it != natives.at(i).cend(); ++it)
						linearMag[it.key()] += it.value() * sourcesL.at(i).second;
				const Map derivedMag = rowsToMap(b);
				int differ = 0;
				for (auto it = derivedMag.cbegin(); it != derivedMag.cend(); ++it)
				{
					const auto l = linearMag.constFind(it.key());
					if (l == linearMag.cend() || qAbs(*l - it.value()) > 1e-6 * qMax(1.0, qAbs(it.value())))
						++differ;
				}
				qDebug().noquote() << QStringLiteral("E2E2 INFO superposed Mag differs from the linear sum of source magnitudes on %1 of %2 keys (%3)")
					.arg(differ).arg(derivedMag.size()).arg(label(b));
			}
		}

	}

	//2 包络：极大与极差，逐块数值正确（伪分量在包络里当标量场归约）
	const DerivedCaseDefinition defE = add(DerivedCaseKind::Envelope, QStringLiteral("E2E2-E"),
		{ nativeById(f1, "1"), nativeById(f2, "1") }, 1);
	mPostDerivedCaseEngine::GenerateReport reportE;
	err.clear();
	const bool eGenerated = generate(defE, &reportE, &err);
	outcome(eGenerated, QStringLiteral("envelope E = max(f1, f2) generated | "));
	if (eGenerated)
		checkBlocks(defE.name, sourcesE, 1, QStringLiteral("envelope E max every block | "));
	const DerivedCaseDefinition defR = add(DerivedCaseKind::Envelope, QStringLiteral("E2E2-R"),
		{ nativeById(f1, "1"), nativeById(f2, "1") }, 3);
	err.clear();
	const bool rGenerated = generate(defR, nullptr, &err);
	outcome(rGenerated, QStringLiteral("envelope R = range(f1, f2) generated | "));
	if (rGenerated)
		checkBlocks(defR.name, sourcesE, 3, QStringLiteral("envelope R range every block | "));

	//3 线性叠加引用包络：2×E + f3，逐块正确（依赖按全变量生成，外层各块都有源）。
	//期望按"每个来源帧上这个块身份的值"算，派生来源读对方的值块；Mag 取叠加后
	//分量的模，与其它线性叠加同口径
	const QString envFrame = QString::fromUtf8("0：包络");
	const QList<int> eIdsBefore = derivedIds(defE.name);
	const int eFrameBefore = eIdsBefore.isEmpty() ? -1 : eIdsBefore.first();
	const DerivedCaseDefinition defI = add(DerivedCaseKind::Superposition, QStringLiteral("E2E2-I"),
		{ derivedRow(defE.id, QStringLiteral("0"), defE.name, envFrame, "2"), nativeById(f3, "1") });
	mPostDerivedCaseEngine::GenerateReport reportI;
	err.clear();
	const bool iGenerated = generate(defI, &reportI, &err);
	outcome(iGenerated, QStringLiteral("linear I = 2*E + f3 generated | "));
	if (iGenerated && eGenerated)
	{
		if (eFrameBefore > 0)
			checkBlocks(defI.name, QList<Source>{ qMakePair(eFrameBefore, 2.0), qMakePair(f3, 1.0) }, -1,
				QStringLiteral("linear I = 2*E + f3 every block | "));
		const auto* blocksE = derivedBlocks(defE.name);
		const auto* blocksI = derivedBlocks(defI.name);
		report(blocksE != nullptr && blocksI != nullptr && blocksE->size() == blocksI->size(),
			QStringLiteral("linear I has a block for every block of E | "));
		//跳过名单不应超过依赖 E 自己跳过的那些（E 读不出来的变量，I 也拿不到）
		QStringList skippedE = reportE.skipped;
		QStringList skippedI = reportI.skipped;
		skippedE.sort();
		skippedI.sort();
		report(skippedI == skippedE, QStringLiteral("linear I skips nothing beyond what E skipped: %1 | ")
			.arg(skippedI.join(QStringLiteral(", "))));
		//E 已经含全部可读目标：不该被重算（帧号不变）
		const QList<int> eIdsAfter = derivedIds(defE.name);
		report(eFrameBefore > 0 && eIdsAfter.size() == 1 && eIdsAfter.first() == eFrameBefore,
			QStringLiteral("dependency E not regenerated when it already has every readable target | "));
	}

	//4 步序列仍只有云图当前变量一块；引用它的线性叠加收窄到这一个变量并提示
	const DerivedCaseDefinition defA = add(DerivedCaseKind::Steps, QStringLiteral("E2E2-A"),
		{ nativeById(f1, "1"), nativeById(f2, "1") });
	err.clear();
	const bool aGenerated = generate(defA, nullptr, &err);
	outcome(aGenerated, QStringLiteral("steps A generated | "));
	const QList<int> idsA = derivedIds(defA.name);
	bool aSingle = idsA.size() == 2;
	for (int f : idsA)
	{
		const auto* blocks = corpus->derivedBlocksOf(f);
		aSingle = aSingle && blocks != nullptr && blocks->size() == 1
			&& QString::fromStdString(blocks->front().variable) == ctx.var
			&& QString::fromStdString(blocks->front().component) == ctx.compo;
	}
	report(aSingle, QStringLiteral("steps frames still hold exactly the cloud variable block | "));
	const QString step1 = QString::fromUtf8("第 1 步");
	const DerivedCaseDefinition defJ = add(DerivedCaseKind::Superposition, QStringLiteral("E2E2-J"),
		{ derivedRow(defA.id, defA.rows.at(0).id, defA.name, step1, "1"), nativeById(f3, "1") });
	mPostDerivedCaseEngine::GenerateReport reportJ;
	err.clear();
	const bool jGenerated = generate(defJ, &reportJ, &err);
	outcome(jGenerated, QStringLiteral("linear J = A.step1 + f3 generated | "));
	if (jGenerated)
		checkBlocks(defJ.name, QList<Source>{ qMakePair(f1, 1.0), qMakePair(f3, 1.0) }, -1,
			QStringLiteral("linear J narrowed to the cloud variable: blocks=%1 skipped=%2 | ")
				.arg(reportJ.targetCount).arg(reportJ.skipped.size()));
	//只有云图当前变量一个分量可提供时，没有别的可跳过
	report(jGenerated && reportJ.targetCount == 1 && (offered <= 1 || !reportJ.skipped.isEmpty()),
		QStringLiteral("linear J narrowed to 1 block and reported the skipped variables | "));

	//5 内存预检取消：生成中止，已生成的结果不动
	ctx.memoryConfirm = [](qint64, int) { return false; };
	err.clear();
	const bool lCancelled = generate(defL, nullptr, &err);
	ctx.memoryConfirm = nullptr;
	outcome(!lCancelled && err.contains(QString::fromUtf8("已取消生成")),
		QStringLiteral("linear L regeneration cancelled by the memory precheck | "));
	if (lGenerated)
		checkBlocks(defL.name, sourcesL, -1, QStringLiteral("linear L intact after the cancelled regeneration | "));

	qDebug().noquote() << QStringLiteral("E2E2 SUMMARY failed=%1 hook=%2 ms").arg(failed).arg(hookClock.elapsed());

	//检查跑完把临时定义与派生帧清掉
	for (int removed = 1; removed > 0;)
	{
		removed = 0;
		const QList<DerivedCaseDefinition> existing = store.definitions(storeKey);
		for (const DerivedCaseDefinition& def : existing)
		{
			if (!def.name.startsWith(QLatin1String("E2E2-")))
				continue;
			corpus->removeDerivedCase(def.name.toStdString());
			if (store.removeDefinition(storeKey, def.id) == mPostDerivedCaseStore::RemoveResult::Removed)
				++removed;
		}
	}
	return failed;
}


	void mPostStepSequencePanel::slot_debugDerivedReferenceE2E()
	{
		int showDefId = -1;
		debugDerivedReferenceE2E(this, &showDefId);
		//截图用：切到那条新的空定义，来源表即列出各类型的行
		if (showDefId > 0)
			editDefinition(showDefId);
	}

	void mPostStepSequencePanel::showMessage(const QString& text, bool error)
	{
		if (text.isEmpty())
		{
			_feedback->clear();
			//行级显隐（QFormLayout 对 hide 的 widget 仍保留行占位——踩坑 27 口径）
			_nativeFold->setRowVisible(_feedback, false);
			_feedback->hide();
			return;
		}
		_feedback->setText(text);
		_feedback->setStyleSheet(
			QString("QLabel{color:%1;font-size:%2px;border:0;background:transparent;padding:0 2px;}")
			.arg(error ? kError : kMuted).arg(UiMetrics::helperFontSize()));
		_feedback->show();
		_nativeFold->setRowVisible(_feedback, true);
	}

	void mPostStepSequencePanel::hideEvent(QHideEvent* event)
	{
		//本面板无拾取/武装瞬时态；仅收错误反馈避免重开残留（定义与草稿为进程态保留）
		showMessage(QString());
		mPanelBase::hideEvent(event);
	}

	void mPostStepSequencePanel::slot_changeLanguage(int language)
	{
		_langEn = (language != 0);
		applyLanguageTexts();
	}

	void mPostStepSequencePanel::applyLanguageTexts()
	{
		_definitionFold->setTitle(_langEn ? QStringLiteral("Step Sequence Definition")
			: QString::fromUtf8("步序列定义"));
		_nativeFold->setTitle(_langEn ? QStringLiteral("Load Cases") : QString::fromUtf8("工况"));
		_nameLabel->setText(_langEn ? QStringLiteral("Derived Case") : QString::fromUtf8("派生工况"));
		_searchEdit->setPlaceholderText(_langEn ? QStringLiteral("Search cases or frames")
			: QString::fromUtf8("搜索工况或帧"));
		_table->setHorizontalHeaderLabels(QStringList
			{
				QString(),
				_langEn ? QStringLiteral("Native Case") : QString::fromUtf8("原生工况"),
				_langEn ? QStringLiteral("Frame") : QString::fromUtf8("帧"),
				_langEn ? QStringLiteral("Scale") : QString::fromUtf8("缩放系数")
			});
		_scaleLabel->setText(_langEn ? QStringLiteral("Scale") : QString::fromUtf8("缩放系数"));
		_btnApplyScale->setText(_langEn ? QStringLiteral("Set") : QString::fromUtf8("设置"));
		_buttonGenerate->setText(_langEn ? QStringLiteral("Generate") : QString::fromUtf8("生成"));
		//来源行文案（禁用原因/第N步）随语言重建后再重绘（组头/空态/状态标签）；
		//rebuildSources 以当前草稿合并，勾选与系数不丢
		if (_editingId > 0)
			rebuildSources();
		renderTable();
	}
}
