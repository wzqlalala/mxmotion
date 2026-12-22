#include "UiShell/MxOutputInfoWindow.h"

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "UiShell/MxMainWindow.h"

#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mUiMenu.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFont>
#include <QFontInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextCursor>
#include <QTextStream>
#include <QTime>
#include <QToolButton>
#include <QMenu>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <set>

using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;

namespace MxUi
{
    namespace
    {
        class HandleBtnHoverFilter final : public QObject
        {
        public:
            std::function<void()> onEntered;
            std::function<void()> onLeft;
            explicit HandleBtnHoverFilter(QObject* parent = nullptr) : QObject(parent) {}

        protected:
            bool eventFilter(QObject* obj, QEvent* ev) override
            {
                if (ev)
                {
                    if (ev->type() == QEvent::Enter && onEntered)
                        onEntered();
                    else if (ev->type() == QEvent::Leave && onLeft)
                        onLeft();
                }
                return QObject::eventFilter(obj, ev);
            }
        };

        // 轻量递归下降 Python 算术表达式求值器（支持 +,-,*,/,**,(), pi/e, 三角/指数对数函数与会话变量）
        class MiniPyExprParser
        {
        public:
            MiniPyExprParser(const QString& src, const QHash<QString, double>& vars)
                : m_src(src), m_vars(vars)
            {
            }

            bool parse(double& outVal)
            {
                skipWs();
                if (m_pos >= m_src.size())
                    return false;
                const double v = parseAddSub();
                skipWs();
                if (!m_ok || m_pos != m_src.size() || !std::isfinite(v))
                    return false;
                outVal = v;
                return true;
            }

        private:
            void skipWs()
            {
                while (m_pos < m_src.size() && m_src[m_pos].isSpace())
                    ++m_pos;
            }

            double parseAddSub()
            {
                double lhs = parseMulDiv();
                while (m_ok)
                {
                    skipWs();
                    if (m_pos < m_src.size() && (m_src[m_pos] == QLatin1Char('+') || m_src[m_pos] == QLatin1Char('-')))
                    {
                        const QChar op = m_src[m_pos++];
                        const double rhs = parseMulDiv();
                        lhs = (op == QLatin1Char('+')) ? (lhs + rhs) : (lhs - rhs);
                    }
                    else
                    {
                        break;
                    }
                }
                return lhs;
            }

            double parseMulDiv()
            {
                double lhs = parsePower();
                while (m_ok)
                {
                    skipWs();
                    if (m_pos < m_src.size())
                    {
                        if (m_src[m_pos] == QLatin1Char('*') && (m_pos + 1 >= m_src.size() || m_src[m_pos + 1] != QLatin1Char('*')))
                        {
                            ++m_pos;
                            lhs *= parsePower();
                            continue;
                        }
                        if (m_src[m_pos] == QLatin1Char('/'))
                        {
                            ++m_pos;
                            const double rhs = parsePower();
                            if (std::abs(rhs) < 1e-15) { m_ok = false; return 0.0; }
                            lhs /= rhs;
                            continue;
                        }
                        if (m_src[m_pos] == QLatin1Char('%'))
                        {
                            ++m_pos;
                            const double rhs = parsePower();
                            if (std::abs(rhs) < 1e-15) { m_ok = false; return 0.0; }
                            lhs = std::fmod(lhs, rhs);
                            continue;
                        }
                    }
                    break;
                }
                return lhs;
            }

            double parsePower()
            {
                double base = parseUnary();
                skipWs();
                if (m_ok && m_pos + 1 < m_src.size() && m_src[m_pos] == QLatin1Char('*') && m_src[m_pos + 1] == QLatin1Char('*'))
                {
                    m_pos += 2;
                    const double expVal = parsePower();
                    base = std::pow(base, expVal);
                }
                return base;
            }

            double parseUnary()
            {
                skipWs();
                if (m_pos < m_src.size() && m_src[m_pos] == QLatin1Char('+'))
                {
                    ++m_pos;
                    return parseUnary();
                }
                if (m_pos < m_src.size() && m_src[m_pos] == QLatin1Char('-'))
                {
                    ++m_pos;
                    return -parseUnary();
                }
                return parsePrimary();
            }

            double parsePrimary()
            {
                skipWs();
                if (m_pos >= m_src.size())
                {
                    m_ok = false;
                    return 0.0;
                }
                if (m_src[m_pos] == QLatin1Char('('))
                {
                    ++m_pos;
                    const double val = parseAddSub();
                    skipWs();
                    if (m_pos >= m_src.size() || m_src[m_pos] != QLatin1Char(')'))
                    {
                        m_ok = false;
                        return 0.0;
                    }
                    ++m_pos;
                    return val;
                }

                // 数字字面量（含科学计数法）
                if (m_src[m_pos].isDigit() || m_src[m_pos] == QLatin1Char('.'))
                {
                    const int start = m_pos;
                    while (m_pos < m_src.size() && (m_src[m_pos].isDigit() || m_src[m_pos] == QLatin1Char('.')))
                        ++m_pos;
                    if (m_pos < m_src.size() && (m_src[m_pos] == QLatin1Char('e') || m_src[m_pos] == QLatin1Char('E')))
                    {
                        ++m_pos;
                        if (m_pos < m_src.size() && (m_src[m_pos] == QLatin1Char('+') || m_src[m_pos] == QLatin1Char('-')))
                            ++m_pos;
                        while (m_pos < m_src.size() && m_src[m_pos].isDigit())
                            ++m_pos;
                    }
                    bool numOk = false;
                    const double v = m_src.mid(start, m_pos - start).toDouble(&numOk);
                    if (!numOk)
                        m_ok = false;
                    return v;
                }

                // 标识符 / math.xxx 函数 / 常量
                if (m_src[m_pos].isLetter() || m_src[m_pos] == QLatin1Char('_'))
                {
                    const int start = m_pos;
                    while (m_pos < m_src.size() &&
                           (m_src[m_pos].isLetterOrNumber() || m_src[m_pos] == QLatin1Char('_') || m_src[m_pos] == QLatin1Char('.')))
                    {
                        ++m_pos;
                    }
                    QString ident = m_src.mid(start, m_pos - start);
                    if (ident.startsWith(QStringLiteral("math.")))
                        ident = ident.mid(5);

                    skipWs();
                    if (m_pos < m_src.size() && m_src[m_pos] == QLatin1Char('('))
                    {
                        ++m_pos;
                        QList<double> args;
                        skipWs();
                        if (m_pos < m_src.size() && m_src[m_pos] != QLatin1Char(')'))
                        {
                            while (m_ok)
                            {
                                args.push_back(parseAddSub());
                                skipWs();
                                if (m_pos < m_src.size() && m_src[m_pos] == QLatin1Char(','))
                                {
                                    ++m_pos;
                                    continue;
                                }
                                break;
                            }
                        }
                        if (m_pos >= m_src.size() || m_src[m_pos] != QLatin1Char(')'))
                        {
                            m_ok = false;
                            return 0.0;
                        }
                        ++m_pos;
                        return evalFunc(ident, args);
                    }

                    constexpr double kPi = 3.14159265358979323846;
                    constexpr double kE  = 2.71828182845904523536;
                    if (ident == QStringLiteral("pi") || ident == QStringLiteral("PI"))
                        return kPi;
                    if (ident == QStringLiteral("e"))
                        return kE;
                    if (m_vars.contains(ident))
                        return m_vars.value(ident);

                    m_ok = false;
                    return 0.0;
                }

                m_ok = false;
                return 0.0;
            }

