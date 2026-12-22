#pragma once
#include "UiMetrics.h"
#include "MxParameterMatch.h"
#include "UiPalette.h"
#include <QCheckBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <functional>

namespace MotionParameterUi {

using Target=MotionOcc::ThreeDimParamTarget;
using TargetMap=QMap<QString,Target>;
using Claims=QMap<QString,QString>;

inline QString kindName(const QString& key)
{
    static const QMap<QString,QString> labels{
        {"hydraulicCylinders","液压缸"},{"hydraulicNodes","液压节点"},{"hydraulicComponents","液压元件"},
        {"proportionalValves","比例阀"},{"servoValves","伺服阀"},{"electricMotors","电机"},
        {"powerSupplies","电源"},{"inverters","逆变器"},{"controllers","控制器"},
        {"drives","驱动"},{"springs","弹簧"},{"emaActuators","机电作动器"},
        {"ehaActuators","电液作动器"},{"vectorForces","力元"}
    };
    return labels.value(key.section(':',0,0),QStringLiteral("对象"));
}

inline void fitColumns(QTableWidget* table)
{
    table->setColumnHidden(2,true);
    table->setColumnHidden(4,true);
    auto* header=table->horizontalHeader();
    header->setStretchLastSection(false);
    header->setMinimumSectionSize(36);
    for (int col:{0,1,3}) header->setSectionResizeMode(col,QHeaderView::Stretch);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setWordWrap(false);
    table->horizontalHeaderItem(3)->setToolTip(
        QStringLiteral("源单位用于解释当前值和上下限。更改声明时保留输入数字。可在当前值中直接输入 40 mm。"));
}

// 小窗口中优先保留已有参数、同步开关和操作行，新建空模型仍显示来源。
template<class Section>
void fitSource(Section* source,QTableWidget* parameters,QWidget* lastAction)
{
    QPointer<QWidget> anchor=lastAction;
    QPointer<QTableWidget> table=parameters;
    QTimer::singleShot(25,source,[source,anchor,table]{
        if(!anchor || !table || !table->rowCount() || !table->isVisible())return;
        for(auto* p=table->parentWidget();p;p=p->parentWidget()){
            auto* scroll=qobject_cast<QAbstractScrollArea*>(p);
            if(!scroll)continue;
            auto* view=scroll->viewport();
            if(!view->isAncestorOf(anchor.data()))continue;
            const int needed=anchor->mapTo(view,anchor->rect().bottomLeft()).y()+MxFunctions::UiMetrics::rowGap();
            if(needed>view->height())source->setExpanded(false);
            return;
        }
    });
}

inline void revealControls(QWidget* first,QWidget* last)
{
    if(!last->isVisible() || !first->isVisible())return;
    for(auto* p=last->parentWidget();p;p=p->parentWidget()){
        auto* area=qobject_cast<QAbstractScrollArea*>(p);
        if(!area)continue;
        auto* viewport=area->viewport();
        if(!viewport->isAncestorOf(first) || !viewport->isAncestorOf(last))continue;
        auto* bar=area->verticalScrollBar();
        if(!bar || !bar->maximum())continue;
        const int gap=MxFunctions::UiMetrics::rowGap();
        const int bottom=last->mapTo(viewport,last->rect().bottomLeft()).y()+gap+1;
        const int top=first->mapTo(viewport,QPoint()).y()-gap;
        if(bottom>viewport->height())bar->setValue(bar->value()+bottom-viewport->height());
        else if(top<0 && bottom-top<=viewport->height())bar->setValue(bar->value()+top);
    }
}

inline void configurePorts(QTableWidget* table)
{
    table->setHorizontalHeaderLabels({"端口名","单位","三维通道","说明"});
    const QStringList hints={"外部模型中的信号名。输入和输出由当前页签区分。","源模型声明的物理单位。",
                             "与端口相连的三维测量或控制通道。","端口的物理含义或使用条件。"};
    for(int col=0;col<hints.size();++col)table->horizontalHeaderItem(col)->setToolTip(hints[col]);
    auto* header=table->horizontalHeader();
    header->setMinimumSectionSize(34);
    header->setStretchLastSection(false);
    header->setSectionResizeMode(QHeaderView::Stretch);
    header->setSectionResizeMode(2,QHeaderView::Stretch);
    for(int col:{0,1,3}){
        header->setSectionResizeMode(col,QHeaderView::Interactive);
        const int extra=col==0?18:col==1?15:24;
        header->resizeSection(col,table->fontMetrics().horizontalAdvance(table->horizontalHeaderItem(col)->text())+extra);
    }
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setWordWrap(false);
    table->setMinimumHeight(MxFunctions::UiMetrics::controlHeight()*4+8);
}

inline void fillPort(QTableWidget* table,int row,const QString& name,const QString& unit,const QString& channel,
                     const QString& description,const QString& type)
{
    int col=0;
    for(const auto& text:{name,unit,channel,description}) {
        auto* item=new QTableWidgetItem(text);
        if(!col)item->setData(Qt::UserRole,type);
        QString note=text;
        if(!col && !type.isEmpty())note+="\n数据类型　"+type;
        item->setToolTip(note.isEmpty()?table->horizontalHeaderItem(col)->toolTip():note);
        table->setItem(row,col++,item);
    }
}

inline void observePortSelection(QTabWidget* tabs,QPushButton* add,QPushButton* remove)
{
    add->setObjectName("mxAddImportPort");
    remove->setObjectName("mxRemoveImportPort");
    add->setToolTip("在当前页签添加端口。");
    remove->setToolTip("删除当前页签中选中的端口及其通道映射。");
    auto update=[=]{
        auto* table=qobject_cast<QTableWidget*>(tabs->currentWidget());
        remove->setEnabled(table && !table->selectionModel()->selectedRows().isEmpty());
    };
    for(int i=0;i<tabs->count();++i)if(auto* table=qobject_cast<QTableWidget*>(tabs->widget(i))){
        QObject::connect(table->selectionModel(),&QItemSelectionModel::selectionChanged,remove,update);
        QObject::connect(table,&QTableWidget::cellChanged,table,[table](int row,int col){
            auto* item=table->item(row,col);
            if(!item)return;
            const QSignalBlocker guard(table);
            auto note=item->text();
            const auto type=item->data(Qt::UserRole).toString();
            if(!col && !type.isEmpty())note+="\n数据类型　"+type;
            item->setToolTip(note.isEmpty()?table->horizontalHeaderItem(col)->toolTip():note);
        });
    }
    QObject::connect(tabs,&QTabWidget::currentChanged,remove,update);
    update();
}

inline void selectNewPort(QTabWidget* tabs)
{
    auto* table=qobject_cast<QTableWidget*>(tabs->currentWidget());
    if(!table || !table->rowCount())return;
    table->setCurrentCell(table->rowCount()-1,0,QItemSelectionModel::ClearAndSelect|QItemSelectionModel::Rows);
    table->scrollToItem(table->currentItem());
}

inline QString objectLabel(const Target& t)
{
    const auto name=t.displayLabel.section(" · ",0,-2).trimmed();
    return (name.isEmpty()?t.category:name)+"  "+kindName(t.bindingKey)+" #"+t.bindingKey.section(':',1,1);
}

inline QString fieldLabel(const Target& t)
{
    return t.displayLabel.section(" · ",-1).trimmed();
}

inline void setupInspection(QTableWidget* table)
{
    table->setObjectName("mxParameterDetails");
    table->verticalHeader()->hide();
    table->setHorizontalHeaderLabels({"参数名","类别","当前值","默认值","源单位","三维目标","换算结果","说明与范围"});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setWordWrap(false);
    table->horizontalHeader()->setStretchLastSection(true);
    const int h=MxFunctions::UiMetrics::controlHeight();
    table->verticalHeader()->setDefaultSectionSize(h);
    int col=0;
    for(int size:{103,75,84,74,62,211,221,114})table->setColumnWidth(col++,size*h/26);
    table->horizontalHeaderItem(2)->setToolTip("双击修改当前值。源单位和三维目标可在参数栏中修改。");
}

template<class Item>
void inspectionRow(QTableWidget* table,int row,const Item& p,bool modified,const TargetMap& targets)
{
    const auto key=MotionOcc::ParameterExchange::canonicalKey(p.targetBinding);
    const auto target=targets.value(key);
    const auto result=MotionOcc::previewBoundParameter(target,p.currentValue,p.unit);
    const auto targetLabel=key.isEmpty()?QString("未绑定"):(target.bindingKey.isEmpty()?key:
        objectLabel(target)+" · "+fieldLabel(target));
    const auto value=key.isEmpty()?QString():(result.valid?result.summary:result.error);
    QString info=p.description;
    if(!p.minValue.isEmpty()) info+="  下限 "+p.minValue;
    if(!p.maxValue.isEmpty()) info+="  上限 "+p.maxValue;
    int col=0;
    const auto category=(p.category.isEmpty() || p.category.contains("其他") || p.category.contains("其它")) &&
        !target.bindingKey.isEmpty()?kindName(key):p.category;
    for(const auto& text:{p.name,category,p.currentValue,p.defaultValue,p.unit,targetLabel,value,info}){
        auto* item=new QTableWidgetItem(text);
        if(col!=2)item->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEnabled);
        if(modified && (col==0 || col==2))item->setForeground(QColor(MxFunctions::UiPalette::focusHex()));
        if(col==6 && !key.isEmpty() && !result.valid)item->setForeground(QColor(MxFunctions::UiPalette::errorHex()));
        item->setToolTip((col==0 && modified?QStringLiteral("已修改　"):QString())+text);
        table->setItem(row,col++,item);
    }
}

