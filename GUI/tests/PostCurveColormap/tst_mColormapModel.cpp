// PostCurve 三维图色板属性化（R62/T62-1 建，T62-2 二次拍板口径修正）模型层
// 无头自测（纯控制台断言，退出码=失败数）
//
// 五节覆盖（详见同目录 CMakeLists.txt 头注释）：
//   A 初始色板常量单一来源（20261120 二次拍板统一 Jet，与类型无关
//     +11 项预设名表）
//   B 入档初始化冻结（真控制器命令栈：独立命令/宏内两形态+删除/隐藏/再入档
//     冻结+柱状/未知类型初值恒 Jet+2D 图表不初始化）
//   C 用户改选与撤销往返（单命令/撤销/重做/同值短路）
//   D 序列化 V18 往返（版本门控存在性/无损/重存字节一致）
//   E 旧档归一（V17 手构块无字段段→统一 Jet 归一[不再按类型]；V18 字段保留）
//
// 与 tests/PostCurveSurfaceStyle 同款设定：直接编译 src/PostCurve 模型层源
// 文件（BUILD_STATIC 剥导出宏），不链 PostCurve DLL；MxFunctions 两符号给空桩。
#include "CurveCore/CurveDocument.h"
#include "CurveCore/CurveDocSerialize.h"
#include "CurveCore/CurveDefine.h"
#include "CurveCore/mCurveDocController.h"

//MxFunctions 空实现桩：BUILD_STATIC 下 MXFUNCTIONS_EXPORT 为空（见
//mxfunctions_global.h），成员函数可在本测试内定义；mCurveDocController.cpp 的
//reportInfo/reportWarning/reportError 引用 getInstance 与 outputMessageSig
//(int 重载)，测试路径不触 report*，getInstance 返回空指针安全
#include "mGlobalSignals.h"
namespace MxFunctions
{
	mGlobalSignals* mGlobalSignals::getInstance() { return nullptr; }
	void mGlobalSignals::outputMessageSig(const QString&, bool, bool) {}
	void mGlobalSignals::outputMessageSig(int, const QString&, bool, bool) {}
}

//QT
#include <QCoreApplication>
#include <QByteArray>
#include <QDataStream>
#include <QColor>
#include <QtEndian>
#include <QUndoStack>

//STL
#include <cstdio>

using namespace PostCurve;

namespace
{
	int g_cases = 0;
	int g_failures = 0;

	void check(bool ok, const char* what)
	{
		++g_cases;
		if (!ok)
		{
			++g_failures;
			std::printf("[FAIL] %s\n", what);
		}
	}

	void checkEqStr(const QString& got, const QString& want, const char* what)
	{
		++g_cases;
		if (got != want)
		{
			++g_failures;
			std::printf("[FAIL] %s (got \"%s\" want \"%s\")\n", what,
				got.toUtf8().constData(), want.toUtf8().constData());
		}
	}

	void report(const char* section)
	{
		std::printf("-- %s: cases=%d failures=%d\n", section, g_cases, g_failures);
	}

	//node 下第一个 type 类型直接子节点（无则 nullptr）
	CurveNode* childByType(CurveDocument* doc, int nodeId, CurveNodeType type)
	{
		for (int cid : doc->childNodeIds(nodeId))
		{
			if (doc->nodeType(cid) == type)
				return doc->node(cid);
		}
		return nullptr;
	}

	CurveNode* firstChild(CurveDocument* doc, int nodeId)
	{
		const QList<int> ids = doc->childNodeIds(nodeId);
		return ids.isEmpty() ? nullptr : doc->node(ids.first());
	}

	//图表节点 kColormapName 字段直读（nodeProperty 经 Chart 分支路由）
	QString chartColormap(CurveDocument* doc, int chartId)
	{
		return doc->nodeProperty(chartId, CurveProp::kColormapName).toString();
	}

