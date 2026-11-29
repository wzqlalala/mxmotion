#pragma execution_character_set("utf-8")

// mPostCoordinatePoints 纯逻辑回归测试
//
// 覆盖面：后处理坐标系定义点标记的显示规则——哪些点算定义点（按置位，不按"坐标
// 非零"）、基准轴方式只留原点、定义点与局部轴槽/颜色的对应（直角按 坐标系主轴 ×
// 参考平面 推导，柱/球固定 Z/X）、标记键/描边键与三轴符号键互不撞。
// 背景（2026-11-26 用户报）：三点拾取创建坐标系时，拾完第一个点再拾第二个，第一个
// 点的高亮消失；创建后只剩一个点，看不出由哪三个点定义。
// 只依赖 Qt 容器（QCoreApplication 即可，无头运行），不触碰视口/渲染/结果库——
// 标记上屏本身依赖视口（mCommonShapeRender），由 ui-shot 走查覆盖，这里锁定喂给
// 它的判定规则。

#include <QtTest/QtTest>

#include "mPostCoordinatePoints.h"

using namespace PostWindow;
using mCoordinatePoints::AxisPoint;
using mCoordinatePoints::DatumAxes;
using mCoordinatePoints::Origin;
using mCoordinatePoints::PlanePoint;
using mCoordinatePoints::ThreePoints;

class TestPostCoordinatePoints : public QObject
{
    Q_OBJECT

private slots:
    void unsetPointsNeverShow();
    void setBitsPassThroughInThreePointMode();
    void datumAxesShowsOriginOnly();
    void cartesianPointsFollowMainAxisAndPlane();
    void cylindricalAndSphericalFixZAndX();
    void markerKeysDistinctFromAxisSymbolKey();
    void colorsFollowAxisGlyph();
};

//新建/复位态三点全零且未置位：不显示任何定义点（不能按坐标判定——原点真实落在
//(0,0,0) 时只有置位能区分）
void TestPostCoordinatePoints::unsetPointsNeverShow()
{
    QCOMPARE(int(mCoordinatePoints::shownSlots(ThreePoints, 0)), 0);
    QCOMPARE(int(mCoordinatePoints::shownSlots(DatumAxes, 0)), 0);
}

//三点方式：置位了哪些点就显示哪些点
void TestPostCoordinatePoints::setBitsPassThroughInThreePointMode()
{
    const quint8 origin = mCoordinatePoints::slotBit(Origin);
    const quint8 axisPoint = mCoordinatePoints::slotBit(AxisPoint);
    const quint8 planePoint = mCoordinatePoints::slotBit(PlanePoint);

    QCOMPARE(int(mCoordinatePoints::shownSlots(ThreePoints, origin)), 0x1);            // 只拾到原点
    QCOMPARE(int(mCoordinatePoints::shownSlots(ThreePoints, origin | axisPoint)), 0x3); // 拾到第二个点
    QCOMPARE(int(mCoordinatePoints::shownSlots(ThreePoints, origin | axisPoint | planePoint)), 0x7);
    QCOMPARE(int(mCoordinatePoints::shownSlots(ThreePoints, planePoint)), 0x4);         // 不补未置位的点
    QCOMPARE(int(origin | axisPoint | planePoint), 0x7);
}

//基准轴方式：方向来自方向行，轴正向点/平面点不是定义——即使置位也只显示原点
void TestPostCoordinatePoints::datumAxesShowsOriginOnly()
{
    QCOMPARE(int(mCoordinatePoints::shownSlots(DatumAxes, 0x7)), 0x1);
    QCOMPARE(int(mCoordinatePoints::shownSlots(DatumAxes, 0x6)), 0x0);
}

