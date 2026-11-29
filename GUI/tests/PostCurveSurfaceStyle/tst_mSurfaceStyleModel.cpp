// PostCurve 曲面外观三件（R57）模型层无头自测（纯控制台断言，退出码=失败数）
//
// 五节覆盖（详见同目录 CMakeLists.txt 头注释）：
//   A 属性路由（kBandOpacity 默认/往返/写侧钳制/共用键/键按类型隔离）
//   B 序列化 V17 往返（版本号/曲面全字段无损/重存字节一致）
//   C V16 手构字节块兼容（bandOpacity 缺省 100 零影响）
//   D V17 手构字节块越界钳制 + 超前版本拒绝
//   E 模板路径零波及（名称随模板走、属性出厂默认）
//
// 与 tests/PostCurveDatumPlane 同款设定：直接编译 src/PostCurve 模型层源文件
// （BUILD_STATIC 剥导出宏），不链 PostCurve DLL；MxFunctions 两符号给空桩。
// 全节用裸 CurveDocument（曲面无专用创建 API，createNode 直建）。
#include "CurveCore/CurveDocument.h"
#include "CurveCore/CurveDocSerialize.h"
#include "CurveCore/CurveDefine.h"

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

	void checkEq(double got, double want, const char* what)
	{
		++g_cases;
		if (got != want)
		{
			++g_failures;
			std::printf("[FAIL] %s (got %g want %g)\n", what, got, want);
		}
	}

	void report(const char* section)
	{
		std::printf("-- %s: cases=%d failures=%d\n", section, g_cases, g_failures);
	}

	//node 中第一个 type 类型直接子节点（无则 nullptr）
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

	//构建 页→chartType=5 三维图→曲面曲线（plot3dType=2、2x2 网格 zData）最小骨架
	CurveNode* makeSurfaceDoc(CurveDocument& doc)
	{
		CurveNode* page = doc.createPage(doc.allocateNodeId(), QStringLiteral("p"));
		CurveNode* chart = doc.create3DChart(doc.allocateNodeId(), page->id, QStringLiteral("3D Plot"));
		CurveNode* curve = doc.createNode(CurveNodeType::Curve, doc.allocateNodeId(),
			chart->id, QStringLiteral("曲面 1"));
		if (curve)
		{
			curve->series.plot3dType = 2;
			curve->series.plot3dRows = 2;
			curve->series.plot3dCols = 2;
			curve->series.zData = { 0.0, 1.0, 2.0, 3.0 };
		}
		return curve;
	}

	//手构快照块（C/D 节用）：按 writeNode 落串序手写 页→chartType=5 图表→曲面
	//曲线 + 计数器尾块。withV17Fields=false 复刻 V16 形态（曲线段写到 V13 溯源
	//段为止）；bandOpacity 提供曲面不透明度（D 节喂越界脏值）。
	QByteArray handBuiltBlock(quint32 version, bool withV17Fields, int bandOpacity)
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
		//writeChart3DAxis → annotationsVisible → datum3DVisible → emphLine×2）
		out << qint32(2) << qint32(static_cast<int>(CurveNodeType::Chart))
			<< QString(QStringLiteral("3D Plot"));
		CurveChartData c;
		c.visible = true;
		c.chartType = 5;
		out << c << CurveTextData{} << CurveTextData{};
		for (int i = 0; i < 3; ++i)   //三维轴组（writeChart3DAxis V16 写端全字段序）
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
		out << qint32(1);   //图表子节点数
		//曲面曲线 id=3（基础段=operator<<(CurveSeriesData) 默认实例 + V2..V13
		//追写段；plot3dType=2/网格 2x2 供类型与数据断言）
		out << qint32(3) << qint32(static_cast<int>(CurveNodeType::Curve))
			<< QString(QStringLiteral("曲面 1"));
		CurveSeriesData s;
		s.plot3dType = 2;
		s.plot3dRows = 2;
		s.plot3dCols = 2;
		s.zData = { 0.0, 1.0, 2.0, 3.0 };
		out << s;
		out << qint32(static_cast<int>(CurveCategory::Normal));   //V2
		out << s.zData << qint32(2) << qint32(2) << qint32(2);    //V3（zData+类型+行列）
		out << qint32(70) << false << qint32(0);                  //V4（填充透明度/云图/变量）
		out << qint32(0);                                         //V5 drawStyle
		out << QString() << qint32(-1) << qint32(-1) << qint32(-1);   //V13 溯源
		if (withV17Fields)
			out << qint32(bandOpacity);                        //V17 曲面不透明度
		out << qint32(0);   //曲面子节点数
		//计数器尾块（V7 起 7 项）
		out << qint32(4) << qint32(1) << qint32(1) << qint32(1)
			<< qint32(0) << qint32(0) << qint32(0);
		return buf;
	}
}

