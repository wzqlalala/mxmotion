#include "MotionImportDialog.h"
#include "MotionElementParameters.h"
#include "Import/MotionMigration.h"
#include "MotionTrial.h"
#include "MotionModelStore.h"
#include "MotionJsonBridge.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mGlobalSignals.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleValidator>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <cmath>
#include <algorithm>

namespace MxMotionExt::Migration {
namespace {
using Workspace=ModelData::mModelData;
using Document=MotionOcc::NativeMotionDocument;
using Dialog=MechMainWindow::mFramelessDialog;
using Notice=MechMainWindow::mFramelessMessageBox;

Workspace* active()
{
    auto* v=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    return v?v->getModelData():nullptr;
}

Document snapshot(Workspace* md)
{
    if (!md || md!=active()) return {};
    auto& record=mxMotionRecord(md);
    syncRecordToDocument(md,record);
    auto doc=record.extDoc;
    doc.root.remove("exportTime");
    return doc;
}

QString numberText(double number)
{
    return QString::number(number,'g',15);
}

QString showValue(const QJsonValue& value)
{
    if (value.isDouble()) return numberText(value.toDouble());
    if (value.isBool()) return value.toBool()?QStringLiteral("是"):QStringLiteral("否");
    if (value.isUndefined() || value.isNull()) return QStringLiteral("未指定");
    if (value.isString()) return value.toString();
    if (value.isObject()) {
        const auto p=value.toObject();
        if (p.contains("x") && p.contains("y") && p.contains("z") && p.size()==3)
            return QString("(%1, %2, %3)").arg(showValue(p["x"]),showValue(p["y"]),showValue(p["z"]));
        if (p.contains("w") && p.contains("x") && p.contains("y") && p.contains("z"))
            return QString("(%1, %2, %3, %4)").arg(showValue(p["w"]),showValue(p["x"]),showValue(p["y"]),showValue(p["z"]));
        QStringList details;
        if (!p["name"].toString().isEmpty()) details<<p["name"].toString();
        if (p.contains("mass")) details<<showValue(p["mass"])+" kg";
        if (p.contains("forceFunction")) details<<showValue(p["forceFunction"]);
        else if (p.contains("torqueFunction")) details<<showValue(p["torqueFunction"]);
        else if (p.contains("magnitude")) details<<showValue(p["magnitude"]);
        if (p.contains("expression")) details<<showValue(p["expression"]);
        if (p.contains("value")) details<<showValue(p["value"]);
        if (p.contains("weight")) details<<showValue(p["weight"]);
        if (p.contains("stiffness")) details<<"刚度 "+showValue(p["stiffness"]);
        if (p.contains("damping")) details<<"阻尼 "+showValue(p["damping"]);
        if (p.contains("localPosition")) details<<showValue(p["localPosition"])+" mm";
        if (p.contains("origin")) details<<showValue(p["origin"])+" mm";
        if (p.contains("axis")) details<<"轴向 "+showValue(p["axis"]);
        if (p.contains("components")) details<<showValue(p["components"]);
        if (p.contains("enabled") && !p["enabled"].toBool()) details<<"已禁用";
        if (!details.isEmpty()) return details.join(" · ");
        return QStringLiteral("%1 项设置").arg(p.size());
    }
    QStringList parts;
    for (const auto& row:value.toArray()) {
        if (parts.size()>=12) {
            parts<<QStringLiteral("… 共 %1 项").arg(value.toArray().size());break;
        }
        parts<<showValue(row);
    }
    return parts.isEmpty()?QStringLiteral("无"):parts.join("，");
}

QTableWidget* grid(const QStringList& headings)
{
    auto* grid=new QTableWidget(0,headings.size());
    grid->setHorizontalHeaderLabels(headings);
    grid->verticalHeader()->hide();
    grid->verticalHeader()->setDefaultSectionSize(32);
    grid->setSelectionBehavior(QAbstractItemView::SelectRows);
    grid->setSelectionMode(QAbstractItemView::SingleSelection);
    grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    grid->horizontalHeader()->setStretchLastSection(true);
    grid->setWordWrap(false);
    return grid;
}

QTableWidgetItem* cell(QTableWidget* table,int row,int column,QString label)
{
    auto* item=new QTableWidgetItem(label);
    item->setToolTip(label.toHtmlEscaped());
    table->setItem(row,column,item);
    return item;
}

QLabel* messageLabel()
{
    auto* label=new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    return label;
}

QString applyRevision(Workspace* md,const Document& base,const Revision& revision,
                      const Preview& preview,bool updateSource)
{
    if (!revision.ready()) return QStringLiteral("请先处理待确认的变更");
    const auto now=snapshot(md);
    if (now.root.isEmpty() || base.root!=now.root || base.bodyPartBindings!=now.bodyPartBindings)
        return QStringLiteral("模型已变化，请重新检查后再更新");
    QString error;
    if (updateSource && !preview.unchanged(error))
        return error.isEmpty()?QStringLiteral("源文件已变化，请重新检查"):error;
    if (revision.newGeometry) {
        Preview variant=preview;
        variant.document=revision.document;
        return importAsVariant(md,variant);
    }
    if (revision.document.root==now.root) return QStringLiteral("参数与当前模型一致");
    commitTrialEdit(md,revision.document,updateSource?QStringLiteral("更新外部模型"):QStringLiteral("修改导入参数"));
    const auto& after=mxMotionRecord(md).extDoc;
    if (after.root.value("modelMigration")!=revision.document.root.value("modelMigration") ||
        !MotionOcc::validateNativeMotionDocument(after,error)) {
        undoTrialEdit(md);
        return QStringLiteral("模型更新校验未通过。%1").arg(error);
    }
    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
        QStringLiteral("已更新模型，重新求解可查看新工况结果"),true);
    return {};
}

// 用户逐项决定冲突。没有主动选择时，应用始终不可用。
class ReviewChanges final:public Dialog {
    Workspace* model;
    Document base;
    const Preview& proposed;
    bool updateSource;
    QMap<QString,bool> selections;
    QTableWidget* table=grid({"属性","上次导入","当前模型","准备写入","处理"});
    QListWidget* affected=new QListWidget;
    QLabel* summary=messageLabel();
    QPushButton *apply=nullptr,*reset=nullptr;
    Revision revision;
    void fill()
    {
        revision=reviseModel(base,proposed,selections);
        affected->clear();
        affected->addItems(revision.changes);
        for (int i=0;i<affected->count();++i) affected->item(i)->setToolTip(affected->item(i)->text().toHtmlEscaped());
        reset->setVisible(!selections.isEmpty());
        affected->setVisible(!revision.changes.isEmpty());
        table->clearContents();
        table->setRowCount(revision.conflictDetails.size());
        table->setVisible(table->rowCount()>0);
        for (int i=0;i<table->rowCount();++i) {
            const auto row=revision.conflictDetails.at(i).toObject();
            cell(table,i,0,row["title"].toString());
            const auto path=row["path"].toString();
            const bool removed=path.endsWith("/remove"),restore=path.endsWith("/restore");
            cell(table,i,1,restore && !row.contains("before")?"已删除":showValue(row["before"]));
            cell(table,i,2,restore && !row.contains("local")?"已删除":showValue(row["local"]));
            cell(table,i,3,removed?QStringLiteral("删除对象"):showValue(row["incoming"]));
            auto* choice=new QComboBox;
            choice->addItems({"请选择","保留当前",removed?"确认删除":restore?"使用源对象":"使用新值"});
            choice->setProperty("field",row["path"].toString());
            table->setCellWidget(i,4,choice);
            connect(choice,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this,choice](int i){
                auto key=choice->property("field").toString();
                if (i==0) selections.remove(key);
                else selections[key]=i==2;
                bool ready=true;
                for (auto entry:revision.conflictDetails)
                    if (!selections.contains(entry.toObject()["path"].toString())) ready=false;
                apply->setEnabled(ready);
            });
        }
        const bool same=revision.ready() && revision.document.root==base.root;
        apply->setEnabled(revision.ready() && !same);
        apply->setText(!revision.conflicts.isEmpty()?"检查选择":revision.newGeometry?"生成新模型":"更新当前模型");
        if (!revision.errors.isEmpty()) summary->setText(revision.errors.first());
        else if (same) summary->setText("模型和来源记录均无变化。");
        else if (!revision.conflicts.isEmpty()) summary->setText(QStringLiteral("源数据和当前模型有 %1 处同时修改，请逐项选择。").arg(table->rowCount()));
        else if (revision.newGeometry) summary->setText(QStringLiteral("外形有变动，将在新模型中生成。当前模型及其结果保留。"));
        else if (revision.changes.isEmpty()) summary->setText("只更新来源记录，当前模型中的设置全部保留。");
        else summary->setText(QStringLiteral("共 %1 项变更，未冲突的本地修改将保留。").arg(revision.changes.size()));
    }
public:
    ReviewChanges(QWidget* parent,Workspace* md,const Document& current,const Preview& candidate,bool source):
        Dialog(parent),model(md),base(current),proposed(candidate),updateSource(source)
    {
        setObjectName("mxMigrationRevision");
        setWindowTitle("核对模型变更");
        setMinimumSize(610,350);
        resize(815,475);
        auto* layout=new QVBoxLayout;
        layout->setContentsMargins(16,14,16,14);
        layout->addWidget(summary);
        summary->setObjectName("mxRevisionSummary");
        affected->setObjectName("mxRevisionChanges");
        affected->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        table->setObjectName("mxMigrationConflicts");
        table->horizontalHeader()->setStretchLastSection(false);
        table->horizontalHeader()->setMinimumSectionSize(55);
        table->setColumnWidth(0,193);
        for (int n=1;n<4;++n) table->horizontalHeader()->setSectionResizeMode(n,QHeaderView::Stretch);
        table->setColumnWidth(4,119);
        table->setMinimumHeight(95);
        affected->setMinimumHeight(63);
        layout->addWidget(table,2);
        layout->addWidget(affected,1);
        auto actions=new QDialogButtonBox;
        apply=actions->addButton("更新当前模型",QDialogButtonBox::AcceptRole);
        apply->setObjectName("mxRevisionAccept");
        reset=actions->addButton("重新选择",QDialogButtonBox::ActionRole);
        reset->setObjectName("mxRevisionReset");
        connect(reset,&QPushButton::clicked,this,[this] {selections.clear();fill();});
        connect(actions->addButton("取消",QDialogButtonBox::RejectRole),&QPushButton::clicked,this,&QDialog::reject);
        connect(apply,&QPushButton::clicked,this,[this]{
            if (!revision.conflicts.isEmpty()) {fill();return;}
            const auto why=applyRevision(model,base,revision,proposed,updateSource);
            if (why.isEmpty()) accept();else summary->setText(why);
        });
        layout->addWidget(actions);
        setExternalLayout(layout,true);
        fill();
    }
};