	//真控制器命令栈：页→三维图→曲线 宏内创建（对齐 mCreate3DPlotDlg「新建
	//三维图」宏 addPage→add3DChart→add3DCurve），返回曲线 id
	int makeMacro3DCurve(mCurveDocController* ctrl, int plot3dTypeAfterData,
		const char* whatChartCreated)
	{
		QUndoStack* stack = ctrl->undoStack();
		stack->beginMacro(QStringLiteral("新建三维图"));
		const int pageId = ctrl->addPage();
		const int chartId = ctrl->add3DChart(pageId);
		int curveId = -1;
		if (chartId > 0)
			curveId = ctrl->add3DCurve(chartId, QStringLiteral("三维曲线"));
		stack->endMacro();
		check(chartId > 0 && curveId > 0, whatChartCreated);
		if (chartId <= 0 || curveId <= 0)
			return -1;
		//数据直写（宏外，与 pch 导入/set3DSeriesData 既有口径一致；plot3dType
		//只经此落模）——接缝在 set3DSeriesData 内部
		ctrl->set3DSeriesData(curveId,
			{ 0.0, 1.0, 2.0, 3.0 }, { 0.0, 1.0, 2.0, 3.0 },
			{ 0.0, 1.0, 4.0, 9.0 }, plot3dTypeAfterData,
			plot3dTypeAfterData == 2 ? 2 : 0, plot3dTypeAfterData == 2 ? 2 : 0);
		return curveId;
	}

	//手构快照块（E 节用）：页→chartType=5 图表→N 条曲线 + 计数器尾块。
	//withColormapField=false 复刻 V17 形态（Chart 段写到 emphLine 为止）；
	//chartColormapValue 提供图表色板名（V18 段）；曲线按 (plot3dType, visible)
	//逐条落串。字段序=writeNode 两分支现状。
	QByteArray handBuiltBlock(quint32 version, bool withColormapField,
		const QString& chartColormapValue,
		const QVector<QPair<int, bool>>& curves)
	{
		QByteArray buf;
		QDataStream out(&buf, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_5_13);
		out << quint32(0x43445331) << version;   //'CDS1' magic + 快照版本
		out << qint32(1);   //顶层页数
		//页 id=1
		out << qint32(1) << qint32(static_cast<int>(CurveNodeType::Page))
			<< QString(QStringLiteral("p"));
		out << CurvePageData{};
		out << qint32(1);   //页子节点数
		//三维图 id=2（字段序=writeNode Chart 分支：chart/header/footer →
		//writeChart3DAxis → annotationsVisible → datum3DVisible → emphLine×2
		//→ V18 colormapName）
		out << qint32(2) << qint32(static_cast<int>(CurveNodeType::Chart))
			<< QString(QStringLiteral("3D Plot"));
		CurveChartData c;
		c.visible = true;
		c.chartType = 5;
		c.colormapName = chartColormapValue;
		out << c << CurveTextData{} << CurveTextData{};
		for (int i = 0; i < 3; ++i)   //三维轴组（当前写端全字段序）
		{
			out << QString(QStringLiteral("X")) << 0.0 << 10.0
				<< qint32(6) << true << true          //基础六项
				<< qint32(0)                          //V9 scaleType
				<< qint32(0) << 2.0 << qint32(0) << qint32(3)   //V15 刻度四值
				<< QColor(74, 130, 217) << qint32(2) << qint32(12);   //V16 三值
		}
		out << qint32(0) << QColor(240, 240, 240) << QColor(191, 191, 191);   //V10 三元组
		out << quint8(0) << 1.0 << 1.0 << 1.0;   //V16 图表级四值
		out << quint8(1);   //V6：annotationsVisible
		out << quint8(1);   //V7：datum3DVisible
		out << qint32(-1) << qint32(-1);   //V11 emphLine×2
		if (withColormapField)
			out << chartColormapValue;   //V18：色板名（写侧恒写）
		out << qint32(curves.size());   //图表子节点数（仅 Curve，无 Legend 简化）
		int id = 3;
		for (const auto& ct : curves)
		{
			out << qint32(id) << qint32(static_cast<int>(CurveNodeType::Curve))
				<< QString(QStringLiteral("曲线 %1").arg(id));
			CurveSeriesData s;
			s.visible = ct.second;
			s.plot3dType = ct.first;
			out << s;
			out << qint32(static_cast<int>(CurveCategory::Normal));   //V2
			out << QVector<double>{ 0.0, 1.0 } << qint32(ct.first)
				<< qint32(0) << qint32(0);                            //V3
			out << qint32(70) << false << qint32(0);                  //V4
			out << qint32(0);                                         //V5
			out << QString() << qint32(-1) << qint32(-1) << qint32(-1);   //V13
			if (version >= 17)
				out << qint32(100);                                   //V17 bandOpacity
			out << qint32(0);   //曲面子节点数
			++id;
		}
		//计数器尾块（V7 起 7 项）
		out << qint32(id) << qint32(1) << qint32(1) << qint32(curves.size())
			<< qint32(0) << qint32(0) << qint32(0);
		return buf;
	}
}

