#include <QtTest/QtTest>

#include "DerivedCase/mPostDerivedCaseEngine.h"

using PostWindow::mPostDerivedCaseEngine;
using TargetTable = QPair<QString, QStringList>;

/*
* 派生工况全变量目标枚举的纯函数无头回归（2026-11-25 线性叠加/包络全变量物化）：
* 覆盖目标交集（保首个来源的序/缺变量缺分量剔除/标量变量/空输入）、层名解析、
* 复部模式解析、三分量合量（键交集/分量数不足拒绝）。引擎的 IO/进度/回滚链与
* 依赖预生成靠 ui-shot 端到端钩子，不在此无头覆盖。
*/
class tst_mPostDerivedCaseTargets : public QObject
{
	Q_OBJECT

private slots:
	//——目标交集：保序——
	void intersectKeepsFirstSourceOrder();
	//——目标交集：缺分量/缺变量剔除——
	void intersectDropsMissing();
	//——目标交集：标量变量与空输入——
	void intersectScalarAndEmpty();
	//——层名解析——
	void layerResolution();
	//——复部模式解析——
	void complexModeResolution();
	//——三分量合量：键交集——
	void magnitude();
	//——三分量合量：分量数不足拒绝——
	void magnitudeNeedsThree();

private:
	static QList<TargetTable> table(std::initializer_list<TargetTable> rows);
	static QHash<int, double> hash(std::initializer_list<QPair<int, double>> pairs);
};

QList<TargetTable> tst_mPostDerivedCaseTargets::table(std::initializer_list<TargetTable> rows)
{
	QList<TargetTable> out;
	for (const auto& row : rows)
		out.append(row);
	return out;
}

QHash<int, double> tst_mPostDerivedCaseTargets::hash(std::initializer_list<QPair<int, double>> pairs)
{
	QHash<int, double> out;
	for (const auto& pair : pairs)
		out.insert(pair.first, pair.second);
	return out;
}

void tst_mPostDerivedCaseTargets::intersectKeepsFirstSourceOrder()
{
	const QList<TargetTable> a = table({ {"Displacement", {"X", "Y", "Z", "Mag"}},
		{"Stress", {"vonMises", "Pressure"}} });
	// 第二来源的变量序、分量序都与首个来源不同
	const QList<TargetTable> b = table({ {"Stress", {"Pressure", "vonMises"}},
		{"Displacement", {"Z", "Y", "X", "Mag"}} });
	QCOMPARE(mPostDerivedCaseEngine::intersectVariableCompos({a, b}), a);
	// 单来源原样返回
	QCOMPARE(mPostDerivedCaseEngine::intersectVariableCompos({a}), a);
}

void tst_mPostDerivedCaseTargets::intersectDropsMissing()
{
	const QList<TargetTable> a = table({ {"Displacement", {"X", "Y", "Z", "Mag"}},
		{"Stress", {"vonMises", "Pressure"}}, {"Velocity", {"X", "Y", "Z"}} });
	// 缺分量 Z、Pressure，整个缺 Velocity
	const QList<TargetTable> b = table({ {"Displacement", {"X", "Y", "Mag"}}, {"Stress", {"vonMises"}} });
	QCOMPARE(mPostDerivedCaseEngine::intersectVariableCompos({a, b}),
		table({ {"Displacement", {"X", "Y", "Mag"}}, {"Stress", {"vonMises"}} }));
	// 再被第三个来源剔除：只剩两者都有的
	const QList<TargetTable> c = table({ {"Displacement", {"X"}}, {"Force", {"Fx"}} });
	QCOMPARE(mPostDerivedCaseEngine::intersectVariableCompos({a, b, c}),
		table({ {"Displacement", {"X"}} }));
}