//--- A 属性路由（kBandOpacity 默认/往返/钳制/共用键/键隔离） ---

void sectionA()
{
	CurveDocument doc;
	CurveNode* surf = makeSurfaceDoc(doc);
	check(surf != nullptr, "A surface curve created");
	if (!surf)
		return;

	//出厂默认：bandOpacity=100（完全不透明=旧渲染口径零回归）
	checkEq(doc.nodeProperty(surf->id, CurveProp::kBandOpacity).toDouble(), 100.0,
		"A default bandOpacity=100");

	//往返
	doc.setNodeProperty(surf->id, CurveProp::kBandOpacity, 37);
	checkEq(doc.nodeProperty(surf->id, CurveProp::kBandOpacity).toDouble(), 37.0,
		"A kBandOpacity roundtrip 37");
	doc.setNodeProperty(surf->id, CurveProp::kBandOpacity, 0);
	checkEq(doc.nodeProperty(surf->id, CurveProp::kBandOpacity).toDouble(), 0.0,
		"A kBandOpacity roundtrip 0");

	//越界钳制（模型永不存脏值）
	doc.setNodeProperty(surf->id, CurveProp::kBandOpacity, 250);
	checkEq(doc.nodeProperty(surf->id, CurveProp::kBandOpacity).toDouble(), 100.0,
		"A clamp bandOpacity 250->100");
	doc.setNodeProperty(surf->id, CurveProp::kBandOpacity, -5);
	checkEq(doc.nodeProperty(surf->id, CurveProp::kBandOpacity).toDouble(), 0.0,
		"A clamp bandOpacity -5->0");

	//共用键在曲面节点往返（R57 渲染消费的三件既有键）
	doc.setNodeProperty(surf->id, CurveProp::kColor, QColor(221, 147, 96));
	check(doc.nodeProperty(surf->id, CurveProp::kColor).value<QColor>() == QColor(221, 147, 96),
		"A kColor roundtrip");
	doc.setNodeProperty(surf->id, CurveProp::kContour, true);
	check(doc.nodeProperty(surf->id, CurveProp::kContour).toBool() == true, "A kContour roundtrip true");
	doc.setNodeProperty(surf->id, CurveProp::kContourVar, 2);
	checkEq(doc.nodeProperty(surf->id, CurveProp::kContourVar).toDouble(), 2.0, "A kContourVar roundtrip 2(z)");
	doc.setNodeProperty(surf->id, CurveProp::kDrawStyle, 2);
	checkEq(doc.nodeProperty(surf->id, CurveProp::kDrawStyle).toDouble(), 2.0, "A kDrawStyle roundtrip 2");

	//键按节点类型隔离：Chart 节点不认曲面键
	CurveNode* chart = childByType(&doc, doc.rootNodeId(), CurveNodeType::Page);
	chart = chart ? childByType(&doc, chart->id, CurveNodeType::Chart) : nullptr;
	check(chart != nullptr
		&& !doc.nodeProperty(chart->id, CurveProp::kBandOpacity).isValid(),
		"A key isolation: chart rejects bandOpacity");

	report("A property routing");
}

//--- B 序列化 V17 往返（版本号/曲面全字段无损/重存字节一致） ---

