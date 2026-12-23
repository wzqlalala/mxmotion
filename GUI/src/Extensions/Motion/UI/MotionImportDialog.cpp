#include "MotionImportDialog.h"
#include "Import/MotionSourceUnits.h"
#include "MotionMigrationVisuals.h"
#include "MotionExtentFit.h"
#include "Import/MotionMigration.h"
#include "Import/MotionDependencies.h"
#include "MotionTrial.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "mBrowserWindow.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mMeshData.h"
#include "mTreeView.h"
#include "mViewTreeFunction.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QAbstractTableModel>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDesktopServices>
#include <QUrl>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableView>
#include <QTableWidget>
#include <QSet>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <atomic>

namespace MxMotionExt::Migration {
namespace {
using Notice=MechMainWindow::mFramelessMessageBox;
using Workspace=ModelData::mModelData;

Workspace* currentModel()
{
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    return vm?vm->getModelData():nullptr;
}

bool occupied(Workspace* md)
{
    if (!md) return true;
    const auto& rec=mxMotionRecord(md);
    return rec.hasAnyData() || !rec.history.empty() || !rec.solvedResults.empty() ||
           !rec.undoEdits.empty() || !rec.redoEdits.empty() || !rec.lastProjectOrJsonPath.isEmpty() ||
           !rec.sourceCadFilePath.isEmpty() ||
           (md->getMeshData() && !md->getMeshData()->getAllPartIds().empty());
}

QString loadPreview(const Preview& result,Workspace* original,bool variant=false,const PreparedSolids* ready=nullptr)
{
    QString error;
    if (!result.canImport() || !MotionOcc::validateNativeMotionDocument(result.document,error))
        return error.isEmpty()?QStringLiteral("请处理检查中的问题后再导入"):error;
    if (original!=currentModel()) return QStringLiteral("当前模型已切换，请重新打开导入窗口");
    // 在任何写入前比对来源。相同来源的重复点击不能抹去已编辑对象和已解结果。
    auto* md=original;
    if (md) {
        const auto previous=mxMotionRecord(md).extDoc.root.value("modelMigration").toObject();
        const auto incoming=result.document.root.value("modelMigration").toObject();
        if (!variant && !previous.isEmpty() && previous.value("files")==incoming.value("files") &&
            previous.value("model")==incoming.value("model") &&
            previous.value("format")==incoming.value("format"))
            return QStringLiteral("这个模型已导入当前工程，已保留本地修改。需要另一份时，请先新建空模型");
    }
    PreparedSolids solids;
    if (!ready && !prepareImportedSolids(result.document,solids,error)) return error;
    if (occupied(md)) {
        MechMainWindow::mViewTreeFunction::newViewportModel();
        if (auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree())
            tree->addModelBrowserTree();
        md=currentModel();
        if (md==original || occupied(md)) return QStringLiteral("未能新建空模型，原工程已保留");
    }
    auto prepared=result.document;
    if (!buildImportedSolids(md,prepared,error,ready?ready:&solids)) return error;
    commitTrialEdit(md,prepared,QStringLiteral("导入外部模型"));
    const auto& doc=mxMotionRecord(md).extDoc;
    if (doc.root.value("modelMigration")!=result.document.root.value("modelMigration") ||
        doc.collection("bodies").size()!=result.document.collection("bodies").size() ||
        doc.bodyPartBindings!=prepared.bodyPartBindings ||
        !MotionOcc::validateNativeMotionDocument(doc,error)) {
        undoTrialEdit(md);
        return QStringLiteral("模型装载未通过校验，已撤销本次导入。%1").arg(error);
    }
    if (!prepared.bodyPartBindings.isEmpty() || !doc.collection("importedMnfBodies").isEmpty() ||
        !doc.collection("pulleyCables").isEmpty() || !doc.collection("flexibleCables").isEmpty())
        fitExerciseGeometry(-0.24,0.55,-1.0);
    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
        QStringLiteral("已导入 %1，包含 %2 个运动体和 %3 个运动副")
            .arg(result.origin).arg(doc.collection("bodies").size()).arg(doc.collection("joints").size()),true);
    return {};
}

// 仅索引可见行，避免为大型模型中的每一个字段建立界面对象。
class ReviewModel final: public QAbstractTableModel {
    const Preview& preview;
    QVector<int> indices;
    QJsonArray batchEntries;
public:
    explicit ReviewModel(const Preview& source,QObject* parent):QAbstractTableModel(parent),preview(source){}
    void setEntries(const QJsonArray& values)
    {
        beginResetModel();
        indices.clear();
        batchEntries=values;
        endResetModel();
    }
    int rowCount(const QModelIndex& parent={}) const override {return parent.isValid()?0:indices.size();}
    int columnCount(const QModelIndex& parent={}) const override {return parent.isValid()?0:4;}
    QVariant headerData(int col,Qt::Orientation orientation,int role) const override
    {
        if (role!=Qt::DisplayRole || orientation!=Qt::Horizontal) return {};
        static const QStringList names{"状态","模型对象","来源","检查结果"};
        static const QStringList fileNames{"状态","来源文件","模型","检查结果"};
        return (batchEntries.isEmpty()?names:fileNames).value(col);
    }
    QStringList cells(int index) const
    {
        if (!batchEntries.isEmpty()) {
            const auto row=batchEntries.at(index).toObject();
            auto status=row["status"].toString().section(QChar(0xff0c),0,0);
            auto message=row["note"].toString();
            if (message.isEmpty()) {
                const int differences=row["warnings"].toInt();
                message=differences?QString("%1 项差异，请复核").arg(differences):QStringLiteral("预检通过，待复算");
            }
            return {status,QDir::toNativeSeparators(row["source"].toString()),row["model"].toString(),message};
        }
        if (index<0) {
            const int pos=-index-1;
            const bool fault=pos<preview.errors.size();
            return {fault?"需处理":"有差异","文件",preview.origin,
                fault?preview.errors.value(pos):preview.warnings.value(pos-preview.errors.size())};
        }
        if (index>=preview.records.size()) return {};
        const auto& r=preview.records[index];
        const auto name=preview.inputs.value(r.file).label;
        const auto line=r.endLine>r.line?QString("%1–%2").arg(r.line).arg(r.endLine):QString::number(r.line);
        const QString explanation=r.notes.isEmpty()?
            (r.level==Level::Imported?QStringLiteral("转换为模型对象"):QStringLiteral("保留来源记录")):
            r.notes.join(QStringLiteral("。"));
        return {r.status(),r.title(),r.line>0?name+QStringLiteral(" · ")+line:name,explanation};
    }
    QVariant data(const QModelIndex& idx,int role) const override
    {
        if (!idx.isValid() || idx.row()>=indices.size()) return {};
        if (role==Qt::UserRole && !batchEntries.isEmpty()) return indices.at(idx.row());
        if (role==Qt::UserRole+1 && batchEntries.isEmpty()) return indices.at(idx.row());
        if (role==Qt::DisplayRole || role==Qt::ToolTipRole || role==Qt::AccessibleTextRole) {
            const auto row=cells(indices.at(idx.row()));
            return role==Qt::ToolTipRole?row.join("\n"):row.value(idx.column());
        }
        return {};
    }
    void restrictRows(const QVector<int>& all,int first,int end,const QString& keyword)
    {
        beginResetModel();
        indices.clear();
        for (int i=first;i<end;++i) {
            const auto n=all[i];
            if (keyword.isEmpty() || cells(n).join(" ").contains(keyword,Qt::CaseInsensitive)) indices.append(n);
        }
        endResetModel();
    }
    void filter(bool issues,const QString& keyword)
    {
        beginResetModel();
        indices.clear();
        const auto match=[&](int i) {
            if (keyword.isEmpty() || cells(i).join(" ").contains(keyword,Qt::CaseInsensitive))
                indices.append(i);
        };
        if (!batchEntries.isEmpty()) {
            for (int i=0;i<batchEntries.size();++i) {
                const auto row=batchEntries.at(i).toObject();
                if (!issues || !row["ready"].toBool() || row["warnings"].toInt()>0) match(i);
            }
            endResetModel();
            return;
        }
        for (int i=0;i<preview.errors.size()+preview.warnings.size();++i) match(-i-1);
        for (int i=0;i<preview.records.size();++i) {
            const auto level=preview.records[i].level;
            if (!issues || level==Level::Blocked || level==Level::Warning) match(i);
        }
        endResetModel();
    }
};

// 只读查看原记录和下游对象。按直接、间接顺序显示，依赖回路不会重复计数。
void inspectImpact(QWidget* parent,const Preview& preview,int source)
{
    if (source<0 || source>=preview.records.size()) return;
    const ImpactGraph graph(preview);
    const auto all=graph.closure(source);
    const int direct=graph.direct(source).size();
    MechMainWindow::mFramelessDialog window(parent);
    window.setObjectName("mxMigrationImpact");
    window.setWindowTitle("受影响的对象");
    window.setMinimumSize(530,321);
    window.resize(qBound(540,parent->width()-24,865),qBound(334,parent->height()-40,532));
    auto* layout=new QVBoxLayout;
    layout->setContentsMargins(16,14,16,14);
    auto* title=new QLabel;
    title->setTextFormat(Qt::PlainText);
    title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    title->setWordWrap(true);
    const auto& row=preview.records[source];
    title->setText(QStringLiteral("%1　%2 第 %3 行").arg(row.title().left(100),preview.inputs.value(row.file).label.left(100)).arg(row.line));
    layout->addWidget(title);
    auto* bar=new QHBoxLayout;
    auto* order=new QComboBox;
    order->addItem(QStringLiteral("全部关联（%1）").arg(all.size()));
    order->addItem(QStringLiteral("直接关联（%1）").arg(direct));
    order->addItem(QStringLiteral("间接关联（%1）").arg(all.size()-direct));
    auto* filter=new QLineEdit;
    filter->setPlaceholderText("查找对象、来源或检查结果");
    filter->setClearButtonEnabled(true);
    bar->addWidget(order);bar->addWidget(filter,1);
    layout->addLayout(bar);
    auto* list=new QTableView;
    list->setObjectName("mxImpactTable");
    auto* model=new ReviewModel(preview,list);
    list->setModel(model);
    list->verticalHeader()->hide();
    list->verticalHeader()->setDefaultSectionSize(qMax(29,list->fontMetrics().height()+10));
    list->setSelectionBehavior(QAbstractItemView::SelectRows);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setWordWrap(false);
    list->setColumnWidth(0,82);list->setColumnWidth(1,142);list->setColumnWidth(2,147);
    list->setColumnWidth(3,185);list->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(list,1);
    auto* note=new QLabel;
    note->setWordWrap(true);
    note->setTextFormat(Qt::PlainText);
    note->setTextInteractionFlags(Qt::TextSelectableByMouse);
    note->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    layout->addWidget(note);
    auto* buttons=new QDialogButtonBox;
    buttons->addButton("关闭",QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    window.setExternalLayout(layout,true);
    const auto refresh=[&]{
        model->restrictRows(all,order->currentIndex()==2?direct:0,order->currentIndex()==1?direct:all.size(),filter->text().trimmed());
        if (model->rowCount()) list->selectRow(0);
        else note->setText(all.isEmpty()?QStringLiteral("未发现可唯一确认的下游引用，请另行核对外部依赖。"):QStringLiteral("没有匹配的对象"));
    };
    QObject::connect(list->selectionModel(),&QItemSelectionModel::currentRowChanged,&window,[&](const QModelIndex& idx) {
        if (!idx.isValid()) return;
        const auto text=idx.sibling(idx.row(),3).data().toString();
        note->setText(text.size()>154?text.left(153)+QStringLiteral("…"):text);
        note->setToolTip(text.toHtmlEscaped());
    });
    QObject::connect(order,qOverload<int>(&QComboBox::currentIndexChanged),&window,refresh);
    QObject::connect(filter,&QLineEdit::textChanged,&window,refresh);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&window,&QDialog::reject);
    refresh();
    window.exec();
}

// 以完整层级路径为关联键。表格保留常用短名，悬停可辨别同名的不同装配实例。
bool assignGeometry(QWidget* parent,const QJsonArray& links,QMap<QString,QStringList>& chosen,const QString& start)
{
    MechMainWindow::mFramelessDialog window(parent);
    window.setObjectName("mxMigrationGeometry");
    window.setWindowTitle("关联几何");
    window.setMinimumSize(570,360);
    window.resize(790,480);
    auto root=new QVBoxLayout;
    root->setContentsMargins(16,14,16,14);
    root->setSpacing(10);
    auto help=new QLabel("请使用装配位置下的 STEP 实体。同一外形可选择多个文件。");
    help->setWordWrap(true);
    root->addWidget(help);
    auto table=new QTableWidget(links.size(),4);
    table->setObjectName("mxGeometryTable");
    table->setHorizontalHeaderLabels({"部件","外形","用途","STEP 文件"});
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(qMax(29,table->fontMetrics().height()+11));
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0,142);
    table->setColumnWidth(1,140);
    table->setColumnWidth(2,78);
    table->setWordWrap(false);
    root->addWidget(table,1);
    auto detail=new QLabel;
    detail->setTextFormat(Qt::PlainText);
    detail->setWordWrap(true);
    detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
    detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    root->addWidget(detail);
    auto draft=chosen;
    QMap<QString,int> names;
    QStringList keys,bodies,labels;
    for (const auto& item:links) {
        const auto link=item.toObject();
        keys<<link["key"].toString();
        bodies<<link["body"].toString().section('.',-1);
        labels<<link["label"].toString().section('.',-1);
        const int row=keys.size()-1;
        const auto full=link["label"].toString();
        for (auto name:QSet<QString>{bodies.last().toLower(),labels.last().toLower()}) ++names[name];
        const QStringList cells{bodies.last(),labels.last(),link["contact"].toBool()?"接触":"显示",QString()};
        for (int col=0;col<cells.size();++col) {
            auto cell=new QTableWidgetItem(cells[col]);
            cell->setToolTip(full);
            table->setItem(row,col,cell);
        }
    }
    auto buttons=new QDialogButtonBox;
    auto folder=buttons->addButton("按名称匹配…",QDialogButtonBox::ActionRole);
    auto browse=buttons->addButton("选择文件…",QDialogButtonBox::ActionRole);
    auto clear=buttons->addButton("清除",QDialogButtonBox::ActionRole);
    auto confirm=buttons->addButton("重新检查",QDialogButtonBox::AcceptRole);
    buttons->addButton("取消",QDialogButtonBox::RejectRole);
    browse->setObjectName("mxSelectStep");
    confirm->setObjectName("mxApplyStep");
    folder->setToolTip("将文件夹中同名的 STEP 与部件或外形匹配。重名和已指定的项目由您确认。");
    root->addWidget(buttons);
    window.setExternalLayout(root,true);
    auto showDetail=[&] {
        const int row=table->currentRow();
        const auto paths=draft.value(keys.value(row));
        clear->setEnabled(!paths.isEmpty());
        const auto info=links.at(row).toObject();
        QString text=info["label"].toString();
        if (paths==chosen.value(keys.value(row)) && !info["error"].toString().isEmpty())
            text+="　"+info["error"].toString();
        else if (!paths.isEmpty()) text+=QStringLiteral("　已选 %1 个文件").arg(paths.size());
        detail->setText(text);
    };
    auto refresh=[&] {
        for (int row=0;row<keys.size();++row) {
            auto* cell=table->item(row,3);
            QStringList files;
            for (const auto& path:draft.value(keys[row])) files<<QFileInfo(path).fileName();
            cell->setText(files.isEmpty()?QStringLiteral("未指定"):files.join("、"));
            cell->setToolTip(draft.value(keys[row]).join("\n"));
        }
        showDetail();
    };
    QString here=start;
    auto pick=[&] {
        const int row=table->currentRow();
        if (row<0) return;
        const auto paths=QFileDialog::getOpenFileNames(&window,"选择装配位置下的实体",here,"STEP 实体 (*.stp *.step)");
        if (paths.isEmpty()) return;
        here=QFileInfo(paths.first()).absolutePath();
        draft[keys[row]]=paths;
        refresh();
    };
    QObject::connect(table,&QTableWidget::currentCellChanged,&window,showDetail);
    QObject::connect(table,&QTableWidget::cellDoubleClicked,&window,pick);
    QObject::connect(browse,&QPushButton::clicked,&window,pick);
    QObject::connect(clear,&QPushButton::clicked,&window,[&]{draft.remove(keys.value(table->currentRow()));refresh();});
    QObject::connect(folder,&QPushButton::clicked,&window,[&] {
        const auto dir=QFileDialog::getExistingDirectory(&window,"选择 STEP 文件目录",here);
        if (dir.isEmpty()) return;
        here=dir;
        QMap<QString,QStringList> files;
        for (const auto& item:QDir(dir).entryInfoList({"*.stp","*.step"},QDir::Files|QDir::Readable|QDir::NoSymLinks))
            files[item.completeBaseName().toLower()]<<item.absoluteFilePath();
        int matched=0;
        for (int row=0;row<keys.size();++row) {
            if (!draft.value(keys[row]).isEmpty()) continue;
            QStringList matches;
            for (const auto& name:QSet<QString>{bodies[row].toLower(),labels[row].toLower()})
                if (names.value(name)==1) matches<<files.value(name);
            if (matches.size()==1) {draft[keys[row]]=matches;++matched;}
        }
        refresh();
        detail->setText(QStringLiteral("匹配 %1 处。请核对部件和外形，重名项需手动选择。").arg(matched));
    });
    QObject::connect(buttons,&QDialogButtonBox::accepted,&window,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&window,&QDialog::reject);
    if (!keys.isEmpty()) table->setCurrentCell(0,0);
    refresh();
    if (window.exec()!=QDialog::Accepted) return false;
    chosen=draft;
    return true;
}