QString displayUnit(const QJsonObject& item,const QJsonObject& units)
{
    const auto unit=item.value("unit").toString().toLower();
    if (unit=="length") {
        double f=units["lengthToMm"].toDouble();
        if (f==1) return "mm";
        if (f==1000) return "m";
        if (f==25.4) return "in";
        if (f==10) return "cm";
        if (f==304.8) return "ft";
    } else if (unit=="angle") return units["angleToRad"].toDouble()==1?"rad":"°";
    else if (unit=="time" && units["timeToSeconds"].toDouble()==1) return "s";
    else if (unit=="mass" && units["massToKg"].toDouble()==1) return "kg";
    else if (unit=="force" && units["forceToN"].toDouble()==1) return "N";
    return unit.isEmpty()?QStringLiteral("—"):item.value("unit").toString();
}

QString ruleText(const QJsonObject& item,const QString& scope)
{
    if (item["derived"].toBool())
        return item["expression"].toString().replace("."+scope+".","",Qt::CaseInsensitive);
    const auto allowed=item["choices"].toArray();
    if (!allowed.isEmpty()) return showValue(allowed);
    auto bounds=item["range"].toArray();
    if (bounds.size()==2) return showValue(bounds[0])+" ～ "+showValue(bounds[1]);
    return item["integer"].toBool()?QStringLiteral("整数"):QStringLiteral("实数");
}

