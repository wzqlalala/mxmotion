#pragma once

#include <QLineEdit>
#include <QLocale>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QLabel>
#include <QResizeEvent>
#include <QValidator>
#include <QToolTip>
#include <QTimer>
#include <QVariant>
#include <cmath>
#include <limits>
#include <functional>

namespace MxFunctions {

class mCalcLineEdit : public QLineEdit
{
    Q_OBJECT
public:
    enum class CalcMode { Standard, NonNegative, NoEmptyAndPositive };
    using UnitParser = std::function<bool(const QString&, const QString&, double&, QString&)>;
    static void setPhysicalUnitParser(UnitParser parser) { unitParser() = std::move(parser); }
    explicit mCalcLineEdit(QWidget* parent = nullptr) : mCalcLineEdit(CalcMode::Standard, parent) {}
    explicit mCalcLineEdit(CalcMode mode, QWidget* parent = nullptr)
        : QLineEdit(parent), m_mode(mode), m_unit(new QLabel(this))
    {
        m_unit->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_unit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_unit->hide();
        class ExpressionValidator final : public QValidator {
        public:
            explicit ExpressionValidator(mCalcLineEdit* owner) : QValidator(owner), m_owner(owner) {}
            State validate(QString& input, int&) const override
            {
                double value = 0;
                return m_owner->evaluate(input, value) ? Acceptable : Intermediate;
            }
        private:
            mCalcLineEdit* m_owner;
        };
        setValidator(new ExpressionValidator(this));
        auto* delay=new QTimer(this);
        delay->setSingleShot(true);delay->setInterval(360);
        connect(this,&QLineEdit::textEdited,this,[this,delay]{
            if(hasFocus() && !m_unit->text().isEmpty()) delay->start();
        });
        connect(delay,&QTimer::timeout,this,[this]{
            if(!hasFocus() || !isVisible() || text().trimmed().isEmpty()) return;
            const auto message=property("mxPhysicalHint").toString();
            if(!message.isEmpty()) QToolTip::showText(mapToGlobal(QPoint(0,height()+2)),message,this,rect(),4500);
        });
        connect(this,&QLineEdit::textChanged,this,&mCalcLineEdit::updateInputHint);
        // 编辑完成时先统一换算，后接入的属性栏槽函数读取已换算的数据。
        connect(this, &QLineEdit::editingFinished, this, [this,delay] {
            delay->stop();
            double value = 0;
            if ((isModified() || QLineEdit::text()!=m_displayValue) && evaluate(QLineEdit::text(), value)) {
                m_expression = QString::number(value, 'g', QLocale::FloatingPointShortest);
                m_displayValue = QString::number(value, 'g', 10);
                setText(m_displayValue);
                setCursorPosition(0);
            }
        });
    }
private:
    void updateInputHint(const QString& input) {
            if (!unitParser() || m_unit->text().isEmpty()) return;
            double value = 0;
            QString reason;
            const bool ok = evaluate(input, value, &reason);
            if (!ok && !m_invalid) {
                m_previousTip = toolTip();
                m_normalPalette = palette();
            }
            if (!ok) {
                auto p = m_normalPalette;
                p.setColor(QPalette::Text, QColor(197, 51, 44));
                setPalette(p);
                setToolTip(reason.isEmpty() ? QStringLiteral("数值超出允许范围或表达式有误") : reason);
            } else if (m_invalid) {
                setPalette(m_normalPalette);
                setToolTip(m_previousTip);
            }
            m_invalid = !ok;
            QString hint;
            if(!ok) hint=toolTip();
            else {
                double plain=0;
                if(!calculate(input,plain)) hint=QString("换算结果   %1 %2").arg(value,0,'g',12)
                    .arg(m_unit->text()=="1"?"（无量纲）":m_unit->text());
            }
            setProperty("mxPhysicalHint",hint);
    }
public:
    mCalcLineEdit(const QString& expression, CalcMode mode = CalcMode::Standard, QWidget* parent = nullptr)
        : mCalcLineEdit(mode, parent) { setExpression(expression); }
    mCalcLineEdit(const QString& expression, QWidget* parent)
        : mCalcLineEdit(expression, CalcMode::Standard, parent) {}
    void setExpression(const QString& expression)
    {
        m_expression = expression;
        double value = 0;
        m_displayValue = evaluate(expression, value) ? QString::number(value, 'g', 10) : expression;
        setText(m_displayValue);
        setCursorPosition(0);
    }
    QString expression() const { return m_expression; }
    QString getExpression() const { return m_expression; }
    void setUnit(const QString& text) {
        if(m_unit->text()==text) return;
        m_unit->setText(text);
        m_unit->setVisible(!text.isEmpty() && text!="1");
        layoutUnit();
        if(text.isEmpty() && m_invalid) {
            setPalette(m_normalPalette);setToolTip(m_previousTip);m_invalid=false;
        }
        if(!this->text().isEmpty()) updateInputHint(this->text());
    }
    void setRange(double minimum, double maximum) { m_minimum = minimum; m_maximum = maximum; }
    void setMinimum(double value) { m_minimum = value; }
    void setMaximum(double value) { m_maximum = value; }
    void setNonNegative(bool enabled) { m_mode = enabled ? CalcMode::NonNegative : CalcMode::Standard; }
    double value() const {
        double result = 0;
        // 编辑尚未通过校验时，联动面板仍读取上一次有效值，不能把错误输入变为零。
        if ((isModified() || QLineEdit::text()!=m_displayValue) && evaluate(QLineEdit::text(), result)) return result;
        if (!m_expression.isEmpty() && evaluate(m_expression, result)) return result;
        return evaluate(QLineEdit::text(), result) ? result : 0;
    }
    void setValue(double value) { setExpression(QString::number(value, 'g', QLocale::FloatingPointShortest)); }
    bool isValid() const { double value = 0; return evaluate(QLineEdit::text(), value); }
    static bool calculate(const QString& input, double& result)
    {
        struct Parser {
            const QString& text; int at = 0; int depth = 0; bool ok = true;
            void spaces() { while (at < text.size() && text[at].isSpace()) ++at; }
            bool take(QChar c) { spaces(); if (at < text.size() && text[at] == c) { ++at; return true; } return false; }
            double sum() { double a = product(); for (;;) { if (take('+')) a += product(); else if (take('-')) a -= product(); else return a; } }
            double product() { double a = unary(); for (;;) { if (take('*')) a *= unary(); else if (take('/')) { const double b = unary(); if (b == 0) ok = false; a /= b; } else return a; } }
            double unary() { if (++depth > 64) { ok = false; --depth; return 0; } double a; if (take('+')) a = unary(); else if (take('-')) a = -unary(); else { a = atom(); if (take('^')) a = std::pow(a, unary()); } --depth; return a; }
            double atom()
            {
                if (take('(')) { const double a = sum(); if (!take(')')) ok = false; return a; }
                spaces(); const int start = at;
                if (at < text.size() && text[at].isLetter()) {
                    while (at < text.size() && text[at].isLetterOrNumber()) ++at;
                    const QString name = text.mid(start, at - start).toLower();
                    if (name == "pi") return std::acos(-1.0);
                    if (name == "e") return std::exp(1.0);
                    if (!take('(')) { ok = false; return 0; }
                    const double a = sum(); if (!take(')')) ok = false;
                    if (name == "sqrt") return std::sqrt(a);
                    if (name == "sin") return std::sin(a);
                    if (name == "cos") return std::cos(a);
                    if (name == "tan") return std::tan(a);
                    if (name == "abs") return std::abs(a);
                    if (name == "exp") return std::exp(a);
                    if (name == "log" || name == "ln") return std::log(a);
                    if (name == "log10") return std::log10(a);
                    ok = false; return 0;
                }
                while (at < text.size() && (text[at].isDigit() || text[at] == '.')) ++at;
                if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
                    ++at; if (at < text.size() && (text[at] == '+' || text[at] == '-')) ++at;
                    while (at < text.size() && text[at].isDigit()) ++at;
                }
                bool numeric = false; const double a = text.mid(start, at - start).toDouble(&numeric);
                ok = ok && numeric; return a;
            }
        };
        if (input.size() > 2048 || input.trimmed().isEmpty()) return false;
        Parser parser{input}; result = parser.sum(); parser.spaces();
        return parser.ok && parser.at == input.size() && std::isfinite(result);
    }
protected:
    bool event(QEvent* e) override {
        if ((e->type()==QEvent::ShortcutOverride || e->type()==QEvent::KeyPress) &&
            static_cast<QKeyEvent*>(e)->key()==Qt::Key_Escape && !isReadOnly() && isModified() &&
            !m_expression.isEmpty()) {
            e->accept();
            if (e->type()==QEvent::KeyPress) {
                setExpression(m_expression);
                selectAll();
                QToolTip::hideText();
            }
            return true;
        }
        return QLineEdit::event(e);
    }
    void focusOutEvent(QFocusEvent* e) override {
        if (e->reason()!=Qt::PopupFocusReason && !isReadOnly() && isModified() &&
            !isValid() && !m_expression.isEmpty()) {
            const auto tip=property("mxPhysicalHint").toString();
            if (!property("mxKeepInvalidQuantity").toBool()) setExpression(m_expression);
            if (!tip.isEmpty() && isVisible() && e->reason()!=Qt::ActiveWindowFocusReason)
                QToolTip::showText(mapToGlobal(QPoint(0,height()+2)),tip,this,rect(),3200);
        }
        QLineEdit::focusOutEvent(e);
    }
    void resizeEvent(QResizeEvent* event) override { QLineEdit::resizeEvent(event); layoutUnit(); }
private:
    static UnitParser& unitParser() { static UnitParser parser; return parser; }
    bool evaluate(const QString& input, double& result, QString* error = nullptr) const
    {
        if (!calculate(input, result)) {
            QString note;
            if (!unitParser() || m_unit->text().isEmpty() ||
                !unitParser()(input, m_unit->text(), result, error ? *error : note)) return false;
        }
        if (m_mode == CalcMode::NonNegative && result < 0) {
            if(error)*error="此处只允许非负数，方向可在相应的方向设置中调整。";
            return false;
        }
        if (m_mode == CalcMode::NoEmptyAndPositive && result <= 0) {
            if(error)*error="这里需要大于零的数值。";
            return false;
        }
        return result >= m_minimum && result <= m_maximum;
    }
    void layoutUnit()
    {
        const int unitWidth = (m_unit->text().isEmpty() || m_unit->text()=="1") ? 0 : fontMetrics().horizontalAdvance(m_unit->text()) + 8;
        setTextMargins(0, 0, unitWidth, 0);
        m_unit->setGeometry(width() - unitWidth - 4, 1, unitWidth, height() - 2);
    }
    bool m_invalid = false;
    QPalette m_normalPalette;
    QString m_previousTip;
    CalcMode m_mode;
    QLabel* m_unit;
    QString m_expression;
    QString m_displayValue;
    double m_minimum = -std::numeric_limits<double>::infinity();
    double m_maximum = std::numeric_limits<double>::infinity();
};

} // namespace MxFunctions