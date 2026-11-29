#pragma execution_character_set("utf-8")

// mPostVectorPlot 参数折算纯逻辑回归测试
//
// 覆盖面：向量图渲染通道表构建（面板通道勾选+色盘 → 引擎 VectorGraphParams.labels，
// 顺序固定 X/Y/Z/XY/YZ/XZ/XYZ、仅收勾选项、色值 0-255 域）、符号尺寸三选折算倍率、
// 着色方式 → 引擎 arrowType 折算、引擎通道名 → 面板索引反查；图例值域三档解析与
// 图例"模式=显示部件"（逐部件幅值域、显示部件求并集、模式 × 图例范围决策表）。
// 全部用例只依赖 Qt 容器与 QColor（QCoreApplication 即可，无头运行），不触碰
// 视口/渲染（applyVectorPlot 依赖渲染端对象，不在无头用例范围）。

#include <QtTest/QtTest>
#include <QColor>
#include <QHash>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QVector3D>
#include <set>

#include "mPostVectorPlot.h"

using namespace PostWindow;

class TestPostVectorPlotLogic : public QObject
{
    Q_OBJECT

private slots:
    void buildLabelsOrderAndColors();
    void buildLabelsEmptyWhenNoneChecked();
    void buildLabelsPartialSelection();
    void scaleFolding();
    void arrowTypeFolding();
    void channelIndexLookup();
    void fieldRangeExtremes();
    void fieldRangeEmpty();
    void legendRangeThreeModes();
    void legendRangeVisiblePartsMode_data();
    void legendRangeVisiblePartsMode();
    void narrowFieldEmptyFilterKeepsAll();
    void narrowFieldFiltersKeys();
    void narrowFieldDisjointIsEmpty();
    void fieldPartRangesPerPart();
    void visibleUnionFollowsHiddenParts();
    void visibleUnionAcrossFrames();
    void partIndexOfElementLookup();
    void compoProjectionSingleVector();
    void compoProjectionFieldPassthroughAndAxes();
};

// 通道勾选+色盘 → 引擎通道表：全勾时顺序固定 X/Y/Z/XY/YZ/XZ/XYZ（引擎投影表名域），
// 色值 0-255 原值透传（渲染端 /255 归一）
void TestPostVectorPlotLogic::buildLabelsOrderAndColors()
{
    bool checked[7] = { true, true, true, true, true, true, true };
    QColor colors[7];
    colors[0] = QColor(255, 0, 0);     //X
    colors[1] = QColor(0, 255, 0);     //Y
    colors[2] = QColor(0, 0, 255);     //Z
    colors[3] = QColor(10, 20, 30);    //X+Y
    colors[4] = QColor(40, 50, 60);    //Y+Z
    colors[5] = QColor(70, 80, 90);    //Z+X
    colors[6] = QColor(100, 110, 120); //X+Y+Z

    const QVector<QPair<QString, QVector3D>> labels = detail::buildVectorPlotLabels(checked, colors);
    QCOMPARE(labels.size(), 7);
    QCOMPARE(labels[0].first, QString("X"));
    QCOMPARE(labels[1].first, QString("Y"));
    QCOMPARE(labels[2].first, QString("Z"));
    QCOMPARE(labels[3].first, QString("XY"));
    QCOMPARE(labels[4].first, QString("YZ"));
    QCOMPARE(labels[5].first, QString("XZ"));
    QCOMPARE(labels[6].first, QString("XYZ"));
    QCOMPARE(labels[0].second, QVector3D(255, 0, 0));
    QCOMPARE(labels[3].second, QVector3D(10, 20, 30));
    QCOMPARE(labels[6].second, QVector3D(100, 110, 120));
}

// 全不勾 → 空表（面板校验①已拦，函数自身对空选择返回空）
void TestPostVectorPlotLogic::buildLabelsEmptyWhenNoneChecked()
{
    bool checked[7] = { false, false, false, false, false, false, false };
    QColor colors[7] = { QColor(Qt::black), QColor(Qt::black), QColor(Qt::black), QColor(Qt::black),
        QColor(Qt::black), QColor(Qt::black), QColor(Qt::black) };
    QVERIFY(detail::buildVectorPlotLabels(checked, colors).isEmpty());
}

