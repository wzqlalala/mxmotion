#pragma once
#include "UiMetrics.h"
#include <QEvent>
#include "MotionFunctionTemplates.h"
#include "mFoldSection.h"
#include <QTimer>
#include <QSet>
#include <QAbstractItemView>
#include <QMap>
#include <QRegularExpression>
#include "NativePhysicalInput.h"
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTextDocument>
#include <QToolTip>
#include <QPointer>
#include <functional>

namespace MxFormulaUi {
inline void usePanelFont(QPlainTextEdit* edit)
{
    QFont font=edit->font();
    font.setFamily(MxFunctions::UiMetrics::uiFontFamily());
    font.setPixelSize(MxFunctions::UiMetrics::bodyFontSize());
    font.setWeight(QFont::Normal);
    edit->setFont(font);
    edit->document()->setDefaultFont(font);
}

// 与完整函数编辑器共用求解器变量表。保留原函数分类和插入操作，切换分类无需离开当前属性面板。
class InputCatalog final : public QObject {
    using Variable=MotionOcc::PhysicalInputVariable;
    using Provider=std::function<QVector<Variable>()>;
    static constexpr int GroupRole=Qt::UserRole+61;
    static constexpr int KeyRole=Qt::UserRole+62;
    QWidget* owner;
    QComboBox* groups;
    QComboBox* choices;
    QPushButton* insert;
    QBoxLayout* choiceRow=nullptr;
    int choiceStretch=0;
    int buttonLimit=0,buttonMinimum=0;
    bool onSeedRow=false;
    QPlainTextEdit* edit;
    QLineEdit* seed;
    QWidget* seedBox;
    Provider provider;
    const int fixedGroups;
    QMap<QString,QVector<Variable>> catalog;
    QString savedHint;
    bool shown=false,updating=false;

