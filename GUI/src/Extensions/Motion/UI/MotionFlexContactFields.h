#pragma once
#include <QComboBox>
#include <QStandardItemModel>
#include <QScrollArea>
#include <QTimer>

namespace MxMotionUi {

inline void initSurfaceSampling(QComboBox* box)
{
    box->setObjectName(QStringLiteral("MotionFlexSampling"));
    box->addItem(QStringLiteral("双侧均分"), QStringLiteral("Balanced"));
    box->addItem(QStringLiteral("仅动作体"), QStringLiteral("Action"));
    box->addItem(QStringLiteral("仅基本体"), QStringLiteral("Base"));
    box->setToolTip(QStringLiteral("在所选表面的顶点和三角形重心检查压入。双侧均分时每侧权重为一半。\n"
                                  "两物体始终相互受力。改变采样侧或网格密度后请复核等效刚度。"));
    box->setItemData(0, QStringLiteral("两侧均采样，每个采样点按一半权重计算。"), Qt::ToolTipRole);
    box->setItemData(1, QStringLiteral("在动作体上取点，检测与基本体表面的接触。"), Qt::ToolTipRole);
    box->setItemData(2, QStringLiteral("在基本体上取点，检测与动作体表面的接触。"), Qt::ToolTipRole);
}

inline QString contactBodiesTitle(bool action, bool base)
{
    if (action && base) return QStringLiteral("接触对象（柔柔）");
    if (action) return QStringLiteral("接触对象（动作体柔性）");
    if (base) return QStringLiteral("接触对象（基本体柔性）");
    return QStringLiteral("接触对象");
}

inline void updateSurfaceMode(QComboBox* box, bool flexible)
{
    if (auto* model = qobject_cast<QStandardItemModel*>(box->model()))
        if (auto* hull = model->item(2)) hull->setEnabled(!flexible);
    box->setToolTip(flexible
        ? QStringLiteral("柔性侧采用变形后的网格外表面，刚性侧采用实际三角面网格。两侧均需封闭。")
        : QStringLiteral("自动匹配根据零件外形选择接触几何。精确曲面网格保留凹面，仅凸包会填平凹槽。"));
}

// 输入框的光标区域小于完整控件。展开时为末行及单位标签留出可见空间。
inline void revealContactEditor(QWidget* editor)
{
    QTimer::singleShot(0, editor, [editor] {
        if (!editor->isVisible()) return;
        for (auto* p = editor->parentWidget(); p; p = p->parentWidget()) {
            auto* area = qobject_cast<QScrollArea*>(p);
            if (!area || !area->widget()) continue;
            const QPoint center = editor->mapTo(area->widget(), editor->rect().center());
            area->ensureVisible(center.x(), center.y(), 4, editor->height()/2 + 6);
        }
    });
}

inline QString contactStiffnessUnit(double exponent)
{
    return exponent == 1.0 ? QStringLiteral("N/mm") : QStringLiteral("N/mmⁿ");
}

inline void describeContactLaw(QWidget* stiffness, QWidget* exponent, QWidget* depth,
                               QWidget* transition, QWidget* sliding)
{
    stiffness->setObjectName(QStringLiteral("MotionContactStiffness"));
    exponent->setObjectName(QStringLiteral("MotionContactExponent"));
    transition->setObjectName(QStringLiteral("MotionContactTransitionSpeed"));
    sliding->setObjectName(QStringLiteral("MotionContactSlidingSpeed"));
    stiffness->setToolTip(QStringLiteral("弹力为 K·δⁿ，压入量 δ 用 mm 表示。柔性接触的 K 为单个采样点的刚度系数。"));
    exponent->setToolTip(QStringLiteral("法向弹力指数 n 须大于零。线性接触取 1。"));
    depth->setToolTip(QStringLiteral("阻尼从首次接触开始平滑增加，到此压入深度时达到设定值。"));
    transition->setToolTip(QStringLiteral("柔性接触在此速度附近平滑过渡到滑动状态，取正值。"));
    sliding->setToolTip(QStringLiteral("柔性接触中摩擦系数由静摩擦向动摩擦衰减的特征速度，取正值。"));
}

} // namespace MxMotionUi
