#pragma execution_character_set("utf-8")
#include "MotionXiaoMaiAssistant.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QEvent>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextOption>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace MxMotionExt {

namespace {
constexpr double kPi = 3.14159265358979323846;

void drawFourPointStar(QPainter& p, const QPointF& c, double outerR, double innerR, double rotDeg)
{
    p.save();
    p.translate(c);
    p.rotate(rotDeg);
    QPainterPath path;
    for (int i = 0; i < 8; ++i) {
        const double r = (i % 2 == 0) ? outerR : innerR;
        const double a = i * (kPi / 4.0) - kPi * 0.5;
        const QPointF pt(std::cos(a) * r, std::sin(a) * r);
        if (i == 0) path.moveTo(pt);
        else path.lineTo(pt);
    }
    path.closeSubpath();
    p.drawPath(path);
    p.restore();
}

// Convert assistant Markdown + node/element references into crisp clickable Qt RichText HTML
QString markdownToEngineeringHtml(const QString& raw, bool dark)
{
    const QString linkCol = dark ? "#60b8ff" : "#0b63d6";
    const QString codeBg  = dark ? "#162232" : "#eef5fc";
    const QString codeFg  = dark ? "#93d5ff" : "#0f4b8f";
    const QString thBg    = dark ? "#1e2d40" : "#e8f2fc";
    const QString tdBdr   = dark ? "#3b516b" : "#c6d9ec";
    const QString hdrCol  = dark ? "#8dd3ff" : "#0c4a9c";

    auto formatInline = [&](QString s) -> QString {
        s = s.toHtmlEscaped();
        // Extract explicit [label](open:path) / [label](dir:path) links first so path strings aren't matched as node IDs
        QStringList linkSlots;
        const QString fileLinkBg = dark ? "#14304d" : "#e8f3ff";
        const QString fileLinkFg = dark ? "#7dd3fc" : "#0b57c4";
        QRegularExpression mdLinkRe(R"(\[([^\]]+)\]\(((?:open|dir):[^)]+)\))");
        QString out;
        int lastPos = 0;
        auto it = mdLinkRe.globalMatch(s);
        while (it.hasNext()) {
            const auto m = it.next();
            out += s.mid(lastPos, m.capturedStart() - lastPos);
            const QString label = m.captured(1);
            const QString href = m.captured(2);
            const int slotIdx = linkSlots.size();
            linkSlots.push_back(QString("<a href='%1' style='background:%2;color:%3;font-weight:600;text-decoration:none;padding:1px 5px;'>%4</a>")
                                .arg(href, fileLinkBg, fileLinkFg, label));
            out += QString("@@XMLINK%1@@").arg(slotIdx);
            lastPos = m.capturedEnd();
        }
        out += s.mid(lastPos);
        s = out;

        // Bold **text**
        s.replace(QRegularExpression(R"(\*\*([^*]+)\*\*)"), "<b>\\1</b>");
        // Inline code `code`
        s.replace(QRegularExpression(R"(`([^`]+)`)"),
                  QString("<span style='background:%1;color:%2;padding:0px 3px;font-family:Consolas,monospace;'>\\1</span>").arg(codeBg, codeFg));
        // Clickable Joint links: 运动副 #1 / 铰接 #1
        s.replace(QRegularExpression(QString::fromUtf8(R"((运动副|铰接|Joint)\s*#?(\d+))")),
                  QString("<a href='elem:\\2' style='color:%1;font-weight:600;text-decoration:underline;'>\\1 #\\2</a>").arg(linkCol));
        // Clickable Body links: 运动体 #2 / 刚体 #2 / 柔体 #2
        s.replace(QRegularExpression(QString::fromUtf8(R"((运动体|刚体|柔体|Body)\s*#?(\d+))")),
                  QString("<a href='node:\\2' style='color:%1;font-weight:600;text-decoration:underline;'>\\1 #\\2</a>").arg(linkCol));
        for (int k = 0; k < linkSlots.size(); ++k) {
            s.replace(QString("@@XMLINK%1@@").arg(k), linkSlots[k]);
        }
        return s;
    };

    const QStringList lines = raw.split('\n');
    QString html;
    int i = 0;
    while (i < lines.size()) {
        const QString ln = lines[i];
        const QString tr = ln.trimmed();

        // Markdown table block detection: | a | b | followed by | --- | --- |
        if (tr.startsWith('|') && tr.endsWith('|') && i + 1 < lines.size()) {
            const QString nextTr = lines[i + 1].trimmed();
            if (nextTr.startsWith('|') && nextTr.contains("---")) {
                html += QString("<table width='100%' cellspacing='0' cellpadding='3' style='border-collapse:collapse;margin:4px 0px;border:1px solid %1;font-size:11px;'>").arg(tdBdr);
                auto splitCells = [](const QString& row) {
                    QString inner = row.trimmed();
                    if (inner.startsWith('|')) inner.remove(0, 1);
                    if (inner.endsWith('|')) inner.chop(1);
                    QStringList cs = inner.split('|');
                    for (QString& c : cs) c = c.trimmed();
                    return cs;
                };
                const QStringList hdrCells = splitCells(tr);
                html += QString("<tr style='background:%1;'>").arg(thBg);
                for (const QString& hc : hdrCells) {
                    html += QString("<th style='border:1px solid %1;text-align:left;font-weight:600;'>%2</th>")
                        .arg(tdBdr, formatInline(hc));
                }
                html += "</tr>";
                i += 2;
                while (i < lines.size()) {
                    const QString rtr = lines[i].trimmed();
                    if (!rtr.startsWith('|') || !rtr.endsWith('|')) break;
                    const QStringList cells = splitCells(rtr);
                    html += "<tr>";
                    for (const QString& c : cells) {
                        html += QString("<td style='border:1px solid %1;'>%2</td>").arg(tdBdr, formatInline(c));
                    }
                    html += "</tr>";
                    ++i;
                }
                html += "</table>";
                continue;
            }
        }

        if (tr.startsWith("### ")) {
            html += QString("<div style='color:%1;font-weight:700;margin-top:4px;'>%2</div>").arg(hdrCol, formatInline(tr.mid(4)));
        } else if (tr.startsWith("## ")) {
            html += QString("<div style='color:%1;font-weight:700;font-size:13px;margin-top:5px;'>%2</div>").arg(hdrCol, formatInline(tr.mid(3)));
        } else if (tr.startsWith("- ") || tr.startsWith("* ")) {
            html += QString("• %1<br/>").arg(formatInline(tr.mid(2)));
        } else if (tr.isEmpty()) {
            html += "<br/>";
        } else {
            html += formatInline(ln) + "<br/>";
        }
        ++i;
    }
    while (html.endsWith("<br/>")) html.chop(5);
    return html;
}
} // namespace

// ============================================================================
// Floating Translucent Speech Bubble (above XiaoMai)
// ============================================================================
class XiaoMaiAssistant::SpeechBubbleWidget final : public QWidget {
public:
    explicit SpeechBubbleWidget(QWidget* parentWindow)
        : QWidget(parentWindow, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus)
    {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setCursor(Qt::PointingHandCursor);
    }

    void setContent(const QString& text, bool dark, XiaoMaiMood mood)
    {
        text_ = text;
        dark_ = dark;
        mood_ = mood;
        QFont f("Microsoft YaHei UI", 9);
        f.setPixelSize(12);
        QTextDocument doc;
        doc.setDefaultFont(f);
        doc.setDocumentMargin(0.0);
        QTextOption opt;
        opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        doc.setDefaultTextOption(opt);
        const int maxTextW = 264;
        doc.setTextWidth(maxTextW);
        doc.setPlainText(text_);
        const int idealW = static_cast<int>(std::ceil(doc.idealWidth()));
        const int textW = std::clamp(idealW, 96, maxTextW);
        doc.setTextWidth(textW);
        const int textH = static_cast<int>(std::ceil(doc.size().height()));
        const int w = textW + 30;
        const int h = std::clamp(textH + 22, 42, 340) + 12;
        resize(w, h);
        update();
    }

    std::function<void()> onClicked;

protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && onClicked) onClicked();
        hide();
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const QRectF body(3, 3, width() - 6, height() - 13);
        const double cx = width() * 0.52;

        QPainterPath path;
        path.addRoundedRect(body, 11.0, 11.0);
        QPainterPath tail;
        tail.moveTo(cx - 7.0, body.bottom() - 1.0);
        tail.lineTo(cx, body.bottom() + 8.0);
        tail.lineTo(cx + 7.0, body.bottom() - 1.0);
        tail.closeSubpath();
        path = path.united(tail);

        p.save();
        p.translate(0, 2);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 35, 62, dark_ ? 80 : 32));
        p.drawPath(path);
        p.restore();

        QLinearGradient bg(0, body.top(), 0, body.bottom());
        if (dark_) {
            bg.setColorAt(0.0, QColor(34, 46, 62, 242));
            bg.setColorAt(1.0, QColor(24, 34, 48, 242));
        } else {
            bg.setColorAt(0.0, QColor(253, 254, 255, 246));
            bg.setColorAt(1.0, QColor(236, 244, 252, 246));
        }
        const QColor rim = (mood_ == XiaoMaiMood::Alert)
            ? QColor(234, 88, 12, 220)
            : (dark_ ? QColor(56, 189, 248, 185) : QColor(22, 119, 255, 165));

        p.setPen(QPen(rim, 1.2));
        p.setBrush(bg);
        p.drawPath(path);

        QFont f("Microsoft YaHei UI", 9);
        f.setPixelSize(12);
        QTextDocument doc;
        doc.setDefaultFont(f);
        doc.setDocumentMargin(0.0);
        QTextOption opt;
        opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        doc.setDefaultTextOption(opt);
        const QRectF textArea = body.adjusted(12, 9, -12, -9);
        doc.setTextWidth(textArea.width());
        doc.setDefaultStyleSheet(QString("body { color: %1; }").arg(dark_ ? "#ecf4fc" : "#122842"));
        doc.setHtml(QString("<body>%1</body>").arg(text_.toHtmlEscaped().replace("\n", "<br/>")));
        p.save();
        p.translate(textArea.topLeft());
        doc.drawContents(&p, QRectF(0, 0, textArea.width(), textArea.height()));
        p.restore();
    }

private:
    QString text_;
    bool dark_ = false;
    XiaoMaiMood mood_ = XiaoMaiMood::Idle;
};

// Auto-sizing Rich HTML Chat Bubble (never clips long Markdown replies or wide tables)
class AutoFitRichBubble final : public QTextBrowser {
public:
    explicit AutoFitRichBubble(int bubbleW, QWidget* parent = nullptr)
        : QTextBrowser(parent), bubbleWidth_(bubbleW)
    {
        setObjectName("XiaoMaiAssistantBubble");
        setFrameShape(QFrame::NoFrame);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setOpenLinks(false);
        setOpenExternalLinks(false);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        document()->setDocumentMargin(2.0);
        QTextOption opt;
        opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        document()->setDefaultTextOption(opt);
        connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
                this, [this](const QSizeF&) { syncHeight(); });
    }

    void setHtmlContent(const QString& html)
    {
        setHtml(html);
        syncHeight();
    }

    void setBubbleWidth(int w)
    {
        const int clamped = std::max(180, w);
        if (bubbleWidth_ == clamped)
            return;
        bubbleWidth_ = clamped;
        syncHeight();
    }

    void syncHeight()
    {
        if (inSync_)
            return;
        inSync_ = true;
        const int innerW = std::max(120, bubbleWidth_ - 24);
        if (std::abs(document()->textWidth() - innerW) > 0.5)
            document()->setTextWidth(innerW);
        const double docH = document()->size().height();
        const bool needHScroll = document()->idealWidth() > innerW + 4.0;
        const int hExtra = needHScroll ? 10 : 0;
        const int targetH = std::max(34, static_cast<int>(std::ceil(docH)) + 20 + hExtra);
        if (width() != bubbleWidth_ || height() != targetH)
        {
            setFixedSize(bubbleWidth_, targetH);
            updateGeometry();
        }
        inSync_ = false;
    }

private:
    int bubbleWidth_ = 320;
    bool inSync_ = false;
};