    static constexpr int FamilyRole=Qt::UserRole+63;
    struct Family {
        QString name,owner,ownerLabel,base,labels;
        QVector<Variable> values;
    };
    QVector<Family> active;
    QLineEdit* filter=nullptr;
    QComboBox *objects=nullptr,*axis=nullptr;
    QWidget* componentRow=nullptr;
    QLabel* error=nullptr;
    QString selectedSeedKey;
    bool queued=false;
    QString category()const{return groups->currentData(GroupRole).toString();}
    void resizePanel() {
        if(queued)return;
        queued=true;
        QTimer::singleShot(0,this,[this]{
            queued=false;owner->updateGeometry();
            for(auto* p=owner->parentWidget();p;p=p->parentWidget())
                if(auto* fold=qobject_cast<MechMainWindow::FoldSection*>(p)){fold->refreshLayout();break;}
        });
    }
    void note(const QString& value={}) {
        error->setText(value);error->setVisible(!value.isEmpty());resizePanel();
    }
    const Family* family()const {
        const int index=choices->currentData(FamilyRole).toInt();
        if(category().isEmpty() || !choices->currentData(FamilyRole).isValid() ||
           index<0 || index>=active.size())return nullptr;
        return &active[index];
    }
    const Variable* selected()const {
        const auto* f=family();
        if(!f || f->values.isEmpty())return nullptr;
        int part=f->values.size()==1?0:axis->currentData().toInt();
        return part>=0 && part<f->values.size()?&f->values[part]:nullptr;
    }
    static bool allowed(const Variable& v){return v.unavailable.isEmpty() || v.canDelay;}
    static QString help(const Variable& v) {
        QString out=v.title+"  "+v.key;
        if(!v.unit.isEmpty())out+=" ("+v.unit+")";
        if(v.constant)out+="\n"+QString::number(v.value,'g',9)+" "+v.unit;
        if(!v.unavailable.isEmpty())out+="\n"+v.unavailable;
        if(v.canDelay && !v.unavailable.isEmpty())out+="。可读取上一个已完成步的值。";
        return out;
    }
    static void limitList(QComboBox* box){
        int w=0;
        for(int i=0;i<box->count();++i)
            w=qMax(w,box->fontMetrics().horizontalAdvance(box->itemText(i))+44);
        box->view()->setMinimumWidth(qMin(w,38*MxFunctions::UiMetrics::bodyFontSize()));
    }
    void selectInput(){
        if(updating)return;
        const auto* v=selected();
        const bool delay=v && !v->unavailable.isEmpty() && v->canDelay;
        if(choiceRow && delay!=onSeedRow) {
            onSeedRow=delay;
            if(delay) {
                choiceRow->removeWidget(insert);
                seedBox->layout()->addWidget(insert);
                insert->setText(QStringLiteral("插入上一步"));
                insert->setFixedWidth(insert->fontMetrics().horizontalAdvance(insert->text())+16);
            } else {
                seedBox->layout()->removeWidget(insert);
                choiceRow->addWidget(insert,choiceStretch);
                insert->setText(QStringLiteral("插入"));
                insert->setMinimumWidth(0);
                insert->setMaximumWidth(buttonLimit);
                insert->setMinimumWidth(buttonMinimum);
            }
            insert->show();
        }
        seedBox->setVisible(delay);
        note();
        if(delay){
            if(selectedSeedKey!=v->key)seed->clear();
            selectedSeedKey=v->key;
            seed->setPlaceholderText(v->unit.isEmpty()?QStringLiteral("1"):v->unit);
            seed->setToolTip(QStringLiteral("首步使用此值，后续使用上一步结果。可填写带单位的值。"));
        }
        if(category().isEmpty()){
            insert->setEnabled(choices->count()>0);
            insert->setToolTip(savedHint);
            choices->setToolTip(choices->currentData(Qt::ToolTipRole).toString());
            return;
        }
        const auto tip=v?help(*v):QString();
        choices->setToolTip(tip);axis->setToolTip(tip);
        insert->setEnabled(v && allowed(*v));
        insert->setToolTip(v?(delay?QStringLiteral("插入上一步结果\n"):QStringLiteral("在光标处插入\n"))+tip:"请选择可用的模型变量。");
        if(v && !allowed(*v))note(v->unavailable);
        if(!v && !filter->text().isEmpty())note("未找到匹配的变量。");
    }
    void selectFamily(const QString& preferred={}) {
        if(updating)return;
        auto* f=family();
        const bool vector=f && f->values.size()>1;
        componentRow->setVisible(vector);
        QSignalBlocker lock(axis);axis->clear();
        if(vector) {
            const QStringList order{"X","Y","Z","Mag"};
            int best=0;
            for(const auto& name:order)for(int i=0;i<f->values.size();++i) {
                const auto& v=f->values[i];
                if(!v.key.endsWith("_"+name))continue;
                const int j=axis->count();
                axis->addItem(name=="Mag"?QStringLiteral("幅值"):name,i);
                axis->setItemData(j,v.key,KeyRole);
                axis->setItemData(j,help(v),Qt::ToolTipRole);
                if(v.key==preferred)best=j;
            }
            axis->setCurrentIndex(best);
        }
        selectInput();
    }
    void selectObject(const QString& preferred={}) {
        if(updating || category().isEmpty())return;
        const QString obj=objects->currentData().toString();
        objects->setToolTip(objects->currentText());
        {
            QSignalBlocker block(choices);choices->clear();
            int best=-1;
            for(int i=0;i<active.size();++i) {
                const auto& f=active[i];
                if(f.owner!=obj || f.values.isEmpty())continue;
                const auto& v=f.values.front();
                const auto unit=v.unit.isEmpty()?QString():QStringLiteral(" (%1)").arg(v.unit);
                const auto id=f.owner.isEmpty() && f.base.startsWith("S")?f.base+"  ":QString();
                const int row=choices->count();
                choices->addItem(id+f.name+unit);
                choices->setItemData(row,v.key,KeyRole);
                choices->setItemData(row,i,FamilyRole);
                choices->setItemData(row,help(v),Qt::ToolTipRole);
                if(!allowed(v)) {
                    if(auto* m=qobject_cast<QStandardItemModel*>(choices->model()))
                        if(auto* item=m->item(row))item->setEnabled(false);
                } else if(best<0 || f.base==preferred || (!preferred.isEmpty() && f.labels.contains("\n"+preferred+"\n")))best=row;
            }
            choices->setCurrentIndex(best<0 && choices->count()?0:best);
            limitList(choices);
        }
        selectFamily(preferred);
    }
    void fill(const QString& preferred={}){
        if(updating)return;
        const auto key=category();
        objects->hide();componentRow->hide();
        active.clear();
        if(key.isEmpty()){filter->hide();selectInput();return;}
        const auto& rows=catalog[key];
        filter->setVisible(rows.size()>8);
        const auto phrase=rows.size()>8?filter->text().trimmed():QString();
        const bool split=key=="运动体" || key=="标记点" || key=="运动副" || key=="驱动";
        QMap<QString,int> families;
        QSet<QString> vectors;
        static const QRegularExpression tail(QStringLiteral("_(X|Y|Z|Mag)$"));
        for(const auto& v:rows)if(v.key.endsWith("_X") && !v.key.startsWith("P_"))
            vectors.insert(v.key.left(v.key.size()-2));
        QString wanted=preferred;
        for(const auto& v:rows) {
            if(vectors.contains(v.key)) {
                if(v.key==preferred)wanted=v.key+"_"+(v.title.endsWith("模值")?"Mag":v.title.section(" · ",-1));
                continue;
            }
            QString base=v.key;
            const auto match=tail.match(base);
            auto name=v.title;
            if(match.hasMatch() && vectors.contains(base.left(match.capturedStart()))) {
                base.truncate(match.capturedStart());name=name.section(" · ",0,-2);
            }
            if(!families.contains(base)) {
                Family f;f.base=base;f.name=name.isEmpty()?base:name;
                if(split && name.contains(" · ")) {
                    f.owner=base.section('_',0,0);f.ownerLabel=name.section(" · ",0,-2);
                    f.name=name.section(" · ",-1);
                    if(f.name=="反力" && key=="运动副")f.name="基本体反力";
                    if(f.name=="反力矩" && key=="运动副")f.name="基本体反力矩";
                }
                families[base]=active.size();active.push_back(f);
            }
            auto& f=active[families[base]];f.values<<v;f.labels+="\n"+v.key+"\n";
        }
        int first=0;
        QString activeKey=wanted;
        QMap<QString,int> targets;
        {
            QSignalBlocker lock(objects);objects->clear();
            for(int i=0;i<active.size();++i) {
                auto& f=active[i];
                if(!phrase.isEmpty()){
                    bool found=false;
                    for(const auto& v:f.values) {
                        if(!matches(f.name+" "+v.key+" "+v.title+" ("+v.unit+")",phrase))continue;
                        if(!found && (activeKey.isEmpty() || v.key.compare(phrase,Qt::CaseInsensitive)==0))activeKey=v.key;
                        found=true;
                    }
                    if(!found){f.values.clear();continue;}
                }
                if(!targets.contains(f.owner)){
                    const int j=objects->count();targets.insert(f.owner,j);
                    auto label=f.ownerLabel;
                    if(!label.startsWith(f.owner+" "))label=f.owner+"  "+label;
                    objects->addItem(label,f.owner);objects->setItemData(j,label,Qt::ToolTipRole);
                }
                if(!activeKey.isEmpty() && (f.base==activeKey || f.labels.contains("\n"+activeKey+"\n")))first=targets.value(f.owner);
            }
            if(objects->count())objects->setCurrentIndex(first);
            objects->setVisible(split && objects->count()>0 && !objects->currentData().toString().isEmpty());
            limitList(objects);
        }
        selectObject(activeKey);
    }
    void refresh(){
        if(updating)return;

        const auto oldGroup=category(),oldKey=selected()?selected()->key:QString();
        const auto previousSeed=seed->text();
        const auto inputs=provider();
        QStringList order;
        catalog.clear();
        for(const auto& v:inputs){
            if(!catalog.contains(v.category))order<<v.category;
            catalog[v.category].append(v);
        }
        QStringList priority{QStringLiteral("测量"),QStringLiteral("全局参数"),QStringLiteral("运动体"),
                             QStringLiteral("标记点"),QStringLiteral("运动副"),QStringLiteral("驱动")};
        for(const auto& value:order)if(!priority.contains(value))priority<<value;
        const auto text=edit->toPlainText();
        QString preferred=oldKey;
        QString selectedGroup=oldGroup;
        if(!shown){
            for(const auto& name:priority){
                if(!catalog.contains(name))continue;
                for(const auto& v:catalog[name]){
                    if(v.key.isEmpty() || !text.contains(v.key))continue;
                    if(!text.contains(QRegularExpression("(?<![a-zA-Z_0-9])"+QRegularExpression::escape(v.key)+"(?![a-zA-Z_0-9])")))continue;
                    if(v.key.size()>preferred.size()){preferred=v.key;selectedGroup=name;}
                }
            }
            if(selectedGroup.isEmpty() && owner->property("mxPreferVariables").toBool() && catalog.contains(QStringLiteral("测量")))
                selectedGroup=QStringLiteral("测量");
            shown=true;
        }
        updating=true;
        {
            QSignalBlocker block(groups);
            while(groups->count()>fixedGroups)groups->removeItem(groups->count()-1);
            for(const auto& group:priority){
                if(!catalog.contains(group))continue;
                int i=groups->count();
                groups->addItem(group);
                groups->setItemData(i,group,GroupRole);
                if(selectedGroup==group)groups->setCurrentIndex(i);
            }
        }
        updating=false;
        if(!category().isEmpty()){
            fill(preferred);
            if(oldGroup==category() && selected() && selected()->key==oldKey && !seedBox->isHidden())
                seed->setText(previousSeed);
        }else if(!oldGroup.isEmpty()){
            {QSignalBlocker block(groups);groups->setCurrentIndex(-1);}
            groups->setCurrentIndex(0);
        }
    }
    void insertValue(){
        const auto* item=selected();
        if(!item)return;
        QString token=item->key;
        if(!item->unavailable.isEmpty()){
            if(!item->canDelay)return;
            const auto unit=item->unit.isEmpty()?QStringLiteral("1"):item->unit;
            QString error;double v=0;
            if(!MotionOcc::parsePhysicalValue(seed->text(),unit,v,error)){
                seed->setFocus();seed->selectAll();
                note(seed->text().trimmed().isEmpty()?QStringLiteral("请输入初值。"):error);
                return;
            }
            token="prev("+token+", "+QString::number(v,'g',16)+"["+unit+"])";
        }
        QPointer<QPlainTextEdit> target=edit;
        QTextCursor cursor=target->textCursor();
        cursor.insertText(token);
        if(target){target->setTextCursor(cursor);target->setFocus();}
    }
    bool eventFilter(QObject* watched,QEvent* event)override{
        if(watched==groups && (event->type()==QEvent::Show || event->type()==QEvent::MouseButtonPress))refresh();
        return false;
    }
public:
    InputCatalog(QWidget* panel,Provider variables):QObject(panel),owner(panel),
        groups(panel->findChild<QComboBox*>("mxFormulaGroup")),
        choices(panel->findChild<QComboBox*>("mxFormulaChoice")),
        insert(panel->findChild<QPushButton*>("mxFormulaInsert")),
        edit(panel->findChild<QPlainTextEdit*>("mxMotionExprEdit")),provider(std::move(variables)),
        fixedGroups(groups?groups->count():0)
    {
        auto* stack=qobject_cast<QVBoxLayout*>(panel->layout());
        if(!groups || !choices || !insert || !edit || !stack)return;
        savedHint=insert->toolTip();
        buttonMinimum=insert->minimumWidth();
        buttonLimit=insert->maximumWidth();
        for(int i=0;i<stack->count();++i) {
            auto* item=stack->itemAt(i);
            auto* row=qobject_cast<QBoxLayout*>(item->widget()?item->widget()->layout():item->layout());
            if(row && row->indexOf(insert)>=0) {
                choiceRow=row;
                choiceStretch=row->stretch(row->indexOf(insert));
                break;
            }
        }
        groups->setToolTip(QStringLiteral("选择函数或模型变量分类。输出量可用性取决于当前求解阶段。"));
        filter=new QLineEdit(panel);filter->setObjectName("mxFormulaSearch");
        filter->setClearButtonEnabled(true);filter->setPlaceholderText(QStringLiteral("查找名称、标识或单位"));
        filter->setToolTip(QStringLiteral("在当前分类中查找，可用空格分隔多个条件。"));
        filter->hide();
        objects=new QComboBox(panel);objects->setObjectName("mxFormulaObject");objects->hide();
        componentRow=new QWidget(panel);
        auto* parts=new QHBoxLayout(componentRow);parts->setContentsMargins(0,0,0,0);
        parts->addWidget(new QLabel(QStringLiteral("分量"),componentRow));
        axis=new QComboBox(componentRow);axis->setObjectName("mxFormulaComponent");
        parts->addWidget(axis,1);componentRow->hide();
        for(auto* box:{objects,axis}){
            box->setMinimumWidth(0);box->setMinimumContentsLength(4);
            box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            box->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        }
        error=new QLabel(panel);error->setTextFormat(Qt::PlainText);error->setWordWrap(true);
        error->setObjectName("mxFormulaMessage");error->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);error->hide();
        seedBox=new QWidget(panel);
        auto* row=new QHBoxLayout(seedBox);row->setContentsMargins(0,0,0,0);
        row->addWidget(new QLabel(QStringLiteral("首步初值"),seedBox));
        seed=new QLineEdit(seedBox);seed->setObjectName("mxFormulaSeed");
        seed->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        seed->setMinimumWidth(44);
        row->addWidget(seed,1);
        seedBox->hide();
        int pos=stack->indexOf(groups)+1;
        stack->insertWidget(pos++,filter);
        stack->insertWidget(pos++,objects);
        ++pos;
        stack->insertWidget(pos++,componentRow);
        stack->insertWidget(pos++,seedBox);
        stack->insertWidget(pos,error);
        connect(groups,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            if(updating)return;
            {QSignalBlocker block(filter);filter->clear();}
            fill();
        });
        connect(choices,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{selectFamily();});
        connect(objects,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{selectObject();});
        connect(axis,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{selectInput();});
        connect(filter,&QLineEdit::textChanged,this,[this]{fill();});
        connect(seed,&QLineEdit::textChanged,this,[this]{note();});
        connect(insert,&QPushButton::clicked,this,[this]{insertValue();});
        groups->installEventFilter(this);
        if(groups->isVisible())refresh();
    }
};
}

