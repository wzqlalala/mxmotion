#pragma once
#pragma execution_character_set("utf-8")

#include "../Foundation/MxInteractionBindings.h"
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <functional>

namespace MxInput {
class KeyInput final : public QLineEdit
{
public:
    explicit KeyInput(QWidget* parent) : QLineEdit(parent) {
        setReadOnly(true);
        setContextMenuPolicy(Qt::NoContextMenu);
        setObjectName(QStringLiteral("mxPrefKeyInput"));
        setPlaceholderText(QStringLiteral("按下新的快捷键"));
        setToolTip(QStringLiteral("按下组合键即可修改，按退格键清除"));
    }
    std::function<void(int)> changed;
protected:
    bool event(QEvent* event) override {
        if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
            auto* e = static_cast<QKeyEvent*>(event);
            const int k = e->key();
            if (k == Qt::Key_Tab || k == Qt::Key_Backtab || k == Qt::Key_Escape ||
                k == Qt::Key_Enter || k == Qt::Key_Return) return QLineEdit::event(event);
            event->accept();
            if (event->type() == QEvent::KeyPress && !e->isAutoRepeat() && changed &&
                k != Qt::Key_Control && k != Qt::Key_Shift && k != Qt::Key_Alt &&
                k != Qt::Key_Meta && k != Qt::Key_AltGr && k != Qt::Key_unknown) {
                changed(k == Qt::Key_Backspace && !e->modifiers() ? 0 : eventKey(e));
            }
            return true;
        }
        return QLineEdit::event(event);
    }
    void focusInEvent(QFocusEvent* e) override { QLineEdit::focusInEvent(e); selectAll(); }
};

