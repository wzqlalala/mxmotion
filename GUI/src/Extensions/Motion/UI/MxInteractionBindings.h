#pragma once
#pragma execution_character_set("utf-8")

#include <QApplication>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QKeyEvent>
#include <QKeySequence>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTextEdit>
#include <QVector>

// 方案独立于鼠标枚举。持久化使用稳定命令名，显示顺序和翻译可独立调整。
namespace MxInput {
enum Command { Fit, IsoY, IsoZ, Front, Right, Top, ToggleTree, NewForce,
               ToggleMouse, Place, Mate, Gizmo, Count, None = -1 };
enum Scheme { Standard, NoLetters, Custom };
struct Spec { const char* id; const char* title; const char* key; };
inline const Spec& spec(int index)
{
    static const Spec specs[] = {
        {"fit",       "适应窗口",          "F"},
        {"isoY",      "等轴测（Y 向上）",  "Home"},
        {"isoZ",      "等轴测（Z 向上）",  "Ctrl+Home"},
        {"front",     "前视图",           "Ctrl+1"},
        {"right",     "右视图",           "Ctrl+2"},
        {"top",       "俯视图",           "Ctrl+3"},
        {"modelTree", "显示或隐藏模型树",   "F3"},
        {"force",     "自定义力",          "Ctrl+Alt+F"},
        {"mouse",     "切换中键组合操作",   "Ctrl+Alt+M"},
        {"place",     "精确移动",          "Ctrl+Alt+T"},
        {"mate",      "装配配合",          "Ctrl+Alt+A"},
        {"gizmo",     "移动与旋转",        "W"}
    };
    static_assert(sizeof(specs)/sizeof(*specs) == Count, "命令表缺项");
    return specs[index];
}

inline QString display(int value) {
    return value ? QKeySequence(value).toString(QKeySequence::NativeText) : QString();
}
inline int fromText(const QString& text) {
    const auto seq = QKeySequence::fromString(text, QKeySequence::PortableText);
    return seq.count() == 1 ? int(seq[0]) : 0;
}
inline int eventKey(const QKeyEvent* e) {
    return e->key() | int(e->modifiers());
}
inline bool inEditor(QWidget* w)
{
    for (; w; w = w->parentWidget()) {
        if (qobject_cast<QLineEdit*>(w) || qobject_cast<QPlainTextEdit*>(w)
            || qobject_cast<QTextEdit*>(w) || qobject_cast<QAbstractSpinBox*>(w)
            || qobject_cast<QKeySequenceEdit*>(w) || qobject_cast<QComboBox*>(w)) return true;
        if (w->isWindow()) break;
    }
    return false;
}
using Keys = QVector<int>;
inline const Keys& standard()
{
    static const Keys values = []{
        Keys list;
        for (int i = 0; i < Count; ++i) list << fromText(QString::fromLatin1(spec(i).key));
        return list;
    }();
    return values;
}
inline const Keys& noLetters()
{
    static const Keys values = []{
        Keys list = standard();
        list[Fit] = list[Gizmo] = 0;
        return list;
    }();
    return values;
}

// 仅允许能在两个工作台稳定分发的单次按键，保留编辑、弹窗和系统导航按键。
inline QString conflict(const Keys& list, int row, int value)
{
    if (!value) return {};
    const int k = value & ~int(Qt::KeyboardModifierMask);
    const int m = value & int(Qt::KeyboardModifierMask);
    for (int i = 0; i < list.size(); ++i)
        if (i != row && list[i] == value)
            return QStringLiteral("%1 已分配给“%2”").arg(display(value), QString::fromUtf8(spec(i).title));
    if (k == Qt::Key_F2 || k == Qt::Key_F9 || k == Qt::Key_F1 ||
        (k == Qt::Key_F4 && (m & (Qt::AltModifier | Qt::ControlModifier))) ||
        (k == Qt::Key_F && !m && row != Fit) ||
        (m == Qt::ControlModifier && QStringLiteral("ACDNOPQRSVWXYZ").contains(QChar(k))) ||
        (m == (Qt::ControlModifier | Qt::ShiftModifier) && QStringLiteral("ASVZ").contains(QChar(k))))
        return QStringLiteral("%1 是保留快捷键").arg(display(value));
    if ((m & ~(Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier)) ||
        !((k >= Qt::Key_A && k <= Qt::Key_Z) || (k >= Qt::Key_F1 && k <= Qt::Key_F12) ||
          (k >= Qt::Key_0 && k <= Qt::Key_9 && (m & (Qt::ControlModifier | Qt::AltModifier))) ||
          (k == Qt::Key_Home && row <= Top)))
        return QStringLiteral("请使用字母、功能键或带 Ctrl、Alt 的数字键");
    return {};
}

struct Profile {
    Scheme scheme = Standard;
    Keys custom = standard();
    const Keys& keys() const { return scheme == Standard ? standard() : scheme == NoLetters ? noLetters() : custom; }
    void read(QSettings& s) {
        s.beginGroup(QStringLiteral("inputShortcuts"));
        const QString id = s.value(QStringLiteral("scheme")).toString();
        scheme = id == "custom" ? Custom : id == "noLetters" ? NoLetters : Standard;
        custom = standard();
        for (int i = 0; i < Count; ++i) {
            const auto name = QString::fromLatin1(spec(i).id);
            if (!s.contains(name)) continue;
            const auto value = s.value(name).toString();
            custom[i] = fromText(value);
            if (!value.isEmpty() && !custom[i]) custom[i] = standard()[i];
        }
        s.endGroup();
        // 外部修改或旧版配置不能意外触发另一条命令。相互冲突时只保留第一项。
        Keys valid(Count, 0);
        for (int i = 0; i < Count; ++i) {
            if (conflict(valid, i, custom[i]).isEmpty()) valid[i] = custom[i];
        }
        custom = valid;
    }
    void save(QSettings& s) const {
        s.beginGroup(QStringLiteral("inputShortcuts"));
        s.setValue(QStringLiteral("scheme"), scheme == Standard ? "standard" : scheme == NoLetters ? "noLetters" : "custom");
        for (int i = 0; i < Count; ++i)
            s.setValue(QString::fromLatin1(spec(i).id), QKeySequence(custom[i]).toString(QKeySequence::PortableText));
        s.endGroup();
    }
};

inline Profile& profile() { static Profile settings; return settings; }
inline Command lookup(const QKeyEvent* e)
{
    const int k = eventKey(e);
    if (!k) return None;
    return static_cast<Command>(profile().keys().indexOf(k));
}

} // namespace MxInput