            double evalFunc(const QString& fn, const QList<double>& args)
            {
                constexpr double kPi = 3.14159265358979323846;
                if (args.size() == 1)
                {
                    const double x = args[0];
                    if (fn == QStringLiteral("sin"))     return std::sin(x);
                    if (fn == QStringLiteral("cos"))     return std::cos(x);
                    if (fn == QStringLiteral("tan"))     return std::tan(x);
                    if (fn == QStringLiteral("asin"))    return std::asin(x);
                    if (fn == QStringLiteral("acos"))    return std::acos(x);
                    if (fn == QStringLiteral("atan"))    return std::atan(x);
                    if (fn == QStringLiteral("sqrt"))    return (x >= 0.0) ? std::sqrt(x) : (m_ok = false, 0.0);
                    if (fn == QStringLiteral("abs") || fn == QStringLiteral("fabs")) return std::abs(x);
                    if (fn == QStringLiteral("exp"))     return std::exp(x);
                    if (fn == QStringLiteral("log") || fn == QStringLiteral("ln"))   return (x > 0.0) ? std::log(x) : (m_ok = false, 0.0);
                    if (fn == QStringLiteral("log10"))   return (x > 0.0) ? std::log10(x) : (m_ok = false, 0.0);
                    if (fn == QStringLiteral("radians") || fn == QStringLiteral("rad")) return x * kPi / 180.0;
                    if (fn == QStringLiteral("degrees") || fn == QStringLiteral("deg")) return x * 180.0 / kPi;
                    if (fn == QStringLiteral("round"))   return std::round(x);
                }
                else if (args.size() == 2)
                {
                    if (fn == QStringLiteral("pow"))     return std::pow(args[0], args[1]);
                    if (fn == QStringLiteral("atan2"))   return std::atan2(args[0], args[1]);
                    if (fn == QStringLiteral("min"))     return std::min(args[0], args[1]);
                    if (fn == QStringLiteral("max"))     return std::max(args[0], args[1]);
                    if (fn == QStringLiteral("hypot"))   return std::hypot(args[0], args[1]);
                }
                m_ok = false;
                return 0.0;
            }

            QString m_src;
            const QHash<QString, double>& m_vars;
            int m_pos = 0;
            bool m_ok = true;
        };

        QStringList splitCallArgs(const QString& insideParens)
        {
            QStringList res;
            QString cur;
            int depth = 0;
            QChar quoteChar;
            for (int i = 0; i < insideParens.size(); ++i)
            {
                const QChar c = insideParens[i];
                if (!quoteChar.isNull())
                {
                    cur.append(c);
                    if (c == quoteChar && (i == 0 || insideParens[i - 1] != QLatin1Char('\\')))
                        quoteChar = QChar();
                    continue;
                }
                if (c == QLatin1Char('"') || c == QLatin1Char('\''))
                {
                    quoteChar = c;
                    cur.append(c);
                    continue;
                }
                if (c == QLatin1Char('(') || c == QLatin1Char('['))
                {
                    ++depth;
                    cur.append(c);
                    continue;
                }
                if (c == QLatin1Char(')') || c == QLatin1Char(']'))
                {
                    --depth;
                    cur.append(c);
                    continue;
                }
                if (c == QLatin1Char(',') && depth == 0)
                {
                    res.push_back(cur.trimmed());
                    cur.clear();
                    continue;
                }
                cur.append(c);
            }
            if (!cur.trimmed().isEmpty())
                res.push_back(cur.trimmed());
            return res;
        }

        QString stripQuotes(QString s)
        {
            s = s.trimmed();
            if (s.size() >= 2 &&
                ((s.front() == QLatin1Char('"') && s.back() == QLatin1Char('"')) ||
                 (s.front() == QLatin1Char('\'') && s.back() == QLatin1Char('\''))))
            {
                return s.mid(1, s.size() - 2);
            }
            return s;
        }
    } // namespace

    // ==================== MxOutputConsoleTextEdit ====================
    MxOutputConsoleTextEdit::MxOutputConsoleTextEdit(QWidget* parent)
        : QTextEdit(parent)
    {
    }

    void MxOutputConsoleTextEdit::contextMenuEvent(QContextMenuEvent* event)
    {
        MechMainWindow::mUiMenu menu(this);
        MechMainWindow::ThemeManager::applyMenuStyle(&menu);

        QAction* actCopy = menu.addAction(QStringLiteral("复制"));
        actCopy->setEnabled(textCursor().hasSelection());
        connect(actCopy, &QAction::triggered, this, &QTextEdit::copy);

        menu.addSeparator();

        QAction* actSelectAll = menu.addAction(QStringLiteral("全选"));
        actSelectAll->setEnabled(!document()->isEmpty());
        connect(actSelectAll, &QAction::triggered, this, &QTextEdit::selectAll);

        menu.addSeparator();

        QAction* actClear = menu.addAction(QStringLiteral("清空文本输出"));
        actClear->setEnabled(!document()->isEmpty());
        connect(actClear, &QAction::triggered, this, &QTextEdit::clear);

        menu.exec(event->globalPos());
    }

    // ==================== MxCollapsibleSplitterHandle & MxCollapsibleSplitter ====================
    MxCollapsibleSplitterHandle::MxCollapsibleSplitterHandle(Qt::Orientation orientation, QSplitter* parent)
        : QSplitterHandle(orientation, parent)
    {
        setMouseTracking(true);

        m_btn = new QToolButton(this);
        m_btn->setFixedSize(12, 50);
        m_btn->setText(QStringLiteral(">"));
        m_btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        m_btn->setToolTip(QStringLiteral("折叠或展开右侧结构化诊断信息表"));
        m_btn->hide();
        applyTheme();

        auto* btnHover = new HandleBtnHoverFilter(m_btn);
        btnHover->onEntered = [this]() {
            if (m_btn)
                m_btn->show();
        };
        btnHover->onLeft = [this]() {
            if (!m_hover && m_btn)
                m_btn->hide();
        };
        m_btn->installEventFilter(btnHover);

        connect(m_btn, &QToolButton::clicked, this, [this]() {
            QSplitter* s = splitter();
            if (!s)
                return;
            const int total = s->width() - s->handleWidth();
            const QList<int> sizes = s->sizes();
            if (sizes.size() < 2)
                return;

            constexpr int kLeftMin = 144;
            constexpr int kMiddle  = 800;
            int leftTarget = 0;
            int rightTarget = 0;
            if (sizes[1] <= 50)
            {
                leftTarget  = std::min(kMiddle, std::max(kLeftMin, total - kLeftMin));
                rightTarget = std::max(0, total - leftTarget);
            }
            else
            {
                leftTarget  = total;
                rightTarget = 0;
            }
            s->setSizes({leftTarget, rightTarget});
            updateArrow();
        });

        if (parent)
            connect(parent, &QSplitter::splitterMoved, this, &MxCollapsibleSplitterHandle::updateArrow);

        updateArrow();
    }

    void MxCollapsibleSplitterHandle::updateArrow()
    {
        QSplitter* s = splitter();
        if (!s || !m_btn)
            return;
        const QList<int> sizes = s->sizes();
        if (sizes.size() < 2)
            return;

        const int btnW = m_btn->width();
        constexpr int lineW = 2;
        const int lineRightX = width() / 2 + lineW / 2;
        const int lineLeftX  = width() / 2 - lineW / 2;

        if (sizes[1] <= 50)
        {
            m_btn->setText(QStringLiteral("<"));
            m_btn->move(std::max(0, lineLeftX - btnW), m_btn->y());
        }
        else
        {
            m_btn->setText(QStringLiteral(">"));
            m_btn->move(lineRightX, m_btn->y());
        }
        applyTheme();
    }

