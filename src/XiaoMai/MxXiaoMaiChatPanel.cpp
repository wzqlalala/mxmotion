#include "XiaoMai/MxXiaoMaiChatPanel.h"

#include "UiMetrics.h"
#include "UiPalette.h"
#include "mUiMenu.h"

#include <QAbstractTextDocumentLayout>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextOption>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace MxFunctions;

namespace MxXiaoMai
{
    namespace
    {
        // 单行自适应整字省略标签，防止窄面板标题副标发生半字截断
        class ElidedStatusLabel final : public QLabel
        {
        public:
            explicit ElidedStatusLabel(const QString& txt, QWidget* parent = nullptr)
                : QLabel(txt, parent)
            {
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setPen(palette().color(foregroundRole()));
                painter.setFont(font());
                const QRect r = contentsRect();
                if (r.width() <= 2 || text().isEmpty())
                    return;
                const QString elided = painter.fontMetrics().elidedText(text(), Qt::ElideRight, r.width());
                painter.drawText(r, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, elided);
            }
        };

        // 顶栏配置档快切下拉框：空间充足时完整显示，窄宽度下按整字 + "…" 省略不切半字
        class ElidedQuickComboBox final : public QComboBox
        {
        public:
            explicit ElidedQuickComboBox(QWidget* parent = nullptr)
                : QComboBox(parent)
            {
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QStylePainter painter(this);
                painter.setPen(palette().color(QPalette::Text));
                QStyleOptionComboBox opt;
                initStyleOption(&opt);
                const QString fullText = opt.currentText;
                opt.currentText.clear();
                painter.drawComplexControl(QStyle::CC_ComboBox, opt);

                QRect editRect = style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, this);
                editRect.adjust(2, 0, -1, 0);
                if (editRect.width() > 4 && !fullText.isEmpty())
                {
                    const QString elided = painter.fontMetrics().elidedText(fullText, Qt::ElideRight, editRect.width());
                    painter.drawText(editRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, elided);
                }
            }
        };

        enum class LinearIconKind
        {
            Report,
            DockRight,
            UndockFloat,
            Sliders,
            Camera,
            Undo,
            ClearTrash
        };

        // 统一 16px / 1.5px 线宽工程线性图标（随当前主题语义色自动重绘，零花哨 Emoji）
        QIcon makeLinearIcon(LinearIconKind kind, const QColor& stroke)
        {
            QPixmap pm(32, 32);
            pm.setDevicePixelRatio(2.0);
            pm.fill(Qt::transparent);

            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            QPen pen(stroke, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);

            switch (kind)
            {
            case LinearIconKind::Report:
                p.drawRoundedRect(QRectF(3.5, 2.0, 9.0, 12.0), 1.5, 1.5);
                p.drawLine(QPointF(5.5, 5.5), QPointF(10.5, 5.5));
                p.drawLine(QPointF(5.5, 8.2), QPointF(10.5, 8.2));
                p.drawLine(QPointF(5.5, 10.9), QPointF(8.8, 10.9));
                break;
            case LinearIconKind::DockRight:
                p.drawRoundedRect(QRectF(2.0, 3.0, 12.0, 10.0), 1.6, 1.6);
                p.drawLine(QPointF(9.5, 3.2), QPointF(9.5, 12.8));
                break;
            case LinearIconKind::UndockFloat:
                p.drawRoundedRect(QRectF(4.5, 2.5, 9.0, 7.5), 1.4, 1.4);
                p.drawLine(QPointF(2.5, 6.5), QPointF(2.5, 13.0));
                p.drawLine(QPointF(2.5, 13.0), QPointF(10.5, 13.0));
                break;
            case LinearIconKind::Sliders:
                p.drawLine(QPointF(2.5, 4.5), QPointF(13.5, 4.5));
                p.drawEllipse(QPointF(6.0, 4.5), 1.6, 1.6);
                p.drawLine(QPointF(2.5, 8.0), QPointF(13.5, 8.0));
                p.drawEllipse(QPointF(10.5, 8.0), 1.6, 1.6);
                p.drawLine(QPointF(2.5, 11.5), QPointF(13.5, 11.5));
                p.drawEllipse(QPointF(7.2, 11.5), 1.6, 1.6);
                break;
            case LinearIconKind::Camera:
                p.drawRoundedRect(QRectF(2.0, 4.5, 12.0, 8.5), 1.6, 1.6);
                p.drawLine(QPointF(5.5, 4.5), QPointF(6.5, 2.8));
                p.drawLine(QPointF(6.5, 2.8), QPointF(9.5, 2.8));
                p.drawLine(QPointF(9.5, 2.8), QPointF(10.5, 4.5));
                p.drawEllipse(QPointF(8.0, 8.8), 2.2, 2.2);
                break;
            case LinearIconKind::Undo:
                p.drawArc(QRectF(4.0, 4.5, 9.5, 8.0), 0 * 16, 180 * 16);
                p.drawLine(QPointF(3.8, 8.5), QPointF(6.2, 6.2));
                p.drawLine(QPointF(3.8, 8.5), QPointF(6.4, 10.6));
                break;
            case LinearIconKind::ClearTrash:
                p.drawLine(QPointF(3.0, 4.2), QPointF(13.0, 4.2));
                p.drawLine(QPointF(6.2, 2.5), QPointF(9.8, 2.5));
                p.drawRoundedRect(QRectF(4.4, 4.2, 7.2, 9.3), 1.2, 1.2);
                p.drawLine(QPointF(6.8, 6.6), QPointF(6.8, 11.2));
                p.drawLine(QPointF(9.2, 6.6), QPointF(9.2, 11.2));
                break;
            }
            return QIcon(pm);
        }

        // 精确计算自动折行 QLabel 的包裹宽高，避免 QHBoxLayout 中高度收缩裁切末行文字
        void syncWrappedBubbleLabelSize(QLabel* lb, int maxW, int padX, int padY, bool shrinkToIdealWidth)
        {
            if (!lb)
                return;
            QFont f(UiMetrics::uiFontFamily());
            f.setPixelSize(UiMetrics::bodyFontSize());
            QTextDocument doc;
            doc.setDefaultFont(f);
            doc.setDocumentMargin(0.0);
            QTextOption opt;
            opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            doc.setDefaultTextOption(opt);

            const int maxTextW = std::max(100, maxW - padX);
            doc.setTextWidth(maxTextW);
            doc.setPlainText(lb->text());
            const int idealW = static_cast<int>(std::ceil(doc.idealWidth()));
            const int chosenTextW = shrinkToIdealWidth ? std::clamp(idealW + 2, 36, maxTextW) : maxTextW;
            doc.setTextWidth(chosenTextW);
            const int textH = static_cast<int>(std::ceil(doc.size().height()));

            lb->setFixedWidth(std::min(maxW, chosenTextW + padX));
            lb->setFixedHeight(std::max(26, textH + padY));
        }