struct Evaluated {
    Preview preview;
    Revision revision;
    int generation=0;
};

class DesignDialog final:public Dialog {
    Workspace* model;
    Document base;
    QTableWidget* table=grid({"参数","原值","新值","单位","范围或公式"});
    QLabel* status=messageLabel();
    QPushButton* apply=nullptr;
    QMap<QString,QLineEdit*> editors;
    QMap<QString,int> derived;
    QMap<QString,double> displayed;
    QTimer timer;
    QFutureWatcher<Evaluated> watcher;
    int generation=0;
    Evaluated last;
    void changed()
    {
        ++generation;
        apply->setEnabled(false);
        status->setText(QStringLiteral("正在检查参数…"));
        timer.start(200);
    }
    void evaluate()
    {
        if (watcher.isRunning()) return;
        QMap<QString,double> changes;
        for (auto it=editors.cbegin();it!=editors.cend();++it) {
            bool ok=false;
            auto value=it.value()->text().trimmed().toDouble(&ok);
            if (!ok || !std::isfinite(value)) {
                status->setText(QStringLiteral("请为 %1 输入有效数值").arg(it.key().section('.',-1)));
                return;
            }
            if (it.value()->text().trimmed()!=numberText(displayed.value(it.key())) &&
                value!=displayed.value(it.key())) changes[it.key()]=value;
        }
        if (changes.isEmpty()) {
            for (auto it=derived.cbegin();it!=derived.cend();++it)
                table->item(it.value(),2)->setText(numberText(displayed.value(it.key())));
            status->setText("编辑新值后可查看公式计算结果");
            return;
        }
        const auto doc=base;
        const int current=generation;
        watcher.setFuture(QtConcurrent::run([doc,changes,current]{
            Evaluated result;
            result.generation=current;
            try {
                result.preview=recalculateDesign(doc,changes);
                result.revision=reviseModel(doc,result.preview);
            } catch (...) { result.revision.errors << QStringLiteral("无法重算设计参数，请检查模型和取值范围"); }
            return result;
        }));
    }
    void finish()
    {
        last=watcher.result();
        if (last.generation!=generation) {timer.start(1);return;}
        const auto& result=last.revision;
        if (!result.errors.isEmpty()) {
            for (const int row:derived) table->item(row,2)->setText("—");
            status->setText(result.errors.first().left(260));
            status->setToolTip(result.errors.join("\n").toHtmlEscaped());
            return;
        }
        const auto values=last.preview.document.root["modelMigration"].toObject()["designValues"].toArray();
        for (const auto& item:values) {
            const auto p=item.toObject();
            const auto key=p["name"].toString();
            if (derived.contains(key)) table->item(derived[key],2)->setText(numberText(p["value"].toDouble()));
        }
        if (!result.conflicts.isEmpty()) {
            status->setText(QStringLiteral("有 %1 项属性也在本地改过，请先核对。").arg(result.conflicts.size()));
            apply->setText("核对变更…");
        } else if (result.newGeometry) {
            status->setText(QStringLiteral("将重新生成三维外形，当前模型和结果保留。"));
            apply->setText("生成新模型");
        } else {
            status->setText(QStringLiteral("将更新 %1 项属性，应用后请重新求解。").arg(result.changes.size()));
            apply->setText("应用");
        }
        status->setToolTip(result.changes.join("\n").toHtmlEscaped());
        apply->setEnabled(result.ready() || !result.conflicts.isEmpty());
    }
public:
    DesignDialog(QWidget* parent,Workspace* md,Document doc):Dialog(parent),model(md),base(doc)
    {
        const auto meta=base.root.value("modelMigration").toObject();
        const auto parameters=meta.value("designValues").toArray();
        setObjectName("mxImportedDesign");
        setWindowTitle(QStringLiteral("导入参数 · ")+meta["model"].toString());
        setMinimumSize(580,340);
        resize(715,std::clamp(190+parameters.size()*32,345,610));
        auto layout=new QVBoxLayout;
        layout->setContentsMargins(16,14,16,14);
        table->setObjectName("mxDesignTable");
        table->setRowCount(parameters.size());
        table->setColumnWidth(0,125);
        table->setColumnWidth(1,75);
        table->setColumnWidth(2,93);
        table->setColumnWidth(3,86);
        table->setColumnWidth(4,175);
        for (int row=0;row<parameters.size();++row) {
            const auto item=parameters.at(row).toObject();
            const auto key=item.value("name").toString();
            auto name=cell(table,row,0,item.value("label").toString(key.section('.',-1)));
            name->setToolTip(item.value("label").toString(key).toHtmlEscaped());
            name->setData(Qt::UserRole,key);
            displayed[key]=item["value"].toDouble();
            const auto text=numberText(displayed.value(key));
            cell(table,row,1,text)->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
            if (item["derived"].toBool()) {
                derived[key]=row;
                cell(table,row,2,text)->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
            } else {
                auto* edit=new QLineEdit(text);
                auto* validator=new QDoubleValidator(edit);
                auto locale=QLocale::c();
                locale.setNumberOptions(QLocale::RejectGroupSeparator);
                validator->setLocale(locale);
                edit->setValidator(validator);
                edit->setObjectName("mxDesignValue");
                edit->setProperty("parameter",key);
                edit->setAlignment(Qt::AlignRight);
                editors[key]=edit;
                table->setCellWidget(row,2,edit);
                connect(edit,&QLineEdit::textChanged,this,[this]{changed();});
            }
            cell(table,row,3,displayUnit(item,meta["units"].toObject()));
            cell(table,row,4,item["port"].toBool()?QStringLiteral("独立求解输入"):ruleText(item,meta["model"].toString()));
        }
        layout->addWidget(table,1);
        status->setText(QStringLiteral("编辑新值后可查看公式计算结果"));
        status->setObjectName("mxDesignSummary");
        layout->addWidget(status);
        auto* buttons=new QDialogButtonBox;
        auto* reset=buttons->addButton("还原本次修改",QDialogButtonBox::ResetRole);
        apply=buttons->addButton("应用",QDialogButtonBox::AcceptRole);
        apply->setObjectName("mxDesignAccept");
        apply->setEnabled(false);
        auto* dismiss=buttons->addButton("取消",QDialogButtonBox::RejectRole);
        dismiss->setObjectName("mxDesignCancel");
        connect(reset,&QPushButton::clicked,this,[this]{
            for (auto it=editors.begin();it!=editors.end();++it) it.value()->setText(numberText(displayed[it.key()]));
        });
        connect(dismiss,&QPushButton::clicked,this,&QDialog::reject);
        connect(apply,&QPushButton::clicked,this,[this]{
            if (last.generation!=generation || !last.preview.canImport()) return;
            if (!last.revision.conflicts.isEmpty()) {
                ReviewChanges review(this,model,base,last.preview,false);
                if (review.exec()==QDialog::Accepted) accept();
                return;
            }
            auto why=applyRevision(model,base,last.revision,last.preview,false);
            if (why.isEmpty()) accept();else status->setText(why);
        });
        layout->addWidget(buttons);
        setExternalLayout(layout,true);
        timer.setSingleShot(true);
        connect(&timer,&QTimer::timeout,this,[this]{evaluate();});
        connect(&watcher,&QFutureWatcher<Evaluated>::finished,this,[this]{finish();});
    }
};
} // namespace