// ============================================================================
// Concept B Titanium-Glass Floating AI Chat & Quick-Action Drawer
// ============================================================================
class XiaoMaiAssistant::ChatDrawerWidget final : public QWidget {
public:
    explicit ChatDrawerWidget(const QPixmap& avatar, QWidget* parentWindow)
        : QWidget(parentWindow, Qt::Tool | Qt::FramelessWindowHint)
        , avatar_(avatar)
    {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setMouseTracking(true);
        setMinimumSize(440, 440);
        resize(540, 560);

        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(10, 10, 10, 10);
        outer->setSpacing(0);

        card_ = new QFrame(this);
        card_->setObjectName("XiaoMaiChatCard");
        card_->setMouseTracking(true);
        outer->addWidget(card_);

        auto* cv = new QVBoxLayout(card_);
        cv->setContentsMargins(0, 0, 0, 0);
        cv->setSpacing(0);

        // 1. Sleek Concept B Titanium-Glass Header Band (支持按住整个标题栏自由拖动、双击切换宽屏)
        hdrFrame_ = new QFrame(card_);
        hdrFrame_->setObjectName("XiaoMaiHeaderBand");
        hdrFrame_->setCursor(Qt::SizeAllCursor);
        hdrFrame_->setToolTip(QString::fromUtf8("按住标题栏自由拖动窗口 · 双击切换宽屏 · 拖拽边缘/右下角调整大小 · Esc 收起"));
        auto* hdr = new QHBoxLayout(hdrFrame_);
        hdr->setContentsMargins(11, 8, 9, 8);
        hdr->setSpacing(5);

        auto* miniAvatar = new QLabel(hdrFrame_);
        miniAvatar->setObjectName("XiaoMaiAvatarBadge");
        miniAvatar->setFixedSize(32, 32);
        miniAvatar->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        if (!avatar_.isNull()) {
            miniAvatar->setPixmap(avatar_.scaled(26, 26, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
        miniAvatar->setAlignment(Qt::AlignCenter);

        auto* titleCol = new QVBoxLayout();
        titleCol->setContentsMargins(2, 0, 4, 0);
        titleCol->setSpacing(1);
        titleLbl_ = new QLabel(QString::fromUtf8("小迈 AI"), hdrFrame_);
        titleLbl_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        subLbl_ = new QLabel(QString::fromUtf8("● 就绪 · 14 项多体工具"), hdrFrame_);
        subLbl_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        titleCol->addWidget(titleLbl_);
        titleCol->addWidget(subLbl_);

        auto* reportBtn = new QPushButton(QString::fromUtf8("报告"), hdrFrame_);
        reportBtn->setObjectName("XiaoMaiHdrBtn");
        reportBtn->setFixedHeight(25);
        reportBtn->setCursor(Qt::PointingHandCursor);
        reportBtn->setToolTip(QString::fromUtf8("打开多模板 Word (.docx) + HTML/PDF 签审计算书生成器"));

        wideBtn_ = new QPushButton(QString::fromUtf8("宽屏"), hdrFrame_);
        wideBtn_->setObjectName("XiaoMaiHdrBtn");
        wideBtn_->setFixedHeight(25);
        wideBtn_->setCursor(Qt::PointingHandCursor);
        wideBtn_->setToolTip(QString::fromUtf8("在紧凑悬浮窗与宽屏视图间切换，亦可拖拽边缘缩放"));

        auto* cfgBtn = new QPushButton(QString::fromUtf8("模型"), hdrFrame_);
        cfgBtn->setObjectName("XiaoMaiHdrBtn");
        cfgBtn->setFixedHeight(25);
        cfgBtn->setCursor(Qt::PointingHandCursor);
        cfgBtn->setToolTip(QString::fromUtf8("配置云端中转站 / 本地 Ollama / 内网 vLLM 与可用模型"));

        auto* clearBtn = new QPushButton(QString::fromUtf8("清空"), hdrFrame_);
        clearBtn->setObjectName("XiaoMaiHdrBtn");
        clearBtn->setFixedHeight(25);
        clearBtn->setCursor(Qt::PointingHandCursor);

        auto* closeBtn = new QPushButton(QString::fromUtf8("×"), hdrFrame_);
        closeBtn->setObjectName("XiaoMaiCloseBtn");
        closeBtn->setFixedSize(25, 25);
        closeBtn->setCursor(Qt::PointingHandCursor);
        closeBtn->setToolTip(QString::fromUtf8("收起对话窗（Esc；按 F2 可完全隐藏小迈）"));

        connect(reportBtn, &QPushButton::clicked, this, [this]() {
            if (onQuickAction) onQuickAction("report");
        });
        connect(wideBtn_, &QPushButton::clicked, this, [this]() {
            setWideMode(!wideMode_);
            if (onResized) onResized();
        });
        connect(cfgBtn, &QPushButton::clicked, this, [this]() {
            if (onQuickAction) onQuickAction("llm-config");
        });

        hdr->addWidget(miniAvatar);
        hdr->addLayout(titleCol, 1);
        hdr->addWidget(reportBtn);
        hdr->addWidget(wideBtn_);
        hdr->addWidget(cfgBtn);
        hdr->addWidget(clearBtn);
        hdr->addWidget(closeBtn);
        cv->addWidget(hdrFrame_);

        // 2. Main Body Container (Quick Chips + Scrollable Chat + Unified Composer)
        auto* body = new QWidget(card_);
        auto* bv = new QVBoxLayout(body);
        bv->setContentsMargins(12, 9, 12, 11);
        bv->setSpacing(9);

        auto* chipGrid = new QGridLayout();
        chipGrid->setContentsMargins(0, 0, 0, 0);
        chipGrid->setHorizontalSpacing(6);
        chipGrid->setVerticalSpacing(6);
        struct ChipDef { const char* label; const char* cmd; };
        const ChipDef chips[] = {
            {"模型体检",  "diagnose"},
            {"立即求解",  "solve"},
            {"结果解读",  "interpret"},
            {"曲线极值",  "focus-peak"},
            {"脚本批算",  "profile"},
            {"动画回放",  "animate"},
        };
        for (int i = 0; i < 6; ++i) {
            auto* b = new QPushButton(QString::fromUtf8(chips[i].label), body);
            b->setObjectName("XiaoMaiChip");
            b->setCursor(Qt::PointingHandCursor);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setMinimumHeight(28);
            const QString key = QString::fromLatin1(chips[i].cmd);
            connect(b, &QPushButton::clicked, this, [this, key]() {
                if (onQuickAction) onQuickAction(key);
            });
            chipBtns_.push_back(b);
            chipGrid->addWidget(b, i / 3, i % 3);
        }
        bv->addLayout(chipGrid);

        scroll_ = new QScrollArea(body);
        scroll_->setWidgetResizable(true);
        scroll_->setFrameShape(QFrame::NoFrame);
        scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        msgHost_ = new QWidget(scroll_);
        msgLayout_ = new QVBoxLayout(msgHost_);
        msgLayout_->setContentsMargins(0, 2, 4, 2);
        msgLayout_->setSpacing(9);
        msgLayout_->addStretch(1);
        scroll_->setWidget(msgHost_);
        bv->addWidget(scroll_, 1);

        // 3. Unified Frosted Glass Input Composer Pill + Slash Industry Command Trigger
        auto* composer = new QFrame(body);
        composer->setObjectName("XiaoMaiComposer");
        auto* inRow = new QHBoxLayout(composer);
        inRow->setContentsMargins(6, 4, 5, 4);
        inRow->setSpacing(5);

        auto* slashBtn = new QPushButton("/", composer);
        slashBtn->setObjectName("XiaoMaiSlashBtn");
        slashBtn->setFixedSize(26, 26);
        slashBtn->setCursor(Qt::PointingHandCursor);
        slashBtn->setToolTip(QString::fromUtf8("多体快捷指令菜单（/体检、/求解、/解读、/扫描、/报告...）"));

        input_ = new QLineEdit(composer);
        input_->setObjectName("XiaoMaiInput");
        input_->setPlaceholderText(QString::fromUtf8("输入多体仿真问题或键入 / 打开快捷指令..."));
        sendBtn_ = new QPushButton(QString::fromUtf8("发送"), composer);
        sendBtn_->setObjectName("XiaoMaiSendBtn");
        sendBtn_->setFixedSize(62, 28);
        sendBtn_->setCursor(Qt::PointingHandCursor);
        inRow->addWidget(slashBtn);
        inRow->addWidget(input_, 1);
        inRow->addWidget(sendBtn_);
        bv->addWidget(composer);

        cv->addWidget(body, 1);

        auto showSlashMenu = [this, slashBtn]() {
            QMenu menu(this);
            struct SlashItem { const char* label; const char* prompt; bool sendImmediately; };
            const SlashItem items[] = {
                {"/报告  打开多模板 Word/PDF 计算书生成器", "report", true},
                {"/体检  全面检查当前多体模型拓扑与求解状态", "diagnose", true},
                {"/求解  立即求解当前方案并汇总关键指标", "solve", true},
                {"/解读  读取并解读全部已求解通道峰值与均方根", "interpret", true},
                {"/扫描  用内置 Python 3.7 执行多组质量/刚度参数扫描...", "请调用 motion_run_python 对当前活动运动体质量做 3 组参数扫描，比较各组关键通道峰值并输出对比表格。", false},
                {"/对比  克隆纯运动学工况并与动力学对比...", "请调用 motion_clone_scenario 克隆一个 Kinematic 运动学工况并求解，对比位移与驱动反力差异。", false},
            };
            for (const auto& it : items) {
                const QString pr = QString::fromUtf8(it.prompt);
                const bool autoSend = it.sendImmediately;
                menu.addAction(QString::fromUtf8(it.label), [this, pr, autoSend]() {
                    if (autoSend) {
                        input_->clear();
                        if (onSendText) onSendText(pr);
                    } else {
                        input_->setText(pr);
                        input_->setFocus();
                        input_->selectAll();
                    }
                });
            }
            const QPoint anchor = slashBtn->mapToGlobal(QPoint(0, 0));
            const QSize sh = menu.sizeHint();
            menu.exec(QPoint(anchor.x(), anchor.y() - sh.height() - 4));
        };

        connect(slashBtn, &QPushButton::clicked, this, showSlashMenu);
        connect(input_, &QLineEdit::textEdited, this, [this, showSlashMenu](const QString& t) {
            if (t == "/") {
                input_->clear();
                showSlashMenu();
            }
        });

        auto sendOrCancel = [this]() {
            if (streaming_) {
                if (onCancel) onCancel();
                return;
            }
            const QString txt = input_->text().trimmed();
            if (txt.isEmpty()) return;
            input_->clear();
            if (onSendText) onSendText(txt);
        };
        connect(sendBtn_, &QPushButton::clicked, this, sendOrCancel);
        connect(input_, &QLineEdit::returnPressed, this, sendOrCancel);
        connect(clearBtn, &QPushButton::clicked, this, [this]() {
            clearMessages();
            if (onClearChat) onClearChat();
        });
        connect(closeBtn, &QPushButton::clicked, this, [this]() { hide(); });

        applyTheme(false);
        addMessage(QString::fromUtf8("你好，我是 MxSim.Motion 多体工程助手 **小迈**。\n"
                                     "已接入 **14 项多体工程工具与内置 Python 3.7 命令流**。点击顶栏 **报告** 或键入 `/报告` 可打开计算书生成器，点击回复中的 `运动体 #1` / `运动副 #1` 可联动三维视口聚焦。"),
                   false);
    }

    void rebalanceBubbles()
    {
        const int maxBw = bubbleMaxWidth();
        QFont uf("Microsoft YaHei UI");
        uf.setPixelSize(12);
        const QFontMetrics ufm(uf);
        for (QLabel* lb : bubbleLabels_) {
            if (lb) {
                lb->setMaximumWidth(maxBw);
                if (lb->objectName() == QLatin1String("XiaoMaiUserBubble")) {
                    const int idealW = std::min(maxBw, ufm.horizontalAdvance(lb->text()) + 34);
                    lb->setMinimumWidth(std::max(56, idealW));
                }
                lb->updateGeometry();
            }
        }
        for (AutoFitRichBubble* rb : richBubbles_) {
            if (rb) rb->setBubbleWidth(maxBw);
        }
        if (pendingLabel_) pendingLabel_->setMaximumWidth(maxBw + 12);
        if (pendingReplyBrowser_) pendingReplyBrowser_->setBubbleWidth(maxBw);
        if (msgHost_) msgHost_->adjustSize();
    }

    void setWideMode(bool wide)
    {
        wideMode_ = wide;
        resize(wideMode_ ? 690 : 540, wideMode_ ? 700 : 560);
        if (wideBtn_) wideBtn_->setText(wideMode_ ? QString::fromUtf8("紧凑") : QString::fromUtf8("宽屏"));
        rebalanceBubbles();
    }

    bool isWideMode() const { return wideMode_; }
    int bubbleMaxWidth() const { return std::max(280, width() - 62); }
    bool isUserPositioned() const { return userPositioned_; }
    void resetUserPosition() { userPositioned_ = false; }

    void setModelStatusText(const QString& statusTxt)
    {
        idleSubText_ = statusTxt.isEmpty()
            ? QString::fromUtf8("● 就绪 · 14 项多体工具 · 流式")
            : statusTxt;
        if (subLbl_ && !pendingRow_) subLbl_->setText(idleSubText_);
    }

    void applyTheme(bool dark)
    {
        dark_ = dark;
        if (dark_) {
            card_->setStyleSheet(
                "QFrame#XiaoMaiChatCard {"
                "  background: #1c2633;"
                "  border: 1px solid #3c526e; border-top: 2px solid #38bdf8; border-radius: 4px;"
                "}"
                "QFrame#XiaoMaiHeaderBand {"
                "  background: #243142;"
                "  border-bottom: 1px solid #34475f; border-top-left-radius: 4px; border-top-right-radius: 4px;"
                "}"
                "QLabel#XiaoMaiAvatarBadge {"
                "  background: rgba(56,189,248,34); border: 1px solid rgba(56,189,248,95); border-radius: 4px;"
                "}"
                "QScrollArea, QWidget { background: transparent; color: #ebf3fc; font-family: 'Microsoft YaHei UI'; font-size: 12px; }"
                "QPushButton#XiaoMaiHdrBtn {"
                "  background: rgba(45,62,84,220); border: 1px solid #486280; border-radius: 4px;"
                "  color: #dbeafe; padding: 0px 9px; font-size: 11px; font-weight: 500; min-width: 44px; max-width: 16777215px;"
                "}"
                "QPushButton#XiaoMaiHdrBtn:hover { background: #1f4870; border-color: #38bdf8; color: #ffffff; }"
                "QPushButton#XiaoMaiCloseBtn {"
                "  background: transparent; border: 1px solid transparent; border-radius: 4px; color: #9ab0c7; font-size: 14px; min-width: 25px; max-width: 25px; padding: 0px;"
                "}"
                "QPushButton#XiaoMaiCloseBtn:hover { background: rgba(239,68,68,180); color: #ffffff; }"
                "QPushButton#XiaoMaiChip {"
                "  background: rgba(38,52,70,220); border: 1px solid #3d5470; border-radius: 4px;"
                "  color: #cfe3f8; padding: 5px 8px; font-size: 11px; font-weight: 500; min-width: 112px; max-width: 16777215px;"
                "}"
                "QPushButton#XiaoMaiChip:hover { background: #1e4268; border-color: #38bdf8; color: #ffffff; }"
                "QFrame#XiaoMaiComposer {"
                "  background: #141d28; border: 1px solid #3e5775; border-radius: 4px;"
                "}"
                "QLineEdit#XiaoMaiInput { background: transparent; border: none; color: #f0f7ff; font-size: 12px; padding: 2px 4px; }"
                "QPushButton#XiaoMaiSendBtn {"
                "  background: #1677ff;"
                "  border: 1px solid #38bdf8; border-radius: 4px; color: #ffffff; font-weight: 600; font-size: 12px; min-width: 62px; max-width: 62px; padding: 0px;"
                "}"
                "QPushButton#XiaoMaiSendBtn[canceling='true'] {"
                "  background: #dc2626; border-color: #f87171; color: #ffffff;"
                "}"
                "QPushButton#XiaoMaiSlashBtn {"
                "  background: rgba(45,62,84,220); border: 1px solid #486280; border-radius: 4px; color: #93d5ff; font-weight: 700; font-size: 12px; min-width: 26px; max-width: 26px; padding: 0px;"
                "}"
                "QPushButton#XiaoMaiSlashBtn:hover { background: #1f4870; border-color: #38bdf8; color: #ffffff; }"
                "QPushButton#XiaoMaiUndoBtn {"
                "  background: rgba(234,88,12,48); border: 1px solid rgba(251,146,60,180); border-radius: 4px; color: #fed7aa; padding: 3px 12px; font-size: 11px; font-weight: 600; min-width: 144px; max-width: 16777215px;"
                "}"
                "QPushButton#XiaoMaiUndoBtn:hover { background: rgba(234,88,12,180); color: #ffffff; }"
                "QPushButton#XiaoMaiUndoBtn:disabled { background: rgba(38,52,70,120); border-color: #3c5068; color: #7e97b2; }"
                "QPushButton#XiaoMaiSendBtn:disabled { background: #33475e; border-color: #445a74; color: #96adc6; }"
                "QLabel#XiaoMaiUserBubble { background: #1677ff; color: #ffffff; border-radius: 4px; padding: 8px 11px; font-size: 12px; }"
                "QLabel#XiaoMaiAssistantBubble, QTextBrowser#XiaoMaiAssistantBubble { background: #222f40; color: #e8f1fb; border: 1px solid #39506b; border-radius: 4px; padding: 6px 9px; font-size: 12px; }"
                "QLabel#XiaoMaiPendingBubble { background: rgba(22,48,74,230); color: #93d5ff; border: 1px dashed rgba(56,189,248,180); border-radius: 4px; padding: 8px 10px; font-size: 11px; }"
                "QPushButton#XiaoMaiThinkingBtn { text-align: left; background: rgba(28,44,64,210); color: #7dd3fc; border: 1px solid rgba(56,189,248,110); border-radius: 4px; padding: 4px 10px; font-size: 11px; min-width: 220px; max-width: 16777215px; }"
                "QLabel#XiaoMaiThinkingDetail { background: rgba(20,32,48,215); color: #a8c5e0; border: 1px solid rgba(72,102,136,120); border-radius: 4px; padding: 6px 9px; font-size: 11px; }"
                "QScrollBar:vertical { background: transparent; width: 6px; margin: 2px; }"
                "QScrollBar::handle:vertical { background: #425872; border-radius: 3px; min-height: 24px; }"
                "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
                "QScrollBar:horizontal { background: transparent; height: 5px; margin: 1px 4px; }"
                "QScrollBar::handle:horizontal { background: #425872; border-radius: 2px; min-width: 24px; }"
                "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }"
            );
            titleLbl_->setStyleSheet("color:#f0f7ff; font-size:13px; font-weight:700; background:transparent;");
            subLbl_->setStyleSheet("color:#4ade80; font-size:11px; background:transparent;");
        } else {
            card_->setStyleSheet(
                "QFrame#XiaoMaiChatCard {"
                "  background: #f8fafc;"
                "  border: 1px solid #cbd5e1; border-top: 2px solid #1677ff; border-radius: 4px;"
                "}"
                "QFrame#XiaoMaiHeaderBand {"
                "  background: #f1f5f9;"
                "  border-bottom: 1px solid #cbd5e1; border-top-left-radius: 4px; border-top-right-radius: 4px;"
                "}"
                "QLabel#XiaoMaiAvatarBadge {"
                "  background: #eaf3ff; border: 1px solid #bdd7f2; border-radius: 4px;"
                "}"
                "QScrollArea, QWidget { background: transparent; color: #10243b; font-family: 'Microsoft YaHei UI'; font-size: 12px; }"
                "QPushButton#XiaoMaiHdrBtn {"
                "  background: #ffffff;"
                "  border: 1px solid #cbd5e1; border-radius: 4px; color: #244363; padding: 0px 9px; font-size: 11px; font-weight: 500; min-width: 44px; max-width: 16777215px;"
                "}"
                "QPushButton#XiaoMaiHdrBtn:hover { background: #e8f3ff; border-color: #1677ff; color: #0b57c4; }"
                "QPushButton#XiaoMaiCloseBtn {"
                "  background: transparent; border: 1px solid transparent; border-radius: 4px; color: #5f7994; font-size: 14px; min-width: 25px; max-width: 25px; padding: 0px;"
                "}"
                "QPushButton#XiaoMaiCloseBtn:hover { background: #fee2e2; color: #c23030; }"
                "QPushButton#XiaoMaiChip {"
                "  background: #ffffff;"
                "  border: 1px solid #cbd5e1; border-radius: 4px; color: #1f3c5c; padding: 5px 8px; font-size: 11px; font-weight: 500; min-width: 112px; max-width: 16777215px;"
                "}"
                "QPushButton#XiaoMaiChip:hover { background: #e8f3ff; border-color: #1677ff; color: #0b57c4; }"
                "QFrame#XiaoMaiComposer {"
                "  background: #ffffff; border: 1px solid #cbd5e1; border-radius: 4px;"
                "}"
                "QLineEdit#XiaoMaiInput { background: transparent; border: none; color: #10243b; font-size: 12px; padding: 2px 4px; }"
                "QPushButton#XiaoMaiSendBtn {"
                "  background: #1677ff;"
                "  border: 1px solid #0b69d4; border-radius: 4px; color: #ffffff; font-weight: 600; font-size: 12px; min-width: 62px; max-width: 62px; padding: 0px;"
                "}"
                "QPushButton#XiaoMaiSendBtn:hover { background: #0958d9; }"
                "QPushButton#XiaoMaiSendBtn[canceling='true'] {"
                "  background: #dc2626; border-color: #b91c1c; color: #ffffff;"
                "}"
                "QPushButton#XiaoMaiSlashBtn {"
                "  background: #eef5fc; border: 1px solid #bdd3e8; border-radius: 4px; color: #1677ff; font-weight: 700; font-size: 12px; min-width: 26px; max-width: 26px; padding: 0px;"
                "}"
                "QPushButton#XiaoMaiSlashBtn:hover { background: #dceeff; border-color: #1677ff; }"
                "QPushButton#XiaoMaiUndoBtn {"
                "  background: #fff7ed; border: 1px solid #fdba74; border-radius: 4px; color: #c2410c; padding: 3px 12px; font-size: 11px; font-weight: 600; min-width: 144px; max-width: 16777215px;"
                "}"
                "QPushButton#XiaoMaiUndoBtn:hover { background: #ea580c; border-color: #c2410c; color: #ffffff; }"
                "QPushButton#XiaoMaiUndoBtn:disabled { background: #f1f5f9; border-color: #cbd5e1; color: #64748b; }"
                "QPushButton#XiaoMaiSendBtn:disabled { background: #c5d6e8; border-color: #b4c8dc; color: #5c7692; }"
                "QLabel#XiaoMaiUserBubble { background: #1677ff; color: #ffffff; border-radius: 4px; padding: 8px 11px; font-size: 12px; }"
                "QLabel#XiaoMaiAssistantBubble, QTextBrowser#XiaoMaiAssistantBubble { background: #ffffff; color: #122840; border: 1px solid #cbd5e1; border-radius: 4px; padding: 6px 9px; font-size: 12px; }"
                "QLabel#XiaoMaiPendingBubble { background: rgba(235,246,255,245); color: #1b4b80; border: 1px dashed #60a5fa; border-radius: 4px; padding: 8px 10px; font-size: 11px; }"
                "QPushButton#XiaoMaiThinkingBtn { text-align: left; background: rgba(238,246,255,235); color: #1d4e89; border: 1px solid #c3daf2; border-radius: 4px; padding: 4px 10px; font-size: 11px; min-width: 220px; max-width: 16777215px; }"
                "QLabel#XiaoMaiThinkingDetail { background: rgba(246,250,255,240); color: #3c5876; border: 1px solid #d4e3f2; border-radius: 4px; padding: 6px 9px; font-size: 11px; }"
                "QScrollBar:vertical { background: transparent; width: 6px; margin: 2px; }"
                "QScrollBar::handle:vertical { background: #b9cadc; border-radius: 3px; min-height: 24px; }"
                "QScrollBar::handle:vertical:hover { background: #8faac6; }"
                "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
                "QScrollBar:horizontal { background: transparent; height: 5px; margin: 1px 4px; }"
                "QScrollBar::handle:horizontal { background: #b9cadc; border-radius: 2px; min-width: 24px; }"
                "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }"
            );
            titleLbl_->setStyleSheet("color:#10243b; font-size:13px; font-weight:700; background:transparent;");
            subLbl_->setStyleSheet("color:#16803d; font-size:11px; background:transparent;");
        }
        update();
    }

    void addMessage(const QString& text, bool isUser, bool offerUndo = false, const QString& undoNote = QString())
    {
        auto* row = new QWidget(msgHost_);
        auto* rv = new QVBoxLayout(row);
        rv->setContentsMargins(0, 0, 0, 0);
        rv->setSpacing(4);

        auto* rh = new QHBoxLayout();
        rh->setContentsMargins(0, 0, 0, 0);
        rh->setSpacing(6);

        if (isUser) {
            auto* bubble = new QLabel(row);
            bubble->setWordWrap(true);
            bubble->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
            const int maxBw = bubbleMaxWidth();
            bubble->setMaximumWidth(maxBw);
            QFont uf("Microsoft YaHei UI");
            uf.setPixelSize(12);
            const int idealW = std::min(maxBw, QFontMetrics(uf).horizontalAdvance(text) + 34);
            bubble->setMinimumWidth(std::max(56, idealW));
            bubble->setTextFormat(Qt::PlainText);
            bubble->setTextInteractionFlags(Qt::TextSelectableByMouse);
            bubble->setText(text);
            bubble->setObjectName("XiaoMaiUserBubble");
            bubbleLabels_.push_back(bubble);
            rh->addStretch(1);
            rh->addWidget(bubble);
        } else {
            auto* bubble = new AutoFitRichBubble(bubbleMaxWidth(), row);
            bubble->setHtmlContent(markdownToEngineeringHtml(text, dark_));
            connect(bubble, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
                const QString href = url.toString();
                if (href.startsWith("node:") && onNodeLink) onNodeLink(href.mid(5).toInt());
                else if (href.startsWith("elem:") && onElemLink) onElemLink(href.mid(5).toInt());
                else if (href.startsWith("open:")) QDesktopServices::openUrl(QUrl::fromLocalFile(href.mid(5)));
                else if (href.startsWith("dir:")) QDesktopServices::openUrl(QUrl::fromLocalFile(href.mid(4)));
            });
            richBubbles_.push_back(bubble);
            rh->addWidget(bubble);
            rh->addStretch(1);
        }
        rv->addLayout(rh);

        if (!isUser && offerUndo) {
            auto* actRow = new QHBoxLayout();
            actRow->setContentsMargins(2, 0, 0, 0);
            actRow->setSpacing(6);
            auto* noteLbl = new QLabel(undoNote.isEmpty() ? QString::fromUtf8("✓ 模型已更新") : undoNote, row);
            noteLbl->setStyleSheet(dark_ ? "color:#7dd3fc; font-size:11px;" : "color:#1d4e89; font-size:11px;");
            auto* undoBtn = new QPushButton(QString::fromUtf8("↩ 撤销本轮 AI 修改"), row);
            undoBtn->setObjectName("XiaoMaiUndoBtn");
            undoBtn->setCursor(Qt::PointingHandCursor);
            connect(undoBtn, &QPushButton::clicked, this, [this, undoBtn]() {
                if (onUndoEdit) onUndoEdit();
                undoBtn->setEnabled(false);
                undoBtn->setText(QString::fromUtf8("✓ 已撤销修改"));
            });
            actRow->addWidget(noteLbl);
            actRow->addWidget(undoBtn);
            actRow->addStretch(1);
            rv->addLayout(actRow);
        }

        const int idx = std::max(0, msgLayout_->count() - 1);
        msgLayout_->insertWidget(idx, row);
        scrollToBottomDeferred();
    }

    void beginPendingMessage(const QString& statusText)
    {
        if (pendingRow_) {
            msgLayout_->removeWidget(pendingRow_);
            pendingRow_->deleteLater();
            pendingRow_ = nullptr;
            pendingLabel_ = nullptr;
            pendingReplyBrowser_ = nullptr;
        }
        pendingRow_ = new QWidget(msgHost_);
        auto* rv = new QVBoxLayout(pendingRow_);
        rv->setContentsMargins(0, 0, 0, 0);
        rv->setSpacing(6);

        pendingLabel_ = new QLabel(statusText, pendingRow_);
        pendingLabel_->setObjectName("XiaoMaiPendingBubble");
        pendingLabel_->setWordWrap(true);
        pendingLabel_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        pendingLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        pendingLabel_->setMaximumWidth(bubbleMaxWidth() + 12);
        rv->addWidget(pendingLabel_, 0, Qt::AlignLeft);

        pendingReplyBrowser_ = new AutoFitRichBubble(bubbleMaxWidth(), pendingRow_);
        pendingReplyBrowser_->setVisible(false);
        connect(pendingReplyBrowser_, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
            const QString href = url.toString();
            if (href.startsWith("node:") && onNodeLink) onNodeLink(href.mid(5).toInt());
            else if (href.startsWith("elem:") && onElemLink) onElemLink(href.mid(5).toInt());
            else if (href.startsWith("open:")) QDesktopServices::openUrl(QUrl::fromLocalFile(href.mid(5)));
            else if (href.startsWith("dir:")) QDesktopServices::openUrl(QUrl::fromLocalFile(href.mid(4)));
        });
        rv->addWidget(pendingReplyBrowser_, 0, Qt::AlignLeft);

        const int idx = std::max(0, msgLayout_->count() - 1);
        msgLayout_->insertWidget(idx, pendingRow_);

        streaming_ = true;
        if (sendBtn_) {
            sendBtn_->setEnabled(true);
            sendBtn_->setText(QString::fromUtf8("停止"));
            sendBtn_->setProperty("canceling", true);
            sendBtn_->style()->unpolish(sendBtn_);
            sendBtn_->style()->polish(sendBtn_);
        }
        if (input_) input_->setEnabled(false);
        if (subLbl_) subLbl_->setText(QString::fromUtf8("● 流式推理中 · 点击停止可中断"));
        scrollToBottomDeferred();
    }

    void updatePendingMessage(const QString& statusText, const QString& liveReply = QString())
    {
        if (!pendingLabel_) {
            beginPendingMessage(statusText);
        } else {
            pendingLabel_->setText(statusText);
        }
        if (pendingReplyBrowser_) {
            if (!liveReply.trimmed().isEmpty()) {
                pendingReplyBrowser_->setHtmlContent(markdownToEngineeringHtml(liveReply + QString::fromUtf8(" ▌"), dark_));
                pendingReplyBrowser_->setVisible(true);
            } else {
                pendingReplyBrowser_->setVisible(false);
            }
        }
        scrollToBottomDeferred();
    }

    void finishPendingMessage(const QString& finalReply, const QString& thinkingTrace,
                              bool offerUndo = false, const QString& undoNote = QString())
    {
        if (pendingRow_) {
            msgLayout_->removeWidget(pendingRow_);
            pendingRow_->deleteLater();
            pendingRow_ = nullptr;
            pendingLabel_ = nullptr;
            pendingReplyBrowser_ = nullptr;
        }
        streaming_ = false;
        if (sendBtn_) {
            sendBtn_->setEnabled(true);
            sendBtn_->setText(QString::fromUtf8("发送"));
            sendBtn_->setProperty("canceling", false);
            sendBtn_->style()->unpolish(sendBtn_);
            sendBtn_->style()->polish(sendBtn_);
        }
        if (input_) { input_->setEnabled(true); input_->setFocus(); }
        if (subLbl_) subLbl_->setText(idleSubText_);

        if (!thinkingTrace.trimmed().isEmpty()) {
            auto* thRow = new QWidget(msgHost_);
            auto* tv = new QVBoxLayout(thRow);
            tv->setContentsMargins(0, 0, 0, 0);
            tv->setSpacing(3);

            QString displayTrace = thinkingTrace.trimmed();
            if (displayTrace.size() > 3600) {
                displayTrace = displayTrace.left(1200)
                    + QString::fromUtf8("\n\n…（中间推理草稿已折叠省略，共 %1 字）…\n\n").arg(displayTrace.size())
                    + displayTrace.right(2000);
            }

            auto* toggleBtn = new QPushButton(QString::fromUtf8("思考与工具调用过程（点击展开）  ▸"), thRow);
            toggleBtn->setObjectName("XiaoMaiThinkingBtn");
            toggleBtn->setCursor(Qt::PointingHandCursor);
            toggleBtn->setMaximumWidth(bubbleMaxWidth() + 10);

            auto* detailLbl = new QLabel(displayTrace, thRow);
            detailLbl->setObjectName("XiaoMaiThinkingDetail");
            detailLbl->setWordWrap(true);
            detailLbl->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
            detailLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            detailLbl->setMaximumWidth(bubbleMaxWidth() + 10);
            detailLbl->setVisible(false);
            bubbleLabels_.push_back(detailLbl);

            connect(toggleBtn, &QPushButton::clicked, detailLbl, [toggleBtn, detailLbl]() {
                const bool next = !detailLbl->isVisible();
                detailLbl->setVisible(next);
                toggleBtn->setText(next ? QString::fromUtf8("思考与工具调用过程（点击收起）  ▾")
                                        : QString::fromUtf8("思考与工具调用过程（点击展开）  ▸"));
            });

            tv->addWidget(toggleBtn);
            tv->addWidget(detailLbl);
            const int idx = std::max(0, msgLayout_->count() - 1);
            msgLayout_->insertWidget(idx, thRow);
        }

        if (!finalReply.trimmed().isEmpty()) {
            addMessage(finalReply, false, offerUndo, undoNote);
        } else {
            scrollToBottomDeferred();
        }
    }

    void scrollToBottomDeferred()
    {
        QTimer::singleShot(25, this, [this]() {
            if (scroll_ && scroll_->verticalScrollBar()) {
                scroll_->verticalScrollBar()->setValue(scroll_->verticalScrollBar()->maximum());
            }
        });
    }

    void clearMessages()
    {
        pendingRow_ = nullptr;
        pendingLabel_ = nullptr;
        pendingReplyBrowser_ = nullptr;
        bubbleLabels_.clear();
        richBubbles_.clear();
        while (msgLayout_->count() > 1) {
            QLayoutItem* it = msgLayout_->takeAt(0);
            if (it->widget()) it->widget()->deleteLater();
            delete it;
        }
        addMessage(QString::fromUtf8("对话与上下文记忆已重置，键入 `/` 可快速调出行业剧本~"), false);
    }

    void focusInput() { if (input_) input_->setFocus(); }

    std::function<void(const QString&)> onSendText;
    std::function<void(const QString&)> onQuickAction;
    std::function<void(const QString&)> onEmoteAction;
    std::function<void()> onClearChat;
    std::function<void()> onCancel;
    std::function<void()> onUndoEdit;
    std::function<void(int)> onNodeLink;
    std::function<void(int)> onElemLink;
    std::function<void()> onResized;

protected:
    int hitResizeEdges(const QPoint& localPos) const
    {
        // 位掩码：1=左 2=右 4=上 8=下（支持拖拽任意边缘与右下角自由调整大小）
        int edges = 0;
        const int grip = 14;
        if (localPos.x() >= width() - grip) edges |= 2;
        else if (localPos.x() <= grip) edges |= 1;
        if (localPos.y() >= height() - grip) edges |= 8;
        else if (localPos.y() <= 10) edges |= 4;
        return edges;
    }

    void updateEdgeCursor(int edges)
    {
        if ((edges == (2 | 8)) || (edges == (1 | 4))) setCursor(Qt::SizeFDiagCursor);
        else if ((edges == (1 | 8)) || (edges == (2 | 4))) setCursor(Qt::SizeBDiagCursor);
        else if (edges & (1 | 2)) setCursor(Qt::SizeHorCursor);
        else if (edges & (4 | 8)) setCursor(Qt::SizeVerCursor);
        else unsetCursor();
    }

    bool isInHeaderDragZone(const QPoint& drawerPos) const
    {
        if (!hdrFrame_) return false;
        const QPoint hdrPt = hdrFrame_->mapFrom(this, drawerPos);
        if (!hdrFrame_->rect().contains(hdrPt)) return false;
        QWidget* ch = hdrFrame_->childAt(hdrPt);
        return !qobject_cast<QAbstractButton*>(ch);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton) {
            const int edges = hitResizeEdges(event->pos());
            if (edges != 0) {
                resizingWindow_ = true;
                resizeEdges_ = edges;
                dragOriginGlobal_ = event->globalPos();
                resizeStartGeo_ = geometry();
                event->accept();
                return;
            }
            if (isInHeaderDragZone(event->pos())) {
                draggingWindow_ = true;
                dragOriginGlobal_ = event->globalPos();
                winOriginPos_ = pos();
                setCursor(Qt::ClosedHandCursor);
                event->accept();
                return;
            }
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (draggingWindow_) {
            QPoint nextPos = winOriginPos_ + (event->globalPos() - dragOriginGlobal_);
            if (QScreen* scr = QGuiApplication::screenAt(event->globalPos())) {
                const QRect ag = scr->availableGeometry();
                nextPos.setX(std::clamp(nextPos.x(), ag.left() - width() + 120, ag.right() - 120));
                nextPos.setY(std::clamp(nextPos.y(), ag.top() - 8, ag.bottom() - 60));
            }
            move(nextPos);
            userPositioned_ = true;
            event->accept();
            return;
        }
        if (resizingWindow_) {
            const QPoint d = event->globalPos() - dragOriginGlobal_;
            QRect g = resizeStartGeo_;
            const int minW = minimumWidth();
            const int minH = minimumHeight();
            if (resizeEdges_ & 2) g.setRight(std::max(g.left() + minW - 1, resizeStartGeo_.right() + d.x()));
            if (resizeEdges_ & 8) g.setBottom(std::max(g.top() + minH - 1, resizeStartGeo_.bottom() + d.y()));
            if (resizeEdges_ & 1) {
                const int maxLeft = resizeStartGeo_.right() - minW + 1;
                g.setLeft(std::min(maxLeft, resizeStartGeo_.left() + d.x()));
            }
            if (resizeEdges_ & 4) {
                const int maxTop = resizeStartGeo_.bottom() - minH + 1;
                g.setTop(std::min(maxTop, resizeStartGeo_.top() + d.y()));
            }
            setGeometry(g);
            userPositioned_ = true;
            event->accept();
            return;
        }
        const int edges = hitResizeEdges(event->pos());
        if (edges != 0) updateEdgeCursor(edges);
        else if (isInHeaderDragZone(event->pos())) setCursor(Qt::SizeAllCursor);
        else unsetCursor();
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (draggingWindow_ && event->button() == Qt::LeftButton) {
            draggingWindow_ = false;
            unsetCursor();
            event->accept();
            return;
        }
        if (resizingWindow_ && event->button() == Qt::LeftButton) {
            resizingWindow_ = false;
            resizeEdges_ = 0;
            unsetCursor();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && isInHeaderDragZone(event->pos())) {
            setWideMode(!wideMode_);
            if (onResized) onResized();
            event->accept();
            return;
        }
        QWidget::mouseDoubleClickEvent(event);
    }

    void resizeEvent(QResizeEvent* event) override
    {
        QWidget::resizeEvent(event);
        wideMode_ = (width() >= 600);
        if (wideBtn_) wideBtn_->setText(wideMode_ ? QString::fromUtf8("紧凑") : QString::fromUtf8("宽屏"));
        rebalanceBubbles();
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Escape) {
            hide();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(14, 34, 62, dark_ ? 95 : 28));
        p.drawRoundedRect(QRectF(9, 11, width() - 18, height() - 18), 4.0, 4.0);

        // 右下角微妙缩放抓手斜线（直观提示可拖拽调整窗口尺寸）
        const QColor gripCol = dark_ ? QColor(148, 176, 208, 150) : QColor(120, 152, 186, 165);
        p.setPen(QPen(gripCol, 1.3, Qt::SolidLine, Qt::RoundCap));
        const int rx = width() - 14;
        const int by = height() - 14;
        p.drawLine(rx - 9, by, rx, by - 9);
        p.drawLine(rx - 5, by, rx, by - 5);
        p.drawLine(rx - 1, by, rx, by - 1);
    }

private:
    QPixmap avatar_;
    QFrame* card_ = nullptr;
    QFrame* hdrFrame_ = nullptr;
    QLabel* titleLbl_ = nullptr;
    QLabel* subLbl_ = nullptr;
    QPushButton* wideBtn_ = nullptr;
    QString idleSubText_ = QString::fromUtf8("● 就绪 · 14 项多体工具 · 流式");
    QVector<QPushButton*> chipBtns_;
    QVector<QLabel*> bubbleLabels_;
    QVector<AutoFitRichBubble*> richBubbles_;
    QScrollArea* scroll_ = nullptr;
    QWidget* msgHost_ = nullptr;
    QVBoxLayout* msgLayout_ = nullptr;
    QWidget* pendingRow_ = nullptr;
    QLabel* pendingLabel_ = nullptr;
    AutoFitRichBubble* pendingReplyBrowser_ = nullptr;
    QLineEdit* input_ = nullptr;
    QPushButton* sendBtn_ = nullptr;
    bool dark_ = false;
    bool wideMode_ = false;
    bool streaming_ = false;
    bool draggingWindow_ = false;
    bool resizingWindow_ = false;
    bool userPositioned_ = false;
    int resizeEdges_ = 0;
    QPoint dragOriginGlobal_;
    QPoint winOriginPos_;
    QRect resizeStartGeo_;
};