// 部分勾选：仅收勾选项、保持固定相对顺序（面板默认态=仅 X+Y+Z 勾）
void TestPostVectorPlotLogic::buildLabelsPartialSelection()
{
    bool checked[7] = { false, true, false, false, false, true, true };   //Y/Z+X/X+Y+Z
    QColor colors[7];
    for (int i = 0; i < 7; ++i)
        colors[i] = QColor(1, 2, 3);
    colors[1] = QColor(200, 100, 50);

    const QVector<QPair<QString, QVector3D>> labels = detail::buildVectorPlotLabels(checked, colors);
    QCOMPARE(labels.size(), 3);
    QCOMPARE(labels[0].first, QString("Y"));
    QCOMPARE(labels[0].second, QVector3D(200, 100, 50));
    QCOMPARE(labels[1].first, QString("XZ"));
    QCOMPARE(labels[2].first, QString("XYZ"));
}

// 符号尺寸三选折算：0=自动→1.0；1=统一→统一尺寸值；2=缩放→倍率值；非法档回退 1.0
void TestPostVectorPlotLogic::scaleFolding()
{
    QCOMPARE(detail::vectorPlotScale(0, 5.0, 3.0), 1.0);
    QCOMPARE(detail::vectorPlotScale(1, 5.0, 3.0), 5.0);
    QCOMPARE(detail::vectorPlotScale(2, 5.0, 3.0), 3.0);
    QCOMPARE(detail::vectorPlotScale(9, 5.0, 3.0), 1.0);
}

// 着色方式 → 引擎 arrowType：0=数值(MinMax 色表)→1；1=自定义(通道色 Common)→0
void TestPostVectorPlotLogic::arrowTypeFolding()
{
    QCOMPARE(detail::vectorPlotArrowType(0), 1);
    QCOMPARE(detail::vectorPlotArrowType(1), 0);
}

// 引擎通道名 → 面板通道索引：七个引擎名逐一命中；面板显示名/未知名不命中
void TestPostVectorPlotLogic::channelIndexLookup()
{
    QCOMPARE(detail::vectorPlotChannelIndex(QString("X")), 0);
    QCOMPARE(detail::vectorPlotChannelIndex(QString("Y")), 1);
    QCOMPARE(detail::vectorPlotChannelIndex(QString("Z")), 2);
    QCOMPARE(detail::vectorPlotChannelIndex(QString("XY")), 3);
    QCOMPARE(detail::vectorPlotChannelIndex(QString("YZ")), 4);
    QCOMPARE(detail::vectorPlotChannelIndex(QString("XZ")), 5);
    QCOMPARE(detail::vectorPlotChannelIndex(QString("XYZ")), 6);
    QCOMPARE(detail::vectorPlotChannelIndex(QString("X+Y")), -1);   //面板显示名不在引擎名域
    QCOMPARE(detail::vectorPlotChannelIndex(QString("Mag")), -1);
    QCOMPARE(detail::vectorPlotChannelIndex(QString()), -1);
}

// 矢量场幅值极值：正常场取各向量模长 min/max；全等值场 min==max 合法（非 (0,0) 即可用）
void TestPostVectorPlotLogic::fieldRangeExtremes()
{
    QHash<int, QVector3D> field;
    field.insert(1, QVector3D(3, 4, 0));     //模长 5（最大）
    field.insert(2, QVector3D(0, 0, 0));     //模长 0（最小）
    field.insert(3, QVector3D(1, 0, 0));     //模长 1
    const QPair<double, double> r = detail::vectorFieldRange(field);
    QCOMPARE(r.first, 0.0);
    QCOMPARE(r.second, 5.0);

    QHash<int, QVector3D> constant;
    constant.insert(7, QVector3D(2, 0, 0));
    constant.insert(8, QVector3D(0, 2, 0));
    const QPair<double, double> c = detail::vectorFieldRange(constant);
    QCOMPARE(c.first, 2.0);
    QCOMPARE(c.second, 2.0);
}