//--- A 初始色板常量单一来源（二次拍板统一 Jet+11 项预设名表） ---

void sectionA()
{
	//初始色板常量（20261120 二次拍板 T62-2：初始/兜底/归一/回显四处消费点
	//统一 Jet，与首曲线 plot3dType 无关——旧按类型映射 0/1→Jet、2→Cool、
	//3→Rainbow、未知→Jet 已退役删除，"对任意类型含未知/负值恒 Jet"的口径
	//由 B 节行为断言承接：曲面/瀑布/三维线/柱状/未知类型入档初值全 Jet）
	checkEqStr(default3DColormapName(), QStringLiteral("Jet"),
		"A default colormap == Jet (unified initial, type-independent)");

	//11 项预设名表=引擎 Colormap::samplePreset 名单与顺序（单一路径：下拉/测试同源）
	const QStringList presets = colormapPresetNames();
	check(presets.size() == 11, "A presets count == 11");
	checkEqStr(presets.value(0), QStringLiteral("Jet"), "A presets[0] Jet");
	checkEqStr(presets.value(1), QStringLiteral("Rainbow"), "A presets[1] Rainbow");
	checkEqStr(presets.value(2), QStringLiteral("Temperature"), "A presets[2] Temperature");
	checkEqStr(presets.value(3), QStringLiteral("Magenta"), "A presets[3] Magenta");
	checkEqStr(presets.value(4), QStringLiteral("Huescale"), "A presets[4] Huescale");
	checkEqStr(presets.value(5), QStringLiteral("Grayscale"), "A presets[5] Grayscale");
	checkEqStr(presets.value(6), QStringLiteral("Hot"), "A presets[6] Hot");
	checkEqStr(presets.value(7), QStringLiteral("Cool"), "A presets[7] Cool");
	checkEqStr(presets.value(8), QStringLiteral("Viridis"), "A presets[8] Viridis");
	checkEqStr(presets.value(9), QStringLiteral("Plasma"), "A presets[9] Plasma");
	checkEqStr(presets.value(10), QStringLiteral("Spectral"), "A presets[10] Spectral");

	report("A default colormap and presets");
}

//--- B 入档初始化冻结（真控制器命令栈） ---

