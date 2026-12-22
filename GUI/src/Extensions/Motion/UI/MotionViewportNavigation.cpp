#pragma execution_character_set("utf-8")
#include "MotionViewportNavigation.h"
#include "../MotionViewportPixels.h"
#include "MotionFeatureVisibilityConfig.h"
#include "mxr/view/CCSMRendWidget.h"
#include "MxKeyboardPreferences.h"
#include "mPreferencesUi.h"
#include <QScopedPointer>
#include <QDialog>
#include <QSettings>
#include <QTreeWidget>
#include <QStackedWidget>
#include "MotionPanelHub.h"
#include "MotionTrial.h"
#include "MotionMeasurementPanels.h"
#include "mPanelHostProvider.h"
#include "TrialAdvanced.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mBrowserWindow.h"
#include "mDockLayoutManager.h"
#include <QOpenGLWidget>
#include <QApplication>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <algorithm>
#include <cmath>

namespace MxMotionExt {
namespace {
constexpr auto key = "Motion/ViewportNavigation";
using Mode = ViewNavigation;
constexpr auto previousKey = "Motion/PreviousNavigation";
void addPreferences(QDialog* dialog);
Mode previousMode=Mode::Default;
void orient(mxr::CCSMRendWidget* v,MxInput::Command cmd) {
    auto c=v->getCameraController();if(!c)return;
    if(cmd==MxInput::Fit) {
        v->SetRotateCenterToModelCenter();
        v->FitView();c->immediateToTargetState();
    } else if(cmd==MxInput::IsoY) {
        c->setView(mxr::Perspective::ISO1);c->immediateToTargetState();
    } else {
        // 只改变相机，不修改模型坐标及重力方向。
        c->immediateToTargetState();
        auto state=c->getCameraState();
        glm::dvec3 offset=cmd==MxInput::Front?glm::dvec3(0,-1,0):cmd==MxInput::Right?glm::dvec3(1,0,0):
            cmd==MxInput::Top?glm::dvec3(0,0,1):glm::dvec3(1.05,-1.15,.82);
        state.eye_dir=-glm::normalize(offset);
        const glm::dvec3 vertical=cmd==MxInput::Top?glm::dvec3(0,1,0):glm::dvec3(0,0,1);
        const auto right=glm::normalize(glm::cross(state.eye_dir,vertical));
        state.up=glm::cross(right,state.eye_dir);
        state.eye=state.center-state.eye_dir*state.eye_center_distance;
        c->setCameraState(state);
    }
    c->applyStateToCamera();c->update();v->updatePaint();
    v->setProperty("mxLastViewCommand",int(cmd));
}
bool execute(MxInput::Command cmd,mxr::CCSMRendWidget* v=nullptr) {
    if(!v) {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        if(vm)v=vm->getPreRenderWidget();
    }
    if(!v)return false;
    if(cmd==MxInput::ToggleMouse)setViewNavigation(viewNavigation()==Mode::MiddleChord?previousMode:Mode::MiddleChord,true);
    else if(cmd==MxInput::ToggleTree) {
        auto* tree=MechMainWindow::mBrowserWindow::getInstance();
        auto* docks=MechMainWindow::mDockLayoutManager::getInstance();
        if(tree->isVisible())docks->setDockVisible("Tree",false);
        else {docks->setDockVisible("Tree",true);docks->activateDock("Tree");}
    } else if(cmd==MxInput::NewForce)MotionPanelHub::instance()->openCustomForce();
    else if(cmd==MxInput::Place || cmd==MxInput::Gizmo)MotionPanelHub::instance()->openAssemblyPlacement(cmd==MxInput::Gizmo);
    else if(cmd==MxInput::Mate)openAdvanced("assembly",v->window());
    else orient(v,cmd);
    return true;
}

bool pivotAt(mxr::CCSMRendWidget* v,const QPoint& pt) {
    auto c=v->getCameraController();
    if(!c || !v->rect().contains(pt))return false;
    const auto state=c->getCameraState();
    if(state.window_width<=0 || state.window_height<=0)return false;
    const MotionViewportPixels scale(v,state);
    const auto pixel=scale.point(pt);
    const int x=qBound(0,int(pixel.x()),state.window_width-1);
    const int y=qBound(0,int(pixel.y()),state.window_height-1);
    const float depth=v->getCaptureDepth(x,state.window_height-1-y);
    if(!(depth>0.f && depth<1.f))return false;
    const auto p=c->screenToWorld(x+.5f,y+.5f,depth);
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return false;
    v->SetRotateCenterByPoint(QVector3D(p.x,p.y,p.z));
    v->updatePaint();
    return true;
}

class NavigationFilter final : public QObject {
    enum Drag { Idle, Pan, Rotate, Zoom, Finish };
    QPointer<mxr::CCSMRendWidget> viewport, menuView;
    QPointer<QWidget> input;
    QScopedPointer<QMouseEvent> pendingClick;
    bool forwardingPress=false;
    QElapsedTimer rightRelease;
    Qt::MouseButton first=Qt::NoButton, chord=Qt::NoButton;
    QPoint start, last;
    Drag action=Idle;
    bool moved=false, tap=false;
    static mxr::CCSMRendWidget* renderView(QObject* target) {
        // 只处理三维画布，保留子窗口、浮动表格、数值标注等控件本身的交互。
        auto* w=qobject_cast<QWidget*>(target);
        for(auto* p=w;p;p=p->parentWidget()) {
            if(auto* v=qobject_cast<mxr::CCSMRendWidget*>(p))
                return (w==v || w==v->getOsgWidget()) ? v : nullptr;
            if(p->isWindow()) break;
        }
        return nullptr;
    }
    void begin(Drag op,const QPoint& pos) {
        action=op;
        start=last=pos;
        moved=false;
    }
    // 左右键既可拾取也可拖动。确认单击后，补回原画布的按下，让原释放继续交给拾取器。
    bool forwardClick(QMouseEvent* release) {
        QPointer<QWidget> target=input;
        QScopedPointer<QMouseEvent> down(pendingClick.take());
        cancel();
        forwardingPress=true;
        QApplication::sendEvent(target.data(),down.data());
        forwardingPress=false;
        if(!target)return true;
        release->setModifiers(down->modifiers());
        return false;
    }
    void updateCamera(QPoint pos) {
        const auto diff=pos-last;
        if(diff.isNull() || action==Idle || action==Finish) return;
        // 小于点击容差的抖动不能改变姿态或把轻点误判为旋转。
        const int threshold=pendingClick ? std::max(4,QApplication::startDragDistance()) : 4;
        if(!moved && (pos-start).manhattanLength()<threshold) return;
        pendingClick.reset();
        last=pos;
        auto c=viewport->getCameraController();
        if(!c) return;
        const auto& state=c->getCameraState();
        if(state.window_width<=0 || state.window_height<=0)return;
        const MotionViewportPixels scale(viewport,state);
        if(!moved){
            const auto p=scale.point(start);
            c->setLastPos(p.x(),p.y());
        }
        moved=true;
        if(action==Rotate)c->orbit(diff.x()*scale.xScale,diff.y()*scale.yScale);
        // 相机平移的 Y 正向朝上，Qt 的 Y 正向朝下。
        if(action==Pan)c->pan(diff.x()*scale.xScale,-diff.y()*scale.yScale);
        if(action==Zoom) {
            if(!diff.y()) return;
            auto s=c->getCameraState();
            const double ratio=std::exp(std::clamp(diff.y()*.009,-2.,2.));
            if(s.projection_type==mxr::CameraState::ProjectionType::ORTHOGRAPHIC)
                s.ortho_zoom=std::clamp(s.ortho_zoom*ratio,1e-8,1e12);
            else {
                s.eye_center_distance=std::clamp(s.eye_center_distance*ratio,1e-8,1e12);
                s.eye=s.center-s.eye_dir*s.eye_center_distance;
            }
            c->setCameraState(s);
        }
        c->applyStateToCamera();
        c->update();
        viewport->updatePaint();
    }
public:
    explicit NavigationFilter(QObject* parent):QObject(parent) {}
    QPointer<QWidget> owner;
    Mode mode=Mode::Default;
    void cancel() {
        viewport.clear();
        input.clear();
        pendingClick.reset();
        tap=moved=false;
        action=Idle;
        first=chord=Qt::NoButton;
    }
    bool eventFilter(QObject* receiver,QEvent* event) override {
        const auto t=event->type();
        if(t == QEvent::Show && receiver->objectName() == "mxPreferencesDialog")
            addPreferences(qobject_cast<QDialog*>(receiver));
        if(mode!=Mode::Default && viewport && (t==QEvent::ShortcutOverride || t==QEvent::KeyPress) &&
           static_cast<QKeyEvent*>(event)->key()==Qt::Key_Escape) {
            // 取消手势后仍收掉剩余按键的释放，避免向正在编辑的拾取栏提交一次单击。
            if(t==QEvent::KeyPress){action=Finish;pendingClick.reset();tap=false;}
            event->accept();
            return true;
        }
        if (t==QEvent::ShortcutOverride && owner) {
            const auto* key=static_cast<QKeyEvent*>(event);
            auto* w=qobject_cast<QWidget*>(receiver);
            if (w && (w->window()==owner || owner->isAncestorOf(w))
                    && key->key()==Qt::Key_V && key->modifiers()==(Qt::ControlModifier|Qt::ShiftModifier)
                    && (MxInput::inEditor(QApplication::focusWidget())
                        || qobject_cast<QAbstractItemView*>(QApplication::focusWidget()))) {
                event->accept();
                return true;
            }
            if (key->key()==Qt::Key_Delete && !(key->modifiers() & ~Qt::KeypadModifier)
                    && w && (w->window()==owner || owner->isAncestorOf(w))) {
                // 阻止全窗几何删除抢走表格、树和编辑框的 Delete，实际按键仍交给焦点控件。
                if (!renderView(QApplication::focusWidget()) || key->isAutoRepeat()
                        || viewport || QApplication::activeModalWidget() || QApplication::activePopupWidget()
                        || QApplication::mouseButtons() || qApp->property("mxTrialPicking").toBool()) {
                    event->accept();
                    return true;
                }
            }
        }
        if ((t == QEvent::KeyPress || t == QEvent::ShortcutOverride) && owner
            && !QApplication::activeModalWidget() && !QApplication::activePopupWidget()) {
            auto* e = static_cast<QKeyEvent*>(event);
            auto* w = qobject_cast<QWidget*>(receiver);
            if (!w || w->window()!=owner || MxInput::inEditor(w)) return false;
            auto* v = renderView(receiver);
            if (!v && MxInput::inEditor(QApplication::focusWidget())) return false;
            const auto cmd = MxInput::lookup(e);
            const bool history = v && e->modifiers()==Qt::ControlModifier &&
                (e->key()==Qt::Key_Z || e->key()==Qt::Key_Y);
            const bool reservedFit = e->key()==Qt::Key_F && e->modifiers()==Qt::NoModifier;
            if (history) {
                const bool redo = e->key()==Qt::Key_Y;
                if (viewport || QApplication::overrideCursor() || qApp->property("mxTrialPicking").toBool()
                    || !canUndoTrialEdit(activeMeasurementModel(),redo)) return false;
                if (t==QEvent::KeyPress && !e->isAutoRepeat()) {
                    if (!undoTrialEdit(activeMeasurementModel(),redo)) return false;
                    if (auto* host=MechCommon::panelHostRef()) host->unEditInfoWindow();
                }
                e->accept();
                return true;
            }
            if (cmd!=MxInput::None || reservedFit) {
                const bool canvasOnly = cmd<=MxInput::Top || cmd==MxInput::Gizmo;
                if (canvasOnly && !v && !reservedFit) return false;
                if (!v && qobject_cast<QAbstractItemView*>(w) && !e->modifiers() &&
                    e->key()>=Qt::Key_A && e->key()<=Qt::Key_Z) return false;
                if (cmd>=MxInput::NewForce && (viewport || QApplication::overrideCursor() ||
                    qApp->property("mxTrialPicking").toBool())) return false;
                // 即使用户清除了 F，也不能让旧按键落到几何的特征去除命令。
                if (t==QEvent::KeyPress && cmd!=MxInput::None && (!canvasOnly || v) && !e->isAutoRepeat())
                    execute(cmd,v);
                e->accept();
                return true;
            }
        }
        if(mode==Mode::Default) return false;
        if(t==QEvent::ApplicationDeactivate || (viewport && (!input ||
           (t==QEvent::WindowDeactivate && viewport->window()==receiver) ||
           ((t==QEvent::Hide || t==QEvent::FocusOut || t==QEvent::UngrabMouse) &&
            (receiver==input.data() || receiver==viewport.data()))))) {
            cancel();
            return false;
        }
        if(t==QEvent::ContextMenu && rightRelease.isValid() && rightRelease.elapsed()<400 &&
           static_cast<QContextMenuEvent*>(event)->reason()==QContextMenuEvent::Mouse && menuView && menuView==renderView(receiver)) {
            rightRelease.invalidate();
            event->accept();
            return true;
        }
        const bool press=t==QEvent::MouseButtonPress || t==QEvent::MouseButtonDblClick;
        if(press && forwardingPress)return false;
        if(!press && t!=QEvent::MouseButtonRelease && (t!=QEvent::MouseMove || !viewport)) return false;
        auto* v=renderView(receiver);
        if(!v) return false;
        auto* e=static_cast<QMouseEvent*>(event);
        const auto button=e->button();
        const auto buttons=e->buttons();
        const auto pos=v->mapFromGlobal(e->globalPos());
        if(press && button==Qt::RightButton) rightRelease.invalidate();
        if(mode==Mode::MiddleChord && t==QEvent::MouseButtonDblClick &&
           button==Qt::MiddleButton && buttons==button) {
            cancel();viewport=v;input=static_cast<QWidget*>(receiver);
            first=button;action=Finish;orient(v,MxInput::Fit);return true;
        }
        if(action!=Idle && (!viewport || viewport!=v || (t==QEvent::MouseMove && buttons==Qt::NoButton) ||
                           (press && (!buttons.testFlag(first) || first==button)))) cancel();
        if(!viewport) {
            if(!press || buttons!=button || !v->getCameraController()) return false;
            const bool ctrl=e->modifiers().testFlag(Qt::ControlModifier);
            const bool shift=e->modifiers().testFlag(Qt::ShiftModifier);
            Drag op=Idle;
            if(button==Qt::MiddleButton) {
                op=Pan;
                if(mode==Mode::MiddleOrbit && !shift) op=Rotate;
                if(mode==Mode::Control && ctrl) op=Rotate;
                if((mode==Mode::MiddleOrbit || mode==Mode::RightOrbit) && ctrl) op=Zoom;
            } else if(mode==Mode::RightOrbit && button==Qt::RightButton && !e->modifiers()) op=Rotate;
            else if(mode==Mode::Control && e->modifiers()==Qt::ControlModifier && button==Qt::LeftButton) op=Zoom;
            else if(mode==Mode::Control && e->modifiers()==Qt::ControlModifier && button==Qt::RightButton) op=Pan;
            if(op==Idle) return false;
            tap=mode==Mode::MiddleChord && button==Qt::MiddleButton;
            viewport=v;
            input=static_cast<QWidget*>(receiver);
            if(button!=Qt::MiddleButton)pendingClick.reset(new QMouseEvent(*e));
            first=button;
            begin(op,pos);
            return true;
        }
        if(press)pendingClick.reset();
        if(press && action!=Finish && mode==Mode::MiddleChord && chord==Qt::NoButton &&
           (button==Qt::LeftButton || button==Qt::RightButton)) {
            tap=false;
            chord=button;
            begin(Rotate,pos);
        } else if(t==QEvent::MouseMove) {
            updateCamera(pos);
        } else if(t==QEvent::MouseButtonRelease) {
            // 快速拖动可能只收到按下和释放。先处理末段位移，再决定是否属于单击。
            if(button==first || button==chord)updateCamera(pos);
            if(button==first && pendingClick && !buttons && input.data()==receiver)return forwardClick(e);
            if(button==Qt::RightButton) {menuView=v;rightRelease.start();}
            if(button==first) {
                if(tap && !moved && action==Pan && (pos-start).manhattanLength()<=3)pivotAt(v,pos);
                tap=false;
                // 先放中键时，剩余按键的抬起仍属于导航，不能交给拾取器。
                action=Finish;
            } else if(button==chord && action!=Finish && buttons.testFlag(first)) {
                chord=Qt::NoButton;
                begin(!moved && (pos-start).manhattanLength()<=3 ? Zoom : Pan,pos);
            }
            if(!buttons) cancel();
        }
        return true;
    }
};
QPointer<NavigationFilter> filter;
}

ViewNavigation viewNavigation() {return filter ? filter->mode : Mode::Default;}
void setViewNavigation(ViewNavigation mode,bool remember) {
    if(!filter) {
        filter=new NavigationFilter(qApp);
        qApp->installEventFilter(filter);
    }
    filter->cancel();
    if(mode!=Mode::MiddleChord)previousMode=mode;
    filter->mode=mode;
    if(remember) {
        QSettings s(motionSettingsFilePath(),QSettings::IniFormat);
        s.setValue(key,int(mode));
        s.setValue(previousKey,int(previousMode));
    }
}
bool routeViewNavigation(QObject* target,QEvent* event) {
    return filter && filter->eventFilter(target,event);
}
void orientTrialView(mxr::CCSMRendWidget* view,bool zUp){if(view)orient(view,zUp?MxInput::IsoZ:MxInput::IsoY);}
namespace {
void addPreferences(QDialog* dialog)
{
    if (!dialog || dialog->findChild<QWidget*>("mxPrefKeyboardPage")) return;
    auto* tree = dialog->findChild<QTreeWidget*>("mxPrefNavTree");
    auto* stack = dialog->findChild<QStackedWidget*>("mxPrefStack");
    auto* resetAll = dialog->findChild<QPushButton*>("mxPrefResetAll");
    auto* resetPage = dialog->findChild<QPushButton*>("mxPrefResetPage");
    auto* apply = dialog->findChild<QPushButton*>("mxPrefApply");
    if (!tree || !stack || !apply || !resetAll || !resetPage) return;

    auto* group = new QTreeWidgetItem(QStringList{"交互"});
    tree->insertTopLevelItem(0, group);
    auto* mouse = new QTreeWidgetItem(group, QStringList{"鼠标操作"});
    auto* keys = new QTreeWidgetItem(group, QStringList{"快捷键"});
    mouse->setData(0,Qt::UserRole+1,"视口 旋转中心 中键组合 平移 缩放 导航 鼠标预设");
    keys->setData(0,Qt::UserRole+1,"键盘 按键 热键 快捷键设置 自定义");
    auto* page = new QWidget(stack);
    auto* mouseScroll = MxPreferences::mousePage(page);
    mouse->setData(0,Qt::UserRole,stack->addWidget(mouseScroll));
    auto* keyboard = new MxInput::KeyboardPage(stack);
    keys->setData(0,Qt::UserRole,stack->addWidget(keyboard));
    auto* box = new QVBoxLayout(page);
    box->setContentsMargins(4,2,4,2);
    box->setSpacing(8);
    auto* title = new QLabel("鼠标操作",page);
    title->setObjectName("mxPrefSectionTitle");
    box->addWidget(title);
    auto* row = new QFormLayout;
    row->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    row->setHorizontalSpacing(12);
    auto* combo = new QComboBox(page);
    combo->setObjectName("mxPrefNavPresetCombo");
    combo->setToolTip("切换三维视口的旋转、平移和缩放方式");
    combo->addItem("迈曦风格",int(Mode::Default));
    combo->addItem("中键旋转",int(Mode::MiddleOrbit));
    combo->addItem("右键旋转",int(Mode::RightOrbit));
    combo->addItem("组合键操作",int(Mode::Control));
    combo->addItem("中键组合操作",int(Mode::MiddleChord));
    row->addRow("鼠标预设",combo);
    box->addLayout(row);
    auto* table = new QTableWidget(6,2,page);
    table->setObjectName("mxPrefGestureTable");
    table->setHorizontalHeaderLabels({"视口操作","鼠标与按键"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setFocusPolicy(Qt::NoFocus);
    table->setWordWrap(false);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignVCenter|Qt::AlignLeft);
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
    box->addWidget(table,1);
    box->addStretch();
    const auto update = [=] {
        const Mode mode = Mode(combo->currentData().toInt());
        QString orbit = "左键拖动（沿用视口设置）";
        QString pan = "中键拖动";
        QString zoom = "滚轮";
        if (mode == Mode::MiddleOrbit) {
            orbit = "中键拖动";
            pan = "Shift + 中键拖动";
            zoom = "滚轮或 Ctrl + 中键拖动";
        } else if (mode == Mode::RightOrbit) {
            orbit = "右键拖动";
            zoom = "滚轮或 Ctrl + 中键拖动";
        } else if (mode == Mode::Control) {
            orbit = "Ctrl + 中键拖动";
            pan = "中键拖动或 Ctrl + 右键拖动";
            zoom = "滚轮或 Ctrl + 左键拖动";
        } else if (mode == Mode::MiddleChord) {
            orbit = "按住中键，再按住左键或右键拖动";
            zoom = "按住中键，轻点左键或右键后上下拖动，或滚轮";
        }
        const auto set = [=](int i, const QString& action, const QString& text) {
            table->setItem(i,0,new QTableWidgetItem(action));
            auto* item = new QTableWidgetItem(text);
            item->setToolTip(text);
            table->setItem(i,1,item);
        };
        set(0,"旋转",orbit);
        set(1,"平移",pan);
        set(2,"缩放",zoom);
        if (mode == Mode::MiddleChord) {
            set(3,"旋转中心","中键单击几何表面");
            set(4,"适应窗口","双击中键");
            set(5,"结束组合操作","松开中键");
        } else {
            set(3,"点选","Ctrl + 左键增选，Ctrl + 右键减选");
            set(4,"框选","Shift + 左键增选，Shift + 右键减选");
            set(5,"快捷菜单","单击右键");
        }
    };
    QObject::connect(combo,qOverload<int>(&QComboBox::currentIndexChanged),dialog,update);
    const auto reload = [=] {
        combo->setCurrentIndex(combo->findData(int(viewNavigation())));
        keyboard->load(MxInput::profile());
        update();
    };
    reload();
    tree->expandItem(group);
    tree->setCurrentItem(mouse);
    QObject::connect(resetPage,&QPushButton::clicked,dialog,[=] {
        if (stack->currentWidget()==mouseScroll) combo->setCurrentIndex(0);
        else if (stack->currentWidget()==keyboard) keyboard->load(MxInput::Profile{});
    });
    QObject::connect(resetAll,&QPushButton::clicked,dialog,[=] {
        combo->setCurrentIndex(0);
        keyboard->load(MxInput::Profile{});
    });
    QObject::connect(apply,&QPushButton::clicked,dialog,[=] {
        keyboard->apply();
        setViewNavigation(Mode(combo->currentData().toInt()),true);
        QSettings s(motionSettingsFilePath(),QSettings::IniFormat);
        MxInput::profile().save(s);
    });
    // 宿主会复用同一个对话框，每次打开都以当前已应用的方案为准。
    new MxPreferences::OnShow(dialog,reload);
}
} // namespace

void installViewNavigation(QWidget* window)
{
    if (!window) return;
    QSettings saved(motionSettingsFilePath(),QSettings::IniFormat);
    const int index = saved.value(key,0).toInt();
    const int fallback = saved.value(previousKey,0).toInt();
    previousMode = fallback > int(Mode::MiddleChord) && fallback <= int(Mode::Control)
        ? Mode(fallback) : Mode::Default;
    MxInput::profile().read(saved);
    setViewNavigation(index >= 0 && index <= int(Mode::Control) ? Mode(index) : Mode::Default);
    filter->owner = window->window();
    filter->owner->setProperty("mxViewportOwnsFitKey",true);
    addPreferences(window->findChild<QDialog*>("mxPreferencesDialog"));
}
} // namespace MxMotionExt
