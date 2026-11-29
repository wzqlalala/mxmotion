#pragma execution_character_set("utf-8")

// mPostLegendRange 纯逻辑回归测试
//
// 覆盖面：云图图例值域的决策表（模式 × 图例范围）、回退（手动锁值无效、全程
// 不可得、显示部件下没有带值的可见部件）、四路候选都取不到、范围档文本解析。
// 只依赖 Qt 容器（QCoreApplication 即可，无头运行），不触碰视口、渲染和结果库。
//
// 背景：图例"模式=显示部件"曾经不看图例范围档，手动上下限和全程值域在这个模式下
// 被当前帧值域冲掉；没有带值的可见部件时给出 0～0。

#include <QtTest/QtTest>

#include "mPostLegendRange.h"

using namespace PostWindow;

class TestPostLegendRange : public QObject
{
    Q_OBJECT

private slots:
    void decisionTable_data();
    void decisionTable();
    void fallbackToFrameRange_data();
    void fallbackToFrameRange();
    void nothingAvailable();
    void modeFromText();
};

// 四路候选固定为：手动 {2,9}、全程 {-5,50}、当前帧全部件 {1,5}、当前帧显示部件 {1,3}
void TestPostLegendRange::decisionTable_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<bool>("visiblePartsOnly");
    QTest::addColumn<int>("expectedSource");
    QTest::addColumn<float>("expectedMin");
    QTest::addColumn<float>("expectedMax");

    QTest::newRow("手动 x 所有部件 -> 手动上下限")
        << int(LegendRangeMode::Manual) << false << int(LegendRangeSource::Manual) << 2.f << 9.f;
    QTest::newRow("手动 x 显示部件 -> 手动上下限")
        << int(LegendRangeMode::Manual) << true << int(LegendRangeSource::Manual) << 2.f << 9.f;
    QTest::newRow("全程 x 所有部件 -> 全程值域")
        << int(LegendRangeMode::WholeProcess) << false << int(LegendRangeSource::WholeProcess) << -5.f << 50.f;
    QTest::newRow("全程 x 显示部件 -> 全程值域")
        << int(LegendRangeMode::WholeProcess) << true << int(LegendRangeSource::WholeProcess) << -5.f << 50.f;
    QTest::newRow("逐帧 x 所有部件 -> 当前帧全部件")
        << int(LegendRangeMode::PerFrame) << false << int(LegendRangeSource::FrameAllParts) << 1.f << 5.f;
    QTest::newRow("逐帧 x 显示部件 -> 当前帧显示部件")
        << int(LegendRangeMode::PerFrame) << true << int(LegendRangeSource::FrameVisibleParts) << 1.f << 3.f;
}

void TestPostLegendRange::decisionTable()
{
    QFETCH(int, mode);
    QFETCH(bool, visiblePartsOnly);
    QFETCH(int, expectedSource);
    QFETCH(float, expectedMin);
    QFETCH(float, expectedMax);

    LegendRangeInputs in;
    in.mode = static_cast<LegendRangeMode>(mode);
    in.visiblePartsOnly = visiblePartsOnly;
    in.manual = makeLegendRangeValue(2.f, 9.f);
    in.wholeProcess = makeLegendRangeValue(-5.f, 50.f);
    in.frameAllParts = makeLegendRangeValue(1.f, 5.f);
    in.frameVisibleParts = makeLegendRangeValue(1.f, 3.f);

    const LegendRangeResult out = resolveLegendRange(in);
    QVERIFY(out.valid);
    QCOMPARE(int(out.source), expectedSource);
    QCOMPARE(out.range.first, expectedMin);
    QCOMPARE(out.range.second, expectedMax);
}