struct CheckResult {
    BatchOutcome batch;
    Preview preview;
    DatabaseExport database;
    QStringList paths;
    QString directory;
    QString commitError;
};

class ImportDialog final: public MechMainWindow::mFramelessDialog {
    Workspace* original=currentModel();
    Preview preview;
    DatabaseExport database;
    QComboBox *sources=new QComboBox, *models=new QComboBox, *programs=new QComboBox,
              *method=new QComboBox;
    QPushButton *file=new QPushButton("选择文件…"), *project=new QPushButton("工程目录…"),
                *review=new QPushButton("重新检查"), *revise=nullptr, *report=nullptr, *apply=nullptr, *dismiss=nullptr;
    QLineEdit *pairedFile=new QLineEdit, *search=new QLineEdit;
    QCheckBox *allowCable=new QCheckBox("将简化绳折算为滑轮拉索");
    QDoubleSpinBox *cableDamping=new QDoubleSpinBox;
    QComboBox* units=new QComboBox;
    QWidget* unitLine=nullptr;
    QWidget* cableSettings=nullptr;
    void forgetUnits() {
        const QSignalBlocker lock(units);
        units->clear();unitLine->hide();
    }
    void askUnits() {
        const QSignalBlocker lock(units);
        units->clear();
        const auto choices=unitChoices(preview.unitConsistency);
        unitLine->setVisible(!choices.isEmpty());
        if (choices.isEmpty()) return;
        units->addItem("请确认源模型的单位制");
        for (const auto& candidate:choices) units->addItem(candidate.title,candidate.key);
        if (!preview.sourceUnitChoice.isEmpty()) units->setCurrentIndex(units->findData(preview.sourceUnitChoice));
        units->setToolTip(QStringLiteral("按长度、质量、时间、力的顺序排列。仅列出与一致性系数 %1 相符的组合。")
                          .arg(preview.unitConsistency,0,'g',10));
    }
    QCheckBox* rollers=new QCheckBox("计入轮体惯量");
    QPushButton* saveDraft=nullptr;
    QByteArray linkedDigest;
    QPushButton* geometry=new QPushButton("关联几何…");
    QPushButton* batch=new QPushButton("批量导出…");
    bool batchActive=false;
    QPushButton* folderButton=new QPushButton("打开输出目录");
    QString outputDirectory;
    QMap<QString,QStringList> assignedSolids;
    QCheckBox *trusted=new QCheckBox("信任此数据库，允许本机源程序打开副本"),
              *issues=new QCheckBox("只看问题");
    QLabel *summary=new QLabel, *detail=new QLabel;
    QWidget *pairLine=nullptr, *programLine=nullptr, *modelLine=nullptr, *picking=new QWidget;
    QTableView *table=new QTableView;
    ReviewModel *rows=new ReviewModel(preview,this);
    QFutureWatcher<CheckResult> job;
    std::shared_ptr<std::atomic_bool> stop;
    QString resourceRoot;
    bool busy=false, committing=false, closing=false, revising=false;

