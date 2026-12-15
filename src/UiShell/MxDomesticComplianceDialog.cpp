#include "UiShell/MxDomesticComplianceDialog.h"

#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"

#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace MxUi
{
    using MxFoundation::MxDomesticCompliance;
    using MxFunctions::UiMetrics;
    using MxFunctions::UiPalette;

    MxDomesticComplianceDialog::MxDomesticComplianceDialog(const QString& activeGraphicsBackend,
                                                           QWidget* parent)
        : MechMainWindow::mFramelessDialog(parent)
        , m_graphicsBackend(activeGraphicsBackend)
    {
        setObjectName(QStringLiteral("mxDomesticComplianceDialog"));
        setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);
        setWindowTitle(QStringLiteral("国产化适配与合规审查"));
        resize(920, 620);
        setMinimumSize(820, 520);

        const QString fontFam = UiMetrics::uiFontFamily();
        const int bodyPx = std::max(12, UiMetrics::bodyFontSize());
        const int ctrlH  = std::max(28, UiMetrics::controlHeight());
        const int rad    = UiMetrics::zoneRadius();

        auto* content = new QWidget(this);
        content->setObjectName(QStringLiteral("mxDomContent"));
        content->setStyleSheet(QStringLiteral(
            "QWidget#mxDomContent { background-color:%1; color:%2; font-family:'%3'; font-size:%4px; }"
            "QFrame#mxDomHeaderCard { background-color:%5; border:1px solid %6; border-radius:%7px; }"
            "QLabel { font-family:'%3'; font-size:%4px; color:%2; background:transparent; border:none; }"
            "QTableWidget, QListWidget { font-family:'%3'; font-size:%4px; background-color:%1; color:%2; border:1px solid %6; gridline-color:%6; }"
            "QHeaderView::section { font-family:'%3'; font-size:%4px; font-weight:600; background-color:%5; color:%2; border:none; border-right:1px solid %6; border-bottom:1px solid %6; padding:4px 8px; }"
            "QTabWidget::pane { border:1px solid %6; border-radius:%7px; background-color:%5; top:-1px; }"
            "QTabBar::tab { font-family:'%3'; font-size:%4px; height:%8px; padding:0 16px; background-color:%1; color:%2; border:1px solid %6; margin-right:2px; }"
            "QTabBar::tab:selected { background-color:%5; color:%9; font-weight:600; border-bottom-color:%5; }"
            "QPushButton { width:88px; min-width:88px; font-family:'%3'; font-size:%4px; min-height:%8px; padding:0 12px; background-color:%5; color:%2; border:1px solid %6; border-radius:%7px; }"
            "QPushButton:hover { border-color:%9; background-color:%10; }"
            "QPushButton#mxDomExportJsonBtn { width:136px; min-width:136px; padding:0 14px; }"
            "QPushButton#mxDomPrimaryBtn { width:112px; min-width:112px; padding:0 14px; background-color:%9; color:#FFFFFF; border:1px solid %9; font-weight:600; }")
            .arg(UiPalette::surfaceHex(),
                 UiPalette::textHex(),
                 fontFam)
            .arg(bodyPx)
            .arg(UiPalette::panelHex(),
                 UiPalette::borderHex())
            .arg(rad)
            .arg(ctrlH)
            .arg(UiPalette::primaryHex(),
                 UiPalette::hoverHex()));
        setContentWidget(content);

        auto* rootVl = new QVBoxLayout(content);
        rootVl->setContentsMargins(16, 14, 16, 14);
        rootVl->setSpacing(12);

        auto* hdrCard = new QFrame(content);
        hdrCard->setObjectName(QStringLiteral("mxDomHeaderCard"));
        auto* hdrRow = new QHBoxLayout(hdrCard);
        hdrRow->setContentsMargins(14, 10, 14, 10);
        hdrRow->setSpacing(12);

        m_lblEnvSummary = new QLabel(hdrCard);
        m_lblEnvSummary->setWordWrap(true);
        m_lblVerdict = new QLabel(hdrCard);
        m_lblVerdict->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        hdrRow->addWidget(m_lblEnvSummary, 1);
        hdrRow->addWidget(m_lblVerdict);
        rootVl->addWidget(hdrCard);

        auto* tabs = new QTabWidget(content);

        // 页签 1：国产化运行环境与合规核查项
        m_checkTable = new QTableWidget(0, 4, tabs);
        m_checkTable->setHorizontalHeaderLabels({
            QStringLiteral("审查维度"),
            QStringLiteral("核查项目"),
            QStringLiteral("结论"),
            QStringLiteral("核查依据与状态")
        });
        m_checkTable->verticalHeader()->setVisible(false);
        m_checkTable->setWordWrap(true);
        m_checkTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_checkTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_checkTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_checkTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_checkTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_checkTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        tabs->addTab(m_checkTable, QStringLiteral("合规审查明细"));

        // 页签 2：自研与开源组件 SBOM 血统清单
        m_sbomTable = new QTableWidget(0, 5, tabs);
        m_sbomTable->setHorizontalHeaderLabels({
            QStringLiteral("组件名称"),
            QStringLiteral("版本"),
            QStringLiteral("集成方式"),
            QStringLiteral("许可证与产权"),
            QStringLiteral("自主可控合规说明")
        });
        m_sbomTable->verticalHeader()->setVisible(false);
        m_sbomTable->setWordWrap(true);
        m_sbomTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_sbomTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_sbomTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_sbomTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_sbomTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_sbomTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_sbomTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
        tabs->addTab(m_sbomTable, QStringLiteral("软件物料清单 SBOM"));

        // 页签 3：国产三维 CAD 兼容矩阵
        auto* cadList = new QListWidget(tabs);
        cadList->setObjectName(QStringLiteral("mxDomCadCompatList"));
        tabs->addTab(cadList, QStringLiteral("国产CAD兼容矩阵"));

        rootVl->addWidget(tabs, 1);

        auto* bottomRow = new QHBoxLayout();
        bottomRow->setSpacing(8);
        m_lblExportStatus = new QLabel(content);
        auto* btnReaudit = new QPushButton(QStringLiteral("重新核查"), content);
        btnReaudit->setToolTip(QStringLiteral("重新扫描当前操作系统环境与运行目录组件并刷新合规报告"));
        auto* btnExportMd = new QPushButton(QStringLiteral("导出审查报告"), content);
        btnExportMd->setObjectName(QStringLiteral("mxDomPrimaryBtn"));
        btnExportMd->setMinimumWidth(124);
        btnExportMd->setToolTip(QStringLiteral("导出正式国产化适配与自主可控合规审查报告文件"));
        auto* btnExportJson = new QPushButton(QStringLiteral("导出 SBOM JSON"), content);
        btnExportJson->setObjectName(QStringLiteral("mxDomExportJsonBtn"));
        btnExportJson->setMinimumWidth(164);
        btnExportJson->setToolTip(QStringLiteral("导出结构化软件物料清单与许可证合规审计 JSON 数据"));
        auto* btnClose = new QPushButton(QStringLiteral("关闭"), content);
        btnClose->setToolTip(QStringLiteral("关闭国产化适配与合规审查窗口"));

        bottomRow->addWidget(m_lblExportStatus, 1);
        bottomRow->addWidget(btnReaudit);
        bottomRow->addWidget(btnExportJson);
        bottomRow->addWidget(btnExportMd);
        bottomRow->addWidget(btnClose);
        rootVl->addLayout(bottomRow);

        connect(btnReaudit, &QPushButton::clicked, this, [this] { runAuditNow(); });
        connect(btnExportMd, &QPushButton::clicked, this, [this] {
            const QString path = QFileDialog::getSaveFileName(
                this,
                QStringLiteral("导出国产化合规审查报告"),
                QStringLiteral("MxMotion_国产化适配与自主可控审查报告.md"),
                QStringLiteral("Markdown 报告 (*.md);;全部文件 (*.*)"));
            if (path.isEmpty())
                return;
            QString err;
            if (MxDomesticCompliance::exportReportToFile(m_report, path, &err))
                m_lblExportStatus->setText(QStringLiteral("已导出审查报告：%1").arg(path));
            else
                m_lblExportStatus->setText(err);
        });
        connect(btnExportJson, &QPushButton::clicked, this, [this] {
            const QString path = QFileDialog::getSaveFileName(
                this,
                QStringLiteral("导出软件物料清单 SBOM"),
                QStringLiteral("MxMotion_SBOM_Audit.json"),
                QStringLiteral("JSON 文件 (*.json);;全部文件 (*.*)"));
            if (path.isEmpty())
                return;
            QString err;
            if (MxDomesticCompliance::exportReportToFile(m_report, path, &err))
                m_lblExportStatus->setText(QStringLiteral("已导出 SBOM 清单：%1").arg(path));
            else
                m_lblExportStatus->setText(err);
        });
        connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);

        runAuditNow();
        for (const QString& cadLine : m_report.supportedDomesticCadSystems)
            cadList->addItem(cadLine);
    }

    void MxDomesticComplianceDialog::runAuditNow()
    {
        m_report = MxDomesticCompliance::runFullAudit(m_graphicsBackend);

        m_lblEnvSummary->setText(QStringLiteral("操作系统：%1 · %2   |   硬件架构：%3   |   字库：%5\n图形后端：%4")
            .arg(m_report.osDistribution,
                 m_report.kernelVersion,
                 m_report.cpuArchitecture,
                 m_report.graphicsBackend,
                 m_report.uiFontFamily));

        m_lblVerdict->setText(m_report.allPassed
            ? QStringLiteral("审查通过 · %1/%1 项达标").arg(m_report.passedCount)
            : QStringLiteral("待整改 · 未通过 %1 项").arg(m_report.failedCount));
        m_lblVerdict->setStyleSheet(QStringLiteral("font-weight:600; color:%1;")
            .arg(m_report.allPassed ? QStringLiteral("#10B981") : UiPalette::errorHex()));

        m_checkTable->setRowCount(m_report.checks.size());
        for (int r = 0; r < m_report.checks.size(); ++r)
        {
            const auto& c = m_report.checks[r];
            m_checkTable->setItem(r, 0, new QTableWidgetItem(c.category));
            m_checkTable->setItem(r, 1, new QTableWidgetItem(c.itemName));
            auto* stItem = new QTableWidgetItem(c.statusText);
            stItem->setForeground(c.passed ? QColor(16, 185, 129) : UiPalette::error());
            m_checkTable->setItem(r, 2, stItem);
            m_checkTable->setItem(r, 3, new QTableWidgetItem(c.detail));
        }

        m_sbomTable->setRowCount(m_report.sbomEntries.size());
        for (int r = 0; r < m_report.sbomEntries.size(); ++r)
        {
            const auto& s = m_report.sbomEntries[r];
            m_sbomTable->setItem(r, 0, new QTableWidgetItem(s.name));
            m_sbomTable->setItem(r, 1, new QTableWidgetItem(s.version));
            m_sbomTable->setItem(r, 2, new QTableWidgetItem(s.linkage));
            m_sbomTable->setItem(r, 3, new QTableWidgetItem(s.licenseSpdx));
            m_sbomTable->setItem(r, 4, new QTableWidgetItem(s.complianceNote));
        }
        m_checkTable->resizeRowsToContents();
        m_sbomTable->resizeRowsToContents();
        m_lblExportStatus->setText(QStringLiteral("已完成运行期自研血统与开源组件 SBOM 合规核查"));
    }
} // namespace MxUi