// ============================================================================
// XiaoMaiAssistant — Expressive Animated Desktop Companion Following MainWindow
// ============================================================================
XiaoMaiAssistant::XiaoMaiAssistant(QWidget* hostWindow)
    : QWidget(hostWindow, Qt::Tool | Qt::FramelessWindowHint)
    , hostWindow_(hostWindow)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(124, 154);
    setToolTip(QString::fromUtf8("小迈智能体 · 单击开关对话 | 拖拽移动位置 | 双击互动表演 | 右键菜单 (F2 隐藏)"));

    avatarPixmap_.load(":/Motion/XiaoMai/xiaomai_avatar.png");
    blankFacePixmap_.load(":/Motion/XiaoMai/xiaomai_avatar_blankface.png");
    if (blankFacePixmap_.isNull()) blankFacePixmap_ = avatarPixmap_;
    headPixmap_.load(":/Motion/XiaoMai/xiaomai_head.png");
    torsoPixmap_.load(":/Motion/XiaoMai/xiaomai_torso.png");
    armLPixmap_.load(":/Motion/XiaoMai/xiaomai_arm_l.png");
    armRPixmap_.load(":/Motion/XiaoMai/xiaomai_arm_r.png");
    legLPixmap_.load(":/Motion/XiaoMai/xiaomai_leg_l.png");
    legRPixmap_.load(":/Motion/XiaoMai/xiaomai_leg_r.png");

    bubble_ = new SpeechBubbleWidget(hostWindow_);
    bubble_->onClicked = [this]() { setChatOpen(true); };
    bubble_->hide();

    chatDrawer_ = new ChatDrawerWidget(avatarPixmap_, hostWindow_);
    chatDrawer_->onSendText = [this](const QString& txt) { handleUserMessage(txt, false); };
    chatDrawer_->onQuickAction = [this](const QString& key) { handleUserMessage(key, true); };
    chatDrawer_->onClearChat = [this]() { emit chatCleared(); };
    chatDrawer_->onCancel = [this]() { emit cancelInferenceRequested(); };
    chatDrawer_->onUndoEdit = [this]() { emit undoAiEditRequested(); };
    chatDrawer_->onNodeLink = [this](int node) { emit nodeLinkClicked(node); };
    chatDrawer_->onElemLink = [this](int elem) { emit elementLinkClicked(elem); };
    chatDrawer_->onResized = [this]() { positionPopups(); };
    chatDrawer_->onEmoteAction = [this](const QString& key) {
        idleSec_ = 0.0;
        if (key == "emo-wave") {
            playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Wink, 2600);
        } else if (key == "emo-celebrate") {
            playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 2800);
        } else if (key == "emo-scan") {
            playAction(XiaoMaiAction::ScanInspect, XiaoMaiExpression::Thinking, 3200);
        } else if (key == "emo-spin") {
            playAction(XiaoMaiAction::SpinFlip, XiaoMaiExpression::Happy, 1800);
        } else if (key == "emo-nap") {
            playAction(XiaoMaiAction::NapDoze, XiaoMaiExpression::Sleepy, 5000);
        }
    };
    chatDrawer_->hide();

    animTimer_ = new QTimer(this);
    animTimer_->setInterval(33);
    connect(animTimer_, &QTimer::timeout, this, &XiaoMaiAssistant::tickAnimation);

    bubbleTimer_ = new QTimer(this);
    bubbleTimer_->setSingleShot(true);
    connect(bubbleTimer_, &QTimer::timeout, this, &XiaoMaiAssistant::hideSpeechBubble);

    if (hostWindow_) {
        hostWindow_->installEventFilter(this);
    }
}