// 空场 → (0,0) 不可用标记（云图 getMaxMinByFrameID 空帧同判）
void TestPostVectorPlotLogic::fieldRangeEmpty()
{
    const QPair<double, double> r = detail::vectorFieldRange(QHash<int, QVector3D>());
    QCOMPARE(r.first, 0.0);
    QCOMPARE(r.second, 0.0);
}

// 图例范围三档解析：手动=锁定值；全程=全程域；逐帧=当前帧域；
// 手动不可用/全程不可用（(0,0) 倒挂）均回退逐帧
void TestPostVectorPlotLogic::legendRangeThreeModes()
{
    const QPair<double, double> frame(0.5, 2.5);
    const QPair<double, double> all(0.1, 9.9);

    //逐帧
    QCOMPARE(detail::resolveVectorLegendRange(QString::fromUtf8("逐帧"), 8.0, 1.0, frame, all), frame);
    //全程
    QCOMPARE(detail::resolveVectorLegendRange(QString::fromUtf8("全程"), 8.0, 1.0, frame, all), all);
    //手动=锁定值（返回 <min,max>）
    const QPair<double, double> manual = detail::resolveVectorLegendRange(
        QString::fromUtf8("手动"), 8.0, 1.0, frame, all);
    QCOMPARE(manual.first, 1.0);
    QCOMPARE(manual.second, 8.0);
    //全程不可用（(0,0)）→ 回退逐帧
    QCOMPARE(detail::resolveVectorLegendRange(QString::fromUtf8("全程"), 8.0, 1.0, frame,
        QPair<double, double>(0.0, 0.0)), frame);
	//手动不可用（倒挂 max<min）→ 回退逐帧
	QCOMPARE(detail::resolveVectorLegendRange(QString::fromUtf8("手动"), 0.5, 3.0, frame, all), frame);
	//未知档文本 → 逐帧兜底
	QCOMPARE(detail::resolveVectorLegendRange(QString("frame"), 8.0, 1.0, frame, all), frame);
}