bool reviewImportedRevision(QWidget* parent,Workspace* md,const Preview& preview)
{
    if (!md || md!=active()) return false;
    ReviewChanges changes(parent,md,snapshot(md),preview,true);
    return changes.exec()==QDialog::Accepted;
}

bool editImportedDesign(QWidget* parent,int firstTable)
{
    auto* md=active();
    const auto doc=snapshot(md);
    const auto meta=doc.root.value("modelMigration").toObject();
    const bool variables=!meta.value("designValues").toArray().isEmpty() && !meta.value("recipe").toArray().isEmpty();
    bool contactLaw=false;
    for (const auto& value:doc.collection("contacts")) contactLaw|=value.toObject().value("normalLaw")=="PowerStep";
    if (contactLaw || !doc.collection("coordinateCouplings").isEmpty() || !doc.collection("splineTables").isEmpty() || !doc.collection("markerLoads").isEmpty() || !doc.collection("matrixFields").isEmpty()) {
        Revision revision;
        revision.document=doc;
        const auto choice=editElementParameters(parent,revision.document,variables,firstTable);
        if (choice==ElementChoice::Cancel) return false;
        if (choice==ElementChoice::Apply) {
            const auto error=applyRevision(md,doc,revision,Preview{},false);
            if (!error.isEmpty()) Notice::warning(parent,"导入参数",error);
            return error.isEmpty();
        }
    }
    if (!variables) {
        Notice::warning(parent,"导入参数","当前模型没有可重算的设计参数。可在模型树中修改运动体、运动副或载荷。");
        return false;
    }
    DesignDialog dialog(parent,md,doc);
    return dialog.exec()==QDialog::Accepted;
}
} // namespace MxMotionExt::Migration
