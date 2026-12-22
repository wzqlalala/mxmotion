#pragma once
#pragma execution_character_set("utf-8")
#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"
#include "NativeChannelCsv.h"
#include "mFoldSection.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <set>
#include <QHeaderView>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

namespace MxLoadUi {

using namespace MotionOcc;
using Group=MechMainWindow::FoldSection;

// 由所属工作台提供快照和拾取器。仅在本次同步调用内读取结果，不持有求解数组的地址。
struct Snapshot {
    const NativeMotionInput* input=nullptr;
    const RigidResult* result=nullptr;
    bool valid(int sid) const {
        return sid>=0 && input && result && result->scenarioId==sid && input->scenario.id==sid &&
               !result->frames.empty();
    }
};

struct Controls {
    std::function<Snapshot(int)> query;
    std::function<void(QPushButton*,bool)> style;
    std::function<void(const QString&)> log;
    std::function<bool(double&)> scaleValue;
    std::function<QVector3D()> position;
    std::function<void(bool)> showMarker;
    Group* header=nullptr;
    QLineEdit* scale=nullptr;
    QWidget* point=nullptr;
    QString tableStyle;
    int frame=0;
};

class LoadPage final:public QWidget {
    struct Row {
        NativeLoadChoice choice;
        QTableWidgetItem* cell=nullptr;
        QComboBox* end=nullptr;
        QLineEdit* node=nullptr;
        QLineEdit* second=nullptr;
        QString other;
        bool showingJ=false;
    };
    struct ChoiceState {
        bool checked;
        int end;
        QString node,other;
    };
    using Choices=std::map<QString,ChoiceState>;
    Controls ui;
    Group *basic,*extract,*summary;
    QComboBox *scenario,*mode,*reference,*format,*follow;
    QTableWidget *sources,*preview;
    QPushButton *all,*clear,*write;
    QLabel *status,*stamp,*runNote;
    QCheckBox *transfer;
    QLineEdit *filter;
    QSpinBox *frame;
    std::array<QCheckBox*,6> parts{};
    QString current;
    std::vector<Row> rows;
    std::map<QString,Choices> saved;
    bool updating=false,autoPeak=true;

    static QString keyOf(const NativeLoadSource& src) {
        return src.collection+"#"+QString::number(src.id)+"/"+QString::number(src.station);
    }
    static QString runKey(int id,const Snapshot& data) {
        return data.valid(id)?QString::number(id)+"/"+data.result->runId:QString();
    }
    static QComboBox* combo(QWidget* parent,const char* name) {
        auto* box=new QComboBox(parent);
        box->setObjectName(name);
        MxMotionExt::makeComboCompactShrinkable(box,3);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumWidth(0);
        box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        return box;
    }
    static QLabel* note(QWidget* parent,const char* name) {
        auto* text=new QLabel(parent);
        text->setTextFormat(Qt::PlainText);
        text->setObjectName(name);
        text->setWordWrap(true);
        text->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        return text;
    }
    static QWidget* strip(QWidget* parent) {
        auto* row=new QWidget(parent);
        row->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        auto* layout=new QHBoxLayout(row);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(4);
        return row;
    }
    QTableWidget* table(Group* group,const char* name,const QStringList& labels) {
        auto* t=new QTableWidget(0,labels.size(),group);
        t->setObjectName(name);
        t->setHorizontalHeaderLabels(labels);
        t->setStyleSheet(ui.tableStyle);
        t->setMinimumWidth(0);
        t->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        t->setSelectionMode(QAbstractItemView::SingleSelection);
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        t->setWordWrap(false);
        t->verticalHeader()->hide();
        t->horizontalHeader()->setMinimumSectionSize(32);
        t->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        t->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        group->addRow(t);
        return t;
    }
    static void fitRows(QTableWidget* t,int low,int high,int visible=-1) {
        const int count=std::clamp(visible<0?t->rowCount():visible,low,high);
        t->setFixedHeight(t->horizontalHeader()->sizeHint().height()+count*t->verticalHeader()->defaultSectionSize()+4);
    }
    void buildSources() {
        basic=new Group(QStringLiteral("载荷来源"),this);
        scenario=combo(basic,"mxLoadScenario");
        scenario->setToolTip("切换方案只更新本页。载荷取自该次求解保存的模型与结果。");
        (ui.header?ui.header:basic)->addRow("求解方案:",scenario);
        runNote=note(basic,"mxLoadScenarioState");
        basic->addRow(runNote);
        auto* bar=strip(basic);
        filter=new QLineEdit(bar);
        filter->setObjectName("mxLoadFilter");
        filter->setPlaceholderText("查找载荷源");
        filter->setToolTip("按名称、类型或受力体筛选。隐藏的已选项仍参与导出。");
        filter->setMinimumWidth(0);
        filter->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        filter->setClearButtonEnabled(true);
        bar->layout()->addWidget(filter);
        const auto action=[&](const QString& text,const char* name){
            auto* button=new QPushButton(text,bar);
            button->setObjectName(name);
            ui.style(button,false);
            button->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
            button->setFixedWidth(button->fontMetrics().horizontalAdvance(text)+18);
            bar->layout()->addWidget(button);
            return button;
        };
        all=action("全选","mxLoadAll");
        clear=action("清空","mxLoadClear");
        all->setToolTip("勾选筛选结果中的全部可用载荷源。");
        clear->setToolTip("清除全部勾选，包括已隐藏的载荷源。");
        basic->addRow(bar);
        sources=table(basic,"mxLoadMultiSourceTable",{"载荷源","受力端","节点"});
        sources->setTextElideMode(Qt::ElideMiddle);
        sources->horizontalHeaderItem(1)->setToolTip("可选择 I 端、J 端或同时提取两端。受力构件取自求解时的连接关系。");
        sources->horizontalHeaderItem(2)->setToolTip("每个受力端填写一个结构节点号。请核对节点位置、坐标轴及转动自由度。");
        connect(filter,&QLineEdit::textChanged,this,[this]{filterRows();});
        connect(all,&QPushButton::clicked,this,[this]{checkRows(true);});
        connect(clear,&QPushButton::clicked,this,[this]{checkRows(false);});
        connect(sources,&QTableWidget::itemChanged,this,[this]{autoPeak=true;refresh();});
        connect(scenario,qOverload<int>(&QComboBox::currentIndexChanged),this,[this] {reload();});
        layout()->addWidget(basic);
    }