void sectionB()
{
	CurveDocument doc;
	CurveNode* surf = makeSurfaceDoc(doc);
	check(surf != nullptr, "B surface curve created");
	if (!surf)
		return;

	doc.setNodeProperty(surf->id, CurveProp::kColor, QColor(221, 147, 96));
	doc.setNodeProperty(surf->id, CurveProp::kBandOpacity, 37);
	doc.setNodeProperty(surf->id, CurveProp::kContour, true);
	doc.setNodeProperty(surf->id, CurveProp::kContourVar, 1);
	doc.setNodeProperty(surf->id, CurveProp::kDrawStyle, 2);
	//R62 适配（T62-1）：色板名升格为图表级持久属性后，restoreCurveDocument
	//对空字段三维图按首条可见曲线类型**载入归一**（不再恒等）——本节字节级
	//一致断言须在源文档显式定值色板字段，规避归一改写（归一行为断言归
	//tests/PostCurveColormap E 节）
	{
		CurveNode* pageB = firstChild(&doc, doc.rootNodeId());
		CurveNode* chartB = pageB ? childByType(&doc, pageB->id, CurveNodeType::Chart) : nullptr;
		if (chartB)
			doc.setNodeProperty(chartB->id, CurveProp::kColormapName,
				QStringLiteral("Cool"));
	}

	const QByteArray blob = saveCurveDocument(&doc);
	check(!blob.isEmpty(), "B save non-empty");
	//版本门控存在性：快照版本 >=17（本单 bandOpacity 起门控；并行任务可继续
	//尾部递增版本号——断言用下界而非定值，抗版本演进）
	check(blob.size() >= 8
		&& qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(blob.constData()) + 4) >= 17,
		"B snapshot version >= 17 (bandOpacity gated)");

	CurveDocument doc2;
	check(restoreCurveDocument(&doc2, blob) == true, "B restore ok");
	CurveNode* page2 = firstChild(&doc2, doc2.rootNodeId());
	CurveNode* chart2 = page2 ? childByType(&doc2, page2->id, CurveNodeType::Chart) : nullptr;
	CurveNode* surf2 = chart2 ? childByType(&doc2, chart2->id, CurveNodeType::Curve) : nullptr;
	check(surf2 != nullptr, "B surface curve restored");
	if (surf2)
	{
		check(doc2.nodeName(surf2->id) == QStringLiteral("曲面 1"), "B name roundtrip");
		check(surf2->series.plot3dType == 2, "B plot3dType==2 roundtrip");
		checkEq(doc2.nodeProperty(surf2->id, CurveProp::kColor).value<QColor>().red(), 221,
			"B color red roundtrip");
		checkEq(doc2.nodeProperty(surf2->id, CurveProp::kBandOpacity).toDouble(), 37.0,
			"B bandOpacity roundtrip 37");
		check(doc2.nodeProperty(surf2->id, CurveProp::kContour).toBool() == true,
			"B contour roundtrip true");
		checkEq(doc2.nodeProperty(surf2->id, CurveProp::kContourVar).toDouble(), 1.0,
			"B contourVar roundtrip 1(y)");
		checkEq(doc2.nodeProperty(surf2->id, CurveProp::kDrawStyle).toDouble(), 2.0,
			"B drawStyle roundtrip 2");
	}
	//重存字节级一致（无损往返的强断言）
	const QByteArray blob2 = saveCurveDocument(&doc2);
	check(blob2 == blob, "B re-save byte-identical (lossless roundtrip)");

	report("B serialize V17 roundtrip");
}

//--- C V16 手构字节块兼容（bandOpacity 缺省 100 零影响） ---

void sectionC()
{
	CurveDocument doc;
	const QByteArray v16 = handBuiltBlock(16, false, 0);
	check(restoreCurveDocument(&doc, v16) == true, "C V16 block restores ok");
	CurveNode* page = firstChild(&doc, doc.rootNodeId());
	CurveNode* chart = page ? childByType(&doc, page->id, CurveNodeType::Chart) : nullptr;
	CurveNode* surf = chart ? childByType(&doc, chart->id, CurveNodeType::Curve) : nullptr;
	check(surf != nullptr, "C surface curve node present");
	if (surf)
	{
		//V17 缺省兜底：不透明度 100=完全不透明（旧渲染口径零回归）；
		//其余曲面字段按各版本语义正常读入
		checkEq(doc.nodeProperty(surf->id, CurveProp::kBandOpacity).toDouble(), 100.0,
			"C V16 block: bandOpacity defaults 100");
		check(surf->series.plot3dType == 2, "C V16 block: plot3dType read");
		checkEq(doc.nodeProperty(surf->id, CurveProp::kContour).toDouble(), 0.0,
			"C V16 block: contour defaults false");
	}

	report("C V16 hand-built block compat");
}

//--- D V17 手构字节块越界钳制 + 超前版本拒绝 ---

