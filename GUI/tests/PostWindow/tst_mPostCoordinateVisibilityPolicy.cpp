#pragma execution_character_set("utf-8")

// mPostCoordinateVisibilityPolicy 纯逻辑回归测试
//
// 覆盖面：后处理坐标系显隐的共享口径——三轴符号键空间（coordinate_<id> 三类共用，
// 与面板 symbolKeyOf/定义点标记键不撞）、无覆盖值时的默认显隐（全局显/文件隐/
// 用户显）、"隐藏其他"目标集合（全部去掉选中，选中集合本身显示）。
// 背景（2026-11-26 用户需求）：后处理坐标系加显隐，交互参考部件（右键菜单+用户系
// 保留勾选框）；符号显隐=显隐态驱动（选中不再自动显隐），默认 全局显/文件隐。
// 只依赖 Qt 容器（QCoreApplication 即可，无头运行），不触碰视口/渲染/结果库——
// 符号上屏本身依赖视口（mSymbolController），由 ui-shot 走查覆盖，这里锁定喂给
// 它的键与集合判定规则。

#include <QtTest/QtTest>

#include "mPostCoordinateVisibilityPolicy.h"
#include "mPostCoordinatePoints.h"   // 符号键与定义点标记键不撞的对照面

using namespace PostWindow;

class TestPostCoordinateVisibilityPolicy : public QObject
{
    Q_OBJECT

private slots:
    void symbolKeyMatchesPanelKeySpace();
    void defaultsGlobalShownFileHidden();
    void hideOtherTargetsExcludeSelection();
};

//三轴符号键=coordinate_<id> 基键，与面板 symbolKeyOf 同空间；三类 id 区间互不重叠
//（全局 -1 / 文件系 ≤-1001 / 用户系 ≥1）所以同键空间安全，且不与定义点标记键
//（coordinate_<id>_p<槽位>）相撞
void TestPostCoordinateVisibilityPolicy::symbolKeyMatchesPanelKeySpace()
{
    QCOMPARE(mCoordinateVisibilityPolicy::coordinateSymbolKey(PostGlobalCoordinatePhyID),
        QStringLiteral("coordinate_-1"));
    QCOMPARE(mCoordinateVisibilityPolicy::coordinateSymbolKey(PostFileCoordinatePhyIdBase),
        QStringLiteral("coordinate_-1001"));
    QCOMPARE(mCoordinateVisibilityPolicy::coordinateSymbolKey(7), QStringLiteral("coordinate_7"));

    QVERIFY(mCoordinateVisibilityPolicy::coordinateSymbolKey(3)
        != mCoordinatePoints::markerKey(3, 0));
    // 十位数的 id 与个位数 id 不撞（字符串拼接的经典错位）
    QVERIFY(mCoordinateVisibilityPolicy::coordinateSymbolKey(30)
        != mCoordinateVisibilityPolicy::coordinateSymbolKey(3));
}

//无覆盖值回落默认：全局坐标系显（基础参照，对齐前处理观感）、文件坐标系隐
//（求解器坐标系数量不定按需显）、用户坐标系显（新建默认）
void TestPostCoordinateVisibilityPolicy::defaultsGlobalShownFileHidden()
{
    QVERIFY(mCoordinateVisibilityPolicy::defaultCoordinateVisible(PostGlobalCoordinatePhyID));
    QVERIFY(!mCoordinateVisibilityPolicy::defaultCoordinateVisible(PostFileCoordinatePhyIdBase));
    QVERIFY(!mCoordinateVisibilityPolicy::defaultCoordinateVisible(PostFileCoordinatePhyIdBase - 5));
    QVERIFY(mCoordinateVisibilityPolicy::defaultCoordinateVisible(1));
    QVERIFY(mCoordinateVisibilityPolicy::defaultCoordinateVisible(42));
}

//"隐藏其他"目标集合：全部去掉选中集合；选中集合本身不进隐藏名单（由显示段处理）；
//选中含全集之外的 id 也不误伤
void TestPostCoordinateVisibilityPolicy::hideOtherTargetsExcludeSelection()
{
    const QList<int> all{ PostGlobalCoordinatePhyID, PostFileCoordinatePhyIdBase,
        PostFileCoordinatePhyIdBase - 1, 1, 2 };
    const QList<int> selected{ PostGlobalCoordinatePhyID, 2 };

    const QList<int> hide = mCoordinateVisibilityPolicy::hideOtherCoordinateTargets(all, selected);
    QCOMPARE(hide.size(), 3);
    QVERIFY(!hide.contains(PostGlobalCoordinatePhyID));
    QVERIFY(!hide.contains(2));
    QVERIFY(hide.contains(PostFileCoordinatePhyIdBase));
    QVERIFY(hide.contains(PostFileCoordinatePhyIdBase - 1));
    QVERIFY(hide.contains(1));

    //全选=无隐藏目标；空选中=全部进隐藏名单
    QVERIFY(mCoordinateVisibilityPolicy::hideOtherCoordinateTargets(all, all).isEmpty());
    QCOMPARE(mCoordinateVisibilityPolicy::hideOtherCoordinateTargets(all, {}).size(), all.size());
}

QTEST_GUILESS_MAIN(TestPostCoordinateVisibilityPolicy)
#include "tst_mPostCoordinateVisibilityPolicy.moc"
