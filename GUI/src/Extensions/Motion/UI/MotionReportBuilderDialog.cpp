#pragma execution_character_set("utf-8")

#include "MotionReportBuilderDialog.h"

#include "MotionFloatingTheme.h"
#include "ThemeManager.h"
#include "mAppConfiguration.h"
#include "mFramelessMessageBox.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QPageLayout>
#include <QPageSize>
#include <QPrinter>
#include <QPushButton>
#include <QSaveFile>
#include <QTextDocument>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdint>

namespace MxMotionExt
{
    namespace
    {
        std::uint32_t crc32Bytes(const QByteArray& data)
        {
            std::uint32_t crc = 0xFFFFFFFFu;
            for (int i = 0; i < data.size(); ++i)
            {
                crc ^= static_cast<std::uint8_t>(data[i]);
                for (int b = 0; b < 8; ++b)
                    crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
            }
            return ~crc;
        }

        void appendLe16(QByteArray& buf, std::uint16_t v)
        {
            buf.append(static_cast<char>(v & 0xFFu));
            buf.append(static_cast<char>((v >> 8) & 0xFFu));
        }

        void appendLe32(QByteArray& buf, std::uint32_t v)
        {
            buf.append(static_cast<char>(v & 0xFFu));
            buf.append(static_cast<char>((v >> 8) & 0xFFu));
            buf.append(static_cast<char>((v >> 16) & 0xFFu));
            buf.append(static_cast<char>((v >> 24) & 0xFFu));
        }