    void buildOptions() {
        extract=new Group(QStringLiteral("载荷提取"),this);
        mode=combo(extract,"mxLoadFrameMode");
        mode->addItems({"合力峰值","合力矩峰值","指定帧","全部帧"});
        mode->setToolTip("在换点、缩放并选取分量后求合力或合力矩的模。同值取首次出现的帧。");
        extract->addRow("提取时刻:",mode);
        reference=combo(extract,"mxLoadPeakSource");
        reference->setToolTip("用此载荷源确定峰值帧，其他已选载荷均取同一时刻。");
        extract->addRow("峰值参考:",reference);
        frame=new QSpinBox(extract);
        frame->setObjectName("mxLoadSpecifiedFrameSpin");
        frame->setButtonSymbols(QAbstractSpinBox::NoButtons);
        frame->setKeyboardTracking(false);
        frame->setToolTip("界面从第 1 帧开始。CSV 的 FrameIndex 从 0 开始。选择全部帧时，此编号仅用于预览。");
        extract->addRow("帧号:",frame);
        for (int first:{0,3}) {
            auto* bar=strip(extract);
            for (int i=0;i<3;++i) {
                const QString key=QString(first?"M":"F")+QString("xyz").mid(i,1);
                auto* box=parts[i+first]=new QCheckBox(QString("XYZ").mid(i,1),bar);
                box->setChecked(true);
                box->setObjectName("mxLoad"+key);
                box->setToolTip(key+(first?" · 全局力矩分量，单位 N·mm":" · 全局力分量，单位 N"));
                bar->layout()->addWidget(box);
                connect(box,&QCheckBox::toggled,this,[this]{autoPeak=true;refresh();});
            }
            extract->addRow(first?"力矩分量:":"力分量:",bar);
        }
        ui.scale->setObjectName("mxLoadScale");
        ui.scale->setToolTip("所有已选分量乘以同一系数。负数反转方向。");
        extract->addRow("缩放系数:",ui.scale);
        transfer=new QCheckBox("转换力矩参考点",extract);
        transfer->setObjectName("mxLoadTransfer");
        transfer->setToolTip("将各力矩移到目标点，M′ = M + (作用点 − 目标点) × F。用完整的力换点后再筛选分量。");
        extract->addRow(transfer);
        extract->addRow(ui.point);
        follow=combo(extract,"mxLoadTargetBody");
        follow->setToolTip("固定点使用全局坐标。选择刚体时，按该体逐帧位姿更新初始目标点。");
        extract->addRow("目标随动:",follow);
        connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{autoPeak=false;refresh();});
        connect(reference,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refresh();});
        connect(frame,qOverload<int>(&QSpinBox::valueChanged),this,[this]{refresh();});
        connect(transfer,&QCheckBox::toggled,this,[this](bool on) {
            extract->setRowVisible(ui.point,on);
            extract->setRowVisible(follow,on);
            if (ui.showMarker) ui.showMarker(on);
            refresh();
        });
        connect(follow,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refresh();});
        connect(ui.scale,&QLineEdit::editingFinished,this,[this]{refresh();});
        extract->setRowVisible(ui.point,false);
        extract->setRowVisible(follow,false);
        layout()->addWidget(extract);
    }

    void buildSummary() {
        summary=new Group(QStringLiteral("预览与导出"),this);
        format=combo(summary,"mxLoadExportFormatCombo");
        const auto add=[&](QString text,NativeLoadFormat f,const char* suffix,QString help){
            const int i=format->count();
            format->addItem(text,int(f));
            format->setItemData(i,suffix,Qt::UserRole+1);
            format->setItemData(i,help,Qt::ToolTipRole);
        };
        add("CSV 数据表",NativeLoadFormat::Csv,"csv","逐帧保存受力端、时间、作用点和已选分量。未关联节点时编号为 0。");
        add("MX 结构载荷",NativeLoadFormat::MxSimMx,"mx","每帧写入一个线性静力工况。需要对应节点和结构模型。");
        add("INP 静力步",NativeLoadFormat::AbaqusInp,"inp","每帧一个静力步。OP=NEW 重设集中载荷，材料状态可以延续。");
        add("CDB 静力步",NativeLoadFormat::AnsysCdb,"cdb","静力步编号顺序递增，仿真时间保留在注释中。节点轴应与全局轴一致。");
        add("BDF 载荷工况",NativeLoadFormat::NastranBdf,"bdf","包含静力载荷集和工况选择。网格、材料、约束由结构模型提供。");
        add("PCH 载荷片段",NativeLoadFormat::BulkInclude,"pch","仅写载荷卡片，可并入已有模型。载荷集编号为帧号。");
        summary->addRow("文件格式:",format);
        stamp=note(summary,"mxLoadFrameTime");
        summary->addRow(stamp);
        preview=table(summary,"mxLoadPeakPreviewTable",{"载荷源","力 (N)","力矩 (N·mm)"});
        preview->horizontalHeaderItem(1)->setToolTip("选定时刻已选分量的合力。悬停查看分量。");
        preview->horizontalHeaderItem(2)->setToolTip("同一时刻关于相应参考点的合力矩。");
        preview->setTextElideMode(Qt::ElideMiddle);
        preview->verticalHeader()->setDefaultSectionSize(2*fontMetrics().lineSpacing()+7);
        for (auto* grid:{sources,preview}) {
            grid->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Interactive);
            grid->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Interactive);
        }
        preview->setColumnWidth(1,fontMetrics().horizontalAdvance("1.2e-8")+15);
        preview->setColumnWidth(2,fontMetrics().horizontalAdvance("力矩 (N·mm)")+10);
        status=note(summary,"mxLoadStatus");
        write=new QPushButton("导出载荷…",summary);
        write->setObjectName("mxLoadExportExecuteBtn");
        ui.style(write,true);
        summary->addRow(write);
        summary->addRow(status);
        connect(format,qOverload<int>(&QComboBox::currentIndexChanged),this,[this] {updateColumns();refresh();});
        connect(write,&QPushButton::clicked,this,[this]{save();});
        layout()->addWidget(summary);
    }

    // 同一来源的两端可作为独立受力点。单独切换 I/J 端也不复用另一端填过的结构节点。
    static constexpr int Both=2;
    void configureSide(Row& row) {
        const auto side=row.end->currentData().toInt();
        const bool nextJ=side==int(NativeLoadEnd::J);
        const bool two=side==Both;
        const auto& c=row.choice;
        if (nextJ!=row.showingJ) {
            const QSignalBlocker blocked(row.node);
            const auto last=row.node->text();
            row.node->setText(row.other);
            row.other=last;
            row.showingJ=nextJ;
        }
        const auto main=nextJ?c.endJ:c.endI;
        row.node->setToolTip(c.name+" / "+main+" 的结构节点号。请核对位置、坐标轴和转动自由度。");
        row.node->setPlaceholderText(two?"I 端":"编号");
        if (two && !row.second) {
            QSignalBlocker blocked(sources);
            const int j=row.cell->row()+1;
            sources->insertRow(j);
            auto* caption=new QTableWidgetItem(c.name);
            caption->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
            caption->setToolTip(c.name+" / "+c.endJ);
            sources->setItem(j,0,caption);
            auto* mark=new QTableWidgetItem("J 端");
            mark->setFlags(caption->flags());
            mark->setToolTip(c.endJ);
            sources->setItem(j,1,mark);
            auto* edit=row.second=new QLineEdit(sources);
            edit->setObjectName("mxLoadNodeJ");
            edit->setMinimumWidth(0);
            edit->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            edit->setPlaceholderText("J 端");
            edit->setToolTip(c.name+" / "+c.endJ+" 的结构节点号。");
            edit->setValidator(new QIntValidator(1,2147483647,edit));
            sources->setCellWidget(j,2,edit);
            connect(edit,&QLineEdit::textChanged,this,[this,edit](const QString& value) {
                for (auto& item:rows) if (item.second==edit) {
                    item.other=value;
                    refresh();
                    return;
                }
            });
        }
        if (two) {
            const QSignalBlocker blocked(row.second);
            row.second->setText(row.other);
        }
        row.end->setToolTip(row.end->currentData(Qt::ToolTipRole).toString());
    }
    void filterRows() {
        const bool csv=format->currentData().toInt()==int(NativeLoadFormat::Csv);
        const QString text=filter->text().trimmed();
        int shown=0;
        for (const auto& row:rows) {
            const int i=row.cell->row();
            const auto& c=row.choice;
            const bool hide=!text.isEmpty() && !(c.name+" "+c.type+" "+c.endI+" "+c.endJ).contains(text,Qt::CaseInsensitive);
            sources->setRowHidden(i,hide);
            if (!hide) ++shown;
            if (row.second) {
                const bool inUse=!csv && !hide && row.end->currentData().toInt()==Both;
                sources->setRowHidden(i+1,!inUse);
                if (inUse) ++shown;
            }
        }
        fitRows(sources,1,5,shown);
    }
    void checkRows(bool select) {
        const QSignalBlocker blocked(sources);
        for (auto& row:rows) {
            const int i=row.cell->row();
            if (!row.choice.unavailable.isEmpty() || (select && sources->isRowHidden(i))) continue;
            row.cell->setCheckState(select?Qt::Checked:Qt::Unchecked);
        }
        autoPeak=true;
        refresh();
    }
    void updateColumns() {
        const bool csv=format->currentData().toInt()==int(NativeLoadFormat::Csv);
        sources->setColumnHidden(2,csv);
        sources->setColumnWidth(1,fontMetrics().horizontalAdvance(csv?"受力构件名称":"受力端")+24);
        for (const auto& row:rows) if (row.end) {
            QSignalBlocker blocked(row.end);
            for (int e=0;e<row.end->count();++e) {
                const auto full=row.end->itemData(e,Qt::ToolTipRole).toString();
                const auto caption=row.choice.source.station?
                    (row.choice.source.collection=="pulleyCables"?QStringLiteral("轮心"):QStringLiteral("夹点")):
                    full.section(QStringLiteral(" · "),0,0);
                row.end->setItemText(e,row.end->itemData(e).toInt()==Both?QStringLiteral("两端"):csv?full:caption);
            }
            row.end->setToolTip(row.end->currentData(Qt::ToolTipRole).toString());
        }
        sources->setColumnWidth(2,fontMetrics().horizontalAdvance("0000000")+12);
        format->setToolTip(format->currentData(Qt::ToolTipRole).toString());
        filterRows();
    }
    void appendSource(const NativeLoadChoice& c,const ChoiceState& state) {
        const int i=sources->rowCount();
        sources->insertRow(i);
        auto* item=new QTableWidgetItem(c.source.station && c.name.contains(" / ")?
            c.name.section(" / ",-1)+" · "+c.name.section(" / ",0,-2):c.name);
        const bool available=c.unavailable.isEmpty();
        auto* side=combo(sources,"mxLoadEnd");
        if (!c.endI.isEmpty()) side->addItem(c.endI,int(NativeLoadEnd::I));
        if (!c.endJ.isEmpty()) side->addItem(c.endJ,int(NativeLoadEnd::J));
        if (!c.endI.isEmpty() && !c.endJ.isEmpty()) side->addItem("两端",Both);
        side->setCurrentIndex(std::max(0,side->findData(state.end)));
        for (int e=0;e<side->count();++e) side->setItemData(e,side->itemText(e),Qt::ToolTipRole);
        if (side->count()==3) side->setItemData(2,"两端 · "+c.endI+"，"+c.endJ,Qt::ToolTipRole);
        auto* node=new QLineEdit(sources);
        node->setObjectName("mxLoadNode");
        node->setPlaceholderText("编号");
        node->setMinimumWidth(0);
        node->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        node->setValidator(new QIntValidator(1,2147483647,node));
        node->setText(state.node);
        node->setToolTip(c.name+" 的受载节点编号。请核对结构模型的节点位置、轴向与自由度。");
        item->setData(Qt::UserRole,c.source.collection);
        item->setData(Qt::UserRole+1,c.source.id);
        item->setData(Qt::UserRole+2,c.source.station);
        QString detail=c.type+" / "+c.name;
        if (available) {
            item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable|Qt::ItemIsUserCheckable);
            item->setCheckState(state.checked?Qt::Checked:Qt::Unchecked);
            if (!c.endI.isEmpty()) detail+="\n"+c.endI;
            if (!c.endJ.isEmpty()) detail+="\n"+c.endJ;
            if (c.type=="力矩") detail+=QStringLiteral("\n纯力偶与参考点无关。");
            sources->setCellWidget(i,1,side);
            sources->setCellWidget(i,2,node);
            connect(side,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,side,item] {
                for (auto& row:rows) if (row.end==side) {configureSide(row);break;}
                filterRows();
                if (item->checkState()!=Qt::Checked) item->setCheckState(Qt::Checked);
                else refresh();
            });
            connect(node,&QLineEdit::textChanged,this,[this,item]{
                if (item->checkState()!=Qt::Checked) item->setCheckState(Qt::Checked);
                else refresh();
            });
        } else {
            item->setFlags(Qt::ItemIsSelectable);
            auto* info=new QTableWidgetItem("无数据");
            info->setFlags(Qt::ItemIsSelectable);
            info->setToolTip(c.unavailable);
            sources->setItem(i,1,info);
            detail+="\n"+c.unavailable;
            delete side;
            delete node;
            side=nullptr; node=nullptr;
        }
        item->setToolTip(detail);
        sources->setItem(i,0,item);
        rows.push_back({c,item,side,node,nullptr,state.other,side && side->currentData().toInt()==int(NativeLoadEnd::J)});
        if (side) configureSide(rows.back());
    }

    void reload() {
        if (updating) return;
        const int id=scenario->currentIndex()<0?-1:scenario->currentData().toInt();
        const auto data=ui.query(id);
        const bool valid=data.valid(id);
        {
            QScopedValueRollback<bool> guard(updating,true);
            const QSignalBlocker blocked(sources);
            if (!current.isEmpty()) {
                auto& old=saved[current];
                old.clear();
                for (const auto& row:rows) if (row.end)
                    old.emplace(keyOf(row.choice.source),ChoiceState{row.cell->checkState()==Qt::Checked,
                        row.end->currentData().toInt(),row.node->text(),row.other});
            }
            for (const auto& row:rows) if (row.end) {
                disconnect(row.end,nullptr,this,nullptr);
                disconnect(row.node,nullptr,this,nullptr);
                if (row.second) disconnect(row.second,nullptr,this,nullptr);
            }
            rows.clear();
            sources->setRowCount(0);
            filter->clear();
            current=runKey(id,data);
            if (transfer->isChecked()) transfer->setChecked(false);
            follow->clear();
            follow->addItem("全局固定点",-1);
            bool available=false;
            QString note;
            if (valid) {
                const auto& input=*data.input;
                const auto found=saved.find(current);
                const int n=int(data.result->frames.size());
                frame->setRange(1,n);
                frame->setValue(std::clamp(ui.frame+1,1,n));
                if (!data.result->complete())
                    note=QStringLiteral("部分结果，共 %1 帧，至 %2 s").arg(n).arg(data.result->frames.back().seconds,0,'g',7);
                for (const auto& v:input.document.collection("bodies")) {
                    const auto body=v.toObject();
                    const int bid=body["id"].toInt(-1);
                    if (bid<0) continue;
                    follow->addItem(body["name"].toString(QString("运动体 %1").arg(bid)),bid);
                }
                for (const auto& choice:nativeLoadChoices(input,*data.result)) {
                    const bool enabled=choice.unavailable.isEmpty();
                    ChoiceState state{enabled && !available && found==saved.end(),0,{}};
                    if (found!=saved.end()) {
                        const auto prev=found->second.find(keyOf(choice.source));
                        if (prev!=found->second.end()) state=prev->second;
                    }
                    appendSource(choice,state);
                    available|=enabled;
                }
                if (!available) note=rows.size()==1?rows.front().choice.unavailable:QStringLiteral("此方案没有可用的连接点载荷。");
            } else {
                note=QStringLiteral("此方案没有可用结果，请先求解。");
                frame->setRange(0,0);
            }
            runNote->setText(note);
            basic->setRowVisible(runNote,!note.isEmpty());
            all->setEnabled(available);
            clear->setEnabled(available);
            filter->setEnabled(sources->rowCount()>0);
            if (sources->rowCount()) {
                const int h=std::max(scenario->sizeHint().height(),ui.scale->sizeHint().height());
                sources->verticalHeader()->setDefaultSectionSize(h+4);
            }
            fitRows(sources,1,5);
            updateColumns();
            extract->setEnabled(available);
            autoPeak=true;
        }
        refresh();
    }

    int selectedId() const {
        return scenario->currentIndex()<0?-1:scenario->currentData().toInt();
    }
    QString options(const Snapshot& data,std::vector<NativeLoadRequest>& items,NativeLoadExportOptions& o) {
        o.format=static_cast<NativeLoadFormat>(format->currentData().toInt());
        const bool csv=o.format==NativeLoadFormat::Csv;
        const auto previous=reference->currentData();
        {
            const QSignalBlocker blocked(reference);
            reference->clear();
            for (const auto& row:rows) {
                if (!row.end) continue;
                const bool pick=row.cell->checkState()==Qt::Checked;
                const auto end=row.end->currentData().toInt();
                row.node->setEnabled(pick);
                if (row.second) row.second->setEnabled(pick && end==Both);
                if (!pick) continue;
                const auto append=[&](NativeLoadEnd which,const QString& node) {
                    const auto label=which==NativeLoadEnd::I?QStringLiteral("I"):QStringLiteral("J");
                    const bool pair=!row.choice.endI.isEmpty() && !row.choice.endJ.isEmpty();
                    const auto& choice=row.choice;
                    const bool station=choice.source.station && choice.name.contains(" / ");
                    const auto where=station?choice.name.section(" / ",-1):
                        (pair?label+" · ":QString())+choice.type;
                    const auto name=station?choice.name.section(" / ",0,-2):choice.name;
                    reference->addItem(name+" ("+where+")",keyOf(choice.source)+"/"+label);
                    reference->setItemData(reference->count()-1,name+"\n"+where,Qt::UserRole+1);
                    reference->setItemData(reference->count()-1,which==NativeLoadEnd::I?row.choice.endI:row.choice.endJ,Qt::ToolTipRole);
                    items.push_back({row.choice.source,which,csv?0:node.toInt()});
                };
                append(end==int(NativeLoadEnd::J)?NativeLoadEnd::J:NativeLoadEnd::I,row.node->text());
                if (end==Both) append(NativeLoadEnd::J,row.other);
            }
            reference->setCurrentIndex(std::max(0,reference->findData(previous)));
        }
        const auto m=mode->currentIndex();
        extract->setRowVisible(reference,m<2 && items.size()>1);
        extract->setRowVisible(frame,m>=2);
        o.frames=m<2?NativeLoadFrames::Maximum:m==2?NativeLoadFrames::Specified:NativeLoadFrames::All;
        o.frameIndex=std::size_t(std::max(0,frame->value()-1));
        o.peak=autoPeak?NativeLoadPeak::Auto:(m==1?NativeLoadPeak::Moment:NativeLoadPeak::Force);
        o.peakSource=std::size_t(std::max(0,reference->currentIndex()));
        if (!data.valid(selectedId())) return {};
        if (current!=runKey(selectedId(),data)) return "求解结果已更新，请重新选择方案。";
        if (items.empty()) return "请勾选载荷源。";
        for (int i=0;i<6;++i) o.components[i]=parts[i]->isChecked();
        o.useTargetPoint=transfer->isChecked();
        if (o.useTargetPoint) {
            const auto pos=ui.position();
            o.targetPointMm={pos.x(),pos.y(),pos.z()};
            o.targetBodyId=follow->currentData().toInt();
        }
        if (!ui.scaleValue(o.scale) || !std::isfinite(o.scale)) return "请输入有效的缩放系数。";
        const auto name=data.input->document.entity("scenarios",selectedId())["name"].toString().trimmed();
        o.name=name.isEmpty()?scenario->currentText():name;
        return {};
    }

    static QString vectorText(const Vector3d& v) {
        return QString("(%1, %2, %3)").arg(v[0],0,'g',8).arg(v[1],0,'g',8).arg(v[2],0,'g',8);
    }

    void showPreview(const NativeLoadPreview& p,const NativeLoadExportOptions& o) {
        if (p.samples.empty()) return;
        if (autoPeak && o.frames==NativeLoadFrames::Maximum) {
            QSignalBlocker blocked(mode);
            mode->setCurrentIndex(p.peak==NativeLoadPeak::Moment?1:0);
        }
        stamp->setText(QStringLiteral("第 %1 帧    %2 s").arg(p.frameIndex+1).arg(p.samples.front().seconds,0,'g',10));
        stamp->setToolTip(QStringLiteral("本次导出 %1 帧，%2 个载荷源。").arg(p.frames.size()).arg(p.samples.size()));
        preview->setRowCount(int(p.samples.size()));
        for (int i=0;i<preview->rowCount();++i) {
            const auto& sample=p.samples[i];
            const auto& a=sample.forceN;
            const auto& b=sample.torqueNmm;
            // 窄栏优先完整保留指数和单位，悬停时可核对更多有效位。
            const auto norm=[&](const auto& x,int column) {
                const auto value=std::hypot(x[0],x[1],x[2]);
                const int width=preview->columnWidth(column)-16;
                for (int digits=6;digits>1;--digits) {
                    const auto label=QString::number(value,'g',digits);
                    if (preview->fontMetrics().horizontalAdvance(label)<=width) return label;
                }
                return QString::number(value,'g',1);
            };
            const auto title=reference->itemText(i);
            const auto tooltip=title+"\n"+reference->itemData(i,Qt::ToolTipRole).toString()+QString("\n合力 %1 N，合力矩 %2 N·mm")
                .arg(std::hypot(a[0],a[1],a[2]),0,'g',12).arg(std::hypot(b[0],b[1],b[2]),0,'g',12)
                +QString("\n参考点 %1 mm\n力 %2 N\n力矩 %3 N·mm")
                .arg(vectorText(sample.pointMm),vectorText(a),vectorText(b));
            const bool f=o.components[0]||o.components[1]||o.components[2];
            const bool m=o.components[3]||o.components[4]||o.components[5];
            const QStringList contents{reference->itemData(i,Qt::UserRole+1).toString(),f?norm(a,1):QStringLiteral("—"),m?norm(b,2):QStringLiteral("—")};
            for (int col=0;col<3;++col) {
                auto* cell=new QTableWidgetItem(contents[col]);
                cell->setToolTip(tooltip);
                if (col) cell->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
                preview->setItem(i,col,cell);
            }
        }
        fitRows(preview,1,3);
    }
    void message(const QString& text) {
        status->setText(text);
        summary->setRowVisible(status,!text.isEmpty());
        summary->refreshLayout();
        updateGeometry();
    }
    void save() {
        if (updating) return;
        std::vector<NativeLoadRequest> items;
        NativeLoadExportOptions o;
        const auto id=selectedId();
        const auto key=current;
        {
            const auto data=ui.query(id);
            if (!data.valid(id)) {reload();return;}
            const auto error=options(data,items,o);
            if (!error.isEmpty()) {message(error);return;}
        }
        const auto suffix=format->currentData(Qt::UserRole+1).toString();
        QString base=o.name;
        for (auto c:QString("\\/:*?\"<>|\r\n")) base.replace(c,'_');
        const QPointer<QWidget> alive(this);
        auto path=QFileDialog::getSaveFileName(window(),"导出连接点载荷",base+"."+suffix,
            format->currentText()+" (*."+suffix+")");
        if (!alive || path.isEmpty()) return;
        if (QFileInfo(path).suffix().isEmpty()) path+="."+suffix;
        const auto data=ui.query(id);
        if (selectedId()!=id || key!=runKey(id,data) || !data.valid(id)) {
            reload();
            message("求解结果已改变，请核对后重新导出。");
            return;
        }
        QString error;
        if (!exportNativeLoadBatch(path,*data.input,*data.result,items,o,error)) {message(error);return;}
        message(QStringLiteral("已保存 %1").arg(QFileInfo(path).fileName()));
        if (ui.log) ui.log(QStringLiteral("已导出 %1 个载荷源到 %2").arg(items.size()).arg(path));
    }