// 保存完整绑定键。名称只用于显示和检索，目标的相容性与实际写回使用同一换算器。
class Picker final:public QWidget
{
    using Metrics=MxFunctions::UiMetrics;
    using Palette=MxFunctions::UiPalette;
    QLabel *summary,*candidate;
    QWidget *buttons,*editor;
    QPushButton *pick,*clear,*apply,*cancel;
    QLineEdit* search;
    QTreeWidget* tree;
    QCheckBox* compatible;
    QShortcut* escape;
    TargetMap targets;
    Claims occupied;
    QString key,source,value,unit;
    bool active=false;
public:
    std::function<void(const QString&)> change;
    std::function<void()> relayout;

    explicit Picker(QWidget* parent,const QString& previewId):QWidget(parent)
    {
        setObjectName("mxParameterPicker");
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto* base=vertical(this);
        summary=label(this,previewId);
        base->addWidget(summary);
        buttons=new QWidget(this);
        pick=button(buttons,"选择目标","mxChooseParameterTarget","按对象和属性选择三维目标。双击参数名也可打开。");
        clear=button(buttons,"解除绑定","mxUnbindParameter","仅移除当前参数与三维目标的关联。三维模型中的值保持不变。");
        pair(buttons,pick,clear);
        base->addWidget(buttons);

        editor=new QWidget(this);
        auto* inner=vertical(editor);
        search=new QLineEdit(editor);
        search->setObjectName("mxTargetSearch");
        search->setPlaceholderText("搜索对象、编号或属性");
        search->setToolTip("可按对象名、编号、属性名和单位筛选。");
        search->setClearButtonEnabled(true);
        inner->addWidget(search);
        compatible=new QCheckBox("仅显示量纲相符的目标",editor);
        compatible->setObjectName("mxTargetCompatible");
        compatible->setToolTip("按源单位筛选。源单位为空时按目标单位预览，请先核对读数。");
        compatible->setChecked(true);
        inner->addWidget(compatible);
        tree=new QTreeWidget(editor);
        tree->setObjectName("mxTargetTree");
        tree->setHeaderHidden(true);
        tree->setIndentation(Metrics::bodyFontSize()+2);
        tree->setUniformRowHeights(true);
        tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tree->setSelectionMode(QAbstractItemView::SingleSelection);
        tree->setFixedHeight(6*Metrics::controlHeight());
        tree->setToolTip("选择属性后核对当前值与换算结果。按 Esc 可放弃更换。");
        inner->addWidget(tree);
        candidate=label(editor,"mxTargetPreview");
        inner->addWidget(candidate);
        auto* actions=new QWidget(editor);
        cancel=button(actions,"取消","mxTargetCancel","取消本次选择，保留原绑定。");
        apply=button(actions,"绑定","mxTargetApply","保存当前映射。写回模型前可继续核对其他参数。");
        pair(actions,cancel,apply);
        inner->addWidget(actions);
        base->addWidget(editor);
        editor->hide();
        escape=new QShortcut(QKeySequence(Qt::Key_Escape),editor);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        connect(escape,&QShortcut::activated,this,[this]{closeEditor(true);});
        connect(pick,&QPushButton::clicked,this,[this]{openEditor();});
        connect(clear,&QPushButton::clicked,this,[this]{if(active && !key.isEmpty() && change) change({});});
        connect(cancel,&QPushButton::clicked,this,[this]{closeEditor(true);});
        connect(search,&QLineEdit::textChanged,this,[this]{populate();});
        connect(compatible,&QCheckBox::toggled,this,[this]{populate();});
        connect(tree,&QTreeWidget::currentItemChanged,this,[this]{preview();});
        connect(apply,&QPushButton::clicked,this,[this]{
            const auto next=selected();
            if(!active || next.isEmpty() || !apply->isEnabled() || !change)return;
            closeEditor(false);
            change(next);
        });
        reset();
    }