    QString path() const {return sources->currentData().toString();}
    QString format() const {return QFileInfo(path()).suffix().toUpper();}
    void resetPreview()
    {
        preview={};
        rows->setEntries({});
        outputDirectory.clear();
        table->setColumnWidth(1,150);
        table->setColumnWidth(2,163);
        rows->filter(false,{});
        summary->clear(); detail->clear(); geometry->hide();
        apply->setEnabled(false); report->setEnabled(false); revise->hide();
    }
    void filter()
    {
        detail->clear();
        rows->filter(issues->isChecked(),search->text().trimmed());
        if (rows->rowCount()) table->selectRow(0);
        else if (!preview.origin.isEmpty()) detail->setText("没有匹配的记录");
    }
    void updateControls()
    {
        const bool bin=format()=="BIN";
        const bool paired=format()=="ADM" || format()=="ACF";
        pairLine->setVisible(paired);
        const bool discrete=format()=="CMD" && canExpandDiscreteCable(preview);
        const bool compatible=discrete && supportsDiscreteExpansion(programs->currentData().toString());
        programLine->setVisible(bin || compatible);
        trusted->setEnabled(compatible || (bin && !programs->currentData().toString().isEmpty()));
        trusted->setText(bin?QStringLiteral("信任此数据库，允许本机源程序打开副本"):
                              QStringLiteral("允许本机程序按参数展开离散绳"));
        trusted->setToolTip(bin?QString{}:QStringLiteral("仅使用已核对的几何与物性生成独立模型。原文件只读。"));
        modelLine->setVisible(models->count()>1 || !database.models.isEmpty());
        method->setVisible(!database.models.isEmpty());
        saveDraft->setVisible(preview.canSaveReview());
        saveDraft->setEnabled(!busy);
        review->setText(preview.reviewOnly?QStringLiteral("重新关联原件…"):bin && database.models.isEmpty()?QStringLiteral("辅助转换"):QStringLiteral("重新检查"));
        if (compatible && trusted->isChecked()) review->setText("展开离散绳");
        review->setEnabled(!busy && !path().isEmpty() &&
            (!bin || (!programs->currentData().toString().isEmpty() && trusted->isChecked())));
        picking->setEnabled(!busy);
        batch->setVisible(sources->count()>1);
        batch->setEnabled(!busy);
        folderButton->setVisible(!outputDirectory.isEmpty());
        folderButton->setEnabled(!busy);
        review->setVisible(outputDirectory.isEmpty());
        apply->setEnabled(!busy && preview.canImport());
        report->setEnabled(!busy && !preview.origin.isEmpty());
        const auto metadata=original && original==currentModel()?mxMotionRecord(original).extDoc.root.value("modelMigration").toObject():QJsonObject{};
        const auto proposed=preview.document.root.value("modelMigration").toObject();
        revise->setVisible(preview.canImport() && !metadata.value("baseline").toObject().isEmpty() &&
            proposed["model"]==metadata["model"] && proposed["files"]!=metadata["files"] &&
            proposed["format"]==metadata["format"]);
        revise->setEnabled(!busy);
        geometry->setVisible(!preview.geometryLinks.isEmpty());
        geometry->setEnabled(!busy);
        dismiss->setText(batchActive?QStringLiteral("取消导出"):
                         busy && !committing?QStringLiteral("取消检查"):QStringLiteral("取消"));
    }
    void setModels(const QStringList& list,const QString& chosen)
    {
        const QSignalBlocker blocker(models);
        models->clear();
        models->addItems(list);
        models->setCurrentIndex(chosen.isEmpty() && list.size()>1?-1:qMax(0,list.indexOf(chosen)));
    }
    void selected(const QByteArray& previous={})
    {
        if (busy) return;
        linkedDigest=previous;
        database={};
        assignedSolids.clear();
        forgetUnits();
        cableSettings->hide();
        allowCable->setChecked(false);
        rollers->setChecked(true);
        cableDamping->setValue(0);
        pairedFile->clear();
        trusted->setChecked(false);
        setModels({},{});
        resetPreview();
        const QString suffix=format();
        pairedFile->setPlaceholderText(suffix=="ADM"?"可选的分析命令文件 (*.acf)":"自动查找同名求解模型，也可选择 *.adm");
        sources->setToolTip(QDir::toNativeSeparators(path()));
        updateControls();
        if (suffix=="BIN") {
            preview=inspect(path());
            if (programs->currentData().toString().isEmpty()) summary->setText("未检测到源程序。请在原环境导出 CMD 或 ADM 文件");
            else summary->setText("数据库需要本机源程序及许可。确认来源后可进行辅助转换");
            filter(); updateControls();
        } else if (!path().isEmpty()) check();
        else summary->setText("请选择建模命令、求解数据、分析命令或数据库文件");
    }
    void start(const QString& message,const std::function<CheckResult()>& task)
    {
        busy=true;
        summary->setText(message);
        updateControls();
        job.setFuture(QtConcurrent::run([task]{
            try {return task();}
            catch (...) {
                CheckResult failed;
                failed.preview.errors<<QStringLiteral("读取失败，请检查文件结构和可用内存");
                failed.commitError=failed.preview.errors.first();
                return failed;
            }
        }));
    }
    void check(bool expand=false)
    {
        if (busy || path().isEmpty()) return;
        const auto source=path(), program=programs->currentData().toString();
        const bool bin=format()=="BIN";
        if ((bin || expand) && (!trusted->isChecked() || program.isEmpty())) return;
        QByteArray cableDigest;
        if (expand) {
            if (format()!="CMD" || !canExpandDiscreteCable(preview)) return;
            cableDigest=preview.inputs.front().digest;
            // 每次展开由用户明确选择。本次复核、换模型和后台重读不沿用上次授权。
            const QSignalBlocker block(trusted);
            trusted->setChecked(false);
        }
        Options opts;
        opts.analysis=pairedFile->text().trimmed();
        opts.sourceUnitChoice=units->currentData().toString();
        opts.resourceRoot=resourceRoot;
        opts.geometryOverrides=assignedSolids;
        opts.model=models->currentText();
        opts.preferDataset=method->currentIndex()==1;
        opts.allowCableApproximation=allowCable->isChecked();
        opts.restorePulleyBodies=rollers->isChecked();
        opts.equivalentCableDamping=cableDamping->value();
        const int index=models->currentIndex();
        const auto db=database;
        resetPreview();
        stop=std::make_shared<std::atomic_bool>(false);
        const auto flag=stop;
        start(expand?"正在按参数展开离散绳…":bin && db.models.isEmpty()?"正在用源程序转换数据库副本…":"正在检查模型和引用文件…",
            [source,opts,bin,program,flag,db,index,cableDigest]() mutable {
            CheckResult result;
            if (!cableDigest.isEmpty()) {
                result.preview=expandDiscreteCable(source,cableDigest,program,[flag]{return flag->load();});
                return result;
            }
            if (!bin) {result.preview=inspect(source,opts);return result;}
            result.database=db.models.isEmpty()?exportDatabase(source,program,[flag]{return flag->load();}):db;
            const auto& converted=result.database;
            result.preview.origin=QFileInfo(source).fileName();
            result.preview.assisted=true;
            if (!converted.error.isEmpty()) {result.preview.errors<<converted.error;return result;}
            const int choice=converted.models.size()==1?0:index;
            if (choice<0 || choice>=converted.models.size()) {
                result.preview.errors<<QStringLiteral("库中包含多个模型，请选择要导入的模型");
                return result;
            }
            const auto name=opts.preferDataset?converted.datasets.value(choice):converted.commands.value(choice);
            if (name.isEmpty()) {
                result.preview.errors<<QStringLiteral("未生成该格式，请选择另一种导出内容或检查源模型");
                return result;
            }
            opts.model.clear();
            opts.assisted=true;
            opts.databaseSource=converted.source.path;
            opts.databaseDigest=converted.source.digest;
            auto version=QFileInfo(program).dir();
            version.cdUp();
            opts.sourceVersion=version.dirName().replace('_','.');
            result.preview=inspect(name,opts);
            return result;
        });
    }
    void finished()
    {
        busy=false;
        const bool wasCommit=committing;
        committing=false;
        if (closing) {QDialog::reject();return;}
        const auto result=job.result();
        if (batchActive) {
            batchActive=false;
            const auto& out=result.batch;
            const auto data=out.summary;
            {
                const QSignalBlocker guard(sources);
                sources->setCurrentIndex(-1);
                selected();
            }
            outputDirectory=out.directory;
            rows->setEntries(data["entries"].toArray());
            table->setColumnWidth(1,180);
            table->setColumnWidth(2,105);
            search->clear();
            issues->setChecked(false);
            filter();
            if (!result.commitError.isEmpty() || !out.error.isEmpty())
                summary->setText(result.commitError.isEmpty()?out.error:result.commitError);
            else {
                summary->setText(QStringLiteral("%1　已处理 %2 / %3　%4 %5　有差异 %6　需处理 %7　失败 %8")
                    .arg(data["status"].toString()).arg(data["processed"].toInt()).arg(data["total"].toInt())
                    .arg(data["exportModels"].toBool()?QStringLiteral("已导出模型"):QStringLiteral("可导入"))
                    .arg(data["ready"].toInt()).arg(data["withDifferences"].toInt())
                    .arg(data["blocked"].toInt()).arg(data["failed"].toInt()));
            }
            detail->setText(QStringLiteral("双击文件可单独检查　")+QDir::toNativeSeparators(out.directory));
            if (!out.directory.isEmpty())
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                    0,summary->text()+"　"+detail->text(),true);
            updateControls();
            return;
        }
        if (stop && stop->load()) {
            summary->setText("已取消检查");
            updateControls();
            return;
        }
        if (wasCommit) {
            if (revising && result.commitError.isEmpty()) {
                if (reviewImportedRevision(this,original,preview)) {accept();return;}
                updateControls();
                summary->setText(QStringLiteral("当前模型已保留"));
                return;
            }
            const auto error=result.commitError.isEmpty()?loadPreview(preview,original):result.commitError;
            if (error.isEmpty()) {accept();return;}
            if (!result.commitError.isEmpty()) {
                preview.document={};
                preview.errors<<error;
                database={};
                setModels({},{});
                filter();
            }
            updateControls();
            summary->setText(error);
            return;
        }
        if (!result.directory.isEmpty()) {
            if (result.paths.isEmpty()) {
                updateControls();
                summary->setText("目录中没有可识别的模型文件");
                return;
            }
            const QSignalBlocker guard(sources);
            sources->clear();
            resourceRoot=result.directory;
            for (const auto& fileName:result.paths)
                sources->addItem(QDir(resourceRoot).relativeFilePath(fileName),fileName);
            if (result.paths.size()>1) sources->setCurrentIndex(-1);
            selected();
            if (result.paths.size()>1) summary->setText(QString("找到 %1 份文件，请选择要检查的主文件").arg(result.paths.size()));
            return;
        }
        preview=result.preview;
        if (!linkedDigest.isEmpty() && !preview.inputs.isEmpty() && linkedDigest!=preview.inputs.front().digest)
            preview.warnings<<QStringLiteral("原件与保存草稿时的内容不同，请核对本次检查结果");
        askUnits();
        bool hasSimpleCable=false;
        for (const auto& route:preview.cableRoutes)
            hasSimpleCable|=route.toObject().value("method").toString().startsWith("sim");
        cableSettings->setVisible(hasSimpleCable);
        if (format()=="BIN") {
            const auto chosen=models->currentText();
            database=result.database;
            setModels(database.models,chosen);
        } else setModels(preview.availableModels,preview.model);
        const int blocked=preview.problemCount(true), warnings=preview.problemCount(false);
        const int mapped=std::count_if(preview.records.cbegin(),preview.records.cend(),
            [](const Entry& entry){return entry.level==Level::Imported;});
        summary->setText(QStringLiteral("%1 条记录　%2 条已映射　%3 项需处理　%4 项有差异")
            .arg(preview.records.size()).arg(mapped).arg(blocked).arg(warnings));
        const int segments=preview.document.root.value("modelMigration").toObject().value("cableExpansion")
            .toObject().value("segments").toInt();
        if (segments>0) summary->setText(QStringLiteral("离散绳已展开 %1 段　请核对初始内力与试算时长").arg(segments));
        else if (format()=="CMD" && canExpandDiscreteCable(preview)) {
            int target=-1;
            for (int i=0;i<programs->count();++i) {
                if (!supportsDiscreteExpansion(programs->itemData(i).toString())) continue;
                if (target<0 || programs->currentIndex()==i) target=i;
            }
            if (target>=0) {
                const QSignalBlocker block(programs);
                programs->setCurrentIndex(target);
                summary->setText(QStringLiteral("已识别离散绳　请勾选许可后展开，或选择已展开的 ADM 文件"));
            } else summary->setText(QStringLiteral("未检测到兼容的 2024.1 源程序　请在原环境展开并导出 ADM 文件"));
        }
        if (preview.reviewOnly && !preview.inputs.isEmpty()) {
            const auto label=summary->fontMetrics().elidedText(preview.origin,Qt::ElideMiddle,220);
            summary->setText(QStringLiteral("只读草稿　%1　%2 项需处理　请重新关联原件").arg(label).arg(blocked));
        } else if (!linkedDigest.isEmpty() && !preview.inputs.isEmpty())
            summary->setText((linkedDigest==preview.inputs.front().digest?
                QStringLiteral("原件一致　"):QStringLiteral("原件已变化　"))+summary->text());
        issues->setChecked(blocked>0);
        search->clear();
        filter(); updateControls();
        if (preview.canImport()) {
            const bool newModel=occupied(original);
            apply->setText(newModel?QStringLiteral("导入新模型"):QStringLiteral("导入"));
            apply->setToolTip(newModel?QStringLiteral("保留当前工程，在新模型中打开"):QStringLiteral("导入当前空模型"));
        }
    }
    void commit(bool update=false)
    {
        if (busy || !preview.canImport()) return;
        committing=true;revising=update;
        const auto copy=preview;
        stop=std::make_shared<std::atomic_bool>(false);
        start(QStringLiteral("正在核对来源文件…"),[copy] {
            CheckResult check;
            if (!copy.unchanged(check.commitError) && check.commitError.isEmpty())
                check.commitError=QStringLiteral("来源文件已更改，请重新检查");
            return check;
        });
    }
    void exportDirectory()
    {
        if (busy || sources->count()<2 || resourceRoot.isEmpty()) return;
        QStringList paths;
        for (int i=0;i<sources->count();++i) paths<<sources->itemData(i).toString();
        MechMainWindow::mFramelessDialog dialog(this);
        dialog.setWindowTitle("批量导出");
        dialog.setObjectName("mxBatchSettings");
        dialog.setMinimumWidth(460);
        dialog.resize(565,235);
        auto root=new QVBoxLayout;
        root->setContentsMargins(16,14,16,14);
        root->setSpacing(12);
        auto choices=new QHBoxLayout;
        auto destination=new QLineEdit;
        destination->setObjectName("mxBatchFolder");
        destination->setPlaceholderText("选择已有目录，将在其中新建文件夹");
        auto browse=new QPushButton("选择…");
        choices->addWidget(new QLabel("保存位置"));
        choices->addWidget(destination,1);
        choices->addWidget(browse);
        root->addLayout(choices);
        auto modelsToo=new QCheckBox("同时保存可导入的原生模型");
        modelsToo->setObjectName("mxBatchModels");
        modelsToo->setChecked(true);
        root->addWidget(modelsToo);
        auto hint=new QLabel(QString("逐一检查目录内的 %1 份文件，分别生成报告。需要辅助转换、指定模型或确认折算的文件只保存报告。").arg(paths.size()));
        hint->setWordWrap(true);
        root->addWidget(hint);
        root->addStretch();
        auto actions=new QDialogButtonBox;
        auto submit=actions->addButton("导出",QDialogButtonBox::AcceptRole);
        submit->setObjectName("mxBatchConfirm");
        submit->setEnabled(false);
        auto cancel=actions->addButton("取消",QDialogButtonBox::RejectRole);
        root->addWidget(actions);
        dialog.setExternalLayout(root,true);
        connect(destination,&QLineEdit::textChanged,&dialog,[=](const QString& text){
            const auto dir=QDir::fromNativeSeparators(text.trimmed());
            submit->setEnabled(!dir.isEmpty() && QDir::isAbsolutePath(dir) && QFileInfo(dir).isDir());
        });
        connect(browse,&QPushButton::clicked,&dialog,[&]{
            const auto selected=QFileDialog::getExistingDirectory(&dialog,"选择保存位置",resourceRoot);
            if (!selected.isEmpty()) destination->setText(QDir::toNativeSeparators(selected));
        });
        connect(submit,&QPushButton::clicked,&dialog,&QDialog::accept);
        connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
        if (dialog.exec()!=QDialog::Accepted) return;
        const auto chosen=QDir::fromNativeSeparators(destination->text().trimmed());
        const bool saveModels=modelsToo->isChecked();
        stop=std::make_shared<std::atomic_bool>(false);
        const auto flag=stop;
        const auto source=resourceRoot;
        batchActive=true;
        start(QStringLiteral("正在逐项检查并导出…"),[this,paths,source,chosen,saveModels,flag] {
            CheckResult task;
            task.batch=packageModels(paths,source,chosen,saveModels,[flag]{return flag->load();},
                [](const MotionOcc::NativeMotionDocument& doc,QString& error){
                    PreparedSolids validated;
                    return prepareImportedSolids(doc,validated,error);
                },[this,n=paths.size()](int completed){
                    QMetaObject::invokeMethod(this,[this,n,completed]{
                        if (batchActive && busy && !stop->load())
                            summary->setText(QString("正在导出　已处理 %1 / %2").arg(completed).arg(n));
                    },Qt::QueuedConnection);
                });
            return task;
        });
    }
    void saveReview()
    {
        if (busy || !preview.canSaveReview()) return;
        auto destination=QFileDialog::getSaveFileName(this,"保存待处理草稿",
            QFileInfo(path()).completeBaseName()+QStringLiteral(".mxreview"),"待处理草稿 (*.mxreview)");
        if (destination.isEmpty()) return;
        if (QFileInfo(destination).suffix().isEmpty()) destination+=".mxreview";
        QString error;
        if (preview.saveReview(destination,error))
            summary->setText(QStringLiteral("已保存只读草稿　")+QFileInfo(destination).fileName());
        else Notice::warning(this,"保存草稿",error);
    }
    void recheck()
    {
        if (busy) return;
        if (!preview.reviewOnly) {
            check(format()=="CMD" && trusted->isChecked() && canExpandDiscreteCable(preview));
            return;
        }
        const auto digest=preview.inputs.value(0).digest;
        const auto original=QFileDialog::getOpenFileName(this,"选择原件并重新检查",
            QFileInfo(path()).absolutePath(),"模型文件 (*.cmd *.adm *.acf *.bin)");
        if (!original.isEmpty()) select(original,digest);
    }
    void exportReport()
    {
        if (busy) return;
        QString filter;
        QString destination=QFileDialog::getSaveFileName(this,"保存检查报告",
            QFileInfo(path()).completeBaseName()+"_检查报告","检查报告 (*.json);;逐项记录 (*.csv)",&filter);
        if (destination.isEmpty()) return;
        if (QFileInfo(destination).suffix().isEmpty()) destination+=filter.contains("*.csv")?".csv":".json";
        QString error;
        if (QFileInfo(destination)==QFileInfo(path())) error="请选择其他位置，不能覆盖原件";
        else if (preview.saveReport(destination,error)) {
            summary->setText("检查报告已保存到 "+QFileInfo(destination).fileName());
            return;
        }
        Notice::warning(this,"检查报告",error);
    }
    void reject() override
    {
        if (busy) {
            closing=true;
            if (stop) stop->store(true);
            summary->setText("正在取消…");
            return;
        }
        QDialog::reject();
    }
    void browse(bool folder)
    {
        const auto dir=path().isEmpty()?QString{}:QFileInfo(path()).absolutePath();
        if (!folder) {
            select(QFileDialog::getOpenFileName(this,"选择外部模型",dir,
                "模型或草稿 (*.cmd *.adm *.acf *.bin *.mxreview);;建模命令 (*.cmd);;求解模型 (*.adm);;分析命令 (*.acf);;数据库 (*.bin);;待处理草稿 (*.mxreview)"));
            return;
        }
        const auto chosen=QFileDialog::getExistingDirectory(this,"选择模型及引用文件所在目录",dir);
        readDirectory(chosen);
    }
    void readDirectory(const QString& chosen)
    {
        if (chosen.isEmpty()) return;
        stop=std::make_shared<std::atomic_bool>(false);
        start(QStringLiteral("正在查找模型…"),[chosen] {
            CheckResult results;
            results.directory=chosen;
            results.paths=candidateInputs(chosen);
            return results;
        });
    }