void tst_mPostDerivedCaseTargets::intersectScalarAndEmpty()
{
	// 标量变量：分量表是单个空分量名（整变量标量场）
	const QList<TargetTable> a = table({ {"Temperature", {QString()}}, {"Pressure", {QString()}} });
	const QList<TargetTable> b = table({ {"Pressure", {QString()}}, {"Temperature", {QString()}} });
	QCOMPARE(mPostDerivedCaseEngine::intersectVariableCompos({a, b}), a);
	QVERIFY(mPostDerivedCaseEngine::intersectVariableCompos({}).isEmpty());
}

void tst_mPostDerivedCaseTargets::layerResolution()
{
	const QStringList layers = {"Top", "Mid", "Bottom"};
	QCOMPARE(mPostDerivedCaseEngine::resolveLayerName(layers, "Mid"), QStringLiteral("Mid"));	//云图当前层在该变量层表里
	QCOMPARE(mPostDerivedCaseEngine::resolveLayerName(layers, "S1"), QStringLiteral("Top"));	//不在层表里取首层
	QCOMPARE(mPostDerivedCaseEngine::resolveLayerName(layers, ""), QStringLiteral("Top"));	//云图未选层取首层
	QVERIFY(mPostDerivedCaseEngine::resolveLayerName(QStringList(), "Mid").isEmpty());			//无层变量恒空
}

void tst_mPostDerivedCaseTargets::complexModeResolution()
{
	QCOMPARE(mPostDerivedCaseEngine::resolveComplexMode(true, QStringLiteral("幅值")), QStringLiteral("幅值"));
	QVERIFY(mPostDerivedCaseEngine::resolveComplexMode(true, QString()).isEmpty());		//未选=实部（空串）
	QVERIFY(mPostDerivedCaseEngine::resolveComplexMode(false, QStringLiteral("幅值")).isEmpty());	//非复数变量恒空
}

void tst_mPostDerivedCaseTargets::magnitude()
{
	const QHash<int, double> x = hash({ {1, 3.0}, {2, 1.0}, {4, 0.5} });
	const QHash<int, double> y = hash({ {1, 4.0}, {2, 0.0}, {5, 9.0} });
	const QHash<int, double> z = hash({ {1, 0.0}, {2, -2.0}, {4, 0.5} });
	QHash<int, double> out;
	QVERIFY(mPostDerivedCaseEngine::deriveMagnitude({x, y, z}, &out));
	// 键 1：sqrt(9+16)=5；键 2：sqrt(1+0+4)；键 4、5 不在三表交集上，不输出
	QCOMPARE(out.size(), 2);
	QVERIFY(qAbs(out.value(1) - 5.0) < 1e-12);
	QVERIFY(qAbs(out.value(2) - std::sqrt(5.0)) < 1e-12);
	// 系数 (1,−1)、位移 (1,0,0) 与 (2,0,0)：叠加后的模是 1（各源模的线性和是 −1）
	const QHash<int, double> sx = hash({ {7, 1.0 * 1.0 + 2.0 * -1.0} });
	const QHash<int, double> sy = hash({ {7, 0.0} });
	const QHash<int, double> sz = hash({ {7, 0.0} });
	QHash<int, double> out2;
	QVERIFY(mPostDerivedCaseEngine::deriveMagnitude({sx, sy, sz}, &out2));
	QVERIFY(qAbs(out2.value(7) - 1.0) < 1e-12);
}

void tst_mPostDerivedCaseTargets::magnitudeNeedsThree()
{
	const QHash<int, double> x = hash({ {1, 3.0} });
	QHash<int, double> out = hash({ {9, 42.0} });
	QVERIFY(!mPostDerivedCaseEngine::deriveMagnitude({x, x}, &out));
	QVERIFY(!mPostDerivedCaseEngine::deriveMagnitude({}, &out));
	QCOMPARE(out, hash({ {9, 42.0} }));	//拒绝时出参不动
}

QTEST_MAIN(tst_mPostDerivedCaseTargets)
#include "tst_mPostDerivedCaseTargets.moc"
