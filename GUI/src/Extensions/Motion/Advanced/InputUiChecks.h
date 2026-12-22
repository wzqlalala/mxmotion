#pragma once
#pragma execution_character_set("utf-8")
#include <QLineEdit>
#include <QApplication>
#include <QSet>
#include "TrialDesktopActions.h"
#include "MotionViewportNavigation.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QOpenGLWidget>
#include <QAction>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QToolBar>
#include <QStatusBar>
#include <QTreeWidget>
#include <QStackedWidget>
#include <QStyle>
#include <QImage>
#include <QScreen>
#include <QWindow>
#include <QScrollArea>
#include <QScrollBar>
#include <QTableWidget>
#include <QLabel>

// 只在已有桌面回归入口内使用。通过控件本身的事件和绘制核对交互。
namespace MxInputChecks {
inline void pumpUi(int ms=36) {
    QEventLoop wait;
    QTimer::singleShot(ms,&wait,&QEventLoop::quit);
    wait.exec();
}
inline void pointAt(QWidget* w, QPoint p) {
    QMouseEvent move(QEvent::MouseMove,p,w->mapToGlobal(p),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(w,&move);
}
inline void clickUi(QWidget* w, QPoint p) {
    QMouseEvent down(QEvent::MouseButtonPress,p,w->mapToGlobal(p),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(w,&down);
    QMouseEvent up(QEvent::MouseButtonRelease,p,w->mapToGlobal(p),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(w,&up);
}
inline void keyUi(QWidget* w,int code,Qt::KeyboardModifiers mods=Qt::NoModifier){
    QKeyEvent press(QEvent::KeyPress,code,mods);
    QApplication::sendEvent(w,&press);
    QKeyEvent release(QEvent::KeyRelease,code,mods);
    QApplication::sendEvent(w,&release);
}
inline int run(QWidget* main,const QString& folder,const char* reportName){
    QDir out(folder);out.mkpath(".");
    QFile f(out.filePath(reportName));
    if(!f.open(QIODevice::WriteOnly|QIODevice::Truncate))return 2;
    QTextStream s(&f);s.setCodec("UTF-8");
    int pass=0,fail=0;
    auto test=[&](bool ok,QString name){s<<(ok?"PASS  ":"FAIL  ")<<name<<"\n";s.flush();ok?++pass:++fail;};
    const auto mode=qEnvironmentVariable("MX_INPUT_CHECK");
    main->resize(1500,910);pumpUi(135);
    MxMotionExt::Trial::trialWindowImage(main).save(out.filePath("main.png"));
    QFile scan(out.filePath("widgets.txt"));scan.open(QIODevice::WriteOnly);QTextStream log(&scan);log.setCodec("UTF-8");
    QAction* entry = nullptr;
    for (auto* menu : main->findChildren<QMenu*>()) {
        for (auto* a : menu->actions()) if (a->text()==QStringLiteral("首选项")) {entry=a;break;}
        if (entry) break;
    }
    if (mode!="scan") {
        test(entry!=nullptr,QStringLiteral("文件菜单首选项"));
        test(!main->findChild<QToolButton*>("mxNavMenuButton") && !main->findChild<QToolButton*>("mxViewportMouse"),
            QStringLiteral("移除重复工具栏入口"));
        const auto open = [&](int step) {
            if (!entry) return;
            bool done = false;
            QTimer::singleShot(130,main,[&,step] {
                done = true;
                QDialog* d = main->findChild<QDialog*>("mxPreferencesDialog");
                test(d && d->isVisible(),QStringLiteral("首选项可见"));
                if (!d) return;
                auto* tree=d->findChild<QTreeWidget*>("mxPrefNavTree");
                auto* stack=d->findChild<QStackedWidget*>("mxPrefStack");
                auto* nav=d->findChild<QComboBox*>("mxPrefNavPresetCombo");
                auto* scheme=d->findChild<QComboBox*>("mxPrefKeyPresetCombo");
                auto* search=d->findChild<QLineEdit*>("mxPrefSearch");
                auto* cmds=d->findChild<QLineEdit*>("mxPrefCommandSearch");
                auto* keys=d->findChild<QTableWidget*>("mxPrefKeyTable");
                auto* key=d->findChild<QLineEdit*>("mxPrefKeyInput");
                auto* msg=d->findChild<QLabel*>("mxPrefConflict");
                auto* apply=d->findChild<QPushButton*>("mxPrefApply");
                auto* cancel=d->findChild<QPushButton*>("mxPrefCancel");
                auto* ok=d->findChild<QPushButton*>("mxPrimaryDlgBtn");
                auto* reset=d->findChild<QPushButton*>("mxPrefResetPage");
                auto* resetAll=d->findChild<QPushButton*>("mxPrefResetAll");
                auto* theme=d->findChild<QComboBox*>("mxPrefThemeCombo");
                auto* size=d->findChild<QComboBox*>("mxPrefSizeCombo");
                auto* gestures=d->findChild<QTableWidget*>("mxPrefGestureTable");
                const bool found=tree && stack && nav && scheme && search && cmds && keys && key && msg &&
                    apply && cancel && ok && reset && resetAll && theme && size && gestures;
                test(found,QStringLiteral("交互、鼠标、快捷键、外观控件"));
                if(!found){d->reject();return;}
                // 只取未选中正文单元格，避开列边框。选中行有独立背景，无法发现底色丢失。
                auto readableCell = [&](QTableWidget* table, const QPixmap& shot) {
                    auto* item = table->item(1, 0);
                    if (!item || item->text().isEmpty() || item->isSelected()) return false;
                    const auto cell = table->visualItemRect(item).adjusted(4, 3, -4, -3);
                    if (!table->viewport()->rect().contains(cell)) return false;
                    const qreal scale = shot.devicePixelRatio();
                    const QPoint origin = table->viewport()->mapTo(d, cell.topLeft());
                    const QRect area(origin * scale, cell.size() * scale);
                    if (!shot.rect().contains(area)) return false;
                    const QImage pixels = shot.copy(area).toImage().convertToFormat(QImage::Format_RGB32);
                    const int base = qGray(table->palette().color(QPalette::Base).rgb());
                    int paper = 0, ink = 0;
                    for (int y = 0; y < pixels.height(); ++y) {
                        const auto* line = reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
                        for (int x = 0; x < pixels.width(); ++x) {
                            const int delta = qAbs(qGray(line[x]) - base);
                            if (delta <= 12) ++paper;
                            if (delta >= 86) ++ink;
                        }
                    }
                    log << table->objectName() << " base " << base << " area " << pixels.width() * pixels.height()
                        << " background " << paper << " text " << ink << '\n';
                    return paper > pixels.width() * pixels.height() / 2 && ink >= 10;
                };
                auto withinScreen = [&] {
                    if (!d->windowHandle() || !d->windowHandle()->screen()) return false;
                    const auto area = d->windowHandle()->screen()->availableGeometry();
                    const auto frame = d->frameGeometry();
                    log << "screen " << area.x() << "," << area.y() << " " << area.width() << "x" << area.height()
                        << " dialog " << frame.x() << "," << frame.y() << " " << frame.width() << "x" << frame.height()
                        << " min " << d->minimumSizeHint().width() << "x" << d->minimumSizeHint().height() << '\n';
                    for (auto* button : {apply,ok,cancel,reset,resetAll}) {
                        const QRect bounds(button->mapToGlobal(QPoint()),button->size());
                        if (!button->isVisible() || !area.contains(bounds)) return false;
                    }
                    return area.contains(frame);
                };
                if(step || mode=="verify") {
                    test(nav->currentText()=="中键组合操作" && scheme->currentText()=="自定义" &&
                        keys->item(0,1)->text()=="Ctrl+Alt+K",QStringLiteral("鼠标与自定义按键一致"));
                    test(withinScreen(),QStringLiteral("重开首选项在可用屏幕内"));
                    d->grab().save(out.filePath("reopen.png"));
                    if (mode=="verify") {resetAll->click();ok->click();}
                    else cancel->click();
                    return;
                }
                auto page=[&](QString title) {
                    auto items=tree->findItems(title,Qt::MatchExactly|Qt::MatchRecursive);
                    if(items.isEmpty())return false;
                    const auto rect=tree->visualItemRect(items[0]);
                    clickUi(tree->viewport(),rect.center());
                    pumpUi();
                    return stack->currentIndex()==items[0]->data(0,Qt::UserRole).toInt();
                };
                const int wanted = qEnvironmentVariableIntValue("MX_INPUT_THEME");
                const int level = qEnvironmentVariableIntValue("MX_INPUT_SIZE");
                if (wanted || level) {
                    test(page("尺寸与主题"),QStringLiteral("切到外观页"));
                    theme->setCurrentIndex(wanted);
                    size->setCurrentIndex(level ? level-1 : 2);
                    apply->click();pumpUi(250);
                    d->grab().save(out.filePath("appearance.png"));
                }
                test(page("鼠标操作") && nav->isVisible() && nav->count()==5 && gestures->rowCount()==6,
                    QStringLiteral("鼠标预设和操作对照表"));
                for(int i=0;i<nav->count();++i) {
                    nav->setCurrentIndex(i);
                    pumpUi();
                    const auto shot = d->grab();
                    shot.save(out.filePath(QString("mouse-%1.png").arg(i)));
                    test(readableCell(gestures,shot),QStringLiteral("鼠标操作表正文可读 %1").arg(i+1));
                    log<<"mouse "<<i<<" width "<<gestures->columnWidth(1)<<" / ";
                    for(int j=0;j<gestures->rowCount();++j)
                        log<<gestures->fontMetrics().horizontalAdvance(gestures->item(j,1)->text())<<" ";
                    log<<'\n';
                }
                test(withinScreen(),QStringLiteral("鼠标页和底部按钮在可用屏幕内"));
                auto* scroll=d->findChild<QScrollArea*>("mxPrefMouseScroll");
                if (scroll) {
                    auto* bar=scroll->verticalScrollBar();
                    bar->setValue(bar->maximum());pumpUi();
                    const auto last=gestures->visualItemRect(gestures->item(5,1));
                    const auto pos=gestures->viewport()->mapTo(scroll->viewport(),last.center());
                    test(scroll->viewport()->rect().contains(pos) && withinScreen(),QStringLiteral("末行手势可见且按钮保持可用"));
                    d->grab().save(out.filePath("mouse-end.png"));
                    bar->setValue(0);pumpUi();
                } else test(false,QStringLiteral("鼠标操作页滚动区域"));
                nav->showPopup();pumpUi(90);
                auto* view=nav->view();
                const auto idx=view->model()->index(1,0);
                pointAt(view->viewport(),view->visualRect(idx).center());pumpUi(65);
                view->window()->grab().save(out.filePath("combo-hot.png"));
                test(view->currentIndex()==idx,QStringLiteral("预设下拉项鼠标悬停"));
                nav->hidePopup();nav->setCurrentIndex(nav->findText("中键组合操作"));
                search->setText("快捷键");pumpUi();
                test(scheme->isVisible() && !nav->isVisible(),QStringLiteral("分类搜索与内容同步"));
                search->setText("zz_no_match");pumpUi();
                test(!reset->isEnabled() && stack->currentWidget()->objectName()=="mxPrefEmpty",QStringLiteral("空搜索不显示无关页面"));
                search->clear();pumpUi();
                test(page("鼠标操作"),QStringLiteral("清除过滤"));
                keyUi(tree,Qt::Key_Down);pumpUi();
                test(scheme->isVisible() && keys->rowCount()==12,QStringLiteral("键盘切换到快捷键"));
                if (!scheme->isVisible())page("快捷键");
                scheme->setCurrentIndex(1);
                test(keys->item(0,1)->text().isEmpty() && keys->item(11,1)->text().isEmpty()
                    && keys->item(1,1)->text()=="Home",QStringLiteral("禁用单字母键保留视角组合键"));
                reset->click();
                test(keys->item(0,1)->text()=="F" && nav->currentText()=="中键组合操作",
                    QStringLiteral("本页默认不改变另一页"));
                d->grab().save(out.filePath("shortcuts.png"));
                cmds->setText("适应窗口");
                key->setFocus();
                keyUi(key,Qt::Key_1,Qt::ControlModifier);
                pumpUi();
                test(msg->text().contains("前视图") && keys->item(0,1)->text()=="F",QStringLiteral("冲突被拒绝，原键保留"));
                d->grab().save(out.filePath("conflict.png"));
                keyUi(key,Qt::Key_F2);
                test(msg->text().contains("保留"),QStringLiteral("保留树重命名按键"));
                keyUi(key,Qt::Key_K,Qt::ControlModifier|Qt::AltModifier);
                test(scheme->currentText()=="自定义" && keys->item(0,1)->text()=="Ctrl+Alt+K",QStringLiteral("快捷键录入"));
                cmds->clear();
                pumpUi();
                const auto shortcutShot = d->grab();
                shortcutShot.save(out.filePath("custom.png"));
                test(readableCell(keys,shortcutShot),QStringLiteral("快捷键表正文可读"));
                keys->setFocus();keyUi(keys,Qt::Key_End,Qt::ControlModifier);pumpUi();
                const auto lastKey=keys->visualItemRect(keys->item(keys->rowCount()-1,0));
                test(keys->currentRow()==keys->rowCount()-1 && keys->viewport()->rect().contains(lastKey.center()) &&
                     withinScreen(),QStringLiteral("键盘定位末条命令和底部按钮"));
                d->grab().save(out.filePath("shortcuts-end.png"));
                apply->click();pumpUi(100);
                resetAll->click();pumpUi();
                test(scheme->currentIndex()==0 && nav->currentIndex()==0,QStringLiteral("全部默认只修改草稿"));
                cancel->click();
            });
            entry->trigger();
            if(!done)pumpUi(220);
            test(done,QStringLiteral("首选项回调完成"));
        };
        open(0);
        pumpUi(90);
        if (mode!="verify")open(1);
        pumpUi();
    }
    if (mode=="prefs" || mode=="verify") {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* viewport=vm ? vm->getPreRenderWidget() : nullptr;
        auto* canvas=viewport ? viewport->getOsgWidget() : nullptr;
        test(canvas!=nullptr,QStringLiteral("主视口就绪"));
        if (canvas) {
            const bool custom = mode=="prefs";
            canvas->setFocus();
            viewport->setProperty("mxLastViewCommand",-1);
            keyUi(canvas,Qt::Key_F);
            test(viewport->property("mxLastViewCommand").toInt()==(custom?-1:0),QStringLiteral("F 键按当前方案分发"));
            viewport->setProperty("mxLastViewCommand",-1);
            keyUi(canvas,Qt::Key_K,Qt::ControlModifier|Qt::AltModifier);
            test(viewport->property("mxLastViewCommand").toInt()==(custom?0:-1),QStringLiteral("改键或还原后原键失效"));
            const auto navBefore=MxMotionExt::viewNavigation();
            keyUi(canvas,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
            const auto navAfter=MxMotionExt::viewNavigation();
            keyUi(canvas,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
            test(navBefore!=navAfter && navBefore==MxMotionExt::viewNavigation(),QStringLiteral("鼠标快速切换往返"));
            QLineEdit line(main);
            viewport->setProperty("mxLastViewCommand",-1);
            keyUi(&line,Qt::Key_F);
            keyUi(&line,Qt::Key_K,Qt::ControlModifier|Qt::AltModifier);
            test(viewport->property("mxLastViewCommand").toInt()==-1,QStringLiteral("文本编辑不改视图"));
            int sortCount=0;
            for(auto* bar:main->findChildren<QToolBar*>("mxTreeSortTools")) if(bar->isVisible()) {
                for(auto* action:bar->actions()) {
                    auto* b=bar->widgetForAction(action);
                    if(b && b->isVisible() && bar->rect().contains(b->geometry()))++sortCount;
                }
            }
            test(sortCount>=3,QStringLiteral("默认排序、升序与降序直接可用"));
            MxMotionExt::Trial::trialWindowImage(main).save(out.filePath("workspace.png"));
        }
    }

    QSet<QMenu*> seen;
    int saved=0,seq=0;
    auto checkMenu=[&](QMenu* menu,const QString& name){
        if(!menu||seen.contains(menu))return;
        seen.insert(menu);
        const auto prefix=QString("menu-%1").arg(seq++,2,10,QLatin1Char('0'));
        QPointer<QMenu> guard(menu);
        menu->popup(main->mapToGlobal(QPoint(120,96)));
        pumpUi(46);
        if(!guard)return;
        QAction* chosen=nullptr;
        for(auto* a:menu->actions()) if(a->isVisible() && a->isEnabled()&&!a->isSeparator() && !a->menu()&&!a->text().isEmpty()){
            chosen=a;break;
        }
        if(chosen && menu->isVisible()){
            const auto rect=menu->actionGeometry(chosen);
            menu->setActiveAction(nullptr);pumpUi();
            menu->grab().save(out.filePath(prefix+"-idle.png"));
            pointAt(menu,rect.center());
            test(menu->activeAction()==chosen,QStringLiteral("真实悬停 ")+prefix+QString(" ")+name);
            pumpUi(80);
            const QPixmap image=menu->grab();
            image.save(out.filePath(prefix+"-hot.png"));
            // 菜单动作有效时文字也必须可见，排除边线、勾选和子菜单箭头。
            const auto r=rect.adjusted(chosen->icon().isNull()?5:menu->fontMetrics().height()+10,4,-7,-4);
            const qreal dpi=image.devicePixelRatio();
            const auto row=image.toImage().copy(QRectF(r.x()*dpi,r.y()*dpi,r.width()*dpi,r.height()*dpi).toRect());
            int lo=255,hi=0;
            for(int y=0;y<row.height();++y) for(int x=0;x<row.width();++x) {
                const int v=qGray(row.pixel(x,y));
                lo=qMin(lo,v);hi=qMax(hi,v);
            }
            test(hi-lo>80,QStringLiteral("悬停文字与背景有足够灰度差 ")+prefix);
            log<<prefix<<' '<<name<<' '<<menu->metaObject()->className()<<' '<<menu->style()->metaObject()->className()<<' '<<menu->property("mxUiMenu").toBool()<<' '<<chosen->text()<<" ["<<rect.x()<<','<<rect.y()<<','<<rect.width()<<','<<rect.height()<<"]\n";log.flush();
            menu->setActiveAction(nullptr);
            keyUi(menu,Qt::Key_Down);pumpUi();
            test(menu->activeAction()!=nullptr,QStringLiteral("菜单方向键 ")+prefix);
            ++saved;
        }
        if(guard)guard->hide();
        pumpUi();
    };
    QList<QPointer<QToolButton>> list;
    for(auto* b:main->findChildren<QToolButton*>()) list.push_back(b);
    for(auto b:list)if(b) {
        log<<(b->isVisible()?"+ ":"- ")<<b->objectName()<<" | "<<b->text()<<" | "<<b->toolTip().left(35).replace('\n',' ')<<" | "<<(b->menu()?"menu":"")<<"\n";
        if(b->menu()&&b->isVisible()&&seq<9)checkMenu(b->menu(),b->text());
    }
    for(auto b:list) if(b && b->menu() &&
        QStringList{"自定义力","轮胎模型","道面模型","装配配合"}.contains(b->text()))
        checkMenu(b->menu(),b->text());
    for(auto* m:main->findChildren<QMenu*>())
        if(m->title()=="导入" || m->title()=="导出")checkMenu(m,m->title());
    QList<QPointer<QMenu>> tmp;
    for(auto* m:main->findChildren<QMenu*>()) if(m->actions().size()>=2)tmp.push_back(m);
    int more=0;
    for(auto m:tmp)if(m && !seen.contains(m) && more<8) {
        QStringList names;for(auto* a:m->actions()) names.append(a->text());
        log<<"menu | "<<m->objectName()<<" | "<<names.mid(0,4).join(" / ")<<"\n";
        if(names.contains("首选项")||names.contains("自定义力")||names.contains("试用练习")||names.join("").contains("精确移动")){
            checkMenu(m.data(),m->objectName());++more;
        }
    }
    {
        QMenu menu(main);
        menu.addAction("运动体");
        menu.addAction("装配配合\tCtrl+Alt+A")->setCheckable(true);
        menu.actions().at(1)->setChecked(true);
        menu.addAction("显示反力")->setEnabled(false);
        auto* sub=menu.addMenu("显示方式");
        sub->addAction("线框");
        sub->addAction("着色");
        checkMenu(&menu,"动态菜单");
        checkMenu(sub,"子菜单");
    }
    log.flush();
    test(saved>=2,QString("菜单检查 %1").arg(saved));
    s<<QStringLiteral("通过 ")<<pass<<QStringLiteral("  失败 ")<<fail<<"\n";s.flush();return fail?1:0;
}
}