    void reset()
    {
        closeEditor(false);
        active=false;
        key.clear();
        pick->setEnabled(false);
        clear->setEnabled(false);
        display(summary,QStringLiteral("请选择参数。"));
    }

    void select(const QString& name,const QString& raw,const QString& sourceUnit,
                const QString& current,const TargetMap& available,const Claims& used)
    {
        closeEditor(false);
        active=true;source=name;value=raw;unit=sourceUnit;key=current;
        targets=available;occupied=used;
        pick->setEnabled(!targets.isEmpty());
        pick->setText(key.isEmpty()?"选择目标":"更换目标");
        clear->setEnabled(!key.isEmpty());
        if(key.isEmpty()) display(summary,source+"　未绑定");
        else {
            const auto t=targets.value(key);
            const auto result=MotionOcc::previewBoundParameter(t,value,unit);
            if(occupied.contains(key)) display(summary,source+" 与 "+occupied[key]+" 绑定了同一目标。",true);
            else if(!result.valid) display(summary,source+"　"+result.error,true);
            else display(summary,objectLabel(t)+" · "+fieldLabel(t)+"\n"+result.summary);
        }
    }

    void revealSummary() { if(editor->isHidden())requestSpace(true); }

    void openEditor()
    {
        if(!active || !pick->isEnabled())return;
        const QSignalBlocker blocked(search);
        search->clear();
        buttons->hide();
        editor->show();
        apply->setText(key.isEmpty()?"绑定":"替换");
        populate();
        search->setFocus(Qt::OtherFocusReason);
        requestSpace(true);
    }

private:
    static QVBoxLayout* vertical(QWidget* parent)
    {
        auto* layout=new QVBoxLayout(parent);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(Metrics::rowGap());
        return layout;
    }
    static void pair(QWidget* parent,QWidget* a,QWidget* b)
    {
        auto* row=new QHBoxLayout(parent);
        row->setContentsMargins(0,0,0,0);
        row->setSpacing(Metrics::rowGap());
        row->addWidget(a,1);row->addWidget(b,1);
    }
    static QLabel* label(QWidget* parent,const QString& name)
    {
        auto* display=new QLabel(parent);
        display->setObjectName(name);
        display->setWordWrap(true);
        display->setTextFormat(Qt::PlainText);
        display->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        display->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return display;
    }
    static QPushButton* button(QWidget* parent,const QString& title,const QString& name,const QString& tip)
    {
        auto* b=new QPushButton(title,parent);
        b->setObjectName(name);b->setToolTip(tip);
        b->setAutoDefault(false);
        b->setMinimumHeight(Metrics::controlHeight());
        return b;
    }
    void display(QLabel* label,const QString& text,bool warning=false)
    {
        label->setText(text);label->setToolTip(text);
        label->setStyleSheet("color:"+(warning?Palette::errorHex():Palette::textHex()));
        label->setMinimumHeight(qMax(label->fontMetrics().lineSpacing()*2,label->heightForWidth(qMax(136,width()))));
        requestSpace(false);
    }
    void requestSpace(bool reveal)
    {
        if(!reveal && property("layoutPending").toBool())return;
        setProperty("layoutPending",true);
        QTimer::singleShot(0,this,[this,reveal]{
            setProperty("layoutPending",false);
            if(!isVisible())return;
            for(auto* text:{summary,candidate}) if(text->isVisible())
                text->setMinimumHeight(qMax(text->fontMetrics().lineSpacing()*2,text->heightForWidth(qMax(1,width()))));
            updateGeometry();
            if(relayout)relayout();
            if(!reveal)return;
            // 分组按内容高度异步刷新，等外层滚动范围更新再定位。
            QTimer::singleShot(26,this,[this]{
                if(editor->isHidden())revealControls(summary,buttons);
                else revealControls(search,apply);
            });
        });
    }
    void resizeEvent(QResizeEvent* e) override { QWidget::resizeEvent(e);requestSpace(false); }
    void closeEditor(bool returnFocus)
    {
        if(editor->isHidden())return;
        editor->hide();buttons->show();
        if(returnFocus)pick->setFocus(Qt::OtherFocusReason);
        requestSpace(true);
    }
    QString selected() const
    {
        const auto* item=tree->currentItem();
        return item?item->data(0,Qt::UserRole).toString():QString();
    }
    void populate()
    {
        const auto token=search->text().trimmed();
        const QSignalBlocker locked(tree);
        tree->clear();
        QMap<QString,QTreeWidgetItem*> objects;
        QTreeWidgetItem* current=nullptr;
        for(const auto& t:targets) {
            const auto owner=t.bindingKey.section(':',0,1);
            const auto object=objectLabel(t);
            if(!token.isEmpty() && !(object+' '+t.displayLabel+' '+t.unit+' '+t.bindingKey).contains(token,Qt::CaseInsensitive))continue;
            if(compatible->isChecked() && !MotionOcc::previewBoundParameter(t,"1",unit).valid)continue;
            if(!objects.contains(owner)) {
                auto* host=new QTreeWidgetItem(tree,{object});
                host->setData(0,Qt::UserRole+1,owner);
                host->setToolTip(0,t.category+" · "+object);
                objects[owner]=host;
            }
            auto* row=new QTreeWidgetItem(objects[owner],{fieldLabel(t)+"  ["+t.unit+"]"});
            row->setData(0,Qt::UserRole,t.bindingKey);
            QString tip=object+" · "+fieldLabel(t)+"\n当前 "+QString::number(t.currentVal,'g',10)+" "+t.unit;
            if(occupied.contains(t.bindingKey))tip+="\n已绑定 "+occupied.value(t.bindingKey);
            row->setToolTip(0,tip);
            if(t.bindingKey==key)current=row;
        }
        for(auto* object:objects)
            object->setExpanded(!token.isEmpty() || objects.size()<=3 || (current && current->parent()==object));
        if(current) {
            tree->setCurrentItem(current);
            tree->scrollToItem(current,QAbstractItemView::PositionAtCenter);
        }
        preview();
    }
    void preview()
    {
        const QString id=selected();
        apply->setEnabled(false);
        if(id.isEmpty()) {
            display(candidate,tree->topLevelItemCount()?QStringLiteral("选择三维属性。"):QStringLiteral("没有匹配的三维属性。"));
            return;
        }
        const auto t=targets.value(id);
        const auto check=MotionOcc::previewBoundParameter(t,value,unit);
        if(occupied.contains(id))display(candidate,"已绑定 "+occupied.value(id)+"，请先解除原绑定。",true);
        else if(!check.valid)display(candidate,check.error,true);
        else {
            const auto current=QString::number(t.currentVal,'g',10)+" "+t.unit;
            display(candidate,check.summary+"\n模型当前值  "+current);
            apply->setEnabled(id!=key);
        }
    }
};
} // namespace MotionParameterUi