//直角系：轴正向点落在 坐标系主轴 槽，平面点落在 参考平面 里的另一根轴槽
void TestPostCoordinatePoints::cartesianPointsFollowMainAxisAndPlane()
{
    // 主轴 X：XOY → 第二轴 Y，XOZ → 第二轴 Z
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 0, 0, AxisPoint), 0);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 0, 0, PlanePoint), 1);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 0, 1, AxisPoint), 0);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 0, 1, PlanePoint), 2);
    // 主轴 Y：XOY → X，YOZ → Z
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 1, 0, AxisPoint), 1);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 1, 0, PlanePoint), 0);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 1, 1, AxisPoint), 1);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 1, 1, PlanePoint), 2);
    // 主轴 Z：XOZ → X，YOZ → Y
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 2, 0, AxisPoint), 2);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 2, 0, PlanePoint), 0);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 2, 1, AxisPoint), 2);
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 2, 1, PlanePoint), 1);
    // 原点不对应任何一根轴
    QCOMPARE(mCoordinatePoints::axisSlotOf(0, 2, 1, Origin), -1);
}

//柱/球：主轴恒为 Z、第二轴恒为 X，不随直角系的档位变化
void TestPostCoordinatePoints::cylindricalAndSphericalFixZAndX()
{
    for (int typeIdx = 1; typeIdx <= 2; ++typeIdx)
    {
        for (int mainIndex = 0; mainIndex < 3; ++mainIndex)
        {
            for (int dirIndex = 0; dirIndex < 2; ++dirIndex)
            {
                QCOMPARE(mCoordinatePoints::axisSlotOf(typeIdx, mainIndex, dirIndex, AxisPoint), 2);
                QCOMPARE(mCoordinatePoints::axisSlotOf(typeIdx, mainIndex, dirIndex, PlanePoint), 0);
                QCOMPARE(mCoordinatePoints::axisSlotOf(typeIdx, mainIndex, dirIndex, Origin), -1);
            }
        }
    }
}

//标记键/描边键是三轴符号键的延伸，三者互不相同（同 id 的符号与标记随记录同删）
void TestPostCoordinatePoints::markerKeysDistinctFromAxisSymbolKey()
{
    QCOMPARE(mCoordinatePoints::markerKey(3, 0), QStringLiteral("coordinate_3_p0"));
    QCOMPARE(mCoordinatePoints::markerKey(3, 2), QStringLiteral("coordinate_3_p2"));
    QCOMPARE(mCoordinatePoints::markerHaloKey(3, 1), QStringLiteral("coordinate_3_p1_h"));

    QVERIFY(mCoordinatePoints::markerKey(3, 0) != QStringLiteral("coordinate_3"));
    QVERIFY(mCoordinatePoints::markerHaloKey(3, 0) != mCoordinatePoints::markerKey(3, 0));
    // 十位数的 id 与个位数 id+槽位不撞
    QVERIFY(mCoordinatePoints::markerKey(31, 0) != mCoordinatePoints::markerKey(3, 10));
}

//定义点颜色取各自确定的那根局部轴的颜色，原点取不与三轴撞色的专属色
void TestPostCoordinatePoints::colorsFollowAxisGlyph()
{
    QCOMPARE(mCoordinatePoints::axisColor(0).x(), 1.0f);
    QCOMPARE(mCoordinatePoints::axisColor(0).y(), 0.0f);
    QCOMPARE(mCoordinatePoints::axisColor(0).z(), 0.0f);
    QCOMPARE(mCoordinatePoints::axisColor(1).y(), 1.0f);
    QCOMPARE(mCoordinatePoints::axisColor(2).z(), 1.0f);

    const QVector3D originColor = mCoordinatePoints::originColor();
    QVERIFY(originColor != mCoordinatePoints::axisColor(0));
    QVERIFY(originColor != mCoordinatePoints::axisColor(1));
    QVERIFY(originColor != mCoordinatePoints::axisColor(2));
}

QTEST_GUILESS_MAIN(TestPostCoordinatePoints)
#include "tst_mPostCoordinatePoints.moc"
