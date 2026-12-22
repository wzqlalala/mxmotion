#pragma once
#pragma execution_character_set("utf-8")

#include "ThemeManager.h"
#include "MotionCurveTable.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mCalcLineEdit.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include "motion/functions/Function_Expr.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <functional>

namespace MxMotionExt
{
    inline QWidget* motionDialogParent(QWidget* candidate = nullptr)
    {
        if (candidate)
            return candidate->window();
        return qApp ? qApp->activeWindow() : nullptr;
    }

    // 支持数值及数学表达式（如 100/2, 2*pi, sqrt(2)）统一求值
    inline bool evalMotionCalcText(const QString& rawText, double& out, bool positiveOnly = false)
    {
        const QString trimmed = rawText.trimmed();
        if (trimmed.isEmpty())
            return false;

        bool ok = false;
        double v = trimmed.toDouble(&ok);
        if (!ok)
        {
            motion::MotionFunction_Expr expr(trimmed.toStdString());
            if (!expr.IsValid())
                return false;
            try
            {
                v = expr.Evaluate(0.0, 0.0, 0.0);
            }
            catch (...)
            {
                return false;
            }
        }
        if (!std::isfinite(v))
            return false;
        if (positiveOnly && !(v > 0.0))
            return false;
        out = v;
        return true;
    }

    inline bool evalMotionCalcEdit(QLineEdit* edit, double& out, bool positiveOnly = false)
    {
        if (!edit)
            return false;
        if (!evalMotionCalcText(edit->text(), out, positiveOnly))
            return false;
        bool directOk = false;
        edit->text().trimmed().toDouble(&directOk);
        if (!directOk)
        {
            const QString formatted = QString::number(out, 'g', 12);
            if (auto* calc = qobject_cast<MxFunctions::mCalcLineEdit*>(edit))
                calc->setExpression(formatted);
            else
                edit->setText(formatted);
        }
        return true;
    }

    inline double evalMotionCalcOrDefault(QLineEdit* edit, double fallback = 0.0)
    {
        double v = fallback;
        return evalMotionCalcEdit(edit, v, false) ? v : fallback;
    }

    inline void makeComboCompactShrinkable(QComboBox* cmb, int minChars = 4)
    {
        if (!cmb)
            return;
        // 保留 Qt 默认尺寸策略，使弹出列表的行距与实际行高一致。
        cmb->setMinimumContentsLength(std::max(1, minChars));
        cmb->setMinimumWidth(56);
    }