XiaoMaiAssistant::~XiaoMaiAssistant()
{
    if (hostWindow_) hostWindow_->removeEventFilter(this);
}

void XiaoMaiAssistant::setMood(XiaoMaiMood mood)
{
    mood_ = mood;
    idleSec_ = 0.0;
    if (mood_ == XiaoMaiMood::Thinking) {
        playAction(XiaoMaiAction::ScanInspect, XiaoMaiExpression::Thinking, 0);
    } else if (mood_ == XiaoMaiMood::Happy) {
        playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 2600);
    } else if (mood_ == XiaoMaiMood::Alert) {
        playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Alert, 3200);
    } else {
        activeAction_ = XiaoMaiAction::Float;
        activeExpr_ = XiaoMaiExpression::Normal;
        actionDuration_ = 0.0;
    }
    update();
}

void XiaoMaiAssistant::playAction(XiaoMaiAction action, XiaoMaiExpression expr, int durationMs)
{
    idleSec_ = 0.0;
    activeAction_ = action;
    activeExpr_ = expr;
    actionElapsed_ = 0.0;
    actionDuration_ = (durationMs > 0) ? (durationMs / 1000.0) : 0.0;

    if (action == XiaoMaiAction::CelebrateJump) {
        bounceVel_ = -8.2;
        spawnBurstParticles(16, true);
    } else if (action == XiaoMaiAction::WaveHello) {
        bounceVel_ = -5.5;
        spawnBurstParticles(7, false);
    } else if (action == XiaoMaiAction::SpinFlip) {
        bounceVel_ = -7.0;
        spawnBurstParticles(10, true);
    } else if (action == XiaoMaiAction::HeadNod) {
        bounceVel_ = -4.2;
    }
    update();
}

void XiaoMaiAssistant::triggerExpression(XiaoMaiExpression expr, int durationMs)
{
    playAction(XiaoMaiAction::Float, expr, durationMs);
}

void XiaoMaiAssistant::spawnBurstParticles(int count, bool celebratory)
{
    const double cx = width() * 0.5;
    const double cy = 72.0;
    static const QColor pal[] = {
        QColor(255, 200, 48), QColor(56, 189, 248), QColor(22, 119, 255),
        QColor(251, 146, 60), QColor(74, 222, 128)
    };
    for (int i = 0; i < count; ++i) {
        FxParticle pt;
        const double ang = (2.0 * kPi * i) / std::max(1, count) + std::fmod(elapsedSec_ * 3.1 + i * 0.7, 0.5);
        const double spd = celebratory ? (38.0 + (i % 4) * 16.0) : (22.0 + (i % 3) * 10.0);
        pt.x = cx + std::cos(ang) * 26.0;
        pt.y = cy + std::sin(ang) * 22.0;
        pt.vx = std::cos(ang) * spd;
        pt.vy = std::sin(ang) * spd - (celebratory ? 28.0 : 18.0);
        pt.maxLife = celebratory ? (0.95 + (i % 3) * 0.22) : 0.85;
        pt.life = pt.maxLife;
        pt.size = (i % 2 == 0) ? 5.5 : 3.4;
        pt.color = pal[i % 5];
        pt.kind = (i % 2 == 0) ? 0 : 1;
        particles_.push_back(pt);
    }
}

void XiaoMaiAssistant::spawnRunDustPuff(int runDir)
{
    // Spawn soft billowing dust/energy puffs behind XiaoMai's running heels
    const double cx = width() * 0.5;
    const double footY = height() - 34.0;
    const double trailDir = (runDir < 0) ? 1.0 : -1.0; // opposite of run direction
    for (int i = 0; i < 2; ++i) {
        FxParticle puff;
        puff.x = cx + trailDir * (14.0 + i * 8.0);
        puff.y = footY - 2.0 - i * 4.0;
        puff.vx = trailDir * (26.0 + i * 14.0);
        puff.vy = -12.0 - i * 8.0;
        puff.maxLife = 0.42 + i * 0.14;
        puff.life = puff.maxLife;
        puff.size = 5.5 + i * 2.2;
        puff.color = (i == 0) ? QColor(240, 248, 255) : QColor(125, 211, 252);
        puff.kind = 4; // dust puff
        particles_.push_back(puff);
    }
}

void XiaoMaiAssistant::setDarkTheme(bool dark)
{
    darkTheme_ = dark;
    if (chatDrawer_) chatDrawer_->applyTheme(dark);
    update();
}

void XiaoMaiAssistant::showSpeechBubble(const QString& text, int durationMs)
{
    if (!bubble_ || text.isEmpty() || !isVisible()) return;
    bubble_->setContent(text, darkTheme_, mood_);
    positionPopups();
    bubble_->show();
    bubble_->raise();
    if (durationMs > 0) bubbleTimer_->start(durationMs);
    else bubbleTimer_->stop();
}

void XiaoMaiAssistant::hideSpeechBubble()
{
    if (bubble_) bubble_->hide();
}

void XiaoMaiAssistant::setChatOpen(bool open)
{
    if (!chatDrawer_) return;
    idleSec_ = 0.0;
    if (open) {
        hideSpeechBubble();
        positionPopups();
        chatDrawer_->show();
        chatDrawer_->raise();
        chatDrawer_->activateWindow();
        chatDrawer_->focusInput();
        playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Happy, 1600);
    } else {
        chatDrawer_->hide();
    }
}

bool XiaoMaiAssistant::isChatOpen() const
{
    return chatDrawer_ && chatDrawer_->isVisible();
}

QWidget* XiaoMaiAssistant::chatWindow() const
{
    return chatDrawer_;
}

void XiaoMaiAssistant::setUserEnabled(bool enabled)
{
    userEnabled_ = enabled;
    if (!userEnabled_) {
        wasChatOpenBeforeMinimize_ = false;
    }
}

void XiaoMaiAssistant::appendAssistantMessage(const QString& text, bool offerUndo, const QString& undoNote)
{
    if (chatDrawer_) chatDrawer_->addMessage(text, false, offerUndo, undoNote);
}

void XiaoMaiAssistant::sendProgrammaticPrompt(const QString& prompt)
{
    if (prompt.trimmed().isEmpty()) return;
    setChatOpen(true);
    handleUserMessage(prompt.trimmed(), false);
}

void XiaoMaiAssistant::beginPendingAssistantMessage(const QString& liveStatus)
{
    if (chatDrawer_) chatDrawer_->beginPendingMessage(liveStatus);
}

void XiaoMaiAssistant::updatePendingAssistantMessage(const QString& liveStatus, const QString& liveReply)
{
    if (chatDrawer_) chatDrawer_->updatePendingMessage(liveStatus, liveReply);
}

