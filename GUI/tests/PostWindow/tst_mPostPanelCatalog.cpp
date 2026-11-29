//-----------------------------------------------------------------------------
// tst_mPostPanelCatalog —— 后处理面板目录表单测
//
// 锁目录表口径（视口上下文恢复计划 D7，现状盘点=PostWindow.md §9）：
// 37 行总数；键唯一且非空；中文名非空；三类数量（可恢复21/工具3/退役13）；
// 三类互斥且并集=全集；restorableKeys/allKeys/isKnownKey/isRestorable/displayName
// 与 entries 一致；代表键在位（cloud/sectioncut/customscreenshot/animation…）。
// 纯数据、无 GUI 依赖（QCoreApplication 即可），经 add_postwindow_test 注册 ctest。
//-----------------------------------------------------------------------------
#include <QtTest/QtTest>
#include "mPostPanelCatalog.h"

using namespace PostWindow::mPostPanelCatalog;

class TestPostPanelCatalog : public QObject
{
	Q_OBJECT

private slots:
	//总数 37 = 调度中心面板成员数（新增/退役面板必须同步目录表与本用例）
	void totalCountIs37()
	{
		QCOMPARE(entries().size(), 37);
		QCOMPARE(allKeys().size(), 37);
	}

	//键唯一且非空、中文名非空（目录表漏行/重键会直接破坏恢复与 E2E 的键语义）
	void keysUniqueAndNamesNonEmpty()
	{
		const QStringList keys = allKeys();
		QSet<QString> unique;
		for (const Entry& e : entries())
		{
			const QString key = QString::fromLatin1(e.key);
			QVERIFY(!key.isEmpty());
			unique.insert(key);
			QVERIFY(!QString::fromUtf8(e.name).isEmpty());
		}
		QCOMPARE(unique.size(), 37);
	}

	//三类数量与成员数（D7：可恢复21 / 工具3 / 已退役13）
	void classCountsMatchDecision()
	{
		int restorable = 0, tool = 0, retired = 0;
		for (const Entry& e : entries())
		{
			switch (e.cls)
			{
			case PanelClass::Restorable: ++restorable; break;
			case PanelClass::Tool: ++tool; break;
			case PanelClass::Retired: ++retired; break;
			}
		}
		QCOMPARE(restorable, 21);
		QCOMPARE(tool, 3);
		QCOMPARE(retired, 13);
		QCOMPARE(restorableKeys().size(), 21);
	}

	//三类互斥且并集=全集（restorableKeys 与 isRestorable 一致）
	void classesPartition()
	{
		const QStringList restorable = restorableKeys();
		for (const Entry& e : entries())
		{
			const QString key = QString::fromLatin1(e.key);
			QCOMPARE(restorable.contains(key), e.cls == PanelClass::Restorable);
			QCOMPARE(isRestorable(key), e.cls == PanelClass::Restorable);
		}
	}

	//代表键在位：每个现役面板一个锚点（漏行即失败）
	void representativeKeysPresent()
	{
		//可恢复 21 的锚点（首/尾/中部抽查+全量键集比对）
		const QStringList restorableExpected = {
			"cloud", "vectorplot", "deformation", "isosurface", "parray", "explode",
			"sectioncut", "sectionforce", "measure", "tag", "query", "advancedquery",
			"curveextract", "export", "stepsequence", "envelope", "linear", "scalar",
			"streamline", "set", "coordinate" };
		for (const QString& k : restorableExpected)
			QVERIFY2(isRestorable(k), qPrintable("expect restorable: " + k));
		//工具类 3（D10 不恢复）
		QVERIFY(isKnownKey("customscreenshot") && !isRestorable("customscreenshot"));
		QVERIFY(isKnownKey("customvideo") && !isRestorable("customvideo"));
		QVERIFY(isKnownKey("compvideo") && !isRestorable("compvideo"));
		//已退役锚点（含弹窗形态的注释）
		QVERIFY(isKnownKey("animation") && !isRestorable("animation"));
		QVERIFY(isKnownKey("section") && !isRestorable("section"));
		QVERIFY(isKnownKey("note") && !isRestorable("note"));
		QVERIFY(isKnownKey("vector") && !isRestorable("vector"));
		//未知名不在表
		QVERIFY(!isKnownKey("nonexistent"));
		QCOMPARE(displayName("nonexistent"), QString());
	}

	//中文名查询往返（恢复/E2E 输出可读）
	void displayNameRoundTrip()
	{
		QCOMPARE(displayName("cloud"), QString::fromUtf8("云图"));
		QCOMPARE(displayName("sectioncut"), QString::fromUtf8("截面剖切"));
		QCOMPARE(displayName("customscreenshot"), QString::fromUtf8("自定义截屏"));
	}
};

QTEST_GUILESS_MAIN(TestPostPanelCatalog)
#include "tst_mPostPanelCatalog.moc"
