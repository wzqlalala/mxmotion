#include "XiaoMai/MxXiaoMaiChatPanel.h"

#include "XiaoMaiPanelUi.h"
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
                        "font-family:\"%5\";white-space:pre-wrap;'>%4</pre>")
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
                            "style='border-collapse:collapse;margin:5px 0px;border:1px solid %1;'>")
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
                    html += QStringLiteral("<div style='color:%1;font-weight:600;margin-top:4px;margin-bottom:2px;'>%2</div><br/>")
                                .arg(hdrCol, formatInline(tr.mid(4)));
                }
                else if (tr.startsWith(QLatin1String("## ")))
                {
                    html += QStringLiteral("<div style='color:%1;font-weight:600;margin-top:5px;margin-bottom:2px;'>%2</div><br/>")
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

    MxXiaoMaiChatPanel::MxXiaoMaiChatPanel(const QPixmap& avatar, QWidget* parent)
        : QWidget(parent)
    {
        Q_UNUSED(avatar)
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

        m_titleLbl = new ElidedStatusLabel(QStringLiteral("小迈助手"), m_headerFrame);
        m_titleLbl->setObjectName(QStringLiteral("mxXmHeaderTitle"));
        m_titleLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_titleLbl->setToolTip(m_idleBadgeText);

        auto makeHdrBtn = [this](const QString& text, const QString& tip) {
            auto* b = new QPushButton(text, m_headerFrame);
            b->setObjectName(QStringLiteral("mxXmHdrBtn"));
            b->setFixedHeight(UiMetrics::controlHeight());
            b->setMinimumWidth(0);
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(tip);
            return b;
        };

        m_btnReport   = makeHdrBtn(QStringLiteral("报告"), QStringLiteral("生成分析报告"));
        m_btnDockMode = makeHdrBtn(QStringLiteral("停靠"), QStringLiteral("切换停靠或悬浮窗口"));
        m_btnWideMode = makeHdrBtn(QStringLiteral("宽屏"), QStringLiteral("切换窗口宽度"));
        m_btnConfig   = makeHdrBtn(QStringLiteral("设置"), QStringLiteral("模型接口与工具列表"));

        m_btnClose = new QToolButton(m_headerFrame);
        m_btnClose->setObjectName(QStringLiteral("mxXmCloseBtn"));
        m_btnClose->setText(QStringLiteral("×"));
        m_btnClose->setCursor(Qt::PointingHandCursor);
        m_btnClose->setToolTip(QStringLiteral("收起小迈面板，快捷键 F2"));

        m_btnClose->setAccessibleName(QStringLiteral("收起对话窗口"));
        hdr->addWidget(m_titleLbl, 1);
        hdr->addWidget(m_btnReport);
        hdr->addWidget(m_btnDockMode);
        hdr->addWidget(m_btnWideMode);
        hdr->addWidget(m_btnConfig);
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
        connect(m_btnClose, &QToolButton::clicked, this, [this] {
            if (onCloseRequested) onCloseRequested();
        });

        // 会话与配置切换保留在顶部，完整标题在悬停时可读。
        m_sessionBarFrame = new QFrame(m_cardFrame);
        m_sessionBarFrame->setObjectName(QStringLiteral("mxXmSessionBar"));
        auto* sbLay = new QHBoxLayout(m_sessionBarFrame);
        sbLay->setContentsMargins(8, 3, 6, 3);
        sbLay->setSpacing(4);

        m_btnSessionDrawer = new QPushButton(QStringLiteral("历史"), m_sessionBarFrame);
        m_btnSessionDrawer->setObjectName(QStringLiteral("mxXmSessionDrawerBtn"));
        m_btnSessionDrawer->setCheckable(true);
        m_btnSessionDrawer->setToolTip(QStringLiteral("搜索或切换历史对话"));

        m_btnNewSession = new QPushButton(QStringLiteral("新建"), m_sessionBarFrame);
        m_btnNewSession->setObjectName(QStringLiteral("mxXmHdrBtn"));
        m_btnNewSession->setCursor(Qt::PointingHandCursor);
        m_btnNewSession->setToolTip(QStringLiteral("新建对话，保留当前会话"));

        m_profileQuickCombo = new ElidedQuickComboBox(m_sessionBarFrame);
        m_profileQuickCombo->setObjectName(QStringLiteral("mxXmProfileQuickCombo"));
        m_profileQuickCombo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        m_profileQuickCombo->setCursor(Qt::PointingHandCursor);
        m_profileQuickCombo->setToolTip(QStringLiteral("切换模型配置"));

        m_btnSessionMore = new QPushButton(QStringLiteral("⋯"), m_sessionBarFrame);
        m_btnSessionMore->setObjectName(QStringLiteral("mxXmHdrBtn"));
        m_btnSessionMore->setProperty("square", true);
        m_btnSessionMore->setAccessibleName(QStringLiteral("更多会话操作"));
        m_profileQuickCombo->setAccessibleName(QStringLiteral("切换模型配置"));
        m_btnSessionMore->setCursor(Qt::PointingHandCursor);
        m_btnSessionMore->setToolTip(QStringLiteral("重命名、置顶、导出、清空或删除当前会话"));

        sbLay->addWidget(m_btnSessionDrawer);
        sbLay->addWidget(m_btnNewSession);
        sbLay->addWidget(m_btnSessionMore);
        sbLay->addWidget(m_profileQuickCombo, 1);
        cv->addWidget(m_sessionBarFrame);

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
        m_sessionSearchEdit->setPlaceholderText(QStringLiteral("搜索标题或内容摘要"));
        m_sessionSearchEdit->setClearButtonEnabled(true);
        m_sessionSearchEdit->setAccessibleName(QStringLiteral("搜索历史对话"));
        auto* btnCollapseSessions = new QPushButton(QStringLiteral("收起"), m_sessionDrawerFrame);
        btnCollapseSessions->setObjectName(QStringLiteral("mxXmHdrBtn"));
        btnCollapseSessions->setCursor(Qt::PointingHandCursor);
        btnCollapseSessions->setToolTip(QStringLiteral("收起历史对话"));
        sdTopRow->addWidget(m_sessionSearchEdit, 1);
        sdTopRow->addWidget(btnCollapseSessions, 0);
        sdv->addLayout(sdTopRow);

        m_sessionListWidget = new QListWidget(m_sessionDrawerFrame);
        m_sessionListWidget->setObjectName(QStringLiteral("mxXmSessionList"));
        m_sessionListWidget->setMinimumHeight(UiMetrics::controlHeight() * 2);
        m_sessionListWidget->setTextElideMode(Qt::ElideRight);
        m_sessionListWidget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_sessionListWidget->setContextMenuPolicy(Qt::CustomContextMenu);
        m_emptySessions = new QLabel(m_sessionDrawerFrame);
        m_emptySessions->setAlignment(Qt::AlignCenter);
        sdv->addWidget(m_emptySessions);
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
        auto openSession = [this](QListWidgetItem* it) {
            if (!it)
                return;
            const QString sid = it->data(Qt::UserRole).toString();
            if (sid.isEmpty())
                return;
            setSessionDrawerExpanded(false);
            if (sid != m_activeSessionId && onSwitchSessionRequested)
                onSwitchSessionRequested(sid);
        };
        connect(m_sessionListWidget, &QListWidget::itemClicked, this, openSession);
        connect(m_sessionListWidget, &QListWidget::itemActivated, this, openSession);
        connect(m_sessionSearchEdit, &QLineEdit::returnPressed, this, [this, openSession] {
            openSession(m_sessionListWidget->currentItem() ? m_sessionListWidget->currentItem() : m_sessionListWidget->item(0));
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
            menu.addAction(QStringLiteral("新建对话"), this, [this] {
                setSessionDrawerExpanded(false);
                if (onNewSessionRequested) onNewSessionRequested();
            });
            QAction* actDrawer = menu.addAction(QStringLiteral("历史对话"));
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
            menu.addAction(QStringLiteral("导出为 Markdown…"), this, [this] {
                if (onExportSessionRequested) onExportSessionRequested(true);
            });
            menu.addAction(QStringLiteral("导出为 JSON…"), this, [this] {
                if (onExportSessionRequested) onExportSessionRequested(false);
            });
            menu.addSeparator();
            menu.addAction(QStringLiteral("清空当前会话消息"), this, [this] {
                if (onClearHistory) onClearHistory();
                else clearConversation();
            });
            if (!curSid.isEmpty())
            {
                menu.addAction(QStringLiteral("删除当前会话"), this, [this, curSid] {
                    if (onDeleteSessionRequested) onDeleteSessionRequested(curSid);
                });
            }
            menu.exec(m_btnSessionMore->mapToGlobal(QPoint(0, m_btnSessionMore->height() + 2)));
        });

        auto* bodyHost = new QWidget(m_cardFrame);
        auto* bv = new QVBoxLayout(bodyHost);
        bv->setSpacing(UiMetrics::rowGap());

        // 领域与流程共用两行操作区，保留当前领域，切换不执行任何命令。
        m_actionBar = new QWidget(bodyHost);
        auto* actions = new QHBoxLayout(m_actionBar);
        actions->setContentsMargins(0, 0, 0, 0);
        actions->setSpacing(UiMetrics::rowGap());
        m_quickToggle = new QPushButton(QStringLiteral("常用"), m_actionBar);
        m_quickToggle->setObjectName(QStringLiteral("mxXmQuickToggle"));
        m_quickToggle->setCheckable(true);
        m_quickToggle->setToolTip(QStringLiteral("展开或收起常用操作"));
        actions->addWidget(m_quickToggle);
        connect(m_quickToggle, &QPushButton::clicked, this, [this](bool on) {
            if (on) {
                m_sopToggle->setChecked(false);
                m_scriptDrawerToggle->setChecked(false);
            }
            updateActionVisibility();
        });
        m_domainCombo = new QComboBox(m_actionBar);
        m_domainCombo->setObjectName(QStringLiteral("mxXmDomainCombo"));
        m_domainCombo->addItems({QStringLiteral("常用操作"), QStringLiteral("几何"), QStringLiteral("网格"),
                                 QStringLiteral("多体"), QStringLiteral("求解")});
        m_domainCombo->setAccessibleName(QStringLiteral("快捷操作分类"));
        m_domainCombo->setToolTip(QStringLiteral("切换快捷操作分类"));
        m_sopToggle = new QPushButton(QStringLiteral("建模流程"), m_actionBar);
        m_sopToggle->setObjectName(QStringLiteral("mxXmSopToggle"));
        m_sopToggle->setCheckable(true);
        m_sopToggle->setToolTip(QStringLiteral("切换快捷操作和建模流程"));
        actions->addWidget(m_domainCombo, 1);
        actions->addWidget(m_sopToggle);
        bv->addWidget(m_actionBar);
        connect(m_domainCombo, qOverload<int>(&QComboBox::activated), this, [this](int index) {
            m_sopToggle->setChecked(false);
            rebuildQuickChipsForDomain(index);
        });
        connect(m_sopToggle, &QPushButton::toggled, this, [this](bool on) {
            if (on) {
                m_quickToggle->setChecked(false);
                setScriptDrawerExpanded(false);
            }
            updateActionVisibility();
        });

        m_chipHost = new QWidget(bodyHost);
        m_chipGrid = new QGridLayout(m_chipHost);
        m_chipGrid->setContentsMargins(0, 0, 0, 0);
        m_chipGrid->setHorizontalSpacing(5);
        m_chipGrid->setVerticalSpacing(4);
        bv->addWidget(m_chipHost);

        m_sopBarFrame = new QFrame(bodyHost);
        m_sopBarFrame->setObjectName(QStringLiteral("mxXmSopBar"));
        auto* sopGrid = new QGridLayout(m_sopBarFrame);
        sopGrid->setContentsMargins(0, 0, 0, 0);
        sopGrid->setHorizontalSpacing(4);
        sopGrid->setVerticalSpacing(4);
        const QStringList defaultStageLabels{
            QStringLiteral("1 读模型"), QStringLiteral("2 设工况"), QStringLiteral("3 检查"),
            QStringLiteral("4 求解"), QStringLiteral("5 校核"), QStringLiteral("6 报告")
        };
        for (int si = 0; si < defaultStageLabels.size(); ++si)
        {
            auto* sb = new QPushButton(defaultStageLabels[si], m_sopBarFrame);
            sb->setObjectName(QStringLiteral("mxXmSopChip"));
            sb->setProperty("sopState", QStringLiteral("pending"));
            sb->setFixedHeight(UiMetrics::controlHeight());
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
        m_scrollArea->setObjectName(QStringLiteral("mxXmFeed"));
        m_scrollArea->setMinimumHeight(100);
        m_scrollArea->viewport()->installEventFilter(this);

        m_msgHost = new QWidget(m_scrollArea);
        m_msgHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_msgLayout = new QVBoxLayout(m_msgHost);
        m_msgLayout->setContentsMargins(0, 0, 0, 0);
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
        m_scriptDrawerToggle = new QPushButton(QStringLiteral("脚本记录"), m_actionBar);
        m_scriptDrawerToggle->setCheckable(true);
        m_scriptDrawerToggle->setObjectName(QStringLiteral("mxXmScriptToggle"));
        m_scriptDrawerToggle->setCursor(Qt::PointingHandCursor);
        m_scriptDrawerToggle->setToolTip(QStringLiteral("查看或回滚脚本记录"));

        m_btnExportScript = new QPushButton(QStringLiteral("导出 .py"), m_scriptDrawerFrame);
        m_btnExportScript->setObjectName(QStringLiteral("mxXmHdrBtn"));
        m_btnExportScript->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        m_btnExportScript->setCursor(Qt::PointingHandCursor);
        m_btnExportScript->setToolTip(QStringLiteral("将本会话已执行的可复现建模与修复宏导出为 Python MCP 脚本"));

        actions->addWidget(m_scriptDrawerToggle);
        sdHdr->addStretch(1);
        sdHdr->addWidget(m_btnExportScript);
        sdV->addLayout(sdHdr);

        m_scriptDrawerBody = new QWidget(m_scriptDrawerFrame);
        auto* sBodyScroll = new QScrollArea(m_scriptDrawerBody);
        sBodyScroll->setWidgetResizable(true);
        sBodyScroll->setFrameShape(QFrame::NoFrame);
        sBodyScroll->setMinimumHeight(UiMetrics::controlHeight() + 6);
        sBodyScroll->setMaximumHeight(3 * UiMetrics::controlHeight());
        auto* sListHost = new QWidget(sBodyScroll);
        m_scriptListLayout = new QVBoxLayout(sListHost);
        m_scriptListLayout->setContentsMargins(0, 2, 0, 2);
        m_scriptListLayout->setSpacing(3);
        sBodyScroll->setWidget(sListHost);
        auto* sBodyLay = new QVBoxLayout(m_scriptDrawerBody);
        sBodyLay->setContentsMargins(0, 0, 0, 0);
        sBodyLay->addWidget(sBodyScroll);
        sdV->addWidget(m_scriptDrawerBody);
        bv->insertWidget(bv->indexOf(m_scrollArea), m_scriptDrawerFrame);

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
        inRow->setContentsMargins(0, 0, 0, 0);
        inRow->setSpacing(6);

        m_btnSlash = new QPushButton(QStringLiteral("/"), m_composerFrame);
        m_btnSlash->setObjectName(QStringLiteral("mxXmSlashBtn"));
        m_btnSlash->setProperty("square", true);
        m_btnSlash->setAccessibleName(QStringLiteral("快捷指令"));
        m_btnSlash->setCursor(Qt::PointingHandCursor);
        m_btnSlash->setToolTip(QStringLiteral("快捷指令 (/)"));

        m_btnVisionSnap = new QPushButton(QStringLiteral("视口"), m_composerFrame);
        m_btnVisionSnap->setObjectName(QStringLiteral("mxXmVisionBtn"));
        m_btnVisionSnap->setCheckable(true);
        m_btnVisionSnap->setAccessibleName(QStringLiteral("发送时附带视口截图"));
        m_btnVisionSnap->setCursor(Qt::PointingHandCursor);
        m_btnVisionSnap->setToolTip(QStringLiteral("开启后发送问题时一并发送当前三维视口截图"));

        m_inputEdit = new QLineEdit(m_composerFrame);
        m_inputEdit->setObjectName(QStringLiteral("mxXmInput"));
        m_inputEdit->setMinimumWidth(0);
        m_inputEdit->setPlaceholderText(QStringLiteral("输入问题或指令"));

        m_btnSend = new QPushButton(QStringLiteral("发送"), m_composerFrame);
        m_btnSend->setObjectName(QStringLiteral("mxXmSendBtn"));
        m_btnSend->setProperty("primary", true);
        m_inputEdit->setAccessibleName(QStringLiteral("输入问题或指令"));
        m_inputEdit->setToolTip(QStringLiteral("按 Enter 发送，输入 / 打开快捷指令"));
        m_btnSend->setCursor(Qt::PointingHandCursor);
        m_btnSend->setToolTip(QStringLiteral("发送 (Enter)"));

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
                {"/体检    检查几何、网格与多体自由度",             "diagnose",       true},
                {"/几何    自动构建带孔与圆角的参数化轴承支座实体",               "geo-wizard",     true},
                {"/草图    在 XY 基准面绘制五孔法兰约束草图并拉伸成体",           "sketch-extrude", true},
                {"/网格    并行剖分当前装配体四面体网格并输出雅可比质量",         "mesh-all",       true},
                {"/建机构  从 CAD 装配生成运动体与同轴旋转副",            "cad-to-motion",  true},
                {"/刚转柔  将活动运动体转为 Craig-Bampton 柔性体并提取模态频率",  "rigid-to-flex",  true},
                {"/原理图  打开二维交互机电液回路原理图工作台",                   "mp-schematic",   true},
                {"/求解    立即执行当前方案多体/刚柔/机电液耦合求解",             "solve",          true},
                {"/解读    逐通道查看绝对峰值与均方根，优先列出测量与载荷",        "interpret",      true},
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

        updateActionVisibility();
    }

    void MxXiaoMaiChatPanel::updateActionVisibility()
    {
        const bool history = !m_sessionDrawerFrame->isHidden();
        const bool stages = m_sopToggle->isChecked() && !m_sopToggle->isHidden();
        const bool scripts = m_scriptDrawerToggle->isChecked();
        const bool hasMessages = m_msgLayout->count() != 0;
        const bool expanded = hasMessages && m_quickToggle->isChecked();
        m_actionBar->setVisible(!history);
        m_quickToggle->setVisible(hasMessages);
        m_quickToggle->setText(expanded ? QStringLiteral("收起") : QStringLiteral("常用"));
        if (hasMessages && !expanded) m_domainCombo->hide();
        m_sopToggle->setText(expanded ? QStringLiteral("流程") : QStringLiteral("建模流程"));
        m_scriptDrawerToggle->setText(expanded ? QStringLiteral("脚本") : QStringLiteral("脚本记录"));
        if (!hasMessages || expanded) m_domainCombo->show();
        m_chipHost->setVisible(!history && !stages && !scripts && (!hasMessages || expanded));
        m_sopBarFrame->setVisible(!history && stages && !scripts);
        m_scriptDrawerFrame->setVisible(!history && scripts);
    }

    void MxXiaoMaiChatPanel::rebuildQuickChipsForDomain(int domainIndex)
    {
        m_activeDomainIndex = std::clamp(domainIndex, 0, m_domainCombo->count() - 1);
        m_domainCombo->setCurrentIndex(m_activeDomainIndex);
        m_sopToggle->setChecked(false);
        setScriptDrawerExpanded(false);
        updateActionVisibility();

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
                {"模型检查",   "diagnose",      true},
                {"轴承座",   "geo-wizard",    true},
                {"体网格", "mesh-all",      true},
                {"建机构",  "cad-to-motion", true},
                {"刚转柔", "rigid-to-flex", true},
                {"开始求解",   "solve",         true}
            };
        }
        else if (m_activeDomainIndex == 1)
        {
            specs = {
                {"轴承座特征建模", "geo-wizard",     true},
                {"草图拉伸五孔盘", "sketch-extrude", true},
                {"长方体","创建一个长 100 宽 60 高 24 的长方体", false},
                {"立边倒圆角 R3",  "对当前零件倒圆角 3mm",                false}
            };
        }
        else if (m_activeDomainIndex == 2)
        {
            specs = {
                {"装配体网格", "mesh-all",             true},
                {"5 mm 体网格",  "划分 5mm 四面体网格",  false},
                {"刚转柔耦合网格",   "rigid-to-flex",        true},
                {"模型检查",     "diagnose",             true}
            };
        }
        else if (m_activeDomainIndex == 3)
        {
            specs = {
                {"CAD 建机构",  "cad-to-motion", true},
                {"刚转柔模态提取", "rigid-to-flex", true},
                {"自由度检查","diagnose",     true},
                {"机电液回路图",   "mp-schematic",  true}
            };
        }
        else
        {
            specs = {
                {"开始求解",       "solve",     true},
                {"通道峰值", "interpret", true},
                {"动应力变形云图", "contour",   true},
                {"参数扫描",   "sweep",     true}
            };
        }

        const int cols = (specs.size() >= 6) ? 3 : 2;
        for (int i = 0; i < specs.size(); ++i)
        {
            auto* b = new QPushButton(QString::fromUtf8(specs[i].label), m_chipHost);
            b->setObjectName(QStringLiteral("mxXmChipBtn"));
            b->setFixedHeight(UiMetrics::controlHeight());
            b->setMinimumWidth(0);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            b->setCursor(Qt::PointingHandCursor);
            const QString payload = QString::fromUtf8(specs[i].keyOrPrompt);
            const bool isQuick = specs[i].isQuickKey;
            b->setToolTip(isQuick
                ? QStringLiteral("执行%1").arg(QString::fromUtf8(specs[i].label))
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
        const int g = UiMetrics::rowGap();
        const int h = UiMetrics::controlHeight();
        m_btnClose->setFixedSize(UiMetrics::windowHeaderControl(), UiMetrics::windowHeaderControl());
        m_sessionBarFrame->layout()->setContentsMargins(g, g, g, 0);
        m_chipGrid->setSpacing(g);
        m_sopBarFrame->layout()->setSpacing(g);
        m_sessionDrawerFrame->layout()->setContentsMargins(g, g, g, 0);
        m_sessionListWidget->setMinimumHeight(h * 2);
        m_sessionListWidget->setMaximumHeight(h * 5);
        m_scrollArea->parentWidget()->layout()->setContentsMargins(g, g, g, g);
        XiaoMaiUi::applyChat(m_cardFrame, m_headerFrame, QStringLiteral(
            "QPushButton[sopState='in_progress'] { background:%1; color:%2; border-color:%3; }"
            "QPushButton[sopState='done'] { color:%4; border-color:%4; }"
            "QPushButton[sopState='blocked'] { color:%5; border-color:%5; }"
            "QFrame#mxXmHitlCard, QFrame#mxXmAuditCard, QFrame#mxXmDiagCard, QFrame#mxXmScriptDrawer {"
            " background:%6; border:1px solid %7; border-radius:4px; }"
            "QFrame#mxXmAuditCard[blocked='true'], QFrame#mxXmDiagCard { border-left:2px solid %5; }"
            "QFrame#mxXmIssueRow { border-left:2px solid %8; }"
            "QFrame#mxXmIssueRow[isError='true'] { border-left-color:%5; }"
            "QLabel#mxXmCardTitle { font-weight:600; }"
            "QLabel#mxXmScriptCode[evicted='true'] { color:%9; }")
            .arg(UiPalette::selectedHex(), UiPalette::selectedTextHex(), UiPalette::primaryHex(),
                 UiPalette::successHex(), UiPalette::errorHex(), UiPalette::panelHex(),
                 UiPalette::borderHex(), UiPalette::warningHex(), UiPalette::mutedHex()));

        // 先给单次操作和导航按钮留足文字空间，分类下拉承接剩余宽度。
        m_domainCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_domainCombo->setMinimumWidth(5 * UiMetrics::bodyFontSize());

        // 同步重渲染全部已有富文本回复，确保切换深色/浅色/护眼主题时历史消息与脚本抽屉配色同步更新
        for (const auto& pair : m_markdownHistory)
        {
            if (pair.first)
                pair.first->setHtmlContent(renderEngineeringMarkdownToHtml(pair.second));
        }
        refreshScriptDrawer(m_cachedScripts, m_cachedUndoDepth);
        rebalanceBubbleWidths();
        update();
    }

    void MxXiaoMaiChatPanel::setDockedPresentation(bool docked)
    {
        m_dockedPresentation = docked;
        m_btnDockMode->setText(docked ? QStringLiteral("悬浮") : QStringLiteral("停靠"));
        m_btnWideMode->setVisible(!docked);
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
        m_idleBadgeText = statusText.isEmpty() ? QStringLiteral("%1 项工具").arg(m_toolCount) : statusText;
        m_titleLbl->setToolTip((onlineConfigured ? QStringLiteral("模型接口\n") : QStringLiteral("离线模式\n"))
                               + m_idleBadgeText);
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
        return qMax(100, m_scrollArea->viewport()->width());
    }

    void MxXiaoMaiChatPanel::rebalanceBubbleWidths()
    {
        const int maxW = bubbleMaxWidth();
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
    }

    bool MxXiaoMaiChatPanel::eventFilter(QObject* watched, QEvent* event)
    {
        if (m_scrollArea && watched == m_scrollArea->viewport() && event->type() == QEvent::Resize)
            rebalanceBubbleWidths();
        return QWidget::eventFilter(watched, event);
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
            auto* traceLbl = new AutoFitEngineeringBubble(bubbleMaxWidth(), row);
            traceLbl->setObjectName(QStringLiteral("mxXmTraceBody"));
            traceLbl->setPlainContent(stepTraces.join(QLatin1Char('\n')));
            m_richBubbles.push_back(traceLbl);
            rv->addWidget(traceLbl, 0, Qt::AlignLeft);
        }

        auto* rh = new QHBoxLayout();
        rh->setContentsMargins(0, 0, 0, 0);
        rh->setSpacing(6);

        if (isUser)
        {
            auto* bubble = new AutoFitEngineeringBubble(bubbleMaxWidth(), row);
            bubble->setObjectName(QStringLiteral("mxXmUserBubble"));
            bubble->setPlainContent(markdownOrPlain, true);
            m_richBubbles.push_back(bubble);
            rh->addStretch(1);
            rh->addWidget(bubble);
        }
        else
        {
            auto* bubble = new AutoFitEngineeringBubble(bubbleMaxWidth(), row);
            bubble->setObjectName(QStringLiteral("mxXmAssistantBubble"));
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
            btnUndo->setFixedHeight(UiMetrics::controlHeight());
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
        if (isUser) m_quickToggle->setChecked(false);
        updateActionVisibility();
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
        m_pendingStatusLbl->setTextFormat(Qt::PlainText);
        m_pendingStatusLbl->setProperty("status", true);
        m_pendingStatusLbl->setWordWrap(true);
        m_pendingStatusLbl->setMaximumWidth(bubbleMaxWidth());
        rv->addWidget(m_pendingStatusLbl, 0, Qt::AlignLeft);

        m_pendingStepsLbl = new QLabel(m_pendingRow);
        m_pendingStepsLbl->setObjectName(QStringLiteral("mxXmTraceBody"));
        m_pendingStepsLbl->setTextFormat(Qt::PlainText);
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
        m_quickToggle->setChecked(false);
        updateActionVisibility();
        m_btnSend->setText(QStringLiteral("停止"));
        m_btnSend->setToolTip(QStringLiteral("中止当前正在生成的响应与工具调用"));
        m_btnSend->setProperty("canceling", true);
        m_btnSend->style()->unpolish(m_btnSend);
        m_btnSend->style()->polish(m_btnSend);
        m_inputEdit->setEnabled(false);
        m_chipHost->setEnabled(false);
        m_sopBarFrame->setEnabled(false);
        m_btnSlash->setEnabled(false);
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
        m_btnSend->setToolTip(QStringLiteral("发送 (Enter)"));
        m_btnSend->setProperty("canceling", false);
        m_btnSend->style()->unpolish(m_btnSend);
        m_btnSend->style()->polish(m_btnSend);
        m_inputEdit->setEnabled(true);
        m_inputEdit->setFocus();
        m_chipHost->setEnabled(true);
        m_sopBarFrame->setEnabled(true);
        m_btnSlash->setEnabled(true);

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
            ? QStringLiteral("执行记录 (%1)").arg(stepTraces.size())
            : QStringLiteral("执行记录");
        auto* btnToggle = new QPushButton(baseHdr + QStringLiteral(" · 展开"), thRow);
        btnToggle->setObjectName(QStringLiteral("mxXmTraceBtn"));
        btnToggle->setCursor(Qt::PointingHandCursor);
        btnToggle->setFixedHeight(UiMetrics::controlHeight());
        btnToggle->setToolTip(QStringLiteral("展开或收起本轮工具调用参数与返回结果详情"));

        auto* detailLbl = new AutoFitEngineeringBubble(bubbleMaxWidth(), thRow);
        detailLbl->setObjectName(QStringLiteral("mxXmTraceBody"));
        detailLbl->setPlainContent(combinedTrace);
        detailLbl->hide();
        m_richBubbles.push_back(detailLbl);

        connect(btnToggle, &QPushButton::clicked, detailLbl, [btnToggle, detailLbl, baseHdr] {
            const bool next = !detailLbl->isVisible();
            detailLbl->setVisible(next);
            btnToggle->setText(baseHdr + (next ? QStringLiteral(" · 收起") : QStringLiteral(" · 展开")));
        });

        tv->addWidget(btnToggle);
        tv->addWidget(detailLbl);
        m_msgLayout->addWidget(thRow);
        updateActionVisibility();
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
        XiaoMaiChatSession empty;
        empty.activeDomainIndex = m_activeDomainIndex;
        renderRestoredSession(empty);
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
        m_profileQuickCombo->addItem(QStringLiteral("管理配置…"), QStringLiteral("__manage_profiles__"));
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
            m_btnSessionDrawer->setToolTip(QStringLiteral("当前对话：%1\n历史对话共 %2 条")
                                            .arg(m_activeSessionTitle).arg(entries.size()));
            m_titleLbl->setText(m_activeSessionTitle == QStringLiteral("新对话")
                                    ? QStringLiteral("小迈助手") : QStringLiteral("小迈助手 · %1").arg(m_activeSessionTitle));
        }
        rebuildFilteredSessionList();
    }

    void MxXiaoMaiChatPanel::setSessionDrawerExpanded(bool expanded)
    {
        if (!m_sessionDrawerFrame)
            return;
        m_sessionDrawerFrame->setVisible(expanded);
        m_btnSessionDrawer->setChecked(expanded);
        updateActionVisibility();
        setSessionIndexEntries(m_cachedSessionEntries, m_activeSessionId, m_activeSessionTitle);
        if (expanded && m_sessionSearchEdit)
            m_sessionSearchEdit->setFocus();
        else if (isVisible())
            focusInput();
        rebalanceBubbleWidths();
    }

    bool MxXiaoMaiChatPanel::isSessionDrawerExpanded() const
    {
        return m_sessionDrawerFrame && !m_sessionDrawerFrame->isHidden();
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
            it->setToolTip(rowText);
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
        const bool empty = m_sessionListWidget->count() == 0;
        m_emptySessions->setText(kw.isEmpty() ? QStringLiteral("暂无历史对话") : QStringLiteral("没有匹配的对话"));
        m_emptySessions->setVisible(empty);
        m_sessionListWidget->setVisible(!empty);
    }

    void MxXiaoMaiChatPanel::renderRestoredSession(const XiaoMaiChatSession& session)
    {
        m_streaming = false;
        if (m_btnSend)
        {
            m_btnSend->setText(QStringLiteral("发送"));
            m_btnSend->setToolTip(QStringLiteral("发送 (Enter)"));
            m_btnSend->setProperty("canceling", false);
            m_btnSend->style()->unpolish(m_btnSend);
            m_btnSend->style()->polish(m_btnSend);
        }
        if (m_inputEdit)
            m_inputEdit->setEnabled(true);
        m_chipHost->setEnabled(true);
        m_sopBarFrame->setEnabled(true);
        m_btnSlash->setEnabled(true);

        clearMessageWidgetsOnly();
        m_quickToggle->setChecked(false);
        selectDomainTab(session.activeDomainIndex);

        if (session.items.isEmpty())
            return;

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
        m_sopToggle->setVisible(visible);
        updateActionVisibility();
        const int n = std::min(stages.size(), m_sopStageButtons.size());
        for (int i = 0; i < n; ++i)
        {
            auto* b = m_sopStageButtons[i];
            QString st = QStringLiteral("pending");
            if (stages[i].status == StageStepStatus::InProgress) st = QStringLiteral("in_progress");
            else if (stages[i].status == StageStepStatus::Done)  st = QStringLiteral("done");
            else if (stages[i].status == StageStepStatus::Blocked) st = QStringLiteral("blocked");
            const QString state = st == "blocked" ? QStringLiteral("需处理") :
                                  st == "done" ? QStringLiteral("已完成") :
                                  st == "in_progress" ? QStringLiteral("进行中") : QStringLiteral("未开始");
            b->setToolTip(QStringLiteral("%1 · %2").arg(b->text(), state));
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
        updateActionVisibility();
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
        m_scriptDrawerToggle->setChecked(expanded);
        if (expanded) {
            m_quickToggle->setChecked(false);
            m_sopToggle->setChecked(false);
        }
        updateActionVisibility();
    }

    bool MxXiaoMaiChatPanel::isScriptDrawerExpanded() const
    {
        return m_scriptDrawerFrame && !m_scriptDrawerFrame->isHidden();
    }

    void MxXiaoMaiChatPanel::refreshScriptDrawer(const QVector<ScriptAuditEntry>& entries, int undoDepth)
    {
        m_cachedScripts   = entries;
        m_cachedUndoDepth = undoDepth;
        if (!m_scriptListLayout || !m_scriptDrawerToggle)
            return;

        m_scriptDrawerToggle->setToolTip(
            QStringLiteral("脚本记录 %1 条，可回滚 %2 步")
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
            emptyLbl->setStyleSheet(QStringLiteral("color:%1; ").arg(UiPalette::mutedHex()));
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
            row->setFixedHeight(UiMetrics::controlHeight() + 6);
            row->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            auto* hl = new QHBoxLayout(row);
            hl->setContentsMargins(6, 2, 6, 2);
            hl->setSpacing(6);

            const QString tierTag = (e.tier == SnapshotTier::FullWorkspace) ? QStringLiteral("全量 ·") : QStringLiteral("轻量 ·");
            QString shortScript = e.script;
            if (shortScript.size() > 42)
                shortScript = shortScript.left(41) + QStringLiteral("…");
            auto* lbl = new ElidedStatusLabel(QStringLiteral("%1 %2").arg(tierTag, shortScript), row);
            lbl->setObjectName(QStringLiteral("mxXmScriptCode"));
            lbl->setProperty("evicted", e.snapshotEvicted);
            lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            lbl->setMinimumWidth(0);
            lbl->setToolTip(QStringLiteral("%1 · %2\n依据: %3\n%4").arg(e.txId, e.label, e.basis, e.script));
            hl->addWidget(lbl, 1);

            auto* btnRb = new QPushButton(e.snapshotEvicted ? QStringLiteral("已淘汰") : QStringLiteral("回滚"), row);
            btnRb->setObjectName(QStringLiteral("mxXmHdrBtn"));
            btnRb->setEnabled(e.canUndo && !e.snapshotEvicted);
            btnRb->setFixedHeight(UiMetrics::controlHeight());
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