void XiaoMaiAssistant::finishPendingAssistantMessage(const QString& finalReply,
                                                     const QString& thinkingTrace,
                                                     bool offerUndo,
                                                     const QString& undoNote)
{
    if (chatDrawer_) chatDrawer_->finishPendingMessage(finalReply, thinkingTrace, offerUndo, undoNote);
}

void XiaoMaiAssistant::setWideChatMode(bool wide)
{
    if (chatDrawer_) {
        chatDrawer_->setWideMode(wide);
        positionPopups();
    }
}

bool XiaoMaiAssistant::isWideChatMode() const
{
    return chatDrawer_ && chatDrawer_->isWideMode();
}

void XiaoMaiAssistant::setModelStatusText(const QString& modelBadge)
{
    if (chatDrawer_) chatDrawer_->setModelStatusText(modelBadge);
}

void XiaoMaiAssistant::setHostFollowEnabled(bool enabled)
{
    followHost_ = enabled;
    if (followHost_) syncToHostGeometry();
}

void XiaoMaiAssistant::resetDefaultAnchor()
{
    anchorFromRight_ = 20;
    anchorFromBottom_ = 42;
    if (chatDrawer_) chatDrawer_->resetUserPosition();
    syncToHostGeometry();
}

void XiaoMaiAssistant::setQueryHandler(std::function<QString(const QString&, bool)> handler)
{
    queryHandler_ = std::move(handler);
}

void XiaoMaiAssistant::syncToHostGeometry()
{
    if (!hostWindow_ || !followHost_) return;
    if (!hostWindow_->isVisible() || hostWindow_->isMinimized()) {
        hideSpeechBubble();
        if (chatDrawer_) chatDrawer_->hide();
        return;
    }
    // 使用全局客户区坐标而非 frameGeometry，彻底规避无边框窗口最大化/高 DPI 偏移导致的左下角错位
    const QRect hg(hostWindow_->mapToGlobal(QPoint(0, 0)), hostWindow_->size());
    if (hg.width() < 260 || hg.height() < 220) return;

    const int minX = hg.left() + 12;
    const int maxX = std::max(minX, hg.right() - width() - 12);
    const int minY = hg.top() + 88;
    const int maxY = std::max(minY, hg.bottom() - height() - 32);

    // 防止历史锚点超界导致卡在最左/最顶边
    anchorFromRight_ = std::clamp(anchorFromRight_, 8, std::max(8, hg.width() - width() - 24));
    anchorFromBottom_ = std::clamp(anchorFromBottom_, 28, std::max(28, hg.height() - height() - 96));

    const int x = std::clamp(hg.right() - anchorFromRight_ - width(), minX, maxX);
    const int y = std::clamp(hg.bottom() - anchorFromBottom_ - height(), minY, maxY);
    move(x, y);
    positionPopups();
}

void XiaoMaiAssistant::positionPopups()
{
    const QRect myG = geometry();
    QRect avail(0, 0, 1920, 1080);
    if (QScreen* scr = QGuiApplication::screenAt(myG.center())) {
        avail = scr->availableGeometry();
    } else if (QScreen* pri = QGuiApplication::primaryScreen()) {
        avail = pri->availableGeometry();
    }

    if (bubble_) {
        const int bMinX = avail.left() + 8;
        const int bMaxX = std::max(bMinX, avail.right() - bubble_->width() - 8);
        const int bMinY = avail.top() + 8;
        const int bMaxY = std::max(bMinY, avail.bottom() - bubble_->height() - 8);
        const int bx = std::clamp(myG.center().x() - bubble_->width() / 2, bMinX, bMaxX);
        const int by = std::clamp(myG.top() - bubble_->height() + 6, bMinY, bMaxY);
        bubble_->move(bx, by);
    }

    if (chatDrawer_) {
        const int maxH = std::max(440, avail.height() - 32);
        const int maxW = std::max(420, avail.width() - 32);
        if (chatDrawer_->height() > maxH || chatDrawer_->width() > maxW) {
            chatDrawer_->resize(std::min(chatDrawer_->width(), maxW), std::min(chatDrawer_->height(), maxH));
        }

        // 若用户已经手动拖动过对话窗，仅做防飞出屏幕保护，绝不强行弹回小迈旁边！
        if (chatDrawer_->isUserPositioned()) {
            const QRect cg = chatDrawer_->geometry();
            if (QScreen* cscr = QGuiApplication::screenAt(cg.center())) {
                const QRect ca = cscr->availableGeometry();
                const int cx = std::clamp(cg.x(), ca.left() - cg.width() + 120, ca.right() - 120);
                const int cy = std::clamp(cg.y(), ca.top() - 8, ca.bottom() - 60);
                if (cx != cg.x() || cy != cg.y()) chatDrawer_->move(cx, cy);
            }
            return;
        }

        int cx = myG.left() - chatDrawer_->width() - 10;
        if (cx < avail.left() + 12) {
            cx = myG.right() + 10;
        }
        int cy = myG.bottom() - chatDrawer_->height() + 8;
        const int cMinX = avail.left() + 8;
        const int cMaxX = std::max(cMinX, avail.right() - chatDrawer_->width() - 8);
        const int cMinY = avail.top() + 8;
        const int cMaxY = std::max(cMinY, avail.bottom() - chatDrawer_->height() - 8);
        chatDrawer_->move(std::clamp(cx, cMinX, cMaxX), std::clamp(cy, cMinY, cMaxY));
    }
}

void XiaoMaiAssistant::handleUserMessage(const QString& text, bool isQuickAction)
{
    if (!chatDrawer_) return;
    idleSec_ = 0.0;
    const QString key = text.trimmed();
    if (key == "llm-config") {
        emit quickActionRequested("llm-config");
        return;
    }
    if (key == "export-report" || key == "report") {
        emit quickActionRequested("report");
        return;
    }

    static const QMap<QString, QString> chipLabels{
        {"diagnose",   QString::fromUtf8("帮我做一次当前多体模型的结构与约束体检")},
        {"solve",      QString::fromUtf8("立即求解当前多体模型")},
        {"interpret",  QString::fromUtf8("帮我解读当前多体求解方案的关键通道峰值与趋势")},
        {"focus-peak", QString::fromUtf8("提取当前方案的峰值响应通道并定位关键运动体")},
        {"profile",    QString::fromUtf8("打开自动化脚本控制台并演示 Python 参数扫描")},
        {"animate",    QString::fromUtf8("打开当前方案的运动动画与柔性云图回放")},
    };
    const QString displayText = chipLabels.value(key.toLower(), key);
    chatDrawer_->addMessage(displayText, true);

    const bool effectiveQuick = isQuickAction || chipLabels.contains(key.toLower());
    const QString low = key.toLower();
    if (queryHandler_) {
        const QString reply = queryHandler_(effectiveQuick ? low : key, effectiveQuick);
        if (!reply.isEmpty()) {
            chatDrawer_->addMessage(reply, false);
        }
    }

    // Contextual action feedback matching the command
    if (effectiveQuick && low == "diagnose") {
        playAction(XiaoMaiAction::ScanInspect, XiaoMaiExpression::Thinking, 2600);
    } else if (effectiveQuick && low == "focus-peak") {
        playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Surprised, 2000);
    } else if (effectiveQuick && low == "solve") {
        setMood(XiaoMaiMood::Thinking);
    } else if (mood_ != XiaoMaiMood::Thinking) {
        playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Happy, 1800);
    }
}

bool XiaoMaiAssistant::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == hostWindow_) {
        const auto t = event->type();
        if (t == QEvent::Move || t == QEvent::Resize) {
            if (isVisible()) {
                syncToHostGeometry();
            }
        } else if (t == QEvent::WindowStateChange) {
            if (hostWindow_->isMinimized()) {
                wasChatOpenBeforeMinimize_ = isChatOpen();
                hideSpeechBubble();
                if (chatDrawer_) chatDrawer_->hide();
                hide();
            } else if (followHost_ && userEnabled_) {
                // 仅在用户主动开启过小迈时，才随主窗还原显示，并等无边框最大化布局稳定后再对齐右下角
                show();
                QTimer::singleShot(40, this, [this]() {
                    if (!userEnabled_ || !hostWindow_ || hostWindow_->isMinimized()) return;
                    syncToHostGeometry();
                    if (wasChatOpenBeforeMinimize_) {
                        wasChatOpenBeforeMinimize_ = false;
                        setChatOpen(true);
                    }
                });
            }
        } else if (t == QEvent::Close) {
            hideSpeechBubble();
            if (chatDrawer_) chatDrawer_->hide();
            hide();
        }
    }
    return QWidget::eventFilter(watched, event);
}

XiaoMaiExpression XiaoMaiAssistant::effectiveExpression() const
{
    if (dragRunActive_) {
        return (std::abs(dragVelX_) > 480.0) ? XiaoMaiExpression::StarEyes : XiaoMaiExpression::Happy;
    }
    if (actionDuration_ > 0.0 || activeAction_ != XiaoMaiAction::Float || activeExpr_ != XiaoMaiExpression::Normal) {
        return activeExpr_;
    }
    if (mood_ == XiaoMaiMood::Thinking) return XiaoMaiExpression::Thinking;
    if (mood_ == XiaoMaiMood::Alert) return XiaoMaiExpression::Alert;
    if (mood_ == XiaoMaiMood::Happy) return XiaoMaiExpression::Happy;
    return XiaoMaiExpression::Normal;
}

XiaoMaiAction XiaoMaiAssistant::effectiveAction() const
{
    if (dragRunActive_) {
        return (dragRunDir_ < 0) ? XiaoMaiAction::RunLeft : XiaoMaiAction::RunRight;
    }
    if (activeAction_ != XiaoMaiAction::Float) return activeAction_;
    if (mood_ == XiaoMaiMood::Thinking) return XiaoMaiAction::ScanInspect;
    return XiaoMaiAction::Float;
}

void XiaoMaiAssistant::tickAnimation()
{
    if (!isVisible()) return;
    constexpr double dt = 0.033;
    elapsedSec_ += dt;
    idleSec_ += dt;

    // Decay horizontal drag velocity smoothly when user pauses mid-drag
    if (dragging_) {
        const qint64 sinceMoveMs = dragMoveClock_.isValid() ? dragMoveClock_.elapsed() : 999;
        if (sinceMoveMs > 70) {
            dragVelX_ *= 0.72;
            if (std::abs(dragVelX_) < 22.0) {
                dragVelX_ = 0.0;
                dragRunActive_ = false;
            }
        }
        if (dragRunActive_) {
            const double speedNorm = std::clamp(std::abs(dragVelX_) / 320.0, 0.45, 2.6);
            runStridePhase_ += dt * (8.5 + speedNorm * 7.5);
            if (elapsedSec_ - lastDustSpawnSec_ >= 0.095) {
                lastDustSpawnSec_ = elapsedSec_;
                spawnRunDustPuff(dragRunDir_);
            }
        }
    } else {
        dragVelX_ = 0.0;
        dragRunActive_ = false;
        if (activeAction_ == XiaoMaiAction::RunLeft || activeAction_ == XiaoMaiAction::RunRight) {
            runStridePhase_ += dt * 14.0;
            if (elapsedSec_ - lastDustSpawnSec_ >= 0.11) {
                lastDustSpawnSec_ = elapsedSec_;
                spawnRunDustPuff(activeAction_ == XiaoMaiAction::RunLeft ? -1 : 1);
            }
        }
    }

    phaseRad_ += dt * (effectiveAction() == XiaoMaiAction::NapDoze ? 1.15
                       : (mood_ == XiaoMaiMood::Thinking ? 4.4 : 2.4));
    ringAngleDeg_ = std::fmod(ringAngleDeg_ + (mood_ == XiaoMaiMood::Thinking ? 7.5 : 2.1), 360.0);

    // Timed action expiration
    if (actionDuration_ > 0.0) {
        actionElapsed_ += dt;
        if (actionElapsed_ >= actionDuration_) {
            activeAction_ = XiaoMaiAction::Float;
            activeExpr_ = (mood_ == XiaoMaiMood::Thinking) ? XiaoMaiExpression::Thinking
                : (mood_ == XiaoMaiMood::Alert) ? XiaoMaiExpression::Alert : XiaoMaiExpression::Normal;
            actionElapsed_ = 0.0;
            actionDuration_ = 0.0;
        }
    }

    // Autonomous charming idle life (periodic wink + gentle nap after 28s inactivity)
    if (mood_ == XiaoMaiMood::Idle && activeAction_ == XiaoMaiAction::Float && !isChatOpen() && !hovered_) {
        if (idleSec_ > 28.0) {
            playAction(XiaoMaiAction::NapDoze, XiaoMaiExpression::Sleepy, 0);
        } else if (elapsedSec_ >= nextAutonomousAt_) {
            nextAutonomousAt_ = elapsedSec_ + 11.0 + std::fmod(elapsedSec_ * 2.3, 6.0);
            triggerExpression(XiaoMaiExpression::Wink, 1400);
        }
    }

    // Spawn ambient particles for Sleepy (Zzz) or Thinking (?)
    if (effectiveAction() == XiaoMaiAction::NapDoze && std::fmod(elapsedSec_, 0.95) < dt) {
        FxParticle z;
        z.x = width() * 0.68;
        z.y = 32.0;
        z.vx = 10.0;
        z.vy = -18.0;
        z.maxLife = 1.65;
        z.life = z.maxLife;
        z.size = 11.0;
        z.color = QColor(56, 152, 245);
        z.kind = 2; // 'Z'
        particles_.push_back(z);
    }

    // Update particles
    for (int i = particles_.size() - 1; i >= 0; --i) {
        auto& pt = particles_[i];
        pt.life -= dt;
        if (pt.life <= 0.0) {
            particles_.removeAt(i);
            continue;
        }
        pt.x += pt.vx * dt;
        pt.y += pt.vy * dt;
        if (pt.kind == 0 || pt.kind == 1) {
            pt.vy += 62.0 * dt; // light confetti gravity
            pt.vx *= 0.97;
        } else if (pt.kind == 4) {
            pt.vx *= 0.92;
            pt.vy *= 0.94;
            pt.size += 11.0 * dt; // dust puff expands gently while fading
        }
    }

    // Subtle cursor eye-tracking (looks straight ahead in run direction while running!)
    const auto curAct = effectiveAction();
    if (curAct == XiaoMaiAction::RunLeft || curAct == XiaoMaiAction::RunRight) {
        const double runLook = (curAct == XiaoMaiAction::RunLeft) ? -1.15 : 1.15;
        eyeLookX_ += (runLook - eyeLookX_) * 0.35;
        eyeLookY_ += (0.0 - eyeLookY_) * 0.25;
    } else {
        const QPoint curGlobal = QCursor::pos();
        const QPoint myCenter = mapToGlobal(QPoint(width() / 2, height() / 2));
        const double dx = curGlobal.x() - myCenter.x();
        const double dy = curGlobal.y() - myCenter.y();
        const double dist = std::hypot(dx, dy);
        const double targetX = (dist > 15.0) ? std::clamp(dx / 260.0, -1.0, 1.0) : 0.0;
        const double targetY = (dist > 15.0) ? std::clamp(dy / 260.0, -1.0, 1.0) : 0.0;
        eyeLookX_ += (targetX - eyeLookX_) * 0.14;
        eyeLookY_ += (targetY - eyeLookY_) * 0.14;
    }

    // Damped spring bounce physics
    if (std::abs(bounceOff_) > 0.05 || std::abs(bounceVel_) > 0.05) {
        bounceOff_ += bounceVel_;
        bounceVel_ = (bounceVel_ - bounceOff_ * 0.24) * 0.78;
    } else {
        bounceOff_ = 0.0;
        bounceVel_ = 0.0;
    }

    // Periodic natural eye blink every 3.4..5.5 seconds
    if (elapsedSec_ >= nextBlinkAt_) {
        const double bt = elapsedSec_ - nextBlinkAt_;
        constexpr double halfDur = 0.085;
        if (bt < halfDur) {
            blinkProgress_ = bt / halfDur;
        } else if (bt < halfDur * 2.0) {
            blinkProgress_ = 1.0 - (bt - halfDur) / halfDur;
        } else {
            blinkProgress_ = 0.0;
            nextBlinkAt_ = elapsedSec_ + 3.4 + std::fmod(elapsedSec_ * 1.73, 2.2);
        }
    }

    // Smoothly interpolate all 6 skeletal joints toward target pose (zero snapping!)
    const double actProg = (actionDuration_ > 0.0) ? (actionElapsed_ / actionDuration_) : 0.0;
    const double effPhase = (curAct == XiaoMaiAction::RunLeft || curAct == XiaoMaiAction::RunRight)
        ? runStridePhase_ : phaseRad_;
    const RigPose tgt = computeTargetPose(curAct, effectiveExpression(),
                                          actProg, effPhase, eyeLookX_, eyeLookY_);
    const double k = (curAct == XiaoMaiAction::SpinFlip || curAct == XiaoMaiAction::RunLeft || curAct == XiaoMaiAction::RunRight)
        ? 0.52 : 0.28;
    auto lerp = [k](double& cur, double to) { cur += (to - cur) * k; };
    lerp(curPose_.bodyOffX,    tgt.bodyOffX);
    lerp(curPose_.bodyOffY,    tgt.bodyOffY + bounceOff_);
    if (effectiveAction() == XiaoMaiAction::SpinFlip) curPose_.bodyRotDeg = tgt.bodyRotDeg;
    else lerp(curPose_.bodyRotDeg, tgt.bodyRotDeg);
    lerp(curPose_.bodyScaleX,  tgt.bodyScaleX);
    lerp(curPose_.bodyScaleY,  tgt.bodyScaleY);
    lerp(curPose_.headTiltDeg, tgt.headTiltDeg);
    lerp(curPose_.headOffY,    tgt.headOffY);
    lerp(curPose_.leftArmDeg,  tgt.leftArmDeg);
    lerp(curPose_.rightArmDeg, tgt.rightArmDeg);
    lerp(curPose_.leftLegDeg,  tgt.leftLegDeg);
    lerp(curPose_.rightLegDeg, tgt.rightLegDeg);
    update();
}