void TestPostLegendRange::fallbackToFrameRange_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<bool>("visiblePartsOnly");
    QTest::addColumn<bool>("manualValid");
    QTest::addColumn<bool>("wholeValid");
    QTest::addColumn<bool>("frameVisibleValid");
    QTest::addColumn<int>("expectedSource");
    QTest::addColumn<float>("expectedMin");
    QTest::addColumn<float>("expectedMax");

    // 手动锁值无效：回退到按模式取当前帧值域，不接着试全程
    QTest::newRow("手动锁值无效 x 所有部件 -> 当前帧全部件")
        << int(LegendRangeMode::Manual) << false << false << true << true
        << int(LegendRangeSource::FrameAllParts) << 1.f << 5.f;
    QTest::newRow("手动锁值无效 x 显示部件 -> 当前帧显示部件")
        << int(LegendRangeMode::Manual) << true << false << true << true
        << int(LegendRangeSource::FrameVisibleParts) << 1.f << 3.f;
    // 全程不可得：回退到按模式取当前帧值域
    QTest::newRow("全程不可得 x 所有部件 -> 当前帧全部件")
        << int(LegendRangeMode::WholeProcess) << false << true << false << true
        << int(LegendRangeSource::FrameAllParts) << 1.f << 5.f;
    QTest::newRow("全程不可得 x 显示部件 -> 当前帧显示部件")
        << int(LegendRangeMode::WholeProcess) << true << true << false << true
        << int(LegendRangeSource::FrameVisibleParts) << 1.f << 3.f;
    // 显示部件下没有带值的可见部件：回退全部件值域，不给 0~0
    QTest::newRow("显示部件无带值可见部件（逐帧）-> 当前帧全部件")
        << int(LegendRangeMode::PerFrame) << true << true << true << false
        << int(LegendRangeSource::FrameAllParts) << 1.f << 5.f;
    QTest::newRow("显示部件无带值可见部件（手动锁值无效）-> 当前帧全部件")
        << int(LegendRangeMode::Manual) << true << false << true << false
        << int(LegendRangeSource::FrameAllParts) << 1.f << 5.f;
}

void TestPostLegendRange::fallbackToFrameRange()
{
    QFETCH(int, mode);
    QFETCH(bool, visiblePartsOnly);
    QFETCH(bool, manualValid);
    QFETCH(bool, wholeValid);
    QFETCH(bool, frameVisibleValid);
    QFETCH(int, expectedSource);
    QFETCH(float, expectedMin);
    QFETCH(float, expectedMax);

    LegendRangeInputs in;
    in.mode = static_cast<LegendRangeMode>(mode);
    in.visiblePartsOnly = visiblePartsOnly;
    if (manualValid)
        in.manual = makeLegendRangeValue(2.f, 9.f);
    if (wholeValid)
        in.wholeProcess = makeLegendRangeValue(-5.f, 50.f);
    in.frameAllParts = makeLegendRangeValue(1.f, 5.f);
    if (frameVisibleValid)
        in.frameVisibleParts = makeLegendRangeValue(1.f, 3.f);

    const LegendRangeResult out = resolveLegendRange(in);
    QVERIFY(out.valid);
    QCOMPARE(int(out.source), expectedSource);
    QCOMPARE(out.range.first, expectedMin);
    QCOMPARE(out.range.second, expectedMax);
}

void TestPostLegendRange::nothingAvailable()
{
    LegendRangeInputs in;
    in.visiblePartsOnly = true;

    const LegendRangeResult out = resolveLegendRange(in);
    QVERIFY(!out.valid);
    QCOMPARE(out.range.first, 0.f);
    QCOMPARE(out.range.second, 0.f);
}

void TestPostLegendRange::modeFromText()
{
    QCOMPARE(legendRangeModeFromText(QString::fromUtf8("逐帧")), LegendRangeMode::PerFrame);
    QCOMPARE(legendRangeModeFromText(QString::fromUtf8("全程")), LegendRangeMode::WholeProcess);
    QCOMPARE(legendRangeModeFromText(QString::fromUtf8("手动")), LegendRangeMode::Manual);
    QCOMPARE(legendRangeModeFromText(QString()), LegendRangeMode::PerFrame);
    QCOMPARE(legendRangeModeFromText(QString::fromUtf8("别的")), LegendRangeMode::PerFrame);
}

QTEST_GUILESS_MAIN(TestPostLegendRange)
#include "tst_mPostLegendRange.moc"