void sectionB()
{
	mCurveDocController* ctrl = mCurveDocController::getInstance();
	CurveDocument* doc = ctrl->document();
	QUndoStack* stack = ctrl->undoStack();
	ctrl->clearDocument();
	check(doc->childNodeIds(doc->rootNodeId()).isEmpty(), "B doc cleared");

	//①首曲线入档（曲面，宏外数据直写=mCreate3DPlotDlg 口径）→初值 Jet
	//（20261120 二次拍板 T62-2：统一 Jet 与类型无关——旧口径曲面=Cool 退役；
	//即用户反馈"先导入曲面初始即 Cool"场景的模型层回归）
	const int curveId = makeMacro3DCurve(ctrl, 2, "B macro create 3D chart+curve");
	if (curveId <= 0)
		return;
	const int chartId = doc->parentNodeId(curveId);
	checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
		"B first archival seeds Jet (surface, unified initial)");

	//②独立接缝命令撤销=字段回到空（seed 是宏后独立命令）；重做复位
	stack->undo();
	checkEqStr(chartColormap(doc, chartId), QString(),
		"B undo seed -> field empty");
	check(doc->node(curveId) != nullptr, "B undo seed keeps curve node");
	stack->redo();
	checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
		"B redo seed -> Jet restored");

	//③宏内入档形态（瀑布页 Apply「无则新建」口径）：一次 Ctrl+Z 节点+字段
	//整体还原（seed 并入调用方宏）；重做整体复位
	{
		QUndoStack* st = ctrl->undoStack();
		st->beginMacro(QStringLiteral("新建瀑布曲线"));
		const int wfCurve = ctrl->add3DCurve(chartId, QStringLiteral("瀑布 1"));
		if (wfCurve > 0)
			ctrl->set3DSeriesData(wfCurve, { 0.0, 1.0 }, { 0.0, 1.0 },
				{ 0.0, 1.0 }, 0, 0, 0);
		st->endMacro();
		//字段已初始化：瀑布入档不改写（冻结初证，初值保持统一 Jet）
		checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
		"B second archival (waterfall) keeps Jet (frozen)");
		st->undo();
		check(doc->node(curveId) != nullptr && doc->node(wfCurve) == nullptr,
			"B macro undo removes only waterfall curve");
		checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
			"B macro undo keeps field Jet (seed was earlier command)");
		st->redo();
	}

	//④冻结：删除曲线/隐藏曲线后字段不变
	{
		const int victim = ctrl->add3DCurve(chartId, QStringLiteral("临时"));
		check(victim > 0, "B temp curve added");
		if (victim > 0)
		{
			ctrl->removeNode(victim);
			checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
				"B remove curve keeps field Jet");
			ctrl->undo();   //撤销删除恢复节点，字段仍不变
			check(doc->node(victim) != nullptr, "B undo remove restores curve");
			checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
				"B undo remove keeps field Jet");
			ctrl->removeNode(victim);
		}
		ctrl->setNodeProperty(curveId, CurveProp::kVisible, false);
		checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
			"B hide first curve keeps field Jet");
		ctrl->setNodeProperty(curveId, CurveProp::kVisible, true);
	}

	//⑤宏内并入组合(评审退回补断言,覆盖"空字段+宏内数据直写→初值并入宏"
	//机制——③因字段已初始化走短路,该组合原本无断言证实):清空字段→
	//beginMacro→add3DCurve+set3DSeriesData→endMacro→一次 undo=宏整体还原
	//(节点删+字段回空),redo=节点恢复+初值复位
	{
		//清空字段(独立命令,置回未初始化态;非同值,控制器正常建命令)
		ctrl->setNodeProperty(chartId, CurveProp::kColormapName, QString());
		checkEqStr(chartColormap(doc, chartId), QString(),
			"B cleared field for macro-seam combo");
		QUndoStack* st = ctrl->undoStack();
		st->beginMacro(QStringLiteral("新建瀑布曲线"));
		const int wf = ctrl->add3DCurve(chartId, QStringLiteral("瀑布 2"));
		check(wf > 0, "B macro-seam combo curve added");
		if (wf > 0)
			ctrl->set3DSeriesData(wf, { 0.0, 1.0 }, { 0.0, 1.0 }, { 0.0, 1.0 },
				0 /*plot3dType=0 瀑布*/, 0, 0);
		st->endMacro();
		checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
			"B macro-seam combo seeds Jet inside macro (waterfall derive)");
		st->undo();   //一次撤销=宏整体还原(初值并入宏的实证)
		check(doc->node(wf) == nullptr, "B macro-seam undo removes curve");
		checkEqStr(chartColormap(doc, chartId), QString(),
			"B macro-seam undo restores field empty (seed undone with macro)");
		st->redo();
		check(doc->node(wf) != nullptr, "B macro-seam redo restores curve");
		checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
			"B macro-seam redo restores seed Jet");
		//收尾:删曲线恢复图表形态(字段留 Jet 供后续节基线;C/D/E 各节自建
		//文档,不受本节污染)
		ctrl->removeNode(wf);
	}

	//⑥2D 图表不涉色板初始化（chartType 守卫）
	{
		const int page2 = ctrl->addPage();
		const int chart2 = ctrl->addChart(page2);
		const int c2 = ctrl->addCurve(chart2, QStringLiteral("二维曲线"));
		check(chart2 > 0 && c2 > 0, "B 2D chart+curve created");
		if (c2 > 0)
		{
			//set3DSeriesData 走 2D 曲线：chartType!=5 守卫静默（不初始化）
			ctrl->set3DSeriesData(c2, { 0.0, 1.0 }, { 1.0, 2.0 }, { 0.0, 0.0 },
				1, 0, 0);
			checkEqStr(chartColormap(doc, chart2), QString(),
				"B 2D chart not seeded (guard chartType==5)");
		}
	}

	//⑦柱状/未知类型首曲线入档 → 初值恒 Jet（20261120 二次拍板 T62-2：与
	//类型无关——旧口径柱状=Rainbow 退役，未知类型旧口径回落 Jet 新口径同为
	//常量；接缝对 plot3dType 无验证，7=超界值一并覆盖"任意类型"口径）
	{
		const int barCurve = makeMacro3DCurve(ctrl, 3, "B bar chart+curve created");
		if (barCurve > 0)
		{
			const int barChart = doc->parentNodeId(barCurve);
			checkEqStr(chartColormap(doc, barChart), QStringLiteral("Jet"),
				"B bar first archival seeds Jet (was Rainbow, retired)");
		}
		const int unkCurve = makeMacro3DCurve(ctrl, 7, "B unknown-type chart+curve created");
		if (unkCurve > 0)
		{
			const int unkChart = doc->parentNodeId(unkCurve);
			checkEqStr(chartColormap(doc, unkChart), QStringLiteral("Jet"),
				"B unknown plot3dType seeds Jet (type-independent)");
		}
	}

	report("B archival init and freeze");
}