    void MxCollapsibleSplitterHandle::applyTheme()
    {
        if (!m_btn)
            return;
        bool collapsed = false;
        if (QSplitter* s = splitter())
        {
            const QList<int> sizes = s->sizes();
            if (sizes.size() >= 2)
                collapsed = (sizes[1] <= 50);
        }
        const QString edge = (collapsed
            ? QStringLiteral("border-right:none; border-left:1px solid %1;")
            : QStringLiteral("border-left:none; border-right:1px solid %1;"))
            .arg(UiPalette::border().name());
        m_btn->setStyleSheet(QStringLiteral(
            "QToolButton {"
            "  background-color:%1;"
            "  border-top:1px solid %2;"
            "  border-bottom:1px solid %2;"
            "  %4"
            "  border-radius:%7px;"
            "  color:%3;"
            "  font-size:12px;"
            "  font-weight:bold;"
            "  padding:0px;"
            "}"
            "QToolButton:hover { background-color:%5; }"
            "QToolButton:pressed { background-color:%6; }")
            .arg(UiPalette::surface().name(),
                 UiPalette::border().name(),
                 UiPalette::text().name(),
                 edge,
                 UiPalette::hover().name(),
                 UiPalette::selected().name())
            .arg(UiMetrics::zoneRadius()));
        update();
    }

    void MxCollapsibleSplitterHandle::paintEvent(QPaintEvent*)
    {
        QPainter p(this);
        const QRect r = rect();
        constexpr int lineWidth = 2;
        const int offset = (r.width() - lineWidth) / 2;
        constexpr int margin = 5;
        const QRect lineRect(offset, margin, lineWidth, std::max(4, r.height() - 2 * margin));
        p.fillRect(lineRect, m_hover ? UiPalette::primary() : UiPalette::border());
    }

    void MxCollapsibleSplitterHandle::resizeEvent(QResizeEvent* event)
    {
        QSplitterHandle::resizeEvent(event);
        if (m_btn)
            m_btn->move(m_btn->x(), (height() - m_btn->height()) / 2);
        updateArrow();
    }

    void MxCollapsibleSplitterHandle::enterEvent(QEvent* event)
    {
        m_hover = true;
        if (m_btn)
            m_btn->show();
        update();
        QSplitterHandle::enterEvent(event);
    }

    void MxCollapsibleSplitterHandle::leaveEvent(QEvent* event)
    {
        m_hover = false;
        if (m_btn && !m_btn->underMouse())
            m_btn->hide();
        update();
        QSplitterHandle::leaveEvent(event);
    }

    MxCollapsibleSplitter::MxCollapsibleSplitter(QWidget* parent)
        : QSplitter(Qt::Horizontal, parent)
    {
        connect(this, &QSplitter::splitterMoved, this, [this](int, int) {
            QList<int> sz = sizes();
            if (sz.size() >= 2 && sz[1] > 0)
            {
                bool changed = false;
                constexpr int kMinW = 144;
                if (sz[0] < kMinW)
                {
                    sz[0] = kMinW;
                    changed = true;
                }
                if (sz[1] > 50 && sz[1] < kMinW)
                {
                    const int need = kMinW - sz[1];
                    sz[1] = kMinW;
                    sz[0] = std::max(kMinW, sz[0] - need);
                    changed = true;
                }
                if (changed)
                    setSizes(sz);
            }
            for (int i = 1; i < count(); ++i)
            {
                if (auto* h = qobject_cast<MxCollapsibleSplitterHandle*>(handle(i)))
                    h->updateArrow();
            }
        });
    }

    QSplitterHandle* MxCollapsibleSplitter::createHandle()
    {
        return new MxCollapsibleSplitterHandle(orientation(), this);
    }