// 图例"模式=显示部件"的决策表，与云图 resolveLegendRange 的用例同表（tst_mPostLegendRange）。
// 候选固定为：手动上限 9/下限 2、全部件全程 {-99,999}、全部件当前帧 {1,5}、
// 显示部件当前帧 {1,3}、显示部件全程 {-5,50}。全程档下全部件与显示部件的全程值域
// 取不同的数，用来分辨到底取了哪一路
void TestPostVectorPlotLogic::legendRangeVisiblePartsMode_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<bool>("visiblePartsOnly");
    QTest::addColumn<double>("manualMax");
    QTest::addColumn<double>("manualMin");
    QTest::addColumn<bool>("allAvailable");
    QTest::addColumn<bool>("frameVisibleValid");
    QTest::addColumn<bool>("wholeVisibleValid");
    QTest::addColumn<double>("expectedMin");
    QTest::addColumn<double>("expectedMax");

    const QString perFrame = QString::fromUtf8("逐帧");
    const QString whole = QString::fromUtf8("全程");
    const QString manual = QString::fromUtf8("手动");

    QTest::newRow("手动 x 所有部件 -> 手动上下限")
        << manual << false << 9.0 << 2.0 << true << true << true << 2.0 << 9.0;
    QTest::newRow("手动 x 显示部件 -> 手动上下限")
        << manual << true << 9.0 << 2.0 << true << true << true << 2.0 << 9.0;
    QTest::newRow("全程 x 所有部件 -> 全部件的全程值域")
        << whole << false << 9.0 << 2.0 << true << true << true << -99.0 << 999.0;
    QTest::newRow("全程 x 显示部件 -> 显示部件的全程值域")
        << whole << true << 9.0 << 2.0 << true << true << true << -5.0 << 50.0;
    QTest::newRow("逐帧 x 所有部件 -> 当前帧全部件")
        << perFrame << false << 9.0 << 2.0 << true << true << true << 1.0 << 5.0;
    QTest::newRow("逐帧 x 显示部件 -> 当前帧显示部件")
        << perFrame << true << 9.0 << 2.0 << true << true << true << 1.0 << 3.0;
    QTest::newRow("所有部件模式下不读显示部件的全程值域")
        << whole << false << 9.0 << 2.0 << false << true << true << 1.0 << 5.0;

    // 显示部件下没有带值的显示部件（例如全部隐藏）：回退全部件值域，不给 0~0
    QTest::newRow("逐帧 x 显示部件，显示部件取不到 -> 当前帧全部件")
        << perFrame << true << 9.0 << 2.0 << true << false << false << 1.0 << 5.0;
    QTest::newRow("全程 x 显示部件，全程值域不可得 -> 当前帧显示部件")
        << whole << true << 9.0 << 2.0 << false << true << false << 1.0 << 3.0;
    QTest::newRow("全程 x 显示部件，全程不可得且显示部件取不到 -> 当前帧全部件")
        << whole << true << 9.0 << 2.0 << false << false << false << 1.0 << 5.0;
    QTest::newRow("全程 x 显示部件，全程取得到但显示部件取不到 -> 当前帧全部件")
        << whole << true << 9.0 << 2.0 << true << false << false << 1.0 << 5.0;
    // 手动锁值无效：回退到按模式取当前帧值域，不接着试全程
    QTest::newRow("手动 x 显示部件，锁值无效 -> 当前帧显示部件")
        << manual << true << 0.5 << 3.0 << true << true << true << 1.0 << 3.0;
    QTest::newRow("手动 x 显示部件，锁值无效且显示部件取不到 -> 当前帧全部件")
        << manual << true << 0.5 << 3.0 << true << false << false << 1.0 << 5.0;
    // 旧会话的 (0,0) 全程标记与未知档文本
    QTest::newRow("全程 x 显示部件，全部件全程为 (0,0) 标记 -> 仍取显示部件的全程值域")
        << whole << true << 9.0 << 2.0 << false << true << true << -5.0 << 50.0;
    QTest::newRow("显示部件下未知档文本 -> 逐帧兜底")
        << QString("frame") << true << 9.0 << 2.0 << true << true << true << 1.0 << 3.0;
}

void TestPostVectorPlotLogic::legendRangeVisiblePartsMode()
{
    QFETCH(QString, mode);
    QFETCH(bool, visiblePartsOnly);
    QFETCH(double, manualMax);
    QFETCH(double, manualMin);
    QFETCH(bool, allAvailable);
    QFETCH(bool, frameVisibleValid);
    QFETCH(bool, wholeVisibleValid);
    QFETCH(double, expectedMin);
    QFETCH(double, expectedMax);

    const QPair<double, double> frameAll(1.0, 5.0);
    const QPair<double, double> wholeAll = allAvailable
        ? QPair<double, double>(-99.0, 999.0) : QPair<double, double>(0.0, 0.0);
    detail::VectorVisiblePartsRange visible;
    if (frameVisibleValid)
        visible.frame = detail::makeVectorRange(1.0, 3.0);
    if (wholeVisibleValid)
        visible.wholeProcess = detail::makeVectorRange(-5.0, 50.0);

    const QPair<double, double> out = detail::resolveVectorLegendRange(mode, manualMax, manualMin,
        frameAll, wholeAll, visiblePartsOnly, visible);
    QCOMPARE(out.first, expectedMin);
    QCOMPARE(out.second, expectedMax);
}