void sectionD()
{
	{
		CurveDocument doc;
		const QByteArray dirty = handBuiltBlock(17, true, 250);
		check(restoreCurveDocument(&doc, dirty) == true, "D V17 dirty block restores ok");
		CurveNode* page = firstChild(&doc, doc.rootNodeId());
		CurveNode* chart = page ? childByType(&doc, page->id, CurveNodeType::Chart) : nullptr;
		CurveNode* surf = chart ? childByType(&doc, chart->id, CurveNodeType::Curve) : nullptr;
		check(surf != nullptr, "D surface curve node present");
		if (surf)
			checkEq(doc.nodeProperty(surf->id, CurveProp::kBandOpacity).toDouble(), 100.0,
				"D clamp bandOpacity 250->100");
	}
	{
		CurveDocument doc;
		const QByteArray dirty = handBuiltBlock(17, true, -3);
		check(restoreCurveDocument(&doc, dirty) == true, "D V17 negative block restores ok");
		CurveNode* page = firstChild(&doc, doc.rootNodeId());
		CurveNode* chart = page ? childByType(&doc, page->id, CurveNodeType::Chart) : nullptr;
		CurveNode* surf = chart ? childByType(&doc, chart->id, CurveNodeType::Curve) : nullptr;
		if (surf)
			checkEq(doc.nodeProperty(surf->id, CurveProp::kBandOpacity).toDouble(), 0.0,
				"D clamp bandOpacity -3->0");
	}
	{
		//超前版本整体拒绝（版本红线：未知版本不读内容不动文档）
		CurveDocument doc;
		const QByteArray future = handBuiltBlock(99, true, 50);
		check(restoreCurveDocument(&doc, future) == false, "D version 99 rejected");
		check(doc.childNodeIds(doc.rootNodeId()).isEmpty(), "D document untouched on reject");
	}

	report("D V17 clamps and version gate");
}

//--- E 模板路径零波及（名称随模板走、属性出厂默认） ---

void sectionE()
{
	CurveDocument doc;
	CurveNode* surf = makeSurfaceDoc(doc);
	check(surf != nullptr, "E surface curve created");
	if (!surf)
		return;
	CurveNode* page = firstChild(&doc, doc.rootNodeId());
	doc.setNodeProperty(surf->id, CurveProp::kBandOpacity, 37);
	doc.setNodeProperty(surf->id, CurveProp::kColor, QColor(255, 0, 0));
	doc.setNodeProperty(surf->id, CurveProp::kContour, true);

	const QByteArray tpl = saveTemplateSubtree(&doc, { page->id });
	check(!tpl.isEmpty(), "E template save ok");
	check(restoreTemplateSubtree(&doc, tpl, QStringList(), nullptr) == true, "E template restore ok");

	//新页（id 重编）→ 图表 → 曲面曲线：名称随模板走、属性恢复出厂默认
	//（模板 V2 字段序冻结不含 R57 字段）
	CurveNode* page2 = nullptr;
	const QList<int> topIds = doc.childNodeIds(doc.rootNodeId());
	for (int pid : topIds)
	{
		if (doc.node(pid) != page)
			page2 = doc.node(pid);
	}
	check(page2 != nullptr, "E new page appended");
	CurveNode* chart2 = page2 ? childByType(&doc, page2->id, CurveNodeType::Chart) : nullptr;
	CurveNode* surf2 = chart2 ? childByType(&doc, chart2->id, CurveNodeType::Curve) : nullptr;
	check(surf2 != nullptr, "E surface curve in template restore");
	if (surf2)
	{
		check(doc.nodeName(surf2->id) == QStringLiteral("曲面 1"),
			"E surface name carried by template");
		checkEq(doc.nodeProperty(surf2->id, CurveProp::kBandOpacity).toDouble(), 100.0,
			"E bandOpacity reset to default 100 (field not in template)");
		//颜色=基础 series 字段：模板 Curve 分支按既有流算子整段落串（字段清单
		//单一来源），随模板走；追写段字段（contour/bandOpacity）不在模板
		check(doc.nodeProperty(surf2->id, CurveProp::kColor).value<QColor>()
				== QColor(255, 0, 0),
			"E color carried by template (base series field)");
		check(doc.nodeProperty(surf2->id, CurveProp::kContour).toBool() == false,
			"E contour reset to default false (field not in template)");
	}

	report("E template path untouched");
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