    // ==================== MxOutputInfoWindow ====================
    MxOutputInfoWindow::MxOutputInfoWindow(MxMainWindow* hostWindow, QWidget* parent)
        : QWidget(parent)
        , m_hostWindow(hostWindow)
    {
        setObjectName(QStringLiteral("OutputDock"));
        initSessionLogFiles();

        // 1. 左栏：Python 命令输入框 + 时间戳富文本输出框
        m_leftPane = new QWidget(this);
        m_leftPane->setMinimumWidth(144);
        auto* leftLayout = new QVBoxLayout(m_leftPane);
        leftLayout->setContentsMargins(5, 5, 5, 5);
        leftLayout->setSpacing(6);

        m_commandEdit = new QLineEdit(m_leftPane);
        m_commandEdit->setObjectName(QStringLiteral("mxPythonCommandEdit"));
        m_commandEdit->setPlaceholderText(QStringLiteral("请输入Python命令"));
        m_commandEdit->setToolTip(QStringLiteral("输入Python表达式或工作台脚本命令并按回车执行，按上下方向键可调出历史命令"));
        m_commandEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_commandEdit->installEventFilter(this);

        m_textEdit = new MxOutputConsoleTextEdit(m_leftPane);
        m_textEdit->setObjectName(QStringLiteral("motionOutput"));
        m_textEdit->setReadOnly(true);
        m_textEdit->setMinimumHeight(80);

        leftLayout->addWidget(m_commandEdit);
        leftLayout->addWidget(m_textEdit, 1);

        // 2. 右栏：错误 / 警告 / 常态信息 / 动态信息 复选栏 + 清空常态信息 + 五列结构化信息表
        m_rightPane = new QWidget(this);
        m_rightPane->setMinimumWidth(144);
        auto* rightLayout = new QVBoxLayout(m_rightPane);
        rightLayout->setContentsMargins(5, 5, 5, 5);
        rightLayout->setSpacing(6);

        auto* filterBarLay = new QHBoxLayout();
        filterBarLay->setContentsMargins(0, 0, 0, 0);
        filterBarLay->setSpacing(10);

        m_chkError = new QCheckBox(QStringLiteral("错误"), m_rightPane);
        m_chkError->setObjectName(QStringLiteral("mxOutChkError"));
        m_chkError->setChecked(true);
        m_chkError->setToolTip(QStringLiteral("在结构化信息表中显示或隐藏错误级别条目"));

        m_chkWarning = new QCheckBox(QStringLiteral("警告"), m_rightPane);
        m_chkWarning->setObjectName(QStringLiteral("mxOutChkWarning"));
        m_chkWarning->setChecked(true);
        m_chkWarning->setToolTip(QStringLiteral("在结构化信息表中显示或隐藏警告级别条目"));

        m_chkNormalInfo = new QCheckBox(QStringLiteral("常态信息"), m_rightPane);
        m_chkNormalInfo->setObjectName(QStringLiteral("mxOutChkNormal"));
        m_chkNormalInfo->setChecked(true);
        m_chkNormalInfo->setToolTip(QStringLiteral("显示或隐藏导入导出、网格剖分与求解过程记录的常态诊断信息"));

        m_chkDynamicInfo = new QCheckBox(QStringLiteral("动态信息"), m_rightPane);
        m_chkDynamicInfo->setObjectName(QStringLiteral("mxOutChkDynamic"));
        m_chkDynamicInfo->setChecked(true);
        m_chkDynamicInfo->setToolTip(QStringLiteral("显示或隐藏随当前模型约束、运动副与载荷状态实时刷新的动态检查信息"));

        m_btnClearNormal = new QPushButton(QStringLiteral("清空常态信息"), m_rightPane);
        m_btnClearNormal->setObjectName(QStringLiteral("mxOutClearNormalBtn"));
        m_btnClearNormal->setToolTip(QStringLiteral("清空结构化信息表中累积的常态信息记录"));

        // 当信息区变窄时，将完整选项移入菜单，避免只剩勾选框或半截文字。
        auto* filterMenu = new QToolButton(m_rightPane);
        filterMenu->setObjectName("mxOutputFilters");
        filterMenu->setText("信息筛选");
        filterMenu->setToolTip("选择要显示的信息类型");
        filterMenu->setToolButtonStyle(Qt::ToolButtonTextOnly);
        filterMenu->setPopupMode(QToolButton::InstantPopup);
        auto* menu = new QMenu(filterMenu);
        filterMenu->setMenu(menu);
        for (auto* check : {m_chkError,m_chkWarning,m_chkNormalInfo,m_chkDynamicInfo}) {
            auto* option = menu->addAction(check->text());
            option->setCheckable(true);
            option->setChecked(check->isChecked());
            option->setToolTip(check->toolTip());
            connect(option,&QAction::toggled,check,&QCheckBox::setChecked);
            connect(check,&QCheckBox::toggled,option,&QAction::setChecked);
        }
        menu->addSeparator();
        auto* clear = menu->addAction(m_btnClearNormal->text(),m_btnClearNormal,&QPushButton::click);
        connect(menu,&QMenu::aboutToShow,this,[this,clear] {
            clear->setVisible(m_btnClearNormal->isHidden());
            clear->setEnabled(m_btnClearNormal->isEnabled());
        });
        filterMenu->hide();
        m_rightPane->installEventFilter(this);
        filterBarLay->addWidget(filterMenu);
        filterBarLay->addWidget(m_chkError);
        filterBarLay->addWidget(m_chkWarning);
        filterBarLay->addWidget(m_chkNormalInfo);
        filterBarLay->addWidget(m_chkDynamicInfo);
        filterBarLay->addStretch(1);
        filterBarLay->addWidget(m_btnClearNormal);

        m_table = new QTableWidget(m_rightPane);
        m_table->setObjectName(QStringLiteral("mxOutputStructuredTable"));
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_table->setAlternatingRowColors(true);
        m_table->verticalHeader()->setVisible(false);
        m_table->setColumnCount(6);
        m_table->setHorizontalHeaderLabels({
            QStringLiteral("序号"),
            QStringLiteral("类型"),
            QStringLiteral("模块"),
            QStringLiteral("对象"),
            QStringLiteral("说明"),
            QStringLiteral("id")
        });
        m_table->hideColumn(5);
        m_table->horizontalHeader()->setStretchLastSection(true);
        m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
        m_table->setColumnWidth(0, 56);
        m_table->setColumnWidth(1, 72);
        m_table->setColumnWidth(2, 92);
        m_table->setColumnWidth(3, 128);
        m_table->setContextMenuPolicy(Qt::CustomContextMenu);

        rightLayout->addLayout(filterBarLay);
        rightLayout->addWidget(m_table, 1);

        // 3. 原版可折叠水平分割器（默认左 800 : 右 400，把手宽 30，左栏禁止折叠到 0）
        m_splitter = new MxCollapsibleSplitter(this);
        m_splitter->setObjectName(QStringLiteral("mxOutputSplitter"));
        m_splitter->setHandleWidth(24);
        m_splitter->addWidget(m_leftPane);
        m_splitter->addWidget(m_rightPane);
        m_splitter->setCollapsible(0, false);
        m_splitter->setCollapsible(1, true);
        m_splitter->setSizes({760, 520});

        auto* rootLay = new QHBoxLayout(this);
        rootLay->setContentsMargins(4, 4, 4, 4);
        rootLay->setSpacing(0);
        rootLay->addWidget(m_splitter, 1);

        connect(m_commandEdit, &QLineEdit::returnPressed, this, &MxOutputInfoWindow::onCommandReturnPressed);
        connect(m_chkError, &QCheckBox::stateChanged, this, [this](int) { rebuildFilteredTable(); });
        connect(m_chkWarning, &QCheckBox::stateChanged, this, [this](int) { rebuildFilteredTable(); });
        connect(m_chkNormalInfo, &QCheckBox::stateChanged, this, [this](int) { rebuildFilteredTable(); });
        connect(m_chkDynamicInfo, &QCheckBox::stateChanged, this, [this](int) { rebuildFilteredTable(); });
        connect(m_btnClearNormal, &QPushButton::clicked, this, &MxOutputInfoWindow::onClearNormalInfoClicked);
        connect(m_table, &QTableWidget::cellDoubleClicked, this, &MxOutputInfoWindow::onTableCellDoubleClicked);
        connect(m_table, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            MechMainWindow::mUiMenu menu(m_table);
            MechMainWindow::ThemeManager::applyMenuStyle(&menu);

            QAction* actCopy = menu.addAction(QStringLiteral("复制选中行"));
            actCopy->setEnabled(!m_table->selectedItems().isEmpty());
            connect(actCopy, &QAction::triggered, this, [this]() {
                QSet<int> rows;
                for (QTableWidgetItem* it : m_table->selectedItems())
                    if (it) rows.insert(it->row());
                QList<int> sortedRows = rows.values();
                std::sort(sortedRows.begin(), sortedRows.end());
                QStringList lines;
                for (int r : sortedRows)
                {
                    QStringList cols;
                    for (int c = 0; c < 5; ++c)
                        cols << (m_table->item(r, c) ? m_table->item(r, c)->text() : QString());
                    lines << cols.join(QLatin1Char('\t'));
                }
                if (!lines.isEmpty())
                    QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
            });

            QAction* actLocate = menu.addAction(QStringLiteral("定位关联对象"));
            actLocate->setEnabled(m_table->currentRow() >= 0);
            connect(actLocate, &QAction::triggered, this, [this]() {
                if (m_table->currentRow() >= 0)
                    onTableCellDoubleClicked(m_table->currentRow(), 0);
            });

            menu.addSeparator();
            QAction* actClear = menu.addAction(QStringLiteral("清空常态信息"));
            actClear->setEnabled(!m_normalEntries.isEmpty());
            connect(actClear, &QAction::triggered, this, &MxOutputInfoWindow::onClearNormalInfoClicked);

            menu.exec(m_table->viewport()->mapToGlobal(pos));
        });