        // 零外部依赖纯 C++ 合法 ZIP 写入器（STORE 模式），用于生成标准 OpenXML .docx
        bool writeMinimalZipArchive(const QString& zipPath,
                                    const QVector<QPair<QString, QByteArray>>& entries,
                                    QString* outError)
        {
            QByteArray out;
            QByteArray central;
            for (const auto& kv : entries)
            {
                const QByteArray nameUtf8 = kv.first.toUtf8();
                const QByteArray& data = kv.second;
                const std::uint32_t crc = crc32Bytes(data);
                const std::uint32_t localOffset = static_cast<std::uint32_t>(out.size());
                const std::uint32_t dataSz = static_cast<std::uint32_t>(data.size());
                const std::uint16_t nameSz = static_cast<std::uint16_t>(nameUtf8.size());

                // Local file header
                out.append("PK\x03\x04", 4);
                appendLe16(out, 20);      // version needed
                appendLe16(out, 0x0800u); // UTF-8 filename flag
                appendLe16(out, 0);       // STORE
                appendLe16(out, 0);       // time
                appendLe16(out, 0x5421u); // date
                appendLe32(out, crc);
                appendLe32(out, dataSz);
                appendLe32(out, dataSz);
                appendLe16(out, nameSz);
                appendLe16(out, 0);
                out.append(nameUtf8);
                out.append(data);

                // Central directory entry
                central.append("PK\x01\x02", 4);
                appendLe16(central, 20);
                appendLe16(central, 20);
                appendLe16(central, 0x0800u);
                appendLe16(central, 0);
                appendLe16(central, 0);
                appendLe16(central, 0x5421u);
                appendLe32(central, crc);
                appendLe32(central, dataSz);
                appendLe32(central, dataSz);
                appendLe16(central, nameSz);
                appendLe16(central, 0);
                appendLe16(central, 0);
                appendLe16(central, 0);
                appendLe16(central, 0);
                appendLe32(central, 0);
                appendLe32(central, localOffset);
                central.append(nameUtf8);
            }

            const std::uint32_t centralOffset = static_cast<std::uint32_t>(out.size());
            const std::uint32_t centralSz = static_cast<std::uint32_t>(central.size());
            const std::uint16_t count = static_cast<std::uint16_t>(entries.size());
            out.append(central);

            // End of central directory
            out.append("PK\x05\x06", 4);
            appendLe16(out, 0);
            appendLe16(out, 0);
            appendLe16(out, count);
            appendLe16(out, count);
            appendLe32(out, centralSz);
            appendLe32(out, centralOffset);
            appendLe16(out, 0);

            QDir().mkpath(QFileInfo(zipPath).absolutePath());
            QSaveFile sf(zipPath);
            if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate) || sf.write(out) != out.size() || !sf.commit())
            {
                if (outError)
                    *outError = QStringLiteral("无法写入 Word (.docx) 文件：%1").arg(zipPath);
                return false;
            }
            return true;
        }

        QString xmlEsc(const QString& s)
        {
            QString r = s;
            r.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
            r.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
            r.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
            r.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
            return r;
        }

        QByteArray imageToPngBytes(const QImage& img, int maxWidthPx = 1280)
        {
            if (img.isNull())
                return {};
            QImage scaled = (img.width() > maxWidthPx)
                ? img.scaledToWidth(maxWidthPx, Qt::SmoothTransformation)
                : img;
            QByteArray bytes;
            QBuffer buf(&bytes);
            buf.open(QIODevice::WriteOnly);
            scaled.save(&buf, "PNG");
            return bytes;
        }

        QString imageToDataUri(const QImage& img, int maxWidthPx = 960)
        {
            const QByteArray png = imageToPngBytes(img, maxWidthPx);
            if (png.isEmpty())
                return {};
            return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
        }

        QString docxParagraph(const QString& text, bool bold = false, int halfPtSize = 21, const QString& colorHex = QStringLiteral("10243B"), int spaceAfter = 100)
        {
            return QStringLiteral(
                       "<w:p><w:pPr><w:spacing w:after=\"%1\" w:line=\"280\" w:lineRule=\"auto\"/></w:pPr>"
                       "<w:r><w:rPr><w:rFonts w:ascii=\"Microsoft YaHei\" w:hAnsi=\"Microsoft YaHei\" w:eastAsia=\"Microsoft YaHei\"/>"
                       "%2<w:color w:val=\"%3\"/><w:sz w:val=\"%4\"/><w:szCs w:val=\"%4\"/></w:rPr>"
                       "<w:t xml:space=\"preserve\">%5</w:t></w:r></w:p>")
                .arg(spaceAfter)
                .arg(bold ? QStringLiteral("<w:b/>") : QString())
                .arg(colorHex)
                .arg(halfPtSize)
                .arg(xmlEsc(text));
        }

        QString docxHeading(const QString& text, int level = 1)
        {
            const int sz = (level == 1) ? 30 : 24;
            const QString col = (level == 1) ? QStringLiteral("0B57C4") : QStringLiteral("1D4ED8");
            return QStringLiteral(
                       "<w:p><w:pPr><w:spacing w:before=\"220\" w:after=\"120\"/>"
                       "<w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"3\" w:color=\"C3D4E5\"/></w:pBdr></w:pPr>"
                       "<w:r><w:rPr><w:rFonts w:ascii=\"Microsoft YaHei\" w:hAnsi=\"Microsoft YaHei\" w:eastAsia=\"Microsoft YaHei\"/>"
                       "<w:b/><w:color w:val=\"%1\"/><w:sz w:val=\"%2\"/><w:szCs w:val=\"%2\"/></w:rPr>"
                       "<w:t xml:space=\"preserve\">%3</w:t></w:r></w:p>")
                .arg(col).arg(sz).arg(xmlEsc(text));
        }

        QString docxTable(const QStringList& headers, const QVector<QStringList>& rows)
        {
            QString xml = QStringLiteral(
                "<w:tbl><w:tblPr>"
                "<w:tblW w:w=\"9000\" w:type=\"dxa\"/>"
                "<w:tblBorders>"
                "<w:top w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"B8CBE0\"/>"
                "<w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"B8CBE0\"/>"
                "<w:left w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"B8CBE0\"/>"
                "<w:right w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"B8CBE0\"/>"
                "<w:insideH w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"D5E2F0\"/>"
                "<w:insideV w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"D5E2F0\"/>"
                "</w:tblBorders></w:tblPr>");

            auto appendRow = [&](const QStringList& cols, bool header) {
                xml += QStringLiteral("<w:tr>");
                for (const QString& cell : cols)
                {
                    xml += QStringLiteral("<w:tc><w:tcPr><w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%1\"/>"
                                          "<w:tcMar><w:top w:w=\"70\" w:type=\"dxa\"/><w:bottom w:w=\"70\" w:type=\"dxa\"/>"
                                          "<w:left w:w=\"100\" w:type=\"dxa\"/><w:right w:w=\"100\" w:type=\"dxa\"/></w:tcMar></w:tcPr>"
                                          "<w:p><w:pPr><w:spacing w:after=\"0\"/></w:pPr><w:r><w:rPr>"
                                          "<w:rFonts w:ascii=\"Microsoft YaHei\" w:hAnsi=\"Microsoft YaHei\" w:eastAsia=\"Microsoft YaHei\"/>"
                                          "%2<w:color w:val=\"%3\"/><w:sz w:val=\"19\"/><w:szCs w:val=\"19\"/></w:rPr>"
                                          "<w:t xml:space=\"preserve\">%4</w:t></w:r></w:p></w:tc>")
                               .arg(header ? QStringLiteral("E8F1FA") : QStringLiteral("FFFFFF"))
                               .arg(header ? QStringLiteral("<w:b/>") : QString())
                               .arg(header ? QStringLiteral("0B3D91") : QStringLiteral("10243B"))
                               .arg(xmlEsc(cell));
                }
                xml += QStringLiteral("</w:tr>");
            };

            if (!headers.isEmpty())
                appendRow(headers, true);
            for (const auto& r : rows)
                appendRow(r, false);
            xml += QStringLiteral("</w:tbl>");
            return xml;
        }

        QString docxImageParagraph(const QString& relId, int imgId, int pxW, int pxH, const QString& caption)
        {
            // 按页面可用宽 ~15.2 cm (5472000 EMU) 等比缩放嵌入图片
            const qint64 maxCx = 5472000;
            const double aspect = (pxW > 0 && pxH > 0) ? (static_cast<double>(pxH) / static_cast<double>(pxW)) : 0.56;
            const qint64 cx = maxCx;
            const qint64 cy = std::clamp<qint64>(static_cast<qint64>(cx * aspect), 1400000, 4800000);
            QString xml = QStringLiteral(
                "<w:p><w:pPr><w:jc w:val=\"center\"/><w:spacing w:before=\"100\" w:after=\"60\"/></w:pPr>"
                "<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\" "
                "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\">"
                "<wp:extent cx=\"%1\" cy=\"%2\"/>"
                "<wp:docPr id=\"%3\" name=\"Image%3\"/>"
                "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">"
                "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                "<pic:nvPicPr><pic:cNvPr id=\"%3\" name=\"Image%3\"/><pic:cNvPicPr/></pic:nvPicPr>"
                "<pic:blipFill><a:blip r:embed=\"%4\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"/>"
                "<a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
                "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%1\" cy=\"%2\"/></a:xfrm>"
                "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr>"
                "</pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>")
                .arg(cx).arg(cy).arg(imgId).arg(relId);
            if (!caption.isEmpty())
            {
                xml += QStringLiteral(
                    "<w:p><w:pPr><w:jc w:val=\"center\"/><w:spacing w:after=\"140\"/></w:pPr>"
                    "<w:r><w:rPr><w:rFonts w:ascii=\"Microsoft YaHei\" w:hAnsi=\"Microsoft YaHei\" w:eastAsia=\"Microsoft YaHei\"/>"
                    "<w:color w:val=\"526C88\"/><w:sz w:val=\"18\"/></w:rPr>"
                    "<w:t xml:space=\"preserve\">%1</w:t></w:r></w:p>").arg(xmlEsc(caption));
            }
            return xml;
        }
    } // namespace

    QVector<MotionReportTemplatePreset> MotionReportBuilderDialog::builtinTemplates()
    {
        QVector<MotionReportTemplatePreset> list;

        MotionReportTemplatePreset t0;
        t0.id = MotionReportTemplateId::StandardMultibody;
        t0.name = QStringLiteral("标准多体仿真计算书");
        t0.subtitle = QStringLiteral("完整覆盖拓扑、三维视口、时程曲线统计、频谱与诊断");
        t0.badge = QStringLiteral("推荐默认");
        t0.description = QStringLiteral("适用于常规多体动力学、运动学与机电液耦合算例的日常工程交付。");
        list.push_back(t0);

        MotionReportTemplatePreset t1;
        t1.id = MotionReportTemplateId::InstituteSignoff;
        t1.name = QStringLiteral("院所工程签审计算书");
        t1.subtitle = QStringLiteral("含封面签审栏（项目号/版本/编制/校核/审核）与全量明细");
        t1.badge = QStringLiteral("正式归档");
        t1.description = QStringLiteral("面向航空航天、兵器、轨交及重工院所设计评审与质量体系归档，推荐导出可编辑 Word (.docx)。");
        list.push_back(t1);

        MotionReportTemplatePreset t2;
        t2.id = MotionReportTemplateId::ExecutiveSummary;
        t2.name = QStringLiteral("高管与评审简要汇报");
        t2.subtitle = QStringLiteral("聚焦关键 KPI、三维截图、主要曲线与工程结论");
        t2.badge = QStringLiteral("精简一页");
        t2.description = QStringLiteral("隐去冗长明细表，快速呈现核心仿真指标、典型图谱与可行性结论。");
        t2.incTopology = false;
        t2.incFlexDiagnostics = false;
        list.push_back(t2);

        MotionReportTemplatePreset t3;
        t3.id = MotionReportTemplateId::EnglishDelivery;
        t3.name = QStringLiteral("English Engineering Report");
        t3.subtitle = QStringLiteral("International delivery format (DOCX / PDF / HTML)");
        t3.badge = QStringLiteral("English");
        t3.description = QStringLiteral("Bilingual / English headings for overseas customers and international engineering review.");
        t3.english = true;
        list.push_back(t3);

        return list;
    }

    MotionReportTemplatePreset MotionReportBuilderDialog::templatePreset(MotionReportTemplateId id)
    {
        for (const auto& t : builtinTemplates())
        {
            if (t.id == id)
                return t;
        }
        return builtinTemplates().first();
    }

    MotionReportBuilderDialog::MotionReportBuilderDialog(const AnalysisReportPayload& payload, QWidget* parent)
        : QDialog(parent), m_payload(payload)
    {
        setWindowTitle(QStringLiteral("MxSim.Motion 多模板仿真计算书与 Word 报告生成器"));
        resize(1020, 690);
        setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);
        setStyleSheet(MotionFloatingTheme::modernDialogQss(MotionFloatingTheme::isDarkThemeActive()));

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(12, 12, 12, 12);
        root->setSpacing(10);

        auto* mainRow = new QHBoxLayout();
        mainRow->setSpacing(10);

        // 左栏：模板导航（225 px）
        auto* leftCol = new QVBoxLayout();
        leftCol->setSpacing(6);
        auto* navLbl = new QLabel(QStringLiteral("报告模板预设"), this);
        navLbl->setStyleSheet(QStringLiteral("font-weight:700; font-size:13px;"));
        leftCol->addWidget(navLbl);

        m_templateNav = new QListWidget(this);
        m_templateNav->setObjectName(QStringLiteral("DialogNavList"));
        m_templateNav->setFixedWidth(246);
        m_templateNav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_templateNav->setWordWrap(true);
        for (const auto& tpl : builtinTemplates())
        {
            auto* item = new QListWidgetItem(tpl.name + QStringLiteral("\n") + tpl.badge);
            item->setData(Qt::UserRole, static_cast<int>(tpl.id));
            m_templateNav->addItem(item);
        }
        leftCol->addWidget(m_templateNav, 1);
        mainRow->addLayout(leftCol);

        // 右栏：卡片区（头部简介 + 3 页签）
        auto* rightCard = new QFrame(this);
        rightCard->setObjectName(QStringLiteral("DialogCardPane"));
        auto* rv = new QVBoxLayout(rightCard);
        rv->setContentsMargins(14, 12, 14, 12);
        rv->setSpacing(8);

        auto* headRow = new QHBoxLayout();
        m_lblTitle = new QLabel(this);
        m_lblTitle->setObjectName(QStringLiteral("DialogHeroTitle"));
        m_lblBadge = new QLabel(this);
        m_lblBadge->setObjectName(QStringLiteral("DialogBadge"));
        headRow->addWidget(m_lblTitle);
        headRow->addWidget(m_lblBadge);
        headRow->addStretch(1);
        rv->addLayout(headRow);

        m_lblDesc = new QLabel(this);
        m_lblDesc->setObjectName(QStringLiteral("MutedHint"));
        m_lblDesc->setWordWrap(true);
        rv->addWidget(m_lblDesc);

        m_rightTabs = new QTabWidget(rightCard);

        // Tab 1: 封面与签审信息
        auto* tabMeta = new QWidget(m_rightTabs);
        auto* mf = new QFormLayout(tabMeta);
        mf->setContentsMargins(12, 12, 12, 12);
        mf->setSpacing(8);

        m_edtTitle = new QLineEdit(QStringLiteral("%1 — 多体动力学仿真分析计算书").arg(
            m_payload.scenarioName.isEmpty() ? m_payload.modelName : m_payload.scenarioName), tabMeta);
        m_edtProjNo = new QLineEdit(QStringLiteral("MXM-%1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd"))), tabMeta);
        m_edtAssemblyTag = new QLineEdit(m_payload.modelName, tabMeta);
        m_edtCompany = new QLineEdit(QStringLiteral("迈曦软件 MxSim.Motion"), tabMeta);
        m_edtRev = new QLineEdit(QStringLiteral("Rev.1.0"), tabMeta);
        m_edtAuthor = new QLineEdit(QStringLiteral("仿真工程师"), tabMeta);
        m_edtChecker = new QLineEdit(tabMeta);
        m_edtChecker->setPlaceholderText(QStringLiteral("校核人姓名（选填）"));
        m_edtApprover = new QLineEdit(tabMeta);
        m_edtApprover->setPlaceholderText(QStringLiteral("审核/批准人姓名（选填）"));
        m_edtConclusion = new QPlainTextEdit(tabMeta);
        m_edtConclusion->setFixedHeight(78);
        m_edtConclusion->setPlainText(QStringLiteral("本次仿真模型拓扑完整、约束求解收敛良好，关键运动学/动力学响应指标满足工程分析预期。"));

        mf->addRow(QStringLiteral("报告标题:"), m_edtTitle);
        mf->addRow(QStringLiteral("项目编号:"), m_edtProjNo);
        mf->addRow(QStringLiteral("机构/型号:"), m_edtAssemblyTag);
        mf->addRow(QStringLiteral("编制单位:"), m_edtCompany);
        mf->addRow(QStringLiteral("文档版本:"), m_edtRev);
        mf->addRow(QStringLiteral("编制:"), m_edtAuthor);
        mf->addRow(QStringLiteral("校核:"), m_edtChecker);
        mf->addRow(QStringLiteral("审核:"), m_edtApprover);
        mf->addRow(QStringLiteral("结论备注:"), m_edtConclusion);
        m_rightTabs->addTab(tabMeta, QStringLiteral("封面与签审信息"));

        // Tab 2: 章节与图表内容
        auto* tabSec = new QWidget(m_rightTabs);
        auto* sg = new QGridLayout(tabSec);
        sg->setContentsMargins(14, 14, 14, 14);
        sg->setHorizontalSpacing(20);
        sg->setVerticalSpacing(10);

        m_chkCover = new QCheckBox(QStringLiteral("封面与项目签审表"), tabSec);
        m_chkKpi = new QCheckBox(QStringLiteral("核心仿真参数与 KPI 卡片"), tabSec);
        m_chkTopo = new QCheckBox(QStringLiteral("多体模型拓扑清单"), tabSec);
        m_chkVp = new QCheckBox(QStringLiteral("三维视口与云图快照"), tabSec);
        m_chkCurve = new QCheckBox(QStringLiteral("关键时程曲线图"), tabSec);
        m_chkStats = new QCheckBox(QStringLiteral("曲线统计特征汇总表（峰/谷/RMS）"), tabSec);
        m_chkFft = new QCheckBox(QStringLiteral("瞬态 FFT 频谱与振动噪声 dB(A)"), tabSec);
        m_chkTest = new QCheckBox(QStringLiteral("试验数据 CSV 对齐误差评估"), tabSec);
        m_chkFlexDiag = new QCheckBox(QStringLiteral("柔体热点动应力与求解器诊断"), tabSec);
        m_chkConclusion = new QCheckBox(QStringLiteral("工程结论与签审说明"), tabSec);

        sg->addWidget(m_chkCover, 0, 0);
        sg->addWidget(m_chkKpi, 0, 1);
        sg->addWidget(m_chkTopo, 1, 0);
        sg->addWidget(m_chkVp, 1, 1);
        sg->addWidget(m_chkCurve, 2, 0);
        sg->addWidget(m_chkStats, 2, 1);
        sg->addWidget(m_chkFft, 3, 0);
        sg->addWidget(m_chkTest, 3, 1);
        sg->addWidget(m_chkFlexDiag, 4, 0);
        sg->addWidget(m_chkConclusion, 4, 1);
        sg->setRowStretch(5, 1);
        m_rightTabs->addTab(tabSec, QStringLiteral("章节与图表勾选"));

        // Tab 3: 实时预览
        auto* tabPrev = new QWidget(m_rightTabs);
        auto* pv = new QVBoxLayout(tabPrev);
        pv->setContentsMargins(8, 8, 8, 8);
        m_previewBrowser = new QTextBrowser(tabPrev);
        m_previewBrowser->setOpenExternalLinks(false);
        pv->addWidget(m_previewBrowser, 1);
        m_rightTabs->addTab(tabPrev, QStringLiteral("实时效果预览"));

        rv->addWidget(m_rightTabs, 1);
        mainRow->addWidget(rightCard, 1);
        root->addLayout(mainRow, 1);

        // 底部导出操作栏
        auto* botRow = new QHBoxLayout();
        botRow->setSpacing(8);
        auto* hint = new QLabel(QStringLiteral("零外部依赖原生生成可编辑 Word (.docx)、矢量 PDF 与自包含 HTML"), this);
        hint->setObjectName(QStringLiteral("MutedHint"));
        auto* btnDocx = new QPushButton(QStringLiteral("导出 Word (.docx)…"), this);
        btnDocx->setObjectName(QStringLiteral("PrimaryBtn"));
        btnDocx->setMinimumWidth(156);
        auto* btnPdf = new QPushButton(QStringLiteral("导出 PDF (.pdf)…"), this);
        btnPdf->setMinimumWidth(142);
        auto* btnHtml = new QPushButton(QStringLiteral("导出 HTML (.html)…"), this);
        btnHtml->setMinimumWidth(148);
        auto* btnClose = new QPushButton(QStringLiteral("关闭"), this);
        btnClose->setMinimumWidth(78);

        botRow->addWidget(hint, 1);
        botRow->addWidget(btnDocx);
        botRow->addWidget(btnPdf);
        botRow->addWidget(btnHtml);
        botRow->addWidget(btnClose);
        root->addLayout(botRow);

        connect(m_templateNav, &QListWidget::currentRowChanged, this, [this](int row) {
            if (row < 0) return;
            const auto id = static_cast<MotionReportTemplateId>(m_templateNav->item(row)->data(Qt::UserRole).toInt());
            applyTemplatePreset(id);
        });
        connect(m_rightTabs, &QTabWidget::currentChanged, this, [this](int idx) {
            if (idx == 2)
                refreshLivePreview();
        });
        connect(btnClose, &QPushButton::clicked, this, &QDialog::reject);

        auto getDefaultDir = []() -> QString {
            QString d = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
            if (d.isEmpty() || !QFileInfo::exists(d))
                d = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();
            return d;
        };

        connect(btnDocx, &QPushButton::clicked, this, [this, getDefaultDir]() {
            const QString dst = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出 Word 仿真计算书"),
                QDir(getDefaultDir()).filePath(defaultFileStem() + QStringLiteral(".docx")),
                QStringLiteral("Word 文档 (*.docx)"));
            if (dst.isEmpty()) return;
            QString err;
            if (!exportTemplatedDocx(m_payload, collectOptions(), dst, &err))
            {
                MechMainWindow::mFramelessMessageBox::warning(this, QStringLiteral("导出 Word 失败"), err);
                return;
            }
            MechMainWindow::mFramelessMessageBox::information(
                this, QStringLiteral("Word 报告已导出"),
                QStringLiteral("可编辑 Word 计算书已生成：\n%1").arg(QDir::toNativeSeparators(dst)));
        });

        connect(btnPdf, &QPushButton::clicked, this, [this, getDefaultDir]() {
            const QString dst = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出 PDF 仿真计算书"),
                QDir(getDefaultDir()).filePath(defaultFileStem() + QStringLiteral(".pdf")),
                QStringLiteral("PDF 文档 (*.pdf)"));
            if (dst.isEmpty()) return;
            QString err;
            if (!exportTemplatedPdf(buildTemplatedHtml(m_payload, collectOptions()), dst, &err))
            {
                MechMainWindow::mFramelessMessageBox::warning(this, QStringLiteral("导出 PDF 失败"), err);
                return;
            }
            MechMainWindow::mFramelessMessageBox::information(
                this, QStringLiteral("PDF 报告已导出"),
                QStringLiteral("矢量 PDF 报告已生成：\n%1").arg(QDir::toNativeSeparators(dst)));
        });

        connect(btnHtml, &QPushButton::clicked, this, [this, getDefaultDir]() {
            const QString dst = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出 HTML 仿真报告"),
                QDir(getDefaultDir()).filePath(defaultFileStem() + QStringLiteral(".html")),
                QStringLiteral("HTML 网页报告 (*.html)"));
            if (dst.isEmpty()) return;
            QString err;
            if (!exportTemplatedHtml(buildTemplatedHtml(m_payload, collectOptions()), dst, &err))
            {
                MechMainWindow::mFramelessMessageBox::warning(this, QStringLiteral("导出 HTML 失败"), err);
                return;
            }
            MechMainWindow::mFramelessMessageBox::information(
                this, QStringLiteral("HTML 报告已导出"),
                QStringLiteral("自包含 HTML 报告已生成：\n%1").arg(QDir::toNativeSeparators(dst)));
        });

        m_templateNav->setCurrentRow(0);
    }

    QString MotionReportBuilderDialog::defaultFileStem() const
    {
        QString s = m_payload.scenarioName.trimmed().isEmpty()
            ? QStringLiteral("MxSim_Motion_Report")
            : (m_payload.scenarioName.trimmed() + QStringLiteral("_计算书"));
        for (QChar ch : QStringLiteral("\\/:*?\"<>|"))
            s.replace(ch, QLatin1Char('_'));
        return s;
    }

    void MotionReportBuilderDialog::applyTemplatePreset(MotionReportTemplateId id)
    {
        m_activeTemplate = id;
        const auto p = templatePreset(id);
        m_lblTitle->setText(p.name);
        m_lblBadge->setText(p.badge);
        m_lblDesc->setText(p.subtitle + QStringLiteral(" — ") + p.description);

        m_chkCover->setChecked(p.incCoverSignoff);
        m_chkKpi->setChecked(p.incKpiSummary);
        m_chkTopo->setChecked(p.incTopology);
        m_chkVp->setChecked(p.incViewportImage);
        m_chkCurve->setChecked(p.incCurveImage);
        m_chkStats->setChecked(p.incCurveStats);
        m_chkFft->setChecked(p.incFftNoise);
        m_chkTest->setChecked(p.incTestCompare);
        m_chkFlexDiag->setChecked(p.incFlexDiagnostics);
        m_chkConclusion->setChecked(p.incConclusion);

        if (p.english)
            m_edtTitle->setText(QStringLiteral("%1 — Multibody Dynamics Simulation Report").arg(
                m_payload.scenarioName.isEmpty() ? m_payload.modelName : m_payload.scenarioName));
        else
            m_edtTitle->setText(QStringLiteral("%1 — %2").arg(
                m_payload.scenarioName.isEmpty() ? m_payload.modelName : m_payload.scenarioName, p.name));

        if (m_rightTabs->currentIndex() == 2)
            refreshLivePreview();
    }

    MotionReportBuildOptions MotionReportBuilderDialog::collectOptions() const
    {
        MotionReportBuildOptions o;
        o.templateId = m_activeTemplate;
        o.reportTitle = m_edtTitle->text().trimmed();
        o.projectNumber = m_edtProjNo->text().trimmed();
        o.assemblyTag = m_edtAssemblyTag->text().trimmed();
        o.companyName = m_edtCompany->text().trimmed();
        o.docRevision = m_edtRev->text().trimmed();
        o.author = m_edtAuthor->text().trimmed();
        o.checker = m_edtChecker->text().trimmed();
        o.approver = m_edtApprover->text().trimmed();
        o.conclusionNote = m_edtConclusion->toPlainText().trimmed();
        o.incCoverSignoff = m_chkCover->isChecked();
        o.incKpiSummary = m_chkKpi->isChecked();
        o.incTopology = m_chkTopo->isChecked();
        o.incViewportImage = m_chkVp->isChecked();
        o.incCurveImage = m_chkCurve->isChecked();
        o.incCurveStats = m_chkStats->isChecked();
        o.incFftNoise = m_chkFft->isChecked();
        o.incTestCompare = m_chkTest->isChecked();
        o.incFlexDiagnostics = m_chkFlexDiag->isChecked();
        o.incConclusion = m_chkConclusion->isChecked();
        return o;
    }

    void MotionReportBuilderDialog::refreshLivePreview()
    {
        if (m_previewBrowser)
            m_previewBrowser->setHtml(buildTemplatedHtml(m_payload, collectOptions()));
    }

    QString MotionReportBuilderDialog::buildTemplatedHtml(const AnalysisReportPayload& payload,
                                                          const MotionReportBuildOptions& opts)
    {
        const bool en = templatePreset(opts.templateId).english;
        const QString title = opts.reportTitle.isEmpty()
            ? (en ? QStringLiteral("MxSim.Motion Simulation Report") : QStringLiteral("MxSim.Motion 多体系统动力学仿真计算书"))
            : opts.reportTitle;
        const QString genTime = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));

        QString h;
        h += QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>"
                            "body{font-family:'Microsoft YaHei',sans-serif;color:#10243b;margin:18px;font-size:12px;line-height:1.55;}"
                            "h1{font-size:20px;color:#0b3d91;border-bottom:2px solid #1677ff;padding-bottom:6px;margin-bottom:10px;}"
                            "h2{font-size:14px;color:#0b57c4;border-left:4px solid #1677ff;padding-left:8px;margin-top:16px;}"
                            "table{border-collapse:collapse;width:100%;margin:8px 0;font-size:11px;}"
                            "th,td{border:1px solid #c3d4e5;padding:5px 8px;text-align:left;}"
                            "th{background:#eef4fa;color:#0b3d91;}"
                            ".kpi{display:inline-block;background:#f4f8fd;border:1px solid #c3d4e5;border-radius:6px;padding:6px 12px;margin:4px 6px 4px 0;}"
                            ".imgbox{text-align:center;margin:10px 0;} .imgbox img{max-width:100%;border:1px solid #d5e2f0;border-radius:4px;}"
                            ".cap{color:#526c88;font-size:11px;margin-top:4px;}"
                            "</style></head><body>");

        h += QStringLiteral("<h1>%1</h1>").arg(title.toHtmlEscaped());

        if (opts.incCoverSignoff)
        {
            h += QStringLiteral("<table><tr><th>%1</th><td>%2</td><th>%3</th><td>%4</td></tr>"
                                "<tr><th>%5</th><td>%6</td><th>%7</th><td>%8</td></tr>"
                                "<tr><th>%9</th><td>%10</td><th>%11</th><td>%12 / %13 / %14</td></tr></table>")
                     .arg(en ? QStringLiteral("Project No.") : QStringLiteral("项目编号"), opts.projectNumber.toHtmlEscaped())
                     .arg(en ? QStringLiteral("Revision") : QStringLiteral("文档版本"), opts.docRevision.toHtmlEscaped())
                     .arg(en ? QStringLiteral("Assembly") : QStringLiteral("模型 / 机构"), opts.assemblyTag.toHtmlEscaped())
                     .arg(en ? QStringLiteral("Organization") : QStringLiteral("编制单位"), opts.companyName.toHtmlEscaped())
                     .arg(en ? QStringLiteral("Generated") : QStringLiteral("生成时间"), genTime)
                     .arg(en ? QStringLiteral("Author / Checker / Approver") : QStringLiteral("编制 / 校核 / 审核"),
                          opts.author.toHtmlEscaped(),
                          opts.checker.isEmpty() ? QStringLiteral("—") : opts.checker.toHtmlEscaped(),
                          opts.approver.isEmpty() ? QStringLiteral("—") : opts.approver.toHtmlEscaped());
        }

        if (opts.incKpiSummary)
        {
            h += QStringLiteral("<h2>%1</h2>").arg(en ? QStringLiteral("1. Simulation Overview") : QStringLiteral("1. 仿真工况与核心指标"));
            h += QStringLiteral("<div class='kpi'><b>%1:</b> %2</div>").arg(en ? QStringLiteral("Scenario") : QStringLiteral("求解方案"), payload.scenarioName.toHtmlEscaped());
            h += QStringLiteral("<div class='kpi'><b>%1:</b> %2</div>").arg(en ? QStringLiteral("Analysis") : QStringLiteral("分析类型"), payload.analysisTypeLabel.toHtmlEscaped());
            h += QStringLiteral("<div class='kpi'><b>%1:</b> %2 s / dt=%3 s</div>").arg(en ? QStringLiteral("Time") : QStringLiteral("时长/步长")).arg(payload.totalTimeSec, 0, 'g', 5).arg(payload.stepSizeSec, 0, 'g', 4);
            h += QStringLiteral("<div class='kpi'><b>%1:</b> %2</div>").arg(en ? QStringLiteral("Frames") : QStringLiteral("输出帧数")).arg(payload.frameCount);
        }

        if (opts.incTopology && !payload.topologySummary.isEmpty())
        {
            h += QStringLiteral("<h2>%1</h2><table><tr><th>%2</th><th>%3</th></tr>")
                     .arg(en ? QStringLiteral("2. Model Topology") : QStringLiteral("2. 多体模型拓扑概况"),
                          en ? QStringLiteral("Item") : QStringLiteral("对象类别"),
                          en ? QStringLiteral("Details") : QStringLiteral("统计明细"));
            for (const auto& kv : payload.topologySummary)
                h += QStringLiteral("<tr><td>%1</td><td>%2</td></tr>").arg(kv.first.toHtmlEscaped(), kv.second.toHtmlEscaped());
            h += QStringLiteral("</table>");
        }

        if (opts.incViewportImage && !payload.viewportSnapshot.isNull())
        {
            const QString uri = imageToDataUri(payload.viewportSnapshot, 900);
            if (!uri.isEmpty())
                h += QStringLiteral("<div class='imgbox'><img src='%1'/><div class='cap'>%2</div></div>")
                         .arg(uri, en ? QStringLiteral("Fig.1 3D Mechanism Viewport Snapshot") : QStringLiteral("图 1 三维机构与云图视口快照"));
        }

        if (opts.incCurveImage && !payload.curveChartImage.isNull())
        {
            const QString uri = imageToDataUri(payload.curveChartImage, 900);
            if (!uri.isEmpty())
                h += QStringLiteral("<div class='imgbox'><img src='%1'/><div class='cap'>%2</div></div>")
                         .arg(uri, en ? QStringLiteral("Fig.2 Key Time-History Response Curves") : QStringLiteral("图 2 关键物理量时程响应曲线"));
        }

        if (opts.incCurveStats && !payload.curveStats.isEmpty())
        {
            h += QStringLiteral("<h2>%1</h2><table><tr><th>%2</th><th>Min</th><th>Max</th><th>Mean</th><th>RMS</th><th>Pk-Pk</th></tr>")
                     .arg(en ? QStringLiteral("3. Curve Statistics") : QStringLiteral("3. 曲线统计特征表"),
                          en ? QStringLiteral("Channel") : QStringLiteral("曲线名称"));
            for (const auto& st : payload.curveStats)
            {
                h += QStringLiteral("<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5</td><td>%6</td></tr>")
                         .arg(st.seriesTitle.toHtmlEscaped())
                         .arg(st.minVal, 0, 'g', 5).arg(st.maxVal, 0, 'g', 5)
                         .arg(st.meanVal, 0, 'g', 5).arg(st.rmsVal, 0, 'g', 5)
                         .arg(st.peakToPeak, 0, 'g', 5);
            }
            h += QStringLiteral("</table>");
        }

        if (opts.incFftNoise && payload.fftResult.valid)
        {
            h += QStringLiteral("<h2>%1</h2><p>%2</p>")
                     .arg(en ? QStringLiteral("4. Transient FFT & Vibro-Acoustics") : QStringLiteral("4. 瞬态 FFT 频谱与振动噪声评估"),
                          payload.fftResult.summaryLine().toHtmlEscaped());
            if (!payload.spectrumChartImage.isNull())
            {
                const QString uri = imageToDataUri(payload.spectrumChartImage, 900);
                if (!uri.isEmpty())
                    h += QStringLiteral("<div class='imgbox'><img src='%1'/><div class='cap'>%2</div></div>")
                             .arg(uri, en ? QStringLiteral("Fig.3 FFT Frequency Spectrum") : QStringLiteral("图 3 瞬态响应 FFT 频谱图"));
            }
        }

        if (opts.incTestCompare && payload.testComparison.valid)
        {
            h += QStringLiteral("<h2>%1</h2><p>%2</p>")
                     .arg(en ? QStringLiteral("5. Test Data Correlation") : QStringLiteral("5. 试验数据对齐误差评估"),
                          payload.testComparison.summaryLine().toHtmlEscaped());
        }

        if (opts.incFlexDiagnostics && (!payload.flexHotspotSummary.isEmpty() || !payload.solverDiagnostics.isEmpty()))
        {
            h += QStringLiteral("<h2>%1</h2>").arg(en ? QStringLiteral("6. Flex Stress & Solver Diagnostics") : QStringLiteral("6. 柔性体热点与求解诊断"));
            if (!payload.flexHotspotSummary.isEmpty())
                h += QStringLiteral("<p>%1</p>").arg(payload.flexHotspotSummary.toHtmlEscaped());
            if (!payload.solverDiagnostics.isEmpty())
                h += QStringLiteral("<p style='color:#475569;'>%1</p>").arg(payload.solverDiagnostics.toHtmlEscaped());
        }

        if (opts.incConclusion && !opts.conclusionNote.isEmpty())
        {
            h += QStringLiteral("<h2>%1</h2><p>%2</p>")
                     .arg(en ? QStringLiteral("7. Engineering Conclusion") : QStringLiteral("7. 工程结论与签审说明"),
                          opts.conclusionNote.toHtmlEscaped());
        }

        h += QStringLiteral("</body></html>");
        return h;
    }

    bool MotionReportBuilderDialog::exportTemplatedDocx(const AnalysisReportPayload& payload,
                                                        const MotionReportBuildOptions& opts,
                                                        const QString& docxPath,
                                                        QString* outError)
    {
        const bool en = templatePreset(opts.templateId).english;
        const QString title = opts.reportTitle.isEmpty()
            ? (en ? QStringLiteral("MxSim.Motion Simulation Report") : QStringLiteral("MxSim.Motion 多体系统动力学仿真计算书"))
            : opts.reportTitle;
        const QString genTime = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));

        QVector<QPair<QString, QByteArray>> mediaFiles;
        QString relXml = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");

        auto registerImage = [&](const QImage& img, const QString& cap) -> QString {
            if (img.isNull())
                return {};
            const QByteArray png = imageToPngBytes(img, 1280);
            if (png.isEmpty())
                return {};
            const int idx = mediaFiles.size() + 1;
            const QString relId = QStringLiteral("rIdImg%1").arg(idx);
            const QString target = QStringLiteral("media/image%1.png").arg(idx);
            mediaFiles.push_back({QStringLiteral("word/") + target, png});
            relXml += QStringLiteral(
                "<Relationship Id=\"%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"%2\"/>")
                .arg(relId, target);
            return docxImageParagraph(relId, idx, img.width(), img.height(), cap);
        };

        QString body;
        body += docxParagraph(title, true, 36, QStringLiteral("0B3D91"), 160);
        body += docxParagraph(
            QStringLiteral("MxSim.Motion V1.0  |  %1").arg(genTime),
            false, 19, QStringLiteral("526C88"), 160);

        if (opts.incCoverSignoff)
        {
            QVector<QStringList> metaRows = {
                {en ? QStringLiteral("Project No.") : QStringLiteral("项目编号"), opts.projectNumber,
                 en ? QStringLiteral("Revision") : QStringLiteral("文档版本"), opts.docRevision},
                {en ? QStringLiteral("Model / Assembly") : QStringLiteral("模型 / 机构"), opts.assemblyTag,
                 en ? QStringLiteral("Organization") : QStringLiteral("编制单位"), opts.companyName},
                {en ? QStringLiteral("Author") : QStringLiteral("编制"), opts.author,
                 en ? QStringLiteral("Checker / Approver") : QStringLiteral("校核 / 审核"),
                 QStringLiteral("%1 / %2").arg(opts.checker.isEmpty() ? QStringLiteral("—") : opts.checker,
                                               opts.approver.isEmpty() ? QStringLiteral("—") : opts.approver)}
            };
            body += docxTable({}, metaRows);
        }

        if (opts.incKpiSummary)
        {
            body += docxHeading(en ? QStringLiteral("1. Simulation Overview") : QStringLiteral("1. 仿真工况与核心指标"), 1);
            QVector<QStringList> kpiRows = {
                {en ? QStringLiteral("Scenario") : QStringLiteral("求解方案"), payload.scenarioName,
                 en ? QStringLiteral("Analysis Type") : QStringLiteral("分析类型"), payload.analysisTypeLabel},
                {en ? QStringLiteral("Duration / Step") : QStringLiteral("仿真时长 / 步长"),
                 QStringLiteral("%1 s / %2 s").arg(payload.totalTimeSec, 0, 'g', 5).arg(payload.stepSizeSec, 0, 'g', 4),
                 en ? QStringLiteral("Frames") : QStringLiteral("输出帧数"), QString::number(payload.frameCount)}
            };
            body += docxTable({}, kpiRows);
        }

        if (opts.incTopology && !payload.topologySummary.isEmpty())
        {
            body += docxHeading(en ? QStringLiteral("2. Model Topology") : QStringLiteral("2. 多体模型拓扑概况"), 1);
            QVector<QStringList> rows;
            for (const auto& kv : payload.topologySummary)
                rows.push_back({kv.first, kv.second});
            body += docxTable({en ? QStringLiteral("Category") : QStringLiteral("对象类别"),
                               en ? QStringLiteral("Summary") : QStringLiteral("统计明细")}, rows);
        }

        if (opts.incViewportImage && !payload.viewportSnapshot.isNull())
            body += registerImage(payload.viewportSnapshot, en ? QStringLiteral("Fig.1 3D Mechanism Viewport Snapshot") : QStringLiteral("图 1 三维机构与云图视口快照"));

        if (opts.incCurveImage && !payload.curveChartImage.isNull())
            body += registerImage(payload.curveChartImage, en ? QStringLiteral("Fig.2 Key Time-History Response Curves") : QStringLiteral("图 2 关键物理量时程响应曲线"));

        if (opts.incCurveStats && !payload.curveStats.isEmpty())
        {
            body += docxHeading(en ? QStringLiteral("3. Curve Statistical Summary") : QStringLiteral("3. 曲线统计特征表"), 1);
            QVector<QStringList> rows;
            for (const auto& st : payload.curveStats)
            {
                rows.push_back({
                    st.seriesTitle,
                    QString::number(st.minVal, 'g', 5),
                    QString::number(st.maxVal, 'g', 5),
                    QString::number(st.meanVal, 'g', 5),
                    QString::number(st.rmsVal, 'g', 5),
                    QString::number(st.peakToPeak, 'g', 5)
                });
            }
            body += docxTable({en ? QStringLiteral("Channel") : QStringLiteral("曲线名称"),
                               QStringLiteral("Min"), QStringLiteral("Max"), QStringLiteral("Mean"),
                               QStringLiteral("RMS"), QStringLiteral("Pk-Pk")}, rows);
        }

        if (opts.incFftNoise && payload.fftResult.valid)
        {
            body += docxHeading(en ? QStringLiteral("4. Transient FFT & Vibro-Acoustics") : QStringLiteral("4. 瞬态 FFT 频谱与振动噪声评估"), 1);
            body += docxParagraph(payload.fftResult.summaryLine());
            if (!payload.spectrumChartImage.isNull())
                body += registerImage(payload.spectrumChartImage, en ? QStringLiteral("Fig.3 FFT Frequency Spectrum") : QStringLiteral("图 3 瞬态响应 FFT 频谱图"));
        }

        if (opts.incTestCompare && payload.testComparison.valid)
        {
            body += docxHeading(en ? QStringLiteral("5. Test Data Correlation") : QStringLiteral("5. 试验数据对齐误差评估"), 1);
            body += docxParagraph(payload.testComparison.summaryLine());
        }

        if (opts.incFlexDiagnostics && (!payload.flexHotspotSummary.isEmpty() || !payload.solverDiagnostics.isEmpty()))
        {
            body += docxHeading(en ? QStringLiteral("6. Flex Stress & Solver Diagnostics") : QStringLiteral("6. 柔性体热点与求解诊断"), 1);
            if (!payload.flexHotspotSummary.isEmpty())
                body += docxParagraph(payload.flexHotspotSummary);
            if (!payload.solverDiagnostics.isEmpty())
                body += docxParagraph(payload.solverDiagnostics, false, 19, QStringLiteral("475569"));
        }

        if (opts.incConclusion && !opts.conclusionNote.isEmpty())
        {
            body += docxHeading(en ? QStringLiteral("7. Engineering Conclusion") : QStringLiteral("7. 工程结论与签审说明"), 1);
            body += docxParagraph(opts.conclusionNote);
        }

        relXml += QStringLiteral("</Relationships>");

        const QString docXml = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
            "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
            "<w:body>%1"
            "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
            "<w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"720\" w:footer=\"720\" w:gutter=\"0\"/>"
            "</w:sectPr></w:body></w:document>").arg(body);

        const QByteArray contentTypes = QByteArray(
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
            "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
            "<Default Extension=\"png\" ContentType=\"image/png\"/>"
            "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
            "</Types>");

        const QByteArray rootRels = QByteArray(
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
            "</Relationships>");

        QVector<QPair<QString, QByteArray>> zipEntries;
        zipEntries.push_back({QStringLiteral("[Content_Types].xml"), contentTypes});
        zipEntries.push_back({QStringLiteral("_rels/.rels"), rootRels});
        zipEntries.push_back({QStringLiteral("word/document.xml"), docXml.toUtf8()});
        zipEntries.push_back({QStringLiteral("word/_rels/document.xml.rels"), relXml.toUtf8()});
        for (const auto& mf : mediaFiles)
            zipEntries.push_back(mf);

        return writeMinimalZipArchive(docxPath, zipEntries, outError);
    }

    bool MotionReportBuilderDialog::exportTemplatedPdf(const QString& html,
                                                       const QString& pdfPath,
                                                       QString* outError)
    {
        QDir().mkpath(QFileInfo(pdfPath).absolutePath());
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(pdfPath);
        printer.setPageSize(QPageSize(QPageSize::A4));
        printer.setPageMargins(QMarginsF(14.0, 14.0, 14.0, 14.0), QPageLayout::Millimeter);
        QTextDocument doc;
        doc.setHtml(html);
        doc.print(&printer);
        if (!QFileInfo::exists(pdfPath) || QFileInfo(pdfPath).size() < 256)
        {
            if (outError)
                *outError = QStringLiteral("PDF 导出失败：%1").arg(pdfPath);
            return false;
        }
        return true;
    }

    bool MotionReportBuilderDialog::exportTemplatedHtml(const QString& html,
                                                        const QString& htmlPath,
                                                        QString* outError)
    {
        QDir().mkpath(QFileInfo(htmlPath).absolutePath());
        QSaveFile sf(htmlPath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate) || sf.write(html.toUtf8()) < 0 || !sf.commit())
        {
            if (outError)
                *outError = QStringLiteral("HTML 导出失败：%1").arg(htmlPath);
            return false;
        }
        return true;
    }
} // namespace MxMotionExt
