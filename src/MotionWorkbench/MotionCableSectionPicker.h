#pragma once
#pragma execution_character_set("utf-8")
#include "Engine/NativeCableSectionUse.h"
#include "UiMetrics.h"
#include "MotionCableControls.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>
#include <utility>

namespace MxMotionExt {

// 显示和取消预览都不写模型。应用前重新读工程，防止把上次选择写到别的对象。
class MotionCableSectionPicker final : public QWidget {
    using Plan=MotionOcc::CableSectionUse::Plan;
    using Reader=std::function<QJsonObject()>;
    using Apply=std::function<bool(const QJsonObject&,const QJsonObject&)>;
    using Metrics=MxFunctions::UiMetrics;
    enum Source { Cable, Material, File };
    Reader readProject;
    Apply apply;
    std::function<void()> layoutChanged;
    const int id;
    QJsonObject original,source;
    QJsonArray entries;
    QString fileName;
    QByteArray fileBytes;
    Plan plan;
    QWidget *start=nullptr,*controls=nullptr;
    QComboBox *kind=nullptr,*items=nullptr;
    QPushButton *take=nullptr,*save=nullptr,*browse=nullptr,*accept=nullptr,*cancel=nullptr;
    QCheckBox* switchBeam=nullptr;
    QTableWidget* preview=nullptr;
    QLabel* message=nullptr;
    QVBoxLayout* box=nullptr;
    bool active=false;

