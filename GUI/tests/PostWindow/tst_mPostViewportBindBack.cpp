#pragma execution_character_set("utf-8")

// mPostViewportBindBack 纯逻辑回归测试
//
// 覆盖面：视口激活绑回判据——视口绑定类条目（曲线/报告/路径）不参与绑回；裸初始
// 视口（云图视口本体）恒不绑回；存量派生条目按类型绑回并带出菜单页名；多类型命中
// 按反查顺序取首个；无命中不绑回。只依赖 Qt 容器（QCoreApplication 即可，无头运行），
// 不触碰视口、树、数据管理器。
//
// 背景（2026-11-26）：视图页双击云图视口后菜单栏跳"分析报告"、参数栏换成报告面板。
// 导入结果只有裸初始视口（无云图节点可反查），激活落到条目反查分支；分析报告改视口
// 绑定后其条目 viewName 就是云图视口名，被当成"报告视口"绑回报告面板。

#include <QtTest/QtTest>

#include "mPostViewportBindBack.h"

using namespace PostWindow;
using PostData::ItemType;

namespace
{
    QVector<ItemType> toTypes(const QVector<int>& values)
    {
        QVector<ItemType> types;
        for (int value : values)
            types.append(static_cast<ItemType>(value));
        return types;
    }
}

class TestPostViewportBindBack : public QObject
{
    Q_OBJECT

private slots:
    void viewportBoundItemsNeverBindBack_data();
    void viewportBoundItemsNeverBindBack();
    void derivedItemsBindBackWithMenuName_data();
    void derivedItemsBindBackWithMenuName();
    void bareInitialViewportNeverBindsBack();
    void firstEligibleTypeWins();
    void nothingToBindBack();
};

//按云图视口名登记的条目：不参与绑回（旧规则把报告条目绑回"分析报告"页）
void TestPostViewportBindBack::viewportBoundItemsNeverBindBack_data()
{
    QTest::addColumn<QVector<int>>("hitTypes");
    QTest::newRow("仅报告条目（问题复现）") << QVector<int>{ ItemType::ExportWordItem };
    QTest::newRow("仅曲线条目") << QVector<int>{ ItemType::CurveItem };
    QTest::newRow("仅路径条目") << QVector<int>{ ItemType::PathItem };
    QTest::newRow("同一云图视口开过曲线与报告")
        << QVector<int>{ ItemType::CurveItem, ItemType::ExportWordItem };
    QTest::newRow("云图条目在前、报告条目在后")
        << QVector<int>{ ItemType::CloudItem, ItemType::ExportWordItem };
    QTest::newRow("注释标记四类")
        << QVector<int>{ ItemType::LineItem, ItemType::ArrowItem, ItemType::TextItem, ItemType::LogItem };
}

void TestPostViewportBindBack::viewportBoundItemsNeverBindBack()
{
    QFETCH(QVector<int>, hitTypes);
    const mViewportBindBack::Target target = mViewportBindBack::resolve(false, toTypes(hitTypes));
    QVERIFY2(target.menuName.isEmpty(), "按云图视口名登记的条目不得把云图视口绑回报告/曲线面板");
}

//存量派生条目：按类型绑回并带出菜单页名
void TestPostViewportBindBack::derivedItemsBindBackWithMenuName_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<QString>("expectedMenuName");
    QTest::newRow("动画") << int(ItemType::AnimationItem) << QStringLiteral("动画");
    QTest::newRow("线性叠加") << int(ItemType::LinearItem) << QStringLiteral("线性叠加");
    QTest::newRow("标量运算") << int(ItemType::ScalarOperationItem) << QStringLiteral("标量运算");
    QTest::newRow("切面图") << int(ItemType::SectionItem) << QStringLiteral("切面图");
    QTest::newRow("等值面图") << int(ItemType::IsosurfaceItem) << QStringLiteral("等值面图");
    QTest::newRow("矢量图") << int(ItemType::VectorItem) << QStringLiteral("矢量图");
    QTest::newRow("流线图") << int(ItemType::StreamLineItem) << QStringLiteral("流线图");
    QTest::newRow("后处理-集合") << int(ItemType::SetItem) << QStringLiteral("后处理-集合");
}

void TestPostViewportBindBack::derivedItemsBindBackWithMenuName()
{
    QFETCH(int, type);
    QFETCH(QString, expectedMenuName);
    QCOMPARE(mViewportBindBack::menuNameOfType(static_cast<ItemType>(type)), expectedMenuName);

    const mViewportBindBack::Target target = mViewportBindBack::resolve(false, toTypes(QVector<int>{ type }));
    QCOMPARE(int(target.type), type);
    QCOMPARE(target.menuName, expectedMenuName);
}

//裸初始视口就是云图视口本体：其名下挂着什么都不绑回（含存量派生条目——将来再有
//条目改按云图视口名登记时同样不得劫持）
void TestPostViewportBindBack::bareInitialViewportNeverBindsBack()
{
    QVERIFY(mViewportBindBack::resolve(true, toTypes(QVector<int>{ ItemType::ExportWordItem })).menuName.isEmpty());
    QVERIFY(mViewportBindBack::resolve(true, toTypes(QVector<int>{ ItemType::CurveItem, ItemType::PathItem,
        ItemType::ExportWordItem })).menuName.isEmpty());
    QVERIFY(mViewportBindBack::resolve(true, toTypes(QVector<int>{ ItemType::AnimationItem,
        ItemType::SectionItem })).menuName.isEmpty());
}

//多类型命中按 findItemTypesByViewName 的反查顺序取首个参与绑回的类型
void TestPostViewportBindBack::firstEligibleTypeWins()
{
    mViewportBindBack::Target target = mViewportBindBack::resolve(false,
        toTypes(QVector<int>{ ItemType::SectionItem, ItemType::CurveItem, ItemType::ExportWordItem }));
    QCOMPARE(int(target.type), int(ItemType::SectionItem));
    QCOMPARE(target.menuName, QStringLiteral("切面图"));

    target = mViewportBindBack::resolve(false, toTypes(QVector<int>{ ItemType::AnimationItem, ItemType::SectionItem }));
    QCOMPARE(int(target.type), int(ItemType::AnimationItem));
    QCOMPARE(target.menuName, QStringLiteral("动画"));
}

//无命中不绑回
void TestPostViewportBindBack::nothingToBindBack()
{
    QVERIFY(mViewportBindBack::resolve(false, QVector<ItemType>()).menuName.isEmpty());
    QVERIFY(mViewportBindBack::resolve(true, QVector<ItemType>()).menuName.isEmpty());
}

QTEST_GUILESS_MAIN(TestPostViewportBindBack)
#include "tst_mPostViewportBindBack.moc"