        applyTheme();
        updateClearButtonState();
        resetConsoleToStartupBanner();
    }

    void MxOutputInfoWindow::resetConsoleToStartupBanner()
    {
        if (m_textEdit)
            m_textEdit->clear();
        // 1:1 对齐原版 mAppInitializer::finishStartup 启动初始化回显
        appendConsoleMessage(NormalMessage, QStringLiteral("软件初始化完成!"), false, true, false);
        appendConsoleMessage(NormalMessage, QStringLiteral("Python初始化成功!"), false, true, false);
    }

    MxOutputInfoWindow::~MxOutputInfoWindow()
    {
        if (m_sessionLogFile.isOpen())
            m_sessionLogFile.close();
        if (m_pyRecordFile.isOpen())
            m_pyRecordFile.close();
    }

    void MxOutputInfoWindow::initSessionLogFiles()
    {
        const QString baseLogDir = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../LogFiles"));
        const QString verLogDir  = baseLogDir + QStringLiteral("/v1.0");
        QDir().mkpath(verLogDir);

        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddHHmmss"));
        m_sessionLogFile.setFileName(verLogDir + QLatin1Char('/') + stamp + QStringLiteral(".log"));
        m_sessionLogFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);

        m_pyRecordFile.setFileName(baseLogDir + QStringLiteral("/py_command_record.py"));
        if (m_pyRecordFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            QTextStream ts(&m_pyRecordFile);
            ts.setCodec("UTF-8");
            ts << "# MxSim python command record\n";
            ts.flush();
        }
    }

    void MxOutputInfoWindow::writeSessionLogLine(const QString& line)
    {
        if (!m_sessionLogFile.isOpen())
            return;
        QTextStream ts(&m_sessionLogFile);
        ts.setCodec("UTF-8");
        ts << line << "\n";
        ts.flush();
    }

    void MxOutputInfoWindow::writePythonCommandRecord(const QString& cmd)
    {
        if (!m_pyRecordFile.isOpen())
            return;
        QTextStream ts(&m_pyRecordFile);
        ts.setCodec("UTF-8");
        ts << cmd << "\n";
        ts.flush();
    }

    bool MxOutputInfoWindow::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched==m_rightPane && event && (event->type()==QEvent::Resize || event->type()==QEvent::Show ||
                                             event->type()==QEvent::LayoutRequest)) {
            if (auto* menu=m_rightPane->findChild<QToolButton*>("mxOutputFilters")) {
                int needed = m_btnClearNormal->sizeHint().width() + 62;
                for(auto* c:{m_chkError,m_chkWarning,m_chkNormalInfo,m_chkDynamicInfo}) needed+=c->sizeHint().width();
                const bool compact = m_rightPane->width()<needed;
                menu->setVisible(compact);
                for(auto* c:{m_chkError,m_chkWarning,m_chkNormalInfo,m_chkDynamicInfo}) c->setVisible(!compact);
                m_btnClearNormal->setVisible(!compact || m_rightPane->width()>=
                    menu->width()+m_btnClearNormal->sizeHint().width()+28);
            }
        }
        if (watched == m_commandEdit && event && event->type() == QEvent::KeyPress)
        {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Up && !m_commandHistory.isEmpty())
            {
                if (m_historyCursor < 0)
                    m_historyCursor = m_commandHistory.size() - 1;
                else if (m_historyCursor > 0)
                    --m_historyCursor;
                m_commandEdit->setText(m_commandHistory.value(m_historyCursor));
                m_commandEdit->end(false);
                return true;
            }
            if (ke->key() == Qt::Key_Down && !m_commandHistory.isEmpty())
            {
                if (m_historyCursor >= 0 && m_historyCursor + 1 < m_commandHistory.size())
                {
                    ++m_historyCursor;
                    m_commandEdit->setText(m_commandHistory.value(m_historyCursor));
                    m_commandEdit->end(false);
                }
                else
                {
                    m_historyCursor = -1;
                    m_commandEdit->clear();
                }
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    bool MxOutputInfoWindow::tryInferAlertFromLogLine(const QString& message, MxStructuredOutputEntry& outEntry) const
    {
        const QString trimmed = message.trimmed();
        if (trimmed.isEmpty())
            return false;

        const bool isErr = trimmed.contains(QStringLiteral("失败")) ||
                           trimmed.contains(QStringLiteral("错误")) ||
                           trimmed.contains(QStringLiteral("异常")) ||
                           trimmed.contains(QStringLiteral("不收敛")) ||
                           trimmed.contains(QStringLiteral("非法"));
        const bool isWarn = !isErr && (trimmed.contains(QStringLiteral("警告")) ||
                                       trimmed.contains(QStringLiteral("未找到")) ||
                                       trimmed.contains(QStringLiteral("缺失")) ||
                                       trimmed.contains(QStringLiteral("过期")) ||
                                       trimmed.contains(QStringLiteral("跳过")));
        if (!isErr && !isWarn)
            return false;

        outEntry.type = isErr ? QStringLiteral("错误") : QStringLiteral("警告");
        outEntry.module = QStringLiteral("系统");
        outEntry.object = QStringLiteral("当前会话");
        outEntry.explain = trimmed;
        outEntry.entityId = -1;

        const int colonIdx = std::max(trimmed.indexOf(QStringLiteral("：")), trimmed.indexOf(QLatin1Char(':')));
        if (colonIdx > 0 && colonIdx <= 12)
        {
            outEntry.module = trimmed.left(colonIdx).trimmed();
            outEntry.explain = trimmed.mid(colonIdx + 1).trimmed();
        }
        else if (trimmed.startsWith(QLatin1Char('[')))
        {
            const int closeIdx = trimmed.indexOf(QLatin1Char(']'));
            if (closeIdx > 1 && closeIdx <= 16)
            {
                outEntry.module = trimmed.mid(1, closeIdx - 1).trimmed();
                outEntry.explain = trimmed.mid(closeIdx + 1).trimmed();
            }
        }
        return !outEntry.explain.isEmpty();
    }

    void MxOutputInfoWindow::appendConsoleMessage(int level,
                                                  const QString& message,
                                                  bool notifyStatusBar,
                                                  bool withTimestamp,
                                                  bool syncNormalTableIfAlert)
    {
        if (!m_textEdit)
            return;

        QString cleanMsg = message.trimmed();
        // 清理旧调用方可能带有的 "[HH:mm:ss] " 前缀，统一走原版 ">>  %1  [  hh:mm:ss  ]" 格式
        static const QRegularExpression kLeadingBracketTime(QStringLiteral("^\\[\\d{2}:\\d{2}:\\d{2}\\]\\s*"));
        cleanMsg.remove(kLeadingBracketTime);

        if (level == NormalMessage)
        {
            MxStructuredOutputEntry inferred;
            if (tryInferAlertFromLogLine(cleanMsg, inferred))
            {
                level = (inferred.type == QStringLiteral("错误")) ? ErrorMessage : WarningMessage;
                if (syncNormalTableIfAlert)
                    addNormalInfoEntry(inferred);
            }
        }
        else if (syncNormalTableIfAlert && (level == WarningMessage || level == ErrorMessage))
        {
            MxStructuredOutputEntry entry;
            if (!tryInferAlertFromLogLine(cleanMsg, entry))
            {
                entry.type = (level == ErrorMessage) ? QStringLiteral("错误") : QStringLiteral("警告");
                entry.module = QStringLiteral("工作台");
                entry.object = QStringLiteral("当前操作");
                entry.explain = cleanMsg;
            }
            addNormalInfoEntry(entry);
        }

        QTextCursor cursor = m_textEdit->textCursor();
        cursor.clearSelection();
        cursor.movePosition(QTextCursor::End);
        m_textEdit->setTextCursor(cursor);

        // 普通信息继承当前前景色。把颜色写死在富文本中会导致切换主题后旧记录不可读。
        QTextCharFormat format;
        if (level == WarningMessage) format.setForeground(UiPalette::warning());
        else if (level == ErrorMessage) format.setForeground(UiPalette::error());
        else if (level == PythonCommandMessage) format.setForeground(UiPalette::primary());
        m_textEdit->setCurrentCharFormat(format);

        const QString ts = QTime::currentTime().toString(QStringLiteral("hh:mm:ss"));
        QString formatted;
        if (withTimestamp)
        {
            formatted = QStringLiteral(">>  %1  [  %2  ]").arg(cleanMsg, ts);
            writeSessionLogLine(cleanMsg + QStringLiteral("[") + ts + QStringLiteral("]"));
        }
        else
        {
            formatted = cleanMsg;
            writeSessionLogLine(cleanMsg);
        }

        m_textEdit->append(formatted);

        if (notifyStatusBar)
            emit statusBarTransientMessageRequested(cleanMsg);
    }

    void MxOutputInfoWindow::onCommandReturnPressed()
    {
        if (!m_commandEdit)
            return;
        const QString raw = m_commandEdit->text().trimmed();
        if (raw.isEmpty())
            return;
        m_commandEdit->clear();
        executePythonCommand(raw);
    }

    bool MxOutputInfoWindow::executePythonCommand(const QString& rawCommand)
    {
        const QString cmd = rawCommand.trimmed();
        if (cmd.isEmpty())
            return false;

        m_commandHistory.push_back(cmd);
        m_historyCursor = -1;

        // 1:1 对齐原版 enterKeySlot：纯标识符命令未带括号时自动补齐 "()"
        static const QRegularExpression kBareFuncIdent(QStringLiteral("^[A-Za-z_][A-Za-z0-9_.]*$"));
        QString normalizedCmd = cmd;
        if (kBareFuncIdent.match(cmd).hasMatch() &&
            cmd != QStringLiteral("pi") &&
            cmd != QStringLiteral("PI") &&
            cmd != QStringLiteral("e") &&
            !m_pyVars.contains(cmd))
        {
            normalizedCmd += QStringLiteral("()");
        }

        writePythonCommandRecord(normalizedCmd);
        appendConsoleMessage(PythonCommandMessage, normalizedCmd, false, true, false);

        // 1) print(...) 语句
        if (normalizedCmd.startsWith(QStringLiteral("print(")) && normalizedCmd.endsWith(QLatin1Char(')')))
        {
            const QString inner = normalizedCmd.mid(6, normalizedCmd.size() - 7).trimmed();
            if ((inner.startsWith(QLatin1Char('"')) && inner.endsWith(QLatin1Char('"'))) ||
                (inner.startsWith(QLatin1Char('\'')) && inner.endsWith(QLatin1Char('\''))))
            {
                appendConsoleMessage(NormalMessage, stripQuotes(inner), false, true, false);
                return true;
            }
            double val = 0.0;
            if (MiniPyExprParser(inner, m_pyVars).parse(val))
            {
                appendConsoleMessage(NormalMessage, QString::number(val, 'g', 12), false, true, false);
                return true;
            }
        }

        // 2) 变量赋值语句 name = expr（1:1 Python REPL 行为：绑定变量并仅保留单行命令回显，不重复打印第二行赋值）
        static const QRegularExpression kAssignRe(QStringLiteral("^([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*(.+)$"));
        const auto assignMatch = kAssignRe.match(cmd);
        if (assignMatch.hasMatch() && !cmd.contains(QStringLiteral("==")))
        {
            const QString varName = assignMatch.captured(1);
            const QString rhsExpr = assignMatch.captured(2).trimmed();
            double val = 0.0;
            if (MiniPyExprParser(rhsExpr, m_pyVars).parse(val))
            {
                m_pyVars.insert(varName, val);
                return true;
            }
        }

        // 3) 工作台内置 Python 命令调用 func(arg1, arg2, ...)
        static const QRegularExpression kCallRe(QStringLiteral("^([A-Za-z_][A-Za-z0-9_.]*)\\((.*)\\)$"));
        const auto callMatch = kCallRe.match(normalizedCmd);
        if (callMatch.hasMatch())
        {
            QString fn = callMatch.captured(1);
            if (fn.startsWith(QStringLiteral("mx.")))
                fn = fn.mid(3);
            const QStringList args = splitCallArgs(callMatch.captured(2));

            auto evalNumArg = [&](int idx, double fallback) -> double {
                if (idx >= args.size())
                    return fallback;
                double v = fallback;
                if (MiniPyExprParser(args[idx], m_pyVars).parse(v))
                    return v;
                bool ok = false;
                const double d = args[idx].toDouble(&ok);
                return ok ? d : fallback;
            };

            if (fn == QStringLiteral("help"))
            {
                appendConsoleMessage(
                    NormalMessage,
                    QStringLiteral("支持命令: addBox(dx,dy,dz), addCylinder(r,h), addSphere(r), meshAll(h), createBodies(), createJoints(), solve(), runDiagnostics(), fitView(), newProject(), loadShowcase(), clearModel(), openFile(path), exportStep(path), clear()"),
                    false, true, false);
                return true;
            }
            if (fn == QStringLiteral("clear"))
            {
                if (m_textEdit)
                    m_textEdit->clear();
                return true;
            }
            if (m_hostWindow)
            {
                if (fn == QStringLiteral("newProject"))
                {
                    m_hostWindow->newEmptyProject();
                    return true;
                }
                if (fn == QStringLiteral("loadShowcase"))
                {
                    m_hostWindow->loadPlanetaryShowcase();
                    return true;
                }
                if (fn == QStringLiteral("clearModel"))
                {
                    m_hostWindow->clearAllGeometryModelsWithUndo();
                    return true;
                }
                if (fn == QStringLiteral("fitView"))
                {
                    if (m_hostWindow->primaryViewport())
                        m_hostWindow->primaryViewport()->fitAll();
                    MxRender::MxBgfxContext::instance().requestFrame();
                    appendConsoleMessage(NormalMessage, QStringLiteral("视口相机已自适应缩放至全模型范围"), true, true, false);
                    return true;
                }
                if (fn == QStringLiteral("addBox") || fn == QStringLiteral("createBox"))
                {
                    const double dx = std::max(0.5, evalNumArg(0, 100.0));
                    const double dy = std::max(0.5, evalNumArg(1, 60.0));
                    const double dz = std::max(0.5, evalNumArg(2, 40.0));
                    const QString nm = (args.size() >= 4) ? stripQuotes(args[3]) : QString();
                    const uint32_t nid = m_hostWindow->createParametricPrimitive(
                        MxGeo::PrimitiveKind::Box, dx, dy, dz, QMatrix4x4(), nm);
                    return nid != 0;
                }
                if (fn == QStringLiteral("addCylinder") || fn == QStringLiteral("createCylinder"))
                {
                    const double r = std::max(0.5, evalNumArg(0, 25.0));
                    const double h = std::max(0.5, evalNumArg(1, 80.0));
                    const QString nm = (args.size() >= 3) ? stripQuotes(args[2]) : QString();
                    const uint32_t nid = m_hostWindow->createParametricPrimitive(
                        MxGeo::PrimitiveKind::Cylinder, r, h, 0.0, QMatrix4x4(), nm);
                    return nid != 0;
                }
                if (fn == QStringLiteral("addSphere") || fn == QStringLiteral("createSphere"))
                {
                    const double r = std::max(0.5, evalNumArg(0, 30.0));
                    const QString nm = (args.size() >= 2) ? stripQuotes(args[1]) : QString();
                    const uint32_t nid = m_hostWindow->createParametricPrimitive(
                        MxGeo::PrimitiveKind::Sphere, r, 0.0, 0.0, QMatrix4x4(), nm);
                    return nid != 0;
                }
                if (fn == QStringLiteral("meshAll"))
                {
                    MxMesh::MeshSizingConfig cfg;
                    cfg.globalMaxSizeMm = std::max(0.5, evalNumArg(0, 8.0));
                    cfg.globalMinSizeMm = std::max(0.1, cfg.globalMaxSizeMm * 0.25);
                    cfg.autoScalePerPrototype = (args.isEmpty());
                    return m_hostWindow->meshEntireAssemblyParallel(cfg);
                }
                if (fn == QStringLiteral("createBodies") && m_hostWindow->motionWorkbench())
                {
                    const int cnt = m_hostWindow->motionWorkbench()->createBodiesOneKey(false);
                    appendConsoleMessage(NormalMessage, QStringLiteral("一键自动生成运动体完成，共 %1 个运动体").arg(cnt), true, true, false);
                    return true;
                }
                if (fn == QStringLiteral("createJoints") && m_hostWindow->motionWorkbench())
                {
                    const int cnt = m_hostWindow->motionWorkbench()->createCoaxialJointsOneKey();
                    appendConsoleMessage(NormalMessage, QStringLiteral("智能同轴识别建副完成，共生成 %1 个运动副").arg(cnt), true, true, false);
                    return true;
                }
                if (fn == QStringLiteral("solve") && m_hostWindow->motionWorkbench())
                {
                    QString err;
                    const bool ok = m_hostWindow->motionWorkbench()->runSolveScenario(-1, &err);
                    if (!ok && !err.isEmpty())
                        appendConsoleMessage(ErrorMessage, QStringLiteral("求解失败：%1").arg(err), true, true, true);
                    return ok;
                }
                if ((fn == QStringLiteral("runDiagnostics") || fn == QStringLiteral("checkModel")) &&
                    m_hostWindow->motionWorkbench())
                {
                    const auto rep = m_hostWindow->motionWorkbench()->runFullDiagnostics(-1);
                    QList<MxStructuredOutputEntry> diagEntries;
                    for (const auto& item : rep.items)
                    {
                        if (item.severity == MotionOcc::MotionDiagnosticItem::Severity::Pass)
                            continue;
                        MxStructuredOutputEntry se;
                        se.type = (item.severity == MotionOcc::MotionDiagnosticItem::Severity::Error)
                            ? QStringLiteral("错误")
                            : QStringLiteral("警告");
                        se.module = item.category.isEmpty() ? QStringLiteral("求解诊断") : item.category;
                        se.object = item.entityName.isEmpty() ? QStringLiteral("当前机构") : item.entityName;
                        se.explain = item.message;
                        se.entityId = item.entityId;
                        se.collectionKey = item.collection;
                        diagEntries.push_back(std::move(se));
                    }
                    if (!diagEntries.isEmpty())
                        addNormalInfoEntries(diagEntries);
                    appendConsoleMessage(
                        NormalMessage,
                        QStringLiteral("模型诊断完成：有效自由度 DOF=%1，错误=%2，警告=%3")
                            .arg(rep.effectiveDofs)
                            .arg(rep.errorCount)
                            .arg(rep.warningCount),
                        true, true, false);
                    revealStructuredTablePane();
                    return true;
                }
                if ((fn == QStringLiteral("openFile") || fn == QStringLiteral("importCad")) && !args.isEmpty())
                {
                    return m_hostWindow->openProjectOrCadFile(stripQuotes(args[0]));
                }
                if (fn == QStringLiteral("exportStep") && !args.isEmpty())
                {
                    return m_hostWindow->exportStepFile(stripQuotes(args[0]));
                }
            }
        }

        // 4) 通用 Python 算术与数学函数表达式求值
        double exprVal = 0.0;
        if (MiniPyExprParser(cmd, m_pyVars).parse(exprVal))
        {
            appendConsoleMessage(NormalMessage, QString::number(exprVal, 'g', 12), false, true, false);
            return true;
        }

        appendConsoleMessage(
            ErrorMessage,
            QStringLiteral("Python命令执行错误：未识别的指令或表达式 %1，输入 help() 查看内置命令").arg(cmd),
            true, true, true);
        return false;
    }

    void MxOutputInfoWindow::addNormalInfoEntry(const MxStructuredOutputEntry& entry)
    {
        if (entry.explain.trimmed().isEmpty())
            return;
        MxStructuredOutputEntry norm = entry;
        if (norm.type != QStringLiteral("错误") && norm.type != QStringLiteral("警告"))
            norm.type = QStringLiteral("警告");
        if (norm.module.isEmpty())
            norm.module = QStringLiteral("工作台");
        if (norm.object.isEmpty())
            norm.object = QStringLiteral("当前对象");
        m_normalEntries.push_back(norm);
        rebuildFilteredTable();
    }

    void MxOutputInfoWindow::addNormalInfoEntries(const QList<MxStructuredOutputEntry>& entries)
    {
        if (entries.isEmpty())
            return;
        for (const auto& e : entries)
        {
            if (!e.explain.trimmed().isEmpty())
                m_normalEntries.push_back(e);
        }
        rebuildFilteredTable();
    }

    void MxOutputInfoWindow::clearNormalInfoEntries()
    {
        m_normalEntries.clear();
        rebuildFilteredTable();
    }

    void MxOutputInfoWindow::replaceDynamicInfoEntries(const QList<MxStructuredOutputEntry>& entries)
    {
        m_dynamicEntries = entries;
        rebuildFilteredTable();
    }

    void MxOutputInfoWindow::updateDynamicEntityEntries(const QString& module,
                                                        const QSet<int>& removedIds,
                                                        const QList<MxStructuredOutputEntry>& addedEntries)
    {
        for (int i = m_dynamicEntries.size() - 1; i >= 0; --i)
        {
            if (m_dynamicEntries[i].module == module && removedIds.contains(m_dynamicEntries[i].entityId))
                m_dynamicEntries.removeAt(i);
        }
        m_dynamicEntries.append(addedEntries);
        rebuildFilteredTable();
    }

    void MxOutputInfoWindow::renameDynamicEntityObject(const QString& module, int entityId, const QString& newName)
    {
        bool changed = false;
        for (auto& e : m_dynamicEntries)
        {
            if ((module.isEmpty() || e.module == module) && e.entityId == entityId)
            {
                e.object = newName;
                changed = true;
            }
        }
        if (changed)
            rebuildFilteredTable();
    }

    void MxOutputInfoWindow::clearAllStructuredEntries()
    {
        m_normalEntries.clear();
        m_dynamicEntries.clear();
        rebuildFilteredTable();
    }

    std::pair<int, int> MxOutputInfoWindow::warningAndErrorCount() const
    {
        return {m_visibleWarningCount, m_visibleErrorCount};
    }

    void MxOutputInfoWindow::revealStructuredTablePane()
    {
        {
            QSignalBlocker b1(m_chkError);
            QSignalBlocker b2(m_chkWarning);
            QSignalBlocker b3(m_chkDynamicInfo);
            if (m_chkError)       m_chkError->setChecked(true);
            if (m_chkWarning)     m_chkWarning->setChecked(true);
            if (m_chkDynamicInfo) m_chkDynamicInfo->setChecked(true);
        }
        if (m_splitter)
        {
            const QList<int> sz = m_splitter->sizes();
            if (sz.size() >= 2 && sz[1] <= 50)
            {
                const int total = std::max(600, m_splitter->width() - m_splitter->handleWidth());
                const int leftW = std::min(760, std::max(220, total * 3 / 5));
                m_splitter->setSizes({leftW, std::max(220, total - leftW)});
            }
        }
        rebuildFilteredTable();
    }

    void MxOutputInfoWindow::onClearNormalInfoClicked()
    {
        clearNormalInfoEntries();
    }

    void MxOutputInfoWindow::updateClearButtonState()
    {
        if (m_btnClearNormal)
            m_btnClearNormal->setEnabled(!m_normalEntries.isEmpty());
    }

    void MxOutputInfoWindow::rebuildFilteredTable()
    {
        if (!m_table)
            return;

        std::set<QString> allowedTypes;
        if (m_chkError && m_chkError->isChecked())
            allowedTypes.insert(QStringLiteral("错误"));
        if (m_chkWarning && m_chkWarning->isChecked())
            allowedTypes.insert(QStringLiteral("警告"));

        QList<MxStructuredOutputEntry> combined;
        if (m_chkNormalInfo && m_chkNormalInfo->isChecked())
            combined.append(m_normalEntries);
        if (m_chkDynamicInfo && m_chkDynamicInfo->isChecked())
            combined.append(m_dynamicEntries);

        m_table->setRowCount(0);
        m_visibleWarningCount = 0;
        m_visibleErrorCount = 0;

        if (!allowedTypes.empty() && !combined.isEmpty())
        {
            const bool isDark = (UiPalette::theme() == UiPalette::Theme::Dark);
            const QColor errColor  = UiPalette::error();
            const QColor warnColor = isDark ? QColor(251, 191, 36) : QColor(180, 83, 9);

            int row = 0;
            for (const MxStructuredOutputEntry& data : combined)
            {
                if (allowedTypes.find(data.type) == allowedTypes.end())
                    continue;
                if (data.type == QStringLiteral("错误"))
                    ++m_visibleErrorCount;
                else if (data.type == QStringLiteral("警告"))
                    ++m_visibleWarningCount;

                m_table->insertRow(row);

                auto makeItem = [&](const QString& txt, Qt::Alignment align) {
                    auto* it = new QTableWidgetItem(txt);
                    it->setTextAlignment(int(align));
                    it->setData(Qt::UserRole, data.collectionKey);
                    it->setData(Qt::UserRole + 1, data.entityId);
                    return it;
                };

                m_table->setItem(row, 0, makeItem(QString::number(row + 1), Qt::AlignCenter));
                auto* typeItem = makeItem(data.type, Qt::AlignCenter);
                typeItem->setForeground(data.type == QStringLiteral("错误") ? errColor : warnColor);
                m_table->setItem(row, 1, typeItem);
                m_table->setItem(row, 2, makeItem(data.module, Qt::AlignCenter));
                m_table->setItem(row, 3, makeItem(data.object, Qt::AlignCenter));
                m_table->setItem(row, 4, makeItem(data.explain, Qt::AlignLeft | Qt::AlignVCenter));
                m_table->setItem(row, 5, makeItem(QString::number(data.entityId), Qt::AlignCenter));
                ++row;
            }
        }

        updateClearButtonState();
        emit structuredAlertCountChanged(m_visibleWarningCount, m_visibleErrorCount);
    }

    void MxOutputInfoWindow::onTableCellDoubleClicked(int row, int /*column*/)
    {
        if (!m_table || row < 0 || row >= m_table->rowCount())
            return;
        QTableWidgetItem* it0 = m_table->item(row, 0);
        QTableWidgetItem* itMod = m_table->item(row, 2);
        if (!it0)
            return;
        const QString colKey = it0->data(Qt::UserRole).toString();
        const int entityId   = it0->data(Qt::UserRole + 1).toInt();
        const QString modStr = itMod ? itMod->text() : QString();
        if (entityId >= 0 || !colKey.isEmpty())
            emit entityJumpRequested(colKey, modStr, entityId);
    }

    void MxOutputInfoWindow::applyTheme()
    {
        const QString fontFam = UiMetrics::uiFontFamily();
        const int bodyPx = std::max(12, UiMetrics::bodyFontSize());
        const int ctrlH  = std::max(26, UiMetrics::controlHeight());
        const int rad    = UiMetrics::zoneRadius();
        const bool isDark = (UiPalette::theme() == UiPalette::Theme::Dark);
        const QString altRowHex = isDark ? QStringLiteral("#202938") : QStringLiteral("#ECF5FF");
        if (auto* filters=findChild<QToolButton*>("mxOutputFilters")) {
            filters->setFixedHeight(ctrlH);
            QFont filterFont(fontFam);
            filterFont.setPixelSize(bodyPx);
            filters->setFixedWidth(QFontMetrics(filterFont).horizontalAdvance(filters->text())+42);
            filters->setStyleSheet(QStringLiteral(
                "QToolButton#mxOutputFilters { font-family:'%1'; font-size:%2px; color:%3; background:%4;"
                " border:1px solid %5; border-radius:%6px; padding:0 9px; }"
                "QToolButton#mxOutputFilters:hover { background:%7; border-color:%8; }")
                .arg(fontFam).arg(bodyPx).arg(UiPalette::textHex(),UiPalette::surfaceHex(),UiPalette::borderHex())
                .arg(rad).arg(UiPalette::hoverHex(),UiPalette::primaryHex()));
        }

        setStyleSheet(QStringLiteral(
            "QWidget#OutputDock { background-color:%1; color:%2; }")
            .arg(UiPalette::surfaceHex(), UiPalette::textHex()));

        if (m_commandEdit)
        {
            m_commandEdit->setFixedHeight(ctrlH);
            m_commandEdit->setStyleSheet(QStringLiteral(
                "QLineEdit#mxPythonCommandEdit {"
                "  font-family:'%1'; font-size:%2px; color:%3; background:%4;"
                "  border:1px solid %5; border-radius:%6px; padding:0 8px;"
                "}"
                "QLineEdit#mxPythonCommandEdit:hover, QLineEdit#mxPythonCommandEdit:focus {"
                "  border-color:%7;"
                "}")
                .arg(fontFam)
                .arg(bodyPx)
                .arg(UiPalette::textHex(), UiPalette::surfaceHex(), UiPalette::borderHex())
                .arg(rad)
                .arg(UiPalette::focusHex()));
        }

        if (m_textEdit)
        {
            QFont consoleFont(QStringLiteral("NSimSun"));
            if (!QFontInfo(consoleFont).exactMatch())
                consoleFont.setFamily(fontFam);
            consoleFont.setPixelSize(std::max(13, bodyPx));
            consoleFont.setStyleStrategy(QFont::PreferAntialias);
            m_textEdit->setFont(consoleFont);
            m_textEdit->setTabStopDistance(QFontMetrics(consoleFont).horizontalAdvance(QLatin1Char(' ')) * 8);
            const QString sbTrackHex = isDark ? QStringLiteral("#1E293B") : QStringLiteral("#F1F5F9");
            const QString sbThumbHex = isDark ? QStringLiteral("#475569") : QStringLiteral("#B8C4D4");
            m_textEdit->setStyleSheet(QStringLiteral(
                "QTextEdit#motionOutput {"
                "  background:%1; color:%2; border:1px solid %3; border-radius:%4px; padding:4px;"
                "}"
                "QTextEdit#motionOutput QScrollBar:vertical {"
                "  background:%5; width:8px; margin:1px; border:none;"
                "}"
                "QTextEdit#motionOutput QScrollBar::handle:vertical {"
                "  background:%6; min-height:24px; border-radius:4px;"
                "}"
                "QTextEdit#motionOutput QScrollBar::handle:vertical:hover {"
                "  background:%7;"
                "}")
                .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex())
                .arg(rad)
                .arg(sbTrackHex, sbThumbHex, UiPalette::primaryHex()));
        }

        const QString chkQss = QStringLiteral(
            "QCheckBox { font-family:'%1'; font-size:%2px; color:%3; border:none; background:transparent; spacing:5px; }"
            "QCheckBox::indicator { width:14px; height:14px; }")
            .arg(fontFam)
            .arg(bodyPx)
            .arg(UiPalette::textHex());
        for (QCheckBox* cb : {m_chkError, m_chkWarning, m_chkNormalInfo, m_chkDynamicInfo})
        {
            if (cb)
                cb->setStyleSheet(chkQss);
        }

        if (m_btnClearNormal)
        {
            m_btnClearNormal->setFixedHeight(ctrlH);
            m_btnClearNormal->setStyleSheet(QStringLiteral(
                "QPushButton#mxOutClearNormalBtn {"
                "  font-family:'%1'; font-size:%2px; color:%3; background:%4;"
                "  border:1px solid %5; border-radius:%6px; padding:0 10px;"
                "}"
                "QPushButton#mxOutClearNormalBtn:hover { background:%7; border-color:%8; }"
                "QPushButton#mxOutClearNormalBtn:disabled { color:%9; background:%10; }")
                .arg(fontFam)
                .arg(bodyPx)
                .arg(UiPalette::textHex(), UiPalette::surfaceHex(), UiPalette::borderHex())
                .arg(rad)
                .arg(UiPalette::hoverHex(), UiPalette::focusHex(), UiPalette::disabledHex(), UiPalette::panelHex()));
        }

        if (m_table)
        {
            m_table->verticalHeader()->setDefaultSectionSize(std::max(26, bodyPx + 12));
            m_table->setStyleSheet(QStringLiteral(
                "QTableWidget#mxOutputStructuredTable {"
                "  font-family:'%1'; font-size:%2px; background:%3; alternate-background-color:%4;"
                "  color:%5; gridline-color:%6; border:1px solid %6;"
                "}"
                "QTableWidget#mxOutputStructuredTable::item:selected {"
                "  background:%7; color:%8;"
                "}"
                "QHeaderView::section {"
                "  font-family:'%1'; font-size:%2px; background:%9; color:%5;"
                "  border:none; border-right:1px solid %6; border-bottom:1px solid %6;"
                "  padding:4px 6px; font-weight:normal;"
                "}")
                .arg(fontFam)
                .arg(bodyPx)
                .arg(UiPalette::surfaceHex(), altRowHex, UiPalette::textHex(), UiPalette::borderHex(),
                     UiPalette::selectedHex(), UiPalette::selectedTextHex(), UiPalette::headerHex()));
        }

        if (m_splitter)
        {
            for (int i = 1; i < m_splitter->count(); ++i)
            {
                if (auto* h = qobject_cast<MxCollapsibleSplitterHandle*>(m_splitter->handle(i)))
                    h->applyTheme();
            }
        }
    }
} // namespace MxUi