// 仅编辑对话框内的副本。切换内置方案保留上次自定义设置。
class KeyboardPage final : public QWidget
{
    Profile draft;
    QComboBox* scheme = new QComboBox(this);
    QLineEdit* search = new QLineEdit(this);
    QTableWidget* table = new QTableWidget(Count, 2, this);
    KeyInput* recorder = new KeyInput(this);
    QPushButton* clear = new QPushButton(QStringLiteral("清除"),this);
    QPushButton* restore = new QPushButton(QStringLiteral("恢复"),this);
    QLabel* message = new QLabel(this);
    void selection() {
        message->clear();
        const int row = table->currentRow();
        const bool valid = row >= 0 && !table->isRowHidden(row);
        const int key = valid ? draft.keys()[row] : 0;
        recorder->setText(display(key));
        recorder->setEnabled(valid);
        clear->setEnabled(valid && key);
        restore->setEnabled(valid && key != standard()[row]);
        if (!valid) message->setText(QStringLiteral("没有匹配的命令"));
    }
    void filter() {
        const QString q = search->text().trimmed();
        int first = -1;
        for (int i = 0; i < Count; ++i) {
            const bool visible = q.isEmpty() || table->item(i,0)->text().contains(q,Qt::CaseInsensitive)
                || table->item(i,1)->text().contains(q,Qt::CaseInsensitive);
            table->setRowHidden(i, !visible);
            if (visible && first < 0) first = i;
        }
        if (first < 0 || table->currentRow() < 0 || table->isRowHidden(table->currentRow()))
            table->setCurrentCell(first,0);
        selection();
    }
    void refresh() {
        const QSignalBlocker block(scheme);
        scheme->setCurrentIndex(scheme->findData(int(draft.scheme)));
        for (int i = 0; i < Count; ++i) {
            table->item(i,1)->setText(display(draft.keys()[i]));
            table->item(i,1)->setToolTip(draft.keys()[i] ? display(draft.keys()[i]) : QStringLiteral("未指定"));
        }
        filter();
    }
    void assign(int value) {
        const int row = table->currentRow();
        if (row < 0 || table->isRowHidden(row)) return;
        message->setText(conflict(draft.keys(), row, value));
        if (!message->text().isEmpty() || draft.keys()[row] == value) return;
        draft.custom = draft.keys();
        draft.custom[row] = value;
        draft.scheme = Custom;
        // 按原键搜索再修改时，保留本行，避免下一次录键改到别的命令。
        if (!table->item(row,0)->text().contains(search->text().trimmed(),Qt::CaseInsensitive))
            search->clear();
        refresh();
        if (recorder->hasFocus()) recorder->selectAll();
    }
public:
    explicit KeyboardPage(QWidget* parent) : QWidget(parent) {
        setObjectName(QStringLiteral("mxPrefKeyboardPage"));
        auto* box = new QVBoxLayout(this);
        box->setContentsMargins(4,2,4,2);
        box->setSpacing(8);
        auto* title = new QLabel(QStringLiteral("快捷键"),this);
        title->setObjectName(QStringLiteral("mxPrefSectionTitle"));
        box->addWidget(title);
        auto* top = new QHBoxLayout;
        scheme->setObjectName(QStringLiteral("mxPrefKeyPresetCombo"));
        scheme->addItem(QStringLiteral("默认"),int(Standard));
        scheme->addItem(QStringLiteral("禁用单字母键"),int(NoLetters));
        scheme->addItem(QStringLiteral("自定义"),int(Custom));
        scheme->setToolTip(QStringLiteral("更改按键后自动切换至自定义方案"));
        scheme->setMinimumContentsLength(9);
        scheme->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        search->setObjectName(QStringLiteral("mxPrefCommandSearch"));
        search->setClearButtonEnabled(true);
        search->setPlaceholderText(QStringLiteral("搜索命令或快捷键"));
        top->addWidget(new QLabel(QStringLiteral("方案"),this));
        top->addWidget(scheme,1);
        top->addSpacing(8);
        top->addWidget(search,2);
        box->addLayout(top);
        table->setObjectName(QStringLiteral("mxPrefKeyTable"));
        table->setHorizontalHeaderLabels({QStringLiteral("命令"),QStringLiteral("快捷键")});
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setShowGrid(false);
        table->setWordWrap(false);
        table->verticalHeader()->hide();
        table->horizontalHeader()->setDefaultAlignment(Qt::AlignVCenter|Qt::AlignLeft);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->horizontalHeader()->setHighlightSections(false);
        for (int i = 0; i < Count; ++i) {
            auto* name = new QTableWidgetItem(QString::fromUtf8(spec(i).title));
            name->setToolTip(i <= Top || i == Gizmo ? QStringLiteral("在三维视口中使用") : QStringLiteral("在主窗口中使用"));
            table->setItem(i,0,name);
            table->setItem(i,1,new QTableWidgetItem());
        }
        box->addWidget(table,1);
        auto* edit = new QHBoxLayout;
        clear->setObjectName(QStringLiteral("mxPrefKeyClear"));
        clear->setToolTip(QStringLiteral("清除这条命令的快捷键"));
        restore->setObjectName(QStringLiteral("mxPrefKeyRestore"));
        restore->setToolTip(QStringLiteral("恢复这条命令的默认快捷键"));
        auto* label = new QLabel(QStringLiteral("新快捷键"),this);
        label->setBuddy(recorder);
        edit->addWidget(label);
        edit->addWidget(recorder,1);
        edit->addWidget(clear);
        edit->addWidget(restore);
        box->addLayout(edit);
        message->setObjectName(QStringLiteral("mxPrefConflict"));
        message->setWordWrap(true);
        message->setMinimumHeight(fontMetrics().height()+2);
        box->addWidget(message);
        connect(table,&QTableWidget::currentCellChanged,this,[this]{selection();});
        connect(table,&QTableWidget::cellActivated,this,[this]{recorder->setFocus();recorder->selectAll();});
        connect(scheme,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            draft.scheme = Scheme(scheme->currentData().toInt());refresh();
        });
        connect(search,&QLineEdit::textChanged,this,[this]{filter();});
        connect(clear,&QPushButton::clicked,this,[this]{assign(0);});
        connect(restore,&QPushButton::clicked,this,[this]{
            if (table->currentRow() >= 0) assign(standard()[table->currentRow()]);
        });
        recorder->changed = [this](int value){assign(value);};
        load(profile());
    }
    void load(const Profile& current) {
        draft = current;
        search->clear();
        table->setCurrentCell(0,0);
        refresh();
    }
    void apply() const { profile() = draft; }
};
} // namespace MxInput