public:
    explicit ImportDialog(QWidget* parent):MechMainWindow::mFramelessDialog(parent)
    {
        setObjectName("mxExternalModel");
        setWindowTitle("导入外部模型");
        setMinimumSize(650,446);
        resize(940,594);
        auto root=new QVBoxLayout;
        root->setContentsMargins(16,12,16,14);
        root->setSpacing(9);
        auto controls=new QVBoxLayout(picking);
        controls->setContentsMargins(0,0,0,0);
        controls->setSpacing(8);
        auto line=[controls](const QString& name,QWidget* field) {
            auto group=new QWidget;
            auto box=new QHBoxLayout(group);
            box->setContentsMargins(0,0,0,0);
            box->setSpacing(8);
            auto label=new QLabel(name);
            label->setBuddy(field);
            label->setMinimumWidth(label->fontMetrics().horizontalAdvance("模型文件")+4);
            box->addWidget(label); box->addWidget(field,1);
            controls->addWidget(group);
            return box;
        };
        auto sourceLine=line("模型文件",sources);
        sources->setObjectName("mxMigrationSources");
        sources->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        sources->setMinimumContentsLength(12);
        sourceLine->addWidget(file); sourceLine->addWidget(project);
        batch->setObjectName("mxMigrationBatch");
        sourceLine->addWidget(batch);
        connect(batch,&QPushButton::clicked,this,[this]{exportDirectory();});
        auto linked=line("关联文件",pairedFile);
        auto locate=new QPushButton("选择…");
        pairedFile->setReadOnly(true);
        pairedFile->setClearButtonEnabled(false);
        pairedFile->setObjectName("mxMigrationPair");
        linked->addWidget(locate);
        auto clear=new QPushButton("清除");
        linked->addWidget(clear);
        pairLine=linked->parentWidget();
        auto appRow=line("源程序",programs);
        appRow->addWidget(trusted);
        programLine=appRow->parentWidget();
        for (const auto& app:availableSourcePrograms()) {
            QDir home=QFileInfo(app).absoluteDir();
            home.cdUp();
            programs->addItem(home.dirName().replace('_','.')+QStringLiteral("  (")+home.absolutePath().left(2)+")",app);
        }
        if (programs->count()==0) {
            programs->addItem("未检测到");
            trusted->setEnabled(false);
        }
        programs->setObjectName("mxMigrationPrograms");
        trusted->setObjectName("mxMigrationTrust");
        auto modelRow=line("选择模型",models);
        method->setObjectName("mxMigrationMethod");
        method->addItems({"建模命令","求解模型"});
        models->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        models->setMinimumContentsLength(10);
        models->setObjectName("mxMigrationModel");
        modelRow->addWidget(method);
        modelLine=modelRow->parentWidget();
        unitLine=line("原始单位",units)->parentWidget();
        unitLine->hide();
        units->setObjectName("mxMigrationUnits");
        connect(units,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{assignedSolids.clear();check();});
        auto cableLine=line("绳路",allowCable);
        rollers->setObjectName("mxCableRollers");
        rollers->setChecked(true);
        rollers->setEnabled(false);
        rollers->setToolTip("建立独立轮体和连接。缺少明确的惯量时，按轮槽截面与材料密度估算。取消勾选时自由轮按理想导向处理。");
        cableLine->addWidget(rollers);
        cableLine->addWidget(new QLabel("等效阻尼"));
        cableDamping->setObjectName("mxCableDamping");
        cableDamping->setRange(0.,1.e9);
        cableDamping->setDecimals(5);
        cableDamping->setSuffix(" N·s/mm");
        cableDamping->setEnabled(false);
        cableLine->addWidget(cableDamping);
        cableSettings=cableLine->parentWidget();
        allowCable->setObjectName("mxAllowCable");
        allowCable->setToolTip("根据绳径、材料和初始直段长度折算刚度。轮槽接触、分段伸长和卷扬需另行核对。");
        root->addWidget(picking);

        auto toolbar=new QHBoxLayout;
        search->setPlaceholderText("搜索对象、文件或原因");
        search->setClearButtonEnabled(true);
        search->setObjectName("mxMigrationSearch");
        issues->setObjectName("mxMigrationIssues");
        review->setObjectName("mxMigrationReview");
        toolbar->addWidget(search,1); toolbar->addWidget(issues);
        geometry->setObjectName("mxLinkGeometry");
        toolbar->addWidget(geometry);
        toolbar->addWidget(review);
        toolbar->addWidget(folderButton);
        connect(folderButton,&QPushButton::clicked,this,[this]{
            if (!outputDirectory.isEmpty() && QFileInfo(outputDirectory).isDir())
                QDesktopServices::openUrl(QUrl::fromLocalFile(outputDirectory));
        });
        connect(geometry,&QPushButton::clicked,this,[this]{
            if (!busy && assignGeometry(this,preview.geometryLinks,assignedSolids,QFileInfo(path()).absolutePath())) check();
        });
        root->addLayout(toolbar);
        summary->setTextFormat(Qt::PlainText);
        summary->setWordWrap(true);
        summary->setObjectName("mxMigrationSummary");
        root->addWidget(summary);
        table->setObjectName("mxMigrationTable");
        table->setMinimumHeight(98);
        table->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Ignored);
        table->setModel(rows);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(qMax(28,table->fontMetrics().height()+10));
        table->horizontalHeader()->setStretchLastSection(true);
        table->setColumnWidth(0,84);
        table->setColumnWidth(1,150);
        table->setColumnWidth(2,163);
        table->setColumnWidth(3,177);
        table->setWordWrap(false);
        root->addWidget(table,1);
        detail->setWordWrap(true);
        detail->setTextFormat(Qt::PlainText);
        detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
        detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        detail->setObjectName("mxMigrationDetail");
        auto* detailLine=new QHBoxLayout;
        auto* impact=new QPushButton("受影响对象…");
        impact->setObjectName("mxImpactAction");
        impact->hide();
        detailLine->addWidget(detail,1);
        detailLine->addWidget(impact);
        root->addLayout(detailLine);
        connect(impact,&QPushButton::clicked,this,[this]{
            const auto source=table->currentIndex().data(Qt::UserRole+1);
            if (!busy && source.isValid()) inspectImpact(this,preview,source.toInt());
        });
        auto actions=new QDialogButtonBox;
        revise=actions->addButton("更新当前模型…",QDialogButtonBox::ActionRole);
        revise->setObjectName("mxMigrationUpdate");
        revise->hide();
        connect(revise,&QPushButton::clicked,this,[this]{commit(true);});
        saveDraft=actions->addButton("保存草稿…",QDialogButtonBox::ActionRole);
        saveDraft->setObjectName("mxMigrationSaveReview");
        saveDraft->setToolTip("保存问题、来源位置和引用关系。下次从“选择文件”打开草稿，再关联原件。");
        connect(saveDraft,&QPushButton::clicked,this,[this]{saveReview();});
        report=actions->addButton("导出检查报告…",QDialogButtonBox::ActionRole);
        report->setObjectName("mxMigrationReport");
        apply=actions->addButton("导入",QDialogButtonBox::AcceptRole);
        apply->setObjectName("mxMigrationAccept");
        dismiss=actions->addButton("取消",QDialogButtonBox::RejectRole);
        dismiss->setObjectName("mxMigrationCancel");
        root->addWidget(actions);
        setExternalLayout(root,true);
        connect(&job,&QFutureWatcher<CheckResult>::finished,this,[this]{finished();});
        connect(table,&QTableView::doubleClicked,this,[this](const QModelIndex& index) {
            const auto source=index.data(Qt::UserRole);
            const auto detailIndex=index.data(Qt::UserRole+1);
            if (!busy && detailIndex.isValid()) inspectImpact(this,preview,detailIndex.toInt());
            else if (!busy && source.isValid() && source.toInt()>=0 && source.toInt()<sources->count()) {
                search->clear();
                issues->setChecked(false);
                sources->setCurrentIndex(source.toInt());
            }
        });
        connect(table->selectionModel(),&QItemSelectionModel::currentRowChanged,this,[this,impact](const QModelIndex& idx){
            const auto assigned=idx.data(Qt::UserRole+1);
            impact->setVisible(assigned.isValid() && assigned.toInt()>=0);
            const auto text=idx.isValid()?idx.sibling(idx.row(),3).data().toString():QString{};
            detail->setText(text.size()>132?text.left(131)+QStringLiteral("…"):text);
            detail->setToolTip(text.toHtmlEscaped());
        });
        connect(file,&QPushButton::clicked,this,[this]{browse(false);});
        connect(project,&QPushButton::clicked,this,[this]{browse(true);});
        connect(locate,&QPushButton::clicked,this,[this]{
            const auto value=QFileDialog::getOpenFileName(this,"选择配套文件",QFileInfo(path()).absolutePath(),
                format()=="ACF"?"求解模型 (*.adm)":"分析命令 (*.acf)");
            if (value.isEmpty()) return;
            forgetUnits();
            pairedFile->setText(QDir::toNativeSeparators(value));
            pairedFile->setToolTip(value);
            check();
        });
        connect(clear,&QPushButton::clicked,this,[this]{forgetUnits();pairedFile->clear(); pairedFile->setToolTip({}); check();});
        connect(sources,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{selected();});
        connect(programs,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{selected();});
        connect(models,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{assignedSolids.clear();check();});
        connect(method,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{assignedSolids.clear();check();});
        auto changed=[this] {
            if (!preview.cableRoutes.isEmpty()) {
                resetPreview();
                summary->setText("绳路设置已更改，请重新检查");
            }
        };
        connect(allowCable,&QCheckBox::toggled,this,[this,changed](bool enabled) {
            cableDamping->setEnabled(enabled);
            rollers->setEnabled(enabled);
            changed();
        });
        connect(rollers,&QCheckBox::toggled,this,changed);
        connect(cableDamping,qOverload<double>(&QDoubleSpinBox::valueChanged),this,changed);
        connect(trusted,&QCheckBox::toggled,this,[this](bool checked){
            if (!checked && format()=="BIN") {
                database={}; setModels({},{});
                resetPreview(); preview=inspect(path()); filter();
            }
            updateControls();
        });
        connect(search,&QLineEdit::textChanged,this,[this]{filter();});
        connect(issues,&QCheckBox::toggled,this,[this]{filter();});
        connect(review,&QPushButton::clicked,this,[this]{recheck();});
        connect(apply,&QPushButton::clicked,this,[this]{commit();});
        connect(report,&QPushButton::clicked,this,[this]{exportReport();});
        connect(dismiss,&QPushButton::clicked,this,[this]{
            if (busy && !committing) {
                if (stop) stop->store(true);
                summary->setText(batchActive?"正在取消导出…":"正在取消检查…");
            } else reject();
        });
        for (auto* button:findChildren<QPushButton*>()) button->setAutoDefault(false);
        selected();
    }
    ~ImportDialog() override
    {
        if (stop) stop->store(true);
        job.waitForFinished();
        table->setModel(nullptr);
    }
    void select(const QString& name,const QByteArray& previous={})
    {
        if (name.isEmpty()) return;
        if (QFileInfo(name).isDir()) {readDirectory(name);return;}
        const QSignalBlocker guard(sources);
        sources->clear();
        const QFileInfo info(name);
        sources->addItem(info.fileName(),info.absoluteFilePath());
        resourceRoot=info.absolutePath();
        selected(previous);
    }
};
} // namespace

