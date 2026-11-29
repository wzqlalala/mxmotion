#include <QtTest/QtTest>
#include "mPostModelColorMap.h"
using PostWindow::PostMaterialSectionBuckets;
using PostWindow::PostPartColor;
using PostWindow::postModelColorMap;
class tst_mPostModelColorMap : public QObject
{
	Q_OBJECT
private slots:
	void partModeReturnsEmpty()
	{
		PostMaterialSectionBuckets buckets;
		buckets.materialParts.insert(QStringLiteral("Steel"), { 0, 1 });
		buckets.sectionParts.insert(QStringLiteral("Shell"), { 0 });
		const auto out = postModelColorMap(0, { 0, 1 }, buckets);
		QVERIFY(out.isEmpty());
		QVERIFY(postModelColorMap(3, { 0 }, buckets).isEmpty());
		QVERIFY(postModelColorMap(-1, { 0 }, buckets).isEmpty());
	}
	void materialModeColorsAndGray()
	{
		PostMaterialSectionBuckets buckets;
		buckets.materialParts.insert(QStringLiteral("Steel"), QVector<int>{ 0, 1 });
		buckets.materialParts.insert(QStringLiteral("Alu"), QVector<int>{ 2 });
		const auto out = postModelColorMap(1, { 0, 1, 2, 3 }, buckets);
		QCOMPARE(out.size(), 4);
		QCOMPARE(out.value(2).r, 1.00f);
		QCOMPARE(out.value(0).b, 1.00f);
		QCOMPARE(out.value(1).b, 1.00f);
		QCOMPARE(out.value(3).r, 0.8f);
	}
	void defaultMaterialIsGray()
	{
		PostMaterialSectionBuckets buckets;
		buckets.materialParts.insert(QStringLiteral("default"), QVector<int>{ 0 });
		buckets.materialParts.insert(QStringLiteral("Steel"), QVector<int>{ 1 });
		const auto out = postModelColorMap(1, { 0, 1 }, buckets);
		QCOMPARE(out.value(0).r, 0.8f);
		QCOMPARE(out.value(1).r, 1.00f);
	}
	void sectionModeUsesSectionBuckets()
	{
		PostMaterialSectionBuckets buckets;
		buckets.sectionParts.insert(QStringLiteral("Shell"), QVector<int>{ 0 });
		buckets.materialParts.insert(QStringLiteral("Steel"), QVector<int>{ 1 });
		const auto out = postModelColorMap(2, { 0, 1 }, buckets);
		QCOMPARE(out.value(0).r, 1.00f);
		QCOMPARE(out.value(1).r, 0.8f);
	}
	void paletteCyclesBeyondEight()
	{
		PostMaterialSectionBuckets buckets;
		QStringList names;
		for (int i = 0; i < 10; ++i)
			names << QStringLiteral("M%1").arg(i, 2, 10, QLatin1Char('0'));
		for (int i = 0; i < 10; ++i)
			buckets.materialParts.insert(names.at(i), QVector<int>{ i });
		const auto out = postModelColorMap(1, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 }, buckets);
		QCOMPARE(out.size(), 10);
		QCOMPARE(out.value(8).r, 1.00f);   // 第9桶 colorIndex=8→8%8=0=红
		QCOMPARE(out.value(9).b, 1.00f);   // 第10桶 colorIndex=9→9%8=1=蓝
	}
	void emptyBucketsAllGray()
	{
		PostMaterialSectionBuckets buckets;
		QVector<int> allPartIds{ 0, 1, 2 };
		const auto mat = postModelColorMap(1, allPartIds, buckets);
		QCOMPARE(mat.size(), 3);
		QCOMPARE(mat.value(0).r, 0.8f);
		const auto sec = postModelColorMap(2, allPartIds, buckets);
		QCOMPARE(sec.size(), 3);
	}
};
QTEST_MAIN(tst_mPostModelColorMap)
#include "tst_mPostModelColorMap.moc"