        // 将工程 Markdown（含围栏代码块、数据表格与三维零件/草图/运动体/柔性体/运动副定位标记）转为富文本 HTML
        QString renderEngineeringMarkdownToHtml(const QString& raw)
        {
            const QString textHex   = UiPalette::textHex();
            const QString hdrCol    = UiPalette::selectedTextHex();
            const QString linkBg    = UiPalette::selectedHex();
            const QString linkFg    = UiPalette::selectedTextHex();
            const QString codeBg    = UiPalette::panelHex();
            const QString codeFg    = UiPalette::textHex();
            const QString borderHex = UiPalette::borderHex();
            const QString thBg      = UiPalette::headerHex();

            auto formatInline = [&](QString s) -> QString {
                s = s.toHtmlEscaped();

                QStringList linkSlots;
                QRegularExpression mdLinkRe(R"(\[([^\]]+)\]\(((?:open|dir|part|sketch|body|flex|joint|drive|spring):[^)]+)\))");
                QString out;
                int lastPos = 0;
                auto it = mdLinkRe.globalMatch(s);
                while (it.hasNext())
                {
                    const auto m = it.next();
                    out += s.mid(lastPos, m.capturedStart() - lastPos);
                    const int slotIdx = linkSlots.size();
                    linkSlots.push_back(QStringLiteral(
                        "<a href='%1' style='background:%2;color:%3;font-weight:600;text-decoration:none;padding:1px 5px;'>%4</a>")
                        .arg(m.captured(2), linkBg, linkFg, m.captured(1)));
                    out += QStringLiteral("@@XMLINK%1@@").arg(slotIdx);
                    lastPos = m.capturedEnd();
                }
                out += s.mid(lastPos);
                s = out;

                // 三维实体芯片链接（在去除反引号前优先捕获如 `零件 #1` 或 零件 #1）
                struct EntityRule { const char* pattern; const char* scheme; };
                static const EntityRule kRules[] = {
                    {R"(`?(零件|部件|Part)\s*#(\d+)`?)",                "part"},
                    {R"(`?(草图|Sketch)\s*#(\d+)`?)",                  "sketch"},
                    {R"(`?(柔性体|自动柔性体|Flex)\s*#(\d+)`?)",         "flex"},
                    {R"(`?(运动体|刚体|Body)\s*#(\d+)`?)",              "body"},
                    {R"(`?(运动副|旋转副|移动副|铰接|Joint)\s*#(\d+)`?)", "joint"},
                    {R"(`?(驱动|关节驱动|Drive)\s*#(\d+)`?)",           "drive"},
                    {R"(`?(弹簧|Spring)\s*#(\d+)`?)",                  "spring"}
                };
                for (const auto& rule : kRules)
                {
                    QRegularExpression re(QString::fromUtf8(rule.pattern));
                    QString next;
                    int lp = 0;
                    auto mit = re.globalMatch(s);
                    while (mit.hasNext())
                    {
                        const auto m = mit.next();
                        next += s.mid(lp, m.capturedStart() - lp);
                        const int slotIdx = linkSlots.size();
                        linkSlots.push_back(QStringLiteral(
                            "<a href='%1:%2' style='background:%3;color:%4;font-weight:600;text-decoration:none;padding:0px 4px;'>%5 #%2</a>")
                            .arg(QString::fromLatin1(rule.scheme), m.captured(2), linkBg, linkFg, m.captured(1)));
                        next += QStringLiteral("@@XMLINK%1@@").arg(slotIdx);
                        lp = m.capturedEnd();
                    }
                    next += s.mid(lp);
                    s = next;
                }

                s.replace(QRegularExpression(R"(\*\*([^*]+)\*\*)"), QStringLiteral("<b>\\1</b>"));
                s.replace(QRegularExpression(R"(`([^`]+)`)"),
                          QStringLiteral("<span style='background:%1;color:%2;padding:0px 4px;font-family:\"%3\";'>\\1</span>")
                              .arg(codeBg, codeFg, UiMetrics::uiFontFamily()));

                for (int k = 0; k < linkSlots.size(); ++k)
                    s.replace(QStringLiteral("@@XMLINK%1@@").arg(k), linkSlots[k]);
                return s;
            };

            const QStringList lines = raw.split(QLatin1Char('\n'));
            // 注意：Qt 5 QTextHtmlParser 不支持无单位 line-height:1.45（会按 1px FixedHeight 截断），必须保持默认自然行距或百分比
            QString html = QStringLiteral("<div style='color:%1;'>").arg(textHex);
            int i = 0;
            while (i < lines.size())
            {
                const QString ln = lines[i];
                const QString tr = ln.trimmed();

                // 1. Fenced code block ```
                if (tr.startsWith(QLatin1String("```")))
                {
                    ++i;
                    QStringList codeLines;
                    while (i < lines.size() && !lines[i].trimmed().startsWith(QLatin1String("```")))
                    {
                        codeLines.push_back(lines[i].toHtmlEscaped());
                        ++i;
                    }
                    if (i < lines.size()) ++i;
                    html += QStringLiteral(
                        "<pre style='background:%1;color:%2;border:1px solid %3;padding:6px 8px;margin:4px 0px;"
                        "font-family:\"%5\";font-size:12px;white-space:pre-wrap;'>%4</pre>")
                        .arg(codeBg, codeFg, borderHex, codeLines.join(QLatin1Char('\n')), UiMetrics::uiFontFamily());
                    continue;
                }

                // 2. Markdown table block
                if (tr.startsWith(QLatin1Char('|')) && tr.endsWith(QLatin1Char('|')) && i + 1 < lines.size())
                {
                    const QString nextTr = lines[i + 1].trimmed();
                    if (nextTr.startsWith(QLatin1Char('|')) && nextTr.contains(QLatin1String("---")))
                    {
                        html += QStringLiteral(
                            "<table width='100%' cellspacing='0' cellpadding='4' "
                            "style='border-collapse:collapse;margin:5px 0px;border:1px solid %1;font-size:12px;'>")
                            .arg(borderHex);
                        auto splitCells = [](const QString& row) {
                            QString inner = row.trimmed();
                            if (inner.startsWith(QLatin1Char('|'))) inner.remove(0, 1);
                            if (inner.endsWith(QLatin1Char('|')))   inner.chop(1);
                            QStringList cs = inner.split(QLatin1Char('|'));
                            for (QString& c : cs) c = c.trimmed();
                            return cs;
                        };
                        html += QStringLiteral("<tr style='background:%1;'>").arg(thBg);
                        for (const QString& hc : splitCells(tr))
                        {
                            html += QStringLiteral("<th style='border:1px solid %1;text-align:left;font-weight:600;'>%2</th>")
                                        .arg(borderHex, formatInline(hc));
                        }
                        html += QStringLiteral("</tr>");
                        i += 2;
                        while (i < lines.size())
                        {
                            const QString rtr = lines[i].trimmed();
                            if (!rtr.startsWith(QLatin1Char('|')) || !rtr.endsWith(QLatin1Char('|')))
                                break;
                            html += QStringLiteral("<tr>");
                            for (const QString& c : splitCells(rtr))
                            {
                                html += QStringLiteral("<td style='border:1px solid %1;font-family:\"%3\";'>%2</td>")
                                            .arg(borderHex, formatInline(c), UiMetrics::uiFontFamily());
                            }
                            html += QStringLiteral("</tr>");
                            ++i;
                        }
                        html += QStringLiteral("</table>");
                        continue;
                    }
                }

                if (tr.startsWith(QLatin1String("### ")))
                {
                    html += QStringLiteral("<div style='color:%1;font-weight:600;margin-top:4px;margin-bottom:2px;'>%2</div>")
                                .arg(hdrCol, formatInline(tr.mid(4)));
                }
                else if (tr.startsWith(QLatin1String("## ")))
                {
                    html += QStringLiteral("<div style='color:%1;font-weight:600;font-size:13px;margin-top:5px;margin-bottom:2px;'>%2</div>")
                                .arg(hdrCol, formatInline(tr.mid(3)));
                }
                else if (tr.startsWith(QLatin1String("- ")) || tr.startsWith(QLatin1String("* ")))
                {
                    html += QStringLiteral("• %1<br/>").arg(formatInline(tr.mid(2)));
                }
                else if (tr.isEmpty())
                {
                    html += QStringLiteral("<br/>");
                }
                else
                {
                    html += formatInline(ln) + QStringLiteral("<br/>");
                }
                ++i;
            }
            while (html.endsWith(QLatin1String("<br/>")))
                html.chop(5);
            html += QStringLiteral("</div>");
            return html;
        }
    } // namespace

    class AutoFitEngineeringBubble final : public QTextBrowser
    {
    public:
        explicit AutoFitEngineeringBubble(int bubbleW, QWidget* parent = nullptr)
            : QTextBrowser(parent)
            , m_bubbleWidth(bubbleW)
        {
            setObjectName(QStringLiteral("mxXmAssistantBubble"));
            setFrameShape(QFrame::NoFrame);
            setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            setOpenLinks(false);
            setOpenExternalLinks(false);
            setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            setLineWrapMode(QTextEdit::FixedPixelWidth);
            QFont baseFont(UiMetrics::uiFontFamily());
            baseFont.setPixelSize(UiMetrics::bodyFontSize());
            baseFont.setStyleStrategy(QFont::PreferAntialias);
            setFont(baseFont);
            document()->setDefaultFont(baseFont);
            document()->setDocumentMargin(2.0);
            QTextOption opt;
            opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            document()->setDefaultTextOption(opt);
        }

        void setHtmlContent(const QString& html)
        {
            m_hasTable = html.contains(QLatin1String("<table"), Qt::CaseInsensitive);
            setHtml(html);
            syncHeight();
        }

        void setBubbleWidth(int w)
        {
            const int clamped = std::max(180, w);
            if (m_bubbleWidth == clamped)
                return;
            m_bubbleWidth = clamped;
            syncHeight();
        }

        void syncHeight()
        {
            if (m_syncingHeight)
                return;
            m_syncingHeight = true;

            const int innerW = std::max(120, m_bubbleWidth - 22);
            setLineWrapColumnOrWidth(innerW);
            document()->setTextWidth(innerW);
            const double docH = document()->size().height();
            const bool needHScroll = document()->idealWidth() > innerW + 4.0;
            const int hExtra = (needHScroll ? 10 : 0) + (m_hasTable ? 24 : 6);
            const int targetH = std::max(38, static_cast<int>(std::ceil(docH)) + 26 + hExtra);
            if (width() != m_bubbleWidth || height() != targetH)
            {
                setFixedSize(m_bubbleWidth, targetH);
                updateGeometry();
            }
            m_syncingHeight = false;
        }

    protected:
        void showEvent(QShowEvent* event) override
        {
            QTextBrowser::showEvent(event);
            syncHeight();
        }

        void changeEvent(QEvent* event) override
        {
            QTextBrowser::changeEvent(event);
            if (event && (event->type() == QEvent::StyleChange ||
                          event->type() == QEvent::FontChange ||
                          event->type() == QEvent::Polish))
            {
                syncHeight();
            }
        }

    private:
        int m_bubbleWidth = 320;
        bool m_syncingHeight = false;
        bool m_hasTable = false;
    };

    MxXiaoMaiChatPanel::MxXiaoMaiChatPanel(const QPixmap& avatar, QWidget* parent)
        : QWidget(parent)
        , m_avatar(avatar)
    {
        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);

        m_cardFrame = new QFrame(this);
        m_cardFrame->setObjectName(QStringLiteral("mxXmChatCard"));
        outer->addWidget(m_cardFrame);

        auto* cv = new QVBoxLayout(m_cardFrame);
        cv->setContentsMargins(0, 0, 0, 0);
        cv->setSpacing(0);

        // 1. 顶部克制工程标题带
        m_headerFrame = new QFrame(m_cardFrame);
        m_headerFrame->setObjectName(QStringLiteral("mxXmHeaderBand"));
        auto* hdr = new QHBoxLayout(m_headerFrame);
        hdr->setContentsMargins(6, 5, 6, 5);
        hdr->setSpacing(2);

        m_avatarBadge = new QLabel(m_headerFrame);
        m_avatarBadge->setObjectName(QStringLiteral("mxXmAvatarBadge"));
        m_avatarBadge->setFixedSize(26, 26);
        m_avatarBadge->setAlignment(Qt::AlignCenter);
        m_avatarBadge->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        if (!m_avatar.isNull())
            m_avatarBadge->setPixmap(m_avatar.scaled(22, 22, Qt::KeepAspectRatio, Qt::SmoothTransformation));

        auto* titleRow = new QHBoxLayout();
        titleRow->setContentsMargins(2, 0, 2, 0);
        titleRow->setSpacing(5);

        m_statusDot = new QLabel(m_headerFrame);
        m_statusDot->setFixedSize(7, 7);
        m_statusDot->setToolTip(m_idleBadgeText);

        m_titleLbl = new QLabel(QStringLiteral("小迈智能体"), m_headerFrame);
        m_titleLbl->setObjectName(QStringLiteral("mxXmHeaderTitle"));
        m_titleLbl->setMinimumWidth(0);
        m_titleLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_titleLbl->setToolTip(m_idleBadgeText);
        m_subLbl = nullptr;

        titleRow->addWidget(m_statusDot);
        titleRow->addWidget(m_titleLbl, 1);

        auto makeHdrBtn = [this](const QString& text, const QString& tip) {
            auto* b = new QPushButton(text, m_headerFrame);
            b->setObjectName(QStringLiteral("mxXmHdrBtn"));
            b->setFixedHeight(24);
            b->setMinimumWidth(0);
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(tip);
            return b;
        };

        m_btnReport   = makeHdrBtn(QStringLiteral("报告"), QStringLiteral("打开多模板 Word / PDF / HTML 分析计算书生成器"));
        m_btnDockMode = makeHdrBtn(QStringLiteral("停靠"), QStringLiteral("在右侧停靠副驾驶窗与悬浮六关节伴侣间无缝切换"));
        m_btnWideMode = makeHdrBtn(QStringLiteral("宽屏"), QStringLiteral("在紧凑视图与宽屏副驾驶视图间切换"));
        m_btnConfig   = makeHdrBtn(QStringLiteral("模型"), QStringLiteral("配置云端兼容接口或本地 Ollama / 内网 vLLM 大模型"));
        m_btnClear    = makeHdrBtn(QString(),             QStringLiteral("清空当前会话与上下文历史"));
        m_btnClear->setFixedSize(23, 23);

        m_btnClose = new QToolButton(m_headerFrame);
        m_btnClose->setObjectName(QStringLiteral("mxXmCloseBtn"));
        m_btnClose->setText(QStringLiteral("×"));
        m_btnClose->setFixedSize(22, 23);
        m_btnClose->setCursor(Qt::PointingHandCursor);
        m_btnClose->setToolTip(QStringLiteral("收起小迈面板，快捷键 F2"));

        hdr->addWidget(m_avatarBadge);
        hdr->addLayout(titleRow, 1);
        hdr->addWidget(m_btnReport);
        hdr->addWidget(m_btnDockMode);
        hdr->addWidget(m_btnWideMode);
        hdr->addWidget(m_btnConfig);
        hdr->addWidget(m_btnClear);
        hdr->addWidget(m_btnClose);
        cv->addWidget(m_headerFrame);

        connect(m_btnReport, &QPushButton::clicked, this, [this] {
            if (onQuickAction) onQuickAction(QStringLiteral("report"));
        });
        connect(m_btnDockMode, &QPushButton::clicked, this, [this] {
            if (onToggleDockMode) onToggleDockMode();
        });
        connect(m_btnWideMode, &QPushButton::clicked, this, [this] {
            setWidePresentation(!m_widePresentation);
            if (onToggleWideMode) onToggleWideMode(m_widePresentation);
        });
        connect(m_btnConfig, &QPushButton::clicked, this, [this] {
            if (onOpenConfig) onOpenConfig();
        });
        connect(m_btnClear, &QPushButton::clicked, this, [this] {
            if (onClearHistory)
                onClearHistory();
            else
                clearConversation();
        });
        connect(m_btnClose, &QToolButton::clicked, this, [this] {
            if (onCloseRequested) onCloseRequested();
        });

        // 1B. 紧凑多会话管理与多 AI 配置档快切栏（单行 28px，不挤压 1080p 对话视口高度）
        m_sessionBarFrame = new QFrame(m_cardFrame);
        m_sessionBarFrame->setObjectName(QStringLiteral("mxXmSessionBar"));
        m_sessionBarFrame->setFixedHeight(28);
        auto* sbLay = new QHBoxLayout(m_sessionBarFrame);
        sbLay->setContentsMargins(8, 3, 6, 3);
        sbLay->setSpacing(4);

        m_btnSessionDrawer = new QPushButton(QStringLiteral("会话: 新对话"), m_sessionBarFrame);
        m_btnSessionDrawer->setObjectName(QStringLiteral("mxXmSessionDrawerBtn"));
        m_btnSessionDrawer->setFixedHeight(22);
        m_btnSessionDrawer->setMinimumWidth(0);
        m_btnSessionDrawer->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_btnSessionDrawer->setCursor(Qt::PointingHandCursor);
        m_btnSessionDrawer->setToolTip(QStringLiteral("展开或收起历史对话列表，支持搜索、切换、置顶、重命名与删除历史会话"));

        m_btnNewSession = new QPushButton(QStringLiteral("新建"), m_sessionBarFrame);
        m_btnNewSession->setObjectName(QStringLiteral("mxXmHdrBtn"));
        m_btnNewSession->setFixedHeight(22);
        m_btnNewSession->setCursor(Qt::PointingHandCursor);
        m_btnNewSession->setToolTip(QStringLiteral("开启一段全新的工程对话，当前会话自动归档保存"));

        m_profileQuickCombo = new ElidedQuickComboBox(m_sessionBarFrame);
        m_profileQuickCombo->setObjectName(QStringLiteral("mxXmProfileQuickCombo"));
        m_profileQuickCombo->setFixedHeight(22);
        m_profileQuickCombo->setMinimumWidth(92);
        m_profileQuickCombo->setMaximumWidth(164);
        m_profileQuickCombo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        m_profileQuickCombo->setCursor(Qt::PointingHandCursor);
        m_profileQuickCombo->setToolTip(QStringLiteral("一键切换当前使用的模型配置档，支持云端、本地 Ollama、内网 vLLM 与离线确定性内核"));

        m_btnSessionMore = new QPushButton(QStringLiteral("⋯"), m_sessionBarFrame);
        m_btnSessionMore->setObjectName(QStringLiteral("mxXmHdrBtn"));
        m_btnSessionMore->setFixedSize(24, 22);
        m_btnSessionMore->setCursor(Qt::PointingHandCursor);
        m_btnSessionMore->setToolTip(QStringLiteral("会话管理菜单：重命名、置顶、导出 Markdown/JSON、清空或删除会话"));

        sbLay->addWidget(m_btnSessionDrawer, 1);
        sbLay->addWidget(m_btnNewSession, 0);
        sbLay->addWidget(m_profileQuickCombo, 0);
        sbLay->addWidget(m_btnSessionMore, 0);
        cv->addWidget(m_sessionBarFrame);

        // 1C. 可折叠历史会话管理抽屉（默认隐藏，点击“会话:”展开）
        m_sessionDrawerFrame = new QFrame(m_cardFrame);
        m_sessionDrawerFrame->setObjectName(QStringLiteral("mxXmSessionDrawer"));
        m_sessionDrawerFrame->setVisible(false);
        auto* sdv = new QVBoxLayout(m_sessionDrawerFrame);
        sdv->setContentsMargins(8, 5, 8, 6);
        sdv->setSpacing(4);

        auto* sdTopRow = new QHBoxLayout();
        sdTopRow->setSpacing(4);
        m_sessionSearchEdit = new QLineEdit(m_sessionDrawerFrame);
        m_sessionSearchEdit->setObjectName(QStringLiteral("mxXmSessionSearchEdit"));
        m_sessionSearchEdit->setPlaceholderText(QStringLiteral("搜索历史对话标题或内容摘要…"));
        m_sessionSearchEdit->setClearButtonEnabled(true);
        m_sessionSearchEdit->setFixedHeight(24);
        auto* btnCollapseSessions = new QPushButton(QStringLiteral("收起"), m_sessionDrawerFrame);
        btnCollapseSessions->setObjectName(QStringLiteral("mxXmHdrBtn"));
        btnCollapseSessions->setFixedHeight(24);
        btnCollapseSessions->setCursor(Qt::PointingHandCursor);
        btnCollapseSessions->setToolTip(QStringLiteral("收起历史会话管理抽屉"));
        sdTopRow->addWidget(m_sessionSearchEdit, 1);
        sdTopRow->addWidget(btnCollapseSessions, 0);
        sdv->addLayout(sdTopRow);

        m_sessionListWidget = new QListWidget(m_sessionDrawerFrame);
        m_sessionListWidget->setObjectName(QStringLiteral("mxXmSessionList"));
        m_sessionListWidget->setFixedHeight(148);
        m_sessionListWidget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_sessionListWidget->setContextMenuPolicy(Qt::CustomContextMenu);
        sdv->addWidget(m_sessionListWidget);
        cv->addWidget(m_sessionDrawerFrame);

        connect(m_btnSessionDrawer, &QPushButton::clicked, this, [this] {
            setSessionDrawerExpanded(!isSessionDrawerExpanded());
        });
        connect(btnCollapseSessions, &QPushButton::clicked, this, [this] {
            setSessionDrawerExpanded(false);
        });
        connect(m_btnNewSession, &QPushButton::clicked, this, [this] {
            setSessionDrawerExpanded(false);
            if (onNewSessionRequested)
                onNewSessionRequested();
        });
        connect(m_profileQuickCombo, qOverload<int>(&QComboBox::activated), this, [this](int idx) {
            if (idx < 0 || idx >= m_profileQuickCombo->count())
                return;
            const QString pid = m_profileQuickCombo->itemData(idx).toString();
            if (pid == QLatin1String("__manage_profiles__"))
            {
                // 还原为当前激活配置项并弹出多配置管理窗口
                const QString curAct = m_profileQuickCombo->property("mxActiveProfileId").toString();
                const int restoreIdx = m_profileQuickCombo->findData(curAct);
                if (restoreIdx >= 0)
                {
                    QSignalBlocker blk(m_profileQuickCombo);
                    m_profileQuickCombo->setCurrentIndex(restoreIdx);
                }
                if (onOpenConfig)
                    onOpenConfig();
                return;
            }
            if (!pid.isEmpty() && onSelectProfile)
                onSelectProfile(pid);
        });
        connect(m_sessionSearchEdit, &QLineEdit::textChanged, this, [this](const QString&) {
            rebuildFilteredSessionList();
        });
        connect(m_sessionListWidget, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
            if (!it)
                return;
            const QString sid = it->data(Qt::UserRole).toString();
            if (sid.isEmpty())
                return;
            setSessionDrawerExpanded(false);
            if (sid != m_activeSessionId && onSwitchSessionRequested)
                onSwitchSessionRequested(sid);
        });
        connect(m_sessionListWidget, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QListWidgetItem* it = m_sessionListWidget->itemAt(pos);
            if (!it)
                return;
            const QString sid = it->data(Qt::UserRole).toString();
            const bool isPinned = it->data(Qt::UserRole + 1).toBool();
            if (sid.isEmpty())
                return;
            mUiMenu menu(this);
            menu.addAction(QStringLiteral("切换至该会话"), this, [this, sid] {
                setSessionDrawerExpanded(false);
                if (onSwitchSessionRequested) onSwitchSessionRequested(sid);
            });
            menu.addAction(QStringLiteral("重命名该会话…"), this, [this, sid] {
                if (onRenameSessionRequested) onRenameSessionRequested(sid);
            });
            menu.addAction(isPinned ? QStringLiteral("取消置顶") : QStringLiteral("置顶该会话"), this, [this, sid, isPinned] {
                if (onPinSessionRequested) onPinSessionRequested(sid, !isPinned);
            });
            menu.addSeparator();
            menu.addAction(QStringLiteral("删除该会话"), this, [this, sid] {
                if (onDeleteSessionRequested) onDeleteSessionRequested(sid);
            });
            menu.exec(m_sessionListWidget->viewport()->mapToGlobal(pos));
        });
        connect(m_btnSessionMore, &QPushButton::clicked, this, [this] {
            mUiMenu menu(this);
            menu.addAction(QStringLiteral("新建对话会话"), this, [this] {
                setSessionDrawerExpanded(false);
                if (onNewSessionRequested) onNewSessionRequested();
            });
            QAction* actDrawer = menu.addAction(QStringLiteral("展开历史会话管理列表"));
            actDrawer->setCheckable(true);
            actDrawer->setChecked(isSessionDrawerExpanded());
            connect(actDrawer, &QAction::triggered, this, [this](bool on) {
                setSessionDrawerExpanded(on);
            });

            const QString curSid = m_activeSessionId;
            bool curPinned = false;
            for (const auto& e : m_cachedSessionEntries)
            {
                if (e.sessionId == curSid) { curPinned = e.pinned; break; }
            }
            if (!curSid.isEmpty())
            {
                menu.addAction(QStringLiteral("重命名当前会话…"), this, [this, curSid] {
                    if (onRenameSessionRequested) onRenameSessionRequested(curSid);
                });
                menu.addAction(curPinned ? QStringLiteral("取消置顶当前会话") : QStringLiteral("置顶当前会话"), this, [this, curSid, curPinned] {
                    if (onPinSessionRequested) onPinSessionRequested(curSid, !curPinned);
                });
            }
            menu.addSeparator();
            menu.addAction(QStringLiteral("导出当前对话为 Markdown .md…"), this, [this] {
                if (onExportSessionRequested) onExportSessionRequested(true);
            });
            menu.addAction(QStringLiteral("导出当前对话为 JSON .json…"), this, [this] {
                if (onExportSessionRequested) onExportSessionRequested(false);
            });
            menu.addSeparator();
            menu.addAction(QStringLiteral("清空当前会话消息"), this, [this] {
                if (onClearHistory) onClearHistory();
            });
            if (!curSid.isEmpty())
            {
                menu.addAction(QStringLiteral("删除当前会话"), this, [this, curSid] {
                    if (onDeleteSessionRequested) onDeleteSessionRequested(curSid);
                });
            }
            menu.exec(m_btnSessionMore->mapToGlobal(QPoint(0, m_btnSessionMore->height() + 2)));
        });

        // 2. 领域分段导航栏 (全部 | 几何草图 | 有限元网格 | 多体机电液 | 求解后处理)
        auto* bodyHost = new QWidget(m_cardFrame);
        auto* bv = new QVBoxLayout(bodyHost);
        bv->setContentsMargins(8, 6, 8, 6);
        bv->setSpacing(5);

        auto* segFrame = new QFrame(bodyHost);
        segFrame->setObjectName(QStringLiteral("mxXmDomainBar"));
        auto* segLay = new QHBoxLayout(segFrame);
        segLay->setContentsMargins(2, 2, 2, 2);
        segLay->setSpacing(2);

        const QStringList domainNames{
            QStringLiteral("全栈"),
            QStringLiteral("几何"),
            QStringLiteral("网格"),
            QStringLiteral("多体"),
            QStringLiteral("求解")
        };
        for (int di = 0; di < domainNames.size(); ++di)
        {
            auto* tb = new QPushButton(domainNames[di], segFrame);
            tb->setObjectName(QStringLiteral("mxXmDomainTab"));
            tb->setCheckable(true);
            tb->setChecked(di == 0);
            tb->setFixedHeight(22);
            tb->setMinimumWidth(0);
            tb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            tb->setCursor(Qt::PointingHandCursor);
            tb->setToolTip(QStringLiteral("切换快捷指令分类至 %1 领域").arg(domainNames[di]));
            connect(tb, &QPushButton::clicked, this, [this, di] {
                rebuildQuickChipsForDomain(di);
            });
            m_domainTabs.push_back(tb);
            segLay->addWidget(tb, 1);
        }
        bv->addWidget(segFrame);

        m_chipHost = new QWidget(bodyHost);
        m_chipGrid = new QGridLayout(m_chipHost);
        m_chipGrid->setContentsMargins(0, 0, 0, 0);
        m_chipGrid->setHorizontalSpacing(5);
        m_chipGrid->setVerticalSpacing(4);
        bv->addWidget(m_chipHost);

        // 2B. v2 紧凑 6 阶段 MBD SOP 进度条（默认常驻精简展示，点击可直接触发对应阶段或切入引导）
        m_sopBarFrame = new QFrame(bodyHost);
        m_sopBarFrame->setObjectName(QStringLiteral("mxXmSopBar"));
        auto* sopGrid = new QGridLayout(m_sopBarFrame);
        sopGrid->setContentsMargins(4, 4, 4, 4);
        sopGrid->setHorizontalSpacing(4);
        sopGrid->setVerticalSpacing(4);
        const QStringList defaultStageLabels{
            QStringLiteral("1.模型感知"), QStringLiteral("2.机构工况"), QStringLiteral("3.模型检查"),
            QStringLiteral("4.求解看护"), QStringLiteral("5.指标校核"), QStringLiteral("6.报告导出")
        };
        for (int si = 0; si < defaultStageLabels.size(); ++si)
        {
            auto* sb = new QPushButton(defaultStageLabels[si], m_sopBarFrame);
            sb->setObjectName(QStringLiteral("mxXmSopChip"));
            sb->setProperty("sopState", QStringLiteral("pending"));
            sb->setFixedHeight(22);
            sb->setMinimumWidth(0);
            sb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            sb->setCursor(Qt::PointingHandCursor);
            sb->setToolTip(QStringLiteral("执行或跳转至多体标准建模流程阶段：%1").arg(defaultStageLabels[si]));
            connect(sb, &QPushButton::clicked, this, [this, si] {
                if (onSopStageClicked) onSopStageClicked(si);
            });
            m_sopStageButtons.push_back(sb);
            sopGrid->addWidget(sb, si / 3, si % 3);
        }
        bv->addWidget(m_sopBarFrame);

        // 3. 消息滚动区
        m_scrollArea = new QScrollArea(bodyHost);
        m_scrollArea->setWidgetResizable(true);
        m_scrollArea->setFrameShape(QFrame::NoFrame);
        m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scrollArea->setMinimumHeight(140);

        m_msgHost = new QWidget(m_scrollArea);
        m_msgHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_msgLayout = new QVBoxLayout(m_msgHost);
        m_msgLayout->setContentsMargins(0, 2, 4, 6);
        m_msgLayout->setSpacing(8);
        m_msgLayout->setAlignment(Qt::AlignTop);
        m_scrollArea->setWidget(m_msgHost);
        bv->addWidget(m_scrollArea, 1);

        // 3B. v2 底部可折叠专家脚本审计与多步回滚抽屉
        m_scriptDrawerFrame = new QFrame(bodyHost);
        m_scriptDrawerFrame->setObjectName(QStringLiteral("mxXmScriptDrawer"));
        auto* sdV = new QVBoxLayout(m_scriptDrawerFrame);
        sdV->setContentsMargins(6, 4, 6, 4);
        sdV->setSpacing(4);

        auto* sdHdr = new QHBoxLayout();
        sdHdr->setContentsMargins(0, 0, 0, 0);
        sdHdr->setSpacing(6);
        m_scriptDrawerToggle = new QPushButton(QStringLiteral("脚本记录 · 0条 · 可回滚 0"), m_scriptDrawerFrame);
        m_scriptDrawerToggle->setObjectName(QStringLiteral("mxXmScriptToggle"));
        m_scriptDrawerToggle->setCursor(Qt::PointingHandCursor);
        m_scriptDrawerToggle->setFixedHeight(22);
        m_scriptDrawerToggle->setMinimumWidth(0);
        m_scriptDrawerToggle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_scriptDrawerToggle->setToolTip(QStringLiteral("展开或收起已执行建模事务脚本记录与多步回滚抽屉"));

        m_btnExportScript = new QPushButton(QStringLiteral("导出 .py"), m_scriptDrawerFrame);
        m_btnExportScript->setObjectName(QStringLiteral("mxXmHdrBtn"));
        m_btnExportScript->setFixedHeight(22);
        m_btnExportScript->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        m_btnExportScript->setCursor(Qt::PointingHandCursor);
        m_btnExportScript->setToolTip(QStringLiteral("将本会话已执行的可复现建模与修复宏导出为 Python MCP 脚本"));

        sdHdr->addWidget(m_scriptDrawerToggle, 1);
        sdHdr->addWidget(m_btnExportScript);
        sdV->addLayout(sdHdr);

        m_scriptDrawerBody = new QWidget(m_scriptDrawerFrame);
        m_scriptDrawerBody->setVisible(false);
        auto* sBodyScroll = new QScrollArea(m_scriptDrawerBody);
        sBodyScroll->setWidgetResizable(true);
        sBodyScroll->setFrameShape(QFrame::NoFrame);
        sBodyScroll->setFixedHeight(60);
        auto* sListHost = new QWidget(sBodyScroll);
        m_scriptListLayout = new QVBoxLayout(sListHost);
        m_scriptListLayout->setContentsMargins(0, 2, 0, 2);
        m_scriptListLayout->setSpacing(3);
        sBodyScroll->setWidget(sListHost);
        auto* sBodyLay = new QVBoxLayout(m_scriptDrawerBody);
        sBodyLay->setContentsMargins(0, 0, 0, 0);
        sBodyLay->addWidget(sBodyScroll);
        sdV->addWidget(m_scriptDrawerBody);
        bv->addWidget(m_scriptDrawerFrame);

        connect(m_scriptDrawerToggle, &QPushButton::clicked, this, [this] {
            setScriptDrawerExpanded(!isScriptDrawerExpanded());
        });
        connect(m_btnExportScript, &QPushButton::clicked, this, [this] {
            if (onExportScriptRequested) onExportScriptRequested();
        });

        // 4. 底部复合输入器 (/ 剧本菜单 + 视口多模态开关 + 输入框 + 发送/停止)
        m_composerFrame = new QFrame(bodyHost);
        m_composerFrame->setObjectName(QStringLiteral("mxXmComposer"));
        auto* inRow = new QHBoxLayout(m_composerFrame);
        inRow->setContentsMargins(6, 4, 6, 4);
        inRow->setSpacing(6);

        m_btnSlash = new QPushButton(QStringLiteral("/"), m_composerFrame);
        m_btnSlash->setObjectName(QStringLiteral("mxXmSlashBtn"));
        m_btnSlash->setFixedSize(26, 26);
        m_btnSlash->setCursor(Qt::PointingHandCursor);
        m_btnSlash->setToolTip(QStringLiteral("工程快捷剧本菜单，含几何建模、草图拉伸、网格剖分、多体刚柔耦合与参数扫描"));

        m_btnVisionSnap = new QPushButton(QStringLiteral("视口"), m_composerFrame);
        m_btnVisionSnap->setObjectName(QStringLiteral("mxXmVisionBtn"));
        m_btnVisionSnap->setCheckable(true);
        m_btnVisionSnap->setFixedHeight(26);
        m_btnVisionSnap->setMinimumWidth(0);
        m_btnVisionSnap->setCursor(Qt::PointingHandCursor);
        m_btnVisionSnap->setToolTip(QStringLiteral("开启后向视觉大模型发送本轮指令时自动附带当前三维视口高清渲染画面"));

        m_inputEdit = new QLineEdit(m_composerFrame);
        m_inputEdit->setObjectName(QStringLiteral("mxXmInput"));
        m_inputEdit->setMinimumWidth(0);
        m_inputEdit->setPlaceholderText(QStringLiteral("输入建模/仿真需求，键入 / 调剧本..."));

        m_btnSend = new QPushButton(QStringLiteral("发送"), m_composerFrame);
        m_btnSend->setObjectName(QStringLiteral("mxXmSendBtn"));
        m_btnSend->setFixedSize(48, 26);
        m_btnSend->setCursor(Qt::PointingHandCursor);
        m_btnSend->setToolTip(QStringLiteral("发送当前工程指令，快捷键 Enter"));

        inRow->addWidget(m_btnSlash);
        inRow->addWidget(m_btnVisionSnap);
        inRow->addWidget(m_inputEdit, 1);
        inRow->addWidget(m_btnSend);
        bv->addWidget(m_composerFrame);

        cv->addWidget(bodyHost, 1);

        auto showSlashMenu = [this] {
            mUiMenu menu(this);
            struct SlashItem { const char* title; const char* payload; bool directQuick; };
            static const SlashItem kItems[] = {
                {"/体检    全栈检查几何零件、有限元网格与多体自由度",             "diagnose",       true},
                {"/几何    自动构建带孔与圆角的参数化轴承支座实体",               "geo-wizard",     true},
                {"/草图    在 XY 基准面绘制五孔法兰约束草图并拉伸成体",           "sketch-extrude", true},
                {"/网格    并行剖分当前装配体四面体网格并输出雅可比质量",         "mesh-all",       true},
                {"/建机构  从三维 CAD 装配一键生成运动体与同轴旋转副",            "cad-to-motion",  true},
                {"/刚转柔  将活动运动体转为 Craig-Bampton 柔性体并提取模态频率",  "rigid-to-flex",  true},
                {"/原理图  打开二维交互机电液回路原理图工作台",                   "mp-schematic",   true},
                {"/求解    立即执行当前方案多体/刚柔/机电液耦合求解",             "solve",          true},
                {"/解读    统计全部已求解响应通道峰值与均方根排行榜",             "interpret",      true},
                {"/扫参    执行多水平刚度/质量自动参数扫描批算对比",              "sweep",          true},
                {"/报告    打开多模板 Word / PDF / HTML 签审计算书生成器",        "report",         true},
                {"/自定义建模  用草图与布尔特征从零建立机械零件并划分网格...",    "请清空工作区，在 XY 平面绘制 120x80 中心矩形与半径 18 中心圆孔草图，拉伸 24mm 生成法兰底座，对立边倒圆角 4mm，并为其剖分 6mm 四面体有限元网格。", false}
            };
            for (const auto& it : kItems)
            {
                const QString payload = QString::fromUtf8(it.payload);
                const bool direct = it.directQuick;
                menu.addAction(QString::fromUtf8(it.title), this, [this, payload, direct] {
                    if (direct)
                    {
                        m_inputEdit->clear();
                        if (onQuickAction) onQuickAction(payload);
                    }
                    else
                    {
                        m_inputEdit->setText(payload);
                        m_inputEdit->setFocus();
                        m_inputEdit->selectAll();
                    }
                });
            }
            const QPoint anchor = m_btnSlash->mapToGlobal(QPoint(0, 0));
            const QSize sh = menu.sizeHint();
            menu.exec(QPoint(anchor.x(), anchor.y() - sh.height() - 4));
        };

        connect(m_btnSlash, &QPushButton::clicked, this, showSlashMenu);
        connect(m_inputEdit, &QLineEdit::textEdited, this, [this, showSlashMenu](const QString& t) {
            if (t == QLatin1String("/"))
            {
                m_inputEdit->clear();
                showSlashMenu();
            }
        });

        auto triggerSendOrCancel = [this] {
            if (m_streaming)
            {
                if (onCancelStream) onCancelStream();
                return;
            }
            const QString txt = m_inputEdit->text().trimmed();
            if (txt.isEmpty())
                return;
            m_inputEdit->clear();
            if (onSendPrompt)
                onSendPrompt(txt, m_btnVisionSnap->isChecked());
        };
        connect(m_btnSend,   &QPushButton::clicked, this, triggerSendOrCancel);
        connect(m_inputEdit, &QLineEdit::returnPressed, this, triggerSendOrCancel);

        rebuildQuickChipsForDomain(0);
        syncThemeFromPalette();

        addMessage(QStringLiteral(
            "你好，我是 **小迈** 工程智能体，支持三维几何造型、参数约束草图、四面体网格剖分与多体机电液耦合仿真。"),
            false);
    }

    void MxXiaoMaiChatPanel::rebuildQuickChipsForDomain(int domainIndex)
    {
        m_activeDomainIndex = std::clamp(domainIndex, 0, std::max(0, m_domainTabs.size() - 1));
        for (int i = 0; i < m_domainTabs.size(); ++i)
            m_domainTabs[i]->setChecked(i == m_activeDomainIndex);

        for (QPushButton* b : m_chipButtons)
        {
            m_chipGrid->removeWidget(b);
            b->hide();
            b->setParent(nullptr);
            b->deleteLater();
        }
        m_chipButtons.clear();

        struct ChipSpec { const char* label; const char* keyOrPrompt; bool isQuickKey; };
        QVector<ChipSpec> specs;
        if (m_activeDomainIndex == 0)
        {
            specs = {
                {"全栈体检",   "diagnose",      true},
                {"几何支座",   "geo-wizard",    true},
                {"一键体网格", "mesh-all",      true},
                {"CAD建机构",  "cad-to-motion", true},
                {"刚体转柔体", "rigid-to-flex", true},
                {"立即求解",   "solve",         true}
            };
        }
        else if (m_activeDomainIndex == 1)
        {
            specs = {
                {"轴承座特征建模", "geo-wizard",     true},
                {"草图拉伸五孔盘", "sketch-extrude", true},
                {"长方体 100×60×24","创建一个长 100 宽 60 高 24 的长方体", false},
                {"立边倒圆角 R3",  "对当前零件倒圆角 3mm",                false}
            };
        }
        else if (m_activeDomainIndex == 2)
        {
            specs = {
                {"全装配四面体网格", "mesh-all",             true},
                {"精细 5mm 体网格",  "划分 5mm 四面体网格",  false},
                {"刚转柔耦合网格",   "rigid-to-flex",        true},
                {"全栈网格体检",     "diagnose",             true}
            };
        }
        else if (m_activeDomainIndex == 3)
        {
            specs = {
                {"CAD一键建机构",  "cad-to-motion", true},
                {"刚转柔模态提取", "rigid-to-flex", true},
                {"自由度雅可比诊断","diagnose",     true},
                {"机电液回路图",   "mp-schematic",  true}
            };
        }
        else
        {
            specs = {
                {"立即求解",       "solve",     true},
                {"通道峰值排行榜", "interpret", true},
                {"动应力变形云图", "contour",   true},
                {"多组自动扫参",   "sweep",     true}
            };
        }

        const int cols = (specs.size() >= 6) ? 3 : 2;
        for (int i = 0; i < specs.size(); ++i)
        {
            auto* b = new QPushButton(QString::fromUtf8(specs[i].label), m_chipHost);
            b->setObjectName(QStringLiteral("mxXmChipBtn"));
            b->setFixedHeight(24);
            b->setMinimumWidth(0);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            b->setCursor(Qt::PointingHandCursor);
            const QString payload = QString::fromUtf8(specs[i].keyOrPrompt);
            const bool isQuick = specs[i].isQuickKey;
            b->setToolTip(isQuick
                ? QStringLiteral("一键执行快捷动作：%1").arg(QString::fromUtf8(specs[i].label))
                : QStringLiteral("发送预设工程指令：%1").arg(payload));
            connect(b, &QPushButton::clicked, this, [this, payload, isQuick] {
                if (isQuick)
                {
                    if (onQuickAction) onQuickAction(payload);
                }
                else
                {
                    if (onSendPrompt) onSendPrompt(payload, false);
                }
            });
            m_chipButtons.push_back(b);
            m_chipGrid->addWidget(b, i / cols, i % cols);
        }
    }

    void MxXiaoMaiChatPanel::syncThemeFromPalette()
    {
        const QString borderRule = m_dockedPresentation
            ? QStringLiteral("border:none; border-left:1px solid %1; border-radius:0px;").arg(UiPalette::borderHex())
            : QStringLiteral("border:1px solid %1; border-top:2px solid %2; border-radius:4px;")
                  .arg(UiPalette::borderHex(), UiPalette::primaryHex());
        const QString hdrRadius = m_dockedPresentation
            ? QStringLiteral("border-radius:0px;")
            : QStringLiteral("border-top-left-radius:4px; border-top-right-radius:4px;");

        const QString qss = QStringLiteral(
            "QFrame#mxXmChatCard { background-color:%1; %2 }"
            "QFrame#mxXmHeaderBand { background-color:%3; border-bottom:1px solid %4; %5 }"
            "QLabel#mxXmAvatarBadge { background-color:%6; border:1px solid %4; border-radius:4px; }"
            "QLabel#mxXmHeaderTitle { color:%7; font-size:13px; font-weight:600; background:transparent; }"
            "QLabel#mxXmHeaderSub { color:%8; font-size:12px; background:transparent; }"
            "QScrollArea, QWidget { background:transparent; color:%7; font-family:'%18'; font-size:12px; }"
            "QToolTip { background-color:%1; color:%7; border:1px solid %4; border-radius:3px; padding:4px 8px; font-family:'%18'; font-size:12px; }"
            "QPushButton#mxXmHdrBtn {"
            "  background-color:%1; color:%9; border:1px solid %4; border-radius:4px; padding:0 3px; min-width:0px; font-size:12px; font-weight:400;"
            "}"
            "QPushButton#mxXmHdrBtn:hover { background-color:%10; border-color:%11; color:%12; }"
            "QFrame#mxXmSessionBar { background-color:%14; border-bottom:1px solid %4; }"
            "QPushButton#mxXmSessionDrawerBtn {"
            "  text-align:left; background-color:%1; color:%7; border:1px solid %4; border-radius:4px; padding:0 5px; min-width:0px; font-size:12px; font-weight:600;"
            "}"
            "QPushButton#mxXmSessionDrawerBtn:hover { background-color:%10; border-color:%11; color:%12; }"
            "QComboBox#mxXmProfileQuickCombo {"
            "  background-color:%1; color:%7; border:1px solid %4; border-radius:4px; padding:0 15px 0 5px; font-size:12px;"
            "}"
            "QComboBox#mxXmProfileQuickCombo::drop-down {"
            "  subcontrol-origin:padding; subcontrol-position:top right; width:14px; border:none;"
            "}"
            "QComboBox#mxXmProfileQuickCombo:hover { border-color:%11; }"
            "QFrame#mxXmSessionDrawer { background-color:%14; border-bottom:1px solid %4; }"
            "QLineEdit#mxXmSessionSearchEdit { background-color:%1; color:%7; border:1px solid %4; border-radius:4px; padding:1px 6px; font-size:12px; }"
            "QListWidget#mxXmSessionList { background-color:%1; color:%7; border:1px solid %4; border-radius:4px; padding:2px; font-size:12px; }"
            "QListWidget#mxXmSessionList::item { padding:4px 6px; border-bottom:1px solid %4; border-radius:3px; }"
            "QListWidget#mxXmSessionList::item:selected { background-color:%6; color:%12; border:1px solid %11; }"
            "QToolButton#mxXmCloseBtn { background:transparent; border:1px solid transparent; border-radius:4px; color:%8; font-size:14px; font-weight:600; }"
            "QToolButton#mxXmCloseBtn:hover { background-color:%13; color:#FFFFFF; }"
            "QFrame#mxXmDomainBar { background-color:%14; border:1px solid %4; border-radius:5px; }"
            "QPushButton#mxXmDomainTab {"
            "  background:transparent; color:%9; border:none; border-radius:4px; padding:0 4px; min-width:0px; font-size:12px; font-weight:400;"
            "}"
            "QPushButton#mxXmDomainTab:hover { color:%7; }"
            "QPushButton#mxXmDomainTab:checked { background-color:%1; color:%12; font-weight:600; }"
            "QPushButton#mxXmChipBtn {"
            "  background-color:%1; color:%7; border:1px solid %4; border-radius:4px; padding:0 6px; min-width:0px; font-size:12px; font-weight:400;"
            "}"
            "QPushButton#mxXmChipBtn:hover { background-color:%10; border-color:%11; color:%12; }"
            "QFrame#mxXmComposer { background-color:%1; border:1px solid %4; border-radius:6px; }"
            "QLineEdit#mxXmInput { background:transparent; border:none; color:%7; font-size:12px; padding:2px 4px; }"
            "QPushButton#mxXmSlashBtn {"
            "  background-color:%14; color:%12; border:1px solid %4; border-radius:4px; padding:0px; min-width:0px; font-weight:600; font-size:12px;"
            "}"
            "QPushButton#mxXmSlashBtn:hover { background-color:%10; border-color:%11; }"
            "QPushButton#mxXmVisionBtn {"
            "  background-color:%14; color:%9; border:1px solid %4; border-radius:4px; padding:0 6px; min-width:0px; font-size:12px;"
            "}"
            "QPushButton#mxXmVisionBtn:checked { background-color:%6; color:%12; border-color:%11; font-weight:600; }"
            "QPushButton#mxXmSendBtn {"
            "  background-color:%11; color:#FFFFFF; border:1px solid %11; border-radius:4px; padding:0 6px; min-width:0px; font-weight:600; font-size:12px;"
            "}"
            "QPushButton#mxXmSendBtn:hover { background-color:%15; }"
            "QPushButton#mxXmSendBtn[canceling='true'] { background-color:%13; border-color:%13; color:#FFFFFF; }"
            "QLabel#mxXmUserBubble {"
            "  background-color:%11; color:#FFFFFF; border-radius:6px; padding:7px 10px; font-size:12px;"
            "}"
            "QTextBrowser#mxXmAssistantBubble {"
            "  background-color:%14; color:%7; border:1px solid %4; border-radius:6px; padding:5px 8px; font-size:12px;"
            "}"
            "QLabel#mxXmPendingStatus {"
            "  background-color:%6; color:%12; border:1px solid %4; border-radius:5px; padding:6px 9px; font-size:12px;"
            "}"
            "QPushButton#mxXmTraceBtn {"
            "  text-align:left; background-color:%14; color:%9; border:1px solid %4; border-radius:4px; padding:3px 8px; font-size:12px;"
            "}"
            "QLabel#mxXmTraceBody {"
            "  background-color:%1; color:%9; border:1px solid %4; border-radius:4px; padding:6px 8px; font-size:12px; font-family:'%18';"
            "}"
            "QPushButton#mxXmUndoBtn {"
            "  background-color:%1; color:%12; border:1px solid %11; border-radius:4px; padding:2px 8px; font-size:12px; font-weight:600;"
            "}"
            "QPushButton#mxXmUndoBtn:hover { background-color:%6; }"
            "QPushButton#mxXmUndoBtn:disabled { background-color:%14; color:%8; border-color:%4; }"
            "QFrame#mxXmSopBar { background-color:%14; border:1px solid %4; border-radius:5px; }"
            "QPushButton#mxXmSopChip { background-color:%1; color:%8; border:1px solid %4; border-radius:3px; padding:0 2px; min-width:0px; font-size:12px; }"
            "QPushButton#mxXmSopChip[sopState='in_progress'] { background-color:%6; color:%12; border-color:%11; font-weight:600; }"
            "QPushButton#mxXmSopChip[sopState='done'] { background-color:%1; color:%16; border-color:%16; font-weight:600; }"
            "QPushButton#mxXmSopChip[sopState='blocked'] { background-color:%1; color:%17; border-color:%17; font-weight:600; }"
            "QFrame#mxXmScriptDrawer { background-color:%14; border:1px solid %4; border-radius:5px; }"
            "QPushButton#mxXmScriptToggle { text-align:left; background:transparent; color:%9; border:none; min-width:0px; font-size:12px; font-weight:600; }"
            "QFrame#mxXmScriptRow { background-color:%1; border:1px solid %4; border-radius:3px; }"
            "QLabel#mxXmScriptCode { color:%7; font-family:'%18'; font-size:12px; border:none; background:transparent; }"
            "QLabel#mxXmScriptCode[evicted='true'] { color:%8; }"
            "QFrame#mxXmHitlCard { background-color:%1; border:1px solid %4; border-left:3px solid %11; border-radius:6px; }"
            "QFrame#mxXmAuditCard { background-color:%1; border:1px solid %4; border-left:3px solid %16; border-radius:6px; }"
            "QFrame#mxXmAuditCard[blocked='true'] { border-left:3px solid %17; }"
            "QFrame#mxXmDiagCard { background-color:%1; border:1px solid %4; border-left:3px solid %17; border-radius:6px; }"
            "QFrame#mxXmIssueRow { background-color:%14; border:1px solid %4; border-left:2px solid #D97706; border-radius:4px; }"
            "QFrame#mxXmIssueRow[isError='true'] { border-left:2px solid %17; }"
            "QLabel#mxXmCardTitle { color:%7; font-weight:600; font-size:12px; border:none; background:transparent; }"
            "QLabel#mxXmCardBody { color:%7; font-size:12px; border:none; background:transparent; }"
            "QLabel#mxXmCardMuted { color:%8; font-size:12px; border:none; background:transparent; }"
            "QLabel#mxXmCardEvidence { background-color:%14; color:%9; border:1px solid %4; border-radius:4px; padding:5px 7px; font-family:'%18'; font-size:12px; }"
            "QScrollBar:vertical { background:transparent; width:6px; margin:2px; }"
            "QScrollBar::handle:vertical { background:%4; border-radius:3px; min-height:24px; }")
            .arg(UiPalette::surfaceHex(),
                 borderRule,
                 UiPalette::headerHex(),
                 UiPalette::borderHex(),
                 hdrRadius,
                 UiPalette::selectedHex(),
                 UiPalette::textHex(),
                 UiPalette::mutedHex(),
                 UiPalette::labelHex(),
                 UiPalette::hoverHex(),
                 UiPalette::primaryHex(),
                 UiPalette::selectedTextHex(),
                 UiPalette::errorHex(),
                 UiPalette::panelHex(),
                 UiPalette::actionHex(),
                 UiPalette::theme() == UiPalette::Theme::Dark ? QStringLiteral("#34D399") : QStringLiteral("#059669"),
                 UiPalette::theme() == UiPalette::Theme::Dark ? QStringLiteral("#F87171") : QStringLiteral("#DC2626"),
                 UiMetrics::uiFontFamily());
        m_cardFrame->setStyleSheet(qss);

        const QColor iconStroke = UiPalette::label();
        m_btnReport->setIcon(makeLinearIcon(LinearIconKind::Report, iconStroke));
        m_btnReport->setIconSize(QSize(12, 12));
        m_btnDockMode->setIcon(makeLinearIcon(m_dockedPresentation ? LinearIconKind::UndockFloat : LinearIconKind::DockRight, iconStroke));
        m_btnDockMode->setIconSize(QSize(12, 12));
        m_btnConfig->setIcon(makeLinearIcon(LinearIconKind::Sliders, iconStroke));
        m_btnConfig->setIconSize(QSize(12, 12));
        m_btnClear->setIcon(makeLinearIcon(LinearIconKind::ClearTrash, iconStroke));
        m_btnClear->setIconSize(QSize(12, 12));
        m_btnVisionSnap->setIcon(makeLinearIcon(LinearIconKind::Camera, m_btnVisionSnap->isChecked() ? UiPalette::primary() : iconStroke));
        m_btnVisionSnap->setIconSize(QSize(14, 14));

        const QString dotHex = m_streaming ? UiPalette::primaryHex()
                                           : (m_onlineConfigured ? QStringLiteral("#16A34A") : QStringLiteral("#0284C7"));
        m_statusDot->setStyleSheet(QStringLiteral("background-color:%1; border-radius:3px;").arg(dotHex));

        // 同步重渲染全部已有富文本回复，确保切换深色/浅色/护眼主题时历史消息与脚本抽屉配色同步更新
        for (const auto& pair : m_markdownHistory)
        {
            if (pair.first)
                pair.first->setHtmlContent(renderEngineeringMarkdownToHtml(pair.second));
        }
        refreshScriptDrawer(m_cachedScripts, m_cachedUndoDepth);
        update();
    }

    void MxXiaoMaiChatPanel::setDockedPresentation(bool docked)
    {
        m_dockedPresentation = docked;
        m_btnDockMode->setText(docked ? QStringLiteral("悬浮") : QStringLiteral("停靠"));
        m_btnWideMode->setVisible(!docked);
        if (m_avatarBadge)
            m_avatarBadge->setVisible(!docked);
        if (m_btnClose)
            m_btnClose->setVisible(!docked);
        syncThemeFromPalette();
        rebalanceBubbleWidths();
    }

    void MxXiaoMaiChatPanel::setWidePresentation(bool wide)
    {
        m_widePresentation = wide;
        m_btnWideMode->setText(wide ? QStringLiteral("紧凑") : QStringLiteral("宽屏"));
        rebalanceBubbleWidths();
    }

    void MxXiaoMaiChatPanel::setModelBadgeText(const QString& statusText, bool onlineConfigured)
    {
        m_onlineConfigured = onlineConfigured;
        m_idleBadgeText = statusText.isEmpty()
            ? QStringLiteral("%1 项全栈工具就绪").arg(m_toolCount)
            : statusText;
        if (m_titleLbl)
            m_titleLbl->setToolTip(m_idleBadgeText);
        if (m_statusDot)
            m_statusDot->setToolTip(m_idleBadgeText);
        if (m_subLbl && !m_streaming)
            m_subLbl->setText(m_idleBadgeText);
        syncThemeFromPalette();
    }

    void MxXiaoMaiChatPanel::setToolCountBadge(int toolCount)
    {
        m_toolCount = toolCount;
    }

    bool MxXiaoMaiChatPanel::attachViewportSnapshotEnabled() const
    {
        return m_btnVisionSnap && m_btnVisionSnap->isChecked();
    }

    void MxXiaoMaiChatPanel::setAttachViewportSnapshotEnabled(bool on)
    {
        if (m_btnVisionSnap)
        {
            m_btnVisionSnap->setChecked(on);
            syncThemeFromPalette();
        }
    }

    int MxXiaoMaiChatPanel::bubbleMaxWidth() const
    {
        if (m_scrollArea && m_scrollArea->viewport() && m_scrollArea->viewport()->width() > 160)
            return std::max(220, m_scrollArea->viewport()->width() - 12);
        return std::max(220, width() - 36);
    }

    void MxXiaoMaiChatPanel::rebalanceBubbleWidths()
    {
        const int maxW = bubbleMaxWidth();
        for (QLabel* lb : m_plainBubbles)
        {
            if (lb)
            {
                const bool isUser = (lb->objectName() == QLatin1String("mxXmUserBubble"));
                syncWrappedBubbleLabelSize(lb, maxW, isUser ? 22 : 18, isUser ? 16 : 22, isUser);
                lb->updateGeometry();
            }
        }
        for (AutoFitEngineeringBubble* rb : m_richBubbles)
        {
            if (rb)
                rb->setBubbleWidth(maxW);
        }
        for (QWidget* card : m_embeddedCards)
        {
            if (card)
            {
                card->setMinimumWidth(0);
                card->setMaximumWidth(maxW);
                card->updateGeometry();
            }
        }
        if (m_pendingStatusLbl)   m_pendingStatusLbl->setMaximumWidth(maxW);
        if (m_pendingStepsLbl)    m_pendingStepsLbl->setMaximumWidth(maxW);
        if (m_pendingReplyBubble) m_pendingReplyBubble->setBubbleWidth(maxW);
        if (m_msgHost && m_msgLayout)
        {
            m_msgHost->setMinimumHeight(0);
            m_msgLayout->invalidate();
            m_msgLayout->activate();
            m_msgHost->updateGeometry();
        }
        scrollToBottomDeferred();
    }

    void MxXiaoMaiChatPanel::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        if (m_btnSessionDrawer && (!m_cachedSessionEntries.isEmpty() || !m_activeSessionTitle.isEmpty()))
        {
            const QFontMetrics fm = m_btnSessionDrawer->fontMetrics();
            const QString prefix = QStringLiteral("会话: ");
            const QString suffix = QStringLiteral(" · %1")
                .arg(std::max(1, m_cachedSessionEntries.size()));
            const int btnW = m_btnSessionDrawer->width() > 40 ? m_btnSessionDrawer->width() : 168;
            const int titleBudget = std::max(28, btnW - 14 - fm.horizontalAdvance(prefix + suffix));
            const QString elidedTitle = fm.elidedText(m_activeSessionTitle, Qt::ElideRight, titleBudget);
            m_btnSessionDrawer->setText(prefix + elidedTitle + suffix);
        }
        rebalanceBubbleWidths();
    }

    void MxXiaoMaiChatPanel::handleAnchorUrl(const QString& href)
    {
        const int colon = href.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            return;
        const QString scheme = href.left(colon).toLower();
        const QString rest   = href.mid(colon + 1);
        if (scheme == QLatin1String("open") || scheme == QLatin1String("dir"))
        {
            QDesktopServices::openUrl(QUrl::fromLocalFile(rest));
            return;
        }
        if (onEntityLinkClicked)
            onEntityLinkClicked(scheme, rest.toInt());
    }

    void MxXiaoMaiChatPanel::addMessage(const QString& markdownOrPlain,
                                        bool isUser,
                                        bool offerUndo,
                                        const QString& undoSummary,
                                        const QStringList& stepTraces)
    {
        auto* row = new QWidget(m_msgHost);
        row->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        auto* rv  = new QVBoxLayout(row);
        rv->setContentsMargins(0, 0, 0, 0);
        rv->setSpacing(4);

        if (!isUser && !stepTraces.isEmpty())
        {
            auto* traceLbl = new QLabel(stepTraces.join(QLatin1Char('\n')), row);
            traceLbl->setObjectName(QStringLiteral("mxXmTraceBody"));
            traceLbl->setWordWrap(true);
            syncWrappedBubbleLabelSize(traceLbl, bubbleMaxWidth(), 18, 22, false);
            m_plainBubbles.push_back(traceLbl);
            rv->addWidget(traceLbl, 0, Qt::AlignLeft);
        }

        auto* rh = new QHBoxLayout();
        rh->setContentsMargins(0, 0, 0, 0);
        rh->setSpacing(6);

        if (isUser)
        {
            auto* bubble = new QLabel(row);
            bubble->setObjectName(QStringLiteral("mxXmUserBubble"));
            bubble->setWordWrap(true);
            bubble->setTextFormat(Qt::PlainText);
            bubble->setTextInteractionFlags(Qt::TextSelectableByMouse);
            bubble->setText(markdownOrPlain);
            syncWrappedBubbleLabelSize(bubble, bubbleMaxWidth(), 22, 16, true);
            m_plainBubbles.push_back(bubble);
            rh->addStretch(1);
            rh->addWidget(bubble);
        }
        else
        {
            auto* bubble = new AutoFitEngineeringBubble(bubbleMaxWidth(), row);
            bubble->setHtmlContent(renderEngineeringMarkdownToHtml(markdownOrPlain));
            connect(bubble, &QTextBrowser::anchorClicked, this, [this](const QUrl& u) {
                handleAnchorUrl(u.toString());
            });
            m_richBubbles.push_back(bubble);
            m_markdownHistory.push_back({bubble, markdownOrPlain});
            rh->addWidget(bubble);
            rh->addStretch(1);
        }
        rv->addLayout(rh);

        if (!isUser && offerUndo)
        {
            auto* actRow = new QHBoxLayout();
            actRow->setContentsMargins(2, 0, 0, 0);
            actRow->setSpacing(8);
            auto* btnUndo = new QPushButton(QStringLiteral("撤销本轮修改"), row);
            btnUndo->setObjectName(QStringLiteral("mxXmUndoBtn"));
            btnUndo->setIcon(makeLinearIcon(LinearIconKind::Undo, UiPalette::primary()));
            btnUndo->setIconSize(QSize(13, 13));
            btnUndo->setCursor(Qt::PointingHandCursor);
            btnUndo->setToolTip(undoSummary.trimmed().isEmpty()
                ? QStringLiteral("回滚本轮对话对工作区模型所做的修改")
                : QStringLiteral("回滚本轮修改：%1").arg(undoSummary.trimmed()));
            connect(btnUndo, &QPushButton::clicked, this, [this, btnUndo] {
                if (onUndoWorkspace) onUndoWorkspace();
                btnUndo->setEnabled(false);
                btnUndo->setText(QStringLiteral("已恢复快照"));
            });
            actRow->addWidget(btnUndo);
            actRow->addStretch(1);
            rv->addLayout(actRow);
        }

        m_msgLayout->addWidget(row);
        scrollToBottomDeferred();
    }

    void MxXiaoMaiChatPanel::beginStreamingTurn(const QString& statusText)
    {
        if (m_pendingRow)
        {
            m_msgLayout->removeWidget(m_pendingRow);
            m_pendingRow->hide();
            m_pendingRow->setParent(nullptr);
            m_pendingRow->deleteLater();
            m_pendingRow = nullptr;
            m_pendingStatusLbl = nullptr;
            m_pendingStepsLbl  = nullptr;
            m_pendingReplyBubble = nullptr;
        }

        m_pendingRow = new QWidget(m_msgHost);
        auto* rv = new QVBoxLayout(m_pendingRow);
        rv->setContentsMargins(0, 0, 0, 0);
        rv->setSpacing(5);

        m_pendingStatusLbl = new QLabel(statusText, m_pendingRow);
        m_pendingStatusLbl->setObjectName(QStringLiteral("mxXmPendingStatus"));
        m_pendingStatusLbl->setWordWrap(true);
        m_pendingStatusLbl->setMaximumWidth(bubbleMaxWidth());
        rv->addWidget(m_pendingStatusLbl, 0, Qt::AlignLeft);

        m_pendingStepsLbl = new QLabel(m_pendingRow);
        m_pendingStepsLbl->setObjectName(QStringLiteral("mxXmTraceBody"));
        m_pendingStepsLbl->setWordWrap(true);
        m_pendingStepsLbl->setMaximumWidth(bubbleMaxWidth());
        m_pendingStepsLbl->setVisible(false);
        rv->addWidget(m_pendingStepsLbl, 0, Qt::AlignLeft);

        m_pendingReplyBubble = new AutoFitEngineeringBubble(bubbleMaxWidth(), m_pendingRow);
        m_pendingReplyBubble->setVisible(false);
        connect(m_pendingReplyBubble, &QTextBrowser::anchorClicked, this, [this](const QUrl& u) {
            handleAnchorUrl(u.toString());
        });
        rv->addWidget(m_pendingReplyBubble, 0, Qt::AlignLeft);

        m_msgLayout->addWidget(m_pendingRow);

        m_streaming = true;
        m_btnSend->setText(QStringLiteral("停止"));
        m_btnSend->setToolTip(QStringLiteral("中止当前正在生成的响应与工具调用"));
        m_btnSend->setProperty("canceling", true);
        m_btnSend->style()->unpolish(m_btnSend);
        m_btnSend->style()->polish(m_btnSend);
        m_inputEdit->setEnabled(false);
        if (m_subLbl) m_subLbl->setText(QStringLiteral("流式演算中 · 点击停止可中断"));
        syncThemeFromPalette();
        scrollToBottomDeferred();
    }

    void MxXiaoMaiChatPanel::updateStreamingTurn(const QString& statusText,
                                                 const QString& liveMarkdown,
                                                 const QStringList& liveStepTraces)
    {
        if (!m_pendingStatusLbl)
            beginStreamingTurn(statusText);
        else
            m_pendingStatusLbl->setText(statusText);

        // 若期间插入了 L2 审批卡、Gate 体检卡或诊断卡，自动将实时演算进度行移至消息流最底部以便工程师即时看到反馈
        if (m_pendingRow && m_msgLayout && m_msgLayout->count() >= 2)
        {
            QLayoutItem* lastIt = m_msgLayout->itemAt(m_msgLayout->count() - 1);
            if (lastIt && lastIt->widget() != m_pendingRow)
            {
                m_msgLayout->removeWidget(m_pendingRow);
                m_msgLayout->addWidget(m_pendingRow);
            }
        }

        if (m_pendingStepsLbl)
        {
            if (!liveStepTraces.isEmpty())
            {
                m_pendingStepsLbl->setText(liveStepTraces.join(QLatin1Char('\n')));
                m_pendingStepsLbl->setVisible(true);
            }
            else
            {
                m_pendingStepsLbl->setVisible(false);
            }
        }
        if (m_pendingReplyBubble)
        {
            if (!liveMarkdown.trimmed().isEmpty())
            {
                m_pendingReplyBubble->setHtmlContent(renderEngineeringMarkdownToHtml(liveMarkdown));
                m_pendingReplyBubble->setVisible(true);
            }
            else
            {
                m_pendingReplyBubble->setVisible(false);
            }
        }
        scrollToBottomDeferred();
    }

    void MxXiaoMaiChatPanel::finishStreamingTurn(const QString& finalMarkdown,
                                                 const QString& reasoningTrace,
                                                 const QStringList& stepTraces,
                                                 bool offerUndo,
                                                 const QString& undoSummary)
    {
        if (m_pendingRow)
        {
            m_msgLayout->removeWidget(m_pendingRow);
            m_pendingRow->hide();
            m_pendingRow->setParent(nullptr);
            m_pendingRow->deleteLater();
            m_pendingRow = nullptr;
            m_pendingStatusLbl = nullptr;
            m_pendingStepsLbl  = nullptr;
            m_pendingReplyBubble = nullptr;
        }

        m_streaming = false;
        m_btnSend->setText(QStringLiteral("发送"));
        m_btnSend->setToolTip(QStringLiteral("发送当前工程指令，快捷键 Enter"));
        m_btnSend->setProperty("canceling", false);
        m_btnSend->style()->unpolish(m_btnSend);
        m_btnSend->style()->polish(m_btnSend);
        m_inputEdit->setEnabled(true);
        m_inputEdit->setFocus();
        if (m_subLbl) m_subLbl->setText(m_idleBadgeText);
        syncThemeFromPalette();

        addHistoryTraceFold(reasoningTrace, stepTraces);

        if (!finalMarkdown.trimmed().isEmpty())
            addMessage(finalMarkdown, false, offerUndo, undoSummary);
        else
            scrollToBottomDeferred();
    }

    void MxXiaoMaiChatPanel::addHistoryTraceFold(const QString& reasoningTrace, const QStringList& stepTraces)
    {
        QString combinedTrace;
        if (!stepTraces.isEmpty())
            combinedTrace += stepTraces.join(QLatin1Char('\n'));
        if (!reasoningTrace.trimmed().isEmpty())
        {
            if (!combinedTrace.isEmpty()) combinedTrace += QStringLiteral("\n\n");
            combinedTrace += reasoningTrace.trimmed();
        }
        if (combinedTrace.isEmpty() || !m_msgHost || !m_msgLayout)
            return;

        auto* thRow = new QWidget(m_msgHost);
        auto* tv    = new QVBoxLayout(thRow);
        tv->setContentsMargins(0, 0, 0, 0);
        tv->setSpacing(3);

        const QString baseHdr = !stepTraces.isEmpty()
            ? QStringLiteral("执行过程记录 · %1 项工具调用").arg(stepTraces.size())
            : QStringLiteral("推理思考过程");
        auto* btnToggle = new QPushButton(baseHdr + QStringLiteral(" · 展开"), thRow);
        btnToggle->setObjectName(QStringLiteral("mxXmTraceBtn"));
        btnToggle->setCursor(Qt::PointingHandCursor);
        btnToggle->setMaximumWidth(bubbleMaxWidth());
        btnToggle->setToolTip(QStringLiteral("展开或收起本轮工具调用参数与返回结果详情"));

        auto* detailLbl = new QLabel(combinedTrace, thRow);
        detailLbl->setObjectName(QStringLiteral("mxXmTraceBody"));
        detailLbl->setWordWrap(true);
        detailLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        detailLbl->setMaximumWidth(bubbleMaxWidth());
        detailLbl->setVisible(!stepTraces.isEmpty() && reasoningTrace.isEmpty());
        if (detailLbl->isVisible())
            btnToggle->setText(baseHdr + QStringLiteral(" · 收起"));
        m_plainBubbles.push_back(detailLbl);

        connect(btnToggle, &QPushButton::clicked, detailLbl, [btnToggle, detailLbl, baseHdr] {
            const bool next = !detailLbl->isVisible();
            detailLbl->setVisible(next);
            btnToggle->setText(baseHdr + (next ? QStringLiteral(" · 收起") : QStringLiteral(" · 展开")));
        });

        tv->addWidget(btnToggle);
        tv->addWidget(detailLbl);
        m_msgLayout->addWidget(thRow);
    }

    void MxXiaoMaiChatPanel::addRestoredSummaryCard(ChatItemKind kind,
                                                    const QString& cardTitle,
                                                    const QString& summaryText,
                                                    const QString& detailCode,
                                                    bool blockedOrError)
    {
        if (!m_msgHost)
            return;
        auto* card = new QFrame(m_msgHost);
        if (kind == ChatItemKind::AuditSummaryCard)
        {
            card->setObjectName(QStringLiteral("mxXmAuditCard"));
            card->setProperty("blocked", blockedOrError);
        }
        else if (kind == ChatItemKind::DiagSummaryCard)
        {
            card->setObjectName(QStringLiteral("mxXmDiagCard"));
        }
        else
        {
            card->setObjectName(QStringLiteral("mxXmHitlCard"));
        }
        auto* v = new QVBoxLayout(card);
        v->setContentsMargins(10, 8, 10, 8);
        v->setSpacing(4);

        auto* tLbl = new QLabel(cardTitle, card);
        tLbl->setObjectName(QStringLiteral("mxXmCardTitle"));
        tLbl->setWordWrap(true);
        v->addWidget(tLbl);

        if (!summaryText.trimmed().isEmpty())
        {
            auto* bLbl = new QLabel(summaryText, card);
            bLbl->setObjectName(QStringLiteral("mxXmCardBody"));
            bLbl->setWordWrap(true);
            v->addWidget(bLbl);
        }
        if (!detailCode.trimmed().isEmpty())
        {
            auto* eLbl = new QLabel(detailCode, card);
            eLbl->setObjectName(QStringLiteral("mxXmCardEvidence"));
            eLbl->setWordWrap(true);
            eLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            v->addWidget(eLbl);
        }
        addEmbeddedCard(card);
    }

    void MxXiaoMaiChatPanel::clearMessageWidgetsOnly()
    {
        m_pendingRow = nullptr;
        m_pendingStatusLbl = nullptr;
        m_pendingStepsLbl  = nullptr;
        m_pendingReplyBubble = nullptr;
        m_plainBubbles.clear();
        m_richBubbles.clear();
        m_markdownHistory.clear();
        m_embeddedCards.clear();
        if (!m_msgLayout)
            return;
        while (QLayoutItem* it = m_msgLayout->takeAt(0))
        {
            if (QWidget* w = it->widget())
            {
                w->hide();
                w->setParent(nullptr);
                w->deleteLater();
            }
            delete it;
        }
        m_msgLayout->invalidate();
        if (m_msgHost)
            m_msgHost->update();
    }

    void MxXiaoMaiChatPanel::clearConversation()
    {
        clearMessageWidgetsOnly();
        addMessage(QStringLiteral("会话上下文已重置，键入斜杠 / 或点击上方领域标签可快速发起几何建模、体网格剖分或多体机电液仿真。"), false);
    }

    void MxXiaoMaiChatPanel::setProfileChoices(const QVector<LlmProviderProfile>& profiles,
                                               const QString& activeProfileId)
    {
        if (!m_profileQuickCombo)
            return;
        QSignalBlocker blk(m_profileQuickCombo);
        m_profileQuickCombo->clear();
        m_profileQuickCombo->setProperty("mxActiveProfileId", activeProfileId);

        int activeIdx = 0;
        for (int i = 0; i < profiles.size(); ++i)
        {
            const auto& p = profiles[i];
            const QString itemLabel = p.displayName.isEmpty() ? p.config.providerName : p.displayName;
            m_profileQuickCombo->addItem(itemLabel, p.profileId);
            m_profileQuickCombo->setItemData(i,
                p.config.forceOfflineEngine
                    ? QStringLiteral("%1 · 本地离线确定性工程内核").arg(p.displayName)
                    : QStringLiteral("%1 · %2 · %3").arg(p.displayName, p.config.providerName, p.config.model),
                Qt::ToolTipRole);
            if (p.profileId == activeProfileId)
                activeIdx = i;
        }
        m_profileQuickCombo->addItem(QStringLiteral("管理配置档…"), QStringLiteral("__manage_profiles__"));
        if (m_profileQuickCombo->count() > 1)
            m_profileQuickCombo->setCurrentIndex(activeIdx);
        m_profileQuickCombo->setToolTip(m_profileQuickCombo->currentData(Qt::ToolTipRole).toString());
    }

    void MxXiaoMaiChatPanel::setSessionIndexEntries(const QVector<SessionIndexEntry>& entries,
                                                    const QString& activeSessionId,
                                                    const QString& activeTitle)
    {
        m_cachedSessionEntries = entries;
        m_activeSessionId      = activeSessionId;
        m_activeSessionTitle   = activeTitle.trimmed().isEmpty() ? QStringLiteral("新对话") : activeTitle.trimmed();

        if (m_btnSessionDrawer)
        {
            const QFontMetrics fm = m_btnSessionDrawer->fontMetrics();
            const QString prefix = QStringLiteral("会话: ");
            const QString suffix = QStringLiteral(" · %1")
                .arg(std::max(1, entries.size()));
            const int btnW = m_btnSessionDrawer->width() > 40 ? m_btnSessionDrawer->width() : 168;
            const int titleBudget = std::max(28, btnW - 14 - fm.horizontalAdvance(prefix + suffix));
            const QString elidedTitle = fm.elidedText(m_activeSessionTitle, Qt::ElideRight, titleBudget);
            m_btnSessionDrawer->setText(prefix + elidedTitle + suffix);
            m_btnSessionDrawer->setToolTip(
                QStringLiteral("当前会话：%1\n共保存 %2 个历史会话，点击展开会话管理列表")
                    .arg(m_activeSessionTitle)
                    .arg(std::max(1, entries.size())));
        }
        rebuildFilteredSessionList();
    }

    void MxXiaoMaiChatPanel::setSessionDrawerExpanded(bool expanded)
    {
        if (!m_sessionDrawerFrame)
            return;
        m_sessionDrawerFrame->setVisible(expanded);
        setSessionIndexEntries(m_cachedSessionEntries, m_activeSessionId, m_activeSessionTitle);
        if (expanded && m_sessionSearchEdit)
            m_sessionSearchEdit->setFocus();
        rebalanceBubbleWidths();
    }

    bool MxXiaoMaiChatPanel::isSessionDrawerExpanded() const
    {
        return m_sessionDrawerFrame && m_sessionDrawerFrame->isVisible();
    }

    void MxXiaoMaiChatPanel::rebuildFilteredSessionList()
    {
        if (!m_sessionListWidget)
            return;
        const QString kw = m_sessionSearchEdit ? m_sessionSearchEdit->text().trimmed().toLower() : QString();

        QSignalBlocker blk(m_sessionListWidget);
        m_sessionListWidget->clear();
        for (const auto& e : m_cachedSessionEntries)
        {
            if (!kw.isEmpty() &&
                !e.title.toLower().contains(kw) &&
                !e.previewSnippet.toLower().contains(kw))
            {
                continue;
            }
            const bool isCur = (e.sessionId == m_activeSessionId);
            const QString timeStr = (e.updatedAtEpochMs > 0)
                ? QDateTime::fromMSecsSinceEpoch(e.updatedAtEpochMs).toString(QStringLiteral("MM-dd HH:mm"))
                : QStringLiteral("--");
            const QString rowText = QStringLiteral("%1%2%3 · %4条 · %5\n   %6")
                .arg(e.pinned ? QStringLiteral("置顶 · ") : QString(),
                     isCur ? QStringLiteral("当前 · ") : QString(),
                     e.title,
                     QString::number(e.messageCount),
                     timeStr,
                     e.previewSnippet.isEmpty() ? QStringLiteral("空白对话") : e.previewSnippet);
            auto* it = new QListWidgetItem(rowText, m_sessionListWidget);
            it->setData(Qt::UserRole, e.sessionId);
            it->setData(Qt::UserRole + 1, e.pinned);
            if (isCur)
            {
                QFont f = it->font();
                f.setBold(true);
                it->setFont(f);
                m_sessionListWidget->setCurrentItem(it);
            }
        }
    }

    void MxXiaoMaiChatPanel::renderRestoredSession(const XiaoMaiChatSession& session)
    {
        m_streaming = false;
        if (m_btnSend)
        {
            m_btnSend->setText(QStringLiteral("发送"));
            m_btnSend->setToolTip(QStringLiteral("发送当前工程指令，快捷键 Enter"));
            m_btnSend->setProperty("canceling", false);
            m_btnSend->style()->unpolish(m_btnSend);
            m_btnSend->style()->polish(m_btnSend);
        }
        if (m_inputEdit)
            m_inputEdit->setEnabled(true);
        if (m_subLbl)
            m_subLbl->setText(m_idleBadgeText);

        clearMessageWidgetsOnly();
        selectDomainTab(session.activeDomainIndex);

        if (session.items.isEmpty())
        {
            addMessage(QStringLiteral(
                "你好，我是 **小迈** 工程智能体，支持三维几何造型、参数约束草图、四面体网格剖分与多体机电液耦合仿真。"),
                false);
            return;
        }

        for (const auto& item : session.items)
        {
            if (item.kind == ChatItemKind::UserPrompt)
            {
                addMessage(item.text, true);
            }
            else if (item.kind == ChatItemKind::AssistantReply)
            {
                if (!item.reasoningTrace.isEmpty() && !item.stepTraces.isEmpty())
                {
                    addHistoryTraceFold(item.reasoningTrace, item.stepTraces);
                    addMessage(item.text, false);
                }
                else if (!item.reasoningTrace.isEmpty())
                {
                    addHistoryTraceFold(item.reasoningTrace, {});
                    addMessage(item.text, false);
                }
                else
                {
                    addHistoryTraceFold(QString(), item.stepTraces);
                    addMessage(item.text, false);
                }
            }
            else
            {
                addRestoredSummaryCard(item.kind, item.cardTitle, item.text, item.cardDetail, item.cardBlockedOrError);
            }
        }
        rebalanceBubbleWidths();
    }

    void MxXiaoMaiChatPanel::focusInput()
    {
        if (m_inputEdit)
            m_inputEdit->setFocus();
    }

    void MxXiaoMaiChatPanel::scrollToBottomDeferred()
    {
        auto syncScrollExtentAndJump = [this] {
            if (m_msgLayout && m_msgHost)
            {
                m_msgHost->setMinimumHeight(0);
                m_msgLayout->invalidate();
                m_msgLayout->activate();
                m_msgHost->updateGeometry();
            }
            if (m_scrollArea && m_msgLayout)
            {
                m_scrollArea->updateGeometry();
                QWidget* lastW = nullptr;
                for (int i = m_msgLayout->count() - 1; i >= 0; --i)
                {
                    if (QWidget* w = m_msgLayout->itemAt(i)->widget())
                    {
                        if (!w->isHidden())
                        {
                            lastW = w;
                            break;
                        }
                    }
                }
                if (lastW)
                {
                    m_scrollArea->ensureWidgetVisible(lastW, 0, 8);
                    if (auto* sb = m_scrollArea->verticalScrollBar())
                    {
                        const int vpH = m_scrollArea->viewport() ? m_scrollArea->viewport()->height() : 0;
                        const int target = std::max(0, lastW->geometry().bottom() - vpH + 10);
                        sb->setValue(std::min(sb->maximum(), target));
                    }
                }
                else if (auto* sb = m_scrollArea->verticalScrollBar())
                {
                    sb->setValue(sb->maximum());
                }
            }
        };
        syncScrollExtentAndJump();
        QTimer::singleShot(25, this, syncScrollExtentAndJump);
    }

    void MxXiaoMaiChatPanel::setSopStages(const QVector<SopStageInfo>& stages, bool visible)
    {
        if (m_sopBarFrame)
            m_sopBarFrame->setVisible(visible);
        const int n = std::min(stages.size(), m_sopStageButtons.size());
        for (int i = 0; i < n; ++i)
        {
            auto* b = m_sopStageButtons[i];
            b->setText(stages[i].label);
            QString st = QStringLiteral("pending");
            if (stages[i].status == StageStepStatus::InProgress) st = QStringLiteral("in_progress");
            else if (stages[i].status == StageStepStatus::Done)  st = QStringLiteral("done");
            else if (stages[i].status == StageStepStatus::Blocked) st = QStringLiteral("blocked");
            b->setProperty("sopState", st);
            b->style()->unpolish(b);
            b->style()->polish(b);
        }
    }

    void MxXiaoMaiChatPanel::addEmbeddedCard(QWidget* cardWidget)
    {
        if (!cardWidget || !m_msgLayout || !m_msgHost)
            return;
        cardWidget->setParent(m_msgHost);
        cardWidget->setMinimumWidth(0);
        cardWidget->setMaximumWidth(bubbleMaxWidth());
        cardWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        m_embeddedCards.push_back(cardWidget);
        m_msgLayout->addWidget(cardWidget);
        cardWidget->show();
        m_msgHost->setMinimumHeight(0);
        m_msgLayout->invalidate();
        m_msgLayout->activate();
        m_msgHost->updateGeometry();
        scrollToBottomDeferred();
    }

    void MxXiaoMaiChatPanel::setScriptDrawerExpanded(bool expanded)
    {
        if (!m_scriptDrawerBody || !m_scriptDrawerToggle)
            return;
        m_scriptDrawerBody->setVisible(expanded);
        m_scriptDrawerToggle->setText(
            QStringLiteral("脚本记录 · %1条 · 可回滚 %2")
                .arg(m_cachedScripts.size())
                .arg(m_cachedUndoDepth));
    }

    bool MxXiaoMaiChatPanel::isScriptDrawerExpanded() const
    {
        return m_scriptDrawerBody && m_scriptDrawerBody->isVisible();
    }

    void MxXiaoMaiChatPanel::refreshScriptDrawer(const QVector<ScriptAuditEntry>& entries, int undoDepth)
    {
        m_cachedScripts   = entries;
        m_cachedUndoDepth = undoDepth;
        if (!m_scriptListLayout || !m_scriptDrawerToggle)
            return;

        m_scriptDrawerToggle->setText(
            QStringLiteral("脚本记录 · %1条 · 可回滚 %2")
                .arg(entries.size())
                .arg(undoDepth));

        while (QLayoutItem* it = m_scriptListLayout->takeAt(0))
        {
            if (QWidget* w = it->widget())
            {
                w->hide();
                w->setParent(nullptr);
                w->deleteLater();
            }
            delete it;
        }
        m_scriptListLayout->invalidate();
        if (m_scriptDrawerBody)
            m_scriptDrawerBody->update();

        if (entries.isEmpty())
        {
            auto* emptyLbl = new QLabel(QStringLiteral("尚无已提交事务脚本"), m_scriptDrawerBody);
            emptyLbl->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(UiPalette::mutedHex()));
            m_scriptListLayout->addWidget(emptyLbl);
            return;
        }

        QWidget* listParent = m_scriptListLayout->parentWidget() ? m_scriptListLayout->parentWidget() : m_scriptDrawerBody;
        const int startIdx = std::max(0, entries.size() - 20);
        for (int i = entries.size() - 1; i >= startIdx; --i)
        {
            const auto& e = entries[i];
            auto* row = new QFrame(listParent);
            row->setObjectName(QStringLiteral("mxXmScriptRow"));
            row->setFixedHeight(26);
            row->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            auto* hl = new QHBoxLayout(row);
            hl->setContentsMargins(6, 2, 6, 2);
            hl->setSpacing(6);

            const QString tierTag = (e.tier == SnapshotTier::FullWorkspace) ? QStringLiteral("全量 ·") : QStringLiteral("轻量 ·");
            QString shortScript = e.script;
            if (shortScript.size() > 42)
                shortScript = shortScript.left(41) + QStringLiteral("…");
            auto* lbl = new QLabel(QStringLiteral("%1 %2").arg(tierTag, shortScript), row);
            lbl->setObjectName(QStringLiteral("mxXmScriptCode"));
            lbl->setProperty("evicted", e.snapshotEvicted);
            lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            lbl->setMinimumWidth(0);
            lbl->setToolTip(QStringLiteral("%1 · %2\n依据: %3\n%4").arg(e.txId, e.label, e.basis, e.script));
            hl->addWidget(lbl, 1);

            auto* btnRb = new QPushButton(e.snapshotEvicted ? QStringLiteral("已淘汰") : QStringLiteral("回滚"), row);
            btnRb->setObjectName(QStringLiteral("mxXmHdrBtn"));
            btnRb->setEnabled(e.canUndo && !e.snapshotEvicted);
            btnRb->setFixedHeight(20);
            btnRb->setMinimumWidth(38);
            btnRb->setCursor(Qt::PointingHandCursor);
            btnRb->setToolTip((e.canUndo && !e.snapshotEvicted)
                ? QStringLiteral("将工作区精确回滚至该事务执行前的模型快照")
                : QStringLiteral("该早期历史快照已超出容量上限被自动释放"));
            const QString txId = e.txId;
            connect(btnRb, &QPushButton::clicked, this, [this, txId] {
                if (onUndoToTxId) onUndoToTxId(txId);
            });
            hl->addWidget(btnRb);
            m_scriptListLayout->addWidget(row);
        }
    }
} // namespace MxXiaoMai