//--- C 用户改选与撤销往返（单命令/撤销/重做/同值短路） ---

void sectionC()
{
	mCurveDocController* ctrl = mCurveDocController::getInstance();
	CurveDocument* doc = ctrl->document();
	QUndoStack* stack = ctrl->undoStack();
	ctrl->clearDocument();

	const int curveId = makeMacro3DCurve(ctrl, 1, "C create 3D line chart+curve");
	if (curveId <= 0)
		return;
	const int chartId = doc->parentNodeId(curveId);
	checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
		"C line first archival seeds Jet");

	//用户改选：单命令提交（栈 index 增 1），可撤销可重做
	const int index0 = stack->index();
	ctrl->setNodeProperty(chartId, CurveProp::kColormapName, QStringLiteral("Viridis"));
	checkEqStr(chartColormap(doc, chartId), QStringLiteral("Viridis"),
		"C user change -> Viridis");
	check(stack->index() == index0 + 1, "C user change = one command");
	stack->undo();
	checkEqStr(chartColormap(doc, chartId), QStringLiteral("Jet"),
		"C undo -> back to Jet");
	stack->redo();
	checkEqStr(chartColormap(doc, chartId), QStringLiteral("Viridis"),
		"C redo -> Viridis restored");

	//同值短路：重复提交零新命令
	const int index1 = stack->index();
	ctrl->setNodeProperty(chartId, CurveProp::kColormapName, QStringLiteral("Viridis"));
	check(stack->index() == index1, "C same-value commit short-circuited");

	//键按节点类型放行口径=kDatum3DVisible（Chart 节点放行；Curve 不认）
	check(!doc->nodeProperty(curveId, CurveProp::kColormapName).isValid(),
		"C curve node rejects kColormapName");

	report("C user change and undo roundtrip");
}

