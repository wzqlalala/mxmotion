#pragma execution_character_set("utf-8")

// mPostObjectEditController（后处理对象统一编辑契约）回归测试
//
// 覆盖面：footer 状态行"修改尚未保存，请完善有效参数。"的显隐时序。
// 2026-11-24 截面剖切反馈：勾选即时保存后点"移动步长"−/＋，即时保存行下方的
// 字样一闪一闪——refresh() 在自动保存尚未执行时就按"即时保存+dirty"把状态行
// 显示出来，下一轮事件循环保存成功后才收起，每次改动先显后隐闪一下。
//
// 契约：状态行只在"即时保存已尝试且未通过校验"后提示——编辑后待保存的间隙、
// 保存成功路径全程不显示；连续失败之间保持显示不抖；保存成功/改回无修改即收起。
//
// 需真实 QWidget（footer 显隐与 QEvent::Show 语义）：QApplication + offscreen
// 平台无头运行；只依赖控制器与 Qt Widgets，不触碰视口/渲染/结果库。

#include <QtTest/QtTest>
#include <QApplication>
#include <QCheckBox>
#include <QEvent>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include "mPostObjectEditors.h"

using namespace PostWindow;

namespace
{
    const char* kStatusCn = "修改尚未保存，请完善有效参数。";
    const char* kStatusEn = "Changes not saved: complete valid parameters first.";

    //显隐哨兵：统计状态行收到的 Show/Hide/Paint（判"闪一下"不依赖截图）
    class StatusEventCounter : public QObject
    {
    public:
        int shows = 0;
        int hides = 0;
        int paints = 0;

        void watch(QWidget* w) { w->installEventFilter(this); }

    protected:
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() == QEvent::Show)
                ++shows;
            else if (e->type() == QEvent::Hide)
                ++hides;
            else if (e->type() == QEvent::Paint)
                ++paints;
            return false;
        }
    };

    //最小宿主面板：草稿=一个字符串；"bad" 前缀=校验不过（保存失败）
    struct Harness
    {
        QWidget window;
        mPostObjectEditController controller;
        QString draft = QStringLiteral("v1");
        int saveCalls = 0;
        int immediateCalls = 0;
        int statusVisibleAtSave = 0;    //自动保存执行瞬间状态行可见的次数
        QLabel* status = nullptr;
        QCheckBox* immediate = nullptr;
        QPushButton* submit = nullptr;
        QPushButton* cancel = nullptr;
        StatusEventCounter counter;

        Harness()
        {
            QVBoxLayout* layout = new QVBoxLayout(&window);
            layout->addWidget(new QWidget(&window), 1);    //编辑区占位
            controller.setSnapshotFn([this]() { return draft; });
            controller.setSaveFn([this](bool immediateSave)
                {
                    ++saveCalls;
                    if (immediateSave)
                    {
                        ++immediateCalls;
                        if (status->isVisible())
                            ++statusVisibleAtSave;
                    }
                    return !draft.startsWith(QStringLiteral("bad"));
                });
            controller.attachFooter(layout, -1, &window);
            status = window.findChild<QLabel*>(QStringLiteral("postObjectSaveState"));
            immediate = window.findChild<QCheckBox*>(QStringLiteral("postImmediate"));
            submit = window.findChild<QPushButton*>(QStringLiteral("postObjectEditSubmit"));
            cancel = window.findChild<QPushButton*>(QStringLiteral("postObjectEditCancel"));
            counter.watch(status);
            window.show();
            settle();
        }

        void edit(const QString& value)
        {
            draft = value;
            controller.notifyEditChanged();
        }

        //去抖刷新与自动保存分两轮零定时器：多转几轮事件循环落定
        static void settle()
        {
            for (int i = 0; i < 4; ++i)
                QCoreApplication::processEvents();
        }
    };
}

class TestPostObjectEditors : public QObject
{
    Q_OBJECT

private slots:
    void successPathNeverShowsStatus();
    void failureShowsStatusAndSticks();
    void revertToBaselineClearsFailure();
    void enablingInstantSaveOnDirtyDraft();
    void manualModeNeverShowsStatus();
    void endEditHidesStatus();
    void retranslateKeepsStatusLanguage();
};