void XiaoMaiAssistant::paintVisorExpression(QPainter& p, const QRectF& dst,
                                            XiaoMaiExpression expr, double phaseRad,
                                            double blinkProg, double eyeLookX, double eyeLookY) const
{
    const double w = dst.width();
    const double h = dst.height();
    const QPointF le(dst.left() + w * 0.322 + eyeLookX * w * 0.022,
                     dst.top()  + h * 0.324 + eyeLookY * h * 0.014);
    const QPointF re(dst.left() + w * 0.674 + eyeLookX * w * 0.022,
                     dst.top()  + h * 0.324 + eyeLookY * h * 0.014);
    const QPointF mo(dst.left() + w * 0.498 + eyeLookX * w * 0.010,
                     dst.top()  + h * 0.398 + eyeLookY * h * 0.008);
    const double er = w * 0.060;

    auto drawGlowCircle = [&](const QPointF& c, double rx, double ry, const QColor& core, const QColor& glow) {
        QRadialGradient g(c, std::max(rx, ry) * 1.9);
        g.setColorAt(0.0, glow);
        g.setColorAt(1.0, QColor(glow.red(), glow.green(), glow.blue(), 0));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(c, rx * 1.85, ry * 1.85);
        p.setBrush(core);
        p.drawEllipse(c, rx, ry);
    };

    auto drawHappyArc = [&](const QPointF& c, double r, const QColor& col) {
        p.setPen(QPen(QColor(col.red(), col.green(), col.blue(), 95), 4.6, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        QPainterPath arc;
        arc.moveTo(c.x() - r * 1.05, c.y() + r * 0.25);
        arc.quadTo(c.x(), c.y() - r * 1.15, c.x() + r * 1.05, c.y() + r * 0.25);
        p.drawPath(arc);
        p.setPen(QPen(col, 2.3, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(arc);
    };

    auto drawCuteSmile = [&](double scaleW, double depth) {
        QPainterPath m;
        const double mw = w * 0.056 * scaleW;
        const double mh = h * 0.020 * depth;
        m.moveTo(mo.x() - mw, mo.y() - mh * 0.3);
        m.quadTo(mo.x(), mo.y() + mh * 1.35, mo.x() + mw, mo.y() - mh * 0.3);
        m.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 245, 165, 95));
        p.drawEllipse(mo, mw * 1.45, mh * 1.45);
        p.setBrush(QColor(255, 250, 198));
        p.drawPath(m);
    };

    auto drawRosyCheeks = [&]() {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 110, 130, 88));
        p.drawEllipse(QPointF(le.x() - er * 0.65, le.y() + er * 1.15), er * 0.85, er * 0.42);
        p.drawEllipse(QPointF(re.x() + er * 0.65, re.y() + er * 1.15), er * 0.85, er * 0.42);
    };

    const QColor ledCore(255, 252, 200);
    const QColor ledGlow(255, 232, 120, 145);

    switch (expr) {
    case XiaoMaiExpression::Normal: {
        const double openScale = std::max(0.14, 1.0 - blinkProg * 0.88);
        drawGlowCircle(le, er, er * openScale, ledCore, ledGlow);
        drawGlowCircle(re, er, er * openScale, ledCore, ledGlow);
        drawCuteSmile(1.0, 1.0);
        break;
    }
    case XiaoMaiExpression::Happy: {
        drawRosyCheeks();
        drawHappyArc(le, er * 1.05, ledCore);
        drawHappyArc(re, er * 1.05, ledCore);
        drawCuteSmile(1.22, 1.35);
        break;
    }
    case XiaoMaiExpression::Wink: {
        drawRosyCheeks();
        drawHappyArc(le, er * 1.08, ledCore);
        drawGlowCircle(re, er * 1.04, er * 1.04, ledCore, ledGlow);
        // Tiny playful specular sparkle beside right eye
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 235));
        drawFourPointStar(p, QPointF(re.x() + er * 1.4, re.y() - er * 0.9), 3.6, 1.2, phaseRad * 25.0);
        drawCuteSmile(1.12, 1.15);
        break;
    }
    case XiaoMaiExpression::Thinking: {
        // Rotating glowing cyan-white analysis rings inside visor eyes
        for (const QPointF& ec : {le, re}) {
            drawGlowCircle(ec, er * 0.55, er * 0.55, QColor(224, 248, 255), QColor(56, 189, 248, 160));
            p.save();
            p.translate(ec);
            p.rotate(phaseRad * 65.0);
            p.setPen(QPen(QColor(235, 252, 255), 1.8, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            const QRectF rr(-er * 1.15, -er * 1.15, er * 2.3, er * 2.3);
            p.drawArc(rr, 0, 115 * 16);
            p.drawArc(rr, 180 * 16, 115 * 16);
            p.restore();
        }
        // Focused slight wavy mouth
        QPainterPath wm;
        const double mw = w * 0.048;
        wm.moveTo(mo.x() - mw, mo.y());
        wm.cubicTo(mo.x() - mw * 0.35, mo.y() - 2.4, mo.x() + mw * 0.35, mo.y() + 2.4, mo.x() + mw, mo.y());
        p.setPen(QPen(QColor(255, 248, 200), 2.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawPath(wm);
        break;
    }
    case XiaoMaiExpression::Surprised: {
        drawGlowCircle(le, er * 1.24, er * 1.24, ledCore, ledGlow);
        drawGlowCircle(re, er * 1.24, er * 1.24, ledCore, ledGlow);
        // Inner cute dark-orange pupils for expressive surprise
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(210, 92, 20, 165));
        p.drawEllipse(le, er * 0.42, er * 0.42);
        p.drawEllipse(re, er * 0.42, er * 0.42);
        p.setBrush(QColor(255, 255, 255));
        p.drawEllipse(QPointF(le.x() - er * 0.28, le.y() - er * 0.28), er * 0.22, er * 0.22);
        p.drawEllipse(QPointF(re.x() - er * 0.28, re.y() - er * 0.28), er * 0.22, er * 0.22);
        // Cute small 'o' mouth
        drawGlowCircle(mo, er * 0.56, er * 0.62, ledCore, ledGlow);
        break;
    }
    case XiaoMaiExpression::Alert: {
        const double pulse = 0.85 + 0.15 * std::sin(phaseRad * 4.0);
        const QColor alertCore(255, 238, 160);
        const QColor alertGlow(255, 72, 48, int(190 * pulse));
        drawGlowCircle(le, er * 1.05, er * 0.85, alertCore, alertGlow);
        drawGlowCircle(re, er * 1.05, er * 0.85, alertCore, alertGlow);
        // Determined slanted eyebrows
        p.setPen(QPen(QColor(180, 42, 12), 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(le.x() - er * 1.1, le.y() - er * 1.15), QPointF(le.x() + er * 1.15, le.y() - er * 0.45));
        p.drawLine(QPointF(re.x() + er * 1.1, re.y() - er * 1.15), QPointF(re.x() - er * 1.15, re.y() - er * 0.45));
        // Tense chevron mouth
        QPainterPath am;
        am.moveTo(mo.x() - er * 0.9, mo.y() + 1.8);
        am.quadTo(mo.x(), mo.y() - 2.8, mo.x() + er * 0.9, mo.y() + 1.8);
        p.setPen(QPen(alertCore, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawPath(am);
        break;
    }
    case XiaoMaiExpression::Sleepy: {
        // Relaxed downward-curved closed eyes
        for (const QPointF& ec : {le, re}) {
            QPainterPath sl;
            sl.moveTo(ec.x() - er * 1.05, ec.y() - er * 0.1);
            sl.quadTo(ec.x(), ec.y() + er * 0.72, ec.x() + er * 1.05, ec.y() - er * 0.1);
            p.setPen(QPen(QColor(255, 240, 170, 225), 2.2, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            p.drawPath(sl);
        }
        // Soft breathing tiny 'o' mouth
        const double breathO = 0.78 + 0.22 * std::sin(phaseRad * 1.6);
        drawGlowCircle(mo, er * 0.38 * breathO, er * 0.44 * breathO, QColor(255, 244, 185), QColor(255, 220, 120, 110));
        break;
    }
    case XiaoMaiExpression::StarEyes: {
        drawRosyCheeks();
        const double spin = phaseRad * 32.0;
        for (const QPointF& ec : {le, re}) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 232, 96, 110));
            drawFourPointStar(p, ec, er * 1.75, er * 0.62, spin);
            p.setBrush(QColor(255, 254, 215));
            drawFourPointStar(p, ec, er * 1.32, er * 0.46, spin);
        }
        drawCuteSmile(1.25, 1.45);
        break;
    }
    }
}

XiaoMaiAssistant::RigPose XiaoMaiAssistant::computeTargetPose(
    XiaoMaiAction act, XiaoMaiExpression expr,
    double actProg, double phaseRad,
    double eyeLookX, double eyeLookY) const
{
    RigPose p;
    p.bodyOffY = std::sin(phaseRad) * (hovered_ ? 5.0 : 3.6);
    p.bodyScaleX = 1.0 + 0.012 * std::sin(phaseRad * 1.15);
    p.bodyScaleY = 1.0 + 0.014 * std::sin(phaseRad * 1.15);
    p.headTiltDeg = eyeLookX * 7.5 + std::sin(phaseRad * 0.7) * 2.2;
    p.headOffY = eyeLookY * 2.0 + std::sin(phaseRad - 0.6) * 1.5;

    // Default lively zero-gravity floating limb sway (never frozen!)
    p.leftArmDeg  = 8.0 + std::sin(phaseRad * 1.0) * 10.0;
    p.rightArmDeg = -8.0 - std::sin(phaseRad * 1.0 + 0.6) * 10.0;
    p.leftLegDeg  = std::sin(phaseRad * 0.9) * 8.0;
    p.rightLegDeg = -std::sin(phaseRad * 0.9) * 8.0;

    if (expr == XiaoMaiExpression::Alert && act == XiaoMaiAction::Float) {
        // Urgent warning stance: both arms raised trembling + rapid head shake + wide braced legs
        const double shake = std::sin(phaseRad * 8.5);
        p.bodyOffY = -std::abs(std::sin(phaseRad * 4.5)) * 4.0;
        p.headTiltDeg = shake * 7.5;
        p.leftArmDeg  = 88.0 + shake * 12.0;
        p.rightArmDeg = -88.0 - shake * 12.0;
        p.leftLegDeg  = 18.0;
        p.rightLegDeg = -18.0;
        return p;
    }

    switch (act) {
    case XiaoMaiAction::WaveHello: {
        // Right arm lifts high & waves enthusiastically, left arm opens happily, legs alternate kick!
        const double hop = std::abs(std::sin(phaseRad * 2.2));
        p.bodyOffY = -hop * 7.5;
        p.bodyRotDeg = std::sin(phaseRad * 2.2) * 4.0;
        p.headTiltDeg = -11.0 + std::sin(phaseRad * 2.6) * 4.5;
        p.headOffY = -1.5;
        p.leftArmDeg  = 26.0 + std::sin(phaseRad * 2.4) * 10.0;
        p.rightArmDeg = -126.0 + std::sin(phaseRad * 5.4) * 26.0;
        p.leftLegDeg  = 15.0 + std::sin(phaseRad * 3.0) * 10.0;
        p.rightLegDeg = -15.0 - std::sin(phaseRad * 3.0) * 10.0;
        break;
    }
    case XiaoMaiAction::CelebrateJump: {
        // Joyful victory V arms high in air + wide mid-air jumping legs + squash & stretch!
        const double s = std::abs(std::sin(phaseRad * 2.8));
        p.bodyOffY = -s * 16.0;
        p.bodyScaleX = 1.0 - (s - 0.35) * 0.09;
        p.bodyScaleY = 1.0 + (s - 0.35) * 0.11;
        p.bodyRotDeg = std::sin(phaseRad * 2.8) * 6.0;
        p.headTiltDeg = std::sin(phaseRad * 3.5) * 8.0;
        p.headOffY = -s * 3.0;
        p.leftArmDeg  = 128.0 + std::sin(phaseRad * 5.6) * 14.0;
        p.rightArmDeg = -128.0 - std::sin(phaseRad * 5.6) * 14.0;
        p.leftLegDeg  = 14.0 + s * 18.0;
        p.rightLegDeg = -14.0 - s * 18.0;
        break;
    }
    case XiaoMaiAction::ScanInspect: {
        // Patrol glide: left arm raised projecting scanner, right arm poised, hovering stride legs!
        p.bodyOffX = std::sin(phaseRad * 1.1) * 9.0;
        p.bodyOffY = std::sin(phaseRad * 2.0) * 3.0;
        p.bodyRotDeg = std::cos(phaseRad * 1.1) * 3.5;
        p.headTiltDeg = 9.0 * std::sin(phaseRad * 1.4);
        p.leftArmDeg  = 72.0 + std::sin(phaseRad * 2.4) * 10.0;
        p.rightArmDeg = -32.0 + std::sin(phaseRad * 2.0) * 10.0;
        p.leftLegDeg  = 16.0 * std::sin(phaseRad * 1.9);
        p.rightLegDeg = -16.0 * std::sin(phaseRad * 1.9);
        break;
    }
    case XiaoMaiAction::HeadNod: {
        // Crisp affirmative double-nod + warm open arms + cheerful little leg bounce!
        const double nod = std::abs(std::sin(phaseRad * 4.4));
        p.bodyOffY = -nod * 3.5;
        p.headOffY = nod * 7.0;
        p.headTiltDeg = (expr == XiaoMaiExpression::Surprised) ? -7.0 : (5.5 * nod);
        p.leftArmDeg  = (expr == XiaoMaiExpression::Surprised) ? 84.0 : (44.0 + nod * 16.0);
        p.rightArmDeg = (expr == XiaoMaiExpression::Surprised) ? -84.0 : (-44.0 - nod * 16.0);
        p.leftLegDeg  = 14.0 * nod;
        p.rightLegDeg = -14.0 * nod;
        break;
    }
    case XiaoMaiAction::SpinFlip: {
        // Full 360° joyful airborne spin with arms spread wide like wings + dynamic legs!
        const double t = std::clamp(actProg, 0.0, 1.0);
        const double jump = std::sin(t * kPi);
        p.bodyOffY = -jump * 19.0;
        p.bodyRotDeg = t * 360.0;
        p.bodyScaleX = 1.0 - jump * 0.05;
        p.bodyScaleY = 1.0 + jump * 0.07;
        p.leftArmDeg  = 96.0;
        p.rightArmDeg = -96.0;
        p.leftLegDeg  = 24.0 * jump;
        p.rightLegDeg = -24.0 * jump;
        break;
    }
    case XiaoMaiAction::NapDoze: {
        // Cozy sideways drooping head + relaxed dangling arms + slow lazy leg sway!
        p.bodyOffY = 5.0 + std::sin(phaseRad * 0.8) * 2.2;
        p.bodyRotDeg = -4.0;
        p.headTiltDeg = -15.5 + std::sin(phaseRad * 0.8) * 2.5;
        p.headOffY = 3.5;
        p.leftArmDeg  = -4.0 + std::sin(phaseRad * 0.7) * 3.0;
        p.rightArmDeg = 4.0 - std::sin(phaseRad * 0.7) * 3.0;
        p.leftLegDeg  = 9.0 + std::sin(phaseRad * 0.7) * 6.0;
        p.rightLegDeg = 4.0 + std::sin(phaseRad * 0.7 + 0.5) * 6.0;
        break;
    }
    case XiaoMaiAction::RunLeft:
    case XiaoMaiAction::RunRight: {
        // Energetic directional sprint: forward lean + two-step bounce + vigorous opposite-phase pumping arms & legs!
        const double dir = (act == XiaoMaiAction::RunLeft) ? -1.0 : 1.0;
        const double s = std::sin(phaseRad);
        const double bounce = std::abs(s);
        const double speedBoost = dragRunActive_ ? std::clamp(std::abs(dragVelX_) / 420.0, 0.0, 1.0) : 0.65;
        p.bodyOffX = dir * 3.5;
        p.bodyOffY = -bounce * (8.5 + speedBoost * 3.5);
        p.bodyRotDeg = dir * (13.5 + speedBoost * 6.5);
        p.bodyScaleX = 1.0 + (0.45 - bounce) * 0.06;
        p.bodyScaleY = 1.0 - (0.45 - bounce) * 0.07;
        p.headTiltDeg = -dir * 4.5 + s * 3.5; // keeps face looking forward into sprint
        p.headOffY = -bounce * 2.0;
        // Vigorous opposite-phase running stride
        p.leftLegDeg  =  dir * 10.0 + s * (42.0 + speedBoost * 10.0);
        p.rightLegDeg =  dir * 10.0 - s * (42.0 + speedBoost * 10.0);
        p.leftArmDeg  =  26.0 + dir * 16.0 - s * (54.0 + speedBoost * 12.0);
        p.rightArmDeg = -26.0 + dir * 16.0 - s * (54.0 + speedBoost * 12.0);
        break;
    }
    default:
        break;
    }
    return p;
}

void XiaoMaiAssistant::paintCharacterScene(QPainter& p, const QRectF& canvas,
                                           XiaoMaiAction act, XiaoMaiExpression expr,
                                           const RigPose& pose, double phaseRad, double ringDeg,
                                           double blinkProg, double eyeLookX, double eyeLookY,
                                           const QVector<FxParticle>& particles, bool showPill) const
{
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const double cx = canvas.center().x();
    const double offX = pose.bodyOffX;
    const double offY = pose.bodyOffY;

    // 1. Floating holographic levitation shadow & energy ring under feet
    const double baseRingY = canvas.bottom() - (showPill ? 30.0 : 14.0);
    const double ringScale = std::clamp(1.0 - (-offY) * 0.015, 0.62, 1.12);
    const double rx = 33.0 * ringScale;
    const double ry = 8.0 * ringScale;

    QRadialGradient floorGlow(cx + offX, baseRingY, rx * 1.3);
    if (expr == XiaoMaiExpression::Alert) {
        floorGlow.setColorAt(0.0, QColor(239, 68, 68, 105));
        floorGlow.setColorAt(0.6, QColor(249, 115, 22, 44));
        floorGlow.setColorAt(1.0, QColor(249, 115, 22, 0));
    } else if (expr == XiaoMaiExpression::StarEyes) {
        floorGlow.setColorAt(0.0, QColor(250, 204, 21, 110));
        floorGlow.setColorAt(0.6, QColor(56, 189, 248, 45));
        floorGlow.setColorAt(1.0, QColor(56, 189, 248, 0));
    } else {
        floorGlow.setColorAt(0.0, QColor(22, 119, 255, hovered_ ? 105 : 75));
        floorGlow.setColorAt(0.6, QColor(14, 165, 233, 38));
        floorGlow.setColorAt(1.0, QColor(14, 165, 233, 0));
    }
    p.setPen(Qt::NoPen);
    p.setBrush(floorGlow);
    p.drawEllipse(QPointF(cx + offX, baseRingY), rx * 1.3, ry * 1.4);

    p.setPen(QPen(expr == XiaoMaiExpression::Alert ? QColor(249, 115, 22, 180)
                  : (expr == XiaoMaiExpression::StarEyes ? QColor(234, 179, 8, 185) : QColor(14, 165, 233, 160)), 1.3));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(cx + offX, baseRingY), rx, ry);

    // 2. Action-specific behind/around holograms (Scan beam, Thinking arcs, Alert halo)
    const double bodyCenterY = canvas.top() + (showPill ? 84.0 : 76.0) + offY;
    if (act == XiaoMaiAction::ScanInspect || expr == XiaoMaiExpression::Thinking) {
        QPainterPath cone;
        cone.moveTo(cx + offX - 20.0, bodyCenterY - 10.0);
        cone.lineTo(cx + offX + 20.0, bodyCenterY - 10.0);
        cone.lineTo(cx + offX + 48.0, baseRingY + 4.0);
        cone.lineTo(cx + offX - 48.0, baseRingY + 4.0);
        cone.closeSubpath();
        QLinearGradient cg(0, bodyCenterY - 10.0, 0, baseRingY + 4.0);
        cg.setColorAt(0.0, QColor(14, 165, 233, 62));
        cg.setColorAt(1.0, QColor(56, 189, 248, 8));
        p.setPen(Qt::NoPen);
        p.setBrush(cg);
        p.drawPath(cone);

        p.save();
        p.translate(cx + offX, bodyCenterY - 4.0);
        p.rotate(ringDeg);
        p.setPen(QPen(QColor(14, 165, 233, 210), 2.1, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        const QRectF rr(-52, -52, 104, 104);
        p.drawArc(rr, 0, 72 * 16);
        p.drawArc(rr, 120 * 16, 72 * 16);
        p.drawArc(rr, 240 * 16, 72 * 16);
        p.restore();
    } else if (expr == XiaoMaiExpression::Alert) {
        p.save();
        p.translate(cx + offX, bodyCenterY - 4.0);
        p.rotate(-ringDeg * 1.2);
        p.setPen(QPen(QColor(239, 68, 68, 200), 2.2, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        const QRectF rr(-52, -52, 104, 104);
        p.drawArc(rr, 20 * 16, 65 * 16);
        p.drawArc(rr, 140 * 16, 65 * 16);
        p.drawArc(rr, 260 * 16, 65 * 16);
        p.restore();
    } else if (act == XiaoMaiAction::RunLeft || act == XiaoMaiAction::RunRight) {
        // Crisp directional cyan speed-lines streaming opposite to the running direction!
        const double trailDir = (act == XiaoMaiAction::RunLeft) ? 1.0 : -1.0;
        const double pulse = 0.65 + 0.35 * std::sin(phaseRad * 2.0);
        const double lineYs[3] = {bodyCenterY - 28.0, bodyCenterY + 2.0, bodyCenterY + 30.0};
        const double lineLens[3] = {24.0, 32.0, 20.0};
        for (int i = 0; i < 3; ++i) {
            const double x0 = cx + offX + trailDir * (34.0 + (i == 1 ? 4.0 : 0.0));
            const double x1 = x0 + trailDir * (lineLens[i] * pulse);
            QLinearGradient lg(x0, lineYs[i], x1, lineYs[i]);
            lg.setColorAt(0.0, QColor(14, 165, 233, 210));
            lg.setColorAt(1.0, QColor(56, 189, 248, 0));
            p.setPen(QPen(QBrush(lg), 2.2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(x0, lineYs[i]), QPointF(x1, lineYs[i]));
        }
    }

    // 3. Draw 6-Part Articulated Skeletal Rig (legs -> arms -> torso -> head + live visor!)
    p.save();
    p.translate(cx + offX, bodyCenterY);
    p.rotate(pose.bodyRotDeg);
    p.scale(pose.bodyScaleX, pose.bodyScaleY);

    const double drawH = std::min(114.0, std::max(84.0, canvas.height() * 0.60));
    const double s = drawH / 440.0; // Native 296x440 sprite space -> screen pixels
    const bool hasRig = (!headPixmap_.isNull() && !torsoPixmap_.isNull() &&
                         !armLPixmap_.isNull() && !armRPixmap_.isNull() &&
                         !legLPixmap_.isNull() && !legRPixmap_.isNull());
    if (hasRig) {
        p.scale(s, s);
        p.translate(-148.0, -220.0); // Native body center (148, 220) at origin

        auto drawPart = [&](const QPixmap& pm, const QPointF& localPivot, const QPointF& jointPos, double deg) {
            p.save();
            p.translate(jointPos);
            p.rotate(deg);
            p.drawPixmap(QPointF(-localPivot.x(), -localPivot.y()), pm);
            p.restore();
        };

        // Back layer: articulated legs & arms emerging cleanly behind torso sockets
        drawPart(legLPixmap_, QPointF(34, 26), QPointF(114, 366), pose.leftLegDeg);
        drawPart(legRPixmap_, QPointF(34, 26), QPointF(182, 366), pose.rightLegDeg);
        drawPart(armLPixmap_, QPointF(50, 24), QPointF(90, 264),  pose.leftArmDeg);
        drawPart(armRPixmap_, QPointF(20, 24), QPointF(206, 264), pose.rightArmDeg);

        // Mid layer: sleek glossy white torso
        drawPart(torsoPixmap_, QPointF(68, 80), QPointF(148, 300), 0.0);

        // Top layer: independently articulated head + live glowing visor expression!
        p.save();
        p.translate(148.0, 224.0 + pose.headOffY / s);
        p.rotate(pose.headTiltDeg);
        p.drawPixmap(QPointF(-148.0, -224.0), headPixmap_);

        const QRectF fullRefRect(-148.0, -224.0, 296.0, 440.0);
        paintVisorExpression(p, fullRefRect, expr, phaseRad, blinkProg, eyeLookX, eyeLookY);

        if (act == XiaoMaiAction::ScanInspect) {
            const double scanY = fullRefRect.top() + 440.0 * (0.24 + 0.22 * (0.5 + 0.5 * std::sin(phaseRad * 3.4)));
            p.setPen(QPen(QColor(56, 232, 255, 200), 1.6 / s));
            p.drawLine(QPointF(fullRefRect.left() + 48.0, scanY), QPointF(fullRefRect.right() - 48.0, scanY));
        }
        p.restore();

        // Cute dynamic waving motion arcs right beside the raised waving hand!
        if (act == XiaoMaiAction::WaveHello) {
            const double wv = 0.5 + 0.5 * std::sin(phaseRad * 5.2);
            p.setPen(QPen(QColor(14, 165, 233, int(125 + 115 * wv)), 1.8 / s, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            p.drawArc(QRectF(264, 138, 42, 68), -52 * 16, 105 * 16);
            p.drawArc(QRectF(282, 126, 50, 90), -48 * 16, 96 * 16);
        }
    } else if (!blankFacePixmap_.isNull()) {
        const double drawW = drawH * double(blankFacePixmap_.width()) / std::max(1, blankFacePixmap_.height());
        const QRectF dst(-drawW * 0.5, -drawH * 0.5, drawW, drawH);
        p.drawPixmap(dst, blankFacePixmap_, QRectF(blankFacePixmap_.rect()));
        paintVisorExpression(p, dst, expr, phaseRad, blinkProg, eyeLookX, eyeLookY);
    }
    p.restore();

    // 4. Floating overhead hologram icon for Alert (!)
    if (expr == XiaoMaiExpression::Alert) {
        const QPointF tc(cx + offX + 38.0, bodyCenterY - 56.0 + std::sin(phaseRad * 4.0) * 2.5);
        QPainterPath tri;
        tri.moveTo(tc.x(), tc.y() - 10.0);
        tri.lineTo(tc.x() + 10.5, tc.y() + 8.5);
        tri.lineTo(tc.x() - 10.5, tc.y() + 8.5);
        tri.closeSubpath();
        p.setPen(QPen(QColor(255, 255, 255), 1.2));
        p.setBrush(QColor(239, 68, 68, 235));
        p.drawPath(tri);
        QFont af("Segoe UI", 9);
        af.setPixelSize(11);
        af.setBold(true);
        p.setFont(af);
        p.setPen(QColor(255, 255, 255));
        p.drawText(QRectF(tc.x() - 6, tc.y() - 6, 12, 14), Qt::AlignCenter, "!");
    }

    // 5. Render live FX particles (stars, confetti, Zzz)
    for (const auto& pt : particles) {
        const double alpha = std::clamp(pt.life / std::max(0.01, pt.maxLife), 0.0, 1.0);
        QColor c = pt.color;
        c.setAlpha(int(alpha * 235));
        if (pt.kind == 0) {
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            drawFourPointStar(p, QPointF(pt.x, pt.y), pt.size, pt.size * 0.36, phaseRad * 40.0);
        } else if (pt.kind == 1) {
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawEllipse(QPointF(pt.x, pt.y), pt.size * 0.65, pt.size * 0.65);
        } else if (pt.kind == 2) {
            QFont zf("Segoe UI", 9);
            zf.setPixelSize(int(pt.size * (0.75 + 0.35 * (1.0 - alpha))));
            zf.setBold(true);
            p.setFont(zf);
            p.setPen(c);
            p.drawText(QPointF(pt.x, pt.y), "Z");
        } else if (pt.kind == 4) {
            // Soft billowing running dust/energy cloud puff
            p.setPen(Qt::NoPen);
            c.setAlpha(int(alpha * 165));
            p.setBrush(c);
            p.drawEllipse(QPointF(pt.x, pt.y), pt.size, pt.size * 0.72);
        }
    }

    // 6. Sleek frosted-glass name & live status pill below feet
    if (showPill) {
        const QRectF pill(cx - 41.0, canvas.bottom() - 22.0, 82.0, 19.0);
        p.setPen(QPen(darkTheme_ ? QColor(56, 189, 248, 155) : QColor(22, 119, 255, 130), 1.0));
        p.setBrush(darkTheme_ ? QColor(24, 34, 48, 225) : QColor(249, 252, 255, 236));
        p.drawRoundedRect(pill, 9.5, 9.5);

        const QColor dotCol = (act == XiaoMaiAction::RunLeft || act == XiaoMaiAction::RunRight) ? QColor(14, 165, 233)
            : (expr == XiaoMaiExpression::Alert) ? QColor(239, 68, 68)
            : (expr == XiaoMaiExpression::Thinking) ? QColor(14, 165, 233)
            : (expr == XiaoMaiExpression::Sleepy) ? QColor(148, 163, 184)
            : (expr == XiaoMaiExpression::StarEyes) ? QColor(234, 179, 8) : QColor(34, 197, 94);
        p.setPen(Qt::NoPen);
        p.setBrush(dotCol);
        p.drawEllipse(QPointF(pill.left() + 11.0, pill.center().y()), 3.2, 3.2);

        QString tag = QString::fromUtf8("小迈 AI");
        if (act == XiaoMaiAction::RunLeft) tag = QString::fromUtf8("← 冲鸭");
        else if (act == XiaoMaiAction::RunRight) tag = QString::fromUtf8("冲鸭 →");
        else if (expr == XiaoMaiExpression::Thinking) tag = QString::fromUtf8("演算中");
        else if (expr == XiaoMaiExpression::Alert) tag = QString::fromUtf8("注意超标");
        else if (expr == XiaoMaiExpression::Sleepy) tag = QString::fromUtf8("小憩中");
        else if (expr == XiaoMaiExpression::StarEyes) tag = QString::fromUtf8("太棒啦");

        QFont nf("Microsoft YaHei UI", 8);
        nf.setPixelSize(11);
        nf.setBold(true);
        p.setFont(nf);
        p.setPen(darkTheme_ ? QColor(232, 243, 255) : QColor(18, 42, 70));
        p.drawText(pill.adjusted(16, 0, -4, 0), Qt::AlignCenter, tag);
    }
}

void XiaoMaiAssistant::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    paintCharacterScene(p, QRectF(rect()), effectiveAction(), effectiveExpression(),
                        curPose_, phaseRad_, ringAngleDeg_, blinkProgress_,
                        eyeLookX_, eyeLookY_, particles_, true);
}

void XiaoMaiAssistant::mousePressEvent(QMouseEvent* event)
{
    idleSec_ = 0.0;
    if (event->button() == Qt::LeftButton) {
        dragging_ = true;
        movedDuringDrag_ = false;
        dragRunActive_ = false;
        dragVelX_ = 0.0;
        dragStartGlobal_ = event->globalPos();
        lastDragGlobal_ = event->globalPos();
        widgetStartGlobal_ = pos();
        dragMoveClock_.restart();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
    }
}

void XiaoMaiAssistant::mouseMoveEvent(QMouseEvent* event)
{
    if (dragging_) {
        idleSec_ = 0.0;
        const QPoint curGlobal = event->globalPos();
        const QPoint delta = curGlobal - dragStartGlobal_;
        const int stepDx = curGlobal.x() - lastDragGlobal_.x();
        const int stepDy = curGlobal.y() - lastDragGlobal_.y();
        lastDragGlobal_ = curGlobal;

        if (delta.manhattanLength() >= 5) movedDuringDrag_ = true;

        // Compute smoothed horizontal drag velocity (px/s) to drive directional running!
        const double stepDt = std::max(0.008, dragMoveClock_.restart() / 1000.0);
        if (std::abs(stepDx) >= 1) {
            const double instVx = std::clamp(double(stepDx) / stepDt, -1600.0, 1600.0);
            dragVelX_ = dragVelX_ * 0.45 + instVx * 0.55;
            if (movedDuringDrag_ && (std::abs(stepDx) >= 2 || std::abs(dragVelX_) > 45.0)) {
                dragRunActive_ = true;
                dragRunDir_ = (dragVelX_ < 0.0) ? -1 : 1;
                runStridePhase_ += std::abs(stepDx) * 0.145;
                if (elapsedSec_ - lastDustSpawnSec_ >= 0.085) {
                    lastDustSpawnSec_ = elapsedSec_;
                    spawnRunDustPuff(dragRunDir_);
                }
            }
        } else if (std::abs(stepDy) > 4 && std::abs(dragVelX_) < 30.0) {
            dragRunActive_ = false;
        }

        QPoint nextPos = widgetStartGlobal_ + delta;
        if (QScreen* scr = QGuiApplication::screenAt(curGlobal)) {
            const QRect ag = scr->availableGeometry();
            nextPos.setX(std::clamp(nextPos.x(), ag.left() + 4, std::max(ag.left() + 4, ag.right() - width() - 4)));
            nextPos.setY(std::clamp(nextPos.y(), ag.top() + 4, std::max(ag.top() + 4, ag.bottom() - height() - 4)));
        }
        move(nextPos);
        if (hostWindow_) {
            const QRect hg(hostWindow_->mapToGlobal(QPoint(0, 0)), hostWindow_->size());
            if (hg.width() > width() + 24 && hg.height() > height() + 96) {
                anchorFromRight_ = std::clamp(hg.right() - (x() + width()), 8, hg.width() - width() - 24);
                anchorFromBottom_ = std::clamp(hg.bottom() - (y() + height()), 28, hg.height() - height() - 96);
            }
        }
        positionPopups();
        update();
        event->accept();
    }
}

void XiaoMaiAssistant::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && dragging_) {
        const bool wasRunning = dragRunActive_;
        dragging_ = false;
        dragRunActive_ = false;
        dragVelX_ = 0.0;
        setCursor(Qt::PointingHandCursor);
        if (!movedDuringDrag_) {
            setChatOpen(!isChatOpen());
        } else if (wasRunning) {
            // Playful skid-hop landing after running across the screen!
            playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Happy, 900);
        }
        event->accept();
    }
}

void XiaoMaiAssistant::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        idleSec_ = 0.0;
        const int idx = (pokeCounter_++) % 3;
        if (idx == 0) {
            playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 2600);
            showSpeechBubble(QString::fromUtf8("小迈已就绪，可执行模型检查、参数扫描与仿真分析。"), 3600);
        } else if (idx == 1) {
            playAction(XiaoMaiAction::SpinFlip, XiaoMaiExpression::Happy, 1800);
            showSpeechBubble(QString::fromUtf8("支持多体动力学与机电液耦合建模、求解及结果查询。"), 3600);
        } else {
            playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Wink, 2400);
            showSpeechBubble(QString::fromUtf8("单击可展开对话面板，调用模型预检、Python 脚本或分析报告工具。"), 3600);
        }
        event->accept();
    }
}

void XiaoMaiAssistant::enterEvent(QEvent*)
{
    hovered_ = true;
    const bool wasNapping = (effectiveAction() == XiaoMaiAction::NapDoze);
    idleSec_ = 0.0;
    if (wasNapping) {
        playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Surprised, 1500);
        showSpeechBubble(QString::fromUtf8("小迈已唤醒，可随时开始工程分析。"), 3000);
    } else {
        bounceVel_ = -3.8;
    }
    update();
}

