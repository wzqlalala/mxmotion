#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mStrengthReportDlg.h"
#include "mIMxdbFileNewChain.h"   // findPostFrameTable/Entry（X1 件2）
#include "PostBridge/PostCorpusQuery.h"  // q 完整类型（valid/parts）

#include "mStrengthReportAutoPreview.h"
#include "mStrengthReportCollector.h"
#include "mStrengthReportContainerProbe.h"
#include "mStrengthReportEngineRunner.h"
#include "mStrengthReportImportWizard.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>   //【B-01 2026-11-20】导出完成后打开输出文件/所在目录
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <algorithm>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QJsonObject>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QLocale>
#include <QMap>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>   //【子图管理对话框 2026-11-19】std::function（行重建递归闭包）

#include "mViewportModelManager.h"       //getCVM/VMManager（只读调用+视口状态信号）
#include "mViewportModel.h"              //getCVM 完整类型（getPostRenderWidget 调用）
#include "mxr/view/REBUILD_PostRend.h"   //REBUILD_PostRend：getPostRender/setLogoVisible（只调用）
#include "mxr/view/CCSMRendWidget.h"     //【前处理视口截图支持】getPreRenderWidget 完整类型
#include "PreViewportWidget.h"           //【前处理视口截图支持】getPreViewportWidget 完整类型
#include "mGlobalSignals.h"              //MxFunctions::mGlobalSignals::outputMessageSig（E10 "[强度报告]"前缀）
#include "mMechGlobalSignals.h"          //MechCommon::mMechGlobalSignals::changedFrame（批次 C 切帧链
                                         //——与手动同链：云图面板 slot_changedFrame 连接先例
                                         //mPost3DResult.cpp:631、调用先例 mPostAdvancedQuery.cpp:413）
                                         //只读枚举（Collector::currentPostDb 同源链副本）
#include "mPostDataManager.h"            //Physical_Post 管理器头（db 取数链已随 X1 库族退役；现无直接调用，防传递依赖缺口暂留）
#include "mModelData.h"                  //ModelData::mModelData::getManager
#include "mElementFunction.h"            //本轮：elementMetaCount/getElementString（单元类型候选，FR-311 同源）
#include "mPostGUIData.h"                //本轮：getGUIDataByPostRender→_cloudFrame（帧号取法=collectModelStats 同源）
using namespace PostData;


using namespace MechPreData;

namespace StrengthReport
{
	namespace
	{
		//三期批次 C：postDB 只读取数链文件内副本（Collector::currentPostDb 同源——FR-333
		//建议帧号枚举用；匿名命名空间副本惯例同 AutoPreview.cpp 批次 B）
		// X1 件2：db getter 退役→名键版（会话登记按名直查的 GUI 侧同源口径）
		QString currentPostNameDlg()
		{
			REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
			return postRend != nullptr ? postRend->getPostDataName() : QString();
		}

		// 帧号枚举（FR-333 建议帧号口径）：帧表按工况名过滤取 frameNum——db
		// getCaseFrameNamesAndIDs 的帧表对应物（X1 1d-B 引入，同源转换）
		std::vector<QPair<QString, int>> frameListOfCase(const QString& postName, const QString& caseName)
		{
			std::vector<QPair<QString, int>> frames;
			QVector<MIOFile::MxFrameEntryInfo> table;
			if (!MIOFile::findPostFrameTable(postName, table))
				return frames;
			for (const auto& e : table)
			{
				if (e.caseName == caseName && e.frameNum > 0)
					frames.push_back(qMakePair(e.file, e.frameNum));
			}
			return frames;
		}

		//S10：映射对话框四列下拉候选（云图面板同源只读通道，复用 AutoCapture.cpp:312
		//postDB 注册面取数先例；postDB 空=空候选，editable 手输兜底）
		QStringList slotCaseCandidatesDlg(const QString& postName)
		{
			// X1 件2：工况候选换 q 分组键（云图面板同口径）
			QStringList names;
			const auto q = MIOFile::findPostCorpusQuery(postName);
			if (q && q->valid())
				for (const auto& g : PostWindow::qCaseGroups(*q))
					names << g.first;
			names.removeAll(QString());   //空名不进工况下拉
			return names;
		}
		QStringList slotVarCandidatesDlg(const QString& postName)
		{
			// X1 件2：变量候选换帧表全表变量并集（db getAllVariableNames 对应物）
			QStringList names;
			QVector<MIOFile::MxFrameEntryInfo> table;
			if (MIOFile::findPostFrameTable(postName, table))
				for (const auto& e : table)
					for (const auto& v : e.vars)
						if (!v.varName.isEmpty() && !names.contains(v.varName))
							names << v.varName;
			names.prepend(QStringLiteral("SolidColor"));   //伪变量首项=云图面板同口径
			return names;
		}
		QStringList slotCompoCandidatesDlg(const QString& postName, const QString& var)
		{
			// X1 件2：分量候选换帧表该变量分量名并集
			QStringList names;
			if (var.isEmpty())
				return names;
			QVector<MIOFile::MxFrameEntryInfo> table;
			if (MIOFile::findPostFrameTable(postName, table))
				for (const auto& e : table)
					for (const auto& v : e.vars)
						if (v.varName == var)
							for (const QString& c : v.compoNames)
								if (!names.contains(c))
									names << c;
			return names;
		}
		QStringList slotFrameCandidatesDlg(const QString& postName, const QString& caseName)
		{
			// X1 件2：帧候选换帧表 frameNum 序列（getCaseFrameNamesAndIDs 对应物）
			QStringList ids;
			if (caseName.isEmpty())
				return ids;
			for (const auto& f : frameListOfCase(postName, caseName))
				ids << QString::number(f.second);
			return ids;
		}
		//——本轮：人工补录区下拉候选（内置通用词表）——
		//兜底候选用词沿用 UI-05 界面用词表基线（.dev-workflow/template-docx-report/
		//checks/s5-phase3/fix11/UI-05-界面用词表.md）与 htsy 模板 §6.1 括号占位措辞，
		//不新造术语；词表内容集中于此便于后续调整（约束/加载形式各末位含"其它"）
		const QStringList& genericConstraintDescs()
		{
			//约束形式：CAE 常见支承/连接措辞（"固支/简支/悬臂"为 UI-05 A 类术语）
			static const QStringList list
			{ QStringLiteral("两端固支"), QStringLiteral("一端固支"), QStringLiteral("简支"),
			  QStringLiteral("悬臂"), QStringLiteral("弹性支撑"), QStringLiteral("螺栓连接"),
			  QStringLiteral("焊接"), QStringLiteral("其它") };
			return list;
		}
		const QStringList& genericLoadCaseDescs()
		{
			//加载形式：静/分布/集中/压力/温度/惯性/随机振动（模板 §5 载荷工况域措辞）
			static const QStringList list
			{ QStringLiteral("静载"), QStringLiteral("均布载荷"), QStringLiteral("集中载荷"),
			  QStringLiteral("压力载荷"), QStringLiteral("温度载荷"), QStringLiteral("惯性载荷"),
			  QStringLiteral("随机振动"), QStringLiteral("其它") };
			return list;
		}
		const QStringList& genericLoadTypes()
		{
			//载荷类型：分析类别（模板 §6.1 占位+UI-05 A 类术语：静力/模态/屈曲族）
			static const QStringList list
			{ QStringLiteral("静力"), QStringLiteral("瞬态动力"), QStringLiteral("模态"),
			  QStringLiteral("谐响应"), QStringLiteral("疲劳"), QStringLiteral("热-结构耦合"),
			  QStringLiteral("其它") };
			return list;
		}
		const QStringList& genericCalcMethods()
		{
			//计算方法：求解类型措辞（"模态分析"UI-05 A 类；静力学/动力学族）
			static const QStringList list
			{ QStringLiteral("线性静力学分析"), QStringLiteral("非线性静力学分析"),
			  QStringLiteral("模态分析"), QStringLiteral("瞬态动力学分析"),
			  QStringLiteral("谐响应分析"), QStringLiteral("疲劳分析"), QStringLiteral("其它") };
			return list;
		}
		const QStringList& genericElementTypes()
		{
			//单元类型：按网格拓扑措辞（UI-05 A 类"单元类型"域；"壳单元/梁单元"同 A 类）
			static const QStringList list
			{ QStringLiteral("四面体"), QStringLiteral("六面体"), QStringLiteral("三棱柱"),
			  QStringLiteral("壳单元"), QStringLiteral("梁单元"), QStringLiteral("混合"),
			  QStringLiteral("其它") };
			return list;
		}

		// X1 件2：模型单元型候选（db 逐型计数 getNumByEleType）随库族退役断供——
		// 空表=下拉手输兜底（editable，S10 既有降级形态；known-diff，X2 手测）。
		QStringList collectModelElementTypes()
		{
			return {};
		}

		//模型候选：对象名（报告标题 "XXX"位）——后处理数据名（=项目标识同源，D-12）+
		//模型侧部件名清单（getAllNames(Physical_Part)，材料名兜底通道同款取法）
		QStringList collectModelObjectNames()
		{
			QStringList out;
			REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
			if (postRend != nullptr)
			{
				const QString postName = postRend->getPostDataName();
				if (!postName.isEmpty())
					out.append(postName);
			}
			if (ModelData::mModelData* modelData = getCVM->getModelData())
			{
				const QStringList partNames = modelData->getAllNames(MxFunctions::Physical_Part);
				for (const QString& name : partNames)
				{
					if (!name.isEmpty() && !out.contains(name))
						out.append(name);   //保序去重
				}
			}
			return out;
		}

		//E10：独立临时目录（数据集 JSON/规则层取出副本落此，与既有导出临时区隔离）
		QString strengthReportTempDir()
		{
			return QDir::temp().absoluteFilePath(QStringLiteral("mx_strength_report_tmp"));
		}

		//——文本表高度自伸缩（用户需求 2026-11-19）：高度=表头+数据行总高+边框（随行数
	//自适应）；上限 kTextTableMaxHeight 封顶出垂直滚动条（Qt::ScrollBarAsNeeded）；
	//少行收缩贴合不小于表头+1 行。Tab1 文本槽表 _textSlotPreview（T1 说明＝当前值
	//两列表）专用（与 Tab0 _table 同款算法，见 mStrengthReportAutoPreview.cpp）；
	//刷新点=refreshTextSlotPreview 尾部，勿散落——
	const int kTextTableMaxHeight = 280;   //高度上限常量（便于调整）

	void fitTextTableHeight(QTableWidget* table)
	{
		if (table == nullptr)
			return;
		table->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		table->resizeRowsToContents();   //行高按当前字体+内容实际行高取
		const int frame = 2 * table->frameWidth();
		const int head = table->horizontalHeader()->height();
		int rowsHeight = 0;
		const int n = table->rowCount();
		for (int i = 0; i < n; ++i)
			rowsHeight += table->rowHeight(i);
		const int rowRef = n > 0 ? table->rowHeight(0)
			: table->verticalHeader()->defaultSectionSize();
		const int minH = head + rowRef + frame + 2;   //最低可用高=表头+1 行
		table->setFixedHeight(qBound(minH, head + rowsHeight + frame + 2, kTextTableMaxHeight));
	}

	//UI-01：全局 QSS（mApplicationStart.qss）将 QPushButton 宽度钉为 80px（width:80px），
		//QSS width 会钳制 sizeHint——长文案按钮文本被截断。按字体实际宽度抬高最小宽度
		//下限（+左右内边距 24px），布局遵守显式 minimumWidth，完整文本可见
		void fitBtnMinWidth(QPushButton* btn)
		{
			if (btn == nullptr)
				return;
			const int textW = btn->fontMetrics().horizontalAdvance(btn->text());
			btn->setMinimumWidth(textW + 24);
		}

		//页签③操作按钮查找（行内操作区=抓取/导入/清除三钮，行重建由表清空重建承载）
		QPushButton* imageActionBtn(QTableWidget* table, int row, int index)
		{
			QWidget* cell = table->cellWidget(row, 2);
			if (cell == nullptr)
				return nullptr;
			const QList<QPushButton*> btns = cell->findChildren<QPushButton*>();
			return index >= 0 && index < btns.size() ? btns.at(index) : nullptr;
		}

		//只读单元格（CB-05：页签③整表开了编辑触发器，仅"题注"列可编辑单元格
		//保留 ItemIsEditable，其余列一律剥该标志防误编辑）
		QTableWidgetItem* readOnlyItem(const QString& text)
		{
			QTableWidgetItem* item = new QTableWidgetItem(text);
			item->setFlags(item->flags() & ~Qt::ItemIsEditable);
			return item;
		}

		//UI-04：批量截图失败原因码→用户短标签（导出汇总"（原因：槽=标签）"呈现——
		//内部英文分类码不得直出用户界面；完整中文原因见逐槽 tooltip 与输出窗口消息）
		QString captureFailLabel(const QString& code)
		{
			if (code == QStringLiteral("ViewportClosed"))
				return QStringLiteral("视口已关闭");
			if (code == QStringLiteral("RenderUnreachable"))
				return QStringLiteral("3D 渲染不可用");
			if (code == QStringLiteral("Playing"))
				return QStringLiteral("动画播放中");
			if (code == QStringLiteral("MappingMismatch"))
				return QStringLiteral("对应不符");
			if (code == QStringLiteral("Timeout"))
				return QStringLiteral("等待超时");
			if (code == QStringLiteral("Aborted"))
				return QStringLiteral("已中止");
			if (code == QStringLiteral("GrabFailed"))
				return QStringLiteral("保存失败");
			if (code == QStringLiteral("ImageUnreadable"))
				return QStringLiteral("文件不可读");
			return code;
		}

		//——二期批次 B：页签②录入逐字段校验（08 §2.3/09 §4.5）——
		//录入值类型：非负数值（应力峰值/位移最大值/最大应力）、正数（剩余系数）、
		//正整数字符串（失稳模态阶次——数据字典 string，存储/发射均为字符串形态）
		enum EntryKind { NonNegativeNumber, PositiveNumber, PositiveIntText };

		//空文本=未录（显式 null）；非法=ok=false+reason；E2.2 不落配置由调用方承担
		bool parseEntryValue(const QString& text, EntryKind kind, QJsonValue& out, QString& reason)
		{
			out = QJsonValue(QJsonValue::Null);
			reason.clear();
			if (text.isEmpty())
				return true;
			switch (kind)
			{
			case NonNegativeNumber:
			case PositiveNumber:
			{
				bool ok = false;
				const double v = QLocale::c().toDouble(text, &ok);
				if (!ok)
				{
					reason = QStringLiteral("应为数值");
					return false;
				}
				if (kind == NonNegativeNumber && v < 0.0)
				{
					reason = QStringLiteral("应为非负数值");
					return false;
				}
				if (kind == PositiveNumber && v <= 0.0)
				{
					reason = QStringLiteral("应为正数");
					return false;
				}
				out = QJsonValue(v);
				return true;
			}
			case PositiveIntText:
			{
				static const QRegularExpression re(QStringLiteral("^[0-9]+$"));
				if (!re.match(text).hasMatch() || text.toLongLong() <= 0)
				{
					reason = QStringLiteral("应为正整数（失稳模态阶次）");
					return false;
				}
				out = QJsonValue(text);   //数据字典 string——发射字符串形态
				return true;
			}
			}
			return true;
		}

		//配置值对象→回显文本（数值去多余零、失稳阶次原文、null/缺=空）
		QString entryDisplayText(const QJsonValue& v)
		{
			if (v.isDouble())
				return QLocale::c().toString(v.toDouble(), 'g', 15);
			if (v.isString())
				return v.toString();
			return QString();
		}
	}

	//——【表头真合并渲染补丁 2026-11-19·用户实测】工况表格区横向表头子类——
	//背景：表7（计算载荷）表头"端面载荷"col_span=2（模板 w:gridSpan=2），此前以
	//"被跨格空命名"呈现——被跨列仍是一段独立表头段（空文字+两侧分隔线），用户
	//视为幻影空列。QHeaderView 无 setSpan（Qt 限制），真合并观感=子类重写
	//paintSection：按 col_span 映射把跨列区段整体绘制一次（标签文字居中于合并
	//区段、区段内部不画分隔线）。区段横向跨多物理列时文字/外边框按区段整体矩形
	//绘制、经 clip 交=本格分段呈现（逐格续绘，滚动/局部重绘完备、同像素不重描）。
	//无合并表（映射空/跨 1 列）走基类默认绘制=零变化；不排序（点击禁用+视图
	//setSortingEnabled(false)——排序指示器/点击态与合并区段绘制冲突面一并关闭）。
	class MergedHeaderView : public QHeaderView
	{
	public:
		explicit MergedHeaderView(QWidget* parent)
			: QHeaderView(Qt::Horizontal, parent)
		{
			setSectionsClickable(false);
		}
		QMap<int, int> colSpans;   //起始网格列→跨列数（仅 >1 项；与
		                           //rebuildCaseTableArea headColSpans 同源，
		                           //随（槽,模板）区重建刷新——表8 等无 col_span
		                           //表=空映射全列默认绘制）
		QColor fillColor = QColor(0xF2, 0xF2, 0xF2);   //区段底色（缺省浅灰=无底纹
		                           //模板缺省；有底纹模板随区重建赋模板色，与样式表
		                           //同色——span1 普通格走样式表绘制观感一致）
	protected:
		void paintSection(QPainter* painter, const QRect& rect,
			int logicalIndex) const override
		{
			if (!rect.isValid())
				return;
			//定位所属合并组（起始列, 跨数）；span1 且非被跨格=基类默认绘制
			int start = logicalIndex;
			int span = colSpans.value(logicalIndex, 1);
			if (span <= 1)
			{
				for (auto it = colSpans.constBegin(); it != colSpans.constEnd(); ++it)
				{
					if (it.key() < logicalIndex
						&& logicalIndex < it.key() + it.value())
					{
						start = it.key();
						span = it.value();
						break;
					}
				}
				if (span <= 1)
				{
					QHeaderView::paintSection(painter, rect, logicalIndex);
					return;
				}
			}
			//合并区段整体矩形（视口坐标）：起始列位置+逐格宽累计（越界防
			//御=按现有列收敛；槽切换后映射与列数同步刷新，此为兜底）
			QRect group(sectionViewportPosition(start), rect.top(), 0, rect.height());
			for (int i = start; i < start + span && i < count(); ++i)
				group.setWidth(group.width() + sectionSize(i));
			painter->save();
			//整格底色（不调基类样式绘制=区段内零分隔线、零点击态/排序指示器）
			painter->fillRect(rect, fillColor);
			//clip 交=本格：文字按区段矩形居中绘制、被跨格分段续绘同一文字
			//（每个可见像素恰由其所属格绘制一次）
			painter->setClipRect(rect, Qt::IntersectClip);
			painter->setPen(palette().color(QPalette::WindowText));
			const QString text = (model() != nullptr)
				? model()->headerData(start, orientation(),
					Qt::DisplayRole).toString() : QString();
			painter->drawText(group, Qt::AlignCenter, text);
			//外边框：顶/底全宽+左（仅首格）/右（仅末格）1px——与样式表同色
			//（#D0D0D0）观感一致；区段内部不画任何分隔线
			const QColor border(0xD0, 0xD0, 0xD0);
			painter->fillRect(QRect(group.left(), rect.top(), group.width(), 1), border);
			painter->fillRect(QRect(group.left(), rect.bottom(), group.width(), 1), border);
			if (logicalIndex == start)
				painter->fillRect(QRect(group.left(), rect.top(), 1,
					rect.height()), border);
			if (logicalIndex == start + span - 1)
				painter->fillRect(QRect(group.right(), rect.top(), 1,
					rect.height()), border);
			painter->restore();
		}
	};

	namespace
	{
		//单例句柄（showInstance/activeInstance 共用；对话框关闭=hide 单例存活——02 §6）
		QPointer<mStrengthReportDlg> s_strengthDlgInstance;
	}

	void mStrengthReportDlg::showInstance(QWidget* parent)
	{
		if (s_strengthDlgInstance.isNull())
			s_strengthDlgInstance = new mStrengthReportDlg(parent);
		else
		{
			//【审计R1 E-01】单例重开（hide→show，构造链不重跑）补一次幂等刷新——
			//派生工况可在向导之外（派生面板）新建/删除且变更方无信号，重开是唯一
			//可靠刷新触点；refreshCollectedData 覆盖清单重建链（rebuildCaseScopeUi
			//→rebuildCaseList=清单表+三下拉）+材料行集+候选重填，缺项状态行随后
			//单点刷新（内部 _loadState 守卫，未加载态自动跳过）。导出进行中不刷新
			//（重建链不与导出装配互踩——重开仅前移窗口）
			if (!s_strengthDlgInstance->_exporting)
			{
				s_strengthDlgInstance->refreshCollectedData();
				//【审计R2 R2-C-01】刷新链补覆盖页签③图表面：上链 rebuildCaseList 的
				//_currentCase 失配收缩（当前工况为已删派生/手动工况时回落清单首项）后，
				//Tab3 行状态（缩略图/已就绪/⚠缺图/子图分组）须按新当前工况重建——否则
				//与按新 _currentCase 落图键的 [抓取] 并存=呈现失一致；重建幂等（构造/
				//回显链同款无条件调用，未加载态空表回落无副作用）
				s_strengthDlgInstance->rebuildImageTable();
				s_strengthDlgInstance->refreshMissingStatusLine();
			}
		}
		//非模态（T-23/B15/U-01=A）：不设 WindowModality——页签③"切变量↔回抓取"
		//交替流在应用级模态下物理不可达
		s_strengthDlgInstance->show();
		s_strengthDlgInstance->raise();
		s_strengthDlgInstance->activateWindow();
	}

	mStrengthReportDlg* mStrengthReportDlg::activeInstance()
	{
		return s_strengthDlgInstance.data();
	}

	//——自动化注入面（tdr-export-audit E 线 E2E 脚本化；实现见头文件契约）——
	void mStrengthReportDlg::automationLoadContainer(const QString& containerPath)
	{
		if (_exporting)
			return;
		_containerPathEdit->setText(containerPath);
		slot_revalidate();   //既有真实链：校验数据集构建→probe→slot_onProbeFinished 状态机
	}

	int mStrengthReportDlg::automationLoadState() const
	{
		return static_cast<int>(_loadState);
	}

	bool mStrengthReportDlg::automationProbeRunning() const
	{
		return _probe != nullptr && _probe->isRunning();
	}

	QStringList mStrengthReportDlg::automationValidationErrors() const
	{
		return _validationErrors;
	}

	bool mStrengthReportDlg::automationExportSettled() const
	{
		return _automationExportSettled;
	}

	bool mStrengthReportDlg::automationExportOk() const
	{
		return _automationExportOk;
	}

	QString mStrengthReportDlg::automationExportSummary() const
	{
		return _automationExportSummary;
	}

	bool mStrengthReportDlg::applyAutomationConfig(const QJsonObject& cfg, QString& err)
	{
		//键面（全部可选，按需给键）：
		//  manual_cases:[工况名…]                    →手动工况有序表（导出章序=自动段+本表）
		//  manual_materials:[材料名…]                →手动材料有序表（导出 materials[]=自动段+本表，
		//                                              docx-report-5fixes）
		//  derived_excluded:[派生工况名…]            →"不导出"派生工况名表（不生成导出章，
		//                                              docx-report-5fixes）
		//  base:{software_name,element_type,project_subject,constraint_desc,load_case_desc,
		//        load_type,calc_method,prepost_software_name,solver_software_name,
		//        missing_policy}                     →页签①基础区补录+缺项策略
		//  case_texts :[{case,bind,value}]           →工况文本（caseTexts"<工况>|<bind>"）
		//  case_tables:[{case,slot,rows,kinds}]      →工况表格矩阵（caseTables"<工况>|<槽键>"，
		//                                              rows=物理格序二维数组，引擎矩阵通道）
		//  case_results:[{case,stress_peak,displacement_max,buckling_mode,reserve_factor}]
		//                                            →页签②results 录入（表 8 值列绑定通道）
		//  image_paths :[{key,path}]                 →截图/导入路径注入（键=槽键，动态子图=
		//                                              "<槽>#<序>"[|case|<工况>]，通配=全部工况）
		//  image_captions:[{key,text}]               →题注（键形同 image_paths）
		//  auto_capture:bool                         →自动截图总开关（false=导出完全不进截图段）
		//  watermark_off:bool                        →页签④无水印截图开关
		//注入后会话内有效（不落 project_config.json）并 echoConfigToUi 全页签回显；
		//路径类值要求文件在位（与导入链"文件在盘"口径一致），缺失=条目错误聚合上报
		if (_exporting)
		{
			err = QStringLiteral("导出进行中，拒绝配置注入");
			return false;
		}
		QStringList errs;
		//manual_cases：键在=整表替换（幂等注入——同项目跨轮 E2E 不残留前轮手动工况）；
		//键缺省=不动。空表显式替换=清空手动工况（合法清态）
		if (cfg.value(QStringLiteral("manual_cases")).isArray())
		{
			QStringList list;
			for (const QJsonValue& v : cfg.value(QStringLiteral("manual_cases")).toArray())
			{
				const QString name = v.toString().trimmed();
				if (!name.isEmpty() && !list.contains(name))
					list.append(name);
			}
			_config.manual_cases = list;
		}
		//【docx-report-5fixes #34】manual_materials/derived_excluded 注入键（E2E 挂点，
		//manual_cases 同款幂等注入：键在=整表替换，键缺省=不动，空表显式替换=清空）
		if (cfg.value(QStringLiteral("manual_materials")).isArray())
		{
			QStringList list;
			for (const QJsonValue& v : cfg.value(QStringLiteral("manual_materials")).toArray())
			{
				const QString name = v.toString().trimmed();
				if (!name.isEmpty() && !list.contains(name))
					list.append(name);
			}
			_config.manual_materials = list;
		}
		if (cfg.value(QStringLiteral("derived_excluded")).isArray())
		{
			QStringList list;
			for (const QJsonValue& v : cfg.value(QStringLiteral("derived_excluded")).toArray())
			{
				const QString name = v.toString().trimmed();
				if (!name.isEmpty() && !list.contains(name))
					list.append(name);
			}
			_config.derived_excluded = list;
		}
		const QJsonObject base = cfg.value(QStringLiteral("base")).toObject();
		const auto baseStr = [this, &base](const char* jsonKey, QString* target) {
			const QJsonValue v = base.value(QLatin1String(jsonKey));
			if (v.isString())
				*target = v.toString();
		};
		baseStr("software_name", &_config.softwareName);
		baseStr("element_type", &_config.elementType);
		baseStr("project_subject", &_config.projectSubject);
		baseStr("constraint_desc", &_config.constraintDesc);
		baseStr("load_case_desc", &_config.loadCaseDesc);
		baseStr("load_type", &_config.loadType);
		baseStr("calc_method", &_config.calcMethod);
		baseStr("prepost_software_name", &_config.prepostSoftwareName);
		baseStr("solver_software_name", &_config.solverSoftwareName);
		baseStr("missing_policy", &_config.missingPolicy);
		for (const QJsonValue& v : cfg.value(QStringLiteral("case_texts")).toArray())
		{
			const QJsonObject o = v.toObject();
			const QString cs = o.value(QStringLiteral("case")).toString().trimmed();
			const QString bind = o.value(QStringLiteral("bind")).toString().trimmed();
			const QString val = o.value(QStringLiteral("value")).toString();
			if (cs.isEmpty() || bind.isEmpty())
			{
				errs.append(QStringLiteral("case_texts 条目缺 case/bind: %1")
					.arg(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact))));
				continue;
			}
			_config.caseTexts.insert(cs + QStringLiteral("|") + bind, val);
		}
		for (const QJsonValue& v : cfg.value(QStringLiteral("case_tables")).toArray())
		{
			const QJsonObject o = v.toObject();
			const QString cs = o.value(QStringLiteral("case")).toString().trimmed();
			const QString slot = o.value(QStringLiteral("slot")).toString().trimmed();
			if (cs.isEmpty() || slot.isEmpty() || !o.value(QStringLiteral("rows")).isArray())
			{
				errs.append(QStringLiteral("case_tables 条目缺 case/slot/rows: %1")
					.arg(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact))));
				continue;
			}
			//矩阵形状与 GUI 写穿同源：{"rows":[[…]],"kinds":[…]} compact JSON 串
			//（引擎只读 rows；kinds 缺省=template，与 Tab2 模板行口径一致）
			QJsonObject matrix;
			matrix.insert(QStringLiteral("rows"), o.value(QStringLiteral("rows")).toArray());
			matrix.insert(QStringLiteral("kinds"), o.value(QStringLiteral("kinds")).toArray());
			_config.caseTables.insert(cs + QStringLiteral("|") + slot,
				QString::fromUtf8(QJsonDocument(matrix).toJson(QJsonDocument::Compact)));
		}
		for (const QJsonValue& v : cfg.value(QStringLiteral("case_results")).toArray())
		{
			const QJsonObject o = v.toObject();
			const QString cs = o.value(QStringLiteral("case")).toString().trimmed();
			if (cs.isEmpty())
			{
				errs.append(QStringLiteral("case_results 条目缺 case"));
				continue;
			}
			QJsonObject entry = _config.caseResults.value(cs);
			const char* keys[] = { "stress_peak", "displacement_max",
				"buckling_mode", "reserve_factor" };
			for (const char* k : keys)
			{
				const QJsonValue val = o.value(QLatin1String(k));
				if (!val.isNull() && !val.isUndefined())
					entry.insert(QLatin1String(k), val);
			}
			_config.caseResults.insert(cs, entry);
		}
		const auto injectImages = [this, &errs](const QJsonArray& arr, const bool captions) {
			for (const QJsonValue& v : arr)
			{
				const QJsonObject o = v.toObject();
				const QString key = o.value(QStringLiteral("key")).toString().trimmed();
				const QString val = captions
					? o.value(QStringLiteral("text")).toString()
					: o.value(QStringLiteral("path")).toString();
				if (key.isEmpty())
				{
					errs.append(QStringLiteral("image 条目缺 key"));
					continue;
				}
				if (!captions && !val.isEmpty() && !QFileInfo::exists(val))
				{
					errs.append(QStringLiteral("image_paths 键 %1 的文件不在位：%2").arg(key, val));
					continue;
				}
				if (captions)
					_config.imageCaptions.insert(key, val);
				else
					_config.imagePaths.insert(key, val);
			}
		};
		injectImages(cfg.value(QStringLiteral("image_paths")).toArray(), false);
		injectImages(cfg.value(QStringLiteral("image_captions")).toArray(), true);
		if (cfg.value(QStringLiteral("auto_capture")).isBool())
			_config.autoCapture = cfg.value(QStringLiteral("auto_capture")).toBool();
		if (cfg.value(QStringLiteral("watermark_off")).isBool())
			_config.watermarkOff = cfg.value(QStringLiteral("watermark_off")).toBool();

		echoConfigToUi();   //既有回显链：全部页签随注入值刷新（含工况区/截图槽表重建）
		if (!errs.isEmpty())
			err = errs.join(QStringLiteral("; "));
		return errs.isEmpty();
	}

	bool mStrengthReportDlg::automationStartOneClickExport(const QString& outputPath, QString& err)
	{
		if (_exporting)
		{
			err = QStringLiteral("导出进行中，拒绝重复发起");
			return false;
		}
		if (_loadState != Loaded)
		{
			err = QStringLiteral("规则模板未加载（LoadState=%1），无法导出").arg(_loadState);
			return false;
		}
		if (_probe->isRunning())
		{
			err = QStringLiteral("规则模板检查进行中，无法导出");
			return false;
		}
		if (outputPath.trimmed().isEmpty())
		{
			err = QStringLiteral("缺少输出路径 out");
			return false;
		}
		_automationExportSettled = false;
		_automationExportOk = false;
		_automationExportSummary.clear();
		_automationExportAfterAssembly = false;
		_outputPathEdit->setText(outputPath);
		if (_assemblyReady)
		{
			slot_oneClickExport();   //既有全链（S3 批量截图段+slot_export）
			//同步拒绝面（缺项策略=阻断/输出路径不可写等）：导出未进入且无终态=启动失败
			if (!_exporting && !_automationExportSettled)
			{
				err = QStringLiteral("一键导出未启动（详见软件消息面板/对话框消息区）");
				return false;
			}
			return true;
		}
		//装配未就绪：登记装配完成后自动续跑（runAutoAssemblyStep 收口钩子），
		//完成态仍由 automationExportSettled 承担
		_automationExportAfterAssembly = true;
		startAutoAssembly();
		return true;
	}

	mStrengthReportDlg::mStrengthReportDlg(QWidget* parent)
		: QDialog(parent)
	{
		setWindowTitle(QStringLiteral("强度计算报告导出"));
		setObjectName(QStringLiteral("strengthReportDlg"));
		//非模态独立对话框：不占新 dock 区、不改既有面板布局（02 §6）
		setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
		resize(760, 640);

		_probe = new mStrengthReportContainerProbe(this);
		_runner = new mStrengthReportEngineRunner(this);

		buildUi();

		connect(_probe, &mStrengthReportContainerProbe::finished,
			this, &mStrengthReportDlg::slot_onProbeFinished);
		connect(_runner, &mStrengthReportEngineRunner::stageProgress,
			this, &mStrengthReportDlg::slot_onStageProgress);
		connect(_runner, &mStrengthReportEngineRunner::finished,
			this, &mStrengthReportDlg::slot_onExportFinished);
		//T-23/D-13：视口创建/删除/激活切换→页签③抓取可用性与页签①采集区联动
		connect(mViewportModelManager::getInstance(), &mViewportModelManager::currentViewportChanged,
			this, &mStrengthReportDlg::slot_viewportChanged);
		connect(mViewportModelManager::getInstance(), &mViewportModelManager::sig_viewportRemoved,
			this, &mStrengthReportDlg::slot_viewportRemoved);

		//CB-02：单视口架构下"当前视口在位"可能永不发信号（mViewportModelManager 仅在
		//viewportID 变化时 emit currentViewportChanged）——对话框打开时直接查询视口
		//在位初始化按钮态，消除"已有视口首开[抓取]永久禁用"
		_viewportAvailable = (getCVM->getPostRenderWidget() != nullptr);
		//【前处理跨模型激活修复 2026-11-19】前处理视口存活跨模型查询——后处理上下文中
		//getCVM 派生 getter 恒空（当前模型=后处理模型），原判据使前处理槽[抓取]恒禁用
		_preViewportAvailable = VMManager->hasPreViewportGlobal();

		//项目配置回显（FR-45/D-12）：按当前项目标识载入各自配置；损坏→空配置+告警（H-15）
		QString projectId = mStrengthReportCollector::currentProjectId();
		if (projectId.isEmpty())
			projectId = QStringLiteral("default");
		_config.setProjectId(projectId);
		_probeProjectId = projectId;   //CB-01/R2-04：探测发起代币初始化（此后仅 probe 发起时更新）
		QString cfgErr;
		if (!_config.load(cfgErr) && !cfgErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(cfgErr), true);

		echoConfigToUi();

		applyLoadState(QStringLiteral("<span style='color:#C00000;'>未加载——请选择规则模板文档(.rtdoc)</span>"));
		refreshCollectedData();

		//02 §3.3 一键体验：打开对话框即自动加载上次规则模板包并回显
		if (!_config.containerPath.isEmpty())
			slot_revalidate();
	}

	void mStrengthReportDlg::echoConfigToUi()
	{
		_softwareNameEdit->setText(_config.softwareName);
		//【改版模板适配批 2026-11-19】新键回显（空值=placeholder 灰字展示默认/待录，
		//程序回填不触发 textEdited=E3-7 口径不变）
		_prepostSoftwareEdit->setText(_config.prepostSoftwareName);
		_solverSoftwareEdit->setText(_config.solverSoftwareName);
		_constraintDescEdit->setText(_config.constraintDesc);
		_loadCaseDescEdit->setText(_config.loadCaseDesc);
		_loadTypeEdit->setText(_config.loadType);
		_calcMethodEdit->setText(_config.calcMethod);
		_elementTypeEdit->setText(_config.elementType);
		_projectSubjectEdit->setText(_config.projectSubject);
		if (!_config.missingPolicy.isEmpty())
		{
			const int idx = _missingPolicyCombo->findData(_config.missingPolicy);
			if (idx >= 0)
				_missingPolicyCombo->setCurrentIndex(idx);
		}
		_outputPathEdit->setText(_config.outputPath);
		_containerPathEdit->setText(_config.containerPath);
		//二期批次 C：水印/试点开关回显（blockSignals 抑制 toggled——试点开启的一次性提示
		//只在用户手动开启时弹出，配置回显/项目切换不弹）
		_watermarkOffChk->blockSignals(true);
		_watermarkOffChk->setChecked(_config.watermarkOff);
		_watermarkOffChk->blockSignals(false);
		_semiAutoChk->blockSignals(true);
		_semiAutoChk->setChecked(_config.autoCapture);   //O3-2 开关合一：autoCapture=权威
		                                                 //（load 迁移旧 semiAutoGrab=true）
		_semiAutoChk->blockSignals(false);
		_mappingBtn->setEnabled(_config.autoCapture);
		//三期批次 C：Tab0 截图槽列表随配置回显刷新（映射列随项目配置切换）
		refreshCaptureRows();
		//【工况感知 03 §3.1-21】新键回显+当前工况初始化（rebuildCaseList 失效回落
		//清单首项=默认当前工况；页签①工况文本区/页签②工况表格区按当前工况重载）
		rebuildCaseScopeUi();
		//页签③槽图/题注随配置回显（CB-01：项目切换后旧项目截图不得显示为"已就绪"）
		rebuildImageTable();
	}

	void mStrengthReportDlg::switchProjectConfigIfNeeded()
	{
		//CB-01（D-12 违约修复）：对话框为单例且关闭=隐藏，存活整个会话；旧实现仅构造时
		//按当次项目标识载入一次，切换模型/分析文件后 A 项目的人工字段/截图路径静默串入
		//B 项目导出，且 B 期保存会把 B 数据写进 A 的 project_config.json（双向污染）。
		//此处检测项目标识变化：保存旧项目当前录入→载入新项目配置（无文件=空配置默认态）→
		//回显全部页签；加载态/槽位清单属"容器会话"，随项目切换重置（旧容器结果不跨项目显示）
		QString projectId = mStrengthReportCollector::currentProjectId();
		if (projectId.isEmpty() || projectId == _config.projectId())
			return;   //无激活视口=项目悬空：保留原配置待回切（不落 default，防误清）；未切换=无操作
	collectUiToConfig();
	QString saveErr;
	if (!_config.save(saveErr) && !saveErr.isEmpty())
		MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
			QStringLiteral("[强度报告]%1").arg(saveErr), true);
	//LG-06（UB-04）：首开对话框（无视口）期录入/容器选择落"default"暂存目录，打开结果
	//文件切到真实项目=载入空配置整体回退（容器路径清空、状态回未加载——用户前几分钟
	//操作"消失"）。小改闭合：目标项目无配置文件（首次使用）时迁移 containerPath/
	//outputPath 两个非数据性记忆——录入值仍不迁（防 A 值串 B，D-12 口径不变）；
	//迁移后下方"记忆容器路径→自动重校验"链照常接续
	const bool freshTarget = !QFileInfo(_config.configFilePath()).exists();
	const QString stagedContainer = _config.containerPath;
	const QString stagedOutput = _config.outputPath;
	_config.setProjectId(projectId);
		//R2-04：此处刻意不覆写 _probeProjectId——它是"探测发起代币"（发起时快照的项目
		//标识），切项目覆写会令 slot_onProbeFinished 的过期判据恒假（死码洞），A 项目
		//进行中的探测结果会写入 B 会话；保持发起值即可在 finished 时与当前项目比对
	QString loadErr;
	if (!_config.load(loadErr) && !loadErr.isEmpty())
		MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
			QStringLiteral("[强度报告]%1").arg(loadErr), true);
	//LG-06：首次使用目标项目回填暂存记忆（仅非数据性两项；显式空载=迁移条件成立）
	if (freshTarget)
	{
		if (_config.containerPath.isEmpty())
			_config.containerPath = stagedContainer;
		if (_config.outputPath.isEmpty())
			_config.outputPath = stagedOutput;
	}
		//容器会话重置：旧项目探测/校验结果一律不带入新项目——探测发起代币 _probeProjectId
		//保持发起时快照（R2-04：不随切换覆写），进行中的旧探测结果在 slot_onProbeFinished
		//按"代币≠当前项目"判过期丢弃并重探；本函数已先行重置加载态为未加载兜底
		_loadState = NotLoaded;
		_templateName.clear();
		_validationErrors.clear();
		_rulesDocument = QJsonDocument();
		_pendingConfirmKeys.clear();   //B-204：待确认槽键集随项目会话重置（不跨项目携带）
		//三期批次 A：Tab0 装配会话随项目重置（13 §3"CB-01 项目切换挂 Tab0 会话重置"——
		//装配缓存清空+预览复位+预填标记清除；自动值不入配置故无跨项目串值面）
		_autoAssembly = AssemblyResult();
		_assemblyReady = false;
		_autoPrefillSubject.clear();
		//三期批次 B：分步会话销毁+automation 提取清空+新预填标记清除（同会话重置纪律）
		delete _assemblySession;
		_assemblySession = nullptr;
		_automationNode = QJsonObject();
		_autoPrefillElementType.clear();
		_autoPrefillConstraint.clear();
		_autoPrefillLoadCase.clear();
		_autoPrefillLoadType.clear();
		_autoPrefillCalcMethod.clear();
		if (_autoPreview != nullptr)
			_autoPreview->resetSession();
		parseRulesDocument(_rulesDocument);
		refreshTextSlotPreview();
		echoConfigToUi();
		applyLoadState(QStringLiteral("<span style='color:#C00000;'>未加载——请选择规则模板文档(.rtdoc)</span>"));
		refreshCollectedData();
		//02 §3.3 一键体验：新项目记忆了容器路径→自动校验
		if (!_config.containerPath.isEmpty())
			slot_revalidate();
	}

	void mStrengthReportDlg::buildUi()
	{
		auto* mainLayout = new QVBoxLayout(this);
		mainLayout->setContentsMargins(10, 8, 10, 8);
		mainLayout->setSpacing(6);

		//——顶部规则模板加载态栏（02 §3.2）——
		auto* topRow = new QHBoxLayout();
		topRow->addWidget(new QLabel(QStringLiteral("规则模板:"), this));
		_containerPathEdit = new QLineEdit(this);
		_containerPathEdit->setPlaceholderText(QStringLiteral("规则模板文档路径(.rtdoc)"));
		topRow->addWidget(_containerPathEdit, 1);
		_browseContainerBtn = new QPushButton(QStringLiteral("浏览…"), this);
		topRow->addWidget(_browseContainerBtn);
		//二期批次 D（FR-251/08 §2.6/§3.4）：向导入口——任意加载态可用（导出中禁用），
		//从 docx 模板提炼生成 .rtdoc 并回填加载栏
		_importTemplateBtn = new QPushButton(QStringLiteral("导入模板…"), this);
		topRow->addWidget(_importTemplateBtn);
		_revalidateBtnTop = new QPushButton(QStringLiteral("重新检查"), this);
		//UI-01：顶栏按钮宽度按完整文本自适应（全局 QSS 钉宽 80px 复核——"导入模板…"等
		//长文案防截断）
		fitBtnMinWidth(_browseContainerBtn);
		fitBtnMinWidth(_importTemplateBtn);
		fitBtnMinWidth(_revalidateBtnTop);
		topRow->addWidget(_revalidateBtnTop);
		mainLayout->addLayout(topRow);

		_statusLabel = new QLabel(this);
		_statusLabel->setTextFormat(Qt::RichText);
		_statusLabel->setWordWrap(true);
		mainLayout->addWidget(_statusLabel);

		//——四页签——
		_tabs = new QTabWidget(this);
		_tabs->addTab(buildTabBasic(), QStringLiteral("基础信息与文本槽"));
		_tabs->addTab(buildTabCases(), QStringLiteral("工况与表格"));
		_tabs->addTab(buildTabImages(), QStringLiteral("截图槽管理"));
		_tabs->addTab(buildTabExport(), QStringLiteral("导出"));
		//三期批次 A（FR-341/12 §3.1）：Tab0 一键导出主视图前插为默认选中页——既有四页签
		//原样保留为高级覆盖区（仅索引+1，页签控件树/状态机/CB 系列修复面零迁移——
		//13 §2.1 方案 A"insertTab 前插"字面；预览只读消双真源）
		_tabs->insertTab(0, buildTabOneClick(), QStringLiteral("一键导出"));
		_tabs->setCurrentIndex(0);
		mainLayout->addWidget(_tabs, 1);

		//——底部进度/保存/重新校验/一键导出（按任务批次口径；导出中仅[取消]可用）——
		auto* progressRow = new QHBoxLayout();
		_stageLabel = new QLabel(this);
		progressRow->addWidget(_stageLabel, 1);
		_progressBar = new QProgressBar(this);
		_progressBar->setRange(0, 100);
		_progressBar->setValue(0);
		_progressBar->setFixedWidth(220);
		progressRow->addWidget(_progressBar);
		mainLayout->addLayout(progressRow);

		auto* bottomRow = new QHBoxLayout();
		_saveConfigBtn = new QPushButton(QStringLiteral("保存为项目配置"), this);
		bottomRow->addWidget(_saveConfigBtn);
		_revalidateBtnBottom = new QPushButton(QStringLiteral("重新检查"), this);
		bottomRow->addWidget(_revalidateBtnBottom);
		bottomRow->addStretch(1);
		_cancelExportBtn = new QPushButton(QStringLiteral("取消"), this);
		_cancelExportBtn->setEnabled(false);
		bottomRow->addWidget(_cancelExportBtn);
	_exportBtn = new QPushButton(QStringLiteral("一键导出"), this);
	_exportBtn->setEnabled(false);
	//LG-04：两个同名"一键导出"按钮语义分叉披露（B-6 回归锚=底部按钮直达 slot_export
	//跳过 S3 截图段，刻意设计保留）——tooltip 注明差异，消"视觉同权按钮不同产物"陷阱
	_exportBtn->setToolTip(QStringLiteral(
		"直接执行导出（不含自动截图批量段，图片槽保持现状）；\n"
		"含自动截图的完整链请用「一键导出」页签主按钮。"));
		//UI-01：底部按钮宽度按完整文本自适应（"保存为项目配置"7 字最长，全局 QSS 钉宽
		//80px 时会截断——复核同修）
		fitBtnMinWidth(_saveConfigBtn);
		fitBtnMinWidth(_revalidateBtnBottom);
		fitBtnMinWidth(_cancelExportBtn);
		fitBtnMinWidth(_exportBtn);
		bottomRow->addWidget(_exportBtn);
		mainLayout->addLayout(bottomRow);

		connect(_browseContainerBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_browseContainer);
		connect(_importTemplateBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_openImportWizard);
		connect(_revalidateBtnTop, &QPushButton::clicked, this, &mStrengthReportDlg::slot_revalidate);
		connect(_revalidateBtnBottom, &QPushButton::clicked, this, &mStrengthReportDlg::slot_revalidate);
		connect(_saveConfigBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_saveConfig);
		connect(_exportBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_export);
		connect(_cancelExportBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_cancelExport);
		//"查看全部"链接→条目级错误列表（FR-13 条目级定位回显）
		connect(_statusLabel, &QLabel::linkActivated, this, [this](const QString&) { slot_openErrorList(); });
		//三期批次 A：Tab0 主按钮/覆盖跳转（主按钮=装配前置→既有 slot_export 同链包装入口——
		//B-6 回归锚：对话框底部既有[一键导出]按钮与 slot_export 状态机保留不动）
		connect(_autoPreview, &mStrengthReportAutoPreview::oneClickRequested,
			this, &mStrengthReportDlg::slot_oneClickExport);
		connect(_autoPreview, &mStrengthReportAutoPreview::jumpRequested,
			this, &mStrengthReportDlg::slot_jumpToControl);
		//三期批次 C：Tab0 截图槽建议行动作（FR-333——采纳才落 slotMappings/清除回退手动/
		//编辑→页签③映射设置）+批量链控制器（abortBatch 经 abortAlignWait 漏斗接入四个
		//既有中止点——视口切换/移除/对话框关闭/Esc）
		connect(_autoPreview, &mStrengthReportAutoPreview::adoptSuggestion,
			this, &mStrengthReportDlg::slot_adoptCaptureSuggestion);
		connect(_autoPreview, &mStrengthReportAutoPreview::clearSlotMapping,
			this, &mStrengthReportDlg::slot_clearCaptureMapping);
		connect(_autoPreview, &mStrengthReportAutoPreview::editMappingsRequested,
			this, &mStrengthReportDlg::slot_editSlotFrameMap);
		_autoCapture = new mStrengthReportAutoCapture(this);
		//E3-7（清除录入→自动回填）：对象名被用户清空→重新装配回填自动值（textEdited 仅
		//用户编辑触发——预填 setText/配置回显不触发，无递归；改写为非空=录入语义不触发）。
		//LG-09：补 probe 运行闸（PA-07 同款——校验窗口内清空不得以空/旧 _rulesDocument
		//裸装配，probe 完成链 startAutoAssembly 统一触发）
		//LG-05：非空改写=录入语义→Tab0 预览对应行即时同步（值+来源"录入"）——消
		//"预览快照过时第三真源"（UB-05），预览与实际发射一致；不动双真源原则（轻量
		//单行更新，非整链重装配，预览仍只读）
		connect(_projectSubjectEdit, &QLineEdit::textEdited, this, [this](const QString& text)
			{
				if (!text.isEmpty())
					_autoPreview->updateManualEntryRow(
						QStringLiteral("manual_fields.project_subject"), text);
				if (text.isEmpty() && _assemblyReady && !_probe->isRunning())
					startAutoAssembly();
			});
		//三期批次 B：单元类型+默认句四键同款（E3-7 清除录入→自动回填/默认句重预填；
		//sentinel 摘除经 collectUiToConfig/applyAutoPrefill 守卫承担；LG-09/LG-05 同上）
		const QList<QPair<QLineEdit*, const char*>> autoRefillEdits
		{
			{ _elementTypeEdit,    "manual_fields.element_type" },
			{ _constraintDescEdit, "manual_fields.constraint_desc" },
			{ _loadCaseDescEdit,   "manual_fields.load_case_desc" },
			{ _loadTypeEdit,       "manual_fields.load_type" },
			{ _calcMethodEdit,     "manual_fields.calc_method" },
		};
		for (const auto& refillEdit : autoRefillEdits)
		{
			const QString itemKey = QLatin1String(refillEdit.second);
			connect(refillEdit.first, &QLineEdit::textEdited, this,
				[this, itemKey](const QString& text)
				{
					if (!text.isEmpty())
						_autoPreview->updateManualEntryRow(itemKey, text);
					if (text.isEmpty() && _assemblyReady && !_probe->isRunning())
						startAutoAssembly();
				});
		}
		//LG-05：软件名改写同步预览"软件名"行（model_stats.software_name——采集自动值
		//可覆盖通道，无 E3-7 重装配面，仅预览同步）。
		//R2L-04：清空≠缺项——发射走首期默认常量（Collector::defaultSoftwareName"迈曦CAE"
		//镜像锚），预览标"（默认）"来源，与 buildDataset 发射口径一致
		connect(_softwareNameEdit, &QLineEdit::textEdited, this, [this](const QString& text)
			{
				if (!text.isEmpty())
					_autoPreview->updateManualEntryRow(
						QStringLiteral("model_stats.software_name"), text);
				else
					_autoPreview->updateManualEntryRow(
						QStringLiteral("model_stats.software_name"),
						QStringLiteral("迈曦CAE"), QStringLiteral("（默认）"));
			});
	}

	QWidget* mStrengthReportDlg::buildTabBasic()
	{
		auto* page = new QWidget(this);
		auto* layout = new QVBoxLayout(page);
		layout->setContentsMargins(6, 6, 6, 6);

		//自动采集只读区（02 §3.2 页签①：软件名称可录入覆盖——D-24①；节点/单元数只读）
		auto* autoGroup = new QWidget(page);
		auto* autoForm = new QGridLayout(autoGroup);
		autoForm->setContentsMargins(0, 0, 0, 0);
		autoForm->addWidget(new QLabel(QStringLiteral("软件名称:"), autoGroup), 0, 0);
		_softwareNameEdit = new QLineEdit(autoGroup);
		_softwareNameEdit->setPlaceholderText(QStringLiteral("自动填充，可在此修改"));
		autoForm->addWidget(_softwareNameEdit, 0, 1);
		autoForm->addWidget(new QLabel(QStringLiteral("节点数:"), autoGroup), 1, 0);
		_nodeCountEdit = new QLineEdit(autoGroup);
		_nodeCountEdit->setReadOnly(true);
		autoForm->addWidget(_nodeCountEdit, 1, 1);
		autoForm->addWidget(new QLabel(QStringLiteral("单元数:"), autoGroup), 2, 0);
		_elementCountEdit = new QLineEdit(autoGroup);
		_elementCountEdit->setReadOnly(true);
		autoForm->addWidget(_elementCountEdit, 2, 1);
		autoForm->setColumnStretch(1, 1);
		layout->addWidget(autoGroup);

		_modelSwitchHint = new QLabel(
			QStringLiteral("<span style='color:#B8860B;'>模型已切换，请重新核对自动采集区</span>"), page);
		_modelSwitchHint->hide();
		layout->addWidget(_modelSwitchHint);

		//人工补录区（FR-45；单元类型 U-06 补录不得标缺；对象名 D-24②）
		//本轮改造：6 字段 QLineEdit→可编辑 QComboBox——候选=内置通用词表+模型数据
		//（取不到模型候选的字段仅通用词表），手输兜底保留（editable 天然支持"当前已存
		//值不在候选中也正常显示"，存量项目配置字符串零迁移）。上方 *_Edit 成员改持各
		//下拉内嵌 lineEdit()：collectUiToConfig/echoConfigToUi/校验/textEdited 信号链
		//全部按 QLineEdit 语义零改动（textEdited 仅用户编辑触发，程序回填不触发=E3-7 口径不变）
		auto* manualGroup = new QWidget(page);
		auto* manualForm = new QGridLayout(manualGroup);
		manualForm->setContentsMargins(0, 0, 0, 0);
		const QList<QString> manualLabels
		{
			QStringLiteral("约束形式描述:"),
			QStringLiteral("加载形式描述:"),
			QStringLiteral("载荷类型:"),
			QStringLiteral("计算方法:"),
			QStringLiteral("单元类型(必填):"),
			QStringLiteral("对象名(报告标题):")
		};
		QLineEdit** targets[] =
		{ &_constraintDescEdit, &_loadCaseDescEdit, &_loadTypeEdit,
		  &_calcMethodEdit, &_elementTypeEdit, &_projectSubjectEdit };
		//【工况级 manual 槽补丁 2026-11-18】行元数据登记（标签 widget+全局键，与
		//_manualCombos 同序平行）——updateManualEntryScopeUi 按 rules 槽位
		//case_scope 标注隐藏工况级行（约束形式/加载形式/载荷类型/计算方法四行
		//在新容器下沉为每工况通道，录入面=页签①工况文本区；单元类型/对象名
		//恒全局行不隐藏）
		static const char* manualBindLiterals[] =
		{ "manual_fields.constraint_desc", "manual_fields.load_case_desc",
		  "manual_fields.load_type", "manual_fields.calc_method",
		  "manual_fields.element_type", "manual_fields.project_subject" };
		_manualRowLabels.clear();
		_manualRowBinds.clear();
		for (int i = 0; i < manualLabels.size(); ++i)
		{
			QLabel* rowLabel = new QLabel(manualLabels.at(i), manualGroup);
			manualForm->addWidget(rowLabel, i, 0);
			auto* combo = new QComboBox(manualGroup);
			combo->setEditable(true);   //手输兜底保留（默认 insertPolicy 不限制，按需）
			*targets[i] = combo->lineEdit();
			_manualCombos.append(combo);
			manualForm->addWidget(combo, i, 1);
			_manualRowLabels.append(rowLabel);
			_manualRowBinds.append(QLatin1String(manualBindLiterals[i]));
		}
		//候选首次注入（通用词表置底；模型候选留待 refreshManualCandidates 数据触点重填——
		//构造末尾 refreshCollectedData 即首调）
		refreshManualCandidates();
		manualForm->setColumnStretch(1, 1);
		layout->addWidget(manualGroup);

		//【改版模板适配批 2026-11-19】新键契约两槽（基础文本区直排行，非词表
		//下拉——无候选语义词表）：prepost 灰字 placeholder=MxSim（自动默认，
		//可改，改后为用户值，未改=Collector 兜底发射内置常量）；solver 空+
		//placeholder"客户自行输入"（未填=keep_blank 导出留空，槽级缺项策略随
		//伴生建议表声明，导出链引擎消费）
		auto* newKeyGroup = new QWidget(page);
		auto* newKeyForm = new QGridLayout(newKeyGroup);
		newKeyForm->setContentsMargins(0, 0, 0, 0);
		newKeyForm->addWidget(new QLabel(QStringLiteral("前处理软件名称:"), newKeyGroup), 0, 0);
		_prepostSoftwareEdit = new QLineEdit(newKeyGroup);
		_prepostSoftwareEdit->setPlaceholderText(QStringLiteral("MxSim（自动默认，可修改）"));
		newKeyForm->addWidget(_prepostSoftwareEdit, 0, 1);
		//【docx-report-5fixes FR-B2】行旁短标"（未生效）"（仅置灰态显示——非空置灰行
		//placeholder 不可见时无悬停也能看出原因；隐藏时不占布局宽）
		_prepostGrayTag = new QLabel(QStringLiteral("（未生效）"), newKeyGroup);
		_prepostGrayTag->setStyleSheet(QStringLiteral("color:#909090;"));
		_prepostGrayTag->hide();
		newKeyForm->addWidget(_prepostGrayTag, 0, 2);
		newKeyForm->addWidget(new QLabel(QStringLiteral("求解器软件名称:"), newKeyGroup), 1, 0);
		_solverSoftwareEdit = new QLineEdit(newKeyGroup);
		_solverSoftwareEdit->setPlaceholderText(QStringLiteral("客户自行输入"));
		newKeyForm->addWidget(_solverSoftwareEdit, 1, 1);
		_solverGrayTag = new QLabel(QStringLiteral("（未生效）"), newKeyGroup);
		_solverGrayTag->setStyleSheet(QStringLiteral("color:#909090;"));
		_solverGrayTag->hide();
		newKeyForm->addWidget(_solverGrayTag, 1, 2);
		newKeyForm->setColumnStretch(1, 1);
		layout->addWidget(newKeyGroup);

		//文本槽绑定值预览（槽位清单来自规则层声明，T-08）
		//T1：预览由纯文本改表格——说明列=字典人话+当前值（绑定键移行级 tooltip）；
		//QTableWidget 自身可滚，两列均 Stretch 兜底窄窗（最小改动面，勿大改布局）
		//【工况感知/FR-02】本表降为"基础文本区"（全局一次填写：非 case.* 绑定槽），
		//工况文本区（下方，按工况切换编辑）与其同构两列
		layout->addWidget(new QLabel(QStringLiteral("基础文本槽（全局一次填写，槽位由规则模板声明驱动）:"), page));
		_textSlotPreview = new QTableWidget(0, 2, page);
		_textSlotPreview->setHorizontalHeaderLabels(QStringList
		{ QStringLiteral("槽位（锚点文字）"), QStringLiteral("绑定内容（说明与当前值）") });
		_textSlotPreview->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		_textSlotPreview->verticalHeader()->setVisible(false);
		_textSlotPreview->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_textSlotPreview->setSelectionBehavior(QAbstractItemView::SelectRows);
		//【补丁 2026-11-19】关闭 wordWrap：单元格="说明＝当前值"单行语义，item 默认
		//wordWrap 开启会让 fitTextTableHeight 的 resizeRowsToContents 按 Stretch 列宽
		//误判折行→行高≈70px（两行）；工况文本表未走该函数故正常。关闭后单行紧凑
		//（≈28~30px），长文本由列内省略号兜底，与工况文本表行高一致
		_textSlotPreview->setWordWrap(false);
		layout->addWidget(_textSlotPreview, 1);

		//——【工况感知/FR-02/05】工况文本区：bind 以 case. 开头的文本槽按当前工况
		//切换编辑（第二列可编辑 DoubleClicked/EditKeyPressed；写穿 caseTexts，键=
		//"工况名|bind"）；行集=case.* 槽 ∪ 四契约键兜底行（无模板槽者标注
		//"（无模板槽位，仅供数据集）"——caseResults 兜底通道 NFR1 不丢）——
		layout->addWidget(new QLabel(QStringLiteral("工况文本槽（按当前工况切换录入；未填写：导出时此处显示“-”并在汇总中提醒，不影响导出）:"), page));
		auto* caseTextHead = new QHBoxLayout();
		caseTextHead->addWidget(new QLabel(QStringLiteral("当前工况:"), page));
		_caseComboText = new QComboBox(page);
		_caseComboText->setToolTip(QStringLiteral("工况作用域：切换后本区与页签②表格区、页签③截图槽一并镜像同一当前工况"));
		connect(_caseComboText, QOverload<const QString&>::of(&QComboBox::activated),
			this, &mStrengthReportDlg::slot_caseComboActivated);
		caseTextHead->addWidget(_caseComboText, 1);
		layout->addLayout(caseTextHead);
		_caseTextTable = new QTableWidget(0, 2, page);
		_caseTextTable->setHorizontalHeaderLabels(QStringList
		{ QStringLiteral("槽位（锚点文字）"), QStringLiteral("录入值（当前工况）") });
		_caseTextTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		_caseTextTable->verticalHeader()->setVisible(false);
		_caseTextTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
		connect(_caseTextTable, &QTableWidget::itemChanged, this,
			[this](QTableWidgetItem* item) { slot_caseTextItemChanged(item); });
		layout->addWidget(_caseTextTable, 1);
		return page;
	}

	QWidget* mStrengthReportDlg::buildTabCases()
	{
		auto* page = new QWidget(this);
		auto* layout = new QVBoxLayout(page);
		layout->setContentsMargins(6, 6, 6, 6);

		//【工况感知/FR-01】前置工况清单区：自动工况（结果文件，只读）+手动工况
		//（可添加/改名/删除，manual_cases 持久化；导出章序=自动段+手动段）
		//【docx-report-5fixes FR-E1/E4】增派生段（软件内生成，不可删改）与第 4 列
		//"不导出"勾选（仅派生行有勾选框，勾选写 derived_excluded）
		layout->addWidget(new QLabel(QStringLiteral("工况清单（自动=结果文件；派生=软件内生成，不可删改，可勾选\u201c不导出\u201d排除其导出章；"
			"手动=可添加/改名/删除，删除后录入数据暂存配置、同名重建即恢复）:"), page));
		_caseListTable = new QTableWidget(0, 4, page);
		_caseListTable->setHorizontalHeaderLabels(QStringList
		{ QStringLiteral("工况名"), QStringLiteral("来源"), QStringLiteral("操作"), QStringLiteral("不导出") });
		_caseListTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		_caseListTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
		_caseListTable->verticalHeader()->setVisible(false);
		_caseListTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_caseListTable->setSelectionBehavior(QAbstractItemView::SelectRows);
		_caseListTable->setMaximumHeight(140);
		layout->addWidget(_caseListTable);
		//【R1-F5/FR-01①】[＋添加工况]入口接线（slot_addManualCase 此前零 connect=死代码，
		//FR-01 主流程不可达）：默认按 Q3 编号命名、可在对话框改名
		auto* caseListBtnRow = new QHBoxLayout();
		auto* addCaseBtn = new QPushButton(QStringLiteral("＋添加工况"), page);
		addCaseBtn->setToolTip(QStringLiteral(
			"添加手动工况（无结果数据的虚拟工况，参与导出章序；默认按清单序号命名，可改名）"));
		caseListBtnRow->addWidget(addCaseBtn);
		caseListBtnRow->addStretch(1);
		layout->addLayout(caseListBtnRow);
		connect(addCaseBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_addManualCase);
		//【R1-F7/02 §3.2】清单选中行即切换当前工况（与三下拉等效，走同一
		//switchCurrentCase 入口——含导出互斥闸）
		connect(_caseListTable, &QTableWidget::cellClicked, this,
			[this](int row, int col)
			{
				Q_UNUSED(col);
				if (row < 0 || row >= _caseList.size())
					return;
				switchCurrentCase(_caseList.at(row).name);
			});

		//——【工况感知/FR-08/09/10】工况表格区：规则层 case_scope 表格槽单视图按槽
		//切换（标题表头只读、其余可改、表尾可添加行——kinds="added" 续末行样式 Q4=A）；
		//矩阵列=物理格序（O3 映射规则两侧同源）——
		auto* caseTableHead = new QHBoxLayout();
		caseTableHead->addWidget(new QLabel(QStringLiteral("当前工况:"), page));
		_caseComboTable = new QComboBox(page);
		connect(_caseComboTable, QOverload<const QString&>::of(&QComboBox::activated),
			this, &mStrengthReportDlg::slot_caseComboActivated);
		caseTableHead->addWidget(_caseComboTable, 1);
		caseTableHead->addWidget(new QLabel(QStringLiteral("表格槽:"), page));
		_caseTableSlotCombo = new QComboBox(page);
		_caseTableSlotCombo->setToolTip(QStringLiteral(
			"规则模板声明的工况表格槽（case_scope）；切换后表格区按（当前工况,槽）重载"));
		connect(_caseTableSlotCombo, QOverload<const QString&>::of(&QComboBox::activated),
			this, [this](const QString& text)
			{
				//【D-F7 修复（tdr-export-audit 低危·防御深度对齐）】_exporting 直闸——
				//此前唯一防线=页签整体禁用（setExporting 自认存在"页签复使能而导出未完"
				//中间态，三下拉因此做了双保险；本控件对齐同款直闸）
				if (_exporting)
					return;
				_caseTableSlotKey = text;
				rebuildCaseTableArea();
			});
		caseTableHead->addWidget(_caseTableSlotCombo, 1);
		layout->addLayout(caseTableHead);
		layout->addWidget(new QLabel(QStringLiteral("工况表格（按模板原样呈现；表头/标题只读，"
			"灰字=模板预填占位导出自动取值，其余可改，可添加行）:"), page));
		_caseTableView = new QTableWidget(0, 1, page);
		//【表头真合并渲染补丁 2026-11-19·用户实测】换用跨列区段整体绘制的横向表头
		//（表7"端面载荷"col_span=2 真合并观感——消除被跨格独立空表头段+分隔线的
		//幻影列；无 col_span/grid_span 表=默认绘制零变化）；该表不排序，禁排序防
		//与合并区段表头交互冲突
		_caseTableHeaderView = new MergedHeaderView(page);
		_caseTableView->setHorizontalHeader(_caseTableHeaderView);
		_caseTableView->setSortingEnabled(false);
		_caseTableView->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		_caseTableView->verticalHeader()->setVisible(false);
		_caseTableView->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
			| QAbstractItemView::AnyKeyPressed);
		connect(_caseTableView, &QTableWidget::itemChanged, this,
			[this](QTableWidgetItem* item) { slot_caseTableItemChanged(item); });
		layout->addWidget(_caseTableView, 2);
		auto* caseTableBtnRow = new QHBoxLayout();
		_addTableRowBtn = new QPushButton(QStringLiteral("＋添加行"), page);
		_addTableRowBtn->setToolTip(QStringLiteral("在表尾添加一行（续模板末行样式导出，Q4=A；"
			"表8 行=行标签\u201c最大应力\u201d+材料默认清单第一项+应力峰值/剩余系数自动值灰字联动）；"
			"数据行上限 50"));
		_delTableRowBtn = new QPushButton(QStringLiteral("删除所选行"), page);
		_delTableRowBtn->setToolTip(QStringLiteral("删除当前选中行（模板行与自加行均可删；"
			"删行=界面真源，导出随行收缩）"));
		caseTableBtnRow->addWidget(_addTableRowBtn);
		caseTableBtnRow->addWidget(_delTableRowBtn);
		caseTableBtnRow->addStretch(1);
		layout->addLayout(caseTableBtnRow);
		connect(_addTableRowBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_addTableRow);
		connect(_delTableRowBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_delTableRow);

		//固定录入提示（08 §2.3 C7/D-4：录入值=用户显式负责的数据；工况结果表四件套中
		//校验文案/消息行保留迁移——工况感知 03 §3.1-11，录入面=上方工况表格区+页签①工况文本区）
		_entryNoticeLabel = new QLabel(
			QStringLiteral("<span style='color:#B8860B;'>⚠ 录入值将直接写入报告，请核对数值与单位；"
				"空置键留空：导出时显示“-”并在汇总中提醒（应力峰值/位移最大值=非负数值，失稳模态阶次=正整数，"
				"剩余系数=正数）</span>"), page);
		_entryNoticeLabel->setWordWrap(true);
		layout->addWidget(_entryNoticeLabel);
		//条件消息行（校验错误红字/历史录入失配黄字/E2.2 清洗提示——updateEntryMsgLabel 统一刷新）
		_entryMsgLabel = new QLabel(page);
		_entryMsgLabel->setWordWrap(true);
		_entryMsgLabel->hide();
		layout->addWidget(_entryMsgLabel);

		//材料表（08 §3.1/FR-201）：行=材料名自动采集（只读；来源入 tooltip 不占列
		//——表8 编辑器列结构重建 2026-11-19），列=最大应力/剩余系数录入，与表8 行组
		//一一对应；"default"占位行黄字标注（C-4①）
		//【口径修正 2026-11-19】本表=全局表（不随工况变化）：材料名来自结果文件
		//materials.* 全局键（表8 行组=materials.* 全局共享键，B3 排除在 case_scope 外），
		//剩余系数自动值=材料库极限÷全工况最大应力峰值（全工况口径，D2-2 材料级 min）——
		//材料性能按材料而非按工况存在，"固定"即正确语义，界面措辞与之对齐
		//【表8 工况化 2026-11-19·用户确认】更名"应力及剩余系数表（按工况）"：本表
		//=全局材料极限/材料列数据源（表8 逐工况编辑器的剩余系数自动计算分子）；表8
		//逐工况编辑面=工况表格区（_caseTableSlotCombo 选"应力及强度剩余系数"槽）
		//【表8 编辑器列结构重建 2026-11-19·用户实测修正】"来源"列删除（列结构与
		//模板表8 四列语义对齐的先决——来源/三态信息不占列，改走单元格样式与
		//tooltip：default 占位行黄底+tooltip、材料行集来源入表级 tooltip）
		//【全局数据源表正名补丁 2026-11-19·用户实测】旧题"应力及剩余系数表（按
		//工况）——全局数据源"自相矛盾（按工况+全局），用户误当表8 编辑器。正名
		//"材料强度极限录入（全局数据源）"＋副注口径：剩余系数=强度极限÷该工况
		//应力峰值；逐工况的应力及剩余系数表编辑面=上方"表格槽"下拉选
		//"应力及强度剩余系数"槽（表8）。列头同步斟酌："最大应力(录入)"→
		//"强度极限(录入)"（=材料性能强度极限，表8 剩余系数自动计算的分子，UI-05
		//用词基线）/"剩余系数(录入)"→"参考剩余系数(自动)"（自动计算可覆盖，
		//录入>自动语义不变走 tooltip）
		layout->addWidget(new QLabel(QStringLiteral("材料强度极限录入（全局数据源）"
			"——剩余系数=强度极限÷该工况应力峰值；支持手动添加材料（与自动材料同链参与"
			"表8 与结论判定）；逐工况的应力及剩余系数表请在上方"
			"\u201c表格槽\u201d下拉选择\u201c应力及强度剩余系数\u201d槽:"), page));
		//【docx-report-5fixes FR-A1】材料表按钮行（"和其他表一样"=表 7/8 加删行同款
		//交互；tooltip 分别写明对象防误触——与工况表格区同名[删除所选行]各自独立）
		auto* materialBtnRow = new QHBoxLayout();
		_addMaterialBtn = new QPushButton(QStringLiteral("＋添加材料"), page);
		_addMaterialBtn->setToolTip(QStringLiteral(
			"添加手动材料行（默认名\u201c新材料\u201d冲突自动递增，名称可改名；"
			"手动材料与自动材料同链参与表 8 行组与结论判定；数据行上限 50）"));
		_delMaterialRowBtn = new QPushButton(QStringLiteral("删除所选行"), page);
		_delMaterialRowBtn->setToolTip(QStringLiteral(
			"删除材料表中当前选中的手动材料行（自动采集行不可删除；删除后其录入值暂存，"
			"同名再添加即恢复）。注意：仅作用于材料表，不影响上方工况表格"));
		materialBtnRow->addWidget(_addMaterialBtn);
		materialBtnRow->addWidget(_delMaterialRowBtn);
		materialBtnRow->addStretch(1);
		layout->addLayout(materialBtnRow);
		connect(_addMaterialBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_addMaterial);
		connect(_delMaterialRowBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_deleteMaterialRow);
		_materialTable = new QTableWidget(0, 3, page);
		//【docx-report-5fixes FR-A1】列头"材料名(自动)"→"材料名"（手动行加入后列头
		//不再承诺"自动"；自动/手动身份入行级 tooltip 与底色区分，沿用"来源信息不占列
		//入 tooltip"先例）
		_materialTable->setHorizontalHeaderLabels(QStringList
		{ QStringLiteral("材料名"),
		  QStringLiteral("强度极限(录入)"), QStringLiteral("参考剩余系数(自动)") });
		_materialTable->setToolTip(QStringLiteral("全局数据源表：材料行集与数值不随当前工况切换变化"
			"（材料性能按材料定义，与工况无关；剩余系数自动值=材料库极限÷全工况最大应力峰值，全工况口径）。"
			"材料行集来源（结果文件 materials.* 键/模型数据兜底）见材料名单元格 tooltip；"
			"default 占位行黄底标注。"
			"表8 的逐工况编辑=工况表格区下拉选\u201c应力及强度剩余系数\u201d槽：应力峰值列=该工况自动采集值"
			"（可覆盖）、剩余系数列=该行材料极限÷该工况应力峰值（录入>自动）；本表提供材料极限数据源，逐工况不重复录入"));
		_materialTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		_materialTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
			| QAbstractItemView::AnyKeyPressed);
		layout->addWidget(_materialTable, 2);

		//verdict 推导行（08 §3.1/D2-2 材料级 min 口径）：实时随材料表 reserve_factor 录入刷新
		_verdictLabel = new QLabel(page);
		_verdictLabel->setWordWrap(true);
		layout->addWidget(_verdictLabel);

		//录入回写配置（E2.2：逐字段校验——非法红边+文案不落配置；重建期间由
		//_buildingCaseTables 抑制，与页签③ CB-05 同模式。工况结果表 itemChanged
		//接线随录入面移除一并撤销——工况感知 03 §3.1-11/18）
		connect(_materialTable, &QTableWidget::itemChanged, this,
			[this](QTableWidgetItem* item) { onMaterialValueItemChanged(item); });
		return page;
	}

	QWidget* mStrengthReportDlg::buildTabImages()
	{
		auto* page = new QWidget(this);
		auto* layout = new QVBoxLayout(page);
		layout->setContentsMargins(6, 6, 6, 6);
		//——三期批次 C：自动截图总开关行（12 §2.5/O3-2 开关合一：原"半自动抓取（试点）"
		//文案升级"自动截图"——行为语义变化点登记；开关语义合一到 config.autoCapture，
		//D-06 默认开=一键导出先按对应设置批量截图；关闭=不含截图批量且页签③[抓取]
		//=一期手动链（R1-F9/B-02 注释回收））——
		auto* pilotRow = new QHBoxLayout();
		pilotRow->addWidget(new QLabel(QStringLiteral("当前工况:"), page));
		_caseComboImage = new QComboBox(page);
		_caseComboImage->setToolTip(QStringLiteral(
			"页签③行回显/抓取/导入按（当前工况,槽）落位（工况感知专项 FR-14/15）；\n"
			"手动/派生工况[抓取]=抓当前视口现状态（先在云图界面摆好画面再回来抓取）；也可[导入]外部图。"));
		connect(_caseComboImage, QOverload<const QString&>::of(&QComboBox::activated),
			this, &mStrengthReportDlg::slot_caseComboActivated);
		pilotRow->addWidget(_caseComboImage, 1);
		_semiAutoChk = new QCheckBox(QStringLiteral("自动截图"), page);
		_semiAutoChk->setToolTip(QStringLiteral(
			"开启后一键导出将按「对应设置」逐槽自动截图（对应项：工况/帧/变量/分量），"
				"单槽失败时该槽留空，不阻塞导出，汇总中会提醒；批量完成后请逐槽核对缩略图。\n"
				"页签③[抓取]同步升级为\"对齐抓取\"（按对应设置的帧号切帧后抓取；仅自动工况，"
					"手动/派生工况恒抓当前视口现状态）。\n"
				"默认开启（仅项目配置显式存 false 时为关）——"
				"关闭=一键导出不含截图批量，[抓取]为手动抓取。"));
		pilotRow->addWidget(_semiAutoChk);
		_mappingBtn = new QPushButton(QStringLiteral("对应设置…"), page);
		_mappingBtn->setToolTip(QStringLiteral(
			"槽位对应表（槽→工况/帧/变量/分量；留空项=仅按帧应用；"
				"SolidColor=网格图伪变量槽）。旧版仅帧号配置自动兼容读取。"));
		_mappingBtn->setEnabled(false);   //试点关闭=按钮禁用（08 §3.2 开关关闭回归锚点）
		fitBtnMinWidth(_mappingBtn);   //D-03/P-06：L5 零余量 80/80（qss 钉宽 80 恰等文案 5 全角），
		                               //与孪生钮 _captureEditBtn（AutoPreview fit=165）口径拉齐
		pilotRow->addWidget(_mappingBtn);
		pilotRow->addStretch(1);
		layout->addLayout(pilotRow);
		//槽位清单由规则层图片槽声明驱动、UI 不写死槽数（T-08/D-10）
		//CB-05：补题注录入列（A-10 题注录入面）——槽存在 image.<key>.caption 绑定时该列可编辑，
		//编辑即写入配置并随项目配置持久化；无 caption 绑定的槽该列只读"-"
		//补丁4（方案 a）：撤"定位方式/绑定键"两列（规则层技术标识对终端用户低价值），
		//信息移行级 tooltip（rebuildImageTable 行构建处拼装）；
		//【前处理视口截图支持 2026-11-19】增第 5 列"来源"（每槽窄列可编辑下拉：
		//后处理[缺省]/前处理——运行时项目配置维度，模板不感知；前处理槽不参与
		//工况/帧对齐）→5 列=槽位/截图/操作/题注/来源
		_imageTable = new QTableWidget(0, 5, page);
		_imageTable->setHorizontalHeaderLabels(QStringList
		{ QStringLiteral("槽位"), QStringLiteral("截图"), QStringLiteral("操作"), QStringLiteral("题注"),
		  QStringLiteral("来源") });
		_imageTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
		//补丁4：撤列后截图列(Stretch)自然获得宽裕空间（≥200px@默认窗宽），不再钉宽；
		//保留列沿用原压缩值（WO-4/P-05 压缩口径不变）
		_imageTable->setColumnWidth(0, 96);    //槽位
		_imageTable->setColumnWidth(2, 190);   //操作（行内三钮，不动）
		_imageTable->setColumnWidth(3, 96);    //题注
		//【补丁 2026-11-20：用户验收实测缺陷①】来源列原钉 64px——图号通栏行末列
		//[编辑子图…]按钮（fitBtnMinWidth 实量≈92px）被截成"编辑子…"溢出。列宽按
		//按钮文案实量取宽（与两态下拉"后处理/前处理"同列兼容，取 max 保底 64）
		_imageTable->setColumnWidth(4, qMax(64,
			_imageTable->fontMetrics().horizontalAdvance(QStringLiteral("编辑子图…")) + 28));
		_imageTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
			| QAbstractItemView::AnyKeyPressed);
		_imageTable->setIconSize(QSize(56, 56));
		layout->addWidget(_imageTable, 1);
		//CB-05：题注录入回写配置（仅第 3 列；表重建期间由 _buildingImageTable 抑制；
		//【工况感知】行→槽解析经 _imageRowSlotIdx——图号分组通栏行=-1 跳过）
		connect(_imageTable, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item)
			{
				if (item == nullptr || _buildingImageTable || _exporting
					|| item->column() != 3)   //【D-F7 修复】_exporting 直闸（防御深度对齐）
					return;
				const int row = item->row();
				const int slotIdx = _imageRowSlotIdx.value(row, -1);
				if (slotIdx < 0 || slotIdx >= _imageSlots.size())
					return;
				//PB-05 同口径：题注纯空白串归空（发射经 CB-05 空值→null 走缺项策略，
				//防空白串作为绑定值清空模板既有题注文字）；
				//【Q1 动态子图】子图行（subNo>=0）题注落子图键"<key>#<序>"（导出
				//经 buildDataset subs[i].caption 发射）；基行=槽键（旧链不变）
				//【图片槽工况化 2026-11-20】子图题注写=当前工况尾段键（scopedSubKey
				//——描述落当前工况集合，与路径键同形镜像；读侧回退剥尾段旧键）
				QString capKey = _imageSlots.at(slotIdx).key;
				const int subNo = _imageRowSubNo.value(row, -1);
				if (subNo >= 0)
					capKey = scopedSubKey(_imageSlots.at(slotIdx).key,
						capKey + QStringLiteral("#") + dynSubLetter(subNo));
				_config.imageCaptions.insert(capKey, item->text().trimmed());
			});
		//【子图管理对话框 2026-11-19】双击图号分组通栏行=打开该组子图管理（与通栏行
		//[编辑子图…]按钮同链 slot_editDynSubs；路由身份=构建期 _imageRowBannerFirstSlot）
		connect(_imageTable, &QTableWidget::cellDoubleClicked, this,
			[this](int row, int col)
			{
				Q_UNUSED(col);
				if (_exporting || row < 0 || row >= _imageRowBannerFirstSlot.size())
					return;
				const int firstSlot = _imageRowBannerFirstSlot.at(row);
				if (firstSlot >= 0 && firstSlot < _imageSlots.size())
					slot_editDynSubs(firstSlot);
			});
		_imageHint = new QLabel(
			QStringLiteral("提示：抓取=当前视口屏拷（默认带产品 logo 水印，与显示一致）；"
				"页签④勾选\"无水印截图\"后新抓取截图在截图瞬间隐藏水印、抓取完成即恢复（瞬间视口水印短暂消失）；"
				"逐槽水印档随槽记录（缩略图 tooltip 可查）；变量/工况对齐可在[对应设置…]内逐槽声明，帧号切换后的画面刷新由自动截图自动完成；"
				"截图按图号命名落报告目录 <项目标识>/（按项目/工况隔离，需重新消化模板获得图号）；"
				"无激活视口时[抓取]禁用、[导入]可用；允许缺项的槽（如失稳图）可留空（导出时显示“-”并提醒）或[导入]外部图片。"), page);
		_imageHint->setWordWrap(true);
		layout->addWidget(_imageHint);
		//【工况感知/FR-13③】无 figure_no 旧容器黄字提示条（图号命名降级现命名，
		//提示重新消化模板；仅提示不阻断）
		_imageFigureHint = new QLabel(
			QStringLiteral("<span style='color:#B8860B;'>当前规则模板未声明图号（figure_no）——"
				"截图沿用旧命名（槽键目录/pic_N），如需按\"图N\"命名请重新消化模板</span>"), page);
		_imageFigureHint->setWordWrap(true);
		_imageFigureHint->hide();
		layout->addWidget(_imageFigureHint);
		//试点开关/映射入口（批次 C）：toggled 在配置回显期被 blockSignals 抑制
		connect(_semiAutoChk, &QCheckBox::toggled, this, &mStrengthReportDlg::slot_semiAutoToggled);
		connect(_mappingBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_editSlotFrameMap);
		return page;
	}

	QWidget* mStrengthReportDlg::buildTabExport()
	{
		auto* page = new QWidget(this);
		auto* layout = new QVBoxLayout(page);
		layout->setContentsMargins(6, 6, 6, 6);

		auto* outRow = new QHBoxLayout();
		outRow->addWidget(new QLabel(QStringLiteral("输出路径:"), page));
		_outputPathEdit = new QLineEdit(page);
		_outputPathEdit->setPlaceholderText(QStringLiteral("留空=导出时选择（记忆上次输出路径）"));
		outRow->addWidget(_outputPathEdit, 1);
		_browseOutputBtn = new QPushButton(QStringLiteral("浏览…"), page);
		outRow->addWidget(_browseOutputBtn);
		layout->addLayout(outRow);
		connect(_browseOutputBtn, &QPushButton::clicked, this, [this]()
			{
				//输出路径选择（docx 过滤；渲染器先例：后缀补齐由导出前置统一兜底）
				const QString dir = QCoreApplication::applicationDirPath()
					+ QStringLiteral("/Report/强度报告导出");
				QString file = QFileDialog::getSaveFileName(this,
					QStringLiteral("选择输出路径"), dir,
					QStringLiteral("Word 文档 (*.docx)"));
				if (!file.isEmpty())
					_outputPathEdit->setText(file);
			});

		auto* policyRow = new QHBoxLayout();
		policyRow->addWidget(new QLabel(QStringLiteral("缺项策略:"), page));
		_missingPolicyCombo = new QComboBox(page);
		//E1 三选一（02 §3.2 页签④；默认留"-"并告警）。二期 FR-211/Q2-7=A：三选一升级为
		//真覆盖——值随数据集顶层 missing_policy_override 发射（【BUG-304 语义定版
		//2026-11-20】引擎统一解析序=槽级 missing_policy 显式声明＞覆盖键＞L5 全局默认
		//——本设置仅对未声明槽级策略的槽生效；htsy 全槽无声明=行为零变化，改版容器
		//求解器软件名槽级 keep_blank 不再被默认档覆盖写"-"）；阻断导出=预检拒绝在
		//GUI 侧、发射 block_export 为导出中新缺项的引擎兜底（08 §2.2 映射表）
		_missingPolicyCombo->addItem(QStringLiteral("留\"-\"并告警"), QStringLiteral("dash_and_warn"));
		_missingPolicyCombo->addItem(QStringLiteral("保留模板高亮原文"), QStringLiteral("keep_highlight"));
		_missingPolicyCombo->addItem(QStringLiteral("阻断导出"), QStringLiteral("block_export"));
		_missingPolicyCombo->setToolTip(QStringLiteral(
			"取不到数据时的填充方式：显示“-”并提醒（不影响导出）。模板已声明槽级缺项策略的槽以槽级声明为准（如求解器软件名称 keep_blank=留空不写\"-\"），本设置仅对其余槽生效（导出告警注明）：\n"
			"留\"-\"并告警=缺值槽标\"-\"并汇总告警；\n"
			"保留模板高亮原文=缺值槽保留模板原文（含高亮）并告警；\n"
			"阻断导出=预检存在缺项时拒绝启动导出，导出中新出现缺项时引擎拒绝产出"));
		policyRow->addWidget(_missingPolicyCombo);
		_precheckBtn = new QPushButton(QStringLiteral("缺项预检"), page);
		policyRow->addWidget(_precheckBtn);
		_precheckLabel = new QLabel(page);
		policyRow->addWidget(_precheckLabel, 1);
		layout->addLayout(policyRow);
		connect(_precheckBtn, &QPushButton::clicked, this, &mStrengthReportDlg::slot_missingPrecheck);

		//——二期批次 C：截图水印全局开关（FR-231/Q2-4=A，08 §2.4/§3.3）——
		//默认带水印（与一期行为逐字节一致）；勾选=新功能抓取链去水印（屏拷通道+logo 翻转，
		//09 §0.2）；[导入]外部图与已抓截图不受影响；开关即时生效、全局档不逐槽
		_watermarkOffChk = new QCheckBox(QStringLiteral(
			"无水印截图（勾选后新抓取的截图在截图瞬间隐藏产品水印，抓取完成即恢复）"), page);
		_watermarkOffChk->setToolTip(QStringLiteral(
			"仅作用于本功能页签③的[抓取]/[对齐抓取]动作；[导入]外部图与已抓截图不受影响；\n"
			"抓取瞬间主视口水印短暂消失（毫秒级）；逐槽水印档随槽记录（页签③缩略图 tooltip 可查）"));
		layout->addWidget(_watermarkOffChk);
		//即时生效：抓取流程直读控件当前态，此处同步供配置持久化（toggled 在配置回显期被抑制）
		connect(_watermarkOffChk, &QCheckBox::toggled, this, [this](bool on)
			{
				_config.watermarkOff = on;
			});

		//【B-01 2026-11-20（tdr-export-audit 建议评估）】"打开输出文件"入口：导出成功后
		//出现在结果消息标题行右侧（此前路径仅存在于文本汇总中需手抄）；点击打开输出
		//文件（文件缺失=打开所在目录兜底），随一次导出刷新、对话框重开复位隐藏
		auto* resultHeadRow = new QHBoxLayout();
		resultHeadRow->addWidget(new QLabel(QStringLiteral("结果消息:"), page));
		resultHeadRow->addStretch(1);
		_openOutputBtn = new QPushButton(QStringLiteral("打开输出文件"), page);
		_openOutputBtn->setToolTip(QStringLiteral(
			"打开最近一次导出的输出文件（文件未生成时打开所在目录）"));
		_openOutputBtn->hide();
		connect(_openOutputBtn, &QPushButton::clicked, this, [this]()
			{
				const QString p = _lastExportOutputPath;
				if (p.isEmpty())
					return;
				const QString target = QFile::exists(p)
					? p : QFileInfo(p).absolutePath();
				QDesktopServices::openUrl(QUrl::fromLocalFile(target));
			});
		resultHeadRow->addWidget(_openOutputBtn);
		layout->addLayout(resultHeadRow);
		_resultMessages = new QPlainTextEdit(page);
		_resultMessages->setReadOnly(true);
		layout->addWidget(_resultMessages, 1);
		return page;
	}

	QWidget* mStrengthReportDlg::buildTabOneClick()
	{
		//三期批次 A（FR-341/342/343，13 §3 批次 A）：主视图部件——预览一览（值/来源/置信
		//三列只读+汇总行）+签栏说明行（FR-303）+高级设置折叠区入口+自动截图占位（批次 C）
		//+主按钮；装配引擎独立成类（AutoAssembler——UI 与取值分离可镜像自测）。
		//页签①七项预填子集=对象名（约束/载荷/计算方法默认句=批次 B；单元类型=批次 B；
		//软件名既有默认通道零变化），见 applyAutoPrefill
		_autoPreview = new mStrengthReportAutoPreview(this);
		return _autoPreview;
	}

	//——三期批次 A：元信息全自动装配（FR-301/302/303+325 骨架；13 §3 批次 A）——
	//三期批次 B 改造（13 §3 批次 B/R3-5/O3-6）：装配主体转 AutoAssemblySession 分步形态——
	//读文件通道（T3-1 只读出参重载）单帧读取含秒级 IO，QTimer 逐帧推进保持 UI 响应
	//（不引工作线程——postDB/mMxdbThread 调用契约均在 GUI 线先例内）
	void mStrengthReportDlg::startAutoAssembly()
	{
		if (_autoPreview == nullptr || _exporting)
			return;
		//R3-13：装配触发挂 probe 完成（Loaded）之后/导出中禁装配——probe 运行中不装配由
		//slot_onProbeFinished 时序保证；装配会话复位后进入 S1
		_assemblyReady = false;
		//批次 B：旧分步会话作废（重入/重触发安全——步进回调以 _assemblySession 非空为门）
		delete _assemblySession;
		_assemblySession = nullptr;
		updateAutoPreviewUi();
		_autoPreview->beginAssembly();
		//13 O3-6/R3-5：装配=只读数据通道——QTimer 单拍脱开触发栈（S1 异步骨架）
		QTimer::singleShot(0, this, [this]() { runAutoAssembly(); });
	}

	void mStrengthReportDlg::runAutoAssembly()
	{
		if (_autoPreview == nullptr || _exporting)
			return;
		//批次 B：automation 节提取（D3-05 改判=规则层承载；随 probe 的 _rulesDocument
		//一并到手，零新子进程——13 §0.2）。CB-01 项目切换已清 _rulesDocument（空=无节）
		_automationNode = _rulesDocument.isObject()
			? _rulesDocument.object().value(QStringLiteral("automation")).toObject()
			: QJsonObject();
		StrengthReport::AssemblyInput input;
		input.config = &_config;
		input.automation = !_automationNode.isEmpty() ? &_automationNode : nullptr;
		input.rulesDocument = &_rulesDocument;
		delete _assemblySession;
		_assemblySession = new AutoAssemblySession(input);
		QTimer::singleShot(0, this, [this]() { runAutoAssemblyStep(); });
	}

	void mStrengthReportDlg::runAutoAssemblyStep()
	{
		if (_assemblySession == nullptr || _autoPreview == nullptr || _exporting)
			return;   //导出中/会话已失效：步进链终止（重触发由 startAutoAssembly 重建）
		_assemblySession->step();
		//逐项刷新（13 §3 批次 A 骨架"预览逐项刷新"——步间回 S1 文案，完成态由收口置 S2）
		_autoPreview->applyResult(_assemblySession->result());
		if (!_assemblySession->finished())
		{
			_autoPreview->beginAssembly();
			QTimer::singleShot(0, this, [this]() { runAutoAssemblyStep(); });
			return;
		}
		_autoAssembly = _assemblySession->result();
		delete _assemblySession;
		_assemblySession = nullptr;
		_assemblyReady = true;
		applyAutoPrefill();                //页签①预填（对象名+单元类型+默认句四键，仅 UI 内存态）
		_autoPreview->applyResult(_autoAssembly);   //S2：预览三列+汇总行刷新
		rebuildCaseEntryTables();          //批次 B：页签②自动值预填+来源标注（_buildingCaseTables 抑制）
		updateVerdictLabel();              //批次 B：verdict 推导行随自动值刷新（FR-326）
		refreshCaptureRows();              //批次 C：Tab0 截图槽建议列随装配副产品刷新（FR-333）
		refreshTextSlotPreview();          //T1：文本槽预览当前值随装配刷新（case.results.* 触点）
		updateAutoPreviewUi();
		//自动化续跑钩子（tdr-export-audit E 线）：装配未就绪期发起的一键导出
		//（automationStartOneClickExport 登记）在 S2 收口后自动续跑既有全链
		if (_automationExportAfterAssembly)
		{
			_automationExportAfterAssembly = false;
			QTimer::singleShot(0, this, [this]() { slot_oneClickExport(); });
		}
	}

	void mStrengthReportDlg::applyAutoPrefill()
	{
		//13 §3 批次 A：装配完成→默认值写入页签①（仅 UI 内存态+预览表，不落配置——覆盖后
		//collectUiToConfig 才落盘）。批次 A 预填子集=对象名（其余页签①项：软件名既有默认
		//通道零变化/默认句三键+单元类型=批次 B）。
		//E3-5：显示侧 sanitizeProjectId 净化，数据集发射原始名（引擎 E8 转义兜底）
		const AutoValue item = _autoAssembly.items.value(
			QStringLiteral("manual_fields.project_subject"));
		const QString display = item.value.isString()
			? mStrengthReportProjectConfig::sanitizeProjectId(item.value.toString())
			: QString();
		const QString now = _projectSubjectEdit->text();
		if (item.source == QStringLiteral("录入"))
			return;   //录入来源不预填不触碰（页签①已按配置回显——优先级录入＞自动，E3-7）
		if (display.isEmpty())
		{
			//退化（视口关闭/计算文件名不可得）：自动值撤回——清预填回缺项预警口径；录入值不触碰
			if (!_autoPrefillSubject.isEmpty())
			{
				_projectSubjectEdit->setText(QString());
				_autoPrefillSubject.clear();
			}
			return;
		}
		if (now.isEmpty() || now == _autoPrefillSubject)
		{
			//空置或仍是上次自动值→预填/刷新自动值（用户无感刷新——模型切换重装配链）
			_projectSubjectEdit->setText(display);
			_autoPrefillSubject = display;
		}
		else if (!_autoPrefillSubject.isEmpty())
		{
			//用户已改写预填值=录入语义（优先级录入＞自动，E3-7）——不触碰并摘除自动标记
			_autoPrefillSubject.clear();
		}

		//三期批次 B（FR-311/312/313）：单元类型+默认句四键预填（同批次 A 纪律：仅 UI 内存态
		//不落配置；录入/默认句来源判定经 item.source——录入来源不触碰；退化=预填撤回回
		//缺项预警口径；sentinel 守卫与对象名同构）
		struct PrefillSpec
		{
			QLineEdit* edit;
			QString* sentinel;
			const char* itemKey;
		};
		const QVector<PrefillSpec> specs
		{
			{ _elementTypeEdit,    &_autoPrefillElementType, "manual_fields.element_type" },
			{ _constraintDescEdit, &_autoPrefillConstraint,  "manual_fields.constraint_desc" },
			{ _loadCaseDescEdit,   &_autoPrefillLoadCase,    "manual_fields.load_case_desc" },
			{ _loadTypeEdit,       &_autoPrefillLoadType,    "manual_fields.load_type" },
			{ _calcMethodEdit,     &_autoPrefillCalcMethod,  "manual_fields.calc_method" },
		};
		for (const PrefillSpec& spec : specs)
		{
			const AutoValue item = _autoAssembly.items.value(QLatin1String(spec.itemKey));
			if (item.source == QStringLiteral("录入"))
			{
				spec.sentinel->clear();   //录入来源不预填不触碰（页签①已按配置回显——E3-7）
				continue;
			}
			const QString val = item.value.isString() ? item.value.toString() : QString();
			if (val.isEmpty())
			{
				//退化（无自动值/无默认句配置）：自动值撤回——清预填回缺项预警口径
				if (!spec.sentinel->isEmpty() && spec.edit->text() == *spec.sentinel)
					spec.edit->setText(QString());
				spec.sentinel->clear();
				continue;
			}
			const QString now = spec.edit->text();
			if (now.isEmpty() || now == *spec.sentinel)
			{
				//空置或仍是上次自动值→预填/刷新自动值（用户无感刷新——模型切换重装配链）
				spec.edit->setText(val);
				*spec.sentinel = val;
			}
			else if (!spec.sentinel->isEmpty())
			{
				//用户已改写预填值=录入语义（优先级录入＞自动，E3-7）——摘除自动标记
				spec.sentinel->clear();
			}
		}
	}

	void mStrengthReportDlg::updateAutoPreviewUi()
	{
		//R3P-01：底部[一键导出]使能与 Tab0 主按钮共用同一判据且本函数为唯一刷新点
		//（applyLoadState/setExporting/装配收口/校验发起与排队全部汇聚至此）——装配
		//完成瞬间（runAutoAssemblyStep 收口）底部钮随 ready=true 复使能，消除 PA-02
		//三闸互斥引入的"就绪态灰死"回归（B-6 保留的既有导出入口）。判据=Loaded+
		//非导出中+非校验中（CB-04）+装配就绪（PA-02）
		_exportBtn->setEnabled(_loadState == Loaded && !_exporting
			&& !_probe->isRunning() && _assemblyReady);
		//Tab0 主按钮使能=既有加载态/probe/导出旗标（正交）+装配就绪（S2）。
		//视口无数据不禁用（12 §3.1：全部键 null 可导出=缺项策略语义）
		if (_autoPreview == nullptr)
			return;
		_autoPreview->setExportEnabled(!_exporting && _loadState == Loaded
			&& !_probe->isRunning() && _assemblyReady);
	}

	void mStrengthReportDlg::parseRulesDocument(const QJsonDocument& doc)
	{
		_textSlotRows.clear();
		_caseTextSlotRows.clear();
		_imageSlots.clear();
		_caseTableSlotKeys.clear();
		if (!doc.isObject())
			return;
		const QJsonObject rules = doc.object();
		//注意：局部变量不可名 slots——Qt 的 slots 宏（Q_SLOTS）会替换标识符致编译错误
		const QJsonArray slotArray = rules.value(QStringLiteral("slots")).toArray();
		for (const QJsonValue& v : slotArray)
		{
			const QJsonObject slot = v.toObject();
			const QString kind = slot.value(QStringLiteral("kind")).toString();
			const QJsonObject anchor = slot.value(QStringLiteral("anchor")).toObject();
			const QString bind = slot.value(QStringLiteral("bind")).toString();
			if (kind == QStringLiteral("text"))
			{
				//T1：解析期只存锚点+绑定键（展示说明/当前值随 refreshTextSlotPreview
				//刷新现算——编辑区回显与 _autoAssembly 装配值随触点变化，解析期不定格）。
				//CB-15：manual_fields 键空值时行首标 ⚠ 语义保留（02 §3.4 缺项槽位在①③页标 ⚠）。
				//【工况级 manual 槽补丁 2026-11-18】分区判定=槽位 case_scope 标注（消化期
				//章节归属语义，数据来源=装载的 rules；S5 键族前缀口径废除为回退）：有标注
				//→true=工况区/false=基础区，且 model_stats.*/meta.* 恒基础区（值为工况
				//不变量=全局单值，防御消化侧口径漂移）；无标注旧容器回退键族前缀判断
				//（bind 以 case. 开头=工况区，降级口径见 05-实施记录补丁节）
				TextSlotRow rowInfo;
				rowInfo.anchor = anchor.value(QStringLiteral("match")).toString();
				rowInfo.bind = bind;
				const bool annotated = slot.contains(QStringLiteral("case_scope"));
				rowInfo.caseScope = annotated
					? (slot.value(QStringLiteral("case_scope")).toBool(false)
					   && !bind.startsWith(QStringLiteral("model_stats."))
					   && !bind.startsWith(QStringLiteral("meta.")))
					: bind.startsWith(QStringLiteral("case."));
				//【改版模板适配批 2026-11-19】槽级缺项策略直读（keep_blank=
				//缺项显示空而非"-"/⚠；旧容器缺省=空串，显示口径零漂移）
				rowInfo.missingPolicy =
					slot.value(QStringLiteral("missing_policy")).toString();
				if (rowInfo.caseScope)
					_caseTextSlotRows.append(rowInfo);
				else
					_textSlotRows.append(rowInfo);
			}
			else if (kind == QStringLiteral("table") && slot.value(QStringLiteral("case_scope")).toBool(false))
			{
				//【工况感知/FR-08】case_scope 工况表格槽键登记（页签②工况表格区候选；
				//B3 选项 a=单行组模板+【表8 工况化 2026-11-19】多行组值列工况化形
				//（应力及强度剩余系数槽）同登记——digest/tdrrules 放行口径保证）
				const QString m = anchor.value(QStringLiteral("match")).toString();
				if (!m.isEmpty() && !_caseTableSlotKeys.contains(m))
					_caseTableSlotKeys.append(m);
			}
			else if (kind == QStringLiteral("image"))
			{
				//CB-05：bind 形态与引擎/规则校验器一致——image.<key>.(path|caption)，
				//key 字符集 [A-Za-z0-9_]+（tdrrules.py 形态校验）。caption 形态是同一 key
				//图片槽的题注绑定（引擎 parts[1]=key 按 key 查 images[] 取字段），不另立槽行；
				//非该两形态退化为整 bind 展示（引擎按缺项处理，仅展示层兼容）
				QString key = bind;
				bool captionBind = false;
				static const QRegularExpression s_imgBind(
					QStringLiteral("^image\\.([A-Za-z0-9_]+)\\.(path|caption)$"));
				const QRegularExpressionMatch m = s_imgBind.match(bind);
				if (m.hasMatch())
				{
					key = m.captured(1);
					captionBind = (m.captured(2) == QStringLiteral("caption"));
				}
				QString anchorDesc;
				if (anchor.contains(QStringLiteral("match")))
					anchorDesc = QStringLiteral("按段落文本定位");
				else if (anchor.contains(QStringLiteral("cell")))
					anchorDesc = QStringLiteral("表格坐标 ") + anchor.value(QStringLiteral("cell")).toString();
				else if (anchor.contains(QStringLiteral("block_paragraph")) || anchor.contains(QStringLiteral("ref")))
					anchorDesc = QStringLiteral("空段落位置");
				else
					anchorDesc = QStringLiteral("模板声明位置");
				//同 key 合并（先 caption 后 path 声明/先 path 后 caption 声明均归并为一行；
				//path 形态为主绑定展示，caption 形态置可录入题注标记）
				ImageSlot* existing = nullptr;
				for (ImageSlot& s : _imageSlots)
				{
					if (s.key == key)
					{
						existing = &s;
						break;
					}
				}
				if (existing == nullptr)
				{
					ImageSlot info;
					info.key = key;
					info.anchorDesc = anchorDesc;
					info.bind = bind;
					//【R1-F12/B-23】caption 死字段赋值移除（CB-05 后题注录入面走
					//imageCaptions 配置+captionBind 标志，该快照字段零消费）
					info.captionBind = captionBind;
					//【工况感知/FR-11/12】figure_no/sub_index 直读（向后兼容附加字段，
					//O4 免升版；旧容器缺省=空串→图号命名降级+黄字提示）
					info.figureNo = slot.value(QStringLiteral("figure_no")).toString();
					info.subIndex = slot.value(QStringLiteral("sub_index")).toString();
					//【Q1 动态子图】digest 合并单一图号槽标记（subs="dynamic"）：
					//Tab3 子图列表运行时动态生成（a/b/c 追加/删除重排）
					info.dynamicSubs = slot.value(QStringLiteral("subs")).toString()
						== QLatin1String("dynamic");
					_imageSlots.append(info);
				}
				else if (captionBind)
				{
					existing->captionBind = true;
				}
				else
				{
					existing->anchorDesc = anchorDesc;
				existing->bind = bind;
				existing->figureNo = slot.value(QStringLiteral("figure_no")).toString();
				existing->subIndex = slot.value(QStringLiteral("sub_index")).toString();
				existing->dynamicSubs = slot.value(QStringLiteral("subs")).toString()
					== QLatin1String("dynamic");   //【Q1 动态子图】
				}
			}
		}
		//【工况级 manual 槽补丁 2026-11-18】人工补录行可见性随容器口径刷新
		//（工况级四字段录入面已移页签①工况文本区，全局行隐藏防死输入）
		updateManualEntryScopeUi();
		//【A-G9 修复（tdr-export-audit 低危）】双软件名两槽按容器声明显隐（与人工补录区
		//"防死输入"同口径）：容器未声明 manual_fields.prepost_/solver_software_name 文本
		//槽时置灰+tooltip 说明——此前无条件常显，填写静默无效（Collector 恒发射两键、
		//引擎 O-7 对未声明槽的多发键忽略）且无任何提示。置灰不清理：声明该槽的容器重新
		//装载后原录入值照常生效
		{
			bool hasPrepostSlot = false;
			bool hasSolverSlot = false;
			const auto scanBinds = [this](const QList<TextSlotRow>& rows, bool* prepost, bool* solver)
			{
				for (const TextSlotRow& r : rows)
				{
					if (r.bind == QStringLiteral("manual_fields.prepost_software_name"))
						*prepost = true;
					if (r.bind == QStringLiteral("manual_fields.solver_software_name"))
						*solver = true;
				}
			};
			scanBinds(_textSlotRows, &hasPrepostSlot, &hasSolverSlot);
			scanBinds(_caseTextSlotRows, &hasPrepostSlot, &hasSolverSlot);
			const QString unusedTip = QStringLiteral(
				"当前规则模板未声明该槽（manual_fields.%1）——填写不参与导出"
				"（重新消化模板声明后生效）");
			//【docx-report-5fixes FR-B2】置灰原因行内化双通道：placeholder 替换（空行
			//场景）+行旁短标（非空置灰行场景）；启用态还原既有 placeholder/短标隐藏/
			//tooltip 清空（现状行为零变化）。两槽各自独立随各自声明态切换
			const QString unusedPlaceholder = QStringLiteral("当前模板未声明此槽——重新提炼后可填");
			if (_prepostSoftwareEdit != nullptr)
			{
				_prepostSoftwareEdit->setEnabled(hasPrepostSlot);
				_prepostSoftwareEdit->setToolTip(hasPrepostSlot ? QString()
					: unusedTip.arg(QStringLiteral("prepost_software_name")));
				_prepostSoftwareEdit->setPlaceholderText(hasPrepostSlot
					? QStringLiteral("MxSim（自动默认，可修改）") : unusedPlaceholder);
				if (_prepostGrayTag != nullptr)
					_prepostGrayTag->setVisible(!hasPrepostSlot);
			}
			if (_solverSoftwareEdit != nullptr)
			{
				_solverSoftwareEdit->setEnabled(hasSolverSlot);
				_solverSoftwareEdit->setToolTip(hasSolverSlot ? QString()
					: unusedTip.arg(QStringLiteral("solver_software_name")));
				_solverSoftwareEdit->setPlaceholderText(hasSolverSlot
					? QStringLiteral("客户自行输入") : unusedPlaceholder);
				if (_solverGrayTag != nullptr)
					_solverGrayTag->setVisible(!hasSolverSlot);
			}
		}
	}

	//T1：绑定键当前值（复用既有采集/装配取值链，只读不改数据面）：
	//manual_fields.*=页签①编辑区当前值；model_stats.*=自动采集区回显值；
	//case.results.*=_autoAssembly 逐工况装配副产品（取不到→空串，展示层标缺）；
	//其余键（case.load_type 等）当前值取数成本高→空串（展示层标"见导出"）
	QString mStrengthReportDlg::textSlotCurrentValue(const QString& bind) const
	{
		const QString leaf = bind.section(QLatin1Char('.'), -1);
		if (bind.startsWith(QStringLiteral("manual_fields.")))
		{
			if (leaf == QStringLiteral("element_type"))
				return _elementTypeEdit->text();
			if (leaf == QStringLiteral("project_subject"))
				return _projectSubjectEdit->text();
			if (leaf == QStringLiteral("constraint_desc"))
				return _constraintDescEdit->text();
			if (leaf == QStringLiteral("load_case_desc"))
				return _loadCaseDescEdit->text();
			if (leaf == QStringLiteral("load_type"))
				return _loadTypeEdit->text();
			if (leaf == QStringLiteral("calc_method"))
				return _calcMethodEdit->text();
			//【改版模板适配批 2026-11-19】新键契约两槽：prepost 空值=显示默认
			//常量（非空→无 ⚠，与 Collector 兜底发射口径一致）；solver 空值=
			//keep_blank 显示空（缺项口径见 refreshTextSlotPreview）
			if (leaf == QStringLiteral("prepost_software_name"))
			{
				const QString v = _prepostSoftwareEdit->text();
				return v.isEmpty() ? QStringLiteral("MxSim（默认）") : v;
			}
			if (leaf == QStringLiteral("solver_software_name"))
				return _solverSoftwareEdit->text();
			return QString();
		}
		if (bind.startsWith(QStringLiteral("model_stats.")))
		{
			//自动采集区回显（"-"=不可用→按无值处理，A-08 不静默填错）
			QString v;
			if (leaf == QStringLiteral("software_name"))
				v = _softwareNameEdit->text();
			else if (leaf == QStringLiteral("node_count"))
				v = _nodeCountEdit->text();
			else if (leaf == QStringLiteral("element_count"))
				v = _elementCountEdit->text();
			return (v == QStringLiteral("-")) ? QString() : v;
		}
		if (bind.startsWith(QStringLiteral("case.results.")))
		{
			//逐工况装配值聚合（多工况拼接展示，超 3 条截断并注明"见导出"）
			QStringList vals;
			for (const AssemblyResult::CaseScan& scan : _autoAssembly.cases)
			{
				AutoValue item;
				if (leaf == QStringLiteral("stress_peak"))
					item = scan.stressPeak;
				else if (leaf == QStringLiteral("displacement_max"))
					item = scan.dispMax;
				else if (leaf == QStringLiteral("buckling_mode"))
					item = scan.buckling;
				else if (leaf == QStringLiteral("reserve_factor"))
					item = scan.reserve;
				else
					continue;
				if (!item.value.isNull())
				{
					vals.append(item.value.isDouble()
						? QString::number(item.value.toDouble())
						: item.value.toString());
				}
			}
			if (vals.isEmpty())
				return QString();
			if (vals.size() > 3)
				return vals.mid(0, 3).join(QStringLiteral("、"))
					+ QStringLiteral("…（共%1 工况，见导出）").arg(vals.size());
			return vals.join(QStringLiteral("、"));
		}
		return QString();   //case.load_type 等其余键：展示层标"见导出"
	}

	//——工况感知专项：工况作用域框架（03 §3.1-15；单一状态源=02 §3.5 状态图）——
	//写穿语义：工况文本/表格逐格编辑即写穿配置（与页签③题注列 CB-05 同模式），
	//"未保存守卫"因此恒无未保存态（三选弹窗不需要）；_exporting 闸禁切换（30）

	static const QString& wildcardAllAutoCaseLabel()
	{
		//映射对话框归属工况选择器通配项（O6：无"|case|"段键=通配全部自动工况）
		static const QString s = QStringLiteral("全部自动工况");
		return s;
	}

	//四契约键兜底行（03 §3.1-13：无模板 case.* 槽的键仅供数据集发射——
	//Tab2 工况结果表移除后 caseResults 录入面经此兜底，NFR1 通道不丢）
	static const QStringList& contractResultKeys()
	{
		static const QStringList s = QStringList
		{ QStringLiteral("case.results.stress_peak"),
		  QStringLiteral("case.results.displacement_max"),
		  QStringLiteral("case.results.buckling_mode"),
		  QStringLiteral("case.results.reserve_factor") };
		return s;
	}

	//——docx-report-5fixes：工况来源三态查询单点（语义钉死见 Dlg.h 注）——
	const mStrengthReportDlg::CaseEntry* mStrengthReportDlg::currentCaseEntry() const
	{
		//当前工况→清单条目（未命中清单/空清单=nullptr——含通配"全部自动工况"态）
		if (_currentCase.isEmpty())
			return nullptr;
		for (const CaseEntry& e : _caseList)
		{
			if (e.name == _currentCase)
				return &e;
		}
		return nullptr;
	}

	bool mStrengthReportDlg::isManualOrDerivedCurrentCase() const
	{
		//【04 评审 C2 采纳第二形态：排除语义】仅当前工况命中清单且来源为
		//Manual/Derived 时 true；空/通配/未命中清单恒 false——与既有运行时闸
		//"未命中=非手动"口径一致（"无结果文件+开自动截图+点抓取"仍走对齐链，
		//试点链行为零漂移）。slot_grabImage pilot 分流单点判据，禁止散布 !manual 判据
		const CaseEntry* e = currentCaseEntry();
		return e != nullptr
			&& (e->source == CaseSource::Manual || e->source == CaseSource::Derived);
	}

	QString mStrengthReportDlg::caseImageKey(const QString& slotKey) const
	{
		//（当前工况,槽）→imagePaths 键（工况感知键扩维）：具体工况记录优先，
		//无具体记录=通配键（存量形态，O6 零改写迁移）；通配视图=通配键
		if (_currentCase.isEmpty() || _currentCase == wildcardAllAutoCaseLabel())
			return slotKey;
		const QString specific = slotKey + QStringLiteral("|case|") + _currentCase;
		return _config.imagePaths.contains(specific) ? specific : slotKey;
	}

	//——【Q1 语义修订：动态子图 2026-11-19】子图键/序 helpers——
	//一个图号=一个图片位置（模板一个锚点）；子图列表运行时动态生成：抓取/
	//导入几张生成几张，按 a/b/c… 顺序编号；删除单张按编号重排。
	QString mStrengthReportDlg::dynSubLetter(int n)
	{
		return n >= 0 && n < 26
			? QString(QChar::fromLatin1(static_cast<char>('a' + n)))
			: QStringLiteral("s%1").arg(n + 1);
	}

	int mStrengthReportDlg::dynSubIndex(const QString& letter)
	{
		if (letter.size() == 1 && letter.at(0) >= QLatin1Char('a')
			&& letter.at(0) <= QLatin1Char('z'))
			return letter.at(0).toLatin1() - 'a';
		if (letter.size() > 1 && letter.startsWith(QLatin1Char('s')))
		{
			bool ok = false;
			const int n = letter.mid(1).toInt(&ok);
			if (ok && n > 26)
				return n - 1;
		}
		return -1;
	}

	//——【图片槽工况化 2026-11-20（用户批准：子图集合按（图号槽×工况）组织）】——
	//子图键尾段口径：当前编辑工况（三下拉镜像 _currentCase）有具体工况名=尾段
	//"|case|<工况名>"；无工况态（清单空）=无尾段（通配）。
	//【补丁 2026-11-20：图片槽工况化隔离修复（用户实测 2026-11-19）】**前处理来源
	//槽不再豁免尾段**——此前 pre 图号槽（如 htsy 图4 边界及加载）恒落无尾段通配键，
	//dynSubLetters 按尾段匹配在各工况视图均命中同一集合=工况 A 加图工况 B 也显示
	//（用户实测复现面）。用户裁定口径：子图集合按（图号槽×工况）隔离**不分来源**
	//——pre 槽画面内容可与工况无关，但集合归属随当前编辑工况（边界条件逐工况差异
	//场景成立）；A-G10 命名口径（文件名不拼工况后缀）不受影响，仅存储键扩维
	QString mStrengthReportDlg::imageSubScopeTail(const QString& slotKey) const
	{
		if (_currentCase.isEmpty() || _currentCase == wildcardAllAutoCaseLabel())
			return QString();
		return QStringLiteral("|case|") + _currentCase;
	}

	//子图键尾段匹配（键段=序字母+可选"|case|<工况>"尾段；tail 空=要求无尾段——
	//QString::endsWith("") 恒真，必须显式分支防通配视图误收带尾段键）
	static bool subRestMatchesTail(const QString& rest, const QString& tail)
	{
		if (tail.isEmpty())
			return !rest.contains(QStringLiteral("|case|"));
		return rest.endsWith(tail);
	}

	QStringList mStrengthReportDlg::dynSubLetters(const ImageSlot& slot) const
	{
		//【图片槽工况化】当前工况视图已截子图序清单=当前工况独立集合（图 3@工况一
		//与图 3@工况二 相互独立）；append/替换/删除重排/对话框/预检全链同一取数口
		return dynSubLettersForCase(slot,
			imageSubScopeTail(slot.key).isEmpty()
				? QString() : _currentCase);
	}

	QStringList mStrengthReportDlg::dynSubLettersForCase(const ImageSlot& slot,
		const QString& caseName) const
	{
		//指定工况（空=通配/无工况维）的子图序清单：扫描 imagePaths 键
		//"<key>#<序>"（+指定"|case|<工况>"尾段），序号升序去重——空=该工况尚未
		//截取任何子图（追加行落 a）
		const QString tail = caseName.isEmpty()
			? QString() : QStringLiteral("|case|") + caseName;
		const QString prefix = slot.key + QStringLiteral("#");
		QMap<int, QString> byIdx;
		for (auto it = _config.imagePaths.constBegin();
			it != _config.imagePaths.constEnd(); ++it)
		{
			if (!it.key().startsWith(prefix) || it.value().isEmpty())
				continue;
			QString rest = it.key().mid(prefix.size());
			if (!subRestMatchesTail(rest, tail))
				continue;
			const int sep = rest.indexOf(QStringLiteral("|case|"));
			if (sep >= 0)
				rest = rest.left(sep);
			const int idx = dynSubIndex(rest);
			if (idx >= 0)
				byIdx.insert(idx, rest);
		}
		return byIdx.values();
	}

	QStringList mStrengthReportDlg::dynSubLettersUnion(const ImageSlot& slot) const
	{
		//全部键变体并集（旧"通配∪全部工况"视图语义保留面）——【图片槽工况化】后
		//仅旧格式迁移幂等锚（migrateLegacyFigureImageKeys"已有子图键=已迁"判定）
		//使用：迁移判据须跨全部变体防基键漏迁，不随当前工况视图收窄
		const QString prefix = slot.key + QStringLiteral("#");
		QMap<int, QString> byIdx;
		for (auto it = _config.imagePaths.constBegin();
			it != _config.imagePaths.constEnd(); ++it)
		{
			if (!it.key().startsWith(prefix) || it.value().isEmpty())
				continue;
			QString rest = it.key().mid(prefix.size());
			const int sep = rest.indexOf(QStringLiteral("|case|"));
			if (sep >= 0)
				rest = rest.left(sep);
			const int idx = dynSubIndex(rest);
			if (idx >= 0)
				byIdx.insert(idx, rest);
		}
		return byIdx.values();
	}

	QString mStrengthReportDlg::scopedSubKey(const QString& slotKey,
		const QString& subKey) const
	{
		//子图键拼当前工况尾段（路径/题注写穿键同形——工况化存储=追加/替换/描述
		//全部落当前工况集合）
		const QString tail = imageSubScopeTail(slotKey);
		return tail.isEmpty() ? subKey : subKey + tail;
	}

	QString mStrengthReportDlg::subCaptionValue(const QString& slotKey,
		const QString& subKey) const
	{
		//子图题注读：工况尾段键优先（工况化存储形态），空=回退剥尾段旧键
		//（legacy：工况感知期题注恒无尾段，不随路径键迁移面丢失）
		const QString scoped = scopedSubKey(slotKey, subKey);
		QString cap = _config.imageCaptions.value(scoped);
		if (cap.isEmpty() && scoped != subKey)
			cap = _config.imageCaptions.value(subKey);
		return cap;
	}

	void mStrengthReportDlg::deleteDynSubImage(int slotIdx, int subNo)
	{
		//删除单张子图并重排：【图片槽工况化】重排限定当前工况集合（仅扫/改当前
		//工况尾段键——图 3@工况一删 b 不重排图 3@工况二；pre 槽/无工况态=通配集合）。
		//被删序移除、高于该序逐序降一号（集合内序号连续）
		if (slotIdx < 0 || slotIdx >= _imageSlots.size() || subNo < 0)
			return;
		const QString slotKey = _imageSlots.at(slotIdx).key;
		const QString tail = imageSubScopeTail(slotKey);
		const QString prefix = slotKey + QStringLiteral("#");
		const int total = dynSubLetters(_imageSlots.at(slotIdx)).size();
		QMap<QString, QString> rewritten;   //旧键→新键（""=删除）
		for (auto it = _config.imagePaths.constBegin();
			it != _config.imagePaths.constEnd(); ++it)
		{
			if (!it.key().startsWith(prefix))
				continue;
			QString rest = it.key().mid(prefix.size());
			if (!subRestMatchesTail(rest, tail))
				continue;
			const int sep = rest.indexOf(QStringLiteral("|case|"));
			const QString letter = sep >= 0 ? rest.left(sep) : rest;
			const int idx = dynSubIndex(letter);
			if (idx == subNo)
				rewritten.insert(it.key(), QString());
			else if (idx > subNo && idx < total)
				rewritten.insert(it.key(), prefix + dynSubLetter(idx - 1) + tail);
		}
		for (auto it = rewritten.constBegin(); it != rewritten.constEnd(); ++it)
		{
			if (it.value().isEmpty())
				_config.imagePaths.remove(it.key());
			else
				_config.imagePaths.insert(it.value(),
					_config.imagePaths.take(it.key()));
		}
		//【子图管理对话框 2026-11-19】子图题注键同款降号（描述随行迁移，删 b→原 c
		//描述迁到 b 位，不串行不丢失；被删序题注一并移除）——【图片槽工况化】同限
		//当前工况尾段键（题注键与路径键同形镜像）
		QMap<QString, QString> capRewritten;   //旧题注键→新键（""=删除）
		for (auto cit = _config.imageCaptions.constBegin();
			cit != _config.imageCaptions.constEnd(); ++cit)
		{
			if (!cit.key().startsWith(prefix))
				continue;
			QString rest = cit.key().mid(prefix.size());
			if (!subRestMatchesTail(rest, tail))
				continue;
			const int csep = rest.indexOf(QStringLiteral("|case|"));
			const QString letter = csep >= 0 ? rest.left(csep) : rest;
			const int cidx = dynSubIndex(letter);
			if (cidx == subNo)
				capRewritten.insert(cit.key(), QString());
			else if (cidx > subNo && cidx < total)
				capRewritten.insert(cit.key(), prefix + dynSubLetter(cidx - 1) + tail);
		}
		for (auto cit = capRewritten.constBegin(); cit != capRewritten.constEnd(); ++cit)
		{
			if (cit.value().isEmpty())
				_config.imageCaptions.remove(cit.key());
			else
				_config.imageCaptions.insert(cit.value(),
					_config.imageCaptions.take(cit.key()));
		}
	}

	void mStrengthReportDlg::migrateLegacyFigureImageKeys()
	{
		//【补丁 2026-11-19：动态语义统一（用户实测：图 6"共 1 个子图位"固定计数+
		//只能截图一次）】图号槽全部统一动态子图语义后，Q1 批前落基键（"<key>"/
		//"<key>|case|<工况>"，无"#"段）的存量截图不再被动态行视图可见——此处一次性
		//迁移为第一张子图键 "<key>#a"（含 |case| 变体+题注键+待确认键），使旧抓取
		//在动态行视图以"图Na"呈现且追加编号续接 b/c。幂等锚：槽已存在任何"#"子图键
		//（dynSubLettersUnion 非空）=迁移过/本就是动态数据面→不迁；无图号槽（旧基行语义）
		//不迁。仅内存 _config 键重写（随既有 save 链落盘），零外部文件搬动。
		//【图片槽工况化】幂等锚改并集扫描（dynSubLettersUnion）——工况化后
		//dynSubLetters 仅扫当前工况集合，其它工况/通配视图已有子图键时按当前视图
		//判定会误迁基键，迁移判据必须跨全部键变体
		for (const ImageSlot& slot : _imageSlots)
		{
			if (slot.figureNo.isEmpty())
				continue;
			if (!dynSubLettersUnion(slot).isEmpty())
				continue;   //已有子图键=动态数据面（含已迁移），幂等跳过
			const QString base = slot.key;
			QMap<QString, QString> rewritten;   //旧键→新键（"#"化）
			for (auto it = _config.imagePaths.constBegin();
				it != _config.imagePaths.constEnd(); ++it)
			{
				if (it.value().isEmpty())
					continue;   //清除残留条目无图可迁——留原位（语义=无图）
				QString rest;
				if (it.key() == base)
					rest = QStringLiteral("a");
				else if (it.key().startsWith(base + QStringLiteral("|case|")))
					rest = QStringLiteral("a") + it.key().mid(base.size());
				else
					continue;
				rewritten.insert(it.key(), base + QStringLiteral("#") + rest);
			}
			if (rewritten.isEmpty())
				continue;
			for (auto it = rewritten.constBegin(); it != rewritten.constEnd(); ++it)
				_config.imagePaths.insert(it.value(),
					_config.imagePaths.take(it.key()));
			//题注键（无 case 段，"<key>"/"<key>#<序>" 同名迁移）与待确认键同步
			if (_config.imageCaptions.contains(base))
				_config.imageCaptions.insert(base + QStringLiteral("#a"),
					_config.imageCaptions.take(base));
			if (_pendingConfirmKeys.contains(base))
			{
				_pendingConfirmKeys.remove(base);
				_pendingConfirmKeys.insert(base + QStringLiteral("#a"));
			}
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
				QStringLiteral("[强度报告]图号槽「%1」存量截图已按动态子图语义归位为 %2a"
					"（后续抓取/导入按 b/c… 追加）").arg(slot.figureNo), true);
		}
	}
	//——【图片槽工况化 2026-11-20（用户批准）迁移口径：现有全局（通配无尾段）子图
	//集合一次性迁移到第一个工况名下】触发点=rebuildImageTable 行构建前（装载/切
	//工况/切项目全链经此）。迁移=路径键+同形题注键整键搬迁（非复制）：
	//"<key>#<序>" → "<key>#<序>|case|<第一工况>"（第一工况=清单首项=自动段+手动段
	//合并序首，与导出章序首一致）。目标序被占（第一工况该序已有子图）=顺延该集合
	//下一空序（追加语义，数据零覆盖零丢弃）。【补丁 2026-11-20：图片槽工况化隔离
	//修复（用户实测 2026-11-19）】前处理来源图号槽不再跳过——pre 槽曾恒通配无尾段
	//（=用户实测"工况 A 的图 4 工况 B 也有"的数据面根源之一），同按"归入第一工况"
	//迁移；仅无图号槽（旧基行语义）不迁。工况清单为空（无结果文件且无手动工况）
	//暂不迁=保持
	//通配键原状（无工况态视图本就按通配键呈现，行为不变；工况出现后下次重建即迁）。
	//幂等锚：迁完无通配子图键（空值残留条目顺手清除）→下次调用 no-op。
	//htsy 旧容器零迁移场景：单自动工况=第一工况，通配子图迁入后该工况章导出取值
	//与迁移前逐字节等价（具体条目优先消费，行为等价）。
	void mStrengthReportDlg::migrateWildSubsToFirstCase()
	{
		if (_caseList.isEmpty())
			return;   //无工况清单=无迁移目标（保持通配键，工况出现后下次重建再迁）
		const QString firstCase = _caseList.first().name;
		if (firstCase.isEmpty())
			return;
		for (const ImageSlot& slot : _imageSlots)
		{
			//【补丁 2026-11-20：图片槽工况化隔离修复】pre 图号槽同迁（原 slotIsPreSource
			//跳过=pre 通配子图恒全局，与用户裁定的（图号槽×工况）隔离口径相悖）
			if (slot.figureNo.isEmpty())
				continue;
			const QString prefix = slot.key + QStringLiteral("#");
			const QString tail = QStringLiteral("|case|") + firstCase;
			//第一工况现有子图序集（顺延落位基準）
			const QStringList firstLetters = dynSubLettersForCase(slot, firstCase);
			QSet<int> used;
			for (const QString& l : firstLetters)
				used.insert(dynSubIndex(l));
			struct Move { QString from; QString to; bool isCap = false; };
			QList<Move> moves;
			int movedCount = 0;
			for (auto it = _config.imagePaths.constBegin();
				it != _config.imagePaths.constEnd(); ++it)
			{
				if (!it.key().startsWith(prefix))
					continue;
				const QString rest = it.key().mid(prefix.size());
				if (!subRestMatchesTail(rest, QString()))
					continue;   //仅通配键（无尾段）
				if (it.value().isEmpty())
				{
					//空值残留条目（语义=无图）顺手清除——迁后无通配键保幂等
					moves.append(Move{ it.key(), QString() });
					continue;
				}
				const int idx = dynSubIndex(rest);
				if (idx < 0)
					continue;
				//落位：目标序被占=顺延下一空序（防覆盖第一工况既有子图）
				int target = idx;
				while (used.contains(target))
					++target;
				used.insert(target);
				moves.append(Move{ it.key(),
					prefix + dynSubLetter(target) + tail });
				++movedCount;
				//同形题注键随迁（描述跟图走，不串工况）
				if (_config.imageCaptions.contains(it.key()))
					moves.append(Move{ it.key(),
						prefix + dynSubLetter(target) + tail, true });
			}
			if (moves.isEmpty())
				continue;
			for (const Move& mv : moves)
			{
				if (mv.to.isEmpty())
				{
					_config.imagePaths.remove(mv.from);
					continue;
				}
				if (mv.isCap)
				{
					_config.imageCaptions.insert(mv.to,
						_config.imageCaptions.take(mv.from));
				}
				else
				{
					_config.imagePaths.insert(mv.to,
						_config.imagePaths.take(mv.from));
				}
			}
			if (movedCount > 0)
			{
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
					QStringLiteral("[强度报告]图号槽「%1」%2 张原共享子图已归入第一个工况"
						"「%3」名下（各工况子图集合相互独立；其它工况可在页签③切换工况后"
						"单独抓取/导入）").arg(slot.figureNo).arg(movedCount).arg(firstCase),
					true);
			}
		}
	}

	QString mStrengthReportDlg::currentFigureFileName(const ImageSlot& slot) const
	{
		//§2.5 命名规则（FR-13）：图号缺省=空（调用方不传 Hint=旧命名降级）；
		//通配/清单仅 1 工况=图6.png/图6a.png；具体工况且清单>1=图6_工况二.png
		//（防多工况差异化映射同名互覆，FR-15①）；非法字符净化同 sanitizeProjectId
		//循环实现（净化映射进导出日志由调用方承担，FR-13②）
		if (slot.figureNo.isEmpty())
			return QString();
		QString name = slot.figureNo + slot.subIndex;
		//【A-G10 修复（tdr-export-audit 低危）】前处理来源槽命名与工况无关（pre 语义无
		//工况维，4513 注释自述）——不拼工况后缀，与批量直抓 Hint 同口径（此前手动链
		//"图6_工况二"暗示工况专用，两链同名槽文件名不一致）
		if (_caseList.size() > 1 && !_currentCase.isEmpty()
			&& _currentCase != wildcardAllAutoCaseLabel()
			&& !slotIsPreSource(slot.key))
			name += QStringLiteral("_") + _currentCase;
		static const QString illegal = "\\/:*?\"<>|";
		for (QChar& ch : name)
		{
			if (illegal.contains(ch))
				ch = QChar::fromLatin1('_');
		}
		return name.trimmed();
	}

	QString mStrengthReportDlg::caseAutoValueText(const QString& caseName,
		const QString& bind) const
	{
		//【R1-F8/FR-05 三态】（工况,槽）自动装配值（_autoAssembly CaseScan 副产品，
		//仅 results 四键有自动通道）：三态显示（"自动：x（可覆盖）"）与缺项预检共用
		//——此前 Tab1 工况区不显示自动值、预检不查自动值，造成"界面空、导出有值"
		//与预检误报（A 线 F6）
		if (!_assemblyReady || !bind.startsWith(QStringLiteral("case.results.")))
			return QString();
		const QString leaf = bind.section(QLatin1Char('.'), -1);
		for (const AssemblyResult::CaseScan& scan : _autoAssembly.cases)
		{
			if (scan.caseName != caseName)
				continue;
			const AutoValue* item = nullptr;
			if (leaf == QStringLiteral("stress_peak"))
				item = &scan.stressPeak;
			else if (leaf == QStringLiteral("displacement_max"))
				item = &scan.dispMax;
			else if (leaf == QStringLiteral("buckling_mode"))
				item = &scan.buckling;
			else if (leaf == QStringLiteral("reserve_factor"))
				item = &scan.reserve;
			if (item != nullptr && !item->value.isNull())
			{
				return item->value.isDouble()
					? QString::number(item->value.toDouble())
					: item->value.toString();
			}
			return QString();   //命中工况即止（装配清单逐工况一条）
		}
		return QString();
	}

	mStrengthReportDlg::ImageSlot* mStrengthReportDlg::caseEntrySlotByKey(const QString& key)
	{
		for (ImageSlot& s : _imageSlots)
		{
			if (s.key == key)
				return &s;
		}
		return nullptr;
	}

	QString mStrengthReportDlg::pendingTableEditPrompt() const
	{
		//02 §3.5 未保存守卫：工况文本/表格均写穿配置（逐格即存），恒无未保存态——
		//本函数保留为空实现（守卫挂点），后续若改为批量提交形态在此挂三选弹窗
		return QString();
	}

	void mStrengthReportDlg::switchCurrentCase(const QString& name, bool force)
	{
		if (_exporting)
			return;
		if (!force && name == _currentCase)
			return;
		_currentCase = name;
		//三下拉镜像同步（blockSignals 抑制 activated 递归）
		QComboBox* combos[3] = { _caseComboText, _caseComboTable, _caseComboImage };
		for (QComboBox* cb : combos)
		{
			if (cb == nullptr)
				continue;
			cb->blockSignals(true);
			const int idx = cb->findText(_currentCase);
			if (idx >= 0)
				cb->setCurrentIndex(idx);
			else
				cb->setCurrentText(_currentCase);
			cb->blockSignals(false);
		}
		rebuildCaseScopeUi();     //工况文本区+工况表格区按当前工况重载
		rebuildImageTable();      //页签③行回显按（当前工况,槽）
		refreshTextSlotPreview(); //基础区预览值随 _autoAssembly 触点刷新（不变语义）
	}

	void mStrengthReportDlg::rebuildCaseList()
	{
		//工况清单重建（02 §5 #2：自动段=collectCaseNames+手动段=manual_cases；
		//上限 200 拦截=黄字提示+拒绝追加，NFR2）
		//【docx-report-5fixes FR-E1 三段合成】章序 Q2=A=自动→派生→手动——派生段=
		//collectDerivedCaseNames()（仅已物化派生帧的工况出现，生命周期语义天然满足
		//FR-E1③"未生成不出现"）；与 Collector::buildDataset mergedCaseNames 同构
		//两处实现（O-5：改一处必改另一处，S6 断言两侧一致）；【审计R1 E-03/C-03】
		//派生×手动重名提示判定式两侧一致（下方 dupPairs 与 Collector manualDupWarn
		//同式：n∈派生段∧n∈手动段∧n∉自动段∧n∉derived_excluded），改动须双侧同步
		_caseList.clear();
		const QStringList autoNames = mStrengthReportCollector::collectCaseNames();
		for (const QString& n : autoNames)
			_caseList.append(CaseEntry{ n, CaseSource::Auto });
		QStringList derivedNames = mStrengthReportCollector::collectDerivedCaseNames();
		for (const QString& n : derivedNames)
		{
			if (autoNames.contains(n))
				continue;   //派生 vs 自动重名：清单显示跳过（导出侧 errs 告警，FR-E3）
			_caseList.append(CaseEntry{ n, CaseSource::Derived });
		}
		for (const QString& n : _config.manual_cases)
		{
			//空名/与自动段重名跳过（既有口径）；与派生段重名=两行都显示（T5 首保留
			//仅作用于导出合并——Collector 按清单序保留派生章，界面清单照常双行可辨）
			if (n.isEmpty() || autoNames.contains(n))
				continue;
			_caseList.append(CaseEntry{ n, CaseSource::Manual });
		}
		//【T5 一次性提示】派生 vs 手动重名：清单两行并存可预期，弹一次性提示指引
		//二选一改名（同集合重入防抖——_derivedManualDupPromptKey，防重建链弹窗骚扰）
		//【审计R1 E-03】dupPairs 过滤 derived_excluded——被排除派生×同名手动时重名
		//冲突已被"不导出"语义解决（导出实态=手动章顶替：Collector 剔除先于重名判定
		//O-4），"暂保留派生章"提示此时与实际导出行为相反=不再弹
		QStringList dupPairs;
		for (const QString& n : derivedNames)
		{
			if (_config.derived_excluded.contains(n))
				continue;
			if (_config.manual_cases.contains(n) && !autoNames.contains(n))
				dupPairs.append(n);
		}
		const QString promptKey = dupPairs.join(QStringLiteral("|"));
		//【审计R1 C-04】dupPairs 全空时复位防抖键——重名集合解除（改名/删除）后
		//同一集合再现时可再次提示（否则一次性提示被旧键吞掉，指引面丢失）
		if (promptKey.isEmpty())
			_derivedManualDupPromptKey.clear();
		else if (promptKey != _derivedManualDupPromptKey)
		{
			_derivedManualDupPromptKey = promptKey;
			QMessageBox::information(this, QStringLiteral("工况清单"),
				QStringLiteral("派生工况「%1」与手动工况重名，导出清单暂保留派生工况章。"
					"请改名其中之一：手动工况可在清单点[改名]；派生工况名请在派生工况面板修改。")
					.arg(dupPairs.join(QStringLiteral("、"))));
		}
		//_currentCase 失效回落（清单首项；空清单=清空当前工况+页签②黄字提示由表格区承担）
		bool hasCurrent = false;
		for (const CaseEntry& e : _caseList)
		{
			if (e.name == _currentCase)
			{
				hasCurrent = true;
				break;
			}
		}
		if (!hasCurrent)
			_currentCase = _caseList.isEmpty() ? QString() : _caseList.first().name;
		//清单表行重建（4 列：工况名/来源/操作/不导出——"不导出"仅派生行有勾选框）
		if (_caseListTable != nullptr)
		{
			_caseListTable->setRowCount(0);
			for (int i = 0; i < _caseList.size(); ++i)
			{
				const CaseEntry& e = _caseList.at(i);
				const int row = _caseListTable->rowCount();
				_caseListTable->insertRow(row);
				QTableWidgetItem* nameItem = readOnlyItem(e.name);
				if (e.source == CaseSource::Derived)
				{
					//【docx-report-5fixes FR-E1】派生行视觉区分：浅蓝底+tooltip（与
					//当前工况"▶+浅绿"、default 黄底互斥不混淆；手动行材料浅蓝同族）
					nameItem->setBackground(QColor(0xE8, 0xF1, 0xFB));
					nameItem->setToolTip(QStringLiteral(
						"软件内派生工况（线性叠加/包络/步序列/标量运算生成）——清单中不可改名/删除；"
						"勾选\u201c不导出\u201d可排除其导出章"));
				}
				if (e.name == _currentCase)
				{
					nameItem->setBackground(QColor(0xE8, 0xF4, 0xE8));
					nameItem->setText(QStringLiteral("▶ ") + e.name);
				}
				_caseListTable->setItem(row, 0, nameItem);
				QString sourceText;
				switch (e.source)
				{
				case CaseSource::Manual:
					sourceText = QStringLiteral("手动（可改名/删除）");
					break;
				case CaseSource::Derived:
					sourceText = QStringLiteral("派生（软件内生成）");
					break;
				case CaseSource::Auto:
				default:
					sourceText = QStringLiteral("结果文件");
					break;
				}
				_caseListTable->setItem(row, 1, readOnlyItem(sourceText));
				//操作列：手动工况=改名/删除两钮；自动/派生工况="-"（派生不可删改——
				//FR-E4，其存在由软件工况定义决定）
				if (e.source == CaseSource::Manual)
				{
					auto* ops = new QWidget(_caseListTable);
					auto* opsRow = new QHBoxLayout(ops);
					opsRow->setContentsMargins(0, 0, 0, 0);
					auto* renBtn = new QPushButton(QStringLiteral("改名"), ops);
					auto* delBtn = new QPushButton(QStringLiteral("删除"), ops);
					//【R1-F11/H6】需求编号不漏界面；【R1-F7】删除=数据键保留一个版本周期
					renBtn->setToolTip(QStringLiteral("改名后重开对话框回显新名；录入数据随名迁移"));
					delBtn->setToolTip(QStringLiteral("该工况章不再导出；录入数据暂存项目配置，同名再添加即恢复"));
					opsRow->addWidget(renBtn);
					opsRow->addWidget(delBtn);
					_caseListTable->setCellWidget(row, 2, ops);
					const QString caseName = e.name;
					//【R1-F7/D#5】按按钮所在行的工况名操作（此前槽内取 currentRow——cellWidget
					//按钮点击不更新 currentRow，先选行 A 再点行 B 按钮会误靶 A）
					connect(renBtn, &QPushButton::clicked, this,
						[this, caseName]() { slot_renameManualCase(caseName); });
					connect(delBtn, &QPushButton::clicked, this,
						[this, caseName]() { slot_deleteManualCase(caseName); });
				}
				else
				{
					_caseListTable->setItem(row, 2, readOnlyItem(QStringLiteral("-")));
				}
				//第 4 列"不导出"（FR-E4/Q3=B）：仅派生行放勾选框（勾选写 derived_excluded
				//+save+缺项计数刷新）；自动/手动行显示"-"
				if (e.source == CaseSource::Derived)
				{
					QCheckBox* exclChk = new QCheckBox(_caseListTable);
					exclChk->setToolTip(QStringLiteral(
						"勾选后该派生工况不生成导出章（仅影响导出；不影响清单可见性、文本表格录入与已抓截图）"));
					exclChk->setChecked(_config.derived_excluded.contains(e.name));
					const QString caseName = e.name;
					connect(exclChk, &QCheckBox::toggled, this,
						[this, caseName](bool checked)
						{ slot_derivedExcludeToggled(caseName, checked); });
					_caseListTable->setCellWidget(row, 3, exclChk);
				}
				else
				{
					_caseListTable->setItem(row, 3, readOnlyItem(QStringLiteral("-")));
				}
			}
		}
		//三下拉候选重建（保留当前选择；手动段追加在自动段后）
		QComboBox* combos[3] = { _caseComboText, _caseComboTable, _caseComboImage };
		for (QComboBox* cb : combos)
		{
			if (cb == nullptr)
				continue;
			cb->blockSignals(true);
			cb->clear();
			for (const CaseEntry& e : _caseList)
				cb->addItem(e.name);
			const int idx = cb->findText(_currentCase);
			if (idx >= 0)
				cb->setCurrentIndex(idx);
			else
				cb->setCurrentText(_currentCase);
			cb->blockSignals(false);
		}
	}

	//【工况级 manual 槽补丁 2026-11-18】人工补录行随容器 case_scope 标注隐藏/回显：
	//容器将同叶槽位标注 case_scope（消化期章节归属）时该字段为工况级——录入面=
	//页签①工况文本区按当前工况独立读写，全局行隐藏防"填了不生效"死输入；
	//旧容器（无标注）六行全显（既有全局口径不变）。匹配口径=全局键叶名与
	//case_scope 行绑定叶名同叶（manual_fields.load_type↔case.load_type、
	//manual_fields.constraint_desc↔case.texts.constraint_desc）；仅认标注行
	//（caseScope=true）——键族回退分区不触发隐藏（旧容器语义零变化）。
	//隐藏行数据链保留：collect/echo/装配仍按全局键读写（新容器这些槽不再
	//消费全局值，数据面无害；Tab0 预览对应行随装配值保留为既有现状）
	void mStrengthReportDlg::updateManualEntryScopeUi()
	{
		QSet<QString> caseScopeLeaves;
		for (const TextSlotRow& r : _caseTextSlotRows)
		{
			if (!r.caseScope)
				continue;   //仅消化期标注行触发隐藏（键族回退行不触发）
			caseScopeLeaves.insert(r.bind.section(QLatin1Char('.'), -1));
		}
		const int n = qMin(_manualRowLabels.size(), qMin(_manualRowBinds.size(), _manualCombos.size()));
		for (int i = 0; i < n; ++i)
		{
			const bool caseScoped = caseScopeLeaves.contains(
				_manualRowBinds.at(i).section(QLatin1Char('.'), -1));
			if (QWidget* label = _manualRowLabels.at(i))
				label->setVisible(!caseScoped);
			if (QComboBox* combo = _manualCombos.at(i))
				combo->setVisible(!caseScoped);
		}
	}

	void mStrengthReportDlg::rebuildCaseScopeUi()
	{
		if (_caseTextTable == nullptr)
			return;   //buildTabBasic 未跑（防御；正常构造序不可达）
		rebuildCaseList();
		//——工况文本区（FR-02/05）：行集=case.* 槽 ∪ 四契约键兜底行；
		//取值序=caseTexts 录入（当前工况）＞caseResults 历史录入（Tab2 迁移数据，
		//NFR1 零丢失）＞空（未录）——
		_caseTextGuard = true;
		_caseTextTable->setRowCount(0);
		QList<QPair<QString, QString>> rows;   //（锚点/键名, bind）
		for (const TextSlotRow& r : _caseTextSlotRows)
			rows.append(qMakePair(r.anchor, r.bind));
		for (const QString& key : contractResultKeys())
		{
			bool hasSlot = false;
			for (const TextSlotRow& r : _caseTextSlotRows)
			{
				if (r.bind == key)
				{
					hasSlot = true;
					break;
				}
			}
			if (!hasSlot)
				rows.append(qMakePair(key.section(QLatin1Char('.'), -1), key));
		}
		for (const auto& pr : rows)
		{
			const QString anchor = pr.first;
			const QString bind = pr.second;
			const int row = _caseTextTable->rowCount();
			_caseTextTable->insertRow(row);
			QTableWidgetItem* anchorItem = readOnlyItem(
				bind.startsWith(QStringLiteral("case.results."))
				? bindingKeyDescription(bind)
				: QStringLiteral("「%1」").arg(anchor));
			QString tip = QStringLiteral("绑定键：%1").arg(bind);
			//四契约键兜底行标注（03 §3.1-13）
			bool isFallback = true;
			bool rowKeepBlank = false;   //【BUG-304 口径同步】槽级 keep_blank 行=留空提示
			for (const TextSlotRow& r : _caseTextSlotRows)
			{
				if (r.bind == bind)
				{
					isFallback = false;
					rowKeepBlank = (r.missingPolicy == QStringLiteral("keep_blank"));
					break;
				}
			}
			if (isFallback)
				tip += QStringLiteral("\n（无模板槽位：该行数值仅随导出数据写入报告，界面不回显）");
			anchorItem->setToolTip(tip);
			_caseTextTable->setItem(row, 0, anchorItem);
			//取值三态（【R1-F8/FR-05】录入＞自动＞空）：caseTexts（当前工况）＞
			//caseResults 历史录入（仅 results 四键）＞自动装配值（灰字"自动：x（可覆盖）"）
			//＞空——此前无自动值层，"界面空、导出有值"（导出侧 pick=录入＞自动＞null）
			QString val = _config.caseTexts.value(
				_currentCase + QStringLiteral("|") + bind);
			QString autoVal;
			if (val.isEmpty())
			{
				const QJsonObject legacy = _config.caseResults.value(_currentCase);
				const QJsonValue lv = legacy.value(bind.section(QLatin1Char('.'), -1));
				if (!lv.isNull() && !lv.isUndefined())
					val = entryDisplayText(lv);
			}
			if (val.isEmpty())
				autoVal = caseAutoValueText(_currentCase, bind);
			QTableWidgetItem* valItem = new QTableWidgetItem(
				autoVal.isEmpty() ? val
				: QStringLiteral("自动：%1（可覆盖）").arg(autoVal));
			if (!autoVal.isEmpty())
			{
				valItem->setForeground(QColor(0x80, 0x80, 0x80));   //灰字=自动值非录入
				valItem->setToolTip(QStringLiteral("自动装配值（导出生效）；双击可录入覆盖值，"
					"清空录入=恢复自动值"));
			}
			else
			{
				valItem->setToolTip(isFallback ? tip
					: rowKeepBlank
					? QStringLiteral("留空=导出时留空（按槽级 keep_blank 声明，不写\"-\"不打缺项告警）")
					: QStringLiteral("留空=导出时显示“-”并在汇总中提醒"));
			}
			_caseTextTable->setItem(row, 1, valItem);
		}
		_caseTextGuard = false;

		//——工况表格区（FR-08/09/10）：表格槽选择+按（当前工况,槽）载入矩阵——
		if (_caseTableSlotCombo != nullptr)
		{
			_caseTableSlotCombo->blockSignals(true);
			_caseTableSlotCombo->clear();
			_caseTableSlotCombo->addItems(_caseTableSlotKeys);
			if (_caseTableSlotKeys.isEmpty() || !_caseTableSlotKeys.contains(_caseTableSlotKey))
				_caseTableSlotKey = _caseTableSlotKeys.isEmpty()
				? QString() : _caseTableSlotKeys.first();
			const int sidx = _caseTableSlotCombo->findText(_caseTableSlotKey);
			if (sidx >= 0)
				_caseTableSlotCombo->setCurrentIndex(sidx);
			_caseTableSlotCombo->blockSignals(false);
		}
		else if (_caseTableSlotKeys.isEmpty()
			|| !_caseTableSlotKeys.contains(_caseTableSlotKey))
		{
			_caseTableSlotKey = _caseTableSlotKeys.isEmpty()
				? QString() : _caseTableSlotKeys.first();
		}
		rebuildCaseTableArea();
	}

	void mStrengthReportDlg::rebuildCaseTableArea()
	{
		if (_caseTableView == nullptr)
			return;
		_caseTableGuard = true;
		_caseTableView->setRowCount(0);
		_caseTableView->setColumnCount(1);
		_caseTableTplCells = QJsonArray();   //占位判据随区重建清空（无槽/无工况降级）
		const bool hasSlot = !_caseTableSlotKey.isEmpty();
		const bool hasCase = !_currentCase.isEmpty();
		const int totalCases = _caseList.size();
		if (!hasSlot || !hasCase)
		{
			//占位提示行（旧容器无 case_scope 槽=02 §5 #10"结构未知"降级只读）
			_caseViewTplIdx.clear();   //【两表加删行补丁】降级无映射（写穿走旧路径兜底）
			_caseTableView->insertRow(0);
			QTableWidgetItem* hint = readOnlyItem(!hasCase
				? QStringLiteral("（无工况——请打开结果文件或添加手动工况）")
				: QStringLiteral("（当前规则模板未声明工况表格槽（case_scope）——"
					"请重新消化模板；导出不受影响，既有表格槽按列绑定自动取值）"));
			_caseTableView->setItem(0, 0, hint);
			_caseTableView->setColumnCount(qMax(1, _caseTableView->columnCount()));
			if (_addTableRowBtn != nullptr)
				_addTableRowBtn->setEnabled(false);
			if (_delTableRowBtn != nullptr)
				_delTableRowBtn->setEnabled(false);
			_caseTableGuard = false;
			return;
		}
		//模板结构=rulesDocument 槽级 table_meta（digest _table_facts 直出，FR-08 同构）
		int metaRows = 0;
		int metaCols = 0;
		QStringList headerTexts;
		QJsonArray tplCells;      //【原样复刻补丁】模板全单元格原文（二维，含表头行）
		QStringList vMergeKeys;   //vMerge 键集（"r{行}c{列}"，值 restart/continue）
		QString headerFill;       //模板表头底纹色（空=无底纹→GUI 默认浅灰）
		QList<int> colWidths;     //模板网格列宽原值（空=GUI 等宽默认）
		QJsonObject tableMeta;
		QJsonObject caseSlotObj;   //【表8 工况化 2026-11-19】整槽对象（columns 绑定→自动值列判定）
		if (_rulesDocument.isObject())
		{
			const QJsonArray slotArray = _rulesDocument.object()
				.value(QStringLiteral("slots")).toArray();
			for (const QJsonValue& v : slotArray)
			{
				const QJsonObject s = v.toObject();
				if (s.value(QStringLiteral("kind")).toString() != QStringLiteral("table"))
					continue;
				if (s.value(QStringLiteral("anchor")).toObject()
					.value(QStringLiteral("match")).toString() != _caseTableSlotKey)
					continue;
				tableMeta = s.value(QStringLiteral("table_meta")).toObject();
				caseSlotObj = s;
				break;
			}
		}
		//【表8 工况化】列→绑定键映射（物理格列序；case.results.* 列=自动值列——
		//GUI 灰字预填该工况自动采集值，矩阵格可覆盖，空串=导出引擎列绑定自动取值）
		QMap<int, QString> colBinds;
		{
			const QJsonArray colsArr = caseSlotObj.value(QStringLiteral("columns")).toArray();
			for (const QJsonValue& cv : colsArr)
			{
				const QJsonObject co = cv.toObject();
				colBinds.insert(co.value(QStringLiteral("col")).toInt(-1),
					co.value(QStringLiteral("bind")).toString());
			}
		}
		//【表8 工况化】OLE 格定位（"r{行}c{列}"；GUI 表头对应列 tooltip 占位提示
		//"公式(N)"=编辑禁用面；导出引擎表头行零触及=逐工况原样保留）
		QSet<int> oleHeaderCols;
		{
			const QJsonArray ocArr = tableMeta.value(QStringLiteral("ole_cells")).toArray();
			for (const QJsonValue& ov : ocArr)
			{
				const QString ok = ov.toString();
				const int us = ok.indexOf(QLatin1Char('c'));
				if (ok.startsWith(QStringLiteral("r0")) && us > 2)
					oleHeaderCols.insert(ok.mid(us + 1).toInt());
			}
		}
		metaRows = tableMeta.value(QStringLiteral("rows")).toInt(0);
		metaCols = tableMeta.value(QStringLiteral("cols")).toInt(0);
		const QJsonArray htArr = tableMeta.value(QStringLiteral("header_texts")).toArray();
		for (const QJsonValue& hv : htArr)
			headerTexts << hv.toString();
		//【表8 编辑器列结构重建 2026-11-19·用户实测修正】列语义=表头文字关键字驱动
		//（通用规则、不写死 htsy；禁止按物理位置猜语义）。映射规则：
		//   表头含"材料"                    → 材料名列（materials.name 全局材料清单）
		//   表头含"应力峰值"或"σMax"        → 该工况应力峰值列（case.results.stress_peak）
		//   表头含"剩余系数"                → 剩余系数列（case.results.reserve_factor
		//                                     =该行材料极限÷该工况应力峰值）
		//   其余（含空表头/OLE 公式占位表头） → 行标签/keep_literal（模板原文灰字可编辑）
		//digest 槽 columns 的既有绑定仅作关键字未命中时的回退键来源——表7（工况/载荷
		//表头不命中上述关键字）全列走回退=编辑器行为零变化。
		QMap<int, QString> colRoles;
		for (int c = 0; c < metaCols; ++c)
		{
			const QString ht = headerTexts.value(c);
			QString role;
			if (ht.contains(QStringLiteral("材料")))
				role = QStringLiteral("material");
			else if (ht.contains(QStringLiteral("应力峰值"))
				|| ht.contains(QStringLiteral("σMax"))
				|| ht.contains(QStringLiteral("σmax")))
				role = QStringLiteral("stress_peak");
			else if (ht.contains(QStringLiteral("剩余系数")))
				role = QStringLiteral("reserve_factor");
			if (!role.isEmpty())
				colRoles.insert(c, role);
		}
		//【原样复刻补丁 2026-11-19】模板观感事实：全单元格原文（cell_texts 二维
		//含表头行——GUI 数据行预填模板原文）/vMerge（setSpan 呈现合并形态）/
		//表头底纹色与网格列宽（接近 Word 观感；无=默认样式）
		const QJsonArray ctArr = tableMeta.value(QStringLiteral("cell_texts")).toArray();
		for (const QJsonValue& rv : ctArr)
		{
			QJsonArray rowCells;
			for (const QJsonValue& cv : rv.toArray())
				rowCells.append(cv.toString());
			tplCells.append(rowCells);
		}
		const QStringList vmKeys = tableMeta.value(QStringLiteral("v_merge"))
			.toObject().keys();
		for (const QString& kv : vmKeys)
			vMergeKeys << kv;
		headerFill = tableMeta.value(QStringLiteral("header_fill")).toString();
		const QJsonArray cwArr = tableMeta.value(QStringLiteral("col_widths")).toArray();
		for (const QJsonValue& wv : cwArr)
			colWidths.append(wv.toInt(0));
		//【表格横向合并补丁 2026-11-19】表头行横向跨列结构（digest _table_facts
		//col_span："r{行}c{网格列}"→跨列数，命名风格与 v_merge 同源；老容器无
		//col_span 时回退 grid_span 首行映射——键为纯数字列号）。数据行照旧逐
		//物理网格列逐一渲染可编辑（跨列不落到数据行）；加行续末行样式时新行
		//结构跟随末行同源=逐物理网格列（不克隆表头行跨列）。
		QMap<int, int> headColSpans;   //网格列→跨列数（仅 >1 项）
		{
			QJsonObject csObj = tableMeta.value(QStringLiteral("col_span")).toObject();
			if (csObj.isEmpty())
				csObj = tableMeta.value(QStringLiteral("grid_span")).toObject();
			for (QJsonObject::const_iterator it = csObj.constBegin();
				it != csObj.constEnd(); ++it)
			{
				const int sp = it.value().toInt(1);
				if (sp <= 1)
					continue;   //跨 1 列=无合并
				int gcol = -1;
				if (it.key().startsWith(QStringLiteral("r0c")))
					gcol = it.key().mid(3).toInt();
				else if (!it.key().startsWith(QLatin1Char('r')))
					gcol = it.key().toInt();   //legacy grid_span：纯数字列号键
				if (gcol >= 0 && gcol < metaCols)
					headColSpans.insert(gcol, sp);
			}
		}
		if (metaCols <= 0)
			metaCols = qMax(1, headerTexts.size());
		if (metaRows <= 0)
			metaRows = headerTexts.isEmpty() ? 1 : 1;
		//【槽切换列序修正 2026-11-19·用户实测】列数建立先于表头观感块——原序
		//setColumnWidth（模板网格比例/Interactive 形态）在 columnCount=1 时全部
		//落空（QTableView::setColumnWidth 越界列零生效），槽切换/首建后列宽失真
		//（表8 4 列形等）；移至观感块前=列宽/缩放模式按新槽列数真实生效
		_caseTableView->setColumnCount(metaCols);
		//表头行观感（锁定沿用横向表头只读语义）：加粗+底纹（模板有底纹=模板色，
		//无=浅灰默认），列宽=模板网格比例（取不到=等分默认）
		{
			QHeaderView* hh = _caseTableView->horizontalHeader();
			QFont hf = hh->font();
			hf.setBold(true);
			hh->setFont(hf);
			const bool haveFill = !headerFill.isEmpty() && headerFill != QStringLiteral("auto");
			const QColor hbg = haveFill
				? QColor(QStringLiteral("#") + headerFill) : QColor(0xF2, 0xF2, 0xF2);
			hh->setStyleSheet(QStringLiteral(
				"QHeaderView::section { background: %1; border: 1px solid #D0D0D0; }")
				.arg(hbg.name()));
			//【表头真合并渲染补丁 2026-11-19】合并区段映射+底色随（槽,模板）刷新：
			//表7 col_span={'r0c1':2}→"端面载荷"跨列区段整体绘制；表8 等无合并表=
			//空映射全列默认绘制零变化；底色=模板底纹色/缺省浅灰（与样式表同源）
			if (_caseTableHeaderView != nullptr)
			{
				_caseTableHeaderView->colSpans = headColSpans;
				_caseTableHeaderView->fillColor = hbg;
			}
			if (colWidths.size() == metaCols)
			{
				//按模板网格比例设列宽（Interactive+末列 stretch 补满视口；
				//视口未布局完成（过窄）=退化等分默认，防首帧窄列残留）
				qint64 total = 0;
				for (int w : colWidths)
					total += w;
				const int vw = _caseTableView->viewport()->width();
				if (total > 0 && vw > 200)
				{
					hh->setSectionResizeMode(QHeaderView::Interactive);
					hh->setStretchLastSection(true);
					for (int c = 0; c < metaCols; ++c)
						_caseTableView->setColumnWidth(c,
							qMax(24, int(qreal(vw) * colWidths.at(c) / total)));
				}
				else
				{
					hh->setSectionResizeMode(QHeaderView::Stretch);
					hh->setStretchLastSection(false);
				}
			}
			else
			{
				hh->setSectionResizeMode(QHeaderView::Stretch);
				hh->setStretchLastSection(false);
			}
		}
		//矩阵（当前工况）：caseTables["工况|槽键"]（QJsonDocument(compact) 序列化串）
		QJsonArray matRows;
		QJsonArray matKinds;
		QSet<int> delTplRows;   //【两表加删行补丁 2026-11-19】被用户删除的模板数据行下标
		{                       //（矩阵 "deleted_rows" 键；引擎只读 rows=零消费零影响）
			_caseViewTplIdx.clear();   //视图行↔模板行映射随区重建
			const QString raw = _config.caseTables.value(
				_currentCase + QStringLiteral("|") + _caseTableSlotKey);
			if (!raw.isEmpty())
			{
				const QJsonDocument d = QJsonDocument::fromJson(raw.toUtf8());
				if (d.isObject())
				{
					const QJsonObject mo = d.object();
					matRows = mo.value(QStringLiteral("rows")).toArray();
					matKinds = mo.value(QStringLiteral("kinds")).toArray();
					for (const QJsonValue& dv :
						mo.value(QStringLiteral("deleted_rows")).toArray())
					{
						const int di = dv.toInt(-1);
						if (di >= 0)
							delTplRows.insert(di);
					}
				}
			}
		}
		//展示行数=max(矩阵行数, 模板可见数据行数)（被删模板行不计=删行持久化）
		int tplVisibleCount = 0;
		for (int t = 0; t < metaRows - 1; ++t)
		{
			if (!delTplRows.contains(t))
				++tplVisibleCount;
		}
		const int dataRows = qMax(matRows.size(), tplVisibleCount);
		//【原样复刻补丁】预填占位判据数据源=模板数据行原文（cell_texts[1..]，
		//按视图数据行序对齐；写穿时空占位格落空串=导出自动取值零污染）
		_caseTableTplCells = QJsonArray();
		for (int r = 1; r < tplCells.size(); ++r)
			_caseTableTplCells.append(tplCells.at(r));
		if (!headerTexts.isEmpty())
		{
			//【表头真合并渲染补丁 2026-11-19】表头跨列：观感=真合并（MergedHeaderView
			//按 col_span 把跨列区段整体绘制一次——文字居中区段、区段内无分隔线）；
			//此处逐网格列命名仅作数据面判据——被跨格空串命名（无兜底序号幻影列）
			//保证列角色关键字判定（caseTableColRole）逐物理列独立、被跨格不继承
			//区段文字语义。无 col_span/grid_span 的表=逐列直排（现状零变化）。
			if (!headColSpans.isEmpty())
			{
				QStringList headerLabels;
				int htIdx = 0;
				int c = 0;
				while (c < metaCols && htIdx < headerTexts.size())
				{
					int span = qMax(1, headColSpans.value(c, 1));
					headerLabels << headerTexts.at(htIdx);
					for (int k = 1; k < span && headerLabels.size() < metaCols; ++k)
						headerLabels << QString();   //被跨格覆盖：不命名
					c += span;
					++htIdx;
				}
				while (headerLabels.size() < metaCols)
					headerLabels << QString();   //余列空命名（不出兜底序号幻影列）
				_caseTableView->setHorizontalHeaderLabels(headerLabels);
			}
			else
			{
				_caseTableView->setHorizontalHeaderLabels(headerTexts);
			}
			//【表8 工况化】OLE 表头格占位提示（编辑禁用面：表头行本就只读锁定；
			//导出引擎表头行零触及=OLE 逐工况原样保留声明 T-22）
			for (int oc : oleHeaderCols)
			{
				QTableWidgetItem* h = _caseTableView->horizontalHeaderItem(oc);
				if (h != nullptr)
					h->setToolTip(QStringLiteral("模板此处为公式对象（OLE 内联，占位"
						"\u201c公式(1)\u201d）——表头文字以模板原文呈现，"
						"导出逐工况原样保留，不可编辑"));
			}
		}
		//vMerge 合并形态（restart 格起向下跨 continue 行数；QTableWidget setSpan；
		//表7 无合并=空 v_merge 自然退化零跨）
		QHash<QPair<int, int>, int> vSpans;   //(视图数据行,列)→向下跨行数
		QSet<QPair<int, int>> vSpanned;       //被合并吞掉的格（不建 item）
		const QJsonObject vmObj = tableMeta.value(QStringLiteral("v_merge")).toObject();
		for (const QString& k : vMergeKeys)
		{
			const int us = k.indexOf(QLatin1Char('c'));
			if (us <= 1)
				continue;   //非"r{行}c{列}"形态=跳过
			const int tr = k.mid(1, us - 1).toInt();
			const int tc = k.mid(us + 1).toInt();
			if (tr < 1 || tc < 0 || tc >= metaCols)
				continue;   //表头行合并/越界=不呈现（表头锁定沿用横向表头）
			if (vmObj.value(k).toString() == QStringLiteral("restart"))
			{
				int span = 1;
				for (int dn = tr + 1; dn < tplCells.size(); ++dn)
				{
					//【两表加删行补丁 2026-11-19】被删模板行不计续行（删除合并续行
					//=合并组自然截断，与视图呈现一致）
					if (delTplRows.contains(dn - 1))
						break;
					if (vmObj.value(QStringLiteral("r%1c%2").arg(dn).arg(tc))
						.toString() == QStringLiteral("continue"))
						++span;
					else
						break;
				}
				if (span > 1)
				{
					vSpans.insert(qMakePair(tr - 1, tc), span);
					for (int dn = 1; dn < span; ++dn)
						vSpanned.insert(qMakePair(tr - 1 + dn, tc));
				}
			}
		}
		//【表8 编辑器列结构重建 2026-11-19】列语义生效键：关键字角色→绑定键
		//（未命中关键字的列=既有槽绑定回退——表7 等其它 case_scope 槽零变化）
		auto colBindFor = [&colRoles, &colBinds](int c) -> QString
		{
			const QString role = colRoles.value(c);
			if (role == QStringLiteral("stress_peak"))
				return QStringLiteral("case.results.stress_peak");
			if (role == QStringLiteral("reserve_factor"))
				return QStringLiteral("case.results.reserve_factor");
			if (role == QStringLiteral("material"))
				return QStringLiteral("materials.name");
			return colBinds.value(c);
		};
		//行→材料名清单序（与引擎 materials.name 组分发同源；矩阵录入优先）
		QStringList matNamesAuto;
		{
			QString matNamesErr;
			matNamesAuto = mStrengthReportCollector::collectMaterialNames(matNamesErr).names;
		}
		//材料极限（剩余系数分子）：规则层 automation.material_library → 全局材料
		//录入表 max_stress 兜底；取不到=0（缺边）
		//【两表加删行补丁 2026-11-19】实现上收到 caseTableMaterialLimit 成员
		//（加行默认值/剩余系数联动与区重建同一取数通道，消双真源）
		const QString singleValueNote = (dataRows > 1)
			? QStringLiteral("；当前数据通道为每工况单值，多评估点分级为升级项（各行共享该工况峰值）")
			: QString();
		auto autoReserveForRow = [this](const QString& matName) -> QString
		{
			const QString peakStr = caseAutoValueText(_currentCase,
				QStringLiteral("case.results.stress_peak"));
			const double peak = peakStr.toDouble();
			const double limit = caseTableMaterialLimit(matName);
			if (peak > 0 && limit > 0)
				return QString::number(limit / peak);
			return caseAutoValueText(_currentCase,
				QStringLiteral("case.results.reserve_factor"));
		};
		//【两表加删行补丁 2026-11-19】可见行序→模板数据行下标（跳过被删模板行；
		//自加行=-1）：渲染/vMerge/写穿三方同一映射（_caseViewTplIdx 落成员）
		QList<int> visTpl;
		for (int t = 0; t < metaRows - 1; ++t)
		{
			if (!delTplRows.contains(t))
				visTpl.append(t);
		}
		for (int r = 0; r < dataRows; ++r)
		{
			const int row = _caseTableView->rowCount();
			_caseTableView->insertRow(row);
			const int tplIdx = visTpl.value(r, -1);   //-1=自加行（模板数据行之外的矩阵行）
			_caseViewTplIdx.append(tplIdx);
			const bool added = (tplIdx < 0) || (r < matKinds.size()
				&& matKinds.at(r).toString() == QStringLiteral("added"));
			const QJsonArray tplRow = (tplIdx >= 0 && tplIdx + 1 < tplCells.size())
				? tplCells.at(tplIdx + 1).toArray() : QJsonArray();
			const QJsonArray matCells = (r < matRows.size() && matRows.at(r).isArray())
				? matRows.at(r).toArray() : QJsonArray();
			//该行材料名（剩余系数分子锚点）：材料列矩阵录入值优先，否则材料清单序
			QString rowMaterial;
			for (int mc = 0; mc < metaCols; ++mc)
			{
				if (colRoles.value(mc) != QStringLiteral("material"))
					continue;
				if (mc < matCells.size() && !matCells.at(mc).toString().isEmpty())
					rowMaterial = matCells.at(mc).toString().trimmed();
				break;
			}
			if (rowMaterial.isEmpty())
				rowMaterial = matNamesAuto.value(r);
			for (int c = 0; c < metaCols; ++c)
			{
				if (vSpanned.contains(qMakePair(tplIdx, c)))
					continue;   //合并续格（被上方 restart 格吞并；键=模板行下标）
				QString cellText;
				bool fromMatrix = false;
				if (c < matCells.size())
				{
					cellText = matCells.at(c).toString();
					fromMatrix = !cellText.isEmpty();
				}
				if (!fromMatrix && c < tplRow.size())
					cellText = tplRow.at(c).toString();
				QTableWidgetItem* item = new QTableWidgetItem(cellText);
				//【表8 工况化 2026-11-19】自动值列预填（表头关键字角色生效列）：
				//矩阵无用户值且模板格空→灰字预填自动值（应力峰值=该工况自动采集、
				//剩余系数=该行材料极限÷该工况峰值、材料名=全局材料清单序，录入>自动）；
				//UserRole+1 存自动值文本=写穿判据（文本还原为自动值→矩阵写空串=
				//导出引擎列绑定自动取值，零污染链与模板占位同口径）
				const QString cb = colBindFor(c);
				QString autoText;
				//【两表加删行补丁 2026-11-19】自加行同样吃关键字角色列自动值灰字
				//逻辑（表8 加行=应力峰值/剩余系数/材料名自动链；角色列仅存在于
				//表8 形槽——表7 自加行保持全空=S5 行为零变化）
				if (!fromMatrix && cellText.isEmpty()
					&& (!added || !colRoles.value(c).isEmpty()))
				{
					if (cb.startsWith(QStringLiteral("case.results.")))
						autoText = cb.endsWith(QStringLiteral("reserve_factor"))
							? autoReserveForRow(rowMaterial)
							: caseAutoValueText(_currentCase, cb);
					else if (cb == QStringLiteral("materials.name"))
						autoText = matNamesAuto.value(r);
				}
				if (added)
				{
					item->setBackground(QColor(0xFF, 0xF8, 0xE1));   //自加行浅黄底（Q4=A 续末行观感）
					item->setToolTip(QStringLiteral("自加行（导出续模板末行样式）"));
				}
				else if (!autoText.isEmpty())
				{
					item->setText(cellText = autoText);
					item->setForeground(QColor(0x80, 0x80, 0x80));   //自动值灰字
					item->setData(Qt::UserRole, true);
					item->setData(Qt::UserRole + 1, autoText);
					if (cb.endsWith(QStringLiteral("stress_peak")))
						item->setToolTip(QStringLiteral("自动：该工况应力峰值（结果文件扫描采集）——可覆盖"
							"（编辑后以编辑值为准；还原为自动值=导出走自动采集）") + singleValueNote);
					else if (cb == QStringLiteral("materials.name"))
						item->setToolTip(QStringLiteral("自动：材料清单（全局，第 %1 项，"
							"与导出材料行组分发同序）——可覆盖（编辑后以编辑值为准；"
							"还原为自动值=导出走材料清单）").arg(r + 1));
					else
						item->setToolTip(QStringLiteral("自动：剩余系数=该行材料（%1）极限"
							"÷该工况应力峰值（材料极限=规则层材料库/全局材料表；除零/缺极限"
							"=缺项“-”）——可覆盖（录入>自动；还原为自动值=导出走自动计算）%2")
							.arg(rowMaterial.isEmpty() ? QStringLiteral("未识别") : rowMaterial,
								singleValueNote));
				}
				else if (!fromMatrix && !cellText.isEmpty() && c < tplRow.size()
					&& cellText == tplRow.at(c).toString())
				{
					//模板预填占位格（灰字）：矩阵无用户值=仅展示模板原文；
					//导出时该格自动取值覆盖（写穿落空串，零污染 F3 链）
					item->setForeground(QColor(0x80, 0x80, 0x80));
					item->setData(Qt::UserRole, true);
					item->setToolTip(QStringLiteral(
						"模板预填占位：导出自动取值覆盖；编辑后以编辑值为准"));
				}
				_caseTableView->setItem(row, c, item);
			}
			//行头序号标注自加行
			QTableWidgetItem* vh = new QTableWidgetItem(added
				? QStringLiteral("＋%1").arg(r + 1) : QString::number(r + 1));
			_caseTableView->setVerticalHeaderItem(row, vh);
		}
		//vMerge 合并呈现（全部行建完后统一 setSpan；【两表加删行补丁 2026-11-19】
		//vSpans 键=模板数据行下标→经 visTpl 映射回视图可见行序；起行被删=跳过）
		for (auto it = vSpans.constBegin(); it != vSpans.constEnd(); ++it)
		{
			const int viewRow = visTpl.indexOf(it.key().first);
			if (viewRow >= 0 && viewRow + it.value() <= dataRows)
				_caseTableView->setSpan(viewRow, it.key().second,
					it.value(), 1);
		}
		_caseTableView->verticalHeader()->setVisible(true);
		if (_addTableRowBtn != nullptr)
			_addTableRowBtn->setEnabled(true);
		if (_delTableRowBtn != nullptr)
			_delTableRowBtn->setEnabled(true);
		_caseTableGuard = false;
	}

	//——工况感知专项：清单管理与写穿槽（03 §3.1-8/18）——
	void mStrengthReportDlg::slot_caseComboActivated(const QString& text)
	{
		switchCurrentCase(text.trimmed());
	}

	void mStrengthReportDlg::slot_caseTextItemChanged(QTableWidgetItem* item)
	{
		//工况文本区写穿（FR-05：编辑保存往返；结果四键校验口径=sanitizeEntry 同款——
		//非法红边+文案不落配置，数据落 caseTexts["工况|bind"]）
		if (item == nullptr || _caseTextGuard || _caseTextTable == nullptr)
			return;
		const int row = item->row();
		const int col = item->column();
		if (col != 1 || row < 0 || row >= _caseTextTable->rowCount())
			return;
		QTableWidgetItem* anchorItem = _caseTextTable->item(row, 0);
		if (anchorItem == nullptr || _currentCase.isEmpty())
			return;
		//行锚点列 tooltip 载有绑定键（"绑定键：%1"首段）——写穿键解析依据
		const QString tip = anchorItem->toolTip();
		static const QRegularExpression s_bind(QStringLiteral("^绑定键：([^\\n]+)"));
		const QRegularExpressionMatch m = s_bind.match(tip);
		if (!m.hasMatch())
			return;
		const QString bind = m.captured(1).trimmed();
		//【R1-F8】自动值显示串（"自动：x（可覆盖）"）原样提交=未改——按清空处理
		//（删覆盖回退自动值，02 §5 #12），防把显示串当录入值写穿
		QString text = item->text().trimmed();
		if (!text.isEmpty()
			&& text == QStringLiteral("自动：%1（可覆盖）")
				.arg(caseAutoValueText(_currentCase, bind)))
			text = QString();
		QJsonObject legacy;
		if (bind.startsWith(QStringLiteral("case.results.")))
		{
			//results 四键校验口径（与 Tab2 既有 onCaseResultItemChanged 同款：
			//非负数值/正整数/正数；空=清除录入）
			const QString leaf = bind.section(QLatin1Char('.'), -1);
			QString reason;
			QJsonValue value;
			bool ok = true;
			if (text.isEmpty())
			{
				value = QJsonValue(QJsonValue::Null);
			}
			else if (leaf == QStringLiteral("buckling_mode"))
			{
				static const QRegularExpression re(QStringLiteral("^[0-9]+$"));
				if (!re.match(text).hasMatch() || text.toLongLong() <= 0)
				{
					ok = false;
					reason = QStringLiteral("失稳模态阶次=正整数");
				}
				else
					value = text;
			}
			else
			{
				bool numOk = false;
				const double d = text.toDouble(&numOk);
				if (!numOk || d < 0)
				{
					ok = false;
					reason = QStringLiteral("应为非负数值");
				}
				else
					value = d;
			}
			if (!ok)
			{
				item->setBackground(QColor(0xFF, 0xC8, 0xC8));
				//【R1-F11/H10】错误消息用中文名（此前英文键直出；材料表同场景已有先例）
				const QString leafName = bindingKeyDescription(bind).isEmpty()
					? leaf : bindingKeyDescription(bind);
				_lastEntryError = QStringLiteral("工况「%1」%2：%3（未写入，请修正或清空）")
					.arg(_currentCase, leafName, reason);
				updateEntryMsgLabel();
				return;
			}
			item->setData(Qt::BackgroundRole, QVariant());
			//写 caseTexts（工况感知口径）+镜像 caseResults（Collector 发射面/NFR1 兼容）
			QJsonObject vals = _config.caseResults.value(_currentCase);
			vals.insert(leaf, value);
			_config.caseResults.insert(_currentCase, vals);
			if (_lastEntryError.startsWith(QStringLiteral("工况「%1」").arg(_currentCase)))
				_lastEntryError.clear();
			updateEntryMsgLabel();
			if (value.isNull())
			{
				_config.caseTexts.insert(
					_currentCase + QStringLiteral("|") + bind, QString());
				return;   //空=未录（发射按 null 走缺项策略）
			}
			_config.caseTexts.insert(_currentCase + QStringLiteral("|") + bind, text);
			return;
		}
		//其余 case.* 键：纯文本写穿（空=清除录入）
		item->setData(Qt::BackgroundRole, QVariant());
		_config.caseTexts.insert(_currentCase + QStringLiteral("|") + bind, text);
	}

	QString mStrengthReportDlg::caseTableColRole(int col) const
	{
		//表头关键字→列角色（【表8 编辑器列结构重建 2026-11-19】映射规则同源收口：
		//材料/应力峰值(σMax)/剩余系数；未命中=""=普通格。读当前视图横向表头文字，
		//与 rebuildCaseTableArea 区重建同一判定面——加行默认值/剩余系数联动复用）
		if (_caseTableView == nullptr || col < 0
			|| col >= _caseTableView->columnCount())
			return QString();
		QTableWidgetItem* h = _caseTableView->horizontalHeaderItem(col);
		const QString ht = (h != nullptr) ? h->text() : QString();
		if (ht.contains(QStringLiteral("材料")))
			return QStringLiteral("material");
		if (ht.contains(QStringLiteral("应力峰值"))
			|| ht.contains(QStringLiteral("σMax"))
			|| ht.contains(QStringLiteral("σmax")))
			return QStringLiteral("stress_peak");
		if (ht.contains(QStringLiteral("剩余系数")))
			return QStringLiteral("reserve_factor");
		return QString();
	}

	double mStrengthReportDlg::caseTableMaterialLimit(const QString& matName) const
	{
		//材料极限（剩余系数分子）：规则层 automation.material_library → 全局材料
		//录入表 max_stress 兜底；取不到=0（缺边）——与区重建 lambda 同源（补丁
		//2026-11-19 上收成员，消双真源）
		if (matName.isEmpty())
			return 0.0;
		if (_rulesDocument.isObject())
		{
			const QJsonArray ml = _rulesDocument.object()
				.value(QStringLiteral("automation")).toObject()
				.value(QStringLiteral("material_library")).toArray();
			for (const QJsonValue& mv : ml)
			{
				const QJsonObject mo = mv.toObject();
				if (mo.value(QStringLiteral("name")).toString() != matName)
					continue;
				const QJsonValue lv = mo.value(QStringLiteral("limit_stress"));
				if (lv.isDouble() && lv.toDouble() > 0)
					return lv.toDouble();
			}
		}
		const QJsonValue entered = _config.materialValues.value(matName)
			.value(QStringLiteral("max_stress"));
		if (entered.isDouble() && entered.toDouble() > 0)
			return entered.toDouble();
		return 0.0;
	}

	void mStrengthReportDlg::slot_caseTableItemChanged(QTableWidgetItem* item)
	{
		//工况表格区写穿（FR-09：矩阵 rows[r][c] 物理格序；kinds 跟随行来源）
		if (item == nullptr || _caseTableGuard || _caseTableView == nullptr)
			return;
		if (_caseTableSlotKey.isEmpty() || _currentCase.isEmpty())
			return;
		const int r = item->row();
		const int c = item->column();
		if (r < 0 || c < 0 || c >= _caseTableView->columnCount())
			return;
		//【原样复刻补丁】模板预填占位格被用户改值=摘占位帽（灰字/标记/tooltip
		//还原为普通格；guard 抑制 setData 回发）——此后按用户值写穿
		if (item->data(Qt::UserRole).toBool())
		{
			const QJsonArray tplRow = (r < _caseTableTplCells.size())
				? _caseTableTplCells.at(r).toArray() : QJsonArray();
			const QString tplText = (c < tplRow.size())
				? tplRow.at(c).toString() : QString();
			if (item->text() != tplText)
			{
				_caseTableGuard = true;
				item->setData(Qt::UserRole, false);
				item->setForeground(QBrush());
				item->setToolTip(QString());
				_caseTableGuard = false;
			}
		}
		const int dataRows = _caseTableView->rowCount();
		//【两表加删行补丁 2026-11-19：表8 剩余系数联动】编辑列=材料名/应力峰值
		//（关键字角色）且同行剩余系数格仍处自动态（UserRole+1）→重算自动值
		//（=该行材料极限÷该工况应力峰值；材料格改值即联动换分子，峰值格改值
		//不进联动——峰值格被编辑说明用户接管该格，但同行系数自动态仍跟随）
		{
			const QString editRole = caseTableColRole(c);
			if (editRole == QStringLiteral("material")
				|| editRole == QStringLiteral("stress_peak"))
			{
				int rfCol = -1;
				for (int ci = 0; ci < _caseTableView->columnCount(); ++ci)
				{
					if (caseTableColRole(ci) == QStringLiteral("reserve_factor"))
					{
						rfCol = ci;
						break;
					}
				}
				QTableWidgetItem* rfItem = (rfCol >= 0)
					? _caseTableView->item(r, rfCol) : nullptr;
				if (rfItem != nullptr
					&& !rfItem->data(Qt::UserRole + 1).toString().isEmpty())
				{
					QString rowMat;
					for (int ci = 0; ci < _caseTableView->columnCount(); ++ci)
					{
						if (caseTableColRole(ci) == QStringLiteral("material"))
						{
							QTableWidgetItem* mi = _caseTableView->item(r, ci);
							if (mi != nullptr)
								rowMat = mi->text().trimmed();
							break;
						}
					}
					if (rowMat.isEmpty())
					{
						QString err;
						rowMat = mStrengthReportCollector::collectMaterialNames(err)
							.names.value(r);
					}
					const QString peakStr = caseAutoValueText(_currentCase,
						QStringLiteral("case.results.stress_peak"));
					const double peak = peakStr.toDouble();
					const double limit = caseTableMaterialLimit(rowMat);
					const QString newAuto = (peak > 0 && limit > 0)
						? QString::number(limit / peak)
						: caseAutoValueText(_currentCase,
							QStringLiteral("case.results.reserve_factor"));
					if (!newAuto.isEmpty() && newAuto != rfItem->text())
					{
						_caseTableGuard = true;
						rfItem->setText(newAuto);
						rfItem->setData(Qt::UserRole + 1, newAuto);
						_caseTableGuard = false;
					}
				}
			}
		}
		//重建矩阵（逐格写穿——矩阵行数=当前表行数；kinds：既有 added 保留，其余=template；
		//【原样复刻补丁】模板预填占位格文本仍=模板原文时矩阵落空串=导出自动取值
		//覆盖（零污染 F3 链），编辑后的用户值照写）
		QJsonArray rows;
		QJsonArray kinds;
		QList<bool> addedFlags;
		for (int ri = 0; ri < dataRows; ++ri)
		{
			QTableWidgetItem* vh = _caseTableView->verticalHeaderItem(ri);
			addedFlags.append(vh != nullptr && vh->text().startsWith(QStringLiteral("＋")));
		}
		for (int ri = 0; ri < dataRows; ++ri)
		{
			QJsonArray cells;
			for (int ci = 0; ci < _caseTableView->columnCount(); ++ci)
			{
				QTableWidgetItem* it = _caseTableView->item(ri, ci);
				QString text = (it != nullptr) ? it->text() : QString();
				if (it != nullptr && it->data(Qt::UserRole).toBool())
				{
					//【表8 工况化】自动值占位格：文本=自动值→矩阵写空串（导出引擎
					//列绑定自动取值/自动计算，零污染）；用户改值=覆盖照写（录入>自动）
					const QString autoText = it->data(Qt::UserRole + 1).toString();
					if (!autoText.isEmpty() && text == autoText)
						text = QString();
					const QJsonArray tplRow = (ri < _caseTableTplCells.size())
						? _caseTableTplCells.at(ri).toArray() : QJsonArray();
					const QString tplText = (ci < tplRow.size())
						? tplRow.at(ci).toString() : QString();
					if (text == tplText)
						text = QString();   //占位态=矩阵写空（导出自动取值）
				}
				cells.append(text);
			}
			rows.append(cells);
			kinds.append(addedFlags.at(ri)
				? QStringLiteral("added") : QStringLiteral("template"));
		}
		QJsonObject mat;
		mat.insert(QStringLiteral("rows"), rows);
		mat.insert(QStringLiteral("kinds"), kinds);
		//【两表加删行补丁 2026-11-19】删行持久化：被删模板行下标=模板数据行全集
		//−可见映射（_caseViewTplIdx），随矩阵 "deleted_rows" 键落盘（引擎只读
		//rows=零消费；区重建据此跳过被删模板行=删行跨会话生效）。映射陈旧
		//（区未按当前槽重建）=不落键，回退旧行为
		if (_caseViewTplIdx.size() == dataRows)
		{
			QJsonArray delRows;
			const int tplCount = qMax(0, _caseTableTplCells.size() - 1);
			for (int t = 0; t < tplCount; ++t)
			{
				if (!_caseViewTplIdx.contains(t))
					delRows.append(t);
			}
			mat.insert(QStringLiteral("deleted_rows"), delRows);
		}
		_config.caseTables.insert(_currentCase + QStringLiteral("|") + _caseTableSlotKey,
			QString::fromUtf8(QJsonDocument(mat).toJson(QJsonDocument::Compact)));
	}

	void mStrengthReportDlg::slot_addTableRow()
	{
		//表尾添加行（FR-09：kinds="added"，续末行样式导出 Q4=A）
		//【两表加删行补丁 2026-11-19】行数上限 50 防误操作（模板行+自加行合计；
		//矩阵体积另有引擎侧 MAX_CASES/看门狗兜底）；表8 形槽（表头命中关键字
		//角色列）新行给默认值：行标签列="最大应力"（可改）、材料列=材料清单
		//第一项、应力峰值/剩余系数列=自动值灰字（UserRole+1 判据，还原自动值
		//=矩阵写空=导出自动取值；用户编辑=接管，剩余系数随材料/峰值联动）
		if (_exporting || _caseTableView == nullptr || _caseTableSlotKey.isEmpty()
			|| _currentCase.isEmpty() || _caseTableGuard)
			return;
		if (_caseTableView->rowCount() >= 50)
		{
			QMessageBox::information(this, QStringLiteral("工况表格"),
				QStringLiteral("表格数据行已达上限 50（防误操作防护），无法继续添加。"));
			return;
		}
		const int row = _caseTableView->rowCount();
		//表8 形槽判定（任一列表头命中关键字角色=表8；表7 全不命中=新行全空零变化）
		bool table8Like = false;
		for (int c = 0; c < _caseTableView->columnCount(); ++c)
		{
			if (!caseTableColRole(c).isEmpty())
			{
				table8Like = true;
				break;
			}
		}
		_caseTableGuard = true;
		_caseTableView->insertRow(row);
		for (int c = 0; c < _caseTableView->columnCount(); ++c)
		{
			QTableWidgetItem* item = new QTableWidgetItem(QString());
			item->setBackground(QColor(0xFF, 0xF8, 0xE1));   //自加行浅黄底
			item->setToolTip(QStringLiteral("自加行（导出续模板末行样式）"));
			//表8 形槽默认值（角色列判定与区重建关键字映射同源）
			const QString role = caseTableColRole(c);
			if (role == QStringLiteral("material"))
			{
				QString err;
				const QString mat0 = mStrengthReportCollector::collectMaterialNames(err)
					.names.value(0);
				if (!mat0.isEmpty())
					item->setText(mat0);   //默认材料清单第一项（可改）
			}
			else if (role == QStringLiteral("stress_peak")
				|| role == QStringLiteral("reserve_factor"))
			{
				QString mat0;
				for (int mc = 0; mc < _caseTableView->columnCount(); ++mc)
				{
					if (caseTableColRole(mc) == QStringLiteral("material"))
					{
						QTableWidgetItem* mi = _caseTableView->item(row, mc);
						if (mi != nullptr)
							mat0 = mi->text().trimmed();
						break;
					}
				}
				QString autoText;
				if (role == QStringLiteral("stress_peak"))
				{
					autoText = caseAutoValueText(_currentCase,
						QStringLiteral("case.results.stress_peak"));
				}
				else
				{
					const double peak = caseAutoValueText(_currentCase,
						QStringLiteral("case.results.stress_peak")).toDouble();
					const double limit = caseTableMaterialLimit(mat0);
					autoText = (peak > 0 && limit > 0)
						? QString::number(limit / peak)
						: caseAutoValueText(_currentCase,
							QStringLiteral("case.results.reserve_factor"));
				}
				if (!autoText.isEmpty())
				{
					item->setText(autoText);
					item->setForeground(QColor(0x80, 0x80, 0x80));   //自动值灰字
					item->setData(Qt::UserRole, true);
					item->setData(Qt::UserRole + 1, autoText);
				}
			}
			else if (table8Like && c == 0)
			{
				item->setText(QStringLiteral("最大应力"));   //行标签默认（可改）
			}
			_caseTableView->setItem(row, c, item);
		}
		QTableWidgetItem* vh = new QTableWidgetItem(QStringLiteral("＋%1").arg(row + 1));
		_caseTableView->setVerticalHeaderItem(row, vh);
		_caseViewTplIdx.append(-1);   //自加行=-1（可见行↔模板行映射同步增长，写穿
		                              //deleted_rows 键依赖映射与行数一致）
		_caseTableGuard = false;
		//写穿（新增行落矩阵）
		slot_caseTableItemChanged(_caseTableView->item(row, 0));
	}

	void mStrengthReportDlg::slot_delTableRow()
	{
		//删除所选行（【两表加删行补丁 2026-11-19】模板行与自加行均可删——删行=
		//界面真源，与加行同粒度不另行披露：模板行删除经 deleted_rows 键持久化，
		//自加行删除=矩阵行收缩；导出矩阵行数=可见行数，随删即缩）
		if (_exporting || _caseTableView == nullptr || _caseTableGuard)
			return;
		const int row = _caseTableView->currentRow();
		if (row < 0)
		{
			QMessageBox::information(this, QStringLiteral("工况表格"),
				QStringLiteral("请先选中要删除的行。"));
			return;
		}
		_caseTableGuard = true;
		_caseTableView->removeRow(row);
		if (row < _caseViewTplIdx.size())
			_caseViewTplIdx.removeAt(row);   //可见行→模板行映射同步收缩
		_caseTableGuard = false;
		if (_caseTableView->rowCount() > 0)
			slot_caseTableItemChanged(_caseTableView->item(
				qMin(row, _caseTableView->rowCount() - 1), 0));
		else
			slot_caseTableItemChanged(nullptr);
	}

	//——docx-report-5fixes（FR-A1~A4）：材料表手动材料 CRUD——
	void mStrengthReportDlg::slot_addMaterial()
	{
		//[＋添加材料]（FR-A1：表尾追加+创建即入行内编辑态；重名拦截沿用 manual_cases
		//句式；上限 50=自动+手动合计，对齐表 7/8 上限口径）
		if (_exporting)
			return;
		if (_materialTable == nullptr || _materialRows.size() >= 50)
		{
			QMessageBox::warning(this, QStringLiteral("添加材料"),
				QStringLiteral("材料行数已达上限 50，无法继续添加。"));
			return;
		}
		//默认名"新材料"：与现有材料名（自动+手动全集）冲突则"新材料2"、"新材料3"…
		//递增到可用（同手动工况默认名规则）
		QStringList names;
		for (const MaterialRow& mr : _materialRows)
			names.append(mr.name);
		int n = 1;
		QString name = QStringLiteral("新材料");
		while (names.contains(name))
			name = QStringLiteral("新材料") + QString::number(++n);
		_config.manual_materials.append(name);
		rebuildCaseEntryTables();   //重建落行（_materialRows 含新手动行）
		//【审计R1 C-01/E-04】写后即时落盘（三行模式同 slot_deleteMaterialRow——红线①
		//登记口径"slot_addMaterial 写后即时 save"补实现闭环：默认名直接确认/Esc 退出
		//编辑即关闭向导的旅程不再丢行，与手动工况添加同持久化契约）
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
		//创建即进入行内编辑态（FR-A1①"名称单元格可编辑，落定后进 _materialRows"——
		//手动段尾随=新行即表尾行；编辑落定经 itemChanged→slot_materialNameEdited 落名）
		const int lastRow = _materialTable->rowCount() - 1;
		if (lastRow >= 0 && _materialTable->item(lastRow, 0) != nullptr)
			_materialTable->editItem(_materialTable->item(lastRow, 0));
	}

	void mStrengthReportDlg::slot_deleteMaterialRow()
	{
		//[删除所选行]（FR-A4：仅手动行生效——自动采集行拦截；无确认弹窗，误删同名可
		//恢复；删除=manual_materials 摘除，materialValues 录入值暂存不删——同名重建
		//即恢复，孤儿键口径同手动工况"删除暂存"）
		if (_exporting)
			return;
		if (_materialTable == nullptr)
			return;
		const int row = _materialTable->currentRow();
		if (row < 0 || row >= _materialRows.size())
		{
			QMessageBox::information(this, QStringLiteral("删除材料行"),
				QStringLiteral("请先选中要删除的行。"));
			return;
		}
		const MaterialRow& rowInfo = _materialRows.at(row);
		if (!rowInfo.isManual)
		{
			QMessageBox::information(this, QStringLiteral("删除材料行"),
				QStringLiteral("自动采集的材料行不可删除。"));
			return;
		}
		_config.manual_materials.removeAll(rowInfo.name);   //materialValues 暂存不删
		rebuildCaseEntryTables();   //重建后该材料录入值转"历史录入不匹配"黄字（暂存呈现）
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
	}

	void mStrengthReportDlg::slot_materialNameEdited(QTableWidgetItem* item)
	{
		//材料名列 0 手动行编辑落定=改名链（FR-A2③：改名后旧键值随迁——
		//Config::renameMaterial 单点迁移 manual_materials+materialValues）。
		//落名校验：空名→恢复原名并提示；与现有材料（自动+手动全集）重名→提示不落，
		//名称格恢复原名并重回编辑态（E-08）；撞历史暂存名（materialValues 含该键但
		//无行，C-05）→确认后覆盖或回编辑态；合法→迁移+重建+落盘（C-02：迁移/重建/
		//落盘队列化到 itemChanged 派发栈外）
		if (item == nullptr || _materialTable == nullptr)
			return;
		const int row = item->row();
		if (row < 0 || row >= _materialRows.size() || !_materialRows.at(row).isManual)
			return;
		const QString oldName = _materialRows.at(row).name;
		const QString name = item->text().trimmed();
		if (name == oldName)
			return;   //未变（含空格归一后同名）——零操作
		const auto revertItem = [this, item, oldName]()
		{
			_buildingCaseTables = true;
			item->setText(oldName);   //恢复原名（抑制 itemChanged 递归）
			_buildingCaseTables = false;
		};
		if (name.isEmpty())
		{
			revertItem();
			_lastEntryError = QStringLiteral("材料名不能为空（已恢复原名）");
			updateEntryMsgLabel();
			return;
		}
		//重名校验集=自动+手动全集（不含自身——改名到自身已由上方同名短路）
		QStringList allNames;
		for (const MaterialRow& mr : _materialRows)
		{
			if (mr.name != oldName)
				allNames.append(mr.name);
		}
		if (allNames.contains(name))
		{
			revertItem();
			QMessageBox::warning(this, QStringLiteral("材料改名"),
				QStringLiteral("材料名与现有材料重名：") + name);
			//【审计R1 E-08】警告关闭后名称格重回编辑态（02 §3.1 步骤 5 承诺；同
			//slot_addMaterial 创建即编辑形态）——模态警告的嵌套事件循环已收编辑器，
			//重开编辑免二次双击（行集未重建，row 仍有效）
			if (row < _materialTable->rowCount() && _materialTable->item(row, 0) != nullptr)
				_materialTable->editItem(_materialTable->item(row, 0));
			return;
		}
		//【审计R1 C-05】重名校验集扩展含 materialValues 历史暂存键（被删材料的录入值
		//暂存——无行不入选上方行集校验）：改名撞历史暂存名时 renameMaterial 的
		//materialValues.insert(newName,…) 会静默覆盖暂存值（FR-A4"删除后暂存、同名
		//再添加即恢复"承诺在改名路径被绕过）——命中走确认而非静默覆盖
		if (_config.materialValues.contains(name))
		{
			revertItem();
			//【审计R2 R2-C-02】文案中性化：materialValues 键除"被删材料暂存值"外，
			//亦含"卸载后自动材料不进行集"的遗留录入值（低频防御角落）——统一表述
			//"同名录入值"，避免把后者误称"暂存值"
			const QMessageBox::StandardButton choice = QMessageBox::question(this,
				QStringLiteral("材料改名"),
				QStringLiteral("材料名「%1」已存在同名录入值，改名将覆盖该录入值。是否继续？")
					.arg(name),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
			if (choice != QMessageBox::Yes)
			{
				//No=留在编辑态不落（不写配置；重开编辑免二次双击，可改名或 Esc 放弃）
				if (row < _materialTable->rowCount()
					&& _materialTable->item(row, 0) != nullptr)
					_materialTable->editItem(_materialTable->item(row, 0));
				return;
			}
			//Yes=按现实现覆盖（旧名值随迁 materialValues[newName]，暂存值让位）
		}
		//【审计R1 C-02】改名落定链在 QTableWidget::itemChanged 派发栈内——整表重建
		//（rebuildCaseEntryTables→setRowCount(0)）会同步 delete 正在派发本次
		//itemChanged 的 QTableWidgetItem（Qt 派发链槽返回后仍使用该指针=悬垂访问
		//风险）。迁移+重建+落盘整体队列化到事件循环（QTimer::singleShot(0) 为本文件
		//既有模式），派发栈内仅做校验/revertItem（setText+抑制旗标=无删除性重建，安全）
		QTimer::singleShot(0, this, [this, oldName, name]()
		{
			_config.renameMaterial(oldName, name);
			rebuildCaseEntryTables();   //重建=行集/verdict/失配提示同步刷新
			QString saveErr;
			if (!_config.save(saveErr) && !saveErr.isEmpty())
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(saveErr), true);
		});
	}

	void mStrengthReportDlg::slot_derivedExcludeToggled(const QString& caseName, bool checked)
	{
		//清单第 4 列"不导出"勾选（FR-E4/Q3=B）：写 derived_excluded+即时落盘
		//（:3653-3656 专用 slot 直写+save 先例——红线①登记自证：本键不进
		//collectUiToConfig 任何重建/清洗分支）+缺项计数/状态行刷新（被排除派生行
		//不参与计数——countMissingItems 单点判据，四处消费面自动同口径）
		if (_exporting || caseName.isEmpty())
			return;
		if (checked && !_config.derived_excluded.contains(caseName))
			_config.derived_excluded.append(caseName);
		else if (!checked)
			_config.derived_excluded.removeAll(caseName);
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
		refreshMissingStatusLine();
	}

	void mStrengthReportDlg::slot_addManualCase()
	{
		//手动工况追加（FR-01①：清单尾追加+即改可编辑名；上限 200 拦截 NFR2）
		if (_exporting)
			return;
		const int total = _caseList.size() + 1;
		if (total > 200)
		{
			QMessageBox::warning(this, QStringLiteral("工况清单"),
				QStringLiteral("工况总数已达上限 200（含自动/派生/手动工况），无法继续添加。"));
			return;
		}
		//【R1-F5/Q3】默认建议名"工况N"：N 从"清单长度+1"起试，与既有任一工况名
		//（自动+派生+手动——【docx-report-5fixes】重名校验集含派生名：_caseList 三段
		//合成后全集遍历天然覆盖）重名则 N 递增直到可用；名称在对话框内可改（Q3=默认编号可改名）
		QStringList names;
		for (const CaseEntry& e : _caseList)
			names.append(e.name);
		int n = _caseList.size() + 1;
		QString name = QStringLiteral("工况") + QString::number(n);
		while (names.contains(name))
			name = QStringLiteral("工况") + QString::number(++n);
		bool ok = false;
		name = QInputDialog::getText(this, QStringLiteral("添加手动工况"),
			QStringLiteral("工况名（导出章标题=章号+工况名+校核）："), QLineEdit::Normal,
			name, &ok);
		name = name.trimmed();
		if (!ok || name.isEmpty())
			return;
		if (names.contains(name))
		{
			QMessageBox::warning(this, QStringLiteral("添加手动工况"),
				QStringLiteral("工况名与现有工况重名：") + name);
			return;
		}
		_config.manual_cases.append(name);
		_currentCase = name;
		collectUiToConfig();   //三区当前工况回写（再由 rebuildCaseList 重建清单）
		rebuildCaseScopeUi();
		rebuildImageTable();
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
	}

	void mStrengthReportDlg::slot_renameManualCase(const QString& caseName)
	{
		//手动工况改名（FR-01②：改名后重开回显新名；录入数据随名迁移——
		//caseTexts/caseTables/caseResults/imagePaths/slotMappings 的"工况|"/"|case|工况"
		//键一并改写）。【R1-F7/D#5】按按钮所在行捕获名定位（兜底 currentRow）；【R1-F7/D#7】
		//caseResults 一并迁移（此前漏迁=旧名孤儿误报"历史录入不匹配"+同名重建假复活）
		if (_exporting)
			return;
		int row = -1;
		if (!caseName.isEmpty())
		{
			for (int i = 0; i < _caseList.size(); ++i)
			{
				if (_caseList.at(i).name == caseName)
				{
					row = i;
					break;
				}
			}
		}
		if (row < 0 && _caseListTable != nullptr)
			row = _caseListTable->currentRow();   //兜底：无参调用形态
		if (row < 0 || row >= _caseList.size()
			|| _caseList.at(row).source != CaseSource::Manual)
		{
			QMessageBox::information(this, QStringLiteral("工况清单"),
				QStringLiteral("请先选中一个手动工况（自动工况不可改名）。"));
			return;
		}
		const QString oldName = _caseList.at(row).name;
		bool ok = false;
		QString name = QInputDialog::getText(this, QStringLiteral("手动工况改名"),
			QStringLiteral("新工况名："), QLineEdit::Normal, oldName, &ok);
		name = name.trimmed();
		if (!ok || name.isEmpty() || name == oldName)
			return;
		QStringList names;
		for (const CaseEntry& e : _caseList)
			if (e.name != oldName)
				names.append(e.name);
		if (names.contains(name))
		{
			QMessageBox::warning(this, QStringLiteral("手动工况改名"),
				QStringLiteral("工况名与现有工况重名：") + name);
			return;
		}
		//录入数据随名迁移（【补丁 2026-11-19：工况改名状态迁移统一】原内联五段循环
		//（caseTexts/caseTables/caseResults/imagePaths/slotMappings）收拢单点
		//Config::renameCase——子图键"<槽>#<序>|case|<工况>"、slotFrameMap legacy 键
		//一并覆盖；新增按工况名键控状态只登记 Config::renameCase，勿在此处加散段）
		_config.renameCase(oldName, name);
		_currentCase = name;
		collectUiToConfig();
		rebuildCaseScopeUi();
		rebuildImageTable();
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
	}

	void mStrengthReportDlg::slot_deleteManualCase(const QString& caseName)
	{
		//手动工况删除（FR-01③；项目隔离=切项目后清单互不污染 D-12）。
		//【R1-F7/D#6/02 §5 #3】删除=出清单不再导出，数据键保留一个版本周期（防误删、
		//同名再添加即复活；孤儿键留待大版本清理）——此前即刻物理删除，与 02 FR-01③
		//"同名重建可恢复"承诺相反。【R1-F7/D#5】按按钮所在行捕获名定位
		if (_exporting)
			return;
		int row = -1;
		if (!caseName.isEmpty())
		{
			for (int i = 0; i < _caseList.size(); ++i)
			{
				if (_caseList.at(i).name == caseName)
				{
					row = i;
					break;
				}
			}
		}
		if (row < 0 && _caseListTable != nullptr)
			row = _caseListTable->currentRow();   //兜底：无参调用形态
		if (row < 0 || row >= _caseList.size()
			|| _caseList.at(row).source != CaseSource::Manual)
		{
			QMessageBox::information(this, QStringLiteral("工况清单"),
				QStringLiteral("请先选中一个手动工况（自动工况不可删除）。"));
			return;
		}
		const QString name = _caseList.at(row).name;
		if (QMessageBox::question(this, QStringLiteral("删除手动工况"),
			QStringLiteral("确认删除手动工况「%1」？该工况章将不再导出；其录入数据（文本/表格/"
				"截图记录/对应设置）暂存项目配置，同名再添加即恢复。")
			.arg(name)) != QMessageBox::Yes)
			return;
		_config.manual_cases.removeAll(name);   //仅出清单（数据键保留一个版本周期，02 §5 #3）
		collectUiToConfig();
		rebuildCaseScopeUi();
		rebuildImageTable();
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
	}

	void mStrengthReportDlg::refreshTextSlotPreview()
	{
		if (_textSlotPreview == nullptr)
			return;
		//T1：说明列=字典人话+当前值（未知键显示键名原文，不静默失实）；
		//绑定键移行级 tooltip；CB-15 ⚠ 语义保留（manual_fields 空值行首标）
		_textSlotPreview->setRowCount(0);
		for (const TextSlotRow& rowInfo : _textSlotRows)
		{
			const bool manualBind = rowInfo.bind.startsWith(QStringLiteral("manual_fields."));
			//【改版模板适配批 2026-11-19】keep_blank 槽缺项显示口径=空（不写
			//"-"/"未填写"、不打 ⚠——与引擎导出留空语义一致）
			const bool keepBlank =
				rowInfo.missingPolicy == QStringLiteral("keep_blank");
			const QString desc = bindingKeyDescription(rowInfo.bind);
			const QString val = textSlotCurrentValue(rowInfo.bind);
			//无当前值：人工键标"未填写"（⚠ 同语义），自动键标"-"（与自动采集区 A-08 同口径）
			const QString showVal = val.isEmpty()
				? (keepBlank ? QString()
				   : manualBind ? QStringLiteral("未填写") : QStringLiteral("-"))
				: val;
			const QString text = (manualBind && val.isEmpty() && !keepBlank
					? QStringLiteral("⚠ ") : QString())
				+ (desc.isEmpty() ? rowInfo.bind : desc)
				+ QStringLiteral("＝") + showVal;
			const int row = _textSlotPreview->rowCount();
			_textSlotPreview->insertRow(row);
			QTableWidgetItem* anchorItem = readOnlyItem(
				QStringLiteral("「%1」").arg(rowInfo.anchor));
			anchorItem->setToolTip(QStringLiteral("绑定键：%1").arg(rowInfo.bind));
			_textSlotPreview->setItem(row, 0, anchorItem);
			QTableWidgetItem* bindItem = readOnlyItem(text);
			bindItem->setToolTip(QStringLiteral("绑定键：%1").arg(rowInfo.bind));
			_textSlotPreview->setItem(row, 1, bindItem);
		}
		fitTextTableHeight(_textSlotPreview);   //文本表高度自伸缩（随行数收缩/280 封顶出滚动条）
	}

	void mStrengthReportDlg::applyLoadState(const QString& statusHtml)
	{
		_statusLabel->setText(statusHtml);
		//CB-04：校验进行中一律禁用导出（Loaded 态可能是上一容器的陈旧态）；
		//PA-02：装配未就绪（S1 进行中/会话未建）同样禁用（R3-13 反向互斥补全）。
		//R3P-01：使能刷新单点化——统一经 updateAutoPreviewUi（本函数不再直置 _exportBtn）
		updateAutoPreviewUi();   //三期批次 A：Tab0 主按钮/底部导出钮随加载态/probe 正交刷新
	}

	void mStrengthReportDlg::refreshCollectedData()
	{
		if (_nodeCountEdit == nullptr)
			return;
		//页签①自动采集（FR-42 只读通道；A-08：不可用→"-"+消息区记录，不静默填错）
		QString statsErr;
		const QJsonObject stats = mStrengthReportCollector::collectModelStats(
			_softwareNameEdit->text(), statsErr);
		const int nodeCount = stats.value(QStringLiteral("node_count")).toInt(-1);
		const int elementCount = stats.value(QStringLiteral("element_count")).toInt(-1);
		_nodeCountEdit->setText(nodeCount >= 0 ? QString::number(nodeCount) : QStringLiteral("-"));
		_elementCountEdit->setText(elementCount >= 0 ? QString::number(elementCount) : QStringLiteral("-"));

		//页签②两组录入面行重建（二期批次 B：工况结果表+材料表，行=采集自动、
		//回显按名匹配的历史录入+失配黄字提示）
		rebuildCaseEntryTables();
		//【工况感知 03 §3.1-16】工况清单重建（自动段+派生段+手动段；
		//_currentCase 失效回落清单首项）+工况作用域框架刷新
		//（页签①工况文本区+页签②工况表格区按当前工况重载）
		rebuildCaseScopeUi();
		//NFR2：200 上限黄字提示（拦截面在 slot_addManualCase；此处提示手编配置超限场景）
		//【docx-report-5fixes O-3 采纳】判据改 _caseList.size()（与 slot_addManualCase
		//同源，三段化后天然含派生段——原"自动+手动"判据漏派生段）+文案补含派生工况
		if (_caseList.size() > 200)
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]工况总数（自动+派生+手动）超过上限 200，超出部分导出时将被拒绝，"
					"请精简工况清单"), true);
		}
		_modelSwitchHint->hide();
		refreshManualCandidates();   //本轮：模型候选随数据装载/刷新触点重填（与 autoForm 采集同触点）
		refreshTextSlotPreview();    //T1：文本槽预览当前值随采集刷新（model_stats 回显值触点）
	}

	//人工补录区 6 下拉候选重填（本轮）：items=模型精确候选（能取到的字段）+内置通用词表
	//（兜底），editable 手输值天然不受限。对话框单例复用（showInstance 不重建）+模型切换
	//（refreshCollectedData 触点）均经此重入重填，防旧模型候选残留；重建前保存当前录入值
	//（含配置回填值/用户手输值），重填后 setCurrentText 恢复——不在候选中也正常显示
	void mStrengthReportDlg::refreshManualCandidates()
	{
		if (_manualCombos.isEmpty())
			return;   //buildTabBasic 未跑（防御；正常构造序不可达）
		//字段序=约束形式/加载形式/载荷类型/计算方法/单元类型/对象名（与 _manualCombos 一致）
		QStringList modelElementTypes;   //单元类型：模型当前帧实际出现的类型字面
		QStringList modelObjectNames;    //对象名：后处理数据名+部件名清单
		modelElementTypes = collectModelElementTypes();   // X1 件2：恒空表（见函数注）
		modelObjectNames = collectModelObjectNames();
		const QList<QStringList> modelCandidates
		{
			QStringList(),          //约束形式：模型边界实体名为技术 ID 非报告措辞——仅通用词表
			QStringList(),          //加载形式：同上——仅通用词表
			QStringList(),          //载荷类型：无模型通道——仅通用词表
			QStringList(),          //计算方法：无模型通道——仅通用词表
			modelElementTypes,      //单元类型：模型精确候选在前（FR-311 同源字面）
			modelObjectNames        //对象名：不给通用表（纯手输+模型名候选，D-24②）
		};
		const QList<const QStringList*> genericCandidates
		{
			&genericConstraintDescs(), &genericLoadCaseDescs(), &genericLoadTypes(),
			&genericCalcMethods(), &genericElementTypes(), nullptr   //对象名：通用表=空
		};
		for (int i = 0; i < _manualCombos.size(); ++i)
		{
			QComboBox* combo = _manualCombos.at(i);
			if (combo == nullptr)
				continue;
			const QString current = combo->currentText();   //保存当前录入值（重入防丢）
			combo->clear();
			QStringList items;
			for (const QString& name : modelCandidates.at(i))
			{
				if (!items.contains(name))
					items.append(name);
			}
			if (genericCandidates.at(i) != nullptr)
			{
				for (const QString& name : *genericCandidates.at(i))
				{
					if (!items.contains(name))
						items.append(name);
				}
			}
			combo->addItems(items);
			combo->setCurrentText(current);   //回填值不在候选中也正常显示（editable 语义）
		}
	}

	void mStrengthReportDlg::rebuildCaseEntryTables()
	{
		if (_materialTable == nullptr)
			return;
		_buildingCaseTables = true;

		//【工况感知 03 §3.1-17】工况结果表重建段移除（录入面迁 Tab1 工况文本区，
		//switchCurrentCase/rebuildCaseScopeUi 承担；caseResults 数据零迁移零丢失——
		//工况文本区取值序含 caseResults 历史录入回显，NFR1）；材料表段保留原样

		//材料表：行=collectMaterialNames（D3-2 定序发射同一实现）；"default"行黄字
		//标注（C-4①：黄底+tooltip——来源信息入 tooltip 不占列，表8 编辑器列结构
		//重建 2026-11-19 删"来源"列）
		QString matErr;
		const mStrengthReportCollector::MaterialList mats =
			mStrengthReportCollector::collectMaterialNames(matErr);
		_materialRows.clear();
		_materialTable->setRowCount(0);
		for (const QString& name : mats.names)
		{
			MaterialRow rowInfo;
			rowInfo.name = name;
			rowInfo.source = mats.source;
			rowInfo.isDefault = (name == QStringLiteral("default"));
			_materialRows.append(rowInfo);
			const int row = _materialTable->rowCount();
			_materialTable->insertRow(row);
			QTableWidgetItem* nameItem = readOnlyItem(name);
			nameItem->setToolTip(QStringLiteral("材料行集来源：%1（自动采集，不可编辑）")
				.arg(mats.source));
			if (rowInfo.isDefault)
			{
				//C-4①：显著标注（黄底+tooltip）
				nameItem->setBackground(QColor(0xFF, 0xF2, 0xCC));
				const QString tip = QStringLiteral("结果文件的默认材料名（无材料信息部件统一使用该默认名，非真实材料）");
				nameItem->setToolTip(tip);
			}
			_materialTable->setItem(row, 0, nameItem);
			const QJsonObject vals = _config.materialValues.value(name);
			QTableWidgetItem* maxItem = new QTableWidgetItem(
				entryDisplayText(vals.value(QStringLiteral("max_stress"))));
			//【全局数据源表正名补丁 2026-11-19】"最大应力"→"强度极限"（列头
			//同步正名；键=materials.max_stress 既有存储零迁移）
			maxItem->setToolTip(QStringLiteral("强度极限（非负数值，MPa；留空=导出时显示“-”并在汇总中提醒）"));
			_materialTable->setItem(row, 1, maxItem);
			//三期批次 B（FR-324）：剩余系数自动值预填（录入优先；保守侧=limit÷全工况最大峰值）
			const QJsonValue enteredRf = vals.value(QStringLiteral("reserve_factor"));
			const bool hasEnteredRf = !enteredRf.isNull() && !enteredRf.isUndefined();
			const AutoValue autoRf = _assemblyReady
				? _autoAssembly.materialReserves.value(name) : AutoValue();
			//PA-06：自动值空值判定 isNull()+isUndefined() 双判（同工况表格子同口径）
			const bool hasAutoRf = !autoRf.value.isNull() && !autoRf.value.isUndefined();
			QTableWidgetItem* rfItem = new QTableWidgetItem(hasEnteredRf
				? entryDisplayText(enteredRf)
				: (hasAutoRf ? entryDisplayText(autoRf.value) : QString()));
			rfItem->setToolTip(QStringLiteral("参考剩余系数（正数，自动计算=材料库极限÷全工况"
				"最大应力峰值；可覆盖，修改后转为录入值并保存；留空=导出时显示“-”并在汇总中提醒）"));
			if (!hasEnteredRf && hasAutoRf)
			{
				rfItem->setBackground(QColor(0xFF, 0xF8, 0xE1));
				rfItem->setToolTip(QStringLiteral("自动计算（材料库极限÷全工况最大应力峰值，"
					"偏保守；修改后转为录入值并保存）")
					+ (autoRf.warn.isEmpty() ? QString()
						: QStringLiteral("；%1").arg(autoRf.warn)));
			}
			_materialTable->setItem(row, 2, rfItem);
		}
		//【docx-report-5fixes FR-A1】手动材料段（manual_materials 尾随，空名/重名跳过
		//——与 Collector buildDataset materials 合并口同构）：浅蓝底+tooltip；名称格
		//可编辑（双击改名走 renameMaterial 迁移链）；整表清零重灌的既有重建方式保留，
		//手动行因落配置而在重建后存活（FR-A4② 同名重建恢复的数据面）
		for (const QString& name : _config.manual_materials)
		{
			if (name.isEmpty() || mats.names.contains(name))
				continue;
			bool already = false;
			for (const MaterialRow& mr : _materialRows)
			{
				if (mr.name == name)
				{
					already = true;
					break;
				}
			}
			if (already)
				continue;
			MaterialRow rowInfo;
			rowInfo.name = name;
			rowInfo.source = QStringLiteral("手动添加");
			rowInfo.isManual = true;
			_materialRows.append(rowInfo);
			const int row = _materialTable->rowCount();
			_materialTable->insertRow(row);
			QTableWidgetItem* nameItem = new QTableWidgetItem(name);
			nameItem->setBackground(QColor(0xE8, 0xF1, 0xFB));
			nameItem->setToolTip(QStringLiteral(
				"手动添加材料（可改名/删除；删除后录入值暂存，同名再添加即恢复；"
				"强度极限为用户录入，未自动采集）"));
			_materialTable->setItem(row, 0, nameItem);
			const QJsonObject vals = _config.materialValues.value(name);
			QTableWidgetItem* maxItem = new QTableWidgetItem(
				entryDisplayText(vals.value(QStringLiteral("max_stress"))));
			maxItem->setToolTip(QStringLiteral("强度极限（非负数值，MPa；留空=导出时显示“-”并在汇总中提醒）"));
			_materialTable->setItem(row, 1, maxItem);
			QTableWidgetItem* rfItem = new QTableWidgetItem(
				entryDisplayText(vals.value(QStringLiteral("reserve_factor"))));
			rfItem->setToolTip(QStringLiteral("参考剩余系数（正数，可录入覆盖；留空=导出时显示“-”并在汇总中提醒）"));
			_materialTable->setItem(row, 2, rfItem);
		}

		_buildingCaseTables = false;
		_lastEntryError.clear();
		updateEntryMsgLabel();
		updateVerdictLabel();
	}

	//【工况感知 03 §3.1-18】onCaseResultItemChanged 移除（Tab2 工况结果表录入校验
	//逻辑迁入工况文本区 slot_caseTextItemChanged，四键校验口径=sanitizeEntry 同款，
	//数据仍落 cfg.caseResults[工况名]+caseTexts 写穿——NFR1）

	void mStrengthReportDlg::onMaterialValueItemChanged(QTableWidgetItem* item)
	{
		if (item == nullptr || _buildingCaseTables || _materialTable == nullptr)
			return;
		//【docx-report-5fixes FR-A2】列 0（材料名）手动行编辑=改名链（自动行名格只读
		//不触发本信号）；列 1/2 校验链零改动复用（既有非负数值/正数两档）
		if (item->column() == 0)
		{
			slot_materialNameEdited(item);
			return;
		}
		if (item->column() != 1 && item->column() != 2)   //材料名列只读（防御；来源列已删）
			return;
		QTableWidgetItem* nameItem = _materialTable->item(item->row(), 0);
		if (item->row() < 0 || item->row() >= _materialRows.size() || nameItem == nullptr)
			return;
		const QString matName = _materialRows.at(item->row()).name;
		const QString key = item->column() == 1
			? QStringLiteral("max_stress") : QStringLiteral("reserve_factor");
		const QString colName = item->column() == 1
			? QStringLiteral("强度极限") : QStringLiteral("参考剩余系数");
		QJsonValue value;
		QString reason;
		if (parseEntryValue(item->text().trimmed(),
			item->column() == 1 ? NonNegativeNumber : PositiveNumber, value, reason))
		{
			item->setData(Qt::BackgroundRole, QVariant());
			QJsonObject vals = _config.materialValues.value(matName);
			vals.insert(key, value);
			_config.materialValues.insert(matName, vals);
			if (_lastEntryError.startsWith(QStringLiteral("材料「%1」").arg(matName)))
				_lastEntryError.clear();
			if (key == QStringLiteral("reserve_factor"))
				updateVerdictLabel();   //推导行实时刷新（08 §3.1）
		}
		else
		{
			item->setBackground(QColor(0xFF, 0xC8, 0xC8));
			_lastEntryError = QStringLiteral("材料「%1」%2：%3（未写入，请修正或清空）")
				.arg(matName, colName, reason);
		}
		updateEntryMsgLabel();
	}

	void mStrengthReportDlg::updateVerdictLabel()
	{
		if (_verdictLabel == nullptr)
			return;
		//D2-2/C-2 材料级 min 口径（08 §2.3）：全部已录材料级 reserve_factor 最小值
		//≥1.0→满足；任一<1.0→不满足；无录入→结论句按缺项文案。三态实时刷新。
		//三期批次 B（FR-326）：自动剩余系数随录入缺席处并入推导（材料级 min 口径不变，
		//verdict 链零改动——12 §2.2 #7"数据源随 §2.3 扩展"）
		bool has = false;
		double minRf = 0.0;
		for (const MaterialRow& rowInfo : _materialRows)
		{
			QJsonValue rf = _config.materialValues.value(rowInfo.name)
				.value(QStringLiteral("reserve_factor"));
			if (rf.isNull() || rf.isUndefined())
			{
				const AutoValue autoRf = _assemblyReady
					? _autoAssembly.materialReserves.value(rowInfo.name) : AutoValue();
				if (!autoRf.value.isNull())
					rf = autoRf.value;
			}
			if (rf.isDouble())
			{
				const double d = rf.toDouble();
				if (!has || d < minRf)
				{
					minRf = d;
					has = true;
				}
			}
		}
		if (!has)
		{
			_verdictLabel->setText(QStringLiteral(
				"<span style='color:#B8860B;'>结论判定: 自动（最小剩余系数≥1.0→满足）——"
				"当前无剩余系数录入/自动值，结论句将注明无数据</span>"));
		}
		else if (minRf >= 1.0)
		{
			_verdictLabel->setText(QStringLiteral(
				"<span style='color:#008000;'>结论判定: 自动（最小剩余系数≥1.0→满足）"
				"　当前判定=满足（最小值 %1）</span>").arg(entryDisplayText(minRf)));
		}
		else
		{
			_verdictLabel->setText(QStringLiteral(
				"<span style='color:#C00000;'>结论判定: 自动（最小剩余系数≥1.0→满足）"
				"　当前判定=不满足（最小值 %1）</span>").arg(entryDisplayText(minRf)));
		}
	}

	void mStrengthReportDlg::updateEntryMsgLabel()
	{
		if (_entryMsgLabel == nullptr)
			return;
		//三源优先级：录入校验错误（红）>历史录入失配（黄，08 §2.3）>E2.2 清洗计数（黄）
		if (!_lastEntryError.isEmpty())
		{
			_entryMsgLabel->setText(QStringLiteral("<span style='color:#C00000;'>录入检查：%1</span>")
				.arg(_lastEntryError));
			_entryMsgLabel->show();
			return;
		}
		int stale = 0;
		//【工况感知】工况结果表已移除——活跃工况判据=当前清单（自动+手动，
		//rebuildCaseList 同源；Tab2 迁移数据的历史失配提示口径保持）
		QSet<QString> activeCases;
		for (const CaseEntry& e : _caseList)
			activeCases.insert(e.name);
		for (auto it = _config.caseResults.constBegin(); it != _config.caseResults.constEnd(); ++it)
		{
			if (!activeCases.contains(it.key()))
				++stale;
		}
		QSet<QString> activeMats;
		for (const MaterialRow& rowInfo : _materialRows)
			activeMats.insert(rowInfo.name);
		for (auto it = _config.materialValues.constBegin(); it != _config.materialValues.constEnd(); ++it)
		{
			if (!activeMats.contains(it.key()))
				++stale;
		}
		if (stale > 0)
		{
			_entryMsgLabel->setText(QStringLiteral(
				"<span style='color:#B8860B;'>%1 条历史录入与当前模型不匹配（已保留在项目配置中，不参与导出）</span>")
				.arg(stale));
			_entryMsgLabel->show();
			return;
		}
		if (_config.lastSanitizedCount > 0)
		{
			_entryMsgLabel->setText(QStringLiteral(
				"<span style='color:#B8860B;'>已清洗 %1 条非法历史录入值（保存后生效）</span>")
				.arg(_config.lastSanitizedCount));
			_entryMsgLabel->show();
			return;
		}
		_entryMsgLabel->hide();
	}

	int mStrengthReportDlg::countMissingItems(QStringList* detail) const
	{
		//缺项预检（E1 前置预警口径）：单元类型（U-06 不得标缺）/对象名（D-24②）/
		//图片槽缺图（逐槽计数）；工况列表为空不计（引擎支持 0 实例空导出）。
		//【工况感知 03 §3.1-19】工况文本缺项按（工况,槽）计数——case.* 槽在任一
		//清单工况下无值（caseTexts/caseResults 均无）=1 项
		//【G2 修复 2026-11-20（tdr-export-audit 高危·双线确认）】单一来源化：
		//detail 非空=同函数同步产出人话明细（[缺项预检]面板消费）——此前计数函数
		//只查图片槽通配基键、预检面板另有一套图号槽分支，两套口径同屏矛盾；且计数
		//恒虚报（图号槽抓取落子图键、批量成功落"|case|"工况维键，基键恒空）→
		//"阻断导出"策略下含图号槽容器被永久拒绝。现四处消费面（状态行/导出闸/
		//预检详情/汇总）共用同一判定：图号槽=dynSubLetters 空（零子图）才缺（Q1
		//动态契约"预检动态槽缺项=零张才报"）；非图号槽=基键∪全部工况键均无图才缺
		int missing = 0;
		if (_elementTypeEdit->text().trimmed().isEmpty())
		{
			++missing;
			if (detail != nullptr)
				detail->append(QStringLiteral("单元类型未录入（必填项，请补录）"));
		}
		if (_projectSubjectEdit->text().trimmed().isEmpty())
		{
			++missing;
			if (detail != nullptr)
				detail->append(QStringLiteral("对象名未录入（导出件保留 XXX 原文并告警）"));
		}
		//工况文本缺项按（工况,槽）计数；明细按槽聚合工况名清单
		for (const TextSlotRow& r : _caseTextSlotRows)
		{
			QStringList missingCases;
			for (const CaseEntry& e : _caseList)
			{
				//【docx-report-5fixes FR-E4/R4】被"不导出"排除的派生行不参与缺项计数
				//（被排除还拦导出即自相矛盾；两处循环同判据=G2 单一来源，状态行/导出闸/
				//预检详情/汇总四处消费面自动同口径）
				if (e.source == CaseSource::Derived
					&& _config.derived_excluded.contains(e.name))
					continue;
				const QString key = e.name + QStringLiteral("|") + r.bind;
				if (!_config.caseTexts.contains(key)
					|| _config.caseTexts.value(key).trimmed().isEmpty())
				{
					const QJsonValue legacy = _config.caseResults.value(e.name)
						.value(r.bind.section(QLatin1Char('.'), -1));
					if (legacy.isNull() || legacy.isUndefined())
					{
						//【R1-F8】自动装配值视同有值（导出侧 pick=录入＞自动＞null）
						//——此前预检不查自动值，3 工况全空白误报缺项
						if (caseAutoValueText(e.name, r.bind).isEmpty())
						{
							++missing;
							missingCases.append(e.name);
						}
					}
				}
			}
			if (detail != nullptr && !missingCases.isEmpty())
				detail->append(QStringLiteral("工况文本缺项[%1]：%2")
					.arg(r.bind, missingCases.join(QStringLiteral("、"))));
		}
		for (const ImageSlot& slot : _imageSlots)
		{
			//【Q1 动态子图】【G2 修复】图号槽缺项=一张子图都没截（有子图即不缺，
			//子图键含"|case|"变体一并计图——批量/手动/pre 直抓落子图键后不再虚报）
			//【图片槽工况化 2026-11-20】缺项判定升级逐（槽×工况）：导出逐工况章插图
			//=各工况独立集合，任一工况该图号零子图=缺 1 项（明细聚合工况名；导出引擎
			//该工况图号位落缺项策略同口径）。【补丁 2026-11-20：图片槽工况化隔离修复
			//（用户实测）】前处理来源图号槽不再单判一次（原 pre 全局豁免=工况隔离
			//未生效面）——同逐（槽×工况）判定；无工况清单=按当前（通配）视图判一次
			if (!slot.figureNo.isEmpty())
			{
				if (_caseList.isEmpty())
				{
					if (dynSubLetters(slot).isEmpty())
					{
						++missing;
						if (detail != nullptr)
							detail->append(QStringLiteral("图片槽缺图：%1（动态子图槽尚未截取任何子图；"
								"页签③[抓取]/[导入]按 a/b/c… 追加）").arg(slot.figureNo));
					}
					continue;
				}
				QStringList emptyCases;
				for (const CaseEntry& e : _caseList)
				{
					//【docx-report-5fixes FR-E4/R4】被排除派生行跳过（同上方文本循环判据）
					if (e.source == CaseSource::Derived
						&& _config.derived_excluded.contains(e.name))
						continue;
					if (dynSubLettersForCase(slot, e.name).isEmpty())
						emptyCases.append(e.name);
				}
				if (!emptyCases.isEmpty())
				{
					++missing;
					if (detail != nullptr)
						detail->append(QStringLiteral("图片槽缺图：%1（工况 %2 未截取任何子图；"
							"页签③切换到该工况[抓取]/[导入]追加）")
							.arg(slot.figureNo, emptyCases.join(QStringLiteral("、"))));
				}
				continue;
			}
			if (!imageSlotHasAnyImage(slot.key))
			{
				++missing;
				if (detail != nullptr)
					detail->append(QStringLiteral("图片槽缺图：%1（留空，导出时显示“-”并在汇总中提醒；云图A 允许缺项）").arg(slot.key));
			}
		}
		return missing;
	}

	bool mStrengthReportDlg::imageSlotHasAnyImage(const QString& slotKey) const
	{
		//【G2 修复】非图号槽"有图"判定：通配基键或任一"|case|"工况键存在非空且
		//文件在位的路径=有图——批量成功写工况维键后基键恒空的形态不再虚报缺项
		const QString base = _config.imagePaths.value(slotKey);
		if (!base.isEmpty() && QFile::exists(base))
			return true;
		const QString prefix = slotKey + QStringLiteral("|case|");
		for (auto it = _config.imagePaths.constBegin();
			it != _config.imagePaths.constEnd(); ++it)
		{
			if (!it.key().startsWith(prefix) || it.value().isEmpty())
				continue;
			if (QFile::exists(it.value()))
				return true;
		}
		return false;
	}

	void mStrengthReportDlg::refreshMissingStatusLine()
	{
		//【D-F6 修复（tdr-export-audit 低危）】抓取/导入/清除成功后同步缺项计数与
		//状态行——此前 _missingCount 仅在 probe 完成与[缺项预检]刷新，逐槽补图后
		//状态栏"有缺项 N 项"滞留旧值直至下次重检（噪音级陈旧显示）
		if (_loadState != Loaded)
			return;
		_missingCount = countMissingItems();
		applyLoadState(_missingCount > 0
			? QStringLiteral("<span style='color:#B8860B;'>已加载·有缺项 %1 项 · 模板\"%2\"</span>")
				.arg(_missingCount).arg(_templateName)
			: QStringLiteral("<span style='color:#008000;'>已加载·检查通过 · 模板\"%1\"</span>")
				.arg(_templateName));
	}

	void mStrengthReportDlg::collectUiToConfig()
	{
		//PB-05：字符串录入统一 trimmed——纯空白串原样落配置会按"有效值"发射（空白串
		//被引擎当作绑定值清槽且无缺项告警）；空白归空=未录（null 走缺项策略，
		//CB-08/E2.2 清洗同口径）
		_config.softwareName = _softwareNameEdit->text().trimmed();
		//【改版模板适配批 2026-11-19】新键收集（PB-05 trimmed 同口径；未填=空串
		//落配置→Collector 发射 prepost 默认常量/solver null→keep_blank 导出留空）
		_config.prepostSoftwareName = _prepostSoftwareEdit->text().trimmed();
		_config.solverSoftwareName = _solverSoftwareEdit->text().trimmed();
		_config.constraintDesc = _constraintDescEdit->text().trimmed();
		_config.loadCaseDesc = _loadCaseDescEdit->text().trimmed();
		_config.loadType = _loadTypeEdit->text().trimmed();
		_config.calcMethod = _calcMethodEdit->text().trimmed();
		_config.elementType = _elementTypeEdit->text().trimmed();
		//三期批次 A（FR-325 自动值不落配置，12 §2.4）：对象名自动预填守卫——当前文本仍等于
		//预填自动值（用户未触碰）→配置写空（发射经 slot_export 装配缓存注入）；用户改写=
		//录入落配置（持久化）；用户清空=E3-7 清除录入（textEdited 已挂重装配→自动回填）
		const QString subjectText = _projectSubjectEdit->text().trimmed();   //PB-05 同上
		if (!_autoPrefillSubject.isEmpty() && _autoPrefillSubject == subjectText)
			_config.projectSubject = QString();
		else
			_config.projectSubject = subjectText;
		if (!_autoPrefillSubject.isEmpty() && _autoPrefillSubject != subjectText)
			_autoPrefillSubject.clear();   //预填已偏离（改写/清空）→摘除自动标记（转录入语义）
		//三期批次 B：单元类型+默认句四键同款守卫（FR-325——自动值/默认句不落配置，
		//发射经 buildDataset 装配合并口；用户改写=录入落配置持久化）
		struct GuardSpec
		{
			QString* config;
			const QString text;
			QString* sentinel;
		};
		const QVector<GuardSpec> guards
		{
			{ &_config.elementType,    _elementTypeEdit->text(),    &_autoPrefillElementType },
			{ &_config.constraintDesc, _constraintDescEdit->text(), &_autoPrefillConstraint },
			{ &_config.loadCaseDesc,   _loadCaseDescEdit->text(),   &_autoPrefillLoadCase },
			{ &_config.loadType,       _loadTypeEdit->text(),       &_autoPrefillLoadType },
			{ &_config.calcMethod,     _calcMethodEdit->text(),     &_autoPrefillCalcMethod },
		};
		for (const GuardSpec& g : guards)
		{
			if (!g.sentinel->isEmpty() && *g.sentinel == g.text)
				*g.config = QString();          //未触碰=自动值/默认句不落配置
			else
				*g.config = g.text;             //改写/清空=用户显式值（空=清除录入）
			if (!g.sentinel->isEmpty() && *g.sentinel != g.text)
				g.sentinel->clear();            //预填已偏离→摘除自动标记（转录入语义）
		}
		_config.missingPolicy = _missingPolicyCombo->currentData().toString();
		//CB-12：路径记忆统一 trim——记忆值与引擎实际执行值（start 用 trimmed）保持一致
		_config.outputPath = _outputPathEdit->text().trimmed();
		_config.containerPath = _containerPathEdit->text().trimmed();
		//二期批次 C：开关态随配置持久化（页签④水印/页签③试点——抓取流程直读控件即时生效，
		//此处同步供 save/项目切换落盘；须置于 _imageSlots 空清单早退之前）
		_config.watermarkOff = _watermarkOffChk->isChecked();
		_config.semiAutoGrab = _semiAutoChk->isChecked();
		_config.autoCapture = _semiAutoChk->isChecked();   //三期批次 C/O3-2：开关合一镜像
		                                                   //（autoCapture=权威键，semiAutoGrab
		                                                   //仅作旧版读兼容镜像写入）
		//页签③槽图路径/题注：仅保留当前规则层声明的槽键（槽位清单随容器变更重建——T-08）。
		//CB-01：无槽位清单（容器未加载/校验失败）时不清空既有槽图映射——项目切换保存路径
		//依赖此处保留旧项目截图记忆（清单为空≠用户清图，不得误清持久化数据）。
		//【工况感知】工况维键（槽键|case|<工况名>）随其宿主槽键一并保留（FR-14：
		//同槽双工况互不覆盖；caseTexts/caseTables 为写穿数据不经本函数处置）
		if (_imageSlots.isEmpty())
			return;
		const QMap<QString, QString> prevPaths = _config.imagePaths;
		const QMap<QString, QString> prevCaptions = _config.imageCaptions;
		const QMap<QString, bool> prevWatermarks = _config.imageWatermarks;
		_config.imagePaths.clear();
		_config.imageCaptions.clear();
		_config.imageWatermarks.clear();
		for (const ImageSlot& slot : _imageSlots)
		{
			_config.imagePaths.insert(slot.key, prevPaths.value(slot.key));
			_config.imageCaptions.insert(slot.key, prevCaptions.value(slot.key, QString()));
			_config.imageWatermarks.insert(slot.key, prevWatermarks.value(slot.key, false));
			//工况维键保留（宿主槽键的具体工况记录；键形态=槽键|case|<工况名>）
			for (auto it = prevPaths.constBegin(); it != prevPaths.constEnd(); ++it)
			{
				if (it.key().startsWith(slot.key + QStringLiteral("|case|")))
					_config.imagePaths.insert(it.key(), it.value());
			}
			//【补丁 2026-11-19：动态子图键保留（用户实测：抓图到图 8→切页签转一圈→
			//手动工况改名→图 8"已截 0 张"）】动态子图键"<槽键>#<序>"（含
			//"|case|<工况>"变体）与子图题注键同保——此前保留过滤只认精确基键+
			//基键|case|前缀，collectUiToConfig 每次执行（改名/保存/校验/导出/切项目）
			//都会把全部已截子图键静默清零（dynSubLetters 扫描落空→计数恒 0）。
			//键合法性按 dynSubLetters 同款序段解析（a-z/sNN+可选|case|尾段），
			//防他槽基键恰以"<本槽>#x"形态时误保越权键
			const QString subPrefix = slot.key + QStringLiteral("#");
			for (auto it = prevPaths.constBegin(); it != prevPaths.constEnd(); ++it)
			{
				if (!it.key().startsWith(subPrefix))
					continue;
				QString rest = it.key().mid(subPrefix.size());
				const int sep = rest.indexOf(QStringLiteral("|case|"));
				if (dynSubIndex(sep >= 0 ? rest.left(sep) : rest) >= 0)
					_config.imagePaths.insert(it.key(), it.value());
			}
			for (auto it = prevCaptions.constBegin(); it != prevCaptions.constEnd(); ++it)
			{
				if (!it.key().startsWith(subPrefix))
					continue;
				QString rest = it.key().mid(subPrefix.size());
				const int sep = rest.indexOf(QStringLiteral("|case|"));
				if (dynSubIndex(sep >= 0 ? rest.left(sep) : rest) >= 0)
					_config.imageCaptions.insert(it.key(), it.value());
			}
		}
		//【前处理视口截图支持 2026-11-19】视口来源表清洗：来源值由页签③「来源」列
		//activated 即时写 _config（collectUiToConfig 仅清洗已不声明的槽键——与上方
		//paths 保留口径同构；空清单早退分支同样不清洗，容器未加载≠用户清来源）
		{
			QSet<QString> liveKeys;
			for (const ImageSlot& slot : _imageSlots)
				liveKeys.insert(slot.key);
			for (auto it = _config.imageViewportSource.begin();
				it != _config.imageViewportSource.end();)
			{
				if (!liveKeys.contains(it.key()))
					it = _config.imageViewportSource.erase(it);
				else
					++it;
			}
		}
	}

	bool mStrengthReportDlg::ensureOutputPath()
	{
		QString path = _outputPathEdit->text().trimmed();
		if (path.isEmpty())
		{
			const QString dir = QCoreApplication::applicationDirPath()
				+ QStringLiteral("/Report/强度报告导出");
			QString projectId = mStrengthReportCollector::currentProjectId();
			if (projectId.isEmpty())
				projectId = QStringLiteral("default");
			path = QFileDialog::getSaveFileName(this, QStringLiteral("选择输出路径"),
				dir + QStringLiteral("/%1_%2.docx")
					.arg(projectId, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_hhmm"))),
				QStringLiteral("Word 文档 (*.docx)"));
			if (path.isEmpty())
				return false;
			_outputPathEdit->setText(path);
		}
		//CB-12：后缀兜底按 .docx 结尾判断（"报告.v2" 这类多段名也要补，不只空后缀）
		if (!path.endsWith(QStringLiteral(".docx"), Qt::CaseInsensitive))
		{
			path += QStringLiteral(".docx");
			_outputPathEdit->setText(path);
		}
		return true;
	}

	QString mStrengthReportDlg::datasetJsonPath() const
	{
		return strengthReportTempDir() + QStringLiteral("/report_dataset.json");
	}

	QString mStrengthReportDlg::probeDatasetJsonPath() const
	{
		//CB-04：校验与导出分文件——校验器读数据集期间用户点导出不再竞写同一文件
		return strengthReportTempDir() + QStringLiteral("/probe_dataset.json");
	}

	void mStrengthReportDlg::slot_browseContainer()
	{
		if (_exporting)
			return;
		const QString start = _containerPathEdit->text().trimmed();
		const QString file = QFileDialog::getOpenFileName(this,
			QStringLiteral("选择规则模板文档"),
			start.isEmpty() ? QCoreApplication::applicationDirPath() : start,
			QStringLiteral("规则模板文档 (*.rtdoc)"));
		if (file.isEmpty())
			return;
		_containerPathEdit->setText(file);
		slot_revalidate();
	}

	void mStrengthReportDlg::slot_openImportWizard()
	{
		//二期批次 D（FR-251/FR-252，08 §2.6）：模板导入向导——对主对话框模态（主对话框
		//对主窗口仍非模态，U-01 不变）；全部重活=子进程调用既有 CLI（digest/rules/
		//validate/引擎试导出），中间产物全在临时目录（E2.7 零半成品）。定版成功→
		//回填加载栏+自动重新校验（08 步⑤"写入主对话框加载栏并自动重新检查"）
		if (_exporting)
			return;
		switchProjectConfigIfNeeded();   //CB-01：向导定版产物归属当前项目
		//【D-F5 修复（tdr-export-audit 低危）】定版产物归属代币：向导仅对主对话框模态，
		//向导进行中主窗口切项目链可在其 exec 事件循环下照常运行——定版回填/自动重检
		//会把向导产物载入"切换后"的项目会话。回填前按开框时代币比对，不一致=不自动
		//载入并披露（产物仍在磁盘，用户决定归属）
		const QString wizardProjectId = _config.projectId();
		mStrengthReportImportWizard wizard(this);
		wizard.exec();
		const QString finalizedPath = wizard.finalizedContainerPath();
		if (!finalizedPath.isEmpty())
		{
			if (_config.projectId() != wizardProjectId)
			{
				const QString msg = QStringLiteral("[强度报告]导入向导进行期间项目已切换——定版模板 %1 "
					"未自动载入当前项目（防跨项目误载）；如需使用请[浏览…]手动选择").arg(finalizedPath);
				_resultMessages->appendPlainText(msg);
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1, msg, true);
				return;
			}
			_containerPathEdit->setText(finalizedPath);
			slot_revalidate();
		}
	}

	void mStrengthReportDlg::slot_revalidate()
	{
		if (_exporting)
			return;
		switchProjectConfigIfNeeded();   //CB-01：校验结果归属当前项目
		if (_probe->isRunning())
		{
			//CB-04：校验进行中不再静默忽略新校验请求（改选容器后状态行仍显示旧容器
			//"已加载"的陈旧态）——排队等待当前校验完成后自动补跑
			_revalidatePending = true;
			_exportBtn->setEnabled(false);
			updateAutoPreviewUi();   //PA-15：Tab0 主按钮使能随 probe 运行刷新（消"可点但静默 no-op"陈旧外观）
			_statusLabel->setText(QStringLiteral(
				"<span style='color:#606060;'>检查中…（新选择的容器将在当前检查完成后自动重新检查）</span>"));
			return;
		}
		const QString path = _containerPathEdit->text().trimmed();
		if (path.isEmpty())
		{
			_loadState = NotLoaded;
			applyLoadState(QStringLiteral("<span style='color:#C00000;'>未加载——请选择规则模板文档(.rtdoc)</span>"));
			return;
		}
		//校验数据集（tdr_validate 第 2 参数）：装载/重校验时以当前采集+录入态构建一次——
		//S5-2 instance_key 探测需要数据集 cases 键在位（缺数据集实测误报"校验失败 1 条"）。
		//CB-04：落盘用校验专用文件名（probe_dataset.json），与导出数据集（report_dataset.json）
		//分文件——大容器校验窗口内启动导出不再竞写同一 JSON
		collectUiToConfig();
		QString datasetErr;
		const QJsonDocument dataset = mStrengthReportCollector::buildDataset(_config, datasetErr);
		const QString jsonPath = probeDatasetJsonPath();
		QDir().mkpath(QFileInfo(jsonPath).absolutePath());
		QString datasetForProbe;
		QFile jsonFile(jsonPath);
		if (jsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			jsonFile.write(dataset.toJson(QJsonDocument::Indented));
			jsonFile.close();
			datasetForProbe = jsonPath;
		}
		else
		{
			//数据集落盘失败不阻断校验：降级为无数据集参数（instance_key 探测降级兼容路径）
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]检查数据写入失败（%1），将按无数据继续检查").arg(jsonPath), true);
		}
		_probeProjectId = _config.projectId();
		_probeContainerPath = path;   //L6-02：容器路径随探测发起快照（会话指纹一半，与项目代币同生命周期）
		//CB-04：校验窗口内[一键导出]禁用（旧状态是上一容器的陈旧 Loaded 态，不得据此启动导出）；
		//状态行先置"校验中"——probe 同步完成（未选路径/结构层失败）时随后由 finished 覆盖
		_exportBtn->setEnabled(false);
		_statusLabel->setText(QStringLiteral("<span style='color:#606060;'>检查中…</span>"));
		QString err;
		_probe->probe(path, datasetForProbe, err);
		updateAutoPreviewUi();   //PA-15：probe 发起后 Tab0 主按钮随运行态刷新（含同步完成快路径，届时 finished 已覆盖）
		if (!err.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
				QStringLiteral("[强度报告]%1").arg(err), true);
	}

	void mStrengthReportDlg::slot_onProbeFinished(
		const mStrengthReportContainerProbe::Result& result)
	{
		//CB-01/R2-04：过期结果丢弃——探测发起代币（发起时快照的项目标识，切项目不覆写）
		//与当前项目不一致＝旧项目探测结果不得写入新项目状态；或校验期间有新校验请求
		//排队。两种情况都以当前输入重跑一次校验收敛
		if (_probeProjectId != _config.projectId() || _revalidatePending)
		{
			_revalidatePending = false;
			slot_revalidate();
			return;
		}
		//状态映射：两枚举数值序已对齐（见头文件注），probe Status→LoadState 直接映射
		_loadState = static_cast<LoadState>(result.status);
		_templateName = result.templateName;
		_validationErrors = result.errors;
		_rulesDocument = result.rulesDocument;
		//L6-02：待确认槽键集仅在容器会话实际变更时清零（容器路径或模板名变化）——同容器
		//"重新检查"、排队重校验、切走再切回同容器不得静默丢弃试点"待确认"标记（B-204
		//人工核对最后闸）。首次指纹为空 vs 非空必不等→首探照旧清零（集合本为空，无副作用）
		const QString sessionKey = _probeContainerPath + QChar('|') + _templateName;
		if (sessionKey != _pendingConfirmSessionKey)
		{
			_pendingConfirmKeys.clear();   //L5-02：容器会话重建收口（新容器未试点过的槽不得继承旧容器试点标记，防 B-204 计数失真）
			_pendingConfirmSessionKey = sessionKey;
		}
		parseRulesDocument(_rulesDocument);
		//【工况文本区四槽不显示修复 2026-11-19】probe 完成链此前只刷基础区预览+
		//页签③图槽，Tab1 工况文本区/工况表格区仍停留在装载前行集（parseRulesDocument
		//清空 _caseTextSlotRows 后未重建）→新容器 case_scope 文本槽（case.texts.*/case.load_type）
		//永不出现、仅剩四契约键兜底行；此处按新槽集重建（rebuildCaseList 失效回落
		//清单首项，无结果文件/无工况时显示既有占位指引行，添加手动工况后可编辑）
		rebuildCaseScopeUi();
		refreshTextSlotPreview();
		rebuildImageTable();
		//三期批次 A（13 §3）：probe 完成+Loaded 态→Tab0 自动装配触发（12 §2.1 S0→S1；
		//probe 运行中/导出中不装配——R3-13 并发交叠闸）
		if (result.status == mStrengthReportContainerProbe::Loaded && !_exporting)
			startAutoAssembly();

		_missingCount = countMissingItems();
		const QString templateSuffix = _templateName.isEmpty()
			? QString() : QStringLiteral(" · 模板\"%1\"").arg(_templateName);
		switch (result.status)
		{
		case mStrengthReportContainerProbe::Loaded:
			//已加载（有缺项=黄字预警，不阻断——02 §3.4）
			if (_missingCount > 0)
				applyLoadState(QStringLiteral("<span style='color:#B8860B;'>已加载·有缺项 %1 项%2</span>")
					.arg(_missingCount).arg(templateSuffix));
			else
				applyLoadState(QStringLiteral("<span style='color:#008000;'>已加载·检查通过%1</span>")
					.arg(templateSuffix));
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
				QStringLiteral("[强度报告]规则模板已加载并检查通过：%1").arg(_probe->containerPath()), true);
			break;
		case mStrengthReportContainerProbe::IntegrityFailed:
			//【docx-report-5fixes FR-D2 三段结构渲染】状态行=短因（既有文案零漂移）+
			//灰字指引行（含容器完整路径——L6-02 探测发起快照 _probeContainerPath）；
			//完整三段（原因行/明细区 detailTail/指引行）进结果消息面板+输出窗口。
			//版本不符（VersionMismatch）与规则失败 N 条（ValidationFailed+查看全部）
			//两分支维持现状零漂移
			applyLoadState(QStringLiteral(
				"<span style='color:#C00000;'>%1</span><br>"
				"<span style='color:#606060;'>请用最初的 Word 模板在提炼向导重新提炼后再加载；"
				"模板包文件：%2</span>")
				.arg(result.message,
					_probe != nullptr ? _probe->containerPath() : _probeContainerPath));
			{
				QString detail = QStringLiteral("规则模板无法加载\n"
					"原因：%1").arg(result.message);
				if (!result.detailTail.isEmpty())
					detail += QStringLiteral("\n检查程序输出（尾部）：\n%1").arg(result.detailTail);
				detail += QStringLiteral("\n请用最初的 Word 模板在提炼向导重新提炼后再加载；"
					"模板包文件：%1")
					.arg(_probe != nullptr ? _probe->containerPath() : _probeContainerPath);
				_resultMessages->appendPlainText(detail);
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(detail), true);
			}
			break;
		case mStrengthReportContainerProbe::VersionMismatch:
			applyLoadState(QStringLiteral("<span style='color:#C00000;'>%1%2</span>")
				.arg(result.message, templateSuffix));
			break;
		case mStrengthReportContainerProbe::ValidationFailed:
			applyLoadState(QStringLiteral("<span style='color:#C00000;'>%1 <a href=\"#errors\">查看全部</a>%2</span>")
				.arg(result.message, templateSuffix));
			break;
		default:
			applyLoadState(QStringLiteral("<span style='color:#C00000;'>未加载——请选择规则模板文档(.rtdoc)</span>"));
			break;
		}
	}

	void mStrengthReportDlg::slot_openErrorList()
	{
		if (_validationErrors.isEmpty())
			return;
		QMessageBox::information(this, QStringLiteral("检查失败明细（%1 条）")
			.arg(_validationErrors.size()), _validationErrors.join(QStringLiteral("\n")));
	}

	void mStrengthReportDlg::slot_viewportChanged()
	{
		abortAlignWait();   //批次 C：等待期间激活视口变化→立即中止试点等待（B-6① 同口径）
		switchProjectConfigIfNeeded();   //CB-01：项目/模型切换→重载对应配置（D-12）
		_viewportAvailable = (getCVM->getPostRenderWidget() != nullptr);
		_preViewportAvailable = VMManager->hasPreViewportGlobal();   //跨模型存活判据（修复 2026-11-19）
		refreshCollectedData();   //A3：工况列表随当前分析结果自动刷新
		setImageActionsEnabled(_viewportAvailable && !_exporting);   //D-13：视口恢复→抓取恢复可用
		//三期批次 A：模型切换→重装配+预览刷新（12 §3.1；CB-01 切换链后按新项目通道重取）。
		//PA-07：probe 运行中不装配（R3-13"装配触发挂 slot_onProbeFinished 之后"）——
		//项目切换链 switchProjectConfigIfNeeded 已因记忆容器路径启动异步 probe（_rulesDocument
		//刚清空），此处无条件装配会先行"裸装配"全量扫描（双倍 IO+无 automation 瞬态误导），
		//probe 完成链（slot_onProbeFinished→startAutoAssembly，带 automation）统一触发
		if (!_exporting && !_probe->isRunning())
			startAutoAssembly();
	}

	void mStrengthReportDlg::slot_viewportRemoved(int /*id*/)
	{
		//T-23/D-13：视口关闭→[抓取当前视口]禁用；已抓截图文件保留（按目录组织，V-05）；
		//页签①自动采集区标"数据待刷新/模型已切换"。
		//CB-01：视口关闭时项目标识为空，switchProjectConfigIfNeeded 内部保留原配置待回切
		abortAlignWait();   //批次 C/B-6①：等待期间视口关闭→立即中止试点等待（无落图）
		switchProjectConfigIfNeeded();
		_viewportAvailable = (getCVM->getPostRenderWidget() != nullptr);
		_preViewportAvailable = VMManager->hasPreViewportGlobal();   //跨模型存活判据（修复 2026-11-19）
		if (!_viewportAvailable)
			_modelSwitchHint->show();
		setImageActionsEnabled(_viewportAvailable && !_exporting);
		//三期批次 A：视口关闭→退化重装配（自动值撤回+预览失败标注；导出仍可用=缺项策略语义）。
		//PA-07：probe 运行中不装配（R3-13，与 slot_viewportChanged 同闸）
		if (!_exporting && !_probe->isRunning())
			startAutoAssembly();
	}

	void mStrengthReportDlg::rebuildImageTable()
	{
		if (_imageTable == nullptr)
			return;
		//CB-02：重建时（校验完成/项目切换回显）重新查询视口在位——不依赖"先有对话框
		//后有视口信号"的时序，单视口首开场景按钮态与实际一致
		_viewportAvailable = (getCVM->getPostRenderWidget() != nullptr);
		_preViewportAvailable = VMManager->hasPreViewportGlobal();   //前处理来源槽抓取判据（跨模型修复 2026-11-19）
		_buildingImageTable = true;   //CB-05：抑制 itemChanged 回写（回显写入会触发信号）
		_imageTable->setRowCount(0);
		_imageRowSlotIdx.clear();
		_imageRowSubNo.clear();   //【Q1 动态子图】并行行映射同清
		_imageRowBannerFirstSlot.clear();   //【子图管理对话框 2026-11-19】通栏行路由映射同清
		//【补丁 2026-11-19：动态语义统一】图号槽旧基键存量截图迁 "#a"（先行于
		//行构建/通栏计数，保证本轮重建直接按动态数据面呈现）
		migrateLegacyFigureImageKeys();
		//【图片槽工况化 2026-11-20】旧全局（通配）子图集合一次性迁到第一个工况
		//名下（迁移口径见函数注释）——先行于行构建，本轮重建直接按工况化数据面呈现
		migrateWildSubsToFirstCase();
		//【工况感知/FR-13③】无 figure_no 旧容器黄字提示条显隐
		bool anyFigure = false;   //补丁 2026-11-18：外提——全空时分组循环显式走平铺
		if (_imageFigureHint != nullptr)
		{
			for (const ImageSlot& s : _imageSlots)
			{
				if (!s.figureNo.isEmpty())
				{
					anyFigure = true;
					break;
				}
			}
			_imageFigureHint->setVisible(!anyFigure && !_imageSlots.isEmpty());
		}
		//【工况感知/FR-12】figure_no 分组：图号序=首次出现序；组前插入通栏提示行
		//（【补丁 2026-11-19：动态语义统一】全部图号组=动态文案"图N：已截 k 张"，
		//k=组内已截子图数——"共 n 个子图位"固定计数表述废止；无图号槽维持原序不分组）
		//【补丁 2026-11-18（用户实测：figure_no 全空容器 Tab3 零行+黄条）】
		//figure_no 全空（anyFigure=false）→全部槽入 ungrouped 平铺（沿用旧命名语义，
		//黄条提示保留）；部分命中→有图号槽分组+通栏行、无图号槽平铺行附末尾（不混排）
		QList<QPair<int, QString>> grouped;   //（槽下标；通栏行=-1+图号；组块=通栏+紧随同组槽行）
		QSet<QString> groupedFigures;
		QList<int> ungrouped;
		for (int i = 0; i < _imageSlots.size(); ++i)
		{
			const ImageSlot& slot = _imageSlots.at(i);
			if (!anyFigure || slot.figureNo.isEmpty())
			{
				ungrouped.append(i);
				continue;
			}
			if (!groupedFigures.contains(slot.figureNo))
			{
				groupedFigures.insert(slot.figureNo);
				grouped.append(qMakePair(-1, slot.figureNo));   //分组通栏行标记
			}
			grouped.append(qMakePair(i, QString()));
		}
		//【补丁 2026-11-19：截图槽三缺陷①（用户实测：分组序=图6/图8/图7 乱序）】
		//图号组块按数字升序稳定排序：此前序=图号首次出现序（=模板声明序），htsy 容器
		//声明序 mesh/figs/boundary → 界面"图6/图8/图7"（图8 排图7 前）。块=通栏行+其后
		//连续同组槽行（构建序保证连续），块内次序不动；数字提取"图6"/"图 6"归一化
		//（^图\s*(\d+)），无数字段图号=排序键取最大保持相对序（stable_sort 稳定）
		QList<int> bannerPos;   //通栏行在 grouped 中的下标（每块起点）
		for (int gi = 0; gi < grouped.size(); ++gi)
		{
			if (grouped.at(gi).first < 0)
				bannerPos.append(gi);
		}
		auto figureOrderKey = [](const QString& fig) -> int
		{
			static const QRegularExpression s_figNo(QStringLiteral("^图\\s*(\\d+)"));
			const QRegularExpressionMatch m = s_figNo.match(fig.trimmed());
			return m.hasMatch() ? m.captured(1).toInt() : 2000000000;
		};
		QList<int> blockIdx;
		for (int b = 0; b < bannerPos.size(); ++b)
			blockIdx.append(b);
		std::stable_sort(blockIdx.begin(), blockIdx.end(),
			[&bannerPos, &grouped, &figureOrderKey](int a, int b)
			{
				return figureOrderKey(grouped.at(bannerPos.at(a)).second)
					< figureOrderKey(grouped.at(bannerPos.at(b)).second);
			});
		QList<QPair<int, QString>> ordered;
		for (int b : blockIdx)
		{
			const int begin = bannerPos.at(b);
			const int end = (b + 1 < bannerPos.size()) ? bannerPos.at(b + 1) : grouped.size();
			for (int gi = begin; gi < end; ++gi)
				ordered.append(grouped.at(gi));
		}
		for (int i : ungrouped)
			ordered.append(qMakePair(i, QString()));
		//【docx-report-5fixes FR-C1】三处 [抓取] 置灰闸整体摘除（原 manualCurrent 判据
		//与置灰分支一并移除）——手动/派生工况当前态 [抓取] 使能，语义=抓当前视口现状态
		//（02 §3.3 状态表修订版；按钮常态 tooltip=新语义说明）；运行时分流见
		//slot_grabImage pilot 条件（isManualOrDerivedCurrentCase 单点判据）
		//【前处理视口截图支持 2026-11-19】来源列下拉工厂（槽位/动态子图/追加行共用）：
		//两态=后处理[缺省]/前处理；即时写 _config.imageViewportSource（随项目配置持久化，
		//collectUiToConfig 仅作过期键清洗）。前处理槽不参与工况/帧对齐（映射四格置灰、
		//批量链跳过回放直接抓前处理视口）
		auto makeSrcCombo = [this](const QString& key) -> QComboBox*
		{
			QComboBox* cb = new QComboBox(_imageTable);
			cb->addItem(QStringLiteral("后处理"));
			cb->addItem(QStringLiteral("前处理"));
			cb->setCurrentIndex(slotIsPreSource(key) ? 1 : 0);
			cb->setToolTip(QStringLiteral(
				"截图视口来源：后处理=结果云图视口（默认，参与工况/帧对齐）；\n"
				"前处理=载荷图/边界条件图等前处理视口（不参与工况/帧对齐，批量直接抓取）"));
			connect(cb, QOverload<int>::of(&QComboBox::activated), this,
				[this, key](int idx)
				{
					//【D-F7 修复】_exporting 直闸（防御深度对齐，同三下拉双保险口径）
					if (_exporting)
						return;
					_config.imageViewportSource.insert(key, idx == 1
						? QStringLiteral("pre") : QStringLiteral("post"));
				});
			return cb;
		};
		//槽行构建闭包（槽位/截图/操作/题注四格+行→槽映射 _imageRowSlotIdx）——
		//主循环与零行防御回退共用（补丁 2026-11-18）
		auto appendSlotRow = [this, &makeSrcCombo](int slotIdx)
		{
			const ImageSlot& slot = _imageSlots.at(slotIdx);
			const int row = _imageTable->rowCount();
			//【补丁 2026-11-19：截图槽三缺陷①（用户实测：布局乱+导入漂移死循环）】
			//行真正插入——此前本闭包从未 insertRow（全表仅通栏行分支一处），setItem/
			//setCellWidget 落在不存在行上：条目不显示、操作区/来源下拉游离表左上角、
			//且 row=rowCount() 与 _imageRowSlotIdx 追加序错位（后续通栏 insertRow 抢行号）
			//→按钮闭包行号恒撞错槽="行 4 映射漂移"死循环；与通栏行分支 insertRow 同口径
			_imageTable->insertRow(row);
			_imageRowSlotIdx.append(slotIdx);
			_imageRowSubNo.append(-1);   //【Q1 动态子图】基行
			_imageRowBannerFirstSlot.append(-1);   //【子图管理对话框】非通栏行无路由身份

			//【工况感知/FR-14】行回显按（当前工况,槽）：具体工况记录优先、回退通配
			const QString pathKey = caseImageKey(slot.key);
			const QString savedPath = _config.imagePaths.value(pathKey);
			const bool missing = savedPath.isEmpty() || !QFile::exists(savedPath);

			//补丁4（方案 a）：撤"定位方式/绑定键"两列，原始值移入行级 tooltip
			//（沿用 UI-05 既有词"定位方式/绑定键"，规则层技术标识仅悬停可见）
			QString techTip = QStringLiteral("定位方式：%1\n绑定键：%2")
				.arg(slot.anchorDesc, slot.bind);
			if (!slot.figureNo.isEmpty())
				techTip += QStringLiteral("\n图号：%1%2").arg(slot.figureNo, slot.subIndex);

			//槽位格：有图号=图6a 形态（技术键入 tooltip）；无图号=槽键（FR-13①）
			QTableWidgetItem* keyItem = readOnlyItem(missing
				? QStringLiteral("⚠ %1").arg(slot.figureNo.isEmpty()
					? slot.key : slot.figureNo + slot.subIndex)
				: (slot.figureNo.isEmpty()
					? slot.key : slot.figureNo + slot.subIndex));
			keyItem->setToolTip((missing
				? QStringLiteral("该槽缺图：导出时留空（显示“-”）并在汇总中提醒，或抓取/导入补图\n\n")
				: QStringLiteral("槽键：%1\n\n").arg(slot.key)) + techTip);
			_imageTable->setItem(row, 0, keyItem);

			if (!savedPath.isEmpty())
			{
				//B-204：试点抓取且未经替换的槽在重建回显时保留"待确认"标记（标记数据面=
				//_pendingConfirmKeys，不随表重建丢失）；其余=一期"已就绪"文案不变
				QTableWidgetItem* item = readOnlyItem(missing
					? QStringLiteral("⚠ 缺图（文件已不存在）")
					: (_pendingConfirmKeys.contains(slot.key)
						? QStringLiteral("已抓取·待确认") : QStringLiteral("已就绪")));
				item->setIcon(QIcon(savedPath));
				//Q2-4 逐槽追溯：截图落槽时的水印档随槽展示（批次 C 开关即时生效的追溯面）
				QString tip = savedPath;
				if (_config.imageWatermarks.contains(slot.key))
				{
					tip += QStringLiteral("\n截图档：") + (_config.imageWatermarks.value(slot.key)
						? QStringLiteral("无水印（交付版）") : QStringLiteral("带水印"));
				}
				item->setToolTip(tip + QStringLiteral("\n\n") + techTip);
				_imageTable->setItem(row, 1, item);
			}
			else
			{
				QTableWidgetItem* missingItem = readOnlyItem(QStringLiteral("⚠ 缺图"));
				missingItem->setToolTip(techTip);
				_imageTable->setItem(row, 1, missingItem);
			}

			//操作区：抓取当前视口/从文件导入/清除（逐槽三钮；手动/派生工况当前态同样
			//使能——[抓取]=抓当前视口现状态，FR-C1）
			auto* actions = new QWidget(_imageTable);
			auto* btnRow = new QHBoxLayout(actions);
			btnRow->setContentsMargins(0, 0, 0, 0);
			auto* grabBtn = new QPushButton(QStringLiteral("抓取"), actions);
			auto* importBtn = new QPushButton(QStringLiteral("导入"), actions);
			auto* clearBtn = new QPushButton(QStringLiteral("清除"), actions);
			grabBtn->setToolTip(QStringLiteral(
				"抓取当前视口画面（手动/派生工况=抓现状态；自动工况在\u201c自动截图\u201d"
				"开启时按对应设置对齐抓取）"));
			btnRow->addWidget(grabBtn);
			btnRow->addWidget(importBtn);
			btnRow->addWidget(clearBtn);
			_imageTable->setCellWidget(row, 2, actions);
			//【补丁 2026-11-19：点谁抓谁】闭包捕获构建期路由身份（slotIdx,-1 基行），
			//点击=按身份路由，行漂移不改目标
			connect(grabBtn, &QPushButton::clicked, this,
				[this, row, slotIdx]() { slot_grabImage(row, slotIdx, -1); });
			connect(importBtn, &QPushButton::clicked, this,
				[this, row, slotIdx]() { slot_importImage(row, slotIdx, -1); });
			connect(clearBtn, &QPushButton::clicked, this,
				[this, row, slotIdx]() { slot_clearImage(row, slotIdx, -1); });

			//CB-05：题注列——槽带 image.<key>.caption 绑定时可编辑录入（持久化到项目配置），
			//否则只读"-"
			if (slot.captionBind)
			{
				QTableWidgetItem* captionItem =
					new QTableWidgetItem(_config.imageCaptions.value(slot.key));
				captionItem->setToolTip(QStringLiteral("题注（image.%1.caption 绑定；留空=导出时显示“-”并在汇总中提醒）").arg(slot.key)
					+ QStringLiteral("\n\n") + techTip);
				_imageTable->setItem(row, 3, captionItem);
			}
			else
			{
				QTableWidgetItem* dashItem = readOnlyItem(QStringLiteral("-"));
				dashItem->setToolTip(techTip);
				_imageTable->setItem(row, 3, dashItem);
			}
			//【前处理视口截图支持】来源列（窄列两态下拉，即时写配置）
			_imageTable->setCellWidget(row, 4, makeSrcCombo(slot.key));
		};
		//【Q1 语义修订：动态子图 2026-11-19】动态子图槽行组：每张已截子图一动态行
		//（a/b/c… 序）+一行[追加子图]——抓取/导入=追加下一编号；子图行[清除]=删除
		//该张并按编号重排（deleteDynSubImage 跨通配/具体键变体同降）。子图路径存
		//imagePaths 键 "<key>#<序>"（含 |case| 变体），题注 imageCaptions 同键
		auto appendDynSlotRows = [this, &makeSrcCombo](int slotIdx)
		{
			const ImageSlot& slot = _imageSlots.at(slotIdx);
			const QStringList letters = dynSubLetters(slot);
			for (int si = 0; si < letters.size(); ++si)
			{
				const int row = _imageTable->rowCount();
				//【补丁 2026-11-19：截图槽三缺陷①】子图行同样缺失 insertRow（同
				//appendSlotRow 根因——行不落位+映射错位），与通栏行分支同口径补齐
				_imageTable->insertRow(row);
				_imageRowSlotIdx.append(slotIdx);
				_imageRowSubNo.append(si);
				_imageRowBannerFirstSlot.append(-1);   //【子图管理对话框】子图行无通栏路由身份
				const QString subKey = slot.key + QStringLiteral("#") + letters.at(si);
				const QString pathKey = caseImageKey(subKey);
				const QString savedPath = _config.imagePaths.value(pathKey);
				const bool missing = savedPath.isEmpty() || !QFile::exists(savedPath);
				const QString disp = slot.figureNo + letters.at(si);
				const QString techTip = QStringLiteral("定位方式：%1\n绑定键：%2\n动态子图序：%3（删除该张后后续子图自动重排）")
					.arg(slot.anchorDesc, slot.bind, disp);
				QTableWidgetItem* keyItem = readOnlyItem(missing
					? QStringLiteral("⚠ %1").arg(disp) : disp);
				keyItem->setToolTip((missing
					? QStringLiteral("该子图缺图：[抓取]/[导入]替换补图，或[清除]删除该张（后续子图重排）\n\n")
					: QStringLiteral("子图键：%1\n\n").arg(subKey)) + techTip);
				_imageTable->setItem(row, 0, keyItem);
				if (!savedPath.isEmpty())
				{
					QTableWidgetItem* item = readOnlyItem(QStringLiteral("已就绪"));
					item->setIcon(QIcon(savedPath));
					item->setToolTip(savedPath + QStringLiteral("\n\n") + techTip);
					_imageTable->setItem(row, 1, item);
				}
				else
				{
					QTableWidgetItem* missingItem = readOnlyItem(QStringLiteral("⚠ 缺图"));
					missingItem->setToolTip(techTip);
					_imageTable->setItem(row, 1, missingItem);
				}
				auto* actions = new QWidget(_imageTable);
				auto* btnRow = new QHBoxLayout(actions);
				btnRow->setContentsMargins(0, 0, 0, 0);
				auto* grabBtn = new QPushButton(QStringLiteral("抓取"), actions);
				auto* importBtn = new QPushButton(QStringLiteral("导入"), actions);
				auto* clearBtn = new QPushButton(QStringLiteral("删除"), actions);
				grabBtn->setToolTip(QStringLiteral(
					"抓取当前视口画面（手动/派生工况=抓现状态；自动工况在\u201c自动截图\u201d"
					"开启时按对应设置对齐抓取）"));
				btnRow->addWidget(grabBtn);
				btnRow->addWidget(importBtn);
				btnRow->addWidget(clearBtn);
				_imageTable->setCellWidget(row, 2, actions);
				//【补丁 2026-11-19：点谁抓谁】闭包捕获构建期路由身份（slotIdx,si 子图序）
				connect(grabBtn, &QPushButton::clicked, this,
					[this, row, slotIdx, si]() { slot_grabImage(row, slotIdx, si); });
				connect(importBtn, &QPushButton::clicked, this,
					[this, row, slotIdx, si]() { slot_importImage(row, slotIdx, si); });
				connect(clearBtn, &QPushButton::clicked, this,
					[this, row, slotIdx, si]() { slot_clearImage(row, slotIdx, si); });
				//题注列：子图级录入（【图片槽工况化】读=工况尾段键优先回退剥尾段
				//旧键；写经 itemChanged 落 scopedSubKey 同形键；空=导出时该子图
				//captions[] 缺省）
				QTableWidgetItem* captionItem =
					new QTableWidgetItem(subCaptionValue(slot.key, subKey));
				captionItem->setToolTip(QStringLiteral("子图题注（留空=缺省）\n\n") + techTip);
				_imageTable->setItem(row, 3, captionItem);
				//【前处理视口截图支持】来源列（同槽各子图行同键——切任一行即整槽生效）
				_imageTable->setCellWidget(row, 4, makeSrcCombo(slot.key));
			}
			//追加行：[抓取]/[导入]=追加下一编号子图（无[删除]）
			{
				const int row = _imageTable->rowCount();
				//【补丁 2026-11-19：截图槽三缺陷①】追加行同缺 insertRow（同根因）补齐
				_imageTable->insertRow(row);
				_imageRowSlotIdx.append(slotIdx);
				_imageRowSubNo.append(-2);
				_imageRowBannerFirstSlot.append(-1);   //【子图管理对话框】追加行无通栏路由身份
				const QString nextLetter = dynSubLetter(letters.size());
				const QString disp = slot.figureNo + nextLetter;
				QTableWidgetItem* keyItem = readOnlyItem(
					QStringLiteral("＋ 追加子图 → %1").arg(disp));
				keyItem->setToolTip(QStringLiteral("动态子图槽（Q1 语义修订）：用户截取/导入几张"
					"生成几张，按 a/b/c… 顺序编号；[抓取]/[导入]即追加下一编号 %1").arg(disp));
				_imageTable->setItem(row, 0, keyItem);
				_imageTable->setItem(row, 1, readOnlyItem(QStringLiteral("-")));
				auto* actions = new QWidget(_imageTable);
				auto* btnRow = new QHBoxLayout(actions);
				btnRow->setContentsMargins(0, 0, 0, 0);
				auto* grabBtn = new QPushButton(QStringLiteral("抓取"), actions);
				auto* importBtn = new QPushButton(QStringLiteral("导入"), actions);
				grabBtn->setToolTip(QStringLiteral(
					"抓取当前视口画面追加下一子图（手动/派生工况=抓现状态；自动工况在"
					"\u201c自动截图\u201d开启时按对应设置对齐抓取）"));
				btnRow->addWidget(grabBtn);
				btnRow->addWidget(importBtn);
					_imageTable->setCellWidget(row, 2, actions);
					//【补丁 2026-11-19：点谁抓谁】追加行闭包捕获构建期身份（slotIdx,-2）
					connect(grabBtn, &QPushButton::clicked, this,
						[this, row, slotIdx]() { slot_grabImage(row, slotIdx, -2); });
					connect(importBtn, &QPushButton::clicked, this,
						[this, row, slotIdx]() { slot_importImage(row, slotIdx, -2); });
				_imageTable->setItem(row, 3, readOnlyItem(QStringLiteral("-")));
				_imageTable->setCellWidget(row, 4, makeSrcCombo(slot.key));
			}
		};
		for (int oi = 0; oi < ordered.size(); ++oi)
		{
			const int row = _imageTable->rowCount();
			const int slotIdx = ordered.at(oi).first;
			if (slotIdx < 0)
			{
				//分组通栏行（FR-12；【补丁 2026-11-19：动态语义统一】全部图号组
				//动态文案——计数=已截子图数（Σ 组内各槽子图序），0 张=明示未截+
				//追加指引；"共 n 个子图位"固定计数（锚点数≠用户数据）全面废止）
				const QString fig = ordered.at(oi).second;
				int n = 0;
				int captured = 0;
				int firstSlot = -1;   //【子图管理对话框】组内首槽下标（通栏行入口路由身份）
				QStringList caps;
				for (int gsi = 0; gsi < _imageSlots.size(); ++gsi)
				{
					const ImageSlot& s = _imageSlots.at(gsi);
					if (s.figureNo != fig)
						continue;
					if (firstSlot < 0)
						firstSlot = gsi;
					++n;
					const QStringList letters = dynSubLetters(s);
					captured += letters.size();
					caps.append(letters);
				}
				_imageTable->insertRow(row);
				//多槽同图号（旧四格容器未重消化形态）：各槽独立 a/b/c 追加，序字母
				//跨槽会重复——计数照实、字母清单仅单槽组展示
				//【图片槽工况化 2026-11-20】图号行文案带工况语境：具体工况视图=行文
				//注明当前工况（本行子图计数/追加=当前工况独立集合）；通配/无工况态=
				//原文（简洁）
				const QString figDisp
					= (!_currentCase.isEmpty()
						&& _currentCase != wildcardAllAutoCaseLabel())
					? fig + QStringLiteral("（%1）").arg(_currentCase) : fig;
				QTableWidgetItem* banner =
					captured <= 0
					? readOnlyItem(QStringLiteral(
						"▍%1：已截 0 张（抓取/导入将按 a/b/c… 追加）").arg(figDisp))
					: (n == 1
						? readOnlyItem(QStringLiteral("▍%1：已截 %2 张（%3）")
							.arg(figDisp).arg(captured).arg(caps.join(QStringLiteral("/"))))
						: readOnlyItem(QStringLiteral("▍%1：已截 %2 张")
							.arg(figDisp).arg(captured)));
				banner->setBackground(QColor(0xE8, 0xF4, 0xE8));
				banner->setToolTip(QStringLiteral("动态子图槽（Q1 语义修订）：一个图号=报告一个"
					"图片位置，子图列表运行时动态生成——抓取/导入几张生成几张，按 a/b/c… 顺序"
					"编号；删除单张按编号重排（描述随行迁移）；截图按图号命名（%1<子图序>.png）\n"
					"双击本行或点[编辑子图…]打开子图管理（缩略图/描述/删除/追加）").arg(fig));
				//【子图管理对话框 2026-11-19】通栏行入口：末列[编辑子图…]（0..倒数第2列
				//合并为通栏文字区；0 张同样提供——打开后可在对话框内抓取/导入追加第一张）。
				//按钮路由身份=构建期捕获的组内首槽下标（点谁抓谁同款闭包捕获）
				const int spanCols = _imageTable->columnCount() - 1;
				_imageTable->setSpan(row, 0, 1, spanCols);
				_imageTable->setItem(row, 0, banner);
				auto* editSubsBtn = new QPushButton(QStringLiteral("编辑子图…"), _imageTable);
				editSubsBtn->setToolTip(QStringLiteral(
					"打开「%1」子图管理：缩略图预览/子图描述编辑/删除重排/抓取与导入追加").arg(fig));
				fitBtnMinWidth(editSubsBtn);
				_imageTable->setCellWidget(row, spanCols, editSubsBtn);
				if (firstSlot >= 0)
				{
					connect(editSubsBtn, &QPushButton::clicked, this,
						[this, firstSlot]() { slot_editDynSubs(firstSlot); });
				}
				else
				{
					editSubsBtn->setEnabled(false);
					editSubsBtn->setToolTip(QStringLiteral("该图号组无可用图片槽声明"));
				}
				_imageRowSlotIdx.append(-1);
				_imageRowSubNo.append(-1);
				_imageRowBannerFirstSlot.append(firstSlot);
				continue;
			}
			const ImageSlot& slotRef = _imageSlots.at(slotIdx);
			//【补丁 2026-11-19：动态语义统一】图号槽一律动态行组（子图行+追加行），
			//不再区分 digest subs 标记——单锚点图号同样"截几张生成几张"；无图号槽
			//维持基行（旧语义，appendSlotRow）
			if (!slotRef.figureNo.isEmpty())
				appendDynSlotRows(slotIdx);
			else
				appendSlotRow(slotIdx);
		}
		//防御断言（补丁 2026-11-18，用户实测零行退化）：_imageSlots 非空但本次重建
		//零行（分组路径回归/未知退化）→回退平铺路径整表重建——任何情况下 Tab3 不允许零行
		if (_imageTable->rowCount() == 0 && !_imageSlots.isEmpty())
		{
			_imageTable->setRowCount(0);
			_imageRowSlotIdx.clear();
			_imageRowSubNo.clear();
			_imageRowBannerFirstSlot.clear();   //【子图管理对话框】并行映射随回退重建同清
			for (int i = 0; i < _imageSlots.size(); ++i)
			{
				const ImageSlot& s = _imageSlots.at(i);
				if (!s.figureNo.isEmpty())   //【补丁 2026-11-19：动态语义统一】同主路
					appendDynSlotRows(i);
				else
					appendSlotRow(i);
			}
		}
		_buildingImageTable = false;
		_slotDriftNotified = false;   //【补丁 2026-11-19：三缺陷③】重建后按钮身份必然新鲜
		                              //（根因①insertRow 修复）——漂移防抖窗口按重建周期复位
		setImageActionsEnabled(_viewportAvailable && !_exporting);
		updateGrabButtonsForPilot();   //批次 C：重建后按试点开关态恢复抓取钮文案
	}

	void mStrengthReportDlg::setImageActionsEnabled(bool grabEnabled)
	{
		//T-23/D-13：无激活视口→[抓取]禁用、[导入]/[清除]仍可用；导出中全部禁用。
		//【前处理视口截图支持】前处理来源槽的[抓取]可用性独立判据=_preViewportAvailable
		//（前处理画面抓取不依赖后处理视口在位）
		for (int row = 0; row < _imageTable->rowCount(); ++row)
		{
			bool rowGrabEnabled = grabEnabled;
			const int slotIdx = _imageRowSlotIdx.value(row, -1);
			if (slotIdx >= 0 && slotIdx < _imageSlots.size()
				&& slotIsPreSource(_imageSlots.at(slotIdx).key))
			{
				rowGrabEnabled = _preViewportAvailable && !_exporting;
			}
			if (QPushButton* grabBtn = imageActionBtn(_imageTable, row, 0))
				grabBtn->setEnabled(rowGrabEnabled);
			if (QPushButton* importBtn = imageActionBtn(_imageTable, row, 1))
				importBtn->setEnabled(!_exporting);
			if (QPushButton* clearBtn = imageActionBtn(_imageTable, row, 2))
				clearBtn->setEnabled(!_exporting);
		}
	}

	//【前处理视口截图支持 2026-11-19】槽视口来源判定（配置键缺失="post"缺省锚；
	//大小写不敏感容错手编配置）
	bool mStrengthReportDlg::slotIsPreSource(const QString& slotKey) const
	{
		return _config.imageViewportSource.value(slotKey, QStringLiteral("post"))
			.compare(QStringLiteral("pre"), Qt::CaseInsensitive) == 0;
	}

	void mStrengthReportDlg::slot_grabImage(int row, int slotIdxExpect, int subNoExpect)
	{
		if (_exporting || row < 0 || row >= _imageRowSlotIdx.size())
			return;
		//【补丁 2026-11-19：截图槽三缺陷②·点谁抓谁】路由身份=按钮构建期捕获的
		//（slotIdxExpect,subNoExpect），不再事后按行号解析目标——表重建/行漂移永不
		//改变抓取落图号；slotIdxExpect<0=旧调用形态回退行映射（兼容锚）
		int slotIdx = slotIdxExpect;
		if (slotIdx < 0)
			slotIdx = _imageRowSlotIdx.at(row);
		if (slotIdx < 0 || slotIdx >= _imageSlots.size())
			return;   //分组通栏行/越界防御
		//批次 C：对齐抓取进行中→拒绝并发重入（等待循环期间用户事件仍在派发）
		if (_alignBusy)
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]对齐抓取进行中，请等待当前抓取完成"), true);
			return;
		}
		//【docx-report-5fixes FR-C1】运行时拦截弹窗（原"手动工况无云图帧，不能抓取
		//当前视口"闸）整体摘除——手动/派生工况当前态 [抓取]=抓当前视口现状态（闸门
		//放开后该分支不可达，防御性保留=静默放行）；前处理来源槽判定保留（视口链分流）
		const bool preGrab = slotIsPreSource(_imageSlots.at(slotIdx).key);
		switchProjectConfigIfNeeded();   //CB-01：防信号缺失时截图落错项目配置/目录
		//【补丁 2026-11-19：截图槽三缺陷③（用户实测：连续抓取无反应）】切换链可能整表
		//重建（echoConfigToUi→rebuildImageTable）——行映射与点击身份漂移时此前静默
		//return（无任何反馈=实测"界面无反应"缺陷面）；现=显式告警+整表重建，用户重试
		//即路由到重建后同身份行。一致（常态）=继续
		if (_exporting || row < 0 || row >= _imageRowSlotIdx.size()
			|| _imageRowSlotIdx.at(row) != slotIdx
			|| (row < _imageRowSubNo.size() && subNoExpect != -99
				&& _imageRowSubNo.at(row) != subNoExpect))
		{
			//【补丁 2026-11-19：截图槽三缺陷③（文案人话化+防抖）】实现词"行 N 映射
			//漂移"废止（用户视角无意义）；同一重建周期连续触发只提示一次
			//（_slotDriftNotified，rebuildImageTable 收口复位——根因①修复后漂移不再
			//发生，本分支仅作兜底）
			if (!_slotDriftNotified)
			{
				_slotDriftNotified = true;
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]截图槽列表已刷新，请重新点击[抓取]"), true);
			}
			rebuildImageTable();
			return;
		}
		const QString key = _imageSlots.at(slotIdx).key;
		//【Q1 动态子图】行→子图序解析：>=0=替换该张；-2=追加行（追加下一编号）；
		//-1=基行（旧链不变）。动态行存图键="<key>#<序>"（含 |case| 变体）
		int subNo = -1;
		if (row < _imageRowSubNo.size())
			subNo = _imageRowSubNo.at(row);
		QString storeKey = key;
		if (subNo >= 0 || subNo == -2)
		{
			const int effIdx = (subNo >= 0)
				? subNo : dynSubLetters(_imageSlots.at(slotIdx)).size();
			storeKey = key + QStringLiteral("#") + dynSubLetter(effIdx);
		}
		_grabSlotIdx = slotIdx;
		//页签④水印开关即时生效（Q2-4=A 全局档）：抓取时直读控件当前态（QMap 追溯供查询）
		const bool watermarkOff = _watermarkOffChk->isChecked();
		//试点开关（默认关）：关闭=一期手动抓取链（T-21 时序，与批次 C 前交互逐字节一致）；
		//开启=对齐抓取四步流程（08 §2.5，映射/D3-3+等就绪/C-1+同步上屏/防抖+复用抓取链）；
		//【Q1 动态子图】动态行（替换/追加）恒走手动链——对齐四步按槽键取映射与回写，
		//子图键回写面不同，试点链不覆盖（交互简化）；
		//【前处理视口截图支持】前处理来源槽恒走手动链（无帧维对齐语义）；
		//【docx-report-5fixes FR-C1/T6 主落点】手动/派生工况恒走手动链——手动工况无帧、
		//派生工况不进对齐链（01 非目标 2），对齐四步（映射/回放）不适用；判据=
		//isManualOrDerivedCurrentCase() 单点（排除语义钉死见 Dlg.h 注——空/通配/未命中
		//清单=false，试点链既有放行面零漂移）
		const bool pilot = _semiAutoChk->isChecked() && subNo == -1 && !preGrab
			&& !isManualOrDerivedCurrentCase();
		QString outPath;
		QString err;
		QString warn;
		bool ok = false;
		if (pilot)
		{
			_alignBusy = true;
			//LG-10（UB-06）：对齐抓取 5s 等待循环期间同步禁用全局重入入口（嵌套事件循环
			//仍派发用户输入——导入模板/映射设置等模态子对话框可嵌套在等待循环之上"套娃"，
			//校验/保存/导出与视口抓取互踩）。页签整体+顶部入口+底部按钮禁用，等待结束恢复
			//（底部导出钮使能经 R3P-01 单点刷新恢复）
			_tabs->setEnabled(false);
			_browseContainerBtn->setEnabled(false);
			_importTemplateBtn->setEnabled(false);
			_revalidateBtnTop->setEnabled(false);
			_revalidateBtnBottom->setEnabled(false);
			_saveConfigBtn->setEnabled(false);
			_exportBtn->setEnabled(false);
			ok = grabWithAlign(row, watermarkOff, outPath, err, &warn);
			_tabs->setEnabled(true);
			_browseContainerBtn->setEnabled(true);
			_importTemplateBtn->setEnabled(true);
			_revalidateBtnTop->setEnabled(true);
			_revalidateBtnBottom->setEnabled(true);
			_saveConfigBtn->setEnabled(true);
			updateAutoPreviewUi();
			_alignBusy = false;
		}
		else
		{
			//【工况感知/FR-13①】手动抓取传图号命名 Hint（图6.png/图6a.png/图6_工况二.png；
			//旧容器无 figure_no=空 Hint=旧命名降级，FR-13③）；
			//【Q1 动态子图】动态行 Hint=图N+当前行子图序（追加行=下一编号）
			QString hint;
			if (subNo >= 0 || subNo == -2)
			{
				const ImageSlot& dslot = _imageSlots.at(slotIdx);
				if (!dslot.figureNo.isEmpty())
				{
					QString name = dslot.figureNo + storeKey.section(QStringLiteral("#"), -1);
					//【A-G10 修复】前处理来源槽（动态行）同不拼工况后缀（pre 命名与工况无关）
					//【补丁 2026-11-20：图片槽工况化隔离修复（用户实测）】pre 动态行同拼
					//工况后缀——工况化后 pre 子图集合按（槽×工况）独立存储，而 Hint 命名
					//分支落盘"同名覆盖"（Collector :957-969 一槽一当前图）；两工况同序子图
					//Hint 同名（图4a.png）=后抓覆盖先抓的文件（先工况集合指向的文件内容
					//被静默换图）。文件名区分工况=隔离语义的必要配套（仅文件名，键面
					//A-G10 语义由存储键承载）
					if (_caseList.size() > 1 && !_currentCase.isEmpty()
						&& _currentCase != wildcardAllAutoCaseLabel())
						name += QStringLiteral("_") + _currentCase;
					static const QString illegalD = "\\/:*?\"<>|";
					for (QChar& ch : name)
					{
						if (illegalD.contains(ch))
							ch = QChar::fromLatin1('_');
					}
					hint = name.trimmed();
				}
			}
			else
			{
				hint = currentFigureFileName(_imageSlots.at(slotIdx));
			}
			ok = mStrengthReportCollector::saveViewportScreenshot(key, this, watermarkOff,
				outPath, err, &warn, hint,
				preGrab ? QStringLiteral("pre") : QStringLiteral("post"));
			if (!hint.isEmpty())
			{
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
					QStringLiteral("[强度报告]槽「%1」图号命名：%2.png").arg(storeKey, hint), true);
			}
		}
		if (!warn.isEmpty())
		{
			//09 §0.2：rend 为空等开关失效告警（带水印抓取不阻断）
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(warn), true);
		}
		if (!ok)
		{
			//无假图原则（FR-221）：超时/中止/失败→不落图，槽保持原状（回退手动提示已含于 err）
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
				QStringLiteral("[强度报告]%1").arg(err), true);
			_resultMessages->appendPlainText(err);
			return;
		}
		//【工况感知/FR-14】成功路径写工况维键：具体工况=槽键|case|<当前工况>（覆盖通配），
		//通配视图=槽键（存量形态，O6）；【Q1 动态子图】动态行=子图键"<key>#<序>"
		//【补丁 2026-11-20：图片槽工况化隔离修复（用户实测）】pre 图号槽动态行（子图
		//键写）同按当前工况落尾段键（原 pre 恒通配=用户实测"工况 A 的图 4 工况 B 也有"
		//根源）；pre 基行（无图号槽旧链）保持通配键不变（本补丁范围=图号槽子图集合，
		//非图号槽 FR-14 既有口径零变化）
		const bool subKeyWrite = (storeKey != key);
		const QString caseSuffix
			= (_currentCase.isEmpty()
				|| _currentCase == wildcardAllAutoCaseLabel()
				|| (preGrab && !subKeyWrite))
			? QString() : QStringLiteral("|case|") + _currentCase;
		const QString pathKey = (storeKey == key ? key : storeKey) + caseSuffix;
		_config.imagePaths.insert(pathKey, outPath);
		_config.imageWatermarks.insert(key, watermarkOff);   //Q2-4 逐槽追溯（水印档=槽级不分工况）
		//B-204（C13 裁定④）：试点抓取=入待确认键集（导出成功汇总计数提示行数据面）；
		//手动抓取=替换确认语义，移除键集
		if (pilot)
			_pendingConfirmKeys.insert(key);
		else
			_pendingConfirmKeys.remove(key);
		if (storeKey != key)
		{
			//【Q1 动态子图】动态行抓取成功→整表重建（追加行=新子图行落位；
			//替换行=缩略图刷新），消息带追加语义
			//【补丁 2026-11-19：截图槽三缺陷②·一致性日志】消息同时给出图号+子图序
			//显示名（"图8a"）与路由槽键，用户可即时核对"点谁抓谁"落点
			rebuildImageTable();
			refreshMissingStatusLine();   //【D-F6 修复】补图成功→缺项计数/状态行同步
			//【审计R1 E-06】图记录即时落盘（防"抓完就走"旅程丢图，三行模式同
			//slot_deleteMaterialRow；抓取链批量自动路径不在此面）
			{
				QString saveErr;
				if (!_config.save(saveErr) && !saveErr.isEmpty())
					MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
						QStringLiteral("[强度报告]%1").arg(saveErr), true);
			}
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
				QStringLiteral("[强度报告]子图「%1」（显示图号：%2）截图已保存：%3")
					.arg(storeKey,
						_imageSlots.at(slotIdx).figureNo
							+ storeKey.section(QStringLiteral("#"), -1),
						outPath), true);
			return;
		}
		//试点抓取=缩略图回显+"待确认"标记（08 §2.5 步4：人工核对=防假图静默入包最后闸）；
		//手动抓取=一期"已就绪"文案不变（试点关闭回归锚点）
		QTableWidgetItem* item = readOnlyItem(pilot
			? QStringLiteral("已抓取·待确认") : QStringLiteral("已就绪"));
		item->setIcon(QIcon(outPath));
		item->setToolTip(outPath + QStringLiteral("\n截图档：") + (watermarkOff
			? QStringLiteral("无水印（交付版）") : QStringLiteral("带水印")));
		_imageTable->setItem(row, 1, item);
		refreshMissingStatusLine();   //【D-F6 修复】补图成功→缺项计数/状态行同步
		//【审计R1 E-06】图记录即时落盘（三行模式同 slot_deleteMaterialRow——手动/
		//派生工况"抓完就关向导"旅程不再丢图记录；试点/手动抓取同路径覆盖）
		{
			QString saveErr;
			if (!_config.save(saveErr) && !saveErr.isEmpty())
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(saveErr), true);
		}
		MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
			QStringLiteral("[强度报告]槽「%1」截图已保存：%2%3").arg(key, outPath,
				watermarkOff ? QStringLiteral("（无水印档）") : QString()), true);
	}

	//——二期批次 C：半自动试点"对齐抓取"（FR-221，08 §2.5 四步；09 §0.3/§4.5）——
	bool mStrengthReportDlg::grabWithAlign(int row, bool watermarkOff,
		QString& outPath, QString& err, QString* warn)
	{
		//【工况感知】槽键经 _grabSlotIdx（行→槽映射；行参=表格行供按钮寻址）
		if (_grabSlotIdx < 0 || _grabSlotIdx >= _imageSlots.size())
		{
			err = QStringLiteral("槽定位失效，对齐抓取已中止（请重试）");
			return false;
		}
		const QString key = _imageSlots.at(_grabSlotIdx).key;
		//【前处理视口截图支持 2026-11-19】前处理来源槽早分流：前处理画面无帧维对齐
		//语义（映射/回放/frameChanged 等待链不适用）——激活前处理视口（与用户运行时
		//切视口同链 VMManager::activatePreViewport，mViewTreeFunction 静态同名包装
		//既有先例）→上屏同步（与 post 链步3 同序）→复用抓取链（pre 来源参数化）
		//【前处理跨模型激活修复 2026-11-19】激活改 activatePreViewportGlobal（跨模型）；
		//激活前快照项目标识经 projectIdHint 下传（本函数先切模型，激活后取必为空）；
		//saveViewportScreenshot 内部抓后恢复原激活视口（恢复链以入口视口为基准——本函数
		//切换发生在其入口前，故此处再以本函数入口视口兜底恢复一次，两段恢复幂等）
		if (slotIsPreSource(key))
		{
			const QString snapProjectId = mStrengthReportCollector::currentProjectId();
			const int entryViewportId = VMManager->currentViewportID();
			VMManager->activatePreViewportGlobal();
			QWidget* preWin = getCVM->getPreViewportWidget();
			mxr::CCSMRendWidget* preRend = getCVM->getPreRenderWidget();
			if (preWin == nullptr && preRend == nullptr)
			{
				err = QStringLiteral("无前处理视口，对齐抓取已中止（请改用手动抓取）");
				return false;
			}
			QWidget* syncHost = (preWin != nullptr) ? preWin : preRend;
			syncHost->update();
			QApplication::processEvents();
			syncHost->grab();
			QEventLoop preDebounce;
			QTimer::singleShot(200, &preDebounce, &QEventLoop::quit);
			preDebounce.exec();
			const bool grabOk = mStrengthReportCollector::saveViewportScreenshot(key, this, watermarkOff,
				outPath, err, warn, currentFigureFileName(_imageSlots.at(_grabSlotIdx)),
				QStringLiteral("pre"), snapProjectId);
			if (entryViewportId > 0 && entryViewportId != VMManager->currentViewportID())
				VMManager->activateViewportByID(entryViewportId);   //用户上下文还原（幂等兜底）
			return grabOk;
		}
		//渲染会话可达性前置（信号不可达=与超时回退同口径中止，R2-7 降级面）
		REBUILD_PostRend* rend = getCVM->getPostRenderWidget();
		if (rend == nullptr)
		{
			err = QStringLiteral("无激活后处理视口，对齐抓取已中止（请改用手动抓取）");
			return false;
		}
		//只调用既有门面（getPostRender 先例 mPost3DResult.cpp:5774；不触碰他人并行编辑文件）
		std::shared_ptr<mxr::REBUILD_PostRender> postRender = rend->getPostRender();
		if (postRender == nullptr)
		{
			err = QStringLiteral("3D 渲染不可用，对齐抓取已中止（请改用手动抓取）");
			return false;
		}
		//动画播放中中止试点抓取（C-1：动画步进信号 PlayAdvance 不作就绪判据的入口闸）
		if (postRender->playbackState() == mxr::PlaybackState::Playing)
		{
			err = QStringLiteral("动画播放中，对齐抓取已中止（请先停止动画或改用手动抓取）");
			return false;
		}
		//步1 目标对齐（08 §2.5/D3-3）：映射表首版仅帧标识；空映射槽=跳过切换与等待
		//（用户先在主窗口手动切好目标画面再点抓取）——直接走下方同步抓取段
		//步1 目标对齐（08 §2.5/D3-3；三期批次 C 映射升级）：帧标识取法=四元组映射帧维优先
		//（slotMappings，13 §4.2）→旧 slotFrameMap int 形态兼容回退（R3-9）；空映射槽=跳过
		//切换与等待（用户先在主窗口手动切好目标画面再点抓取）——直接走下方同步抓取段。
		//试点"对齐抓取"仍仅帧维应用（12 §2.5①：试点四步语义不变——变量对齐=三期批量链）
		int targetFrame = -1;
		{
			//【R1-F4/FR-14】帧取法按（当前工况×槽）：具体工况记录优先（键=槽键
			//|case|<当前工况>），无具体记录回退通配键——此前恒读通配键，差异化
			//具体记录在对齐抓取链不生效
			const QString curKey = (_currentCase.isEmpty()
				|| _currentCase == wildcardAllAutoCaseLabel())
				? key : key + QStringLiteral("|case|") + _currentCase;
			QJsonObject quad = _config.slotMappings.value(curKey);
			if (quad.isEmpty())
				quad = _config.slotMappings.value(key);
			if (!quad.isEmpty())
				targetFrame = quad.value(QStringLiteral("frame")).toInt(-1);
		}
		if (targetFrame <= 0)
			targetFrame = _config.slotFrameMap.value(key, -1);
		const bool haveMapping = targetFrame > 0;
		if (haveMapping)
		{
			bool received = false;
			bool aborted = false;
			QEventLoop waitLoop;
			//C-1 硬约束②：订阅 connect 必须先于切换指令——同线程 direct connection 在切换
			//调用栈内同步发射（slot_changedFrame→seekFrame(fi,UserSeek,emit=true)），先切后连
			//必漏收→恒 5s 假超时（09 §0.3）
			const QMetaObject::Connection readyConn = connect(postRender.get(),
				&mxr::REBUILD_PostRender::frameChanged, this,
				[&received, targetFrame](int frameId, mxr::FrameChangeSource source)
				{
					//C-1 硬约束①：frameId==目标帧 且 source==UserSeek 双过滤——动画步进
					//（step 恒发含同帧）/他人切帧不提前放行等待，防抓到错帧（09 §0.3）
					if (frameId == targetFrame && source == mxr::FrameChangeSource::UserSeek)
						received = true;
				});
			//切换指令=与用户手动操作完全相同的既有切帧链：MechCommon 全局信号 changedFrame→
			//云图面板 slot_changedFrame（面板构造期连接，mPost3DResult.cpp:631）→
			//seekFrame(fi, UserSeek, emit=true)——零触碰面板文件（调用先例 mPostAdvancedQuery.cpp:413）
			MechCommon::mMechGlobalSignals::getInstance()->changedFrame(targetFrame);
			//direct 同步发射时 received 可能已置位；异步收敛（目标帧未装载经 frameReady 重入
			//seek）或链路不可达场景走等待循环
			if (!received)
			{
				//步2 等待画面就绪（FR-221）：等待态仅置灰不切按钮文字（FR-05/WO-5 改法A：
				//原"等待画面…"文案 L4 裁~8px/L5 裁~17px 根因消除），提示移 _statusLabel；
				//上限 5s（09 定值）→超时不抓取回退手动（无假图）。QPointer 守护：等待期间
				//视口关闭可触发 rebuildImageTable 删除重建行控件，恢复使能前必须判空
				QPointer<QPushButton> grabBtn = imageActionBtn(_imageTable, row, 0);
				const QString prevStatus = _statusLabel->text();   //FR-05：状态行快照（配对清除用）
				if (grabBtn != nullptr)
				{
					grabBtn->setEnabled(false);
				}
				//FR-05：等待提示走既有 RichText 状态行（灰 span 与 rebuildCaseScopeUi/
				//updateEntryMsgLabel 灰色提示行同款——B-09 行号引证改符号引证）；
				//末段"等待画面…"为 E10 清除守卫判据片段，改词须两处同步
				_statusLabel->setText(QStringLiteral(
					"<span style='color:#606060;'>槽「%1」等待画面…</span>").arg(key));
				_alignAborted = false;
				_alignLoop = &waitLoop;   //视口关闭/对话框关闭→abortAlignWait→立即中止（B-6①）
				const QMetaObject::Connection loopConn = connect(postRender.get(),
					&mxr::REBUILD_PostRender::frameChanged, this,
					[&waitLoop, targetFrame](int frameId, mxr::FrameChangeSource source)
					{
						if (frameId == targetFrame && source == mxr::FrameChangeSource::UserSeek)
							waitLoop.quit();
					});
				QTimer waitTimer;
				waitTimer.setSingleShot(true);
				connect(&waitTimer, &QTimer::timeout, &waitLoop, &QEventLoop::quit);
				waitTimer.start(5000);
				waitLoop.exec();
				_alignLoop = nullptr;
				disconnect(loopConn);
				if (grabBtn != nullptr)
				{
					grabBtn->setEnabled(_viewportAvailable && !_exporting);
				}
				//FR-05：提示清除与置灰严格配对（三条退出路径：就绪/5s超时/中止全部线性收敛
				//至此，aborted 的 return false 在其后）。守卫：等待期若被在飞 probe 的
				//applyLoadState 覆盖，不回写陈旧快照；提示片段仍在才清除——判据片段须与
				//上方 E9 提示尾段同步（S-1）
				if (_statusLabel->text().contains(QStringLiteral("等待画面…")))
					_statusLabel->setText(prevStatus);
				aborted = _alignAborted;
			}
			disconnect(readyConn);
			if (aborted)
			{
				err = QStringLiteral("视口或对话框已关闭，对齐抓取已中止（未生成截图）");
				return false;
			}
			if (!received)
			{
				err = QStringLiteral("视口画面未就绪（等待超时），已回退手动抓取；"
					"本槽未生成截图，请确认对应设置的帧号或改用手动抓取");
				return false;
			}
		}
		//步3 就绪后上屏同步（09 §0.3/D3-4 定版序）：frameChanged 发于场景图 bind 后、
		//paintGL 前存在上屏时差——update+processEvents 一轮→同步 grab()（QWidget::grab 对
		//QOpenGLWidget 是同步 GL 渲染=上屏同步原语，兼一期预热）→200ms 防抖（DWM 合成滞后，
		//D3-4 初值，S6 真机实测回填）
		QWidget* subwin = getCVM->activatePostViewport();
		if (subwin == nullptr)
		{
			err = QStringLiteral("无激活后处理视口，对齐抓取已中止（请改用手动抓取）");
			return false;
		}
		subwin->update();
		QApplication::processEvents();
		subwin->grab();
		QEventLoop debounceLoop;
		QTimer::singleShot(200, &debounceLoop, &QEventLoop::quit);
		debounceLoop.exec();
		//步4 抓取：复用 §0.2 同一抓取链（含水印开关语义，logo 守卫同 RAII 收口——C-5）。
		//【R1-F4】补传图号命名 Hint：D-06 默认开=手动[抓取]恒走本对齐链，此前无 Hint
		//恒落 <槽键>/pic_N.png 旧命名——图号命名（FR-13①）在默认配置下不可达；
		//旧容器 figure_no 空=空 Hint=旧命名降级（FR-13③）
		return mStrengthReportCollector::saveViewportScreenshot(key, this, watermarkOff,
			outPath, err, warn, currentFigureFileName(_imageSlots.at(_grabSlotIdx)));
	}

	void mStrengthReportDlg::abortAlignWait()
	{
		//B-6①：等待期间视口关闭/移除/对话框关闭→立即中止试点等待（无落图、无假超时）。
		//仅在有活跃等待循环时生效（_alignLoop 非空）；旗标由 grabWithAlign 于循环前复位
		if (_alignLoop != nullptr)
		{
			_alignAborted = true;
			_alignLoop->quit();
		}
		//三期批次 C：批量截图等待循环同漏斗中止（R3-7——abort 既有通道扩展到批量级，
		//中止剩余槽留空+原因分类，绝不阻塞导出）
		if (_autoCapture != nullptr)
			_autoCapture->abortBatch();
	}

	void mStrengthReportDlg::updateGrabButtonsForPilot()
	{
		if (_imageTable == nullptr)
			return;
		const QString text = _semiAutoChk != nullptr && _semiAutoChk->isChecked()
			? QStringLiteral("对齐抓取") : QStringLiteral("抓取");
		for (int row = 0; row < _imageTable->rowCount(); ++row)
		{
			if (QPushButton* grabBtn = imageActionBtn(_imageTable, row, 0))
				grabBtn->setText(text);
		}
	}

	void mStrengthReportDlg::slot_semiAutoToggled(bool on)
	{
		_mappingBtn->setEnabled(on);      //试点关闭=映射入口禁用（08 §3.2 开关关闭回归锚点）
		updateGrabButtonsForPilot();
		_config.semiAutoGrab = on;        //即时生效（与页签④水印开关同口径，随配置持久化）
		_config.autoCapture = on;         //三期批次 C/O3-2：开关合一镜像（autoCapture=权威键）
		refreshCaptureRows();             //Tab0 截图槽列表/提示行随开关刷新
		if (on)
		{
			//12 §2.5③：试点一次性提示升级为"批量完成后请逐槽核对缩略图"
			QMessageBox::information(this, QStringLiteral("自动截图"),
				QStringLiteral("自动截图已开启：一键导出将按「对应设置」逐槽批量截图"
					"（单槽失败留空不阻塞导出）。\n"
					"批量抓取完成后请逐槽核对缩略图；期间请勿操作 3D 视口。"));
		}
	}

	//【R2-G3】自动工况候选单一来源函数（声明见 Dlg.h）——映射对话框归属下拉/行数据
	//工况候选/行校验（writeRows）与导出执行展开（slot_export）共用本取数通道，防再次
	//漂移：此前对话框仅 postDB 单源，视口关闭态候选空→_caseList 内合法工况被行校验
	//误拒（导出链本可消费）——接受集（false）⊇执行集（true）为正确 fail-safe 方向
	QStringList mStrengthReportDlg::autoCaseCandidatesDlg(bool forExport) const
	{
		QStringList names;
		const auto appendUnique = [&names](const QString& n)
		{
			if (!n.isEmpty() && !names.contains(n))
				names.append(n);
		};
		for (const CaseEntry& e : _caseList)
		{
			//【04 评审 C1 语义钉死】仅自动工况进候选/展开集——必须显式 ==Auto，禁止
			//机械翻译成 !=Manual（后者会把派生工况放进映射对话框候选与导出执行展开集
			//=wildcard 映射按派生工况逐条展开抓取目标，违反 FR-C2 批量/映射限自动工况）
			if (e.source == CaseSource::Auto)
				appendUnique(e.name);
		}
		//合流 2026-11-19：团队原句 currentPostDbDlg()（postDB 形态）随 db 退役不可用，
		//改用同文件名键版 currentPostNameDlg()（X1 件2 名键化）；slotCaseCandidatesDlg
		//接受名键，postDB 不可达态返回空清单=既有 fallback 语义（_caseList 已先入候选）
		const QStringList postDbNames = slotCaseCandidatesDlg(currentPostNameDlg());
		if (!forExport || names.isEmpty())
		{
			for (const QString& n : postDbNames)
				appendUnique(n);
		}
		return names;
	}

	void mStrengthReportDlg::slot_editSlotFrameMap()
	{
		if (_imageSlots.isEmpty())
		{
			QMessageBox::information(this, QStringLiteral("槽位对应设置"),
				QStringLiteral("当前无已加载规则模板的图片槽声明，请先加载规则模板"
					"（页签③槽位清单由规则模板声明驱动）。"));
			return;
		}
		switchProjectConfigIfNeeded();   //CB-01：【G5 修复】编辑先对齐当前项目配置——此前本
		                                 //函数全链无该项目代币调用（对比 slot_grabImage/
		                                 //slot_importImage 均有），对话框打开期间切项目后
		                                 //[确定]把 A 项目行集写入 B 项目配置并落盘
		const QString editProjectId = _config.projectId();   //【G5 修复】打开时项目代币快照
		                                 //（与批量链 R3X-02 同口径：写入前比对，不一致=放弃）
		QDialog dlg(this);
		//三期批次 C（13 §3 批次 C 页签③行）：既有映射编辑对话框扩为五列（槽键/工况/帧/
		//变量/分量）——四元组写 slotMappings（批次 B 配置面消费）；旧 slotFrameMap int 形态
		//作为帧维预填来源读取（R3-9 兼容），确定后迁移写入四元组
		dlg.setWindowTitle(QStringLiteral("槽位对应设置（槽→工况/帧/变量/分量）"));
		auto* layout = new QVBoxLayout(&dlg);
		layout->addWidget(new QLabel(QStringLiteral(
			"逐槽声明自动截图目标画面：帧=正整数（与主窗口帧号一致）；工况/变量/分量留空"
			"=仅按帧应用；网格图槽变量填 SolidColor 时帧可留空=抓当前帧。\n"
			"全留空=该槽不参与自动截图（一键导出时保持现状）。"), &dlg));
		//【工况感知/O2/FR-14】顶部归属工况选择器：本次编辑的映射归属范围——
		//"全部自动工况"=通配记录（存量键形态，O6）；具体工况=该工况专用记录
		//（键=槽键|case|<工况名>，覆盖通配）。手动归属行的"数据工况"必指自动工况
		//或留空（依据=AutoCapture.cpp:269 校验闸：手动工况名作数据工况会被闸拒绝
		//=E3-8 跳槽留空，前置校验与闸同口径——S1 已落实）
		auto* ownerRow = new QHBoxLayout();
		ownerRow->addWidget(new QLabel(QStringLiteral("归属工况:"), &dlg));
		QComboBox* ownerCombo = new QComboBox(&dlg);
		ownerCombo->addItem(wildcardAllAutoCaseLabel());
		//【R2-G3】候选=autoCaseCandidatesDlg(false) 单一来源（_caseList 非手动 ∪ postDB，
		//序=装配清单在前——原两段循环合并，下拉内容不变）
		QStringList autoCaseNames = autoCaseCandidatesDlg(false);
		for (const QString& n : autoCaseNames)
		{
			if (ownerCombo->findText(n) < 0)
				ownerCombo->addItem(n);
		}
		ownerCombo->setToolTip(QStringLiteral(
			"「全部自动工况」=所有自动工况共享同一截图（共用记录）；\n"
			"选择具体工况=仅该工况章使用差异化截图；手动工况归属行的数据工况须为自动工况或留空。"));
		ownerRow->addWidget(ownerCombo, 1);
		layout->addLayout(ownerRow);
		//归属键解析：通配=槽键；具体=槽键|case|<归属工况>（读回显/写落盘共用）。
		//【R1-F2】键解析按显式归属参数化（ownerMappingKey=当前下拉归属便捷形态）
		//——"保存并切换"在切换后仍需写"切换前"归属的键
		auto mappingKeyFor = [](const QString& owner, const QString& slotKey) -> QString {
			if (owner.isEmpty() || owner == wildcardAllAutoCaseLabel())
				return slotKey;
			return slotKey + QStringLiteral("|case|") + owner;
		};
		auto ownerMappingKey = [mappingKeyFor, ownerCombo](const QString& slotKey) -> QString {
			return mappingKeyFor(ownerCombo->currentText().trimmed(), slotKey);
		};
		auto* table = new QTableWidget(_imageSlots.size(), 5, &dlg);
		table->setHorizontalHeaderLabels(QStringList
		{ QStringLiteral("槽位"), QStringLiteral("工况"), QStringLiteral("帧（正整数）"),
		  QStringLiteral("变量"), QStringLiteral("分量") });
		table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		//S10：数据源快照（postDB 注册面 + guidata 云图当前选中）——新行预填=云图面板
		//当前选中（工况/变量/分量/帧），取不到=留空；候选清单取不到=空下拉（可手输）
		const QString mapPostName = currentPostNameDlg();   // X1 件2：名键化
		QString cloudCase, cloudVar, cloudCompo;
		int cloudFrame = -1;
		{
			REBUILD_PostRend* mapRend = getCVM->getPostRenderWidget();
			mPostGUIData* mapGui = mapRend != nullptr
				? getCVM->getGUIDataByPostRender(mapRend) : nullptr;
			if (mapGui != nullptr)
			{
				cloudCase = mapGui->_cloudCase;
				cloudVar = mapGui->_cloudVarName;
				cloudCompo = mapGui->_cloudCompo;
				cloudFrame = mapGui->_cloudFrame;
			}
		}
		//可编辑下拉工厂：候选+当前文本；存量值不在候选中也插入显示（兼容回填）
		auto makeSlotCombo = [](const QStringList& items, const QString& cur,
			const QString& placeholder)
		{
			QComboBox* cb = new QComboBox();
			cb->setEditable(true);
			cb->addItems(items);
			if (!cur.isEmpty() && cb->findText(cur) < 0)
				cb->addItem(cur);
			cb->setCurrentText(cur);
			if (cb->lineEdit() != nullptr && !placeholder.isEmpty())
				cb->lineEdit()->setPlaceholderText(placeholder);
			return cb;
		};
		//候选刷新（级联用）：重建 items；keep 非法=清空（placeholder 提示按需/可手输）
		auto refreshCombo = [](QComboBox* cb, const QStringList& items, const QString& keep)
		{
			if (cb == nullptr)
				return;
			cb->blockSignals(true);
			cb->clear();
			cb->addItems(items);
			cb->setCurrentText(keep);
			cb->blockSignals(false);
		};
		//【R1-F2】行构建抽为可重载 lambda：归属工况切换→按新归属重载行集
		//（02 §3.4"归属选择器切换→行集按该范围重载"）；rowSnap=行加载快照
		//（脏检测=当前格文本 vs 快照，未保存编辑按 §3.5 三选守卫处理）
		QList<QStringList> rowSnap;
		auto cellTexts = [table](int row) -> QStringList
		{
			QStringList texts;
			for (int col = 1; col <= 4; ++col)
			{
				if (QComboBox* cb = qobject_cast<QComboBox*>(table->cellWidget(row, col)))
					texts.append(cb->currentText().trimmed());
				else
					texts.append(table->item(row, col) != nullptr
						? table->item(row, col)->text().trimmed() : QString());
			}
			return texts;
		};
		auto fillRow = [&](int i)
		{
			const QString key = _imageSlots.at(i).key;
			//预填=四元组优先→旧 int 形态回退（仅帧维）；【工况感知】读归属键
			//（通配/具体工况记录——O2/FR-14）
			const QJsonObject quad = _config.slotMappings.value(ownerMappingKey(key));
			QString caseText, frameText, varText, compoText;
			if (!quad.isEmpty())
			{
				caseText = quad.value(QStringLiteral("case")).toString();
				varText = quad.value(QStringLiteral("var")).toString();
				compoText = quad.value(QStringLiteral("compo")).toString();
				const int f = quad.value(QStringLiteral("frame")).toInt(-1);
				frameText = f > 0 ? QString::number(f) : QString();
			}
			else
			{
				const int mapped = _config.slotFrameMap.value(key, -1);
				frameText = mapped > 0 ? QString::number(mapped) : QString();
			}
			//S10：无既有映射（四元组/旧 int 形态均无）的新行预填=云图面板当前选中；
			//仍有任何存量值则原样回填不动
			if (caseText.isEmpty() && frameText.isEmpty()
				&& varText.isEmpty() && compoText.isEmpty())
			{
				caseText = cloudCase;
				varText = cloudVar;
				compoText = cloudCompo;
				if (cloudFrame > 0)
					frameText = QString::number(cloudFrame);
			}
			//S10：四格改单元格可编辑下拉（手输兜底保留；帧候选=该工况帧序号序列，
			//非正整数仍走确定时既有校验口径）。【R2-G3】数据工况候选改单一来源函数
			//（_caseList 非手动 ∪ postDB）——与 writeRows 行校验接受集同源，postDB
			//不可达态候选不再空（_caseList 内工况可选可过校验）；合流注：mapPostName
			//键取自 X1 件2 名键化，变量/分量候选仍走名键重载（postDB 形态随 db 退役）
			QComboBox* caseCb = makeSlotCombo(autoCaseCandidatesDlg(false), caseText,
				QString());
			QComboBox* frameCb = makeSlotCombo(slotFrameCandidatesDlg(mapPostName, caseText),
				frameText, QStringLiteral("正整数"));
			QComboBox* varCb = makeSlotCombo(slotVarCandidatesDlg(mapPostName), varText,
				QStringLiteral("留空=只按帧号截图"));
			QComboBox* compoCb = makeSlotCombo(slotCompoCandidatesDlg(mapPostName, varText),
				compoText, QStringLiteral("留空=跟随变量默认分量"));
			table->setCellWidget(i, 1, caseCb);
			table->setCellWidget(i, 2, frameCb);
			table->setCellWidget(i, 3, varCb);
			table->setCellWidget(i, 4, compoCb);
			//【前处理视口截图支持 2026-11-19】前处理来源槽四格置灰（工况/帧/变量/分量
			//对齐语义对 pre 槽不适用；页签③来源列可切回后处理恢复编辑）
			if (slotIsPreSource(key))
			{
				const QString preTip = QStringLiteral(
					"前处理来源槽不参与工况对齐（页签③「来源」列可切回后处理）");
				caseCb->setEnabled(false);
				frameCb->setEnabled(false);
				varCb->setEnabled(false);
				compoCb->setEnabled(false);
				caseCb->setToolTip(preTip);
				frameCb->setToolTip(preTip);
				varCb->setToolTip(preTip);
				compoCb->setToolTip(preTip);
			}
			//S10 级联（行内，行间互不影响）：工况变化→帧/变量候选刷新（旧值仍合法保留，
			//否则清空交 placeholder 提示）→分量候选随变量刷新；触发=用户弹层选中
			//（activated）或手输提交（editingFinished）——编程回填期不触发，免逐字符重建
			auto refreshRowFromCase = [caseCb, frameCb, varCb, compoCb, mapPostName, refreshCombo]()
			{
				const QString caseNow = caseCb->currentText().trimmed();
				//帧候选随工况刷新：当前帧值仍在候选则保留，否则清空
				const QStringList frameIds = slotFrameCandidatesDlg(mapPostName, caseNow);
				refreshCombo(frameCb, frameIds,
					frameIds.contains(frameCb->currentText()) ? frameCb->currentText() : QString());
				//变量候选刷新：旧值仍合法保留，否则清空
				const QStringList vars = slotVarCandidatesDlg(mapPostName);
				refreshCombo(varCb, vars,
					vars.contains(varCb->currentText()) ? varCb->currentText() : QString());
				//分量候选随（新）变量刷新：旧值仍合法保留，否则清空
				const QStringList compos = slotCompoCandidatesDlg(mapPostName,
					varCb->currentText().trimmed());
				refreshCombo(compoCb, compos,
					compos.contains(compoCb->currentText()) ? compoCb->currentText() : QString());
			};
			auto refreshRowCompo = [varCb, compoCb, mapPostName, refreshCombo]()
			{
				const QStringList compos = slotCompoCandidatesDlg(mapPostName,
					varCb->currentText().trimmed());
				refreshCombo(compoCb, compos,
					compos.contains(compoCb->currentText()) ? compoCb->currentText() : QString());
			};
			connect(caseCb, QOverload<int>::of(&QComboBox::activated), caseCb,
				[refreshRowFromCase](int) { refreshRowFromCase(); });
			if (caseCb->lineEdit() != nullptr)
				connect(caseCb->lineEdit(), &QLineEdit::editingFinished, caseCb, refreshRowFromCase);
			connect(varCb, QOverload<int>::of(&QComboBox::activated), varCb,
				[refreshRowCompo](int) { refreshRowCompo(); });
			if (varCb->lineEdit() != nullptr)
				connect(varCb->lineEdit(), &QLineEdit::editingFinished, varCb, refreshRowCompo);
			rowSnap[i] = cellTexts(i);
		};
		for (int i = 0; i < _imageSlots.size(); ++i)
		{
			//【补丁 2026-11-20：用户验收实测缺陷②】槽位列显示层升级：图号功能落地后
			//槽位仍显示内部键原文（figs/fig3/fig4）——改显示 rules 槽 figure_no（图3/图4/
			//图5）；无图号旧容器回退键名（既有行为锚）。键名入 tooltip 供核对；多槽同
			//图号（旧四格容器未重消化形态）追加键名消歧防误配。数据读写键不变
			//（fillRow/writeRows 仍按 _imageSlots.key 取数/落盘——仅显示层）
			const ImageSlot& mapSlot = _imageSlots.at(i);
			QString slotDisp = mapSlot.figureNo.isEmpty()
				? mapSlot.key : mapSlot.figureNo;
			if (!mapSlot.figureNo.isEmpty())
			{
				for (int j = 0; j < _imageSlots.size(); ++j)
				{
					if (j == i || _imageSlots.at(j).figureNo != mapSlot.figureNo)
						continue;
					slotDisp = mapSlot.figureNo
						+ QStringLiteral("（%1）").arg(mapSlot.key);
					break;
				}
			}
			QTableWidgetItem* keyItem = new QTableWidgetItem(slotDisp);
			keyItem->setFlags(keyItem->flags() & ~Qt::ItemIsEditable);
			keyItem->setToolTip(QStringLiteral("槽键：%1\n绑定键：%2%3")
				.arg(mapSlot.key, mapSlot.bind,
					mapSlot.figureNo.isEmpty()
						? QString()
						: QStringLiteral("\n图号：%1").arg(mapSlot.figureNo)));
			table->setItem(i, 0, keyItem);
			rowSnap.append(QStringList());
			fillRow(i);
		}
		layout->addWidget(table);
		//——【R1-F2】写入抽为共用 lambda（确定/保存并切换两链单源）：按显式归属写键——
		//S10：四列改 setCellWidget 下拉后取文本统一走 cellWidget（item 兜底=旧路径形状）
		auto mapCellText = [table](int row, int col) -> QString {
			if (QComboBox* cb = qobject_cast<QComboBox*>(table->cellWidget(row, col)))
				return cb->currentText().trimmed();
			return table->item(row, col) != nullptr
				? table->item(row, col)->text().trimmed() : QString();
		};
		auto writeRows = [&](const QString& owner)
		{
			for (int i = 0; i < _imageSlots.size(); ++i)
			{
				const QString key = _imageSlots.at(i).key;
				const QString mapKey = mappingKeyFor(owner, key);   //【工况感知】写归属键（O2/FR-14）
				//【前处理视口截图支持 2026-11-19】前处理来源槽不参与工况对齐——存量映射
				//移除（四格已置灰防新输入；切回后处理来源后重新声明即可）
				if (slotIsPreSource(key))
				{
					_config.slotMappings.remove(mapKey);
					_config.slotFrameMap.remove(mapKey);
					continue;
				}
				//【工况感知/S1+R1-F7】行校验（全部行，不再只查手动归属）：数据工况必指
				//自动工况或留空（依据=AutoCapture 校验闸——手动/非法工况名作数据工况会被
				//闸拒绝=E3-8 跳槽留空；此前通配归属行 frame-only 四元组绕过校验，工况维被
				//静默丢弃致错图经通配键分发全部工况章——R1-D #8 绕闸缺口）
				const QString dc = mapCellText(i, 1);
				if (!dc.isEmpty() && !autoCaseNames.contains(dc))
				{
					QMessageBox::warning(this, QStringLiteral("槽位对应设置"),
						QStringLiteral("槽「%1」数据工况 \"%2\" 不在自动工况清单内"
							"（数据工况必指自动工况或留空——留空=该槽不参与自动截图，仅可[导入]图片）")
							.arg(key, dc));
					continue;
				}
				const QString frameText = mapCellText(i, 2);
				if (frameText.isEmpty())
				{
					//R3X-03：新建面兑现说明文案承诺（"变量填 SolidColor 时帧可留空=抓当前帧"）——
					//帧空且变量=SolidColor（大小写不敏感）直接落无帧 quad {var:"SolidColor"}，
					//与 Config::load 放行/消费面 frameOnly 抓当前帧同口径（此前按文案新建的条目
					//被静默删除）；R2L-01 保留语义（既有 solidNoFrame quad 往返稳定）并入下方
					//else 分支原样保留；其余情形（无映射/带帧映射被清帧）仍=移除语义不变
					const QString varTextEmpty = mapCellText(i, 3);
					if (varTextEmpty.compare(QStringLiteral("SolidColor"), Qt::CaseInsensitive) == 0)
					{
						//L6-03(a)：非空 case/compo 一并入 solidQuad（此前静默丢弃用户输入）
						QJsonObject solidQuad;
						const QString caseTextEmpty = mapCellText(i, 1);
						const QString compoTextEmpty = mapCellText(i, 4);
						if (!caseTextEmpty.isEmpty())
							solidQuad.insert(QStringLiteral("case"), caseTextEmpty);
						solidQuad.insert(QStringLiteral("var"), varTextEmpty);
						if (!compoTextEmpty.isEmpty())
							solidQuad.insert(QStringLiteral("compo"), compoTextEmpty);
						_config.slotMappings.insert(mapKey, solidQuad);
						_config.slotFrameMap.remove(mapKey);
					}
					else
					{
						//R2L-01：SolidColor 网格图无帧 quad（采纳建议写入形态，与 Config::load 放行
						//同口径）不被"帧空=移除"清掉——打开→确定往返形态稳定（消"采纳映射被编辑器
						//静默删除且不可重建"缺口，LG-01"采纳才落、落了就在"兑现到编辑面）。
						//【R1-F2/A-F5】判据查本行归属键（此前恒查通配键：具体归属下通配恰为
						//SolidColor 无帧 quad 时，界面显示已清空的具体记录实际保留=UI 与配置不一致）
						const QJsonObject prevQuad = _config.slotMappings.value(mapKey);
						const bool solidNoFrame = !prevQuad.isEmpty()
							&& prevQuad.value(QStringLiteral("frame")).toInt(-1) <= 0
							&& prevQuad.value(QStringLiteral("var")).toString()
								.compare(QStringLiteral("SolidColor"), Qt::CaseInsensitive) == 0;
						if (solidNoFrame && !varTextEmpty.isEmpty())
						{
							//L6-03(b)：用户改了 var 且与存量无帧 quad 冲突→警告提示（不再静默保留
							//旧 quad 使 UI 显示与配置实际不一致；既有 quad 按往返稳定语义保留）
							//【R1-F11/H13】"映射"→"对应"、SolidColor 附人话解释
							QMessageBox::warning(this, QStringLiteral("槽位对应设置"),
								QStringLiteral("槽「%1」帧留空：已有的网格图（SolidColor）无帧设置保留，本次输入的变量 \"%2\" 未应用（如需按新变量对应，请填写正整数帧号）")
									.arg(key, varTextEmpty));
						}
						if (!solidNoFrame)
						{
							_config.slotMappings.remove(mapKey);
							_config.slotFrameMap.remove(mapKey);
						}
					}
					continue;
				}
				bool numOk = false;
				const int frameId = frameText.toInt(&numOk);
				if (!numOk || frameId <= 0)
				{
					QMessageBox::warning(this, QStringLiteral("槽位对应设置"),
						QStringLiteral("槽「%1」帧应为正整数（当前输入：\"%2\"），该槽对应未保存")
							.arg(key, frameText));
					continue;
				}
				QJsonObject quad;
				const QString caseText = mapCellText(i, 1);
				const QString varText = mapCellText(i, 3);
				const QString compoText = mapCellText(i, 4);
				if (!caseText.isEmpty())
					quad.insert(QStringLiteral("case"), caseText);
				quad.insert(QStringLiteral("frame"), frameId);
				if (!varText.isEmpty())
					quad.insert(QStringLiteral("var"), varText);
				if (!compoText.isEmpty())
					quad.insert(QStringLiteral("compo"), compoText);
				_config.slotMappings.insert(mapKey, quad);
				_config.slotFrameMap.remove(mapKey);
			}
		};
		//——【R1-F2】归属工况切换→行集按该范围重载（02 §3.4"归属选择器切换→行集按该
		//范围重载"）；未保存行编辑按 §3.5 守卫语义三选（保存并切换/放弃更改/取消）——
		QString prevOwner = ownerCombo->currentText().trimmed();
		auto reloadRows = [&]()
		{
			for (int i = 0; i < _imageSlots.size(); ++i)
				fillRow(i);
		};
		connect(ownerCombo, QOverload<int>::of(&QComboBox::activated), &dlg,
			[&, ownerCombo](int)
			{
				const QString now = ownerCombo->currentText().trimmed();
				if (now == prevOwner)
					return;
				bool dirty = false;
				for (int i = 0; i < table->rowCount(); ++i)
				{
					if (cellTexts(i) != rowSnap.at(i))
					{
						dirty = true;
						break;
					}
				}
				if (dirty)
				{
					QMessageBox guard(QMessageBox::Question, QStringLiteral("槽位对应设置"),
						QStringLiteral("切换归属工况将按新归属重载行集；当前行集中有未保存的编辑。\n\n"
							"[保存并切换]：把当前编辑写入归属\"%1\"后再切换；\n"
							"[放弃更改]：不保存，直接按新归属重载；\n"
							"[取消]：留在当前归属。").arg(prevOwner),
						QMessageBox::NoButton, &dlg);
					QPushButton* saveBtn =
						guard.addButton(QStringLiteral("保存并切换"), QMessageBox::AcceptRole);
					QPushButton* discardBtn =
						guard.addButton(QStringLiteral("放弃更改"), QMessageBox::DestructiveRole);
					QPushButton* stayBtn =
						guard.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
					guard.exec();
					QAbstractButton* clicked = guard.clickedButton();
					if (clicked == stayBtn || clicked == nullptr)
					{
						//留在当前归属：回滚下拉显示（suppress activated 重入）
						ownerCombo->blockSignals(true);
						ownerCombo->setCurrentText(prevOwner);
						ownerCombo->blockSignals(false);
						return;
					}
					Q_UNUSED(discardBtn);
					if (clicked == saveBtn)
						writeRows(prevOwner);   //保存到切换前归属（此时下拉已显新归属，写键必须显式）
				}
				reloadRows();
				prevOwner = now;
			});
		auto* btnRow = new QHBoxLayout();
		btnRow->addStretch(1);
		auto* okBtn = new QPushButton(QStringLiteral("确定"), &dlg);
		auto* cancelBtn = new QPushButton(QStringLiteral("取消"), &dlg);
		btnRow->addWidget(okBtn);
		btnRow->addWidget(cancelBtn);
		layout->addLayout(btnRow);
		connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
		connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
		if (dlg.exec() != QDialog::Accepted)
			return;
		//【G5 修复】项目代币比对（R3X-02 同口径）：对话框打开期间主窗口切项目→
		//行集快照属旧项目、_config 已换装 B 项目——写入=跨项目静默污染并落盘。
		//不一致=提示放弃（不写不存），与抓取/导入链"代币不一致丢弃"同款防线
		if (_config.projectId() != editProjectId)
		{
			QMessageBox::warning(this, QStringLiteral("槽位对应设置"),
				QStringLiteral("对话框打开期间项目已切换——本对话框行集属上一个项目，"
					"本次编辑已放弃（未写入任何项目配置）。\n"
					"如需编辑当前项目的槽位对应，请重新打开[对应设置…]"));
			return;
		}
		//写入配置（四元组）：帧空=移除映射（该槽不参与自动截图）；帧非正整数=提示且该槽
		//不落（E2.2 同精神）；case/var/compo 空=键省略（仅帧维应用语义）。旧 slotFrameMap
		//条目随四元组写入一并移除（消费面=slotMappings 单一权威，grabWithAlign 帧维取法
		//已升级为四元组优先）。【R1-F2】写入按当前归属（切换链的"保存并切换"已落切换前归属）
		writeRows(ownerCombo->currentText().trimmed());
		refreshCaptureRows();   //Tab0 截图槽列表映射列随编辑刷新
		//映射随项目配置立即落盘（D-12：防丢）
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
	}

	//——【子图管理对话框 2026-11-19】图号槽子图管理（缩略图/描述编辑/删除重排+追加）——
	//风格对齐既有「对应设置…」对话框（栈上 QDialog+表格+底钮）；入口=图号分组通栏行
	//[编辑子图…]按钮与双击通栏行（构建期身份闭包路由，与"点谁抓谁"同修法）。数据面
	//零新键族：路径=imagePaths["<key>#<序>"]（含 |case| 视口变体，既有动态子图键）、
	//描述=imageCaptions["<key>#<序>"]（既有 collectUiToConfig 保留过滤已覆盖）。追加链
	//复用 slot_grabImage/slot_importImage 既有单图追加语义（appendRow 行身份=-2）；删除
	//复用 deleteDynSubImage（本批扩展：题注键随行重排）。旧单图槽（无图号）行为不变
	void mStrengthReportDlg::slot_editDynSubs(int slotIdx)
	{
		if (_exporting || slotIdx < 0 || slotIdx >= _imageSlots.size())
			return;
		const ImageSlot& slot = _imageSlots.at(slotIdx);
		if (slot.figureNo.isEmpty())
			return;   //旧单图槽不提供子图管理（无图号=基行旧语义，行为不变）
		switchProjectConfigIfNeeded();   //CB-01：编辑随当前项目态（防截图/描述落错项目）
		//【G5 修复 2026-11-20（tdr-export-audit D 线 F3）】打开时项目代币快照：对话框
		//仅对主对话框模态、主窗口仍可切项目——打开期间切项目后，描述写穿/删除/追加/
		//收尾 save 均会落 B 项目配置。各写穿路径按代币比对拒绝（与批量链 R3X-02、
		//[对应设置…] G5 防线同口径）
		const QString editProjectId = _config.projectId();
		//主表追加行定位：追加链 slot_grabImage/slot_importImage 的"点谁抓谁"身份校验
		//要求行参数指向追加行本体（_imageRowSubNo==-2），重建后行号现取现用
		auto appendRowOf = [this, slotIdx]() -> int
		{
			for (int r = 0; r < _imageRowSlotIdx.size(); ++r)
			{
				if (_imageRowSlotIdx.at(r) == slotIdx
					&& _imageRowSubNo.value(r, -1) == -2)
					return r;
			}
			return -1;
		};
		QDialog dlg(this);
		//【图片槽工况化 2026-11-20】标题带当前工况语境（本对话框管理=当前工况独立集合）
		dlg.setWindowTitle((_currentCase.isEmpty()
				|| _currentCase == wildcardAllAutoCaseLabel())
			? QStringLiteral("子图管理（%1）").arg(slot.figureNo)
			: QStringLiteral("子图管理（%1·%2）").arg(slot.figureNo, _currentCase));
		auto* layout = new QVBoxLayout(&dlg);
		auto* hint = new QLabel(QStringLiteral(
			"编号=报告子图序（a/b/c…，自动编排）；描述=该子图的报告图注文字（随项目配置"
			"持久化，导出时作为该子图图注写入）；双击缩略图放大预览；删除单张后后续编号"
			"与描述自动重排。\n[抓取当前视口追加]/[导入图片追加]=当前工况视图追加下一编号子图"
			"（手动工况当前态请[导入]）。"), &dlg);
		hint->setWordWrap(true);
		layout->addWidget(hint);
		auto* table = new QTableWidget(0, 4, &dlg);
		table->setHorizontalHeaderLabels(QStringList
		{ QStringLiteral("编号"), QStringLiteral("缩略图（双击放大）"),
		  QStringLiteral("描述"), QStringLiteral("操作") });
		table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
		table->setColumnWidth(0, 90);
		table->setColumnWidth(1, 150);
		table->setColumnWidth(3, 84);
		table->setIconSize(QSize(48, 48));
		table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		layout->addWidget(table, 1);
		//行重建（std::function 递归闭包：删除/追加后重入）。对话框内即时写穿配置
		//（与 Tab3 题注列同键族），关闭时统一 save 落盘（D-12 防丢）
		const QString subPrefix = slot.key + QStringLiteral("#");
		std::function<void()> refreshRows;
		refreshRows = [this, table, slotIdx, subPrefix, editProjectId, &refreshRows]()
		{
			const ImageSlot& s = _imageSlots.at(slotIdx);
			const QStringList letters = dynSubLetters(s);   //当前工况视图已截子图序
			table->setRowCount(0);
			for (int si = 0; si < letters.size(); ++si)
			{
				const QString letter = letters.at(si);
				const QString subKey = subPrefix + letter;
				const int row = table->rowCount();
				table->insertRow(row);
				//①编号（只读自动=图号+序）
				QTableWidgetItem* noItem = readOnlyItem(s.figureNo + letter);
				noItem->setToolTip(QStringLiteral("子图键：%1").arg(subKey));
				table->setItem(row, 0, noItem);
				//②缩略图（48px icon；双击放大——预览弹窗见下方 cellDoubleClicked）
				const QString pathKey = caseImageKey(subKey);
				const QString path = _config.imagePaths.value(pathKey);
				QTableWidgetItem* thumbItem = new QTableWidgetItem();
				thumbItem->setFlags(thumbItem->flags() & ~Qt::ItemIsEditable);
				if (!path.isEmpty() && QFile::exists(path))
				{
					thumbItem->setIcon(QIcon(path));
					thumbItem->setData(Qt::UserRole, path);
					thumbItem->setToolTip(path + QStringLiteral("\n双击放大预览"));
				}
				else
				{
					thumbItem->setText(QStringLiteral("⚠ 缺图"));
					thumbItem->setToolTip(QStringLiteral("缩略图文件缺失（可[删除]该张，后续自动重排）"));
				}
				table->setItem(row, 1, thumbItem);
				//③描述（行内 QLineEdit；editingFinished 即时写穿 imageCaptions[
				//"<key>#<序>"]——PB-05 同口径：纯空白归空=该子图无图注）
				QTableWidgetItem* capHolder = readOnlyItem(QStringLiteral("-"));
				capHolder->setToolTip(QStringLiteral("描述编辑框见本格内嵌录入框"));
				table->setItem(row, 2, capHolder);
				auto* capEdit = new QLineEdit(table);
				capEdit->setText(subCaptionValue(s.key, subKey));
				capEdit->setPlaceholderText(QStringLiteral("该子图报告图注（留空=无图注）"));
				connect(capEdit, &QLineEdit::editingFinished, this,
					[this, slotKey = s.key, subKey, capEdit, editProjectId]()
					{
						//【G5 修复】项目代币比对：打开期间切项目→写穿拒绝（防描述落
						//B 项目配置）
						if (_config.projectId() != editProjectId)
							return;
						//【图片槽工况化 2026-11-20】描述写=当前工况尾段键（与 Tab3
						//题注列同口径——描述落当前工况集合，路径键同形镜像）
						_config.imageCaptions.insert(scopedSubKey(slotKey, subKey),
							capEdit->text().trimmed());
					});
				table->setCellWidget(row, 2, capEdit);
				//④删除（行按钮）：deleteDynSubImage 跨通配/具体键变体同降+题注随行
				//迁移（本批扩展）→对话框行重排+主表同步
				auto* delBtn = new QPushButton(QStringLiteral("删除"), table);
				connect(delBtn, &QPushButton::clicked, this,
					[this, &refreshRows, slotIdx, si, editProjectId]()
					{
						//【G5 修复】项目代币比对：打开期间切项目→删除拒绝（防误删
						//B 项目子图并触发重排）
						if (_config.projectId() != editProjectId)
						{
							MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
								QStringLiteral("[强度报告]项目已切换，本次删除已放弃（防跨项目误删）；请关闭后重开子图管理"), true);
							return;
						}
						deleteDynSubImage(slotIdx, si);
						refreshRows();
						rebuildImageTable();
					});
				table->setCellWidget(row, 3, delBtn);
			}
		};
		refreshRows();
		//双击缩略图放大预览（简单实现：QDialog+按窗适配缩放 QLabel）
		connect(table, &QTableWidget::cellDoubleClicked, this,
			[table](int row, int col)
			{
				if (col != 1)
					return;
				const QTableWidgetItem* it = table->item(row, 1);
				if (it == nullptr)
					return;
				const QString path = it->data(Qt::UserRole).toString();
				QPixmap pm(path);
				if (pm.isNull())
					return;
				QDialog pv(table);
				pv.setWindowTitle(QStringLiteral("子图预览"));
				auto* pvLayout = new QVBoxLayout(&pv);
				QSize sz = pm.size();
				sz.scale(QSize(720, 540), Qt::KeepAspectRatio);
				auto* lbl = new QLabel(&pv);
				lbl->setPixmap(pm.scaled(sz, Qt::KeepAspectRatio,
					Qt::SmoothTransformation));
				pvLayout->addWidget(lbl);
				pv.exec();
			});
		//底部按钮行：抓取/导入=既有单图追加链（appendRow 行身份，与页签③追加行同语义）
		auto* btnRow = new QHBoxLayout();
		auto* grabAddBtn = new QPushButton(QStringLiteral("抓取当前视口追加"), &dlg);
		auto* importAddBtn = new QPushButton(QStringLiteral("导入图片追加"), &dlg);
		//【补丁 2026-11-20：用户验收实测缺陷①】全局 QSS 把 QPushButton 钉宽 80px，
		//长文案被截断（用户实测"抓(当前视口追)"）——按 UI-01 fitBtnMinWidth 同款
		//文案实量抬最小宽（布局遵守显式 minimumWidth），完整文案可见
		fitBtnMinWidth(grabAddBtn);
		fitBtnMinWidth(importAddBtn);
		//【docx-report-5fixes FR-C1】置灰闸摘除（原 manualCurrent 判据一并移除）——
		//手动/派生工况当前态[抓取当前视口追加]同样使能（抓现状态，与页签③同语义）
		grabAddBtn->setToolTip(QStringLiteral(
			"抓取当前视口画面追加下一子图（手动/派生工况=抓现状态；自动工况在\u201c自动截图\u201d"
			"开启时按对应设置对齐抓取）"));
		btnRow->addWidget(grabAddBtn);
		btnRow->addWidget(importAddBtn);
		btnRow->addStretch(1);
		auto* closeBtn = new QPushButton(QStringLiteral("关闭"), &dlg);
		btnRow->addWidget(closeBtn);
		layout->addLayout(btnRow);
		//抓取/导入追加：行身份校验要求追加行在主表在场——规则模板变更后定位失效=
		//显式告警（不静默无反应）
		auto runAppendChain = [this, slotIdx, appendRowOf, editProjectId](bool grab)
		{
			//【G5 修复】项目代币比对：追加链写入当前 _config——打开期间切项目后追加
			//=跨项目落图；拒绝并指引重开（行身份亦已随切项目重建失效）
			if (_config.projectId() != editProjectId)
			{
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]项目已切换，追加操作已放弃（防跨项目落图）；请关闭后重开子图管理"), true);
				return;
			}
			const int row = appendRowOf();
			if (row < 0)
			{
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]子图追加入口失效（页签③列表已变更），请关闭后"
						"重开子图管理"), true);
				return;
			}
			if (grab)
				slot_grabImage(row, slotIdx, -2);
			else
				slot_importImage(row, slotIdx, -2);
		};
		connect(grabAddBtn, &QPushButton::clicked, this, [this, &refreshRows, runAppendChain]()
		{
			runAppendChain(true);
			refreshRows();       //追加成功=新行落位（失败=原样重刷无副作用）
			rebuildImageTable(); //主表与对话框一致（追加链内部重建的幂等收口）
		});
		connect(importAddBtn, &QPushButton::clicked, this,
			[this, &refreshRows, runAppendChain]()
			{
				runAppendChain(false);
				refreshRows();
				rebuildImageTable();
			});
		connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
		dlg.exec();
		//关闭收口：主表重刷（对话框内描述编辑不经 itemChanged 链）+配置立即落盘
		//（D-12 防丢——与「对应设置…」同口径；reject 同写：编辑已即时写穿，无半途态）。
		//【G5 修复】落盘前项目代币比对：打开期间切项目→内存编辑已被各写穿路径拒绝，
		//此处不再把当前（B 项目）配置回存；主表重刷仍执行（切项目链已按 B 项目重建，
		//幂等）
		rebuildImageTable();
		if (_config.projectId() == editProjectId)
		{
			QString saveErr;
			if (!_config.save(saveErr) && !saveErr.isEmpty())
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(saveErr), true);
		}
		else
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]子图管理期间项目已切换，本次编辑未落盘（防跨项目污染）"), true);
		}
	}

	//——三期批次 A：Tab0 一键导出主视图动作面（FR-341/342/343，13 §2.1 六态合并）——
	void mStrengthReportDlg::slot_oneClickExport()
	{
		//Tab0 主按钮=既有 slot_export 的包装入口：S1 装配前置（S2 就绪后）→S3 自动截图
		//（三期批次 C 交付，D-06 默认开=默认进入批量段）→既有导出全链（缺项预检/覆盖键/
		//数据集装配/引擎子进程零改动复用）。B-6 回归锚：对话框底部既有[一键导出]按钮与
		//slot_export 状态机保留不动=同一入口；E3-9：本链零依赖 Tab0（按钮不可达时四页签
		//手动模式照常导出）
		if (_exporting)
			return;
		switchProjectConfigIfNeeded();   //CB-01：与既有按钮同首步（导出归属当前项目）
		if (_loadState != Loaded)
		{
			const QString msg = QStringLiteral("规则模板未加载——请先在顶部加载规则模板文档(.rtdoc)");
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return;
		}
		if (_probe->isRunning())
		{
			//CB-04：校验中禁用语义同既有按钮（主按钮此时本已禁用，防御）。
			//PA-15：静默 return 补一条消息，不留"可点无反馈"死点
			const QString msg = QStringLiteral("规则模板检查进行中，请等待检查完成后再导出");
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return;
		}
		if (!_assemblyReady)
		{
			startAutoAssembly();   //防御：S1 未完（主按钮装配期禁用，理论不可达）——装配完成后再导出
			return;
		}
		//三期批次 C（13 §3 批次 C slot_oneClickExport 行）：S3 截图段——autoCapture 开且映射
		//非空→AutoCapture 批量链（成功槽入 imagePaths→数据集装配消费）；开关关=完全不进入
		//截图环节（行为与三期批次 B 逐字节一致——Q3-3 回归锚）。插入点=数据集装配之前
		//（slot_export 内 buildDataset 消费 imagePaths）；12 §2.1 S3 态：逐槽进度刷新+
		//"请勿操作 3D 视口"提示；逐槽失败留空绝不阻塞导出（E3-6）
		//LG-02/LG-03（UB-01/UB-02）：批量段已并入导出互斥态（runAutoCaptureBatch 内
		//setExporting(true)）——批量期间页签/底部导出/行内抓取全部禁用，重入面闭合；
		//批量段经二次确认取消→整链终止（不进导出段、不在隐藏对话框下续跑引擎）；
		//批量正常收尾→瞬时解除互斥（期间无事件派发，对用户原子）后由 slot_export
		//自行重新进入导出态（slot_export 既有闸/收尾语义零改动）
		const bool batchEntered = runAutoCaptureBatch();
		if (batchEntered && _oneClickCancelled)
		{
			_oneClickCancelled = false;
			_captureBatchRan = false;
			//R2L-03：取消终态覆盖批量收尾提示行（中止槽≠失败——批量链收尾恒写"完成：
			//成功 X·失败 Y"，中止槽被计为失败且"原因见导出汇总"指引在整链终止后失效）
			//R4X-02：中止（Aborted）槽按"取消=保留现状"语义保留既有旧图（FR-221/R2L-03
			//同源——取消场景无新图产生，不存在旧图顶替新图风险面），文案同步披露
			int keptCount = 0;
			int abortKeepCount = 0;
			for (const CaptureSlotResult& r : _lastCaptureResults)
			{
				if (r.ok)
					++keptCount;
				else if (!r.skipped && r.reasonCode == QStringLiteral("Aborted"))
					++abortKeepCount;
			}
			//R4X-03：丢弃（R3X-02 项目切换）与取消组合时，提示行让位主因（跨项目丢弃），
			//中止留用文案不得以"成功 0 槽已保留"掩盖丢弃事实（结果面板两条消息齐备）
			const bool discarded = _captureBatchDiscarded;
			_captureBatchDiscarded = false;
			if (_autoPreview != nullptr)
			{
				const QString hint = discarded
					? QStringLiteral("<span style='color:#B8860B;'>自动截图已取消：批量截图期间项目已切换，"
						"本次截图结果已丢弃，本次导出未执行。</span>")
					: QStringLiteral("<span style='color:#B8860B;'>自动截图已取消：成功 %1 槽已保留，"
						"中止 %2 槽保留原状——本次导出未执行。</span>").arg(keptCount).arg(abortKeepCount);
				_autoPreview->setCaptureHint(hint);
			}
			setExporting(false);
			const QString msg = QStringLiteral("自动截图段已取消，本次导出未执行");
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return;
		}
		if (batchEntered)
			setExporting(false);
		slot_export();   //S4 数据集装配→S5 引擎→S6 完成（既有全链零改动复用）
	}

	//——三期批次 C：全自动批量截图段（FR-331/332/334，13 §3 批次 C/§4.4 调用序）——
	//LG-02：返回 true=批量段已实际进入（调用方据此处置互斥态/取消链）
	bool mStrengthReportDlg::runAutoCaptureBatch()
	{
		_captureBatchRan = false;
		_captureBatchDiscarded = false;   //R4X-03：组合窗标记逐轮复位
		_lastCaptureResults.clear();
		//开关关=完全不进入截图环节（12 §2.1 S3 门；行为与三期批次 B 逐字节一致——Q3-3）
		if (!_config.autoCapture || _imageSlots.isEmpty())
			return false;
		collectUiToConfig();   //水印开关/映射当前态（与 slot_export 同口径）
		QStringList keys;
		QSet<QString> imageSlotKeys;
		QStringList preSlotKeys;   //【前处理视口截图支持】前处理来源槽（不参与工况对齐）
		for (const ImageSlot& slot : _imageSlots)
		{
			keys.append(slot.key);
			imageSlotKeys.insert(slot.key);
			if (slotIsPreSource(slot.key))
				preSlotKeys.append(slot.key);
		}
		//【前处理视口截图支持 2026-11-19】前处理来源槽剔除出映射解析清单（映射对 pre
		//槽不适用——无工况/帧对齐语义），并在批量后按直抓目标补回（跳过回放直接抓
		//前处理视口）；披露注明
		for (const QString& pk : preSlotKeys)
			keys.removeAll(pk);
		if (!preSlotKeys.isEmpty())
		{
			const QString preMsg = QStringLiteral(
				"[强度报告]%1 个截图槽为前处理来源，不参与工况对齐（批量直接抓取前处理视口）：%2")
				.arg(preSlotKeys.size()).arg(preSlotKeys.join(QStringLiteral("、")));
			_resultMessages->appendPlainText(preMsg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1, preMsg, true);
		}
		//【R1-F1】具体工况映射键并入解析清单：此前仅传平铺槽键，slotMappings 的
		//"槽键|case|<工况名>"记录永不进入 mappingsFromConfig→byCaseSlot 恒空→
		//expandTargets 不产具体目标（FR-14/15 主链失效：差异化映射被静默忽略、
		//"仅具体记录"配置被 D-07 闸误判为空而自动采纳通配覆盖）。宿主槽键在
		//图片槽清单内的工况维键全部并入（含其它图片槽键的遗留记录防御）
		//【工况感知 03 §3.1-25】映射拆两表+执行清单展开（通配→全部自动工况各一条同
		//path 共享；具体→对应工况；expandTargets 纯函数）
		//【A-G4 修复（tdr-export-audit 中危）】自动工况执行集先行解析（原在 expandTargets
		//前现取——同一取数通道 autoCaseCandidatesDlg(true) 单一来源，前移仅调序）：keys
		//收集按执行集过滤陈旧归属——结果文件切换后旧工况名不在执行集，此前每轮导出
		//必产必败目标（captureOne cases.contains 失败=MappingMismatch），失败清空还会
		//抹掉该键保留的旧图记录；现=解析期一次性过滤+披露（"绝不猜源"配套面；记录
		//仍保留在项目配置，同名工况重建即复活）
		const QStringList autoCaseNames = autoCaseCandidatesDlg(true);
		const QString caseSepKey = QStringLiteral("|case|");
		int staleOwnerDropped = 0;
		for (auto mit = _config.slotMappings.constBegin();
			mit != _config.slotMappings.constEnd(); ++mit)
		{
			const int sep = mit.key().indexOf(caseSepKey);
			if (sep > 0 && imageSlotKeys.contains(mit.key().left(sep))
				&& !preSlotKeys.contains(mit.key().left(sep)))   //前处理来源宿主槽剔除
			{
				const QString owner = mit.key().mid(sep + caseSepKey.size());
				if (!autoCaseNames.contains(owner))
				{
					++staleOwnerDropped;   //【A-G4】陈旧归属不入执行清单
					continue;
				}
				keys.append(mit.key());
			}
		}
		if (staleOwnerDropped > 0)
		{
			const QString staleMsg = QStringLiteral("[强度报告]%1 条截图对应记录的归属工况已不存在"
				"（结果文件已切换），本次导出跳过这些记录（对应数据仍保留在项目配置中，"
				"同名工况重建后自动恢复）").arg(staleOwnerDropped);
			_resultMessages->appendPlainText(staleMsg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1, staleMsg, true);
		}
		QMap<QString, CaptureMapping> bySlot;
		QMap<QString, QMap<QString, CaptureMapping>> byCaseSlot;
		mStrengthReportAutoCapture::mappingsFromConfig(&_config, keys, bySlot, byCaseSlot);
		if (bySlot.isEmpty() && byCaseSlot.isEmpty())
		{
			//D-07：开关开而映射空=先尝试逐槽自动采纳 Tab0 截图建议（采纳语义与手动
			//[采纳建议]逐行一致；插入点在 collectUiToConfig 之后——其不触碰
			//slotMappings，采纳写入无被回读覆盖风险）；采纳成功=按新映射继续原批量流程
			const int adopted = adoptAllCaptureSuggestions();
			if (adopted > 0)
			{
				mStrengthReportAutoCapture::mappingsFromConfig(&_config, keys, bySlot, byCaseSlot);
			}
			if (bySlot.isEmpty() && byCaseSlot.isEmpty())
			{
				//【G1 修复 2026-11-20】前处理直抓目标=有效执行面：映射/建议皆空但
				//pre 槽在位→不弹窗不 return（批量段仅含 pre 直抓目标）——此前在此
				//弹"无映射无建议"并 return false，pre 直抓补回段（闸之后）不可达，
				//本轮导出不含任何 pre 截图；pre 槽不参与对应的披露已在前述剔除段
				if (!preSlotKeys.isEmpty())
				{
					const QString msg = QStringLiteral(
						"无槽位对应且无可用截图建议；%1 个前处理来源槽不参与对应，"
						"本次批量仅直接抓取前处理视口").arg(preSlotKeys.size());
					_resultMessages->appendPlainText(msg);
					MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
						QStringLiteral("[强度报告]%1").arg(msg), true);
				}
				else
				{
					//建议也为空（或无建议可采纳）=直跳 S4（12 §2.1 S3 门"映射非空"）：
					//D-07 升级为弹窗提示（文案保留原意+指引），弹窗后照常继续导出
					//（不含截图批量，图片槽保持现状——既有语义不变）
					const QString msg = QStringLiteral("自动截图已开启但未设置槽位对应，且无可用截图建议"
						"（装配未就绪或槽键无匹配建议）。\n"
						"本次导出不含截图批量，图片槽保持现状；"
						"请到页签③[对应设置…]逐槽配置后重试。");
					QMessageBox::information(this, QStringLiteral("自动截图"), msg);
					_resultMessages->appendPlainText(msg);
					MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
						QStringLiteral("[强度报告]%1").arg(msg).replace(
							QStringLiteral("\n"), QStringLiteral(" ")), true);
					return false;
				}
			}
			else if (adopted > 0)
			{
				//状态披露：Tab0 灰字提示行+结果面板+主窗口输出（三面同文案口径）
				//【O6/36】披露计数按槽+通配语义措辞（一条=一个槽的通配记录）；
				//【R1-F11/H1】"按槽落通配记录"实现黑话→人话；【G1】pre 槽不参与采纳
				const QString msg = QStringLiteral("已自动采纳 %1 条截图建议（各截图槽由全部自动工况共用同一截图%2）")
					.arg(adopted)
					.arg(preSlotKeys.isEmpty() ? QString()
						: QStringLiteral("；%1 个前处理来源槽不参与对应，批量直接抓取")
							.arg(preSlotKeys.size()));
				if (_autoPreview != nullptr)
					_autoPreview->setCaptureHint(QStringLiteral(
						"<span style='color:#606060;'>%1</span>").arg(msg));
				_resultMessages->appendPlainText(msg);
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(msg), true);
			}
		}
		const bool watermarkOff = _watermarkOffChk->isChecked();
		//R3X-02：批量段嵌套事件循环（等待/旁证轮询/防抖）可派发视口切换信号→
		//slot_viewportChanged→abortBatch+switchProjectConfigIfNeeded 已把 B 项目配置
		//载入 _config——收尾回填前快照比对项目代币，不一致=丢弃全部截图结果（A 项目
		//抓的图不得写入 B 项目内存配置再经 save/导出落盘固化——CB-01/CB-17 跨项目
		//隔离口径与截图子目录 <项目标识>/<槽键> 隔离同源）；返回 true（批量段确已
		//进入，调用方解除互斥后 slot_export 按 NotLoaded 态拒绝并提示）
		const QString batchProjectId = _config.projectId();
		_captureBatchRan = true;
		//LG-02/LG-03（UB-01/UB-02/UB-06）：S3 段并入导出互斥态——批量链在嵌套事件循环中
		//派发用户输入，此前 _exporting=false 期间底部[一键导出]/页签③[抓取]/[导入模板]/
		//映射编辑等全部可重入（同屏两链抢视口、截图结果与产物脱节、关闭无确认续跑）。
		//提前置导出态：页签/顶部入口/底部按钮禁用（slot_grabImage/slot_adoptCaptureSuggestion
		//等既有 _exporting 闸随之生效），[取消]按钮转可用（S3 段取消通道，LG-03）
		setExporting(true);
		if (_autoPreview != nullptr)
			_autoPreview->enterCapturePhase();   //LG-08：S3 段落 phase 呈现（12 §2.1 六态图对齐）
		//S3 态提示（12 §2.1/O3-6："自动截图进行中，请勿操作 3D 视口"）+批量逐槽进度
		if (_autoPreview != nullptr)
			_autoPreview->setCaptureHint(QStringLiteral(
				"<span style='color:#606060;'>自动截图进行中，请勿操作 3D 视口…（逐槽失败留空，不阻塞导出）</span>"));
		QApplication::processEvents();   //让 S3 提示先呈现（批量链首槽前）
		//自动工况清单（执行展开依据；postDB 不可达=装配清单兜底）——【R2-G3】经
		//autoCaseCandidatesDlg(true) 单一来源函数；【A-G4】已前移至 keys 收集段解析
		//（本处复用同一变量，取数通道/语义不变）
		QList<CaptureTarget> targets =
			mStrengthReportAutoCapture::expandTargets(bySlot, byCaseSlot, autoCaseNames);
		//【Q1 动态子图】批量自动截图不含动态子图槽——追加语义需用户逐张确认
		//视口画面（几张=几张），批量链无逐张追加通道；过滤+汇总提示逐张入口
		{
			QList<CaptureTarget> dynKept;
			QSet<QString> dynSkipped;
			for (const CaptureTarget& t : targets)
			{
				ImageSlot* dslot = caseEntrySlotByKey(t.slotKey);
				//【补丁 2026-11-19：动态语义统一】过滤面=全部图号槽（动态行语义统一
				//后不再以 digest subs 标记区分）
				if (dslot != nullptr && !dslot->figureNo.isEmpty())
				{
					dynSkipped.insert(t.slotKey);
					continue;
				}
				dynKept.append(t);
			}
			for (const QString& dk : dynSkipped)
			{
				const QString msg = QStringLiteral("[强度报告]动态子图槽「%1」不含于批量自动截图"
					"（追加语义需逐张确认画面）；请在页签③[抓取]/[导入]按 a/b/c… 逐张追加").arg(dk);
				_resultMessages->appendPlainText(msg);
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1, msg, true);
			}
			targets = dynKept;
		}
		//【前处理视口截图支持】前处理来源槽直抓目标补回（映射构建时已剔除——每槽一条
		//通配目标=只抓一次；置于动态过滤之后=前处理槽不受"动态子图槽不进批量"约束，
		//其画面与工况/子图追加语义无关，批量抓取安全）
		//【G3 修复 2026-11-20（tdr-export-audit 中高·D 线 F2）】pre 图号槽直抓落
		//子图键 "<key>#<下一序>"（构建期定序存入路由表 preDirectRoute）——此前落
		//基键：截图成功落盘但 Tab3 动态视图只扫子图键（恒"已截 0 张"）、不可管理/
		//删除，且引擎 subs 分支先行时基键 path 沦为死数据；现落盘/回显/删除全链
		//与 Tab3 动态视图同键。preDirectRoute 同时供 G6 回显路由（构建期身份）
		struct PreDirectRoute { int slotIdx = -1; int subNo = -1; QString subKey; };
		QMap<QString, PreDirectRoute> preDirectRoute;
		for (const QString& pk : preSlotKeys)
		{
			CaptureTarget pt;
			pt.slotKey = pk;
			pt.sharedPath = true;
			pt.preSource = true;
			int pslotIdx = -1;
			for (int si = 0; si < _imageSlots.size(); ++si)
			{
				if (_imageSlots.at(si).key == pk)
				{
					pslotIdx = si;
					break;
				}
			}
			if (pslotIdx >= 0)
			{
				const ImageSlot& pslot = _imageSlots.at(pslotIdx);
				PreDirectRoute rt;
				rt.slotIdx = pslotIdx;
				if (!pslot.figureNo.isEmpty())
				{
					rt.subNo = dynSubLetters(pslot).size();   //追加=下一编号（a/b/c…）
					rt.subKey = pk + QStringLiteral("#") + dynSubLetter(rt.subNo);
				}
				preDirectRoute.insert(pk, rt);
			}
			targets.append(pt);
		}
		//【FR-13①】逐 Target 图号命名 Hint（图6.png/图6a.png/图6_工况二.png；
		//通配共享目标 Hint=首个执行工况名——同 path 只抓一次）
		for (CaptureTarget& t : targets)
		{
			ImageSlot* slot = caseEntrySlotByKey(t.slotKey);
			if (slot == nullptr)
				continue;
			QString name = slot->figureNo + slot->subIndex;
			//【G3 修复】pre 图号槽直抓 Hint=图号+子图序（图6a.png，与落盘子图键
			//一致——此前 Hint=图6.png 与基键落盘同错口径）
			if (preDirectRoute.contains(t.slotKey)
				&& !preDirectRoute.value(t.slotKey).subKey.isEmpty())
			{
				name = slot->figureNo
					+ preDirectRoute.value(t.slotKey).subKey.section(QStringLiteral("#"), -1);
			}
			if (!name.isEmpty() && _caseList.size() > 1 && !t.caseName.isEmpty())
				name += QStringLiteral("_") + t.caseName;
			//【补丁 2026-11-20：图片槽工况化隔离修复（用户实测）】pre 直抓目标（单通配
			//目标 t.caseName 恒空）Hint 同拼批量执行时当前工况后缀——落盘子图键已带
			//当前工况尾段（见成功回填段），Hint 命名分支"同名覆盖"落盘下两工况同序
			//子图同名（图4a.png）会互覆文件；文件名区分工况=隔离语义必要配套
			else if (!name.isEmpty() && _caseList.size() > 1
				&& t.preSource && preDirectRoute.contains(t.slotKey)
				&& !preDirectRoute.value(t.slotKey).subKey.isEmpty()
				&& !_currentCase.isEmpty()
				&& _currentCase != wildcardAllAutoCaseLabel())
				name += QStringLiteral("_") + _currentCase;
			static const QString illegal = "\/:*?\"<>|";
			for (QChar& ch : name)
			{
				if (illegal.contains(ch))
					ch = QChar::fromLatin1('_');
			}
			t.fileNameHint = name.trimmed();
		}
		_lastCaptureResults = _autoCapture->runBatch(targets, watermarkOff, this,
			[this](int done, int total, const QString& key)
			{
				if (_autoPreview != nullptr)
					_autoPreview->setCaptureHint(QStringLiteral(
						"<span style='color:#606060;'>自动截图进行中（%1/%2）：槽「%3」…"
						"请勿操作 3D 视口</span>").arg(done).arg(total).arg(key));
			});
		//R3X-02：项目代币比对（_config.projectId 已被切项目链改为新项目=批量结果属旧项目）
		if (_config.projectId() != batchProjectId)
		{
			_lastCaptureResults.clear();
			_captureBatchRan = false;
			_captureBatchDiscarded = true;   //R4X-03：供取消终态提示行让位主因措辞
			if (_autoPreview != nullptr)
				_autoPreview->setCaptureHint(QStringLiteral(
					"<span style='color:#B8860B;'>批量截图期间项目已切换，本次截图结果已丢弃"
					"（防跨项目污染），本次导出未执行。</span>"));
			const QString msg = QStringLiteral("批量截图期间项目已切换，本次截图结果已丢弃（防跨项目污染），本次导出未执行");
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return true;
		}
		//成功槽回填（数据面）：路径入配置（slot_export 内 buildDataset 消费 imagePaths
		//——与手动抓取同一数据面）；页签③显示面回显统一在本段数据面写穿后经
		//rebuildImageTable+构建期身份路由执行（见下方 G6 段）
		int okCount = 0;
		int suspectCount = 0;
		for (const CaptureSlotResult& r : _lastCaptureResults)
		{
			if (!r.ok)
				continue;
			++okCount;
			if (r.suspect)
				++suspectCount;
			//【工况感知/FR-14】成功路径写工况维键（具体工况=槽键|case|<工况>；通配=槽键）
			//【G3 修复】pre 图号槽直抓=子图键"<key>#<序>"（preDirectRoute 构建期定序）
			//【补丁 2026-11-20：图片槽工况化隔离修复（用户实测）】pre 直抓子图键同拼
			//当前工况尾段（批量 pre 目标=单通配目标 r.caseName 恒空，落点=批量执行时
			//当前编辑工况的集合——与手动抓取链 slot_grabImage 同口径；_exporting 闸
			//保证批量期间 _currentCase 不漂移）。pre 无图号槽=基键通配落法不变
			QString okPathKey;
			const PreDirectRoute pr = preDirectRoute.value(r.slotKey);
			if (!pr.subKey.isEmpty())
			{
				okPathKey = (_currentCase.isEmpty()
						|| _currentCase == wildcardAllAutoCaseLabel())
					? pr.subKey
					: pr.subKey + QStringLiteral("|case|") + _currentCase;
			}
			else
				okPathKey = r.caseName.isEmpty()
					? r.slotKey : r.slotKey + QStringLiteral("|case|") + r.caseName;
			_config.imagePaths.insert(okPathKey, r.path);
			_config.imageWatermarks.insert(r.slotKey, watermarkOff);   //Q2-4 逐槽追溯
			//R3X-06：批量 C 成功槽以 Tab0 提示行+⚠ 可疑标记承担核对提示，移出试点
			//"待确认"计数面——批量新图已替换试点旧图，"待确认槽 N 处"不再指向旧截图
			_pendingConfirmKeys.remove(r.slotKey);
		}
		//R3X-01：本轮截图失败=该槽本次无效——旧图（上次导出/试点抓取/手动导入残留）不得
		//顶替缺项策略（逐槽 reason 承诺"该槽留空（缺项策略）"）：有映射且失败的槽覆盖
		//内存配置 imagePaths 条目为空（R4X-01 措辞对齐：_config 即持久化对象，该覆盖
		//随 slot_export 收尾/切项目 save 链落盘，非纯会话内）→buildDataset 不发射该槽→
		//按槽级 missing_policy 缺项（缺项预检/block_export 阻断同步生效，过期帧/变量态
		//旧画面不入交付件）；未映射跳过槽="保持现状"语义不变（12 §2.5 映射驱动口径）
			//R4X-02：取消通道（Aborted=用户[取消]/关闭/Esc 中止后未尝试槽）除外——按
			//R2L-03/FR-221"取消=保留现状"语义保留既有旧图原状（不进本轮"按缺项策略"清空
			//口径，不产生新图，不存在旧图顶替风险面）；真实失败码（超时/单色/映射失配/
			//视口关闭等）仍清空走缺项策略
			//【R1-F1】失败判定同步按工况维：仅具体记录槽（bySlot 无键而 byCaseSlot
			//有键）失败同样清空，旧图不得顶替缺项策略
			for (const CaptureSlotResult& r : _lastCaptureResults)
			{
				if (r.ok || r.skipped
					|| (!bySlot.contains(r.slotKey) && !byCaseSlot.contains(r.slotKey)))
					continue;
			if (r.reasonCode == QStringLiteral("Aborted"))
				continue;   //R4X-02：取消留用（槽保持原状，页签③呈现不改动）
			//【工况感知/FR-14】失败清空按工况维键（与成功路径同键口径）
			const QString failPathKey = r.caseName.isEmpty()
				? r.slotKey : r.slotKey + QStringLiteral("|case|") + r.caseName;
			_config.imagePaths.insert(failPathKey, QString());
			//R4X-05：失败清空=该槽已无图无可确认——同步移出试点"待确认"计数面（与
			//R3X-06 成功槽移出对称、B-204 清除分支同款），防"待确认槽 N 处"提示指向无图槽
			_pendingConfirmKeys.remove(r.slotKey);
		}
		//【G6 修复 2026-11-20（tdr-export-audit B-C01/已登记"Tab3 布局错乱"遗留）】
		//页签③行回显统一收口：数据面写穿后整表重建一次（FR-14 工况维键回显+G3 新
		//子图行落位），随后缩略图"已抓取（自动）/⚠ 可疑/失败"标记按构建期身份路由
		//（并行行映射 _imageRowSlotIdx/_imageRowSubNo——与"点谁抓谁"同款闭包身份，
		//此前按槽下标直写表行，图号分组通栏行/子图行布局下落错行显示）。数据面不动
		rebuildImageTable();
		{
			//构建期身份→表行定位（行映射即构建期身份：rebuildImageTable 刚重建，
			//并行数组与行一一对应；通栏行 slotIdx=-1 天然不命中）
			auto captureRowOf = [this](int slotIdx, int subNo) -> int
			{
				for (int r = 0; r < _imageRowSlotIdx.size(); ++r)
				{
					if (_imageRowSlotIdx.at(r) == slotIdx
						&& _imageRowSubNo.value(r, -1) == subNo)
						return r;
				}
				return -1;
			};
			auto routeOf = [this, &preDirectRoute](const CaptureSlotResult& r,
				int* subNo) -> int
			{
				if (preDirectRoute.contains(r.slotKey))
				{
					*subNo = preDirectRoute.value(r.slotKey).subNo;   //图号槽=子图序；其余=-1 基行
					return preDirectRoute.value(r.slotKey).slotIdx;
				}
				for (int si = 0; si < _imageSlots.size(); ++si)
				{
					if (_imageSlots.at(si).key == r.slotKey)
					{
						*subNo = -1;
						return si;
					}
				}
				return -1;
			};
			//成功槽回显（含 ⚠ 可疑标记——O3-5 提示性不阻断）
			for (const CaptureSlotResult& r : _lastCaptureResults)
			{
				if (!r.ok)
					continue;
				int subNo = -1;
				const int slotIdx = routeOf(r, &subNo);
				const int row = captureRowOf(slotIdx, subNo);
				if (row < 0)
					continue;
				QTableWidgetItem* item = readOnlyItem(r.suspect
					? QStringLiteral("已抓取·⚠ 可疑（自动）") : QStringLiteral("已抓取（自动）"));
				item->setIcon(QIcon(r.path));
				item->setToolTip(r.path + QStringLiteral("\n截图档：") + (watermarkOff
					? QStringLiteral("无水印（交付版）") : QStringLiteral("带水印"))
					+ (r.suspect ? QStringLiteral("\n⚠ 近单色画面，请人工核对") : QString()));
				_imageTable->setItem(row, 1, item);
			}
			//失败槽回显（仅映射槽——pre 直抓失败=留原状不清空，语义同 R4X-02 面）
			for (const CaptureSlotResult& r : _lastCaptureResults)
			{
				if (r.ok || r.skipped || r.reasonCode == QStringLiteral("Aborted")
					|| (!bySlot.contains(r.slotKey) && !byCaseSlot.contains(r.slotKey)))
					continue;
				int subNo = -1;
				const int slotIdx = routeOf(r, &subNo);
				const int row = captureRowOf(slotIdx, subNo);
				if (row < 0)
					continue;
				QTableWidgetItem* item = readOnlyItem(QStringLiteral("⚠ 截图失败（该槽留空，导出时显示“-”并在汇总中提醒）"));
				item->setToolTip(r.reason);
				_imageTable->setItem(row, 1, item);
			}
		}
		//【工况感知/FR-15】失败清单三列（工况,槽位,原因）——结果面板逐行披露
		for (const CaptureSlotResult& r : _lastCaptureResults)
		{
			if (r.ok || r.skipped || r.reasonCode == QStringLiteral("Aborted"))
				continue;
			_resultMessages->appendPlainText(QStringLiteral("失败｜工况：%1｜槽位：%2｜原因：%3")
				.arg(r.caseName.isEmpty() ? QStringLiteral("全部自动工况") : r.caseName,
					r.slotKey, r.reason));
		}
		//Tab0 提示行终态（⚠ 分级：失败/可疑黄字提示性不阻断——FR-343 同口径）
		//R4X-02：中止（Aborted）槽不入失败桶（旧图已保留原状），单列"中止保留原状"
		int failCount = 0;
		int skipCount = 0;
		int abortCount = 0;
		for (const CaptureSlotResult& r : _lastCaptureResults)
		{
			if (r.skipped) ++skipCount;
			else if (!r.ok && r.reasonCode == QStringLiteral("Aborted")) ++abortCount;
			else if (!r.ok) ++failCount;
		}
		if (_autoPreview != nullptr)
		{
			const QString tone = (failCount > 0 || suspectCount > 0)
				? QStringLiteral("#B8860B") : QStringLiteral("#008000");
			QString hint = QStringLiteral(
				"<span style='color:%1;'>自动截图完成：成功 %2 槽（可疑 %3）·失败 %4 槽·"
				"未设对应（跳过）%5 槽").arg(tone).arg(okCount).arg(suspectCount).arg(failCount).arg(skipCount);
			if (abortCount > 0)
				hint += QStringLiteral("·中止保留原状 %1 槽").arg(abortCount);
			hint += QStringLiteral("——失败原因与可疑提示见导出完成后的汇总信息。</span>");
			_autoPreview->setCaptureHint(hint);
		}
		return true;
	}

	//——三期批次 C：Tab0 截图槽列表（FR-333 建议列，12 §2.5 五槽建议口径）——
	void mStrengthReportDlg::refreshCaptureRows()
	{
		if (_autoPreview == nullptr)
			return;
		const bool switchOn = _semiAutoChk != nullptr && _semiAutoChk->isChecked();
		//LG-07：load 丢弃的非法映射计数黄字呈现（消"映射消失零线索"静默——E2.2 同精神；
		//计数随下次 load 重置）
		QString hintHtml;
		if (_config.lastMappingDroppedCount > 0)
			hintHtml += QStringLiteral(
				"<br><span style='color:#B8860B;'>⚠ 项目配置中 %1 条非法槽位对应已丢弃"
				"（帧号非法；可在[对应设置…]重新配置）</span>")
				.arg(_config.lastMappingDroppedCount);
		if (_autoPreview != nullptr)
		{
			_autoPreview->setCaptureHint(hintHtml + (switchOn ? QStringLiteral(
				"自动截图：已开启——一键导出将按下方对应设置逐槽批量截图"
				"（单槽失败留空走缺项策略，不阻塞导出）；逐槽对应编辑请用[对应设置…→页签③]。")
				: QStringLiteral("自动截图：开关关闭。开启与逐槽对应请在「截图槽管理」页签设置"
						"（页签③\"自动截图\"开关+[对应设置…]）；开启后一键导出将按对应设置批量截图。")));
		}
		QList<mStrengthReportAutoPreview::CaptureSlotRow> rows;
		if (_imageSlots.isEmpty())
		{
			_autoPreview->setCaptureSlots(rows);
			return;
		}
		//建议源（FR-333"建议·来自自动扫描"）：批次 B 峰值帧号副产品同源（_autoAssembly.cases
		//的 stressPeakFrameId/dispMaxFrameId）+automation 节变量映射（T3-1 通道产物）；
		//装配未就绪=无建议（防陈旧装配缓存串建议——CB-01 隔离口径）
		const AutomationConfig automation = AutoAssembler::parseAutomation(_automationNode);
		QString stressCase;
		int stressFrame = -1;
		QString dispCase;
		int dispFrame = -1;
		double stressBest = 0.0;
		double dispBest = 0.0;
		bool haveStress = false;
		bool haveDisp = false;
		if (_assemblyReady)
		{
			for (const AssemblyResult::CaseScan& scan : _autoAssembly.cases)
			{
				if (scan.stressPeak.value.isDouble()
					&& (!haveStress || scan.stressPeak.value.toDouble() > stressBest))
				{
					stressBest = scan.stressPeak.value.toDouble();
					stressCase = scan.caseName;
					stressFrame = scan.stressPeakFrameId;
					haveStress = true;
				}
				if (scan.dispMax.value.isDouble()
					&& (!haveDisp || scan.dispMax.value.toDouble() > dispBest))
				{
					dispBest = scan.dispMax.value.toDouble();
					dispCase = scan.caseName;
					dispFrame = scan.dispMaxFrameId;
					haveDisp = true;
				}
			}
		}
		for (const ImageSlot& slot : _imageSlots)
		{
			mStrengthReportAutoPreview::CaptureSlotRow row;
			row.key = slot.key;
			//【G1 修复 2026-11-20】前处理来源槽映射列显人话口径（不参与对应、批量
			//直抓）——此前误显示"SolidColor·当前帧"四元组文本（采纳死映射时代的
			//残留展示），误导用户以为已配置生效
			if (slotIsPreSource(slot.key))
			{
				row.mappingText = QStringLiteral("前处理直抓（不设对应）");
				rows.append(row);
				continue;
			}
			//映射列：四元组文本（旧 int 形态=仅帧维标注，R3-9）；【工况感知/O6/26】
			//按通配记录展示+具体工况记录计数后缀（D-07 采纳落通配记录口径）
			const QJsonObject quad = _config.slotMappings.value(slot.key);
			int specificCount = 0;
			{
				const QString prefix = slot.key + QStringLiteral("|case|");
				for (auto sit = _config.slotMappings.constBegin();
					sit != _config.slotMappings.constEnd(); ++sit)
				{
					if (sit.key().startsWith(prefix))
						++specificCount;
				}
			}
			if (!quad.isEmpty())
			{
				QStringList parts;
				const QString caseText = quad.value(QStringLiteral("case")).toString();
				const int f = quad.value(QStringLiteral("frame")).toInt(-1);
				const QString varText = quad.value(QStringLiteral("var")).toString();
				const QString compoText = quad.value(QStringLiteral("compo")).toString();
				if (!caseText.isEmpty())
					parts.append(caseText);
				if (f > 0)
					parts.append(QStringLiteral("帧%1").arg(f));
				if (!varText.isEmpty())
					parts.append(compoText.isEmpty() ? varText
						: QStringLiteral("%1/%2").arg(varText, compoText));
				if (specificCount > 0)
					parts.append(QStringLiteral("%1 个工况专用记录").arg(specificCount));
				row.mappingText = parts.isEmpty() ? QStringLiteral("-")
					: parts.join(QStringLiteral("·"));
			}
			else if (specificCount > 0)
			{
				row.mappingText = QStringLiteral("通配未设·%1 个工况专用记录").arg(specificCount);
			}
			else
			{
				const int legacy = _config.slotFrameMap.value(slot.key, -1);
				row.mappingText = legacy > 0
					? QStringLiteral("帧%1（旧版仅设帧号）").arg(legacy) : QStringLiteral("-");
			}
			//建议列（12 §2.5：网格图=SolidColor+当前帧；失稳=映射工况+指定阶次；
			//位移=位移最大值帧；应力=应力峰值帧——槽键关键词匹配，不匹配=无建议）
			QString sug;
			const QString lk = slot.key.toLower();
			if (lk.contains(QStringLiteral("mesh")) || lk.contains(QStringLiteral("boundary"))
				|| slot.key.contains(QStringLiteral("网格")))
			{
				sug = QStringLiteral("SolidColor·当前帧（网格图）");
			}
			else if ((lk.contains(QStringLiteral("buckle")) || slot.key.contains(QStringLiteral("失稳")))
				&& !automation.bucklingMap.isEmpty())
			{
				//首条失稳映射（工况→阶次）→阶次对应帧号（getCaseFrameNamesAndIDs 只读枚举）
				auto buckIt = automation.bucklingMap.constBegin();
				if (buckIt != automation.bucklingMap.constEnd())
				{
					{
						const std::vector<QPair<QString, int>> frames =
							frameListOfCase(currentPostNameDlg(), buckIt.key());
						const int idx = buckIt.value() - 1;
						if (idx >= 0 && idx < frames.size())
							sug = QStringLiteral("%1·%2阶（帧%3）")
								.arg(buckIt.key()).arg(buckIt.value()).arg(frames.at(idx).second);
					}
				}
			}
			else if ((lk.contains(QStringLiteral("disp")) || slot.key.contains(QStringLiteral("位移")))
				&& haveDisp && automation.displacement.valid
				&& !automation.displacement.names.isEmpty())
			{
				sug = QStringLiteral("%1·帧%2·%3(%4)").arg(dispCase).arg(dispFrame)
					.arg(automation.displacement.names.first(),
						automation.displacement.compo);
			}
			else if ((lk.contains(QStringLiteral("stress")) || slot.key.contains(QStringLiteral("应力")))
				&& haveStress && automation.stressPeak.valid
				&& !automation.stressPeak.names.isEmpty())
			{
				sug = QStringLiteral("%1·帧%2·%3(%4)").arg(stressCase).arg(stressFrame)
					.arg(automation.stressPeak.names.first(), automation.stressPeak.compo);
			}
			row.suggestionText = sug;
			rows.append(row);
		}
		_autoPreview->setCaptureSlots(rows);
	}

	int mStrengthReportDlg::adoptAllCaptureSuggestions()
	{
		//D-07：映射为空时逐槽自动采纳截图建议。采纳路径复用 slot_adoptCaptureSuggestion
		//（写 _config.slotMappings+移除旧 slotFrameMap 条目+save+refreshCaptureRows——与
		//手动点[采纳建议]逐行完全一致语义，不复制建议构建/写入逻辑）；无建议可采纳的槽
		//该函数内部直接 return（不落映射），以采纳后映射计数为准
		//【G1 修复 2026-11-20（tdr-export-audit 中危）】前处理来源槽不参与映射语义
		//（批量链按直抓目标执行）——此前无排除：全 pre 配置下为 pre 槽写入永不消费的
		//死映射，且采纳计数>0 仍弹"无建议"误报（D-07 闸判定已同步把 pre 直抓目标视为
		//有效执行面，见 runAutoCaptureBatch）
		int adopted = 0;
		if (_autoPreview == nullptr)
			return 0;
		for (const ImageSlot& slot : _imageSlots)
		{
			if (slotIsPreSource(slot.key))
				continue;   //【G1】pre 槽不采纳不落映射
			if (!_config.slotMappings.value(slot.key).isEmpty())
				continue;   //已有映射的槽不覆盖（仅补空）
			slot_adoptCaptureSuggestion(slot.key);
			if (!_config.slotMappings.value(slot.key).isEmpty())
				++adopted;
		}
		return adopted;
	}

	void mStrengthReportDlg::slot_adoptCaptureSuggestion(const QString& slotKey)
	{
		//采纳才落 slotMappings（建议≠配置——FR-333/12 §2.5；采纳后随项目配置落盘 D-12）
		if (_exporting)
			return;
		//【G1 修复】前处理来源槽不参与映射语义（映射四元组对 pre 槽永不消费——批量
		//剔除/直抓无映射语义；行级采纳同闸防死映射写入，与映射对话框 writeRows 的
		//pre 存量移除口径一致）
		if (slotIsPreSource(slotKey))
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]槽「%1」为前处理来源，不参与槽位对应（批量直接抓取前处理视口）").arg(slotKey), true);
			return;
		}
		const AutomationConfig automation = AutoAssembler::parseAutomation(_automationNode);
		QJsonObject quad;
		const QString lk = slotKey.toLower();
		if (lk.contains(QStringLiteral("mesh")) || lk.contains(QStringLiteral("boundary"))
			|| slotKey.contains(QStringLiteral("网格")))
		{
			quad.insert(QStringLiteral("var"), QStringLiteral("SolidColor"));   //帧维=当前帧不切
		}
		else if ((lk.contains(QStringLiteral("buckle")) || slotKey.contains(QStringLiteral("失稳")))
			&& !automation.bucklingMap.isEmpty())
		{
			auto buckIt = automation.bucklingMap.constBegin();
			if (buckIt == automation.bucklingMap.constEnd())
				return;
			const std::vector<QPair<QString, int>> frames =
				frameListOfCase(currentPostNameDlg(), buckIt.key());
			const int idx = buckIt.value() - 1;
			if (idx < 0 || idx >= static_cast<int>(frames.size()))
				return;
			quad.insert(QStringLiteral("case"), buckIt.key());
			quad.insert(QStringLiteral("frame"), frames.at(idx).second);
		}
		else if ((lk.contains(QStringLiteral("disp")) || slotKey.contains(QStringLiteral("位移")))
			&& automation.displacement.valid && !automation.displacement.names.isEmpty())
		{
			//位移建议=位移最大值帧（_autoAssembly 副产品同源）
			for (const AssemblyResult::CaseScan& scan : _autoAssembly.cases)
			{
				if (scan.dispMaxFrameId > 0)
				{
					quad.insert(QStringLiteral("case"), scan.caseName);
					quad.insert(QStringLiteral("frame"), scan.dispMaxFrameId);
					quad.insert(QStringLiteral("var"), automation.displacement.names.first());
					if (!automation.displacement.compo.isEmpty())
						quad.insert(QStringLiteral("compo"), automation.displacement.compo);
					break;
				}
			}
			if (quad.isEmpty())
				return;
		}
		else if ((lk.contains(QStringLiteral("stress")) || slotKey.contains(QStringLiteral("应力")))
			&& automation.stressPeak.valid && !automation.stressPeak.names.isEmpty())
		{
			//应力建议=应力峰值帧（FR-333：最大应力槽=应力峰值帧，副产品结构注释锁死）
			for (const AssemblyResult::CaseScan& scan : _autoAssembly.cases)
			{
				if (scan.stressPeakFrameId > 0)
				{
					quad.insert(QStringLiteral("case"), scan.caseName);
					quad.insert(QStringLiteral("frame"), scan.stressPeakFrameId);
					quad.insert(QStringLiteral("var"), automation.stressPeak.names.first());
					if (!automation.stressPeak.compo.isEmpty())
						quad.insert(QStringLiteral("compo"), automation.stressPeak.compo);
					break;
				}
			}
			if (quad.isEmpty())
				return;
		}
		else
		{
			return;   //无建议可采纳（按钮态已禁用，防御）
		}
		_config.slotMappings.insert(slotKey, quad);
		_config.slotFrameMap.remove(slotKey);
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
		refreshCaptureRows();
	}

	void mStrengthReportDlg::slot_clearCaptureMapping(const QString& slotKey)
	{
		//清除=回退手动（该槽不参与自动截图；保留既有截图路径不动）
		if (_exporting)
			return;
		_config.slotMappings.remove(slotKey);
		_config.slotFrameMap.remove(slotKey);
		//【A-G3 修复（tdr-export-audit A 线中危）】清除覆盖该槽全部具体工况记录
		//（"|case|"变体）——此前仅清通配键，具体记录残留使槽仍参与批量截图（与
		//本行文案"该槽不参与自动截图"承诺相反），且陈旧归属记录无界面清理入口
		//（02 §3.4/O6 口径：清除=该槽全部键族出映射面）
		const QString casePrefix = slotKey + QStringLiteral("|case|");
		for (auto it = _config.slotMappings.begin();
			it != _config.slotMappings.end();)
		{
			if (it.key().startsWith(casePrefix))
				it = _config.slotMappings.erase(it);
			else
				++it;
		}
		QString saveErr;
		if (!_config.save(saveErr) && !saveErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(saveErr), true);
		refreshCaptureRows();
	}

	void mStrengthReportDlg::slot_jumpToControl(int role)
	{
		//12 §3.1"○可覆盖 点击→跳对应页签定位控件"：预览只读（消双真源），覆盖仍在页签
		//原控件进行（页签索引：0=Tab0，1~4=页签①~④——Tab0 前插仅索引位移）
		switch (role)
		{
		case mStrengthReportAutoPreview::JumpSoftwareName:   //软件名→页签①
			_tabs->setCurrentIndex(1);
			_softwareNameEdit->setFocus();
			_softwareNameEdit->selectAll();
			break;
		case mStrengthReportAutoPreview::JumpProjectSubject: //标题/对象名→页签①对象名
			_tabs->setCurrentIndex(1);
			_projectSubjectEdit->setFocus();
			_projectSubjectEdit->selectAll();
			break;
		case mStrengthReportAutoPreview::JumpExportTab:      //缺项策略/输出/水印→页签④
			_tabs->setCurrentIndex(4);
			break;
		//三期批次 B（FR-311/312/313）：单元类型+默认句四键→页签①对应录入框
		case mStrengthReportAutoPreview::JumpElementType:
			_tabs->setCurrentIndex(1);
			_elementTypeEdit->setFocus();
			_elementTypeEdit->selectAll();
			break;
		case mStrengthReportAutoPreview::JumpConstraintDesc:
			_tabs->setCurrentIndex(1);
			_constraintDescEdit->setFocus();
			_constraintDescEdit->selectAll();
			break;
		case mStrengthReportAutoPreview::JumpLoadCaseDesc:
			_tabs->setCurrentIndex(1);
			_loadCaseDescEdit->setFocus();
			_loadCaseDescEdit->selectAll();
			break;
		case mStrengthReportAutoPreview::JumpLoadType:
			_tabs->setCurrentIndex(1);
			_loadTypeEdit->setFocus();
			_loadTypeEdit->selectAll();
			break;
		case mStrengthReportAutoPreview::JumpCalcMethod:
			_tabs->setCurrentIndex(1);
			_calcMethodEdit->setFocus();
			_calcMethodEdit->selectAll();
			break;
		default:
			break;
		}
	}

	void mStrengthReportDlg::slot_importImage(int row, int slotIdxExpect, int subNoExpect)
	{
		if (_exporting || row < 0 || row >= _imageRowSlotIdx.size())
			return;
		//【补丁 2026-11-19：点谁抓谁】同 slot_grabImage——路由身份=构建期捕获
		int slotIdx = slotIdxExpect;
		if (slotIdx < 0)
			slotIdx = _imageRowSlotIdx.at(row);
		if (slotIdx < 0 || slotIdx >= _imageSlots.size())
			return;
		switchProjectConfigIfNeeded();   //CB-01：导入路径随当前项目配置
		//【补丁 2026-11-19：截图槽三缺陷③】行映射与点击身份漂移=显式告警+重建
		//（此前静默 return=实测"无反应"缺陷面）
		if (_exporting || row < 0 || row >= _imageRowSlotIdx.size()
			|| _imageRowSlotIdx.at(row) != slotIdx
			|| (row < _imageRowSubNo.size() && subNoExpect != -99
				&& _imageRowSubNo.at(row) != subNoExpect))
		{
			//【补丁 2026-11-19：截图槽三缺陷③（文案人话化+防抖）】同 slot_grabImage
			//——黑话"行 N 映射漂移"废止；同一重建周期只提示一次
			if (!_slotDriftNotified)
			{
				_slotDriftNotified = true;
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]截图槽列表已刷新，请重新点击[导入]"), true);
			}
			rebuildImageTable();
			return;
		}
		const QString file = QFileDialog::getOpenFileName(this,
				QStringLiteral("导入外部图片"), QString(),
			QStringLiteral("图片 (*.png *.jpg *.jpeg *.bmp)"));
		if (file.isEmpty())
			return;
		const QString key = _imageSlots.at(slotIdx).key;
		//【Q1 动态子图】动态行：>=0=替换该张；-2=追加下一编号——路径入子图键
		int subNo = -1;
		if (row < _imageRowSubNo.size())
			subNo = _imageRowSubNo.at(row);
		QString storeKey = key;
		if (subNo >= 0 || subNo == -2)
		{
			const int effIdx = (subNo >= 0)
				? subNo : dynSubLetters(_imageSlots.at(slotIdx)).size();
			storeKey = key + QStringLiteral("#") + dynSubLetter(effIdx);
		}
		//【工况感知/FR-14】导入写工况维键（具体工况记录优先，同抓取路径口径）
		//【补丁 2026-11-20：图片槽工况化隔离修复（用户实测）】pre 图号槽动态行（子图
		//键写）同按当前工况落尾段键（与 slot_grabImage 同口径）；pre 基行（无图号槽
		//旧链）保持通配键不变（本补丁范围=图号槽子图集合）
		const bool importSubWrite = (storeKey != key);
		const QString importCaseSuffix
			= (_currentCase.isEmpty()
				|| _currentCase == wildcardAllAutoCaseLabel()
				|| (slotIsPreSource(key) && !importSubWrite))
			? QString() : QStringLiteral("|case|") + _currentCase;
		const QString pathKey = storeKey + importCaseSuffix;
		_config.imagePaths.insert(pathKey, file);
		_pendingConfirmKeys.remove(storeKey);   //B-204：导入替换=确认语义，移出待确认计数
		if (storeKey != key)
		{
			//【Q1 动态子图】追加行=新子图行落位；替换行=刷新——整表重建
			rebuildImageTable();
			refreshMissingStatusLine();   //【D-F6 修复】补图成功→缺项计数/状态行同步
			//【审计R1 E-06】图记录即时落盘（同 slot_grabImage 口径）
			{
				QString saveErr;
				if (!_config.save(saveErr) && !saveErr.isEmpty())
					MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
						QStringLiteral("[强度报告]%1").arg(saveErr), true);
			}
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
				QStringLiteral("[强度报告]子图「%1」已导入：%2").arg(storeKey, file), true);
			return;
		}
		_pendingConfirmKeys.remove(key);   //B-204：导入替换=确认语义，移出待确认计数
		QTableWidgetItem* item = readOnlyItem(QStringLiteral("已导入"));
		item->setIcon(QIcon(file));
		item->setToolTip(file);
		_imageTable->setItem(row, 1, item);
		refreshMissingStatusLine();   //【D-F6 修复】补图成功→缺项计数/状态行同步
		//【审计R1 E-06】图记录即时落盘（同 slot_grabImage 口径）
		{
			QString saveErr;
			if (!_config.save(saveErr) && !saveErr.isEmpty())
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(saveErr), true);
		}
	}

	void mStrengthReportDlg::slot_clearImage(int row, int slotIdxExpect, int subNoExpect)
	{
		if (_exporting || row < 0 || row >= _imageRowSlotIdx.size())
			return;
		//【补丁 2026-11-19：点谁抓谁】同 slot_grabImage——路由身份=构建期捕获
		int slotIdx = slotIdxExpect;
		if (slotIdx < 0)
			slotIdx = _imageRowSlotIdx.at(row);
		if (slotIdx < 0 || slotIdx >= _imageSlots.size())
			return;
		//【Q1 动态子图】子图行[清除]=删除该张并按编号重排（跨通配/具体键变体）
		//【补丁 2026-11-19】子图序以构建期身份为准（行映射漂移时行号直读会删错张）
		int subNo = -1;
		if (row < _imageRowSubNo.size())
			subNo = (subNoExpect != -99) ? subNoExpect : _imageRowSubNo.at(row);
		if (subNo >= 0)
		{
			deleteDynSubImage(slotIdx, subNo);
			rebuildImageTable();
			refreshMissingStatusLine();   //【D-F6 修复】删除子图→缺项计数/状态行同步
			//【审计R1 E-06】图记录即时落盘（子图重排改写 imagePaths/imageCaptions）
			{
				QString saveErr;
				if (!_config.save(saveErr) && !saveErr.isEmpty())
					MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
						QStringLiteral("[强度报告]%1").arg(saveErr), true);
			}
			return;
		}
		const QString key = _imageSlots.at(slotIdx).key;
		//【工况感知/FR-14】清除按（当前工况,槽）：具体工况视图清具体键（无具体记录时
		//清通配键）；通配视图清通配键
		const QString pathKey = caseImageKey(key);
		_config.imagePaths.insert(pathKey, QString());
		_pendingConfirmKeys.remove(key);   //B-204：清除=移出待确认计数（槽已无图）
		_imageTable->setItem(row, 1, readOnlyItem(QStringLiteral("⚠ 缺图")));
		refreshMissingStatusLine();   //【D-F6 修复】清除成功→缺项计数/状态行同步
		//【审计R1 E-06】图记录即时落盘（清图落空路径键也属图记录变更）
		{
			QString saveErr;
			if (!_config.save(saveErr) && !saveErr.isEmpty())
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(saveErr), true);
		}
	}

	void mStrengthReportDlg::slot_saveConfig()
	{
		switchProjectConfigIfNeeded();   //CB-01：保存永远落"当前项目"的配置文件（D-12）
		//FR-45：保存内容=规则模板包路径+元信息+全部人工补录值+输出路径记忆（+页签③槽图路径）
		collectUiToConfig();
		QString err;
		if (_config.save(err))
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
				QStringLiteral("[强度报告]项目配置已保存：%1").arg(_config.configFilePath()), true);
		}
		else
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
				QStringLiteral("[强度报告]%1").arg(err), true);
		}
	}

	void mStrengthReportDlg::slot_missingPrecheck()
	{
		switchProjectConfigIfNeeded();   //CB-01：预检随当前项目态
		collectUiToConfig();
		//【G2 修复 2026-11-20】计数与详情收敛单一来源函数（同次点击状态行/详情面
		//一套口径——此前详情面对图号槽有子图感知分支、计数函数只查通配基键，
		//同屏两套结论自相矛盾）
		QStringList detail;
		_missingCount = countMissingItems(&detail);
		//【D-F4 修复（tdr-export-audit 低危）+BUG-304 语义定版 2026-11-20】keep_blank
		//槽信息行（不计入缺项数——keep_blank 契约=留空不打缺项告警；引擎解析序已改订
		//为槽级声明＞override→keep_blank 槽按槽级声明留空，不受页签④策略（含阻断导出）
		//影响——此行降级为提示非告警：留空槽导出留空、不写"-"不阻断）
		if (_missingPolicyCombo->currentData().toString() == QStringLiteral("block_export"))
		{
			QStringList kbSlots;
			for (const TextSlotRow& r : _textSlotRows)
			{
				if (r.missingPolicy == QStringLiteral("keep_blank")
					&& textSlotCurrentValue(r.bind).trimmed().isEmpty())
					kbSlots.append(r.bind);
			}
			for (const TextSlotRow& r : _caseTextSlotRows)
			{
				if (r.missingPolicy != QStringLiteral("keep_blank"))
					continue;
				bool anyValue = false;
				for (const CaseEntry& e : _caseList)
				{
					const QString key = e.name + QStringLiteral("|") + r.bind;
					if (_config.caseTexts.contains(key)
						&& !_config.caseTexts.value(key).trimmed().isEmpty())
					{
						anyValue = true;
						break;
					}
				}
				if (!anyValue)
					kbSlots.append(r.bind);
			}
			if (!kbSlots.isEmpty())
				detail.append(QStringLiteral("提示：%1 个 keep_blank 槽按槽级声明留空"
					"（槽级策略优先，不受本策略影响；不写\"-\"不阻断）：%2").arg(kbSlots.size())
					.arg(kbSlots.join(QStringLiteral("、"))));
		}
		if (detail.isEmpty())
		{
			_precheckLabel->setText(QStringLiteral("<span style='color:#008000;'>无缺项</span>"));
		}
		else
		{
			_precheckLabel->setText(QStringLiteral("<span style='color:#B8860B;'>缺项 %1 项：%2</span>")
				.arg(detail.size()).arg(detail.join(QStringLiteral("；"))));
		}
		if (_loadState == Loaded)
			applyLoadState(_missingCount > 0
				? QStringLiteral("<span style='color:#B8860B;'>已加载·有缺项 %1 项 · 模板\"%2\"</span>")
					.arg(_missingCount).arg(_templateName)
				: QStringLiteral("<span style='color:#008000;'>已加载·检查通过 · 模板\"%1\"</span>")
					.arg(_templateName));
	}

	void mStrengthReportDlg::setExporting(bool exporting)
	{
		_exporting = exporting;
		_tabs->setEnabled(!exporting);                 //导出中：全页签禁用（02 §3.4）
		//【工况感知 03 §3.1-30】三区当前工况下拉纳入导出互斥禁用集（页签整体禁用已
		//覆盖本态——此行为"页签复使能而导出未完"的中间态防御，与 switchCurrentCase
		//的 _exporting 闸双保险）
		if (_caseComboText != nullptr) _caseComboText->setEnabled(!exporting);
		if (_caseComboTable != nullptr) _caseComboTable->setEnabled(!exporting);
		if (_caseComboImage != nullptr) _caseComboImage->setEnabled(!exporting);
		_containerPathEdit->setEnabled(!exporting);
		_browseContainerBtn->setEnabled(!exporting);
		_importTemplateBtn->setEnabled(!exporting);   //二期批次 D：导出中向导入口同禁用
		_revalidateBtnTop->setEnabled(!exporting);
		_revalidateBtnBottom->setEnabled(!exporting);
	_saveConfigBtn->setEnabled(!exporting);
	_cancelExportBtn->setEnabled(exporting);       //仅[取消]可用
	//R3P-01：导出收尾/启动的底部钮使能随单点刷新（判据=Loaded+非导出+非校验+装配就绪；
	//导出中本行恒禁用——_exporting 已先行置位）
	updateAutoPreviewUi();
		if (_autoPreview != nullptr)
			_autoPreview->setExporting(exporting);     //三期批次 A：Tab0 子状态机与导出链正交同步
		if (!exporting)
		{
			_progressBar->setValue(0);
			_stageLabel->clear();
		}
	}

	void mStrengthReportDlg::slot_export()
	{
		switchProjectConfigIfNeeded();   //CB-01：导出数据集必须装配"当前项目"的配置（防 A 字段串 B）
		if (_exporting)
			return;
		if (_loadState != Loaded)
		{
			//R3X-02 附带：批量段项目切换后一键导出链走到此分支此前为静默 return——
			//用户只见"自动截图完成"提示而无导出，无线索面；补消息收敛
			const QString msg = QStringLiteral("规则模板未加载——导出未执行，请先在顶部加载当前项目的规则模板文档(.rtdoc)");
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return;
		}
		//CB-04：校验进行中拒绝启动导出——Loaded 态可能是上一容器的陈旧态，且
		//导出重写数据集文件会与校验器读文件竞态（现两路径已分文件，此处为状态机互斥）
		if (_probe->isRunning())
		{
			const QString msg = QStringLiteral("规则模板检查进行中，请等待检查完成后再导出");
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return;
		}
		//PA-02：装配就绪门（S1 装配期/会话未建拒绝导出）——装配期放行会走 2 参合并口
		//=发射形状静默退回二期（meta/自动值全 null 无提示），且 runAutoAssemblyStep 被
		//_exporting 短路后 _assemblySession 残留、Tab0 永滞"正在自动装配…"死滞态。
		//按钮使能已按 _assemblyReady 收口（applyLoadState/setExporting），此处为入口
		//防御+口径落字；装配会话由 probe 完成/视口链自动触发，无需在此重排
		if (!_assemblyReady)
		{
			const QString msg = QStringLiteral(
				"自动取值尚未完成，请等待取值完成后导出（可在「一键导出」页签查看取值进度）");
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return;
		}
		//【工况感知 03 §3.1-29】装配前置校验+1 项（仅提示不阻断，02 §2.1 第 4 点口径）：
		//rules 无 loop_chapters 且存在 case.* 槽/手动工况>1 → 黄字"模板疑似含多工况章
		//但容器未声明循环，请重新消化模板"；证据面=rulesDocument 槽锚+手动工况数
		if (_rulesDocument.isObject())
		{
			const QJsonArray loops = _rulesDocument.object()
				.value(QStringLiteral("loop_chapters")).toArray();
			const bool hasCaseSlot = !_caseTextSlotRows.isEmpty()
				|| !_caseTableSlotKeys.isEmpty();
			if (loops.isEmpty() && (hasCaseSlot || _config.manual_cases.size() > 1))
			{
				const QString msg = QStringLiteral("模板疑似含多工况章但容器未声明循环"
					"（loop_chapters 为空）——工况数据将只写入模板章，请重新消化模板（导入模板…）");
				_resultMessages->appendPlainText(msg);
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(msg), true);
			}
		}
		if (!ensureOutputPath())
			return;
		collectUiToConfig();

		//缺项预检（02 §3.3：存在缺项按默认策略照常导出；策略=阻断导出时 GUI 拒绝启动）
		_missingCount = countMissingItems();
		const QString policy = _missingPolicyCombo->currentData().toString();
		if (_missingCount > 0 && policy == QStringLiteral("block_export"))
		{
			const QString msg = QStringLiteral("缺项预检发现 %1 项缺项，当前缺项策略=阻断导出，"
				"请补齐后在页签④重试").arg(_missingCount);
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return;
		}

		//数据集装配（FR-41+二期 FR-241：results=页签②录入值或 null，材料通道/verdict/
		//覆盖键随数据集发射；A-08 ok/err 语义——err 仅作告警汇总不阻断）。
		//三期批次 B 装配合并口（13 §3 Collector 行）：装配就绪时传入装配结果——buildDataset
		//内部按"录入＞自动＞默认句＞null"优先级逐键合并（meta 三键+对象名/单元类型+默认句
		//四键+cases.load_type+cases[].results 四键+materials[].reserve_factor+conclusion.
		//pass/fail 门随自动对象名激活；批次 A 注入口语义整体吸收于此）。未装配（退化）=
		//nullptr=二期发射形状逐字节兼容锚（R3-2 退化一致性，部件级 SHA1 逐值一致）
		QString datasetErr;
		const QJsonDocument dataset = _assemblyReady
			? mStrengthReportCollector::buildDataset(_config, datasetErr, &_autoAssembly)
			: mStrengthReportCollector::buildDataset(_config, datasetErr);
		//三期批次 A 元信息发射注入口语义已并入上方装配合并口（批次 B 收口——"自动"来源
		//meta.title/author/calc_file+project_subject 注入规则逐字保留，见 Collector::buildDataset
		//合并段注释；全部退化=零插入=二期发射形状逐字节兼容锚不变）
		//三期批次 A 注入块已并入 buildDataset 装配合并口（批次 B 收口——meta.title/author/
		//calc_file+project_subject"自动"来源注入规则逐字保留，且扩展至单元类型/默认句/
		//results 四键/材料剩余系数/conclusion.pass/fail 门）；此处置零重复注入
		const QJsonDocument& emission = dataset;
		const QString jsonPath = datasetJsonPath();
		QDir().mkpath(QFileInfo(jsonPath).absolutePath());
		QFile jsonFile(jsonPath);
		if (!jsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			const QString msg = QStringLiteral("导出数据文件写入失败：%1（%2）")
				.arg(jsonPath, jsonFile.errorString());
			_resultMessages->appendPlainText(msg);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
				QStringLiteral("[强度报告]%1").arg(msg), true);
			return;
		}
		jsonFile.write(emission.toJson(QJsonDocument::Indented));
		jsonFile.close();
		if (!datasetErr.isEmpty())
			_resultMessages->appendPlainText(QStringLiteral("导出数据提示：\n%1").arg(datasetErr));

		//输出路径记忆随项目配置落盘（02 §3.3：打开对话框即回显）
		QString cfgErr;
		if (!_config.save(cfgErr) && !cfgErr.isEmpty())
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
				QStringLiteral("[强度报告]%1").arg(cfgErr), true);

		MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
			QStringLiteral("[强度报告]开始导出：%1 → %2")
				.arg(_containerPathEdit->text(), _outputPathEdit->text()), true);
		_resultMessages->appendPlainText(QStringLiteral("——开始导出（缺项 %1 项，策略：%2）——")
			.arg(_missingCount).arg(_missingPolicyCombo->currentText()));
		_lastExportOutputPath = _outputPathEdit->text().trimmed();   //【B-01】"打开输出文件"路径快照（runner 实参同源）
		_openOutputBtn->setVisible(!_lastExportOutputPath.isEmpty());
		setExporting(true);

		QString err;
		if (!_runner->start(_containerPathEdit->text().trimmed(), jsonPath,
			_outputPathEdit->text().trimmed(), err))
		{
			setExporting(false);
			_resultMessages->appendPlainText(err);
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
				QStringLiteral("[强度报告]%1").arg(err), true);
		}
	}

	void mStrengthReportDlg::slot_cancelExport()
	{
		if (!_exporting)
			return;
		//LG-03：S3 批量截图段取消（此刻引擎尚未启动）——置整链取消旗标+中止剩余槽，
		//批量收尾后一键导出链跳过导出段（与导出中取消同一按钮，两段各自有定义）
		if (_autoCapture != nullptr && _autoCapture->batchActive())
		{
			_oneClickCancelled = true;
			_autoCapture->abortBatch();
			return;
		}
		_runner->cancel();   //03：取消=kill+清理 tmp；成败收尾统一在 finished 汇总
	}

	void mStrengthReportDlg::slot_onStageProgress(const QString& stage, int pct, const QString& msg)
	{
		_progressBar->setValue(pct);
		_stageLabel->setText(QStringLiteral("%1 %2").arg(stage, msg));
		_resultMessages->appendPlainText(QStringLiteral("[%1 %2%%] %3").arg(stage).arg(pct).arg(msg));
		if (_autoPreview != nullptr)
			_autoPreview->setStageText(QStringLiteral("%1 %2").arg(stage, msg));   //三期批次 A：S5 透传
	}

	void mStrengthReportDlg::slot_onExportFinished(bool ok, const QString& summary)
	{
		setExporting(false);
		//自动化终态记录（tdr-export-audit E 线）：脚本完成条件探针 strengthExportIdle
		//经 automationExportSettled/Ok/Summary 轮询收口（人工链零触碰）
		_automationExportSettled = true;
		_automationExportOk = ok;
		_automationExportSummary = summary;
		//【B-01】导出成败刷新"打开输出文件"入口：成功=显示（路径已在 slot_export 快照）；
		//失败=隐藏（文件大概率未产出，避免无效入口）
		if (_openOutputBtn != nullptr)
			_openOutputBtn->setVisible(ok && !_lastExportOutputPath.isEmpty());
		_resultMessages->appendPlainText(ok
			? QStringLiteral("✔ %1").arg(summary)
			: QStringLiteral("✘ %1").arg(summary));
		//B-204（C13 裁定④）：试点"待确认"标记维持提示性、不阻断导出——补偿=导出成功
		//汇总增列"试点待确认槽 N 处"计数提示（N=试点抓取且未经手动抓取/导入/清除替换的
		//声明槽位数；N=0 不显示）。计数键面=_pendingConfirmKeys∩当前声明槽（容器会话内）
		if (ok)
		{
			int pendingConfirm = 0;
			for (const ImageSlot& slot : _imageSlots)
			{
				if (_pendingConfirmKeys.contains(slot.key))
					++pendingConfirm;
			}
			if (pendingConfirm > 0)
			{
				const QString tipLine = QStringLiteral("⚠ 自动截图待确认槽 %1 处（请核对缩略图后再交付）")
					.arg(pendingConfirm);
				_resultMessages->appendPlainText(tipLine);
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(tipLine), true);
			}
			//BUG-302（C14②/B-303，11 §8 C14③）：导出成功汇总披露行（"确认不打扰机制"
			//审计对价——12 §2.1；批次 C 截图行=第三行拼接留位）。行 1=采用规则层默认句
			//N 处（逐键列出：键位名+句首截断）；行 2=自动采集结果数值 N 项（逐工况×键+
			//逐材料键列出：名/键/值，上限 10 项超出折叠"…等 N 项（详见页签②）"）；
			//N=0 该行不显示（三态）
			{
				//行 1：默认句披露（N=defaultSentenceCount 既有计数；来源=规则层默认句键）
				if (_autoAssembly.defaultSentenceCount > 0)
				{
					QStringList sentenceItems;
					for (auto it = _autoAssembly.items.constBegin();
						it != _autoAssembly.items.constEnd(); ++it)
					{
						const AutoValue& item = it.value();
						if (item.source != QStringLiteral("规则层默认句")
							|| item.value.isNull() || !item.value.isString())
							continue;
						const QString sentence = item.value.toString();
						sentenceItems.append(QStringLiteral("%1=%2%3")
							.arg(it.key(), sentence.left(12),
								sentence.size() > 12 ? QStringLiteral("…") : QString()));
					}
					if (!sentenceItems.isEmpty())
					{
						const QString line = QStringLiteral("采用规则层默认句 %1 处：%2")
							.arg(_autoAssembly.defaultSentenceCount)
							.arg(sentenceItems.join(QStringLiteral("；")));
						_resultMessages->appendPlainText(line);
					}
				}
				//行 2：自动采集结果数值披露（逐工况×键+逐材料 reserve；仅非 null 扫描/
				//计算值——上限 10 项折叠）。V-301（验收遗留微修复，与 C14① 排除清单对齐）：
				//录入覆盖键排除（E3-7 并存场景）——用户已录入键的未采纳自动值不以"自动采集"
				//名义披露（判定=config.caseResults/materialValues 与 C14① 计数同判定）
				{
					struct ScanItem { QString where; QString key; QString value; };
					QVector<ScanItem> scanItems;
					//【R1-F12/B-11】契约键清单消费公共 helper（此前散写）；【R1-F11/H11】
					//披露名用中文项名（此前英文键直出）
					QStringList resultKeys;
					QStringList resultNames;
					for (const QString& k : contractResultKeys())
						resultKeys.append(k.section(QLatin1Char('.'), -1));
					resultNames << QStringLiteral("应力峰值") << QStringLiteral("位移最大值")
						<< QStringLiteral("失稳模态阶次") << QStringLiteral("剩余系数");
					for (const AssemblyResult::CaseScan& scan : _autoAssembly.cases)
					{
						const QJsonObject enteredCase =
							_config.caseResults.value(scan.caseName);
						const AutoValue* vals[4] =
						{ &scan.stressPeak, &scan.dispMax, &scan.buckling, &scan.reserve };
						for (int i = 0; i < 4; ++i)
						{
							if (vals[i]->value.isNull())
								continue;   //null=走缺项=失败计数披露面（failCount），不列数值项
							//V-301：录入键排除（与 C14① 计数同判定——未采纳自动值不披露）
							const QJsonValue enteredVal =
								enteredCase.value(resultKeys.at(i));
							if (!enteredVal.isNull() && !enteredVal.isUndefined())
								continue;
							QString text;
							if (vals[i]->value.isDouble())
								text = QLocale::c().toString(vals[i]->value.toDouble(), 'g', 15);
							else if (vals[i]->value.isString())
								text = vals[i]->value.toString();
							if (!text.isEmpty())
								scanItems.append({ scan.caseName, resultNames.at(i), text });
						}
					}
					for (auto it = _autoAssembly.materialReserves.constBegin();
						it != _autoAssembly.materialReserves.constEnd(); ++it)
					{
						const AutoValue& rf = it.value();
						if (rf.value.isNull() || !rf.value.isDouble())
							continue;
						//V-301：材料录入 reserve 排除（与 C14① 计数同判定）
						const QJsonValue enteredRf = _config.materialValues
							.value(it.key()).value(QStringLiteral("reserve_factor"));
						if (!enteredRf.isNull() && !enteredRf.isUndefined())
							continue;
						scanItems.append({ QStringLiteral("材料"), it.key(),
							QLocale::c().toString(rf.value.toDouble(), 'g', 15) });
					}
					const int total = scanItems.size();
					if (total > 0)
					{
						QStringList rendered;
						const int showMax = qMin(total, 10);
						for (int i = 0; i < showMax; ++i)
						{
							const ScanItem& item = scanItems.at(i);
							rendered.append(QStringLiteral("%1/%2=%3")
								.arg(item.where, item.key, item.value));
						}
						QString line = QStringLiteral("自动采集数值 %1 项：%2")
							.arg(total).arg(rendered.join(QStringLiteral("；")));
						if (total > 10)
							line += QStringLiteral("；…等 %1 项（详见页签②）").arg(total);
						_resultMessages->appendPlainText(line);
					}
				}
				//行 3（三期批次 C 截图行=BUG-302 第三行拼接留位兑现，12 §2.1）：自动截图
				//成功 N 槽·失败 M 槽（原因分类逐槽列出，上限 10 折叠）+可疑 K 槽提示
				//（O3-5 单色检测提示性不阻断）；_captureBatchRan=false（开关关/映射空）
				//该行不显示=批次 B 行为零变化（Q3-3 回归锚）
				if (_captureBatchRan)
				{
					int okN = 0;
					int failN = 0;
					int suspectN = 0;
					int abortN = 0;
					QStringList failItems;
					for (const CaptureSlotResult& r : _lastCaptureResults)
					{
						if (r.ok)
						{
							++okN;
							if (r.suspect)
								++suspectN;
						}
						else if (!r.skipped && r.reasonCode == QStringLiteral("Aborted"))
							++abortN;   //R4X-02：取消通道槽保留原状，不入失败桶
						else if (!r.skipped)
						{
							++failN;
							failItems.append(QStringLiteral("%1=%2")
								.arg(r.slotKey, captureFailLabel(r.reasonCode)));
						}
					}
					if (okN + failN + abortN > 0)
					{
						QString capLine = QStringLiteral("自动截图成功 %1 槽·失败 %2 槽")
							.arg(okN).arg(failN);
						if (!failItems.isEmpty())
						{
							const int showMax = qMin(failItems.size(), 10);
							QStringList shown = failItems.mid(0, showMax);
							capLine += QStringLiteral("（原因：%1%2）")
								.arg(shown.join(QStringLiteral("；")),
									failItems.size() > 10
									? QStringLiteral("；…等 %1 槽").arg(failItems.size())
									: QString());
						}
						//R4X-02：中止槽披露口径="取消保留原状 N 槽"（与页签③/Tab0 提示行一致）
						if (abortN > 0)
							capLine += QStringLiteral("；中止保留原状 %1 槽").arg(abortN);
						if (suspectN > 0)
							capLine += QStringLiteral("；⚠ 可疑（近单色）%1 槽，请逐槽核对缩略图")
								.arg(suspectN);
						_resultMessages->appendPlainText(capLine);
					}
				}
				//【A-G8 修复（tdr-export-audit 低危）】keep_blank 留空披露行：此前交付件
				//与完成汇总对"哪些占位按 keep_blank 留空"零披露，交付校核无从发现漏填。
				//留空判据=槽级声明 keep_blank 且当前无值（基础区=当前值空；工况区=清单
				//工况全部无值）；N=0 不显示（三态，回归零漂移）
				{
					QStringList kbLeftBlank;
					for (const TextSlotRow& r : _textSlotRows)
					{
						if (r.missingPolicy == QStringLiteral("keep_blank")
							&& textSlotCurrentValue(r.bind).trimmed().isEmpty())
							kbLeftBlank.append(r.bind);
					}
					for (const TextSlotRow& r : _caseTextSlotRows)
					{
						if (r.missingPolicy != QStringLiteral("keep_blank"))
							continue;
						bool anyValue = false;
						for (const CaseEntry& e : _caseList)
						{
							const QString key = e.name + QStringLiteral("|") + r.bind;
							if (_config.caseTexts.contains(key)
								&& !_config.caseTexts.value(key).trimmed().isEmpty())
							{
								anyValue = true;
								break;
							}
						}
						if (!anyValue)
							kbLeftBlank.append(r.bind);
					}
					if (!kbLeftBlank.isEmpty())
					{
						_resultMessages->appendPlainText(QStringLiteral(
							"留空（按 keep_blank 槽声明，不打缺项告警）%1 处：%2")
							.arg(kbLeftBlank.size())
							.arg(kbLeftBlank.join(QStringLiteral("、"))));
					}
				}
				//BUG-303 静默降级治理：形态识别失败→导出汇总披露（预览 ⚠ 行已在装配侧
				//__automation_shape__ 项——两处呈现，不留静默）
				const AutoValue shapeItem = _autoAssembly.items.value(
					QStringLiteral("__automation_shape__"));
				if (!shapeItem.warn.isEmpty())
					_resultMessages->appendPlainText(
						QStringLiteral("⚠ %1").arg(shapeItem.warn));
				//R3P-03：装配聚合告警披露（warns 全链零消费治理——PB-01 空白句逐键/
				//PA-10 names 错型/PB-03 同名多极限/E3-2 映射缺失/E3-3 格式回退/材料双空
				//降级的定位文本经此呈现；逐条列出、上限 10 折叠同 BUG-302 惯例；
				//N=0 不显示）。与 Tab0 汇总行 ⚠ 计数（悬停明细）同源双呈现；
				//形态失败 ⚠ 已有专属行（上方）——去重防同文双行
				QStringList warnItems = _autoAssembly.warns;
				if (!shapeItem.warn.isEmpty())
					warnItems.removeAll(shapeItem.warn);
				if (!warnItems.isEmpty())
				{
					const int total = warnItems.size();
					const int showMax = qMin(total, 10);
					QStringList rendered;
					for (int i = 0; i < showMax; ++i)
						rendered.append(warnItems.at(i));
					QString warnLine = QStringLiteral("自动化配置/取值告警 %1 条：%2")
						.arg(total).arg(rendered.join(QStringLiteral("；")));
					if (total > 10)
						warnLine += QStringLiteral("；…等 %1 条").arg(total);
					_resultMessages->appendPlainText(warnLine);
				}
			}
		}
		_resultMessages->appendPlainText(QString());
		if (_autoPreview != nullptr)
		{
			//三期批次 A：S6 完成态（12 §2.1 六态合并——S6 Done 后主按钮使能=支持重复一键导出
			//幂等 NFR-3.5）；主按钮使能随导出旗标解除正交刷新
			_autoPreview->finishExport(ok, summary.split(QLatin1Char('\n')).value(0));
			updateAutoPreviewUi();
		}
		//FR-35：输出窗口"[强度报告]"成败消息；失败文案已含引擎映射（占用/磁盘满/目录不可写）
		MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(ok ? 0 : 2,
			QStringLiteral("[强度报告]%1")
				.arg(summary.split(QLatin1Char('\n')).value(0)), true);
		//CB-01 收敛：导出期间发生项目切换时，switchProjectConfigIfNeeded 的自动重校验
		//被 slot_revalidate 的 _exporting 短路——导出收尾后容器路径在位而状态=未加载，补跑
		if (_loadState == NotLoaded && !_containerPathEdit->text().trimmed().isEmpty()
			&& !_probe->isRunning())
			slot_revalidate();
		//C-5 兜底复位：导出完成时强制恢复产品水印一次（防异常残留把水印长期丢失——E2.5；
		//正常抓取路径已由 LogoFlipGuard 析构收口，此为09 §0.2 要求的兜底点）
		mStrengthReportCollector::restoreViewportLogo();
	}

	void mStrengthReportDlg::reject()
	{
		//CB-03：Esc 触发 QDialog::reject()，不经 closeEvent——导出中复用同一二次确认
		//（02 §3.6"导出中 Esc 二次确认"；确认后 cancel() 再关闭，与 closeEvent 路径一致）
		if (_exporting)
		{
			//R2L-02：批量截图段（引擎未启动）与导出中分文案——措辞与实际进行中环节一致
			const bool batchNow = _autoCapture != nullptr && _autoCapture->batchActive();
			const QMessageBox::StandardButton choice = QMessageBox::question(this,
				QStringLiteral("强度计算报告导出"),
				batchNow
				? QStringLiteral("自动截图批量进行中，确认取消自动截图与本次导出并关闭对话框？")
				: QStringLiteral("导出正在进行中，确认取消导出并关闭对话框？"));
			if (choice != QMessageBox::Yes)
				return;
			_runner->cancel();
			//LG-03：S3 批量截图段（已并入导出互斥态）——确认取消=整链终止旗标，
			//批量收尾后导出段不再续跑（下方 abortAlignWait→abortBatch 即时中止）
			if (_autoCapture != nullptr && _autoCapture->batchActive())
				_oneClickCancelled = true;
		}
		abortAlignWait();   //批次 C：等待中的试点抓取随对话框关闭立即中止（B-6①）
		//C-5 兜底复位（Esc 关闭与 closeEvent 同口径）
		mStrengthReportCollector::restoreViewportLogo();
		QDialog::reject();
	}

	void mStrengthReportDlg::closeEvent(QCloseEvent* event)
	{
		//03 §4.5/T-15：导出中关闭→二次确认+cancel()（Esc 同路径）
		if (_exporting)
		{
			//R2L-02：批量截图段（引擎未启动）与导出中分文案——措辞与实际进行中环节一致
			const bool batchNow = _autoCapture != nullptr && _autoCapture->batchActive();
			const QMessageBox::StandardButton choice = QMessageBox::question(this,
				QStringLiteral("强度计算报告导出"),
				batchNow
				? QStringLiteral("自动截图批量进行中，确认取消自动截图与本次导出并关闭对话框？")
				: QStringLiteral("导出正在进行中，确认取消导出并关闭对话框？"));
			if (choice != QMessageBox::Yes)
			{
				event->ignore();
				return;
			}
			_runner->cancel();
			//LG-03：S3 批量截图段（已并入导出互斥态）——确认取消=整链终止旗标，
			//批量收尾后导出段不再续跑（下方 abortAlignWait→abortBatch 即时中止）
			if (_autoCapture != nullptr && _autoCapture->batchActive())
				_oneClickCancelled = true;
		}
		abortAlignWait();   //批次 C：等待中的试点抓取随对话框关闭立即中止（B-6①）
		//C-5 兜底复位：主对话框关闭时强制恢复产品水印一次（防异常残留长期丢水印——09 §0.2）
		mStrengthReportCollector::restoreViewportLogo();
		event->accept();
	}
}