//保存成功路径全程不出状态行（反馈缺陷：每改一次先显后隐）
void TestPostObjectEditors::successPathNeverShowsStatus()
{
    Harness h;
    h.immediate->setChecked(true);
    h.controller.beginEdit();

    h.edit(QStringLiteral("v2"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 1);
    QCOMPARE(h.immediateCalls, 1);
    QCOMPARE(h.counter.shows, 0);
    QCOMPARE(h.counter.paints, 0);
    QVERIFY(h.status->isHidden());
    QVERIFY(!h.controller.isDirty());

    //连点：同一轮事件循环内两次改动合并为一次自动保存，同样不出状态行
    h.edit(QStringLiteral("v3"));
    h.edit(QStringLiteral("v4"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 2);
    QCOMPARE(h.counter.shows, 0);
    QCOMPARE(h.counter.paints, 0);
    QCOMPARE(h.statusVisibleAtSave, 0);
    QVERIFY(h.status->isHidden());
    QVERIFY(!h.controller.isDirty());
}

//校验不过：提示出现并停留；连续失败之间不先隐后显；改回有效值保存成功即收起
void TestPostObjectEditors::failureShowsStatusAndSticks()
{
    Harness h;
    h.immediate->setChecked(true);
    h.controller.beginEdit();

    h.edit(QStringLiteral("bad-1"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 1);
    QCOMPARE(h.counter.shows, 1);
    QVERIFY(!h.status->isHidden());
    QCOMPARE(h.status->text(), QString::fromUtf8(kStatusCn));
    QVERIFY(h.controller.isDirty());

    //同一签名不再反复落库
    Harness::settle();
    QCOMPARE(h.saveCalls, 1);

    h.edit(QStringLiteral("bad-2"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 2);
    QCOMPARE(h.counter.shows, 1);
    QCOMPARE(h.counter.hides, 0);
    QVERIFY(!h.status->isHidden());

    h.edit(QStringLiteral("v2"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 3);
    QCOMPARE(h.counter.hides, 1);
    QVERIFY(h.status->isHidden());
    QVERIFY(!h.controller.isDirty());
}

//失败后改回基线值=无修改：不再尝试保存、提示收起，失败态不得残留到之后的正常改动
void TestPostObjectEditors::revertToBaselineClearsFailure()
{
    Harness h;
    h.immediate->setChecked(true);
    h.controller.beginEdit();

    h.edit(QStringLiteral("bad"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 1);
    QVERIFY(!h.status->isHidden());

    h.edit(QStringLiteral("v1"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 1);
    QVERIFY(h.status->isHidden());
    QVERIFY(!h.controller.isDirty());

    h.edit(QStringLiteral("v2"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 2);
    QCOMPARE(h.counter.shows, 1);
    QCOMPARE(h.statusVisibleAtSave, 0);
    QVERIFY(h.status->isHidden());
}

//手动模式改过值后勾选即时保存：立即补一次自动保存，草稿有效则不出状态行
void TestPostObjectEditors::enablingInstantSaveOnDirtyDraft()
{
    Harness h;
    h.controller.beginEdit();

    h.edit(QStringLiteral("v2"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 0);
    QVERIFY(h.submit->isEnabled());

    h.immediate->setChecked(true);
    Harness::settle();
    QCOMPARE(h.saveCalls, 1);
    QCOMPARE(h.immediateCalls, 1);
    QCOMPARE(h.counter.shows, 0);
    QVERIFY(h.status->isHidden());
    QVERIFY(!h.controller.isDirty());
}

//未勾选即时保存：状态行恒不显示，由"取消编辑/保存修改"双按钮承担
void TestPostObjectEditors::manualModeNeverShowsStatus()
{
    Harness h;
    h.controller.beginEdit();

    h.edit(QStringLiteral("bad"));
    Harness::settle();
    QCOMPARE(h.saveCalls, 0);
    QCOMPARE(h.counter.shows, 0);
    QVERIFY(h.status->isHidden());
    QVERIFY(h.submit->isEnabled());
    QVERIFY(h.cancel->isEnabled());
}

//删空记录收编辑态：提示收起、即时保存复选禁用
void TestPostObjectEditors::endEditHidesStatus()
{
    Harness h;
    h.immediate->setChecked(true);
    h.controller.beginEdit();
    h.edit(QStringLiteral("bad"));
    Harness::settle();
    QVERIFY(!h.status->isHidden());

    h.controller.endEdit();
    QVERIFY(h.status->isHidden());
    QVERIFY(!h.immediate->isEnabled());
    QVERIFY(!h.controller.isDirty());
}

//提示文案随语言切换
void TestPostObjectEditors::retranslateKeepsStatusLanguage()
{
    Harness h;
    h.immediate->setChecked(true);
    h.controller.beginEdit();
    h.edit(QStringLiteral("bad"));
    Harness::settle();
    QCOMPARE(h.status->text(), QString::fromUtf8(kStatusCn));

    h.controller.retranslate(true);
    QVERIFY(!h.status->isHidden());
    QCOMPARE(h.status->text(), QString::fromUtf8(kStatusEn));
    h.controller.retranslate(false);
    QCOMPARE(h.status->text(), QString::fromUtf8(kStatusCn));
}

int main(int argc, char* argv[])
{
    //无头运行：footer 显隐需真实平台窗口（QApplication + offscreen）
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    TestPostObjectEditors tc;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&tc, argc, argv);
}

#include "tst_mPostObjectEditors.moc"