void XiaoMaiAssistant::leaveEvent(QEvent*)
{
    hovered_ = false;
    update();
}

void XiaoMaiAssistant::contextMenuEvent(QContextMenuEvent* event)
{
    idleSec_ = 0.0;
    QMenu menu(this);
    menu.addAction(isChatOpen() ? QString::fromUtf8("收起对话") : QString::fromUtf8("打开对话"),
                   [this]() { setChatOpen(!isChatOpen()); });
    menu.addAction(QString::fromUtf8("模型配置..."),
                   [this]() { emit quickActionRequested("llm-config"); });
    menu.addSeparator();

    QMenu* quickMenu = menu.addMenu(QString::fromUtf8("快捷分析"));
    quickMenu->addAction(QString::fromUtf8("模型预检"), [this]() { setChatOpen(true); handleUserMessage("diagnose", true); });
    quickMenu->addAction(QString::fromUtf8("一键求解"), [this]() { emit quickActionRequested("solve"); });
    quickMenu->addAction(QString::fromUtf8("曲线极值"), [this]() { emit quickActionRequested("focus-peak"); });
    quickMenu->addAction(QString::fromUtf8("脚本批算"), [this]() { emit quickActionRequested("profile"); });
    quickMenu->addAction(QString::fromUtf8("动画回放"), [this]() { emit quickActionRequested("animate"); });

    QMenu* emoteMenu = menu.addMenu(QString::fromUtf8("动作与表情"));
    emoteMenu->addAction(QString::fromUtf8("挥手问好"), [this]() {
        playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Wink, 2800);
    });
    emoteMenu->addAction(QString::fromUtf8("欢呼庆祝"), [this]() {
        playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 3000);
    });
    emoteMenu->addAction(QString::fromUtf8("激光扫描"), [this]() {
        playAction(XiaoMaiAction::ScanInspect, XiaoMaiExpression::Thinking, 3400);
    });
    emoteMenu->addAction(QString::fromUtf8("旋身跳"), [this]() {
        playAction(XiaoMaiAction::SpinFlip, XiaoMaiExpression::Happy, 1900);
    });
    emoteMenu->addAction(QString::fromUtf8("打盹休息"), [this]() {
        playAction(XiaoMaiAction::NapDoze, XiaoMaiExpression::Sleepy, 8000);
    });

    menu.addSeparator();
    menu.addAction(QString::fromUtf8("重置位置"), [this]() { resetDefaultAnchor(); });
    menu.addAction(QString::fromUtf8("隐藏"), [this]() {
        setUserEnabled(false);
        hideSpeechBubble();
        setChatOpen(false);
        hide();
        emit visibilityToggled(false);
    });
    menu.exec(event->globalPos());
}