// 三部件归属表：部件号 10/20/30（目录下标 0/1/2）。节点 1、2 属部件 10；节点 2、3、4
// 属部件 20（节点 2 是两个部件的共节点）；节点 5 属部件 30。单元 101、205、300 分属三个部件
static detail::VectorPartMembership threePartMembership()
{
    detail::VectorPartMembership m;
    m.partIds = QVector<int>() << 10 << 20 << 30;
    m.nodeBegin = QVector<int>() << 0 << 2 << 5 << 6;
    m.nodeCids = QVector<int>() << 1 << 2 << 2 << 3 << 4 << 5;
    m.elemRids = QVector<int>() << 101 << 205 << 300;
    m.elemPart = QVector<int>() << 0 << 1 << 2;
    return m;
}

// 场：节点 1 模长 5、节点 2 模长 0、节点 3 模长 1、节点 4 模长 2、节点 5 模长 10、
// 节点 7 模长 100（不属于任何部件的自由节点）
static QHash<int, QVector3D> sampleField()
{
    QHash<int, QVector3D> field;
    field.insert(1, QVector3D(3, 4, 0));
    field.insert(2, QVector3D(0, 0, 0));
    field.insert(3, QVector3D(1, 0, 0));
    field.insert(4, QVector3D(0, 2, 0));
    field.insert(5, QVector3D(6, 8, 0));
    field.insert(7, QVector3D(0, 0, 100));
    return field;
}

static void checkRange(const detail::VectorRange& v, bool valid, double minval, double maxval)
{
    QCOMPARE(v.valid, valid);
    if (!valid)
        return;
    QCOMPARE(v.range.first, minval);
    QCOMPARE(v.range.second, maxval);
}

// 单帧场的逐部件幅值域：各部件只统计自己的节点，共节点在两个部件里都算；
// 部件内只剩全零矢量时是实打实的 [0,0]（算取得到）；部件内一个场值都没有 = 取不到
void TestPostVectorPlotLogic::fieldPartRangesPerPart()
{
    const detail::VectorPartMembership m = threePartMembership();
    const QVector<detail::VectorRange> r = detail::vectorFieldPartRanges(sampleField(), m);
    QCOMPARE(r.size(), 3);
    checkRange(r[0], true, 0.0, 5.0);       //节点 1、2
    checkRange(r[1], true, 0.0, 2.0);       //节点 2、3、4
    checkRange(r[2], true, 10.0, 10.0);     //节点 5

    //只剩共节点 2（零矢量）：部件 10、20 都是 [0,0]，部件 30 取不到
    QHash<int, QVector3D> zeroOnly = sampleField();
    zeroOnly.remove(1);
    zeroOnly.remove(3);
    zeroOnly.remove(4);
    zeroOnly.remove(5);
    const QVector<detail::VectorRange> zero = detail::vectorFieldPartRanges(zeroOnly, m);
    checkRange(zero[0], true, 0.0, 0.0);
    checkRange(zero[1], true, 0.0, 0.0);
    checkRange(zero[2], false, 0.0, 0.0);

    //部件 20、30 上一个场值都没有：取不到，部件 10 不受影响
    QHash<int, QVector3D> field = sampleField();
    field.remove(5);
    field.remove(4);
    field.remove(3);
    field.remove(2);
    const QVector<detail::VectorRange> partial = detail::vectorFieldPartRanges(field, m);
    checkRange(partial[0], true, 5.0, 5.0);
    checkRange(partial[1], false, 0.0, 0.0);
    checkRange(partial[2], false, 0.0, 0.0);
    //不在任何部件里的节点（自由节点 7 的 100）不进逐部件值域
    QVERIFY(partial[0].range.second != 100.0);
}

// 显示部件求并集：隐藏的部件不计；共节点只要还有一个所属部件显示就计入；
// 全部隐藏 = 取不到（回退全部件由取值规则负责）；不属于任何部件的节点不计
void TestPostVectorPlotLogic::visibleUnionFollowsHiddenParts()
{
    const detail::VectorPartMembership m = threePartMembership();
    const QVector<QVector<detail::VectorRange>> frames{ detail::vectorFieldPartRanges(sampleField(), m) };

    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>()), true, 0.0, 10.0);
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 20 }), true, 0.0, 10.0);
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 20, 30 }), true, 0.0, 5.0);
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 10, 30 }), true, 0.0, 2.0);
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 10, 20, 30 }), false, 0.0, 0.0);
    //不在部件表里的隐藏号不影响结果
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 20, 99 }), true, 0.0, 10.0);
}