    inline void styleMotionPrimaryButton(QPushButton* btn, bool sizeToText = false)
    {
        if (!btn)
            return;
        const int h = MxFunctions::UiMetrics::controlHeight();
        const int r = MxFunctions::UiMetrics::zoneRadius();
        const int pad = std::max(6, MxFunctions::UiMetrics::pushbuttonInner());
        btn->setMinimumHeight(h);
        if (sizeToText)
            btn->setMinimumWidth(std::max(68, btn->fontMetrics().horizontalAdvance(btn->text()) + 2 * pad + 12));
        btn->setProperty("mxBtnNoTheme", true);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: %1; color: %2; border: 1px solid %1; "
            "border-radius: %3px; padding: 0px %4px; min-height: %5px; max-height: %5px; }"
            "QPushButton:hover { background-color: %6; border-color: %6; }"
            "QPushButton:disabled { background-color: %7; color: %8; border-color: %9; }")
            .arg(MxFunctions::UiPalette::actionHex(),
                 MxFunctions::UiPalette::onActionHex())
            .arg(r)
            .arg(pad)
            // 样式表中的高度为内容高度，上下各有 1 px 边框。与同一行的普通按钮等高。
            .arg(std::max(1,h-2))
            .arg(MxFunctions::UiPalette::actionHoverHex(),
                 MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::disabledHex(),
                 MxFunctions::UiPalette::borderHex()));
    }

    inline void styleMotionSecondaryButton(QPushButton* btn, bool sizeToText = false)
    {
        if (!btn)
            return;
        const int h = MxFunctions::UiMetrics::controlHeight();
        const int r = MxFunctions::UiMetrics::zoneRadius();
        const int pad = std::max(6, MxFunctions::UiMetrics::pushbuttonInner());
        btn->setMinimumHeight(h);
        if (sizeToText)
            btn->setMinimumWidth(std::max(68, btn->fontMetrics().horizontalAdvance(btn->text()) + 2 * pad + 12));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: %1; color: %2; border: 1px solid %3; "
            "border-radius: %4px; padding: 0px %5px; min-height: %6px; max-height: %6px; }"
            "QPushButton:hover { background-color: %7; border-color: %8; }"
            "QPushButton:disabled { color: %9; border-color: %3; }")
            .arg(MxFunctions::UiPalette::surfaceHex(),
                 MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::borderHex())
            .arg(r)
            .arg(pad)
            // 样式表中的高度为内容高度，上下各有 1 px 边框。与同一行的普通按钮等高。
            .arg(std::max(1,h-2))
            .arg(MxFunctions::UiPalette::hoverHex(),
                 MxFunctions::UiPalette::focusHex(),
                 MxFunctions::UiPalette::disabledHex()));
    }

    inline void localizeDialogButtonBox(QDialogButtonBox* box)
    {
        if (!box)
            return;
        if (auto* okBtn = box->button(QDialogButtonBox::Ok))
        {
            okBtn->setText(QStringLiteral("确定"));
            styleMotionPrimaryButton(okBtn, true);
        }
        if (auto* cancelBtn = box->button(QDialogButtonBox::Cancel))
        {
            cancelBtn->setText(QStringLiteral("取消"));
            styleMotionSecondaryButton(cancelBtn, true);
        }
        if (auto* closeBtn = box->button(QDialogButtonBox::Close))
        {
            closeBtn->setText(QStringLiteral("关闭"));
            styleMotionSecondaryButton(closeBtn, true);
        }
    }

    namespace Detail
    {
        class TableClipboardFilter final : public QObject
        {
        public:
            TableClipboardFilter(QTableWidget* table, std::function<void()> onMutated)
                : QObject(table), m_table(table), m_onMutated(std::move(onMutated))
            {
            }

            static int pasteFromText(QTableWidget* table, const QString& text, const std::function<void()>& onMutated)
            {
                if (!table || text.trimmed().isEmpty())
                    return 0;

                if(table->property("mxTypedCurve").toBool()) {
                    QString error;
                    const int n=importCurveText(table,text,false,error);
                    if(!error.isEmpty()) MechMainWindow::mFramelessMessageBox::warning(motionDialogParent(table),"粘贴曲线",error);
                    if(n>0 && onMutated) onMutated();
                    return n>0?n:-1;
                }
                const QStringList rawLines = text.split(QRegularExpression(QStringLiteral("[\r\n]+")), QString::SkipEmptyParts);
                QVector<QVector<double>> parsedRows;
                parsedRows.reserve(rawLines.size());
                for (const QString& line : rawLines)
                {
                    const QString trimmed = line.trimmed();
                    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')) || trimmed.startsWith(QLatin1Char('$')))
                        continue;
                    const QStringList cols = trimmed.split(QRegularExpression(QStringLiteral("[\t,;\\s]+")), QString::SkipEmptyParts);
                    if (cols.size() < 2)
                        continue;
                    double x = 0.0, y = 0.0;
                    if (!evalMotionCalcText(cols[0], x) || !evalMotionCalcText(cols[1], y))
                        continue; // 自动跳过表头文字行
                    parsedRows.push_back({x, y});
                }
                if (parsedRows.isEmpty())
                    return 0;

                int startRow = table->currentRow();
                if (startRow < 0)
                    startRow = table->rowCount();

                const bool prevBlocked = table->blockSignals(true);
                while (table->rowCount() < startRow + parsedRows.size())
                    table->insertRow(table->rowCount());

                for (int i = 0; i < parsedRows.size(); ++i)
                {
                    const int r = startRow + i;
                    auto* it0 = table->item(r, 0);
                    if (!it0)
                    {
                        it0 = new QTableWidgetItem();
                        table->setItem(r, 0, it0);
                    }
                    it0->setText(QString::number(parsedRows[i][0], 'g', 12));

                    auto* it1 = table->item(r, 1);
                    if (!it1)
                    {
                        it1 = new QTableWidgetItem();
                        table->setItem(r, 1, it1);
                    }
                    it1->setText(QString::number(parsedRows[i][1], 'g', 12));
                }
                table->blockSignals(prevBlocked);
                if (onMutated)
                    onMutated();
                return parsedRows.size();
            }

            static void copySelectionToClipboard(QTableWidget* table)
            {
                if (!table)
                    return;
                QList<int> rows;
                const auto ranges = table->selectedRanges();
                if (ranges.isEmpty())
                {
                    for (int r = 0; r < table->rowCount(); ++r)
                        rows.append(r);
                }
                else
                {
                    for (const auto& rg : ranges)
                    {
                        for (int r = rg.topRow(); r <= rg.bottomRow(); ++r)
                        {
                            if (!rows.contains(r))
                                rows.append(r);
                        }
                    }
                    std::sort(rows.begin(), rows.end());
                }
                QStringList lines;
                for (int r : rows)
                {
                    const QString c0 = table->item(r, 0) ? table->item(r, 0)->text() : QString();
                    const QString c1 = table->item(r, 1) ? table->item(r, 1)->text() : QString();
                    lines << (c0 + QLatin1Char('\t') + c1);
                }
                if (!lines.isEmpty() && QApplication::clipboard())
                    QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
            }

            static void deleteSelectedRows(QTableWidget* table, const std::function<void()>& onMutated)
            {
                if (!table)
                    return;
                QList<int> rows;
                for (const auto& rg : table->selectedRanges())
                {
                    for (int r = rg.topRow(); r <= rg.bottomRow(); ++r)
                    {
                        if (!rows.contains(r))
                            rows.append(r);
                    }
                }
                if (rows.isEmpty() && table->currentRow() >= 0)
                    rows.append(table->currentRow());
                if (rows.isEmpty())
                    return;
                std::sort(rows.begin(), rows.end(), std::greater<int>());
                const bool prevBlocked = table->blockSignals(true);
                for (int r : rows)
                    table->removeRow(r);
                table->blockSignals(prevBlocked);
                if (onMutated)
                    onMutated();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_table && event->type() == QEvent::ShortcutOverride) {
                    auto* key = static_cast<QKeyEvent*>(event);
                    if (key->matches(QKeySequence::Copy) || key->matches(QKeySequence::Paste)
                        || (key->key() == Qt::Key_Delete && !(key->modifiers() & ~Qt::KeypadModifier))) {
                        event->accept();
                        return true;
                    }
                }
                if (watched == m_table && event->type() == QEvent::KeyPress)
                {
                    auto* ke = static_cast<QKeyEvent*>(event);
                    if (ke->matches(QKeySequence::Copy))
                    {
                        copySelectionToClipboard(m_table);
                        return true;
                    }
                    if (ke->matches(QKeySequence::Paste))
                    {
                        if (QApplication::clipboard())
                            pasteFromText(m_table, QApplication::clipboard()->text(), m_onMutated);
                        return true;
                    }
                    if (ke->key() == Qt::Key_Delete && !(ke->modifiers() & ~Qt::KeypadModifier)
                        && QApplication::focusWidget() == m_table)
                    {
                        if (!ke->isAutoRepeat()) deleteSelectedRows(m_table, m_onMutated);
                        return true;
                    }
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            QTableWidget* m_table = nullptr;
            std::function<void()> m_onMutated;
        };
    } // namespace Detail

    // 为两列采样表/查表安装 Ctrl+C / Ctrl+V / Delete 支持，并生成自适应窄停靠栏宽度的工具按钮组
    inline QVBoxLayout* attachMotionTwoColumnTableTools(QTableWidget* table,
                                                        QWidget* owner,
                                                        const std::function<void()>& onMutated = {},
                                                        const QString& col0Header = QStringLiteral("X"),
                                                        const QString& col1Header = QStringLiteral("Y"),
                                                        bool includeCsvButtons = true)
    {
        if (!table)
            return nullptr;

        table->installEventFilter(new Detail::TableClipboardFilter(table, onMutated));
        table->setToolTip(QStringLiteral("支持 Ctrl+C 复制、Ctrl+V 直接粘贴 Excel/CSV 多行两列数据，Delete 删除选中行"));
        table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        table->setMinimumWidth(80);
        if (auto* hh = table->horizontalHeader())
            hh->setSectionResizeMode(QHeaderView::Stretch);

        auto* wrap = new QVBoxLayout();
        wrap->setContentsMargins(0, 0, 0, 0);
        wrap->setSpacing(std::max(2, MxFunctions::UiMetrics::rowGap() - 2));

        auto* row1 = new QHBoxLayout();
        row1->setContentsMargins(0, 0, 0, 0);
        row1->setSpacing(std::max(4, MxFunctions::UiMetrics::rowGap() - 2));

        auto* addBtn = new QPushButton(QStringLiteral("添加行"), owner);
        auto* delBtn = new QPushButton(QStringLiteral("删除行"), owner);
        auto* pasteBtn = new QPushButton(QStringLiteral("粘贴"), owner);
        styleMotionSecondaryButton(addBtn);
        styleMotionSecondaryButton(delBtn);
        styleMotionSecondaryButton(pasteBtn);
        addBtn->setMinimumWidth(42);
        delBtn->setMinimumWidth(42);
        pasteBtn->setMinimumWidth(42);
        row1->addWidget(addBtn, 1);
        row1->addWidget(delBtn, 1);
        row1->addWidget(pasteBtn, 1);
        wrap->addLayout(row1);

        QObject::connect(addBtn, &QPushButton::clicked, table, [table, onMutated] {
            const bool prev = table->blockSignals(true);
            const int r = table->rowCount();
            double nextX = 0.0;
            if (r >= 2 && table->item(r - 1, 0) && table->item(r - 2, 0))
            {
                double x1 = 0.0, x0 = 0.0;
                if (evalMotionCalcText(table->item(r - 1, 0)->text(), x1) &&
                    evalMotionCalcText(table->item(r - 2, 0)->text(), x0))
                    nextX = x1 + std::max(0.01, x1 - x0);
            }
            else if (r == 1 && table->item(0, 0))
            {
                double x0 = 0.0;
                if (evalMotionCalcText(table->item(0, 0)->text(), x0))
                    nextX = x0 + 1.0;
            }
            table->insertRow(r);
            table->setItem(r, 0, new QTableWidgetItem(QString::number(nextX, 'g', 12)));
            table->setItem(r, 1, new QTableWidgetItem(QStringLiteral("0")));
            table->blockSignals(prev);
            table->setCurrentCell(r, 0);
            if (onMutated)
                onMutated();
        });

        QObject::connect(delBtn, &QPushButton::clicked, table, [table, onMutated] {
            Detail::TableClipboardFilter::deleteSelectedRows(table, onMutated);
        });

        QObject::connect(pasteBtn, &QPushButton::clicked, table, [table, owner, onMutated] {
            const QString clip = QApplication::clipboard() ? QApplication::clipboard()->text() : QString();
            const int n = Detail::TableClipboardFilter::pasteFromText(table, clip, onMutated);
            if (n == 0)
            {
                MechMainWindow::mFramelessMessageBox::information(
                    motionDialogParent(owner),
                    QStringLiteral("粘贴数据"),
                    QStringLiteral("剪贴板中未检测到有效的两列数值数据（支持从 Excel 或 CSV 复制两列后直接粘贴）。"));
            }
        });

        if (includeCsvButtons)
        {
            auto* row2 = new QHBoxLayout();
            row2->setContentsMargins(0, 0, 0, 0);
            row2->setSpacing(std::max(4, MxFunctions::UiMetrics::rowGap() - 2));
            auto* impBtn = new QPushButton(QStringLiteral("导入CSV…"), owner);
            auto* expBtn = new QPushButton(QStringLiteral("导出CSV…"), owner);
            styleMotionSecondaryButton(impBtn);
            styleMotionSecondaryButton(expBtn);
            impBtn->setMinimumWidth(52);
            expBtn->setMinimumWidth(52);
            row2->addWidget(impBtn, 1);
            row2->addWidget(expBtn, 1);
            wrap->addLayout(row2);

            QObject::connect(impBtn, &QPushButton::clicked, table, [table, owner, onMutated] {
                const QString path = QFileDialog::getOpenFileName(
                    motionDialogParent(owner),
                    QStringLiteral("导入两列数据表"),
                    QString(),
                    QStringLiteral("CSV / 文本表格 (*.csv *.txt *.tsv);;所有文件 (*.*)"));
                if (path.isEmpty())
                    return;
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        motionDialogParent(owner), QStringLiteral("导入失败"),
                        QStringLiteral("无法读取文件：%1").arg(path));
                    return;
                }
                QTextStream ts(&f);
                ts.setCodec("UTF-8");
                const QString content = ts.readAll();
                f.close();

                if(table->property("mxTypedCurve").toBool()) {
                    QString error;
                    const int n=importCurveText(table,content,true,error);
                    if(!error.isEmpty()) MechMainWindow::mFramelessMessageBox::warning(motionDialogParent(owner),"导入曲线",error);
                    if(n>0 && onMutated) onMutated();
                    return;
                }
                table->setRowCount(0);
                const int n = Detail::TableClipboardFilter::pasteFromText(table, content, onMutated);
                if (n <= 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        motionDialogParent(owner), QStringLiteral("导入失败"),
                        QStringLiteral("文件中未找到有效的两列数值。"));
                }
            });

            QObject::connect(expBtn, &QPushButton::clicked, table, [table, owner, col0Header, col1Header] {
                if (table->rowCount() == 0)
                {
                    MechMainWindow::mFramelessMessageBox::information(
                        motionDialogParent(owner), QStringLiteral("导出数据"),
                        QStringLiteral("当前表格为空，无可导出的数据。"));
                    return;
                }
                QString path = QFileDialog::getSaveFileName(
                    motionDialogParent(owner),
                    QStringLiteral("导出两列数据表"),
                    QStringLiteral("table_data.csv"),
                    QStringLiteral("CSV 表格 (*.csv)"));
                if (path.isEmpty())
                    return;
                if (QFileInfo(path).suffix().isEmpty())
                    path += QStringLiteral(".csv");
                if(table->property("mxTypedCurve").toBool()) {
                    QString error;
                    if(!saveCurveText(table,path,error))
                        MechMainWindow::mFramelessMessageBox::warning(motionDialogParent(owner),"导出曲线",error);
                    return;
                }
                QFile f(path);
                if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        motionDialogParent(owner), QStringLiteral("导出失败"),
                        QStringLiteral("无法写入文件：%1").arg(path));
                    return;
                }
                QTextStream ts(&f);
                ts.setCodec("UTF-8");
                ts << col0Header << QLatin1Char(',') << col1Header << QLatin1Char('\n');
                for (int r = 0; r < table->rowCount(); ++r)
                {
                    const QString c0 = table->item(r, 0) ? table->item(r, 0)->text().trimmed() : QStringLiteral("0");
                    const QString c1 = table->item(r, 1) ? table->item(r, 1)->text().trimmed() : QStringLiteral("0");
                    ts << c0 << QLatin1Char(',') << c1 << QLatin1Char('\n');
                }
                f.close();
            });
        }

        return wrap;
    }
} // namespace MxMotionExt