//--- D 序列化 V18 往返（版本门控存在性/无损/重存字节一致） ---

void sectionD()
{
	CurveDocument doc;
	CurveNode* page = doc.createPage(doc.allocateNodeId(), QStringLiteral("p"));
	CurveNode* chart = doc.create3DChart(doc.allocateNodeId(), page->id,
		QStringLiteral("3D Plot"));
	CurveNode* curve = doc.createNode(CurveNodeType::Curve, doc.allocateNodeId(),
		chart->id, QStringLiteral("曲面 1"));
	check(page && chart && curve, "D bare doc skeleton created");
	if (!curve)
		return;
	curve->series.plot3dType = 2;
	curve->series.plot3dRows = 2;
	curve->series.plot3dCols = 2;
	curve->series.zData = { 0.0, 1.0, 2.0, 3.0 };
	doc.setNodeProperty(chart->id, CurveProp::kColormapName, QStringLiteral("Spectral"));

	const QByteArray blob = saveCurveDocument(&doc);
	check(!blob.isEmpty(), "D save non-empty");
	//版本门控存在性：快照版本 >=18（本单 colormapName 起门控；并行任务可继续
	//尾部递增版本号——断言用下界而非定值，抗版本演进）
	check(blob.size() >= 8
		&& qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(blob.constData()) + 4) >= 18,
		"D snapshot version >= 18 (colormapName gated)");

	CurveDocument doc2;
	check(restoreCurveDocument(&doc2, blob) == true, "D restore ok");
	CurveNode* page2 = firstChild(&doc2, doc2.rootNodeId());
	CurveNode* chart2 = page2 ? childByType(&doc2, page2->id, CurveNodeType::Chart) : nullptr;
	check(chart2 != nullptr, "D chart restored");
	if (chart2)
		checkEqStr(chartColormap(&doc2, chart2->id), QStringLiteral("Spectral"),
			"D colormapName roundtrip Spectral");
	//重存字节级一致（无损往返的强断言）
	const QByteArray blob2 = saveCurveDocument(&doc2);
	check(blob2 == blob, "D re-save byte-identical (lossless roundtrip)");

	//未初始化字段（空串）恒写往返：空串占位保持格式一致、读回仍空
	{
		CurveDocument doc3;
		CurveNode* page3 = doc3.createPage(doc3.allocateNodeId(), QStringLiteral("p"));
		CurveNode* chart3 = doc3.create3DChart(doc3.allocateNodeId(), page3->id,
			QStringLiteral("3D Plot"));
		doc3.createNode(CurveNodeType::Curve, doc3.allocateNodeId(), chart3->id,
			QStringLiteral("曲线 1"));
		const QByteArray b3 = saveCurveDocument(&doc3);
		CurveDocument doc4;
		check(restoreCurveDocument(&doc4, b3) == true, "D empty-field save ok");
		CurveNode* page4 = firstChild(&doc4, doc4.rootNodeId());
		CurveNode* chart4 = page4 ? childByType(&doc4, page4->id, CurveNodeType::Chart) : nullptr;
		//restore 侧归一：单条可见曲线（默认 plot3dType=1）→Jet
		//（归一属于 E 节断言域，此处只验"空串可往返不损坏流"）
		check(chart4 != nullptr && doc4.node(chart4->id) != nullptr,
			"D empty-field block restores structurally");
	}

	report("D serialize V18 roundtrip");
}

//--- E 旧档归一（V17 手构块无字段段→统一 Jet 归一[二次拍板，不再按类型]；
//    V18 字段保留） ---