// 显示部件求并集跨帧：逐帧逐部件值域先跳过取不到的部件，再在各帧显示的部件上取整体最值。
// 帧 A 只有节点 1（部件 10）；帧 B 只有节点 3、4、5（部件 20、30）
void TestPostVectorPlotLogic::visibleUnionAcrossFrames()
{
    const detail::VectorPartMembership m = threePartMembership();
    QHash<int, QVector3D> fieldA;
    fieldA.insert(1, QVector3D(0, 5, 0));
    QHash<int, QVector3D> fieldB;
    fieldB.insert(3, QVector3D(3, 0, 0));
    fieldB.insert(4, QVector3D(0, 4, 0));
    fieldB.insert(5, QVector3D(7, 0, 0));
    const QVector<QVector<detail::VectorRange>> frames{
        detail::vectorFieldPartRanges(fieldA, m), detail::vectorFieldPartRanges(fieldB, m) };
    checkRange(frames[0][0], true, 5.0, 5.0);
    checkRange(frames[0][1], false, 0.0, 0.0);
    checkRange(frames[1][0], false, 0.0, 0.0);
    checkRange(frames[1][1], true, 3.0, 4.0);

    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>()), true, 3.0, 7.0);
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 10 }), true, 3.0, 7.0);
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 20, 30 }), true, 5.0, 5.0);
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 10, 20 }), true, 7.0, 7.0);
    checkRange(detail::visiblePartsUnion(frames, m, std::set<int>{ 10, 20, 30 }), false, 0.0, 0.0);
}

// 单元真实号 → 部件目录下标：表内命中、表外与夹在中间的号都是 -1
void TestPostVectorPlotLogic::partIndexOfElementLookup()
{
    const detail::VectorPartMembership m = threePartMembership();
    QCOMPARE(detail::vectorPartIndexOfElement(101, m), 0);
    QCOMPARE(detail::vectorPartIndexOfElement(205, m), 1);
    QCOMPARE(detail::vectorPartIndexOfElement(300, m), 2);
    QCOMPARE(detail::vectorPartIndexOfElement(102, m), -1);
    QCOMPARE(detail::vectorPartIndexOfElement(301, m), -1);
    QCOMPARE(detail::vectorPartIndexOfElement(100, m), -1);

    const detail::VectorPartMembership empty;
    QCOMPARE(detail::vectorPartIndexOfElement(1, empty), -1);
}

// 对象过滤：白名单空 = 不过滤（无拾取=旧版全节点行为），原场原样直返
void TestPostVectorPlotLogic::narrowFieldEmptyFilterKeepsAll()
{
	QHash<int, QVector3D> field;
	field.insert(1, QVector3D(1, 0, 0));
	field.insert(2, QVector3D(0, 1, 0));
	field.insert(3, QVector3D(0, 0, 1));

	const QHash<int, QVector3D> narrowed = detail::narrowVectorField(field, QSet<int>());
	QCOMPARE(narrowed.size(), 3);
	QCOMPARE(narrowed.value(1), QVector3D(1, 0, 0));
	QCOMPARE(narrowed.value(2), QVector3D(0, 1, 0));
	QCOMPARE(narrowed.value(3), QVector3D(0, 0, 1));
}

// 对象过滤：白名单非空 = 仅保留键∈白名单的条目（值原样透传，无重算）
void TestPostVectorPlotLogic::narrowFieldFiltersKeys()
{
	QHash<int, QVector3D> field;
	field.insert(1, QVector3D(1, 0, 0));
	field.insert(2, QVector3D(0, 2, 0));
	field.insert(3, QVector3D(0, 0, 3));
	field.insert(4, QVector3D(4, 4, 4));

	QSet<int> filter;
	filter << 2 << 4 << 99;   //99=不在场内的白名单条目（拾取对象节点无该帧数据）

	const QHash<int, QVector3D> narrowed = detail::narrowVectorField(field, filter);
	QCOMPARE(narrowed.size(), 2);
	QCOMPARE(narrowed.value(2), QVector3D(0, 2, 0));
	QCOMPARE(narrowed.value(4), QVector3D(4, 4, 4));
	QVERIFY(!narrowed.contains(1));
	QVERIFY(!narrowed.contains(3));
}

