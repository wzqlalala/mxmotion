#pragma once

#include "MotionUiHelpers.h"
#include "mFoldSection.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QListWidget>
#include <QScrollBar>
#include <QStylePainter>
#include <QStyledItemDelegate>
#include <QWheelEvent>
#include <QSet>
#include <QSignalBlocker>
#include <QVector>
#include <algorithm>
#include <functional>
#include <utility>

namespace MxMotionUi
{
    // 下拉框只筛选通道。最终取数仍使用原始通道索引，中文标签和排序不参与寻址。
    struct CurveChoice
    {
        QString variable;
        QString label;
        QString component;
        QString unit;
        int channel = -1;
    };

    // 宿主已有滚动区。让表单的最小高度随展收、条件行和字号上传，避免各组均分视口高度。
    inline void configureCurveLayout(QLayout* layout)
    {
        layout->setSizeConstraint(QLayout::SetMinimumSize);
        for (int i = 0; i < layout->count(); ++i) {
            if (auto* fold = qobject_cast<MechMainWindow::FoldSection*>(layout->itemAt(i)->widget()))
                fold->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
    }

    // 优先保留对象编号和物理量分量。部件全名、单位等完整文本仍在候选和提示中。
    inline QString curveDisplayText(QString text, const QFontMetrics& metrics, int width)
    {
        if (metrics.horizontalAdvance(text) <= width)
            return text;
        const int start = text.indexOf(QStringLiteral(" ["));
        const int end = text.indexOf(']', start + 2);
        if (start > 0 && end > start)
            text.remove(start, end - start + 1);
        const QString sep = QStringLiteral(" · ");
        if (text.count(sep) == 2 && metrics.horizontalAdvance(text) > width)
            text.truncate(text.lastIndexOf(sep));
        return metrics.elidedText(text, Qt::ElideMiddle, width);
    }

    // 下拉框沿用参数栏样式；长对象名和结果通道保留首尾，展开时允许看清物理量与分量。
    class CurveOptionDelegate final : public QStyledItemDelegate
    {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex& index) const override
        {
            QSize s = QStyledItemDelegate::sizeHint(opt, index);
            s.setHeight(qMax(s.height(), MxFunctions::UiMetrics::controlHeight() - 3));
            return s;
        }
    };

    class CurveCombo final : public QComboBox
    {
    public:
        explicit CurveCombo(QWidget* parent) : QComboBox(parent)
        {
            MxMotionExt::makeComboCompactShrinkable(this, 4);
            setSizeAdjustPolicy(AdjustToMinimumContentsLengthWithIcon);
            setMaxVisibleItems(8);
            // 菜单式弹出会忽略行数上限，大模型下需使用可滚动列表。
            setStyleSheet(styleSheet() + QStringLiteral(" QComboBox { combobox-popup: 0; }"));
            setItemDelegate(new CurveOptionDelegate(this));
            setFocusPolicy(Qt::StrongFocus);
        }

        void showPopup() override
        {
            const auto metrics = fontMetrics();
            const int padding = MxFunctions::UiMetrics::controlHeight() +
                (count() > maxVisibleItems() ? view()->verticalScrollBar()->sizeHint().width() : 0);
            const int limit = metrics.averageCharWidth() * 80;
            int desired = width();
            for (int i = 0; i < count() && desired < limit; ++i)
                desired = qMax(desired, metrics.horizontalAdvance(itemText(i)) + padding);
            view()->setMinimumWidth(qMin(limit, desired));
            QComboBox::showPopup();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QStyleOptionComboBox opt;
            initStyleOption(&opt);
            const auto field = style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, this);
            opt.currentText = curveDisplayText(opt.currentText, fontMetrics(), qMax(0, field.width() - 4));
            QStylePainter painter(this);
            painter.drawComplexControl(QStyle::CC_ComboBox, opt);
            painter.drawControl(QStyle::CE_ComboBoxLabel, opt);
        }