void sectionE()
{
	//①V17 手构块（无 colormap 段）：首条可见曲线=曲面 → 归一 Jet（20261120
	//二次拍板 T62-2 统一 Jet——旧口径曲面=Cool 退役；即用户反馈"先导入曲面
	//初始即 Cool"场景的旧档归一口径回归）
	{
		CurveDocument doc;
		const QByteArray v17 = handBuiltBlock(17, false, QString(),
			{ { 2, true } });
		check(restoreCurveDocument(&doc, v17) == true, "E V17 block restores ok");
		CurveNode* page = firstChild(&doc, doc.rootNodeId());
		CurveNode* chart = page ? childByType(&doc, page->id, CurveNodeType::Chart) : nullptr;
		check(chart != nullptr, "E V17 chart present");
		if (chart)
			checkEqStr(chartColormap(&doc, chart->id), QStringLiteral("Jet"),
				"E V17 block normalizes Jet (first visible surface, was Cool)");
	}
	//①b V17 手构块首条可见柱状 → 归一 Jet（旧口径柱状=Rainbow 退役——任意
	//可见首曲线一致定值，实证"不再按类型"）
	{
		CurveDocument doc;
		const QByteArray v17 = handBuiltBlock(17, false, QString(),
			{ { 3, true } });
		check(restoreCurveDocument(&doc, v17) == true,
			"E V17 bar block restores ok");
		CurveNode* page = firstChild(&doc, doc.rootNodeId());
		CurveNode* chart = page ? childByType(&doc, page->id, CurveNodeType::Chart) : nullptr;
		check(chart != nullptr, "E V17 bar chart present");
		if (chart)
			checkEqStr(chartColormap(&doc, chart->id), QStringLiteral("Jet"),
				"E V17 block normalizes Jet (bar, was Rainbow by type)");
	}
	//②首条隐藏、次条可见瀑布 → 归一 Jet（可见曲线扫描仍是归一门控：有可见
	//曲线才定值、全隐藏保持空；定值本身与类型无关）
	{
		CurveDocument doc;
		const QByteArray v17 = handBuiltBlock(17, false, QString(),
			{ { 2, false }, { 0, true } });
		check(restoreCurveDocument(&doc, v17) == true,
			"E V17 hidden-first block restores ok");
		CurveNode* page = firstChild(&doc, doc.rootNodeId());
		CurveNode* chart = page ? childByType(&doc, page->id, CurveNodeType::Chart) : nullptr;
		if (chart)
			checkEqStr(chartColormap(&doc, chart->id), QStringLiteral("Jet"),
				"E V17 normalizes Jet (gated on first VISIBLE curve)");
	}
	//③全隐藏 → 不伪造：保持空串（交由 rebuild 兜底/后续入档初始化）
	{
		CurveDocument doc;
		const QByteArray v17 = handBuiltBlock(17, false, QString(),
			{ { 2, false } });
		check(restoreCurveDocument(&doc, v17) == true,
			"E V17 all-hidden block restores ok");
		CurveNode* page = firstChild(&doc, doc.rootNodeId());
		CurveNode* chart = page ? childByType(&doc, page->id, CurveNodeType::Chart) : nullptr;
		if (chart)
			checkEqStr(chartColormap(&doc, chart->id), QString(),
				"E V17 all-hidden keeps empty (no fabricated first curve)");
	}
	//④V18 手构块带字段 → 原样保留（归一只作用于空字段）
	{
		CurveDocument doc;
		const QByteArray v18 = handBuiltBlock(18, true, QStringLiteral("Plasma"),
			{ { 2, true } });
		check(restoreCurveDocument(&doc, v18) == true, "E V18 block restores ok");
		CurveNode* page = firstChild(&doc, doc.rootNodeId());
		CurveNode* chart = page ? childByType(&doc, page->id, CurveNodeType::Chart) : nullptr;
		if (chart)
			checkEqStr(chartColormap(&doc, chart->id), QStringLiteral("Plasma"),
				"E V18 field preserved verbatim (no re-derive)");
	}

	report("E legacy normalization");
}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);   //QAbstractItemModel/QUndoStack 运行环境

	sectionA();
	sectionB();
	sectionC();
	sectionD();
	sectionE();

	std::printf("==== total: cases=%d failures=%d ====\n", g_cases, g_failures);
	return g_failures == 0 ? 0 : g_failures;
}