void XiaoMaiAssistant::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (animTimer_ && !animTimer_->isActive())
        animTimer_->start();
    syncToHostGeometry();
}

void XiaoMaiAssistant::hideEvent(QHideEvent* event)
{
    if (animTimer_)
        animTimer_->stop();
    hideSpeechBubble();
    if (chatDrawer_) chatDrawer_->hide();
    QWidget::hideEvent(event);
}

void XiaoMaiAssistant::compositeOnto(QPainter& painter, const QPoint& hostTopLeftGlobal) const
{
    auto drawChild = [&](QWidget* w) {
        if (!w || !w->isVisible()) return;
        QPixmap pm = w->grab();
        const QPoint rel = w->pos() - hostTopLeftGlobal;
        painter.drawPixmap(rel, pm);
    };
    drawChild(chatDrawer_);
    drawChild(bubble_);
    if (isVisible()) {
        QPixmap pm = const_cast<XiaoMaiAssistant*>(this)->grab();
        painter.drawPixmap(pos() - hostTopLeftGlobal, pm);
    }
}

bool XiaoMaiAssistant::saveExpressionShowcasePng(const QString& pngPath)
{
    const int cols = 4, rows = 2;
    const int cellW = 228, cellH = 222;
    const int pad = 14, hdrH = 44;
    const int imgW = cols * cellW + (cols + 1) * pad;
    const int imgH = hdrH + rows * cellH + (rows + 1) * pad;

    QImage img(imgW, imgH, QImage::Format_ARGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    QLinearGradient bg(0, 0, 0, imgH);
    bg.setColorAt(0.0, QColor(238, 245, 252));
    bg.setColorAt(1.0, QColor(218, 231, 244));
    p.fillRect(img.rect(), bg);

    QFont tf("Microsoft YaHei UI", 12);
    tf.setPixelSize(16);
    tf.setBold(true);
    p.setFont(tf);
    p.setPen(QColor(16, 40, 68));
    p.drawText(QRectF(pad, 10, imgW - pad * 2, 30), Qt::AlignLeft | Qt::AlignVCenter,
               QString::fromUtf8("小迈智能体 · 6 关节骨骼实时表情与动作图鉴（含左右拖拽冲刺跑）"));

    struct DemoItem {
        const char* title;
        const char* sub;
        XiaoMaiAction act;
        XiaoMaiExpression expr;
        double phase;
        double lookX;
    };
    const DemoItem items[8] = {
        {"向左冲刺跑 · 左拖",     "向左拖拽时速度联动迈腿", XiaoMaiAction::RunLeft,       XiaoMaiExpression::Happy,    1.15, -1.15},
        {"向右冲刺跑 · 右拖",     "向右拖拽时前倾加速奔跑", XiaoMaiAction::RunRight,      XiaoMaiExpression::Happy,    1.15,  1.15},
        {"挥手打招呼 · 俏皮眨眼", "启动问候 / F2 呼出",    XiaoMaiAction::WaveHello,     XiaoMaiExpression::Wink,     0.60,  0.0},
        {"欢呼庆祝跳 · 星星眼礼花", "求解全通过 / 双击互动", XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 0.55,  0.0},
        {"全息激光扫描 · 思考演算", "多体求解 / 模型体检", XiaoMaiAction::ScanInspect,   XiaoMaiExpression::Thinking, 1.10,  0.0},
        {"眯眼开心笑 · 旋身回弹",  "对话回应 / 落地弹跳",   XiaoMaiAction::HeadNod,       XiaoMaiExpression::Happy,    0.30,  0.0},
        {"超标警报态 · 危险提示",  "干涉/过约束预警",     XiaoMaiAction::Float,         XiaoMaiExpression::Alert,    0.90,  0.0},
        {"悬浮小憩 · 摸鱼打盹",    "闲置 28 秒自动休眠",    XiaoMaiAction::NapDoze,       XiaoMaiExpression::Sleepy,   0.70,  0.0},
    };

    for (int i = 0; i < 8; ++i) {
        const int r = i / cols, c = i % cols;
        const QRectF card(pad + c * (cellW + pad), hdrH + pad + r * (cellH + pad), cellW, cellH);

        QLinearGradient cg(card.topLeft(), card.bottomLeft());
        cg.setColorAt(0.0, QColor(253, 254, 255, 245));
        cg.setColorAt(1.0, QColor(238, 245, 253, 245));
        p.setPen(QPen(QColor(180, 204, 228), 1.1));
        p.setBrush(cg);
        p.drawRoundedRect(card, 12.0, 12.0);

        QVector<FxParticle> fx;
        if (items[i].act == XiaoMaiAction::RunLeft || items[i].act == XiaoMaiAction::RunRight) {
            const double trail = (items[i].act == XiaoMaiAction::RunLeft) ? 1.0 : -1.0;
            for (int k = 0; k < 3; ++k) {
                FxParticle puff;
                puff.x = card.center().x() + trail * (22.0 + k * 14.0);
                puff.y = card.top() + 144.0 - k * 5.0;
                puff.life = 1.0 - k * 0.25; puff.maxLife = 1.0;
                puff.size = 6.5 + k * 2.4;
                puff.color = (k == 0) ? QColor(240, 248, 255) : QColor(125, 211, 252);
                puff.kind = 4;
                fx.push_back(puff);
            }
        } else if (items[i].act == XiaoMaiAction::CelebrateJump) {
            static const double ax[] = {-52, -38, 42, 54, -46, 48};
            static const double ay[] = {-36, -54, -48, -28, 12, 6};
            static const QColor ac[] = {QColor(250,204,21), QColor(56,189,248), QColor(251,146,60), QColor(22,119,255), QColor(74,222,128), QColor(250,204,21)};
            for (int k = 0; k < 6; ++k) {
                FxParticle pt;
                pt.x = card.center().x() + ax[k];
                pt.y = card.top() + 86.0 + ay[k];
                pt.life = 1.0; pt.maxLife = 1.0;
                pt.size = (k % 2 == 0) ? 6.5 : 4.2;
                pt.color = ac[k];
                pt.kind = (k % 2 == 0) ? 0 : 1;
                fx.push_back(pt);
            }
        } else if (items[i].act == XiaoMaiAction::NapDoze) {
            for (int k = 0; k < 3; ++k) {
                FxParticle z;
                z.x = card.center().x() + 26.0 + k * 14.0;
                z.y = card.top() + 44.0 - k * 13.0;
                z.life = 1.0 - k * 0.22; z.maxLife = 1.0;
                z.size = 11.0 + k * 2.5;
                z.color = QColor(37, 132, 235);
                z.kind = 2;
                fx.push_back(z);
            }
        }

        const QRectF stage(card.left() + 14, card.top() + 4, card.width() - 28, 174);
        const RigPose demoPose = computeTargetPose(items[i].act, items[i].expr, 0.35, items[i].phase, items[i].lookX, 0.0);
        paintCharacterScene(p, stage, items[i].act, items[i].expr, demoPose, items[i].phase, 42.0, 0.0, items[i].lookX, 0.0, fx, true);

        QFont f1("Microsoft YaHei UI", 9);
        f1.setPixelSize(12);
        f1.setBold(true);
        p.setFont(f1);
        p.setPen(QColor(18, 42, 70));
        p.drawText(QRectF(card.left() + 8, card.bottom() - 40, card.width() - 16, 18),
                   Qt::AlignCenter, QString::fromUtf8(items[i].title));

        QFont f2("Microsoft YaHei UI", 8);
        f2.setPixelSize(11);
        p.setFont(f2);
        p.setPen(QColor(86, 112, 140));
        p.drawText(QRectF(card.left() + 8, card.bottom() - 22, card.width() - 16, 16),
                   Qt::AlignCenter, QString::fromUtf8(items[i].sub));
    }

    return img.save(pngPath, "PNG");
}

} // namespace MxMotionExt