// 对象过滤：白名单与场键零交集 = 空场（该帧覆盖表移除=无箭头，引擎空覆盖场语义）
void TestPostVectorPlotLogic::narrowFieldDisjointIsEmpty()
{
	QHash<int, QVector3D> field;
	field.insert(1, QVector3D(1, 0, 0));
	field.insert(2, QVector3D(0, 1, 0));

	QSet<int> filter;
	filter << 7 << 8;

	QVERIFY(detail::narrowVectorField(field, filter).isEmpty());
}

// 分量值域投影（2026-11-26 分量批）：单矢量投影到所选分量轴后长度=分量绝对值
//（X/Y/Z 轴各一例）；Mag/空/未知=原样——投影直返，值域口径退化为模长旧行为
void TestPostVectorPlotLogic::compoProjectionSingleVector()
{
	const QVector3D v(3.0f, -4.0f, 5.0f);
	//X/Y/Z：长度=分量绝对值（3/4/5），方向只剩所选轴
	QCOMPARE(detail::projectVectorToCompo(v, QString("X")), QVector3D(3.0f, 0.0f, 0.0f));
	QCOMPARE(detail::projectVectorToCompo(v, QString("Y")), QVector3D(0.0f, -4.0f, 0.0f));
	QCOMPARE(detail::projectVectorToCompo(v, QString("Z")), QVector3D(0.0f, 0.0f, 5.0f));
	QCOMPARE(detail::projectVectorToCompo(v, QString("X")).length(), 3.0f);
	QCOMPARE(detail::projectVectorToCompo(v, QString("Y")).length(), 4.0f);
	QCOMPARE(detail::projectVectorToCompo(v, QString("Z")).length(), 5.0f);
	//Mag/空/未知分量名：原样直返（模长口径不变）
	QCOMPARE(detail::projectVectorToCompo(v, QString("Mag")), v);
	QCOMPARE(detail::projectVectorToCompo(v, QString()), v);
	QCOMPARE(detail::projectVectorToCompo(v, QString("W")), v);
}

// 分量值域投影：整场投影逐键变换且键不丢；非轴分量名原场直返（同一份对象语义，
// 调用方值域缓存按分量名隔离，不依赖直返共享）
void TestPostVectorPlotLogic::compoProjectionFieldPassthroughAndAxes()
{
	QHash<int, QVector3D> field;
	field.insert(1, QVector3D(1.0f, 2.0f, 3.0f));
	field.insert(2, QVector3D(-2.0f, 0.0f, 1.0f));

	const QHash<int, QVector3D> px = detail::projectVectorFieldToCompo(field, QString("X"));
	QCOMPARE(px.size(), 2);
	QCOMPARE(px.value(1), QVector3D(1.0f, 0.0f, 0.0f));
	QCOMPARE(px.value(2), QVector3D(-2.0f, 0.0f, 0.0f));

	const QHash<int, QVector3D> py = detail::projectVectorFieldToCompo(field, QString("Y"));
	QCOMPARE(py.value(1), QVector3D(0.0f, 2.0f, 0.0f));
	QCOMPARE(py.value(2), QVector3D(0.0f, 0.0f, 0.0f));   //Y 分量为 0 → 零矢量（值域样本 0）

	const QHash<int, QVector3D> passthrough = detail::projectVectorFieldToCompo(field, QString("Mag"));
	QCOMPARE(passthrough.value(1), field.value(1));
	QCOMPARE(passthrough.value(2), field.value(2));
}

QTEST_MAIN(TestPostVectorPlotLogic)
#include "tst_mPostVectorPlotLogic.moc"