QString reopenMigratedModel(ModelData::mModelData* original,const MotionOcc::NativeMotionDocument& document,
                            const QString& path,const PreparedSolids& ready)
{
    Preview preview;
    preview.document=document;
    preview.origin=QFileInfo(path).fileName();
    // 显式重开原生文件允许另开一份，原工程及其求解结果必须保持不变。
    const auto error=loadPreview(preview,original,true,&ready);
    if (!error.isEmpty()) return error;
    auto* model=currentModel();
    if (!model) return QStringLiteral("未找到重开的模型");
    auto& rec=mxMotionRecord(model);
    rec.lastProjectOrJsonPath=path;
    QVector<int> mounted;
    if (MotionModelStore::instance().mountCompanionResultsAndRebind(model->getModelDataID(),path,&mounted) &&
        !mounted.isEmpty()) {
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
            0,QStringLiteral("已挂载同名结果文件，包含 %1 个求解方案").arg(mounted.size()),false);
        emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
    }
    return {};
}

QString importAsVariant(ModelData::mModelData* original,const Preview& result)
{
    return loadPreview(result,original,true);
}

bool importExternalModel(QWidget* parent,const QString& initial)
{
    ImportDialog dialog(parent);
    dialog.select(initial);
    return dialog.exec()==QDialog::Accepted;
}
} // namespace MxMotionExt::Migration