        void wheelEvent(QWheelEvent* event) override
        {
            if (hasFocus())
                QComboBox::wheelEvent(event);
            else
                event->ignore();
        }
    };

    // 行部件已有自己的边距，不能再套列表文字的内缩矩形。
    class CurveListDelegate final : public QStyledItemDelegate
    {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex&) const override
        {
            editor->setGeometry(option.rect);
        }
    };

    class CurveRowLabel final : public QLabel
    {
    public:
        CurveRowLabel(const QString& title, QWidget* parent) : QLabel(title, parent)
        {
            setObjectName(QStringLiteral("motionCurveRowTitle"));
            setTextFormat(Qt::PlainText);
            setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            setToolTip(title);
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setPen(palette().color(foregroundRole()));
            painter.drawText(contentsRect(), alignment() | Qt::TextSingleLine,
                             curveDisplayText(text(), fontMetrics(), contentsRect().width()));
        }
    };

    inline void resizeCurveList(QListWidget* list)
    {
        // 至多展开四行，其余在列表内滚动。不为少量曲线保留空行。
        int height = 2 * list->frameWidth();
        for (int i = 0; i < qMin(4, list->count()); ++i)
            height += list->item(i)->sizeHint().height();
        list->setFixedHeight(qMax(MxFunctions::UiMetrics::controlHeight(), height));
    }

    inline QComboBox* addCurveCombo(MechMainWindow::FoldSection* section,
                                    const QString& label, const QString& name, PanelLabel* caption = nullptr)
    {
        auto* combo = new CurveCombo(section);
        combo->setObjectName(name);
        combo->setAccessibleName(label);
        if (!caption)
            caption = new PanelLabel(label + QLatin1Char(':'));
        caption->setBuddy(combo);
        section->addRow(caption, combo);
        return combo;
    }

    class MotionCurveSelector final : public QObject
    {
    public:
        explicit MotionCurveSelector(MechMainWindow::FoldSection* section)
            : QObject(section), m_section(section),
              m_category(addCurveCombo(section, QStringLiteral("类别"), QStringLiteral("motionCurveCategoryCombo"))),
              m_variable(addCurveCombo(section, QStringLiteral("物理量"), QStringLiteral("motionCurveVariableCombo"))),
              m_componentLabel(new PanelLabel(QStringLiteral("分量:"))),
              m_component(addCurveCombo(section, QStringLiteral("分量"), QStringLiteral("motionCurveComponentCombo"), m_componentLabel))
        {
            connect(m_category, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
                fillVariables();
                notifyChange();
            });
            connect(m_variable, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
                fillComponents();
                notifyChange();
            });
            connect(m_component, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
                notifyChange();
            });
        }

        std::function<void()> onChanged;

        int channel() const
        {
            return m_component->currentIndex() < 0 ? -1 : m_component->currentData().toInt();
        }

        // 重建和还原期间不触发用户编辑回调。对象切换时优先保留同量、同单位、同方向。
        void setChoices(QVector<CurveChoice> choices, int preferredChannel = -1,
                        const QString& emptyText = QStringLiteral("无可用物理量"))
        {
            const QSignalBlocker block(m_category);
            m_choices = std::move(choices);
            m_category->clear();
            m_joint = false;
            m_stroke = false;
            QSet<QPair<QString, QString>> variables;
            for (const auto& c : m_choices) {
                variables.insert({c.variable, c.unit});
                if (c.variable == QLatin1String("PositionJ"))
                    m_joint = true;
                if (c.variable == QLatin1String("Stroke"))
                    m_stroke = true;
            }
            if (variables.size() > m_variable->maxVisibleItems()) {
                for (const auto& c : m_choices) {
                    const QString group = category(c.variable);
                    if (m_category->findText(group) < 0)
                        m_category->addItem(group);
                }
            }
            m_section->setRowVisible(m_category, m_category->count() > 1);
            m_category->setEnabled(m_category->count() > 1);
            if (m_choices.isEmpty()) {
                fillVariables();
                const QSignalBlocker blockVariable(m_variable);
                m_variable->addItem(emptyText);
                m_variable->setToolTip(emptyText);
                return;
            }
            for (const auto& c : m_choices) {
                if (c.channel == preferredChannel || (preferredChannel < 0 && sameVariable(c))) {
                    if (m_category->count() > 1)
                        m_category->setCurrentText(category(c.variable));
                    fillVariables(&c, preferredChannel);
                    return;
                }
            }
            fillVariables();
        }

        void selectChannel(int index)
        {
            for (const auto& c : m_choices) {
                if (c.channel != index)
                    continue;
                const QSignalBlocker block(m_category);
                if (m_category->count() > 1)
                    m_category->setCurrentText(category(c.variable));
                fillVariables(&c, index);
                return;
            }
        }

    private:
        QString category(const QString& key) const
        {
            static const QSet<QString> motion{
                "Position", "Displacement", "Velocity", "Acceleration", "Rotation", "AngularVelocity", "AngularAcceleration"};
            static const QSet<QString> derived{"Pos", "Disp", "Vel", "Acc", "AngVel", "MarkerPos",
                                               "MarkerDisp", "MarkerVel", "MarkerAcc", "JointCoord", "JointSpeed"};
            if (m_stroke && (key == "Stroke" || key == "StrokeChange" || key == "Velocity" || key == "Force"))
                return QStringLiteral("行程与推力");
            if (key == "AxisDisplacement" || key == "AxisVelocity" || key == "AxisForce")
                return QStringLiteral("沿副轴");
            if (key.endsWith("Current") || key.endsWith("Voltage") || key == "BackEmf" || key == "ModulationIndex")
                return QStringLiteral("电气");
            if (key == "ControlSignal")
                return QStringLiteral("控制信号");
            if (motion.contains(key))
                return m_joint ? QStringLiteral("I 端运动") : QStringLiteral("运动");
            if (key.endsWith('J') && motion.contains(key.chopped(1)))
                return QStringLiteral("J 端运动");
            if (derived.contains(key)) return QStringLiteral("按帧计算");
            if (m_joint && (key == "ReactionForce" || key == "ReactionTorque"))
                return QStringLiteral("基本体受力");
            if (m_joint && (key.startsWith("JointReaction") || key.endsWith("_J")))
                return QStringLiteral("动作体受力");
            if (key.contains("Reaction") || key.startsWith("Friction") || key == "RadialLoad")
                return QStringLiteral("约束载荷");
            if (key.startsWith("Imposed") || key.startsWith("Actuation") || key.startsWith("Effort"))
                return QStringLiteral("驱动");
            if (key == "Coordinate" || key == "Rate" || key == "CoordinateAcceleration" || key == "SwingAngle")
                return QStringLiteral("相对运动");
            if (key.endsWith("Power") || key.endsWith("Energy") || key.endsWith("Loss"))
                return QStringLiteral("功率与能量");
            if (key.startsWith("Stress") || key.endsWith("Stress")) return QStringLiteral("应力");
            if (key.startsWith("Strain") || key.endsWith("Strain")) return QStringLiteral("应变");
            if (key.contains("Pressure") || key.contains("Flow") || key.contains("Volume"))
                return QStringLiteral("液压");
            return QStringLiteral("其他");
        }

        QString quantityName(const CurveChoice& c) const
        {
            if (!m_joint || m_category->count() < 2)
                return c.label;
            if (c.variable == "ReactionForce" || c.variable == "ReactionForce_J") return QStringLiteral("全局反力");
            if (c.variable == "ReactionTorque" || c.variable == "ReactionTorque_J") return QStringLiteral("全局反力矩");
            if (c.variable == "JointReactionForce") return QStringLiteral("副系反力");
            if (c.variable == "JointReactionTorque") return QStringLiteral("副系反力矩");
            if (c.label.startsWith("I 端") || c.label.startsWith("J 端"))
                return c.label.mid(3);
            return c.label;
        }

        bool sameVariable(const CurveChoice& c) const
        {
            return m_variable->currentData().toString() == c.variable
                && m_variable->currentData(UnitRole).toString() == c.unit;
        }

        void fillVariables(const CurveChoice* target = nullptr, int preferredChannel = -1)
        {
            const QSignalBlocker block(m_variable);
            const QString previous = m_variable->currentData().toString();
            m_variable->clear();
            QSet<QPair<QString, QString>> seen;
            for (const auto& c : m_choices) {
                if (m_category->count() > 1 && category(c.variable) != m_category->currentText())
                    continue;
                const auto key = qMakePair(c.variable, c.unit);
                if (seen.contains(key))
                    continue;
                seen.insert(key);
                QString text = quantityName(c);
                QString fullLabel = c.label;
                QString caption = QStringLiteral("分量:");
                if (!c.unit.isEmpty()) {
                    const QString suffix = QStringLiteral(" (%1)").arg(c.unit);
                    fullLabel += suffix;
                    // 多个单位下有同一变量时，候选本身也必须能区分。
                    const bool multiUnit = std::any_of(m_choices.cbegin(), m_choices.cend(), [&](const CurveChoice& other) {
                        return c.variable == other.variable && c.unit != other.unit;
                    });
                    const QString withUnit = QStringLiteral("分量%1:").arg(suffix);
                    if (!c.component.isEmpty() && !multiUnit &&
                        m_componentLabel->fontMetrics().horizontalAdvance(withUnit) <= m_componentLabel->width())
                        caption = withUnit;
                    else
                        text += suffix;
                }
                const int i = m_variable->count();
                m_variable->addItem(text, c.variable);
                m_variable->setItemData(i, c.unit, UnitRole);
                m_variable->setItemData(i, fullLabel, Qt::ToolTipRole);
                m_variable->setItemData(i, caption, CaptionRole);
                // 切换 I/J 端时保留对应的物理量。
                if (target ? (c.variable == target->variable && c.unit == target->unit)
                           : (m_joint && (previous == c.variable + 'J' || c.variable == previous + 'J')))
                    m_variable->setCurrentIndex(i);
            }
            m_variable->setEnabled(m_variable->count() > 1);
            m_category->setToolTip(m_category->currentText());
            fillComponents(preferredChannel);
        }

        void fillComponents(int preferredChannel = -1)
        {
            const QSignalBlocker block(m_component);
            const QString previous = m_component->currentText();
            m_component->clear();
            m_variable->setToolTip(m_variable->currentData(Qt::ToolTipRole).toString());
            m_componentLabel->setText(m_variable->currentData(CaptionRole).toString());
            for (const auto& c : m_choices) {
                if (!sameVariable(c))
                    continue;
                const int i = m_component->count();
                m_component->addItem(c.component, c.channel);
                m_component->setItemData(i, m_variable->toolTip() + QLatin1Char(' ') + c.component, Qt::ToolTipRole);
                if (preferredChannel >= 0 ? c.channel == preferredChannel : c.component == previous)
                    m_component->setCurrentIndex(i);
            }
            m_component->setEnabled(m_component->count() > 1);
            m_component->setToolTip(m_component->currentData(Qt::ToolTipRole).toString());
            m_section->setRowVisible(m_component, !m_component->currentText().isEmpty());
        }

        void notifyChange()
        {
            m_component->setToolTip(m_component->currentData(Qt::ToolTipRole).toString());
            if (onChanged)
                onChanged();
        }

        static constexpr int UnitRole = Qt::UserRole + 1;
        static constexpr int CaptionRole = Qt::UserRole + 2;
        MechMainWindow::FoldSection* m_section;
        QComboBox* m_category;
        QComboBox* m_variable;
        PanelLabel* m_componentLabel;
        QComboBox* m_component;
        QVector<CurveChoice> m_choices;
        bool m_joint = false;
        bool m_stroke = false;
    };
}