    static QString filter() {return QStringLiteral("线缆截面 (*.mxsection.json)");}
    static QString sourceName(const QJsonObject& obj) {
        auto s=obj.value("name").toString().simplified();
        if (s.isEmpty()) s=QStringLiteral("未命名");
        return s+"  (#"+QString::number(obj.value("id").toInt())+")";
    }
    void refresh() {
        box->invalidate();
        updateGeometry();
        QTimer::singleShot(0,this,[this] {box->activate();updateGeometry();layoutChanged();});
    }
    void note(const QString& text) {
        message->setText(text);
        message->setToolTip(text);
        message->setVisible(!text.isEmpty());
        refresh();
    }
    static bool readBytes(const QString& file,QByteArray& bytes) {
        QFile in(file);
        if (!in.open(QIODevice::ReadOnly)) return false;
        bytes=in.read(MotionOcc::CableSectionFile::MaxFileBytes+1);
        return in.error()==QFile::NoError;
    }
    void store() {
        const auto snapshot=readProject();
        const auto row=MotionOcc::CableSectionUse::item(snapshot.value("flexibleCables").toArray(),id);
        if (row.isEmpty()) {note("当前线缆已变化，请重新打开。");return;}
        QJsonObject fields;
        QByteArray payload;
        QString why=MotionOcc::CableSectionFile::fromRow(row,fields);
        if (why.isEmpty()) why=MotionOcc::CableSectionFile::encode(fields,payload);
        if (!why.isEmpty()) {note(why);return;}
        QPointer<MotionCableSectionPicker> guard(this);
        auto path=QFileDialog::getSaveFileName(this,"另存线缆截面","线缆截面.mxsection.json",filter());
        if (!guard || path.isEmpty()) return;
        if (!path.endsWith(".mxsection.json",Qt::CaseInsensitive)) {
            path+=".mxsection.json";
            if (QFileInfo::exists(path)) {note("同名截面已存在，请在另存窗口中选择文件并确认。");return;}
        }
        const auto now=readProject();
        if (row!=MotionOcc::CableSectionUse::item(now.value("flexibleCables").toArray(),id)) {
            note("线缆已变化，请核对后重新另存。");return;
        }
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(payload)!=payload.size() || !out.commit()) {
            note("截面未保存。"+out.errorString());return;
        }
        note("已保存  "+QFileInfo(path).fileName());
    }
    void load() {
        QPointer<MotionCableSectionPicker> guard(this);
        const auto path=QFileDialog::getOpenFileName(this,"载入线缆截面",fileName,filter());
        if (!guard || !active || path.isEmpty() || kind->currentIndex()!=File) return;
        clearPreview();
        fileName=path;
        browse->setText("重新选择…");
        browse->setToolTip(QFileInfo(path).fileName());
        if (!readBytes(path,fileBytes)) {note("无法读取截面文件。");return;}
        const auto why=MotionOcc::CableSectionFile::decode(fileBytes,source);
        if (!why.isEmpty()) {note(why);return;}
        showPlan();
    }
    QString rowTitle(const QJsonObject& obj) const {
        const auto name=sourceName(obj);
        if (kind->currentIndex()==Material) return name;
        return name+"  "+MotionOcc::CableSectionUse::kindTitle(obj.value("sectionMode").toString("Circular"));
    }
    void clearPreview() {
        plan={};source={};
        preview->hide();preview->setRowCount(0);
        switchBeam->hide();switchBeam->setChecked(false);
        accept->setEnabled(false);note({});
    }
    void listSources() {
        clearPreview();
        fileBytes.clear();
        const QSignalBlocker lock(items);
        items->clear();items->setToolTip({});
        const int mode=kind->currentIndex();
        const auto data=readProject();
        const auto row=MotionOcc::CableSectionUse::item(data.value("flexibleCables").toArray(),id);
        browse->setVisible(mode==File);items->setVisible(mode!=File);
        if (row.isEmpty() || row!=original) {note("当前线缆已变化，请关闭预览并重新取用。");return;}
        if (mode==File) {
            browse->setText("选择截面文件…");
            browse->setToolTip("读取带参数单位的线缆截面文件。");
            refresh();return;
        }
        const bool material=mode==Material;
        items->addItem(material?"选择工程材料":"选择另一条线缆",-1);
        entries=data.value(material?"materials":"flexibleCables").toArray();
        for (const auto& v:entries) {
            const auto obj=v.toObject();
            const int key=obj.value("id").toInt(-1);
            if (key<0 || (!material && key==id)) continue;
            items->addItem(rowTitle(obj),key);
            items->setItemData(items->count()-1,rowTitle(obj),Qt::ToolTipRole);
        }
        if (items->count()==1) note(material?"没有可用的各向同性材料。":"工程中没有其他柔性线缆。");
        refresh();
    }
    void select() {
        if (!active || kind->currentIndex()==File) return;
        clearPreview();
        items->setToolTip(items->currentData(Qt::ToolTipRole).toString());
        if (items->currentIndex()<=0) return;
        const auto entry=MotionOcc::CableSectionUse::item(entries,items->currentData().toInt());
        if (entry.isEmpty()) {note("来源编号缺失或重复。");return;}
        if (kind->currentIndex()==Material) source=entry;
        else {
            const auto why=MotionOcc::CableSectionFile::fromRow(entry,source);
            if (!why.isEmpty()) {note(why);return;}
        }
        showPlan();
    }
    // 两列伸缩结束后再读列宽。表头正在布局时，末列可能仍是隐藏时的宽度。
    bool fitPending=false;
    void scheduleFit() {
        if (fitPending) return;
        fitPending=true;
        QTimer::singleShot(0,this,[this] {
            fitPending=false;
            fitNumbers();
        });
    }
    void fitNumbers() {
        if (preview->isHidden()) return;
        const auto metrics=kind->fontMetrics();
        const int padding=2*preview->style()->pixelMetric(QStyle::PM_FocusFrameHMargin,nullptr,preview)+5;
        for (int i=0;i<preview->rowCount();++i) {
            for (int j:{1,2}) {
                auto* cell=preview->item(i,j);
                if (!cell || !cell->data(Qt::UserRole).isValid()) continue;
                const double x=cell->data(Qt::UserRole).toDouble();
                const int w=preview->columnWidth(j)-padding;
                if (w<=0) continue;
                QString text;
                for (int k=8;k>=2;--k) {
                    text=QString::number(x,'g',k);
                    text.replace("e+0","e").replace("e-0","e-").replace("e+","e");
                    if (metrics.horizontalAdvance(text)<=w) break;
                }
                if (cell->text()!=text) cell->setText(text);
            }
        }
    }
    void showPlan() {
        const auto why=MotionOcc::CableSectionUse::prepare(original,source,kind->currentIndex()==Material,plan);
        if (!why.isEmpty()) {note(why);return;}
        preview->setFont(kind->font());
        preview->setRowCount(plan.changes.size());
        int i=0;
        for (const auto& diff:plan.changes) {
            const auto caption=diff.unit.isEmpty()?diff.label:diff.label+" ("+diff.unit+")";
            auto cell=[&](int column,const QString& value) {
                bool valid=false;
                const double x=value.toDouble(&valid);
                const auto s=valid?QString::number(x,'g',6):value;
                auto* item=new QTableWidgetItem(s);
                item->setFont(kind->font());
                if (valid) item->setData(Qt::UserRole,x);
                item->setToolTip(caption+"\n"+value);
                item->setTextAlignment(int(Qt::AlignVCenter|(column?Qt::AlignRight:Qt::AlignLeft)));
                preview->setItem(i,column,item);
            };
            cell(0,caption);cell(1,diff.before);cell(2,diff.after);++i;
        }
        preview->resizeColumnToContents(0);
        const auto header=preview->horizontalHeader()->sizeHint().height();
        const auto h=std::max(preview->fontMetrics().height()+Metrics::baseG(),preview->verticalHeader()->minimumSectionSize());
        preview->verticalHeader()->setDefaultSectionSize(h);
        preview->setFixedHeight(header+std::min(i,8)*h+2*preview->frameWidth()+2);
        preview->setVisible(i!=0);
        scheduleFit();
        switchBeam->setVisible(plan.needsBeam);
        accept->setEnabled(!plan.needsBeam);
        QStringList info=plan.notes;
        if (kind->currentIndex()==File) info.prepend(QFileInfo(fileName).fileName());
        note(info.join("\n"));
    }
    void submit() {
        if (!active || plan.target.isEmpty() || (plan.needsBeam && !switchBeam->isChecked())) return;
        const auto data=readProject();
        const auto now=MotionOcc::CableSectionUse::item(data.value("flexibleCables").toArray(),id);
        bool stale=original.isEmpty() || original!=now;
        if (kind->currentIndex()==File) {
            QByteArray bytes;
            stale=stale || !readBytes(fileName,bytes) || fileBytes!=bytes;
        } else {
            const int key=items->currentData().toInt();
            const auto all=data.value(kind->currentIndex()==Material?"materials":"flexibleCables").toArray();
            stale=stale || key<0 || MotionOcc::CableSectionUse::item(entries,key)!=MotionOcc::CableSectionUse::item(all,key);
        }
        if (stale) {
            reset();
            note("来源或目标已变化，请重新取用。");
            return;
        }
        const auto next=plan.target;
        reset();
        QPointer<MotionCableSectionPicker> guard(this);
        const auto write=apply;
        const bool updated=write(now,next);
        if (guard && !updated) note("当前线缆已变化，请重新打开。");
    }
    void begin() {
        const auto data=readProject();
        auto list=data.value("flexibleCables").toArray();
        original=MotionOcc::CableSectionUse::item(list,id);
        if (original.isEmpty()) {note("当前线缆已变化，请重新打开。");return;}
        const bool hasMaterial=!data.value("materials").toArray().isEmpty() && original.value("sectionMode")!="DirectRigidity";
        active=true;
        start->hide();controls->show();
        kind->show();
        const QSignalBlocker guard(kind);
        kind->setCurrentIndex(list.size()>1?Cable:hasMaterial?Material:File);
        listSources();
    }
public:
    void reset() {
        if (!active && message->isHidden()) return;
        if (active) {
            active=false;
            clearPreview();original={};entries={};fileBytes.clear();
            start->show();controls->hide();items->hide();browse->hide();kind->hide();
        }
        if (!message->isHidden()) note({});
        refresh();
    }
    MotionCableSectionPicker(QWidget* parent,int target,Reader read,Apply commit,std::function<void()> onLayout)
        : QWidget(parent),readProject(std::move(read)),apply(std::move(commit)),layoutChanged(std::move(onLayout)),id(target) {
        setObjectName("mxCableSectionPicker");
        setMinimumWidth(0);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        box=new QVBoxLayout(this);
        box->setContentsMargins(0,0,0,0);box->setSpacing(Metrics::baseG());
        auto bar=[&]() {
            auto* field=new QWidget(this);
            auto* h=new QHBoxLayout(field);
            h->setContentsMargins(0,0,0,0);h->setSpacing(Metrics::baseG());
            box->addWidget(field);
            return field;
        };
        auto button=[&](QWidget* row,const QString& key,const QString& title,const QString& hint) {
            auto* b=new QPushButton(title,row);
            b->setObjectName("mxCableSection"+key);
            b->setToolTip(hint);
            styleCableRowAction(b);
            static_cast<QHBoxLayout*>(row->layout())->addWidget(b,1,Qt::AlignTop);
            row->setMinimumHeight(b->minimumHeight());
            return b;
        };
        auto combo=[&](const QString& key) {
            auto* c=new QComboBox(this);
            c->setObjectName("mxCableSection"+key);
            makeComboCompactShrinkable(c);
            c->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            box->addWidget(c);return c;
        };
        start=bar();
        take=button(start,"Take","取用截面","从工程线缆、工程材料或文件取值。核对差异后只更新当前线缆。");
        save=button(start,"Save","另存截面…","保存截面尺寸、材料或成品刚度及其单位。不含路径、夹具和初始状态。");
        kind=combo("Source");kind->addItems({"工程线缆","工程材料","截面文件"});
        kind->setToolTip("工程线缆和文件提供整套截面。工程材料只提供弹性模量、泊松比与密度。");
        items=combo("Item");
        browse=new QPushButton(this);
        browse->setObjectName("mxCableSectionBrowse");
        box->addWidget(browse);
        preview=new QTableWidget(0,3,this);
        preview->setObjectName("mxCableSectionPreview");
        preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        preview->setMinimumWidth(0);
        preview->setHorizontalHeaderLabels({"参数","当前","取用后"});
        preview->verticalHeader()->hide();
        preview->horizontalHeader()->setMinimumSectionSize(1);
        preview->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
        for(int c:{1,2}) preview->horizontalHeader()->setSectionResizeMode(c,QHeaderView::Stretch);
        preview->setWordWrap(false);
        preview->setEditTriggers(QAbstractItemView::NoEditTriggers);
        preview->setSelectionMode(QAbstractItemView::NoSelection);
        preview->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        preview->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        box->addWidget(preview);
        message=new QLabel(this);
        message->setObjectName("mxCableSectionMessage");
        message->setTextFormat(Qt::PlainText);message->setWordWrap(true);
        message->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        box->addWidget(message);
        switchBeam=new QCheckBox("同时切换为共旋梁",this);
        switchBeam->setObjectName("mxCableSectionBeam");
        switchBeam->setToolTip("所选截面需要区分抗弯方向。共旋梁可描述截面转动。");
        box->addWidget(switchBeam);
        controls=bar();
        accept=button(controls,"Apply","应用到本条","仅修改当前线缆。保留路径、夹具和原长输入，重新求解后检查新结果。");
        cancel=button(controls,"Cancel","取消","关闭预览，保留当前线缆。");
        connect(preview->horizontalHeader(),&QHeaderView::sectionResized,this,[this](int index,int,int) {
            if (index>0) scheduleFit();
        });
        connect(take,&QPushButton::clicked,this,[this]{begin();});
        connect(save,&QPushButton::clicked,this,[this]{store();});
        connect(kind,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{if (active) listSources();});
        connect(items,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{select();});
        connect(browse,&QPushButton::clicked,this,[this]{load();});
        connect(accept,&QPushButton::clicked,this,[this]{submit();});
        connect(cancel,&QPushButton::clicked,this,[this]{reset();});
        connect(switchBeam,&QCheckBox::toggled,this,[this](bool on) {
            accept->setEnabled(!plan.target.isEmpty() && (!plan.needsBeam || on));
        });
        active=true;
        reset();
    }
};
} // namespace MxMotionExt