public:
    LoadPage(QWidget* parent,Controls host,const std::vector<std::pair<int,QString>>& cases,int active,
             NativeLoadFormat initial=NativeLoadFormat::Csv):QWidget(parent),ui(std::move(host)) {
        setObjectName("mxConnectionLoads");
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto* stack=new QVBoxLayout(this);
        stack->setContentsMargins(0,0,0,0);
        stack->setSpacing(4);
        updating=true;
        buildSources();
        buildOptions();
        buildSummary();
        for (const auto& entry:cases) {
            if (entry.first>=0 && scenario->findData(entry.first)<0)
                scenario->addItem(entry.second.isEmpty()?QString("方案 %1").arg(entry.first+1):entry.second,entry.first);
        }
        if (scenario->count()==0)
            scenario->addItem("当前方案",std::max(active,0));
        if (active>=0 && scenario->findData(active)<0)
            scenario->addItem(QString("方案 %1").arg(active+1),active);
        scenario->setCurrentIndex(std::max(0,scenario->findData(active)));
        format->setCurrentIndex(std::max(0,format->findData(int(initial))));
        updating=false;
        reload();
    }

    QComboBox* scenarioSelector() const {return scenario;}
    int scenarioId() const {return selectedId();}
    Snapshot selectedSnapshot() const {
        const auto data=ui.query(selectedId());
        return current==runKey(selectedId(),data) && data.valid(selectedId())?data:Snapshot{};
    }

    void refresh() {
        if (updating) return;
        QScopedValueRollback<bool> guard(updating,true);
        const int id=selectedId();
        const auto data=ui.query(id);
        write->setEnabled(false);
        preview->setRowCount(0);
        stamp->clear();
        NativeLoadExportOptions o;
        std::vector<NativeLoadRequest> items;
        QString issue=options(data,items,o);
        bool visible=false;
        if (issue.isEmpty() && data.valid(id)) {
            // 未填写节点号时仍可看同一组分量，写出前再检查每个目标节点。
            NativeLoadPreview p;
            auto check=o;
            if (o.format!=NativeLoadFormat::Csv) {
                std::set<int> ids;
                for (const auto& load:items) {
                    if (load.nodeId<1) {issue="请填写已选载荷的节点号。";break;}
                    if (!ids.insert(load.nodeId).second) {issue=QString("节点 %1 重复，请分别指定。").arg(load.nodeId);break;}
                }
            }
            if (!issue.isEmpty()) check.format=NativeLoadFormat::Csv;
            QString error;
            visible=previewNativeLoadBatch(*data.input,*data.result,items,check,p,error);
            if (visible) showPreview(p,o);
            else issue=error;
        }
        summary->setRowVisible(stamp,visible);
        summary->setRowVisible(preview,visible);
        message(issue);
        write->setEnabled(visible && issue.isEmpty());
        extract->refreshLayout();
        basic->refreshLayout();
        updateGeometry();
    }
};
// 全量通道导出只从当前选择的运行快照读数，和连接点载荷保持相同的方案。
inline Group* historyGroup(QWidget* parent,LoadPage* page,const std::function<void(QPushButton*,bool)>& style)
{
    auto* group=new Group(QStringLiteral("求解通道"),parent);
    auto* info=new QLabel(group);
    info->setObjectName("mxHistoryInfo");
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto* button=new QPushButton(QStringLiteral("导出全部通道…"),group);
    button->setObjectName("mxHistoryCsv");
    button->setToolTip("每帧一行，保留时间和单位。缺失值留空。");
    style(button,true);
    auto* detail=new QLabel(group);
    detail->setObjectName("mxHistoryStatus");
    detail->setTextFormat(Qt::PlainText);
    detail->setWordWrap(true);
    detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    group->addRow(info);
    group->addRow(button);
    group->addRow(detail);
    const auto refresh=[=] {
        const auto data=page->selectedSnapshot();
        detail->clear();
        const bool valid=data.valid(page->scenarioId());
        button->setEnabled(valid && !data.result->channels.empty());
        if (valid) {
            const auto& r=*data.result;
            info->setText(QString("%1 个通道，%2 帧\n%3 至 %4 s%5").arg(r.channels.size()).arg(r.frames.size())
                .arg(r.frames.front().seconds,0,'g',8).arg(r.frames.back().seconds,0,'g',8)
                .arg(r.complete()?QString():QStringLiteral("（部分结果）")));
        } else info->setText("此方案没有可用结果，请先求解。");
        group->refreshLayout();
    };
    QObject::connect(page->scenarioSelector(),qOverload<int>(&QComboBox::currentIndexChanged),group,refresh);
    QObject::connect(button,&QPushButton::clicked,group,[=]{
        const auto data=page->selectedSnapshot();
        const int id=page->scenarioId();
        if (!data.valid(id)) {refresh();return;}
        const auto expected=data.result->runId;
        QPointer<QWidget> alive(group);
        auto path=QFileDialog::getSaveFileName(group->window(),"导出全部通道","history.csv","CSV 数据表 (*.csv)");
        if (!alive || path.isEmpty()) return;
        if (QFileInfo(path).suffix().isEmpty()) path+=".csv";
        const auto now=page->selectedSnapshot();
        if (id!=page->scenarioId() || !now.valid(id) || now.result->runId!=expected) {
            refresh();
            detail->setText("求解结果已改变，请重新选择。");
            group->refreshLayout();
            return;
        }
        std::size_t missing=0;
        QString error;
        if (!exportChannelHistoryCsv(path,*now.result,missing,error)) detail->setText(error);
        else {
            auto text=QString("已保存 %1").arg(QFileInfo(path).fileName());
            if (missing) text+=QString("，%1 个缺失值已留空。").arg(missing);
            detail->setText(text);
        }
        group->refreshLayout();
    });
    refresh();
    return group;
}
} // namespace MxLoadUi
